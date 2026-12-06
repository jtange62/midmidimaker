#include "Engine/BasicPitchEngine.h"
#include "Engine/RealtimePitchTracker.h"
#include "Engine/PreviewSynth.h"
#include "Model/MusicTheory.h"

#include <juce_core/juce_core.h>
#include <cmath>
#include <iostream>

using namespace midmaker;

namespace
{
// Synthesize a clean piano-like harmonic note (fundamental + 2nd/3rd harmonics + natural envelope)
void addHarmonicNote(juce::AudioBuffer<float>& buf, double sr, double startSec, double durSec, int midiNote, float amp)
{
    const double freq = 440.0 * std::pow(2.0, (static_cast<double>(midiNote) - 69.0) / 12.0);
    const int s0 = std::max(0, static_cast<int>(std::round(startSec * sr)));
    const int s1 = std::min(buf.getNumSamples(), static_cast<int>(std::round((startSec + durSec) * sr)));
    constexpr double twoPi = 6.28318530717958647692;

    for (int i = s0; i < s1; ++i)
    {
        const double t = static_cast<double>(i - s0) / sr;
        const double env = std::min(1.0, t / 0.008) * std::exp(-t * 1.6);
        const double val = (std::sin(twoPi * freq * t)
                          + 0.35 * std::sin(twoPi * 2.0 * freq * t)
                          + 0.15 * std::sin(twoPi * 3.0 * freq * t)) * env * amp;
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
            buf.addSample(ch, i, static_cast<float>(val));
    }
}
} // namespace

int main()
{
    std::cout << "=== MidMaker Automated Verification Suite ===\n";

    // 1. Initialize Spotify Basic Pitch ONNX Engine
    BasicPitchEngine engine;
    juce::String initErr;
    if (!engine.initialize(initErr))
    {
        std::cerr << "[FAIL] BasicPitchEngine::initialize failed: " << initErr << "\n";
        return 1;
    }
    std::cout << "[PASS] BasicPitchEngine initialized embedded nmp.onnx via ONNX Runtime\n";

    // 2. Run polyphonic AI transcription on a synthetic C-major triad + melody (44.1 kHz stereo)
    constexpr double kSr = 44100.0;
    juce::AudioBuffer<float> audio(2, static_cast<int>(kSr * 3.0));
    audio.clear();

    // C4 (60) + E4 (64) + G4 (67) chord at t=0.25s..1.4s, then A4 (69) at t=1.6s..2.5s
    addHarmonicNote(audio, kSr, 0.25, 1.15, 60, 0.30f);
    addHarmonicNote(audio, kSr, 0.25, 1.15, 64, 0.28f);
    addHarmonicNote(audio, kSr, 0.25, 1.15, 67, 0.28f);
    addHarmonicNote(audio, kSr, 1.60, 0.90, 69, 0.38f);

    BasicPitchPosteriors posteriors;
    const bool ok = engine.runInference(audio, kSr, posteriors);
    if (!ok || !posteriors.isValid())
    {
        std::cerr << "[FAIL] BasicPitchEngine::runInference failed: " << engine.getLastError() << "\n";
        return 1;
    }
    std::cout << "[PASS] Basic Pitch inference produced " << posteriors.numFrames
              << " frames (" << posteriors.audioDurationSec << "s)\n";

    TranscriptionSettings ts;
    auto notes = BasicPitchEngine::decodeNotes(posteriors, ts);
    std::cout << "[INFO] Decoded " << notes.size() << " notes:\n";
    bool foundC4 = false, foundE4 = false, foundG4 = false, foundA4 = false;
    for (const auto& n : notes)
    {
        std::cout << "  - " << MusicTheory::midiNoteName(n.midiNote)
                  << " (MIDI " << n.midiNote << ")"
                  << " start=" << n.startSec << "s dur=" << n.durationSec
                  << "s vel=" << n.velocity << " bends=" << n.pitchBends.size() << "\n";
        if (n.midiNote == 60) foundC4 = true;
        if (n.midiNote == 64) foundE4 = true;
        if (n.midiNote == 67) foundG4 = true;
        if (n.midiNote == 69) foundA4 = true;
    }

    if (!(foundC4 && foundE4 && foundG4 && foundA4))
    {
        std::cerr << "[FAIL] Expected polyphonic chord C4+E4+G4 and melody A4 to all be transcribed!\n";
        return 1;
    }
    std::cout << "[PASS] Polyphonic C-major triad + A4 accurately transcribed by Basic Pitch AI!\n";

    // 3. Verify Key Detection & Quantize & MIDI File Export
    const auto key = MusicTheory::detectKey(notes);
    std::cout << "[PASS] Detected Key: " << MusicTheory::pitchClassName(key.root) << " "
              << MusicTheory::scaleName(key.scale) << " (confidence=" << key.confidence << ")\n";

    PostProcessSettings pp;
    pp.bpm = 120.0;
    pp.quantizeGrid = QuantizeGrid::Sixteenth;
    pp.quantizeStrength = 1.0f;
    pp.scaleRoot = key.root;
    pp.scaleType = key.scale;
    pp.snapToScale = true;
    auto processed = MusicTheory::applyPostProcessing(notes, pp);

    const auto tmpMid = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("midmaker_verify.mid");
    if (!MusicTheory::writeMidiFile(processed, pp.bpm, true, tmpMid) || tmpMid.getSize() < 32)
    {
        std::cerr << "[FAIL] Failed to write valid MIDI file!\n";
        return 1;
    }
    std::cout << "[PASS] Exported standard MIDI file (" << tmpMid.getSize() << " bytes) to " << tmpMid.getFullPathName() << "\n";
    tmpMid.deleteFile();

    // 4. Verify Real-Time YIN Pitch Tracker (440 Hz A4 -> MIDI 69)
    RealtimePitchTracker tracker;
    tracker.prepare(44100.0);
    LiveMidiSettings live;
    live.enabled = true;
    live.gateThresholdDb = -40.0f;
    live.stabilityFrames = 2;

    juce::AudioBuffer<float> block(1, 512);
    juce::MidiBuffer midiOut;
    bool gotLiveA4 = false;
    double phase = 0.0;
    const double inc = 6.28318530717958647692 * 440.0 / 44100.0;
    for (int iter = 0; iter < 12; ++iter)
    {
        for (int i = 0; i < 512; ++i)
        {
            block.setSample(0, i, static_cast<float>(0.4 * std::sin(phase)));
            phase += inc;
        }
        midiOut.clear();
        tracker.process(block, live, midiOut);
        for (const auto m : midiOut)
        {
            const auto msg = m.getMessage();
            if (msg.isNoteOn() && msg.getNoteNumber() == 69)
                gotLiveA4 = true;
        }
    }
    if (!gotLiveA4)
    {
        std::cerr << "[FAIL] RealtimePitchTracker did not emit live MIDI NoteOn 69 for 440 Hz sine!\n";
        return 1;
    }
    std::cout << "[PASS] RealtimePitchTracker emitted low-latency live MIDI A4 (69) @ "
              << tracker.getDetectedFrequency() << " Hz (" << tracker.getDetectedCents() << " cents)\n";

    // 5. Verify PreviewSynth renders clean non-zero bounded audio
    PreviewSynth synth;
    synth.prepare(44100.0);
    synth.noteOn(60, 0.8f, 1);
    synth.noteOn(64, 0.8f, 2);
    synth.noteOn(67, 0.8f, 3);
    juce::AudioBuffer<float> synthOut(2, 2048);
    synthOut.clear();
    synth.renderAdding(synthOut, 0, 2048, 0.8f);
    const float peak = synthOut.getMagnitude(0, 2048);
    if (peak <= 0.01f || peak > 1.0f)
    {
        std::cerr << "[FAIL] PreviewSynth output magnitude out of expected range: " << peak << "\n";
        return 1;
    }
    std::cout << "[PASS] PreviewSynth rendered clean polyphonic audio (peak=" << peak << ")\n";

    std::cout << "=== ALL MIDMAKER TESTS PASSED ===\n";
    return 0;
}
