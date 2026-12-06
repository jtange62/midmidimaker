#pragma once

#include "../Model/NoteEvent.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <functional>
#include <vector>

namespace midmaker
{

// Cached per-frame multi-band spectral flux & energy features so drum sensitivity/filter sliders
// re-decode instantaneously (<1 ms) without recomputing STFT.
struct DrumFeatures
{
    int numFrames = 0;
    double sampleRate = 44100.0;
    double hopSec = 0.0;
    double audioDurationSec = 0.0;

    // Half-wave rectified spectral flux per band
    std::vector<float> fluxSub;   // 30 .. 135 Hz (Kick)
    std::vector<float> fluxLowMid;// 135 .. 350 Hz (Snare body / Toms)
    std::vector<float> fluxMid;   // 350 .. 2200 Hz (Toms / Snare ring)
    std::vector<float> fluxSnap;  // 2200 .. 6500 Hz (Snare wires / Clap / Crash)
    std::vector<float> fluxHigh;  // 6500 .. 16000 Hz (Hi-Hats / Cymbals)

    // Frame band RMS/energy for sustain & classification ratios
    std::vector<float> energySub;
    std::vector<float> energyLowMid;
    std::vector<float> energySnap;
    std::vector<float> energyHigh;
    std::vector<float> energyTotal;

    bool isValid() const noexcept { return numFrames > 4 && fluxSub.size() == static_cast<size_t>(numFrames); }
    void clear()
    {
        numFrames = 0;
        audioDurationSec = 0.0;
        fluxSub.clear();
        fluxLowMid.clear();
        fluxMid.clear();
        fluxSnap.clear();
        fluxHigh.clear();
        energySub.clear();
        energyLowMid.clear();
        energySnap.clear();
        energyHigh.clear();
        energyTotal.clear();
    }
};

class DrumEngine
{
public:
    static constexpr int kFftOrder = 10; // 1024-pt FFT
    static constexpr int kFftSize = 1 << kFftOrder;
    static constexpr int kHopSize = 256;

    // Extracts multi-band STFT spectral flux features from arbitrary stereo/mono audio
    static bool analyzeAudio(
        const juce::AudioBuffer<float>& audio,
        double sampleRate,
        DrumFeatures& outFeatures,
        const std::function<void(float)>& progressCallback = nullptr,
        const std::atomic<bool>* cancelFlag = nullptr);

    // Fast (<1 ms) adaptive peak-picking + multi-band GM drum classification
    static std::vector<NoteEvent> decodeDrums(
        const DrumFeatures& features,
        const DrumSettings& settings);
};

} // namespace midmaker
