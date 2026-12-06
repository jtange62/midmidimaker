#pragma once

#include "../Model/NoteEvent.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace midmaker
{

struct BasicPitchPosteriors
{
    int numFrames = 0;
    double audioDurationSec = 0.0;
    // Flat row-major arrays:
    // frames:   numFrames * 88
    // onsets:   numFrames * 88
    // contours: numFrames * 264
    std::vector<float> frames;
    std::vector<float> onsets;
    std::vector<float> contours;

    bool isValid() const noexcept { return numFrames > 0 && frames.size() == static_cast<size_t>(numFrames) * 88; }
    void clear()
    {
        numFrames = 0;
        audioDurationSec = 0.0;
        frames.clear();
        onsets.clear();
        contours.clear();
    }
};

class BasicPitchEngine
{
public:
    static constexpr int kModelSampleRate = 22050;
    static constexpr int kFftHop = 256;
    static constexpr int kAudioNSamples = 43844;
    static constexpr int kWindowFrames = 172;
    static constexpr int kOverlappingFrames = 30;
    static constexpr int kHalfOverlapFrames = 15;
    static constexpr int kOverlapSamples = kOverlappingFrames * kFftHop;     // 7680
    static constexpr int kHalfOverlapSamples = kHalfOverlapFrames * kFftHop; // 3840
    static constexpr int kHopSamples = kAudioNSamples - kOverlapSamples;     // 36164
    static constexpr int kKeptFramesPerWindow = kWindowFrames - kOverlappingFrames; // 142
    static constexpr int kNumNotes = 88;
    static constexpr int kNumContours = 264;
    static constexpr int kMidiOffset = 21; // A0

    BasicPitchEngine();
    ~BasicPitchEngine();

    BasicPitchEngine(const BasicPitchEngine&) = delete;
    BasicPitchEngine& operator=(const BasicPitchEngine&) = delete;

    // Initializes ONNX Runtime (dynamically loaded from binary dir) and loads embedded nmp.onnx
    bool initialize(juce::String& errorMessageOut);
    bool isReady() const noexcept;
    juce::String getLastError() const;

    // Runs Spotify Basic Pitch neural network inference on arbitrary-rate mono/stereo audio.
    // Thread-safe; progressCallback receives [0.0..1.0], cancelFlag aborts early if true.
    bool runInference(
        const juce::AudioBuffer<float>& audio,
        double sampleRate,
        BasicPitchPosteriors& outPosteriors,
        const std::function<void(float)>& progressCallback = nullptr,
        const std::atomic<bool>* cancelFlag = nullptr);

    // Fast (<2ms) polyphonic note + pitch-bend decoding from cached posteriors.
    static std::vector<NoteEvent> decodeNotes(
        const BasicPitchPosteriors& posteriors,
        const TranscriptionSettings& settings);

    static double frameToTimeSec(int unwrappedFrame) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace midmaker
