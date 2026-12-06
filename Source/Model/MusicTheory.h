#pragma once

#include "NoteEvent.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <array>
#include <vector>

namespace midmaker
{

class MusicTheory
{
public:
    static juce::String pitchClassName(int pitchClass, bool preferFlats = false);
    static juce::String midiNoteName(int midiNote);
    static juce::String drumNoteName(int midiNote);
    static juce::String scaleName(ScaleType scale);
    static juce::String quantizeGridName(QuantizeGrid grid);
    static double quantizeStepBeats(QuantizeGrid grid);

    static bool isNoteInScale(int midiNote, int root, ScaleType scale);
    static int snapNoteToScale(int midiNote, int root, ScaleType scale);

    // Circle of 5ths helpers
    // index 0..11 clockwise: C, G, D, A, E, B, F#, Db, Ab, Eb, Bb, F
    static int circleOfFifthsMajorRoot(int index) noexcept;
    static int circleOfFifthsMinorRoot(int index) noexcept;
    static int rootToFifthsIndex(int pitchClass) noexcept;
    static int relativeMinorRoot(int majorRoot) noexcept;
    static int relativeMajorRoot(int minorRoot) noexcept;
    static bool isChordDiatonicToKey(int chordRoot, bool chordIsMinor, int keyRoot, ScaleType keyScale) noexcept;
    static juce::String romanNumeralForChord(int chordRoot, const std::string& quality, int keyRoot, ScaleType keyScale);
    static std::vector<int> buildTriadMidiNotes(int rootPitchClass, bool isMinor, int baseOctaveMidi = 48);

    // Beginner-friendly plain-English music theory explanations for hover tips & guides
    static juce::String describeChordQuality(const std::string& quality);
    static juce::String describeChordRoleInKey(int chordRoot, bool chordIsMinor, int keyRoot, ScaleType keyScale);
    static juce::String describeScale(ScaleType scale);
    static juce::String chordNotesSummary(int rootPitchClass, const std::string& quality);
    static juce::String describeChordEvent(const ChordEvent& chord, int keyRoot, ScaleType keyScale);

    // Krumhansl-Schmuckler key-finding algorithm weighted by note duration and velocity
    static DetectedKey detectKey(const std::vector<NoteEvent>& notes);

    // Polyphonic beat-aligned chord progression detector with Roman numeral analysis
    static std::vector<ChordEvent> detectChords(
        const std::vector<NoteEvent>& notes,
        double bpm,
        int keyRoot,
        ScaleType keyScale);

    // Apply transpose, scale snap, and strength-blended grid quantization
    static std::vector<NoteEvent> applyPostProcessing(
        const std::vector<NoteEvent>& inputNotes,
        const PostProcessSettings& settings,
        bool isDrumMode = false);

    // Build a standard MIDI file ready for DAW drag-and-drop or export
    // Writes GM Drum Channel 10 when isDrumMode == true, and chord marker meta-events when chords provided.
    static juce::MidiFile buildMidiFile(
        const std::vector<NoteEvent>& notes,
        double bpm,
        bool includePitchBends,
        bool isDrumMode = false,
        const std::vector<ChordEvent>& chords = {});

    static bool writeMidiFile(
        const std::vector<NoteEvent>& notes,
        double bpm,
        bool includePitchBends,
        const juce::File& targetFile,
        bool isDrumMode = false,
        const std::vector<ChordEvent>& chords = {});
};

} // namespace midmaker
