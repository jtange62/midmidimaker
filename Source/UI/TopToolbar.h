#pragma once

#include "../PluginProcessor.h"
#include "MidMakerLookAndFeel.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace midmaker
{

// Draggable MIDI chip that exports a temporary .mid file on drag start so the user
// can drag MIDI straight from MidMaker onto any DAW track (Ableton, FL, Reaper, Cubase, etc.)
class MidiDragChip : public juce::Component,
                     public juce::SettableTooltipClient
{
public:
    explicit MidiDragChip(MidMakerAudioProcessor& proc);

    void paint(juce::Graphics& g) override;
    void mouseEnter(const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hovered = false; repaint(); }
    void mouseDown(const juce::MouseEvent&) override { draggingStarted = false; }
    void mouseDrag(const juce::MouseEvent& e) override;

private:
    MidMakerAudioProcessor& processor;
    bool hovered = false;
    bool draggingStarted = false;
};

class TopToolbar : public juce::Component
{
public:
    explicit TopToolbar(MidMakerAudioProcessor& proc);

    void paint(juce::Graphics& g) override;
    void resized() override;
    void refreshFromProcessor();

    std::function<void()> onOpenAudioClicked;
    std::function<void()> onExportMidiClicked;

private:
    MidMakerAudioProcessor& processor;

    juce::TextButton melodicModeBtn { "Melodic" };
    juce::TextButton drumModeBtn    { "Drums" };

    juce::TextButton recordBtn { "Record" };
    juce::TextButton openBtn   { "Open Audio" };
    juce::TextButton playBtn   { "Play" };
    juce::TextButton loopBtn   { "Loop" };
    juce::TextButton undoBtn   { "Undo" };
    juce::TextButton redoBtn   { "Redo" };

    juce::Label mixAudioLbl    { {}, "Audio" };
    juce::Slider mixSlider;
    juce::Label mixMidiLbl     { {}, "MIDI" };

    MidiDragChip dragChip;
    juce::TextButton exportBtn { "Export .mid" };

    juce::String cachedStatus;
    float cachedProgress = 0.0f;
    bool cachedTranscribing = false;
    bool cachedRecording = false;
    double cachedRecSec = 0.0;
};

} // namespace midmaker
