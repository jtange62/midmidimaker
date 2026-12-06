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
    static juce::String pitchClassName(int pitchClass);
    static juce::String midiNoteName(int midiNote);
    static juce::String scaleName(ScaleType scale);
    static juce::String quantizeGridName(QuantizeGrid grid);
    static double quantizeStepBeats(QuantizeGrid grid);

    static bool isNoteInScale(int midiNote, int root, ScaleType scale);
    static int snapNoteToScale(int midiNote, int root, ScaleType scale);

    // Krumhansl-Schmuckler key-finding algorithm weighted by note duration and velocity
    static DetectedKey detectKey(const std::vector<NoteEvent>& notes);

    // Apply transpose, scale snap, and strength-blended grid quantization
    static std::vector<NoteEvent> applyPostProcessing(
        const std::vector<NoteEvent>& inputNotes,
        const PostProcessSettings& settings);

    // Build a standard Type-0 / Type-1 MIDI file ready for DAW drag-and-drop or export
    static juce::MidiFile buildMidiFile(
        const std::vector<NoteEvent>& notes,
        double bpm,
        bool includePitchBends);

    static bool writeMidiFile(
        const std::vector<NoteEvent>& notes,
        double bpm,
        bool includePitchBends,
        const juce::File& targetFile);
};

} // namespace midmaker
