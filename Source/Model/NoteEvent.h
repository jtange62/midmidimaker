#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace midmaker
{

struct NoteEvent
{
    uint64_t id = 0;
    int midiNote = 60;           // 21 (A0) .. 108 (C8)
    double startSec = 0.0;       // Note onset time in seconds
    double durationSec = 0.25;   // Note duration in seconds
    float velocity = 0.8f;       // 0.0 .. 1.0
    float amplitude = 0.8f;      // Raw model activation mean
    bool selected = false;
    // Pitch bend trajectory in 1/3-semitone bins relative to midiNote (Basic Pitch contour resolution)
    std::vector<int> pitchBends;

    double endSec() const noexcept { return startSec + durationSec; }
};

struct TranscriptionSettings
{
    float onsetThreshold = 0.50f;     // 0.05 .. 0.95 (note attack sensitivity)
    float frameThreshold = 0.30f;     // 0.05 .. 0.95 (note sustain/split sensitivity)
    float minNoteLengthMs = 127.7f;   // 30 .. 1000 ms
    int minMidiNote = 21;             // A0
    int maxMidiNote = 108;            // C8
    bool melodiaTrick = true;         // Recover sustained notes without sharp onsets
    bool inferOnsets = true;          // Infer extra onsets from frame activation rises
    bool includePitchBends = true;    // Extract pitch bends from contour head
    int energyTolerance = 11;         // Consecutive sub-threshold frames tolerated
};

enum class QuantizeGrid : int
{
    Off = 0,
    Quarter,         // 1/4
    Eighth,          // 1/8
    Sixteenth,       // 1/16
    ThirtySecond,    // 1/32
    EighthTriplet,   // 1/8T
    SixteenthTriplet // 1/16T
};

enum class ScaleType : int
{
    Chromatic = 0,
    Major,
    Minor,
    Dorian,
    Phrygian,
    Lydian,
    Mixolydian,
    PentatonicMajor,
    PentatonicMinor,
    Blues,
    HarmonicMinor
};

struct PostProcessSettings
{
    double bpm = 120.0;
    bool syncToHostBpm = true;
    QuantizeGrid quantizeGrid = QuantizeGrid::Off;
    float quantizeStrength = 1.0f; // 0.0 .. 1.0
    int scaleRoot = 0;             // 0=C, 1=C#, ..., 11=B
    ScaleType scaleType = ScaleType::Chromatic;
    bool snapToScale = false;
    int transposeSemitones = 0;    // -24 .. +24
};

struct LiveMidiSettings
{
    bool enabled = false;
    bool monitorSynth = false;
    bool sendPitchBend = true;
    float gateThresholdDb = -36.0f; // -60 .. -6 dB
    float yinThreshold = 0.16f;     // 0.05 .. 0.35 (lower = stricter)
    int stabilityFrames = 2;        // 1 .. 6 frames before triggering note change
    int minMidiNote = 36;           // C2
    int maxMidiNote = 96;           // C7
    bool snapToScale = false;
    int scaleRoot = 0;
    ScaleType scaleType = ScaleType::Chromatic;
};

struct DetectedKey
{
    int root = 0; // 0..11
    ScaleType scale = ScaleType::Major;
    float confidence = 0.0f;
};

} // namespace midmaker
