#pragma once

#include "../PluginProcessor.h"
#include "MidMakerLookAndFeel.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace midmaker
{

class LiveTunerMeter : public juce::Component
{
public:
    explicit LiveTunerMeter(MidMakerAudioProcessor& proc) : processor(proc) {}

    void paint(juce::Graphics& g) override;

private:
    MidMakerAudioProcessor& processor;
};

class ControlSidebarContent : public juce::Component
{
public:
    explicit ControlSidebarContent(MidMakerAudioProcessor& proc);

    void paint(juce::Graphics& g) override;
    void resized() override;
    void refreshFromProcessor();
    void refreshLiveMeter();

private:
    void pushTranscriptionSettings();
    void pushPostProcessSettings();
    void pushLiveSettings();

    MidMakerAudioProcessor& processor;
    bool updatingFromProcessor = false;

    // --- Section 1: Basic Pitch AI ---
    juce::Label onsetLabel { {}, "Note Attack Sensitivity" };
    juce::Slider onsetSlider;
    juce::Label frameLabel { {}, "Note Sustain / Split" };
    juce::Slider frameSlider;
    juce::Label minLenLabel { {}, "Min Note Length (ms)" };
    juce::Slider minLenSlider;
    juce::Label rangeLabel { {}, "Pitch Range" };
    juce::ComboBox minNoteBox;
    juce::ComboBox maxNoteBox;
    juce::ToggleButton pitchBendToggle { "Extract Pitch Bends" };
    juce::ToggleButton melodiaToggle   { "Sustain Recovery" };
    juce::TextButton resetEditsBtn     { "Reset Manual Edits" };

    // --- Section 2: Key, Scale & Quantize ---
    juce::Label bpmLabel { {}, "Tempo (BPM)" };
    juce::Slider bpmSlider;
    juce::ToggleButton syncBpmToggle { "Sync Host" };

    juce::Label quantLabel { {}, "Quantize Grid" };
    juce::ComboBox quantGridBox;
    juce::Label quantStrLabel { {}, "Quantize Strength" };
    juce::Slider quantStrSlider;

    juce::Label scaleLabel { {}, "Key & Scale" };
    juce::ComboBox rootBox;
    juce::ComboBox scaleBox;
    juce::TextButton detectKeyBtn { "Auto-Detect Key" };
    juce::ToggleButton snapScaleToggle { "Snap Notes to Scale" };

    juce::Label transposeLabel { {}, "Transpose" };
    juce::Slider transposeSlider;
    juce::TextButton applyPostBtn { "Apply Grid/Scale to Edits" };

    // --- Section 3: Live Real-Time Audio-to-MIDI Out ---
    juce::ToggleButton liveEnableToggle  { "Enable Live MIDI Out" };
    juce::ToggleButton liveMonitorToggle { "Monitor Preview Synth" };
    juce::ToggleButton liveBendToggle    { "Live Pitch Bend" };
    juce::Label liveGateLabel { {}, "Noise Gate (dB)" };
    juce::Slider liveGateSlider;
    juce::Label liveStabLabel { {}, "Pitch Stability" };
    juce::Slider liveStabSlider;
    LiveTunerMeter liveTuner;

    juce::Rectangle<int> card1Bounds;
    juce::Rectangle<int> card2Bounds;
    juce::Rectangle<int> card3Bounds;
};

class ControlSidebar : public juce::Component
{
public:
    explicit ControlSidebar(MidMakerAudioProcessor& proc);

    void paint(juce::Graphics& g) override;
    void resized() override;
    void refreshFromProcessor() { content.refreshFromProcessor(); }
    void refreshLiveMeter() { content.refreshLiveMeter(); }

private:
    juce::Viewport viewport;
    ControlSidebarContent content;
};

} // namespace midmaker
