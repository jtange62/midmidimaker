#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace midmaker
{

enum class AnalysisMode : int
{
    Melodic = 0, // Polyphonic Spotify Basic Pitch AI
    Drums   = 1  // Multi-band transient drum & percussion transcription (GM Drum Map)
};

// Standard General MIDI drum note numbers used in Drum Mode
namespace DrumNotes
{
    constexpr int Kick       = 36; // C1
    constexpr int Snare      = 38; // D1
    constexpr int Clap       = 39; // D#1
    constexpr int LowTom     = 45; // A1
    constexpr int ClosedHat  = 42; // F#1
    constexpr int OpenHat    = 46; // A#1
    constexpr int HighTom    = 48; // C2
    constexpr int Crash      = 49; // C#2
    constexpr int Ride       = 51; // D#2
}

struct NoteEvent
{
    uint64_t id = 0;
    int midiNote = 60;           // 21 (A0) .. 108 (C8), or GM Drum Map notes in Drum Mode
    double startSec = 0.0;       // Note onset time in seconds
    double durationSec = 0.25;   // Note duration in seconds
    float velocity = 0.8f;       // 0.0 .. 1.0
    float amplitude = 0.8f;      // Raw model activation / transient strength
    bool selected = false;
    // Pitch bend trajectory in 1/3-semitone bins relative to midiNote (Basic Pitch contour resolution)
    std::vector<int> pitchBends;

    double endSec() const noexcept { return startSec + durationSec; }
};

struct ChordEvent
{
    double startSec = 0.0;
    double endSec = 0.0;
    int root = 0;            // 0=C .. 11=B
    int bassPitchClass = -1; // -1 if root position, otherwise slash bass 0..11
    bool isMinor = false;
    std::string quality;     // "", "m", "7", "maj7", "m7", "dim", "aug", "sus2", "sus4", "5"
    std::string label;       // e.g. "Am7", "Cmaj7", "G/B"
    std::string roman;       // e.g. "vi7", "Imaj7", "V"
    float confidence = 0.0f;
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

struct DrumSettings
{
    float sensitivity = 0.55f;        // 0.10 .. 0.95 (higher = detects softer ghost hits)
    float minSpacingMs = 55.0f;       // 25 .. 200 ms minimum time between hits on same lane
    float kickGain = 1.0f;            // Per-band sensitivity bias 0.2 .. 2.0
    float snareGain = 1.0f;
    float hatGain = 1.0f;
    bool detectKick = true;
    bool detectSnare = true;
    bool detectHats = true;
    bool detectToms = true;
    bool detectCymbals = true;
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
