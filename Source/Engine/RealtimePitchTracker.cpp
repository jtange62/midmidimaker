#include "RealtimePitchTracker.h"
#include "../Model/MusicTheory.h"

#include <algorithm>
#include <cmath>

namespace midmaker
{

RealtimePitchTracker::RealtimePitchTracker() = default;

void RealtimePitchTracker::prepare(double sampleRate)
{
    currentSampleRate = (sampleRate > 8000.0) ? sampleRate : 44100.0;
    reset(nullptr, 0);
}

void RealtimePitchTracker::reset(juce::MidiBuffer* flushNoteOffBuffer, int sampleOffset)
{
    if (flushNoteOffBuffer != nullptr && activeMidiNote >= 0)
    {
        flushNoteOffBuffer->addEvent(
            juce::MidiMessage::noteOff(1, activeMidiNote, static_cast<uint8_t>(0)),
            sampleOffset);
        flushNoteOffBuffer->addEvent(
            juce::MidiMessage::pitchWheel(1, 8192),
            sampleOffset);
    }

    ringBuffer.fill(0.0f);
    analysisFrame.fill(0.0f);
    yinBuffer.fill(0.0f);
    writePos = 0;
    samplesSinceLastHop = 0;
    activeMidiNote = -1;
    candidateMidiNote = -1;
    candidateCount = 0;
    silentFrames = 0;
    gateOpen = false;
    lastPitchWheel = 8192;

    liveMidiNote.store(-1, std::memory_order_relaxed);
    liveCents.store(0.0f, std::memory_order_relaxed);
    liveFreqHz.store(0.0f, std::memory_order_relaxed);
}

void RealtimePitchTracker::process(
    const juce::AudioBuffer<float>& audioIn,
    const LiveMidiSettings& settings,
    juce::MidiBuffer& midiOut)
{
    const int numSamples = audioIn.getNumSamples();
    const int numCh = audioIn.getNumChannels();
    if (numSamples <= 0 || numCh <= 0)
        return;

    // Always compute RMS meter for UI even if Live MIDI is disabled
    float sumSq = 0.0f;
    const float invCh = 1.0f / static_cast<float>(numCh);
    for (int i = 0; i < numSamples; ++i)
    {
        float s = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
            s += audioIn.getSample(ch, i);
        s *= invCh;
        sumSq += s * s;

        ringBuffer[static_cast<size_t>(writePos)] = s;
        writePos = (writePos + 1) & (kWindowSize - 1);
        ++samplesSinceLastHop;

        if (settings.enabled && samplesSinceLastHop >= kHopSize)
        {
            samplesSinceLastHop = 0;
            analyzeWindow(settings, midiOut, i);
        }
    }

    const float rms = std::sqrt(sumSq / static_cast<float>(numSamples));
    const float db = (rms > 1e-6f) ? (20.0f * std::log10(rms)) : -96.0f;
    liveLevelDb.store(db, std::memory_order_relaxed);

    if (!settings.enabled && activeMidiNote >= 0)
        reset(&midiOut, 0);
}

float RealtimePitchTracker::detectPitchYin(const float* window, float yinThreshold, float& confidenceOut) const
{
    confidenceOut = 0.0f;

    const int minLag = std::max(2, static_cast<int>(std::floor(currentSampleRate / 1400.0)));
    const int maxLag = std::min(kMaxLag - 2, static_cast<int>(std::ceil(currentSampleRate / 65.0)));
    if (minLag >= maxLag)
        return 0.0f;

    // 1. Difference function d(tau)
    yinBuffer[0] = 1.0f;
    float runningSum = 0.0f;

    for (int tau = 1; tau <= maxLag; ++tau)
    {
        float diffSum = 0.0f;
        const int limit = kWindowSize - maxLag;
        for (int j = 0; j < limit; ++j)
        {
            const float d = window[j] - window[j + tau];
            diffSum += d * d;
        }
        runningSum += diffSum;
        yinBuffer[static_cast<size_t>(tau)] = (runningSum > 1e-12f)
            ? (diffSum * static_cast<float>(tau) / runningSum)
            : 1.0f;
    }

    // 2. Absolute threshold search (first local minimum below yinThreshold)
    int bestTau = -1;
    for (int tau = minLag; tau < maxLag; ++tau)
    {
        if (yinBuffer[static_cast<size_t>(tau)] < yinThreshold)
        {
            while (tau + 1 < maxLag && yinBuffer[static_cast<size_t>(tau + 1)] < yinBuffer[static_cast<size_t>(tau)])
                ++tau;
            bestTau = tau;
            break;
        }
    }

    if (bestTau < 0)
        return 0.0f;

    confidenceOut = std::clamp(1.0f - yinBuffer[static_cast<size_t>(bestTau)], 0.0f, 1.0f);

    // 3. Parabolic interpolation around bestTau
    float betterTau = static_cast<float>(bestTau);
    if (bestTau > 1 && bestTau < maxLag - 1)
    {
        const float s0 = yinBuffer[static_cast<size_t>(bestTau - 1)];
        const float s1 = yinBuffer[static_cast<size_t>(bestTau)];
        const float s2 = yinBuffer[static_cast<size_t>(bestTau + 1)];
        const float denom = 2.0f * (2.0f * s1 - s2 - s0);
        if (std::abs(denom) > 1e-9f)
            betterTau += (s2 - s0) / denom;
    }

    return (betterTau > 0.0f) ? static_cast<float>(currentSampleRate / static_cast<double>(betterTau)) : 0.0f;
}

void RealtimePitchTracker::analyzeWindow(
    const LiveMidiSettings& settings,
    juce::MidiBuffer& midiOut,
    int sampleOffset)
{
    // Unwrap circular ring buffer into linear analysisFrame & compute RMS
    float sumSq = 0.0f;
    for (int i = 0; i < kWindowSize; ++i)
    {
        const float s = ringBuffer[static_cast<size_t>((writePos + i) & (kWindowSize - 1))];
        analysisFrame[static_cast<size_t>(i)] = s;
        sumSq += s * s;
    }
    const float rms = std::sqrt(sumSq / static_cast<float>(kWindowSize));
    const float rmsDb = (rms > 1e-6f) ? (20.0f * std::log10(rms)) : -96.0f;

    const float openThreshDb = settings.gateThresholdDb;
    const float closeThreshDb = settings.gateThresholdDb - 6.0f;

    if (!gateOpen && rmsDb >= openThreshDb)
        gateOpen = true;
    else if (gateOpen && rmsDb < closeThreshDb)
        gateOpen = false;

    if (!gateOpen)
    {
        ++silentFrames;
        candidateMidiNote = -1;
        candidateCount = 0;

        if (activeMidiNote >= 0 && silentFrames >= 2)
        {
            midiOut.addEvent(juce::MidiMessage::noteOff(1, activeMidiNote, static_cast<uint8_t>(0)), sampleOffset);
            if (lastPitchWheel != 8192)
            {
                midiOut.addEvent(juce::MidiMessage::pitchWheel(1, 8192), sampleOffset);
                lastPitchWheel = 8192;
            }
            activeMidiNote = -1;
        }
        liveMidiNote.store(-1, std::memory_order_relaxed);
        liveCents.store(0.0f, std::memory_order_relaxed);
        liveFreqHz.store(0.0f, std::memory_order_relaxed);
        return;
    }

    silentFrames = 0;

    float confidence = 0.0f;
    const float freqHz = detectPitchYin(analysisFrame.data(), settings.yinThreshold, confidence);
    if (freqHz <= 0.0f)
        return;

    const float exactMidi = 69.0f + 12.0f * std::log2(freqHz / 440.0f);
    int roundedMidi = static_cast<int>(std::round(exactMidi));

    if (roundedMidi < settings.minMidiNote || roundedMidi > settings.maxMidiNote)
        return;

    if (settings.snapToScale && settings.scaleType != ScaleType::Chromatic)
        roundedMidi = MusicTheory::snapNoteToScale(roundedMidi, settings.scaleRoot, settings.scaleType);

    const float cents = (exactMidi - static_cast<float>(roundedMidi)) * 100.0f;
    liveMidiNote.store(roundedMidi, std::memory_order_relaxed);
    liveCents.store(cents, std::memory_order_relaxed);
    liveFreqHz.store(freqHz, std::memory_order_relaxed);

    // Map RMS dB to expressive MIDI velocity
    const float velNorm = std::clamp((rmsDb - openThreshDb) / 30.0f, 0.25f, 1.0f);
    const auto midiVel = static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(velNorm * 127.0f)), 24, 127));

    if (roundedMidi == activeMidiNote)
    {
        candidateMidiNote = roundedMidi;
        candidateCount = 0;

        if (settings.sendPitchBend)
        {
            const float semiOffset = exactMidi - static_cast<float>(activeMidiNote);
            const float bendNorm = std::clamp(semiOffset / 2.0f, -1.0f, 1.0f);
            const int wheel = std::clamp(static_cast<int>(std::round(8192.0f + bendNorm * 8191.0f)), 0, 16383);
            if (std::abs(wheel - lastPitchWheel) >= 48)
            {
                midiOut.addEvent(juce::MidiMessage::pitchWheel(1, wheel), sampleOffset);
                lastPitchWheel = wheel;
            }
        }
        return;
    }

    // Hysteresis / stability check before switching notes
    if (roundedMidi == candidateMidiNote)
        ++candidateCount;
    else
    {
        candidateMidiNote = roundedMidi;
        candidateCount = 1;
    }

    const int neededFrames = std::max(1, settings.stabilityFrames);
    if (candidateCount >= neededFrames)
    {
        if (activeMidiNote >= 0)
            midiOut.addEvent(juce::MidiMessage::noteOff(1, activeMidiNote, static_cast<uint8_t>(0)), sampleOffset);

        if (settings.sendPitchBend)
        {
            midiOut.addEvent(juce::MidiMessage::pitchWheel(1, 8192), sampleOffset);
            lastPitchWheel = 8192;
        }

        midiOut.addEvent(juce::MidiMessage::noteOn(1, roundedMidi, midiVel), sampleOffset);
        activeMidiNote = roundedMidi;
        candidateCount = 0;
    }
}

} // namespace midmaker
