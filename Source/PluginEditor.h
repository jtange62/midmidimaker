#pragma once

#include "PluginProcessor.h"
#include "UI/MidMakerLookAndFeel.h"
#include "UI/TopToolbar.h"
#include "UI/WaveformHeader.h"
#include "UI/PianoRollComponent.h"
#include "UI/ControlSidebar.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace midmaker
{

class MidMakerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     public juce::FileDragAndDropTarget,
                                     private juce::Timer
{
public:
    explicit MidMakerAudioProcessorEditor(MidMakerAudioProcessor& proc);
    ~MidMakerAudioProcessorEditor() override;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;

    // juce::FileDragAndDropTarget
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override;
    void fileDragExit(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray& files, int, int) override;

private:
    void timerCallback() override;
    void openAudioFileDialog();
    void exportMidiFileDialog();
    void handleProcessorStateChanged();

    MidMakerAudioProcessor& processor;
    MidMakerLookAndFeel lookAndFeel;

    TopToolbar topToolbar;
    WaveformHeader waveformHeader;
    PianoRollComponent pianoRoll;
    ControlSidebar sidebar;
    juce::TooltipWindow tooltipWindow { this, 320 };

    std::unique_ptr<juce::FileChooser> fileChooser;
    bool fileDragActive = false;
    bool wasTranscribing = false;
    double lastLoadedAudioDur = -1.0;
    double lastPaintedPlayheadSec = -1.0;
    juce::String liveFooterTip;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidMakerAudioProcessorEditor)
};

} // namespace midmaker
