#pragma once

#include "../Model/NoteEvent.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <vector>

namespace midmaker
{

// Lock-free, zero-allocation real-time monophonic YIN pitch tracker that emits
// live MIDI NoteOn / NoteOff / PitchWheel messages directly in processBlock.
class RealtimePitchTracker
{
public:
    RealtimePitchTracker();

    void prepare(double sampleRate);
    void reset(juce::MidiBuffer* flushNoteOffBuffer = nullptr, int sampleOffset = 0);

    // Call from audio thread. Appends generated MIDI events into midiOut.
    void process(
        const juce::AudioBuffer<float>& audioIn,
        const LiveMidiSettings& settings,
        juce::MidiBuffer& midiOut);

    // Thread-safe live UI telemetry
    int getDetectedMidiNote() const noexcept { return liveMidiNote.load(std::memory_order_relaxed); }
    float getDetectedCents() const noexcept { return liveCents.load(std::memory_order_relaxed); }
    float getDetectedFrequency() const noexcept { return liveFreqHz.load(std::memory_order_relaxed); }
    float getInputLevelDb() const noexcept { return liveLevelDb.load(std::memory_order_relaxed); }

private:
    static constexpr int kWindowSize = 1024;
    static constexpr int kHopSize = 256;
    static constexpr int kMaxLag = kWindowSize / 2;

    void analyzeWindow(const LiveMidiSettings& settings, juce::MidiBuffer& midiOut, int sampleOffset);
    float detectPitchYin(const float* window, float yinThreshold, float& confidenceOut) const;

    double currentSampleRate = 44100.0;
    std::array<float, kWindowSize> ringBuffer {};
    std::array<float, kWindowSize> analysisFrame {};
    mutable std::array<float, kMaxLag> yinBuffer {};
    int writePos = 0;
    int samplesSinceLastHop = 0;

    // Note state machine
    int activeMidiNote = -1;
    int candidateMidiNote = -1;
    int candidateCount = 0;
    int silentFrames = 0;
    bool gateOpen = false;
    int lastPitchWheel = 8192;

    // UI telemetry atomics
    std::atomic<int> liveMidiNote { -1 };
    std::atomic<float> liveCents { 0.0f };
    std::atomic<float> liveFreqHz { 0.0f };
    std::atomic<float> liveLevelDb { -96.0f };
};

} // namespace midmaker
