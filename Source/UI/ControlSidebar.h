#pragma once

#include "../PluginProcessor.h"
#include "MidMakerLookAndFeel.h"
#include "CircleOfFifthsComponent.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace midmaker
{

class LiveTunerMeter : public juce::Component,
                       public juce::SettableTooltipClient
{
public:
    explicit LiveTunerMeter(MidMakerAudioProcessor& proc) : processor(proc)
    {
        setTooltip("Live Pitch Tuner: Shows the note you're singing or playing right now.\n"
                   "The dot shows tuning in 'cents' (100 cents = 1 piano key): center green = in tune, left = flat (low), right = sharp (high).");
    }

    void paint(juce::Graphics& g) override;

private:
    MidMakerAudioProcessor& processor;
};

// Live plain-English Music Theory Tip Box right beneath the Circle of 5ths
class TheoryGuideBox : public juce::Component
{
public:
    void setTip(const juce::String& newTitle, const juce::String& newBody)
    {
        title = newTitle;
        body = newBody;
        repaint();
    }

    void paint(juce::Graphics& g) override;

private:
    juce::String title;
    juce::String body;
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
    void pushDrumSettings();
    void pushPostProcessSettings();
    void pushLiveSettings();
    void updateModeVisibility();

    MidMakerAudioProcessor& processor;
    bool updatingFromProcessor = false;
    bool lastDrumMode = false;

    // --- Section 1A: Basic Pitch AI (Melodic Mode) ---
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

    // --- Section 1B: Drum / Percussion Engine (Drum Mode) ---
    juce::Label drumSensLabel { {}, "Transient Sensitivity" };
    juce::Slider drumSensSlider;
    juce::Label drumSpaceLabel { {}, "Min Hit Spacing (ms)" };
    juce::Slider drumSpaceSlider;
    juce::Label kickGainLabel { {}, "Kick Bias" };
    juce::Slider kickGainSlider;
    juce::Label snareGainLabel { {}, "Snare Bias" };
    juce::Slider snareGainSlider;
    juce::Label hatGainLabel { {}, "Hi-Hat Bias" };
    juce::Slider hatGainSlider;
    juce::ToggleButton drumKickToggle   { "Kick" };
    juce::ToggleButton drumSnareToggle  { "Snare" };
    juce::ToggleButton drumHatToggle    { "Hi-Hats" };
    juce::ToggleButton drumTomToggle    { "Toms" };
    juce::ToggleButton drumCymbalToggle { "Cymbals" };

    juce::TextButton resetEditsBtn     { "Reset Manual Edits" };

    // --- Section 2: Circle of 5ths, Key, Scale & Quantize ---
    CircleOfFifthsComponent circleOfFifths;
    TheoryGuideBox theoryGuideBox;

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
    juce::TextButton detectKeyBtn { "Auto-Detect Key & Chords" };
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
