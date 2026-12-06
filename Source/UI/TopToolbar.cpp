#include "TopToolbar.h"

namespace midmaker
{

//==============================================================================
MidiDragChip::MidiDragChip(MidMakerAudioProcessor& proc)
    : processor(proc)
{
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    setTooltip("Drag directly onto a DAW MIDI track or desktop folder!");
}

void MidiDragChip::paint(juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced(0.5f);
    const bool hasNotes = !processor.getNotes().empty();

    juce::ColourGradient grad(
        hasNotes ? Theme::accentBlue.withAlpha(hovered ? 0.95f : 0.80f) : Theme::bgCard,
        b.getX(), b.getY(),
        hasNotes ? Theme::accentPurple.withAlpha(hovered ? 0.95f : 0.80f) : Theme::bgCard,
        b.getRight(), b.getBottom(),
        false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(b, 6.0f);

    g.setColour(hasNotes ? Theme::accentCyan.withAlpha(0.7f) : Theme::border);
    g.drawRoundedRectangle(b, 6.0f, 1.0f);

    // 6-dot drag grip icon
    g.setColour(hasNotes ? juce::Colours::white.withAlpha(0.9f) : Theme::textMuted);
    const float gx = b.getX() + 10.0f;
    const float gy = b.getCentreY() - 4.5f;
    for (int col = 0; col < 2; ++col)
    {
        for (int row = 0; row < 3; ++row)
            g.fillEllipse(gx + col * 4.5f, gy + row * 4.0f, 2.2f, 2.2f);
    }

    g.setFont(juce::FontOptions(12.5f).withStyle("Bold"));
    g.drawText(hasNotes ? "Drag MIDI to DAW" : "No MIDI yet",
               b.withTrimmedLeft(22.0f).withTrimmedRight(6.0f),
               juce::Justification::centredLeft, false);
}

void MidiDragChip::mouseDrag(const juce::MouseEvent& e)
{
    if (draggingStarted || e.getDistanceFromDragStart() < 4)
        return;

    if (processor.getNotes().empty())
        return;

    draggingStarted = true;
    const auto tempMid = processor.exportMidiToTempFile();
    if (tempMid.existsAsFile())
    {
        juce::DragAndDropContainer::performExternalDragDropOfFiles(
            juce::StringArray { tempMid.getFullPathName() },
            false,
            this);
    }
}

//==============================================================================
TopToolbar::TopToolbar(MidMakerAudioProcessor& proc)
    : processor(proc), dragChip(proc)
{
    addAndMakeVisible(melodicModeBtn);
    melodicModeBtn.setColour(juce::TextButton::buttonOnColourId, Theme::accentBlue);
    melodicModeBtn.setTooltip("Melodic / Harmonic Mode: Spotify Basic Pitch polyphonic AI + Chord Detection + Circle of 5ths");
    melodicModeBtn.onClick = [this] {
        processor.setAnalysisMode(AnalysisMode::Melodic, true);
        refreshFromProcessor();
    };

    addAndMakeVisible(drumModeBtn);
    drumModeBtn.setColour(juce::TextButton::buttonOnColourId, Theme::accentAmber.darker(0.15f));
    drumModeBtn.setTooltip("Drum / Percussion Mode: Multi-band transient analyzer -> GM Drum Map (Kick, Snare, Hats, Toms, Cymbals)");
    drumModeBtn.onClick = [this] {
        processor.setAnalysisMode(AnalysisMode::Drums, true);
        refreshFromProcessor();
    };

    addAndMakeVisible(recordBtn);
    recordBtn.setTooltip("Record live audio from your mic or DAW track; click Stop to transcribe automatically.");
    recordBtn.setColour(juce::TextButton::buttonColourId, Theme::bgCard);
    recordBtn.setColour(juce::TextButton::buttonOnColourId, Theme::accentRed);
    recordBtn.onClick = [this] {
        if (processor.isRecording())
            processor.stopRecordingAndTranscribe();
        else
            processor.startRecording();
        refreshFromProcessor();
    };

    addAndMakeVisible(openBtn);
    openBtn.setTooltip("Open an audio file (WAV, MP3, FLAC, OGG, M4A, AIFF) to convert into editable MIDI.");
    openBtn.onClick = [this] {
        if (onOpenAudioClicked)
            onOpenAudioClicked();
    };

    addAndMakeVisible(playBtn);
    playBtn.setTooltip("Play / Stop synchronized audio & MIDI preview (Shortcut: Spacebar).");
    playBtn.setColour(juce::TextButton::buttonOnColourId, Theme::accentGreen);
    playBtn.onClick = [this] {
        processor.setPlaying(!processor.isPlaying());
        refreshFromProcessor();
    };

    addAndMakeVisible(loopBtn);
    loopBtn.setTooltip("Loop Playback: Repeats the song (or hold Shift + drag on the waveform to loop a specific section).");
    loopBtn.setClickingTogglesState(true);
    loopBtn.setToggleState(processor.isLoopEnabled(), juce::dontSendNotification);
    loopBtn.setColour(juce::TextButton::buttonOnColourId, Theme::accentBlue.withAlpha(0.75f));
    loopBtn.onClick = [this] {
        processor.setLoopEnabled(loopBtn.getToggleState());
    };

    addAndMakeVisible(undoBtn);
    undoBtn.setTooltip("Undo last note edit (Ctrl+Z).");
    undoBtn.onClick = [this] { processor.undo(); };
    addAndMakeVisible(redoBtn);
    redoBtn.setTooltip("Redo note edit (Ctrl+Y).");
    redoBtn.onClick = [this] { processor.redo(); };

    mixAudioLbl.setFont(juce::FontOptions(11.5f));
    mixAudioLbl.setColour(juce::Label::textColourId, Theme::textSecondary);
    mixAudioLbl.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(mixAudioLbl);

    mixSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    mixSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    mixSlider.setRange(0.0, 1.0, 0.01);
    mixSlider.setValue(processor.getAudioMidiMix(), juce::dontSendNotification);
    mixSlider.setTooltip("Audio / MIDI Mix: Left = hear original audio only, Center = hear both together to check accuracy, Right = hear transcribed MIDI synth/drums only.");
    mixSlider.onValueChange = [this] {
        processor.setAudioMidiMix(static_cast<float>(mixSlider.getValue()));
    };
    addAndMakeVisible(mixSlider);

    mixMidiLbl.setFont(juce::FontOptions(11.5f));
    mixMidiLbl.setColour(juce::Label::textColourId, Theme::accentCyan);
    mixMidiLbl.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(mixMidiLbl);

    addAndMakeVisible(dragChip);

    addAndMakeVisible(exportBtn);
    exportBtn.setTooltip("Save a standard .mid file (includes chord markers in Melodic mode, or GM Channel 10 in Drum mode).");
    exportBtn.setColour(juce::TextButton::buttonColourId, Theme::bgCardHover);
    exportBtn.onClick = [this] {
        if (onExportMidiClicked)
            onExportMidiClicked();
    };
}

void TopToolbar::paint(juce::Graphics& g)
{
    g.fillAll(Theme::bgPanel);

    // Bottom hairline
    g.setColour(Theme::border);
    g.fillRect(0, getHeight() - 1, getWidth(), 1);

    // Brand mark on left
    const auto brandArea = juce::Rectangle<float>(14.0f, 10.0f, 152.0f, 36.0f);
    juce::ColourGradient logoGrad(Theme::accentCyan, brandArea.getX(), brandArea.getY(),
                                  Theme::accentBlue, brandArea.getX() + 110.0f, brandArea.getBottom(), false);
    g.setGradientFill(logoGrad);
    g.setFont(juce::FontOptions(19.0f).withStyle("Bold"));
    g.drawText("MidMaker", brandArea.withHeight(20.0f), juce::Justification::centredLeft, false);

    g.setColour(processor.isDrumMode() ? Theme::accentAmber : Theme::textMuted);
    g.setFont(juce::FontOptions(10.0f).withStyle("Bold"));
    g.drawText(processor.isDrumMode() ? "DRUM / PERCUSSION MODE" : "BASIC PITCH AI STUDIO",
               brandArea.withTrimmedTop(20.0f), juce::Justification::centredLeft, false);

    // Status pill / progress bar at bottom-left or under transport
    if (cachedTranscribing)
    {
        const float barW = static_cast<float>(getWidth());
        g.setColour(Theme::bgRoot);
        g.fillRect(0.0f, static_cast<float>(getHeight() - 3), barW, 3.0f);
        juce::ColourGradient pg(Theme::accentBlue, 0.0f, 0.0f, Theme::accentCyan, barW, 0.0f, false);
        g.setGradientFill(pg);
        g.fillRect(0.0f, static_cast<float>(getHeight() - 3), barW * juce::jlimit(0.05f, 1.0f, cachedProgress), 3.0f);
    }
}

void TopToolbar::resized()
{
    auto area = getLocalBounds().reduced(12, 11);
    area.removeFromLeft(148); // Brand logo space

    melodicModeBtn.setBounds(area.removeFromLeft(66));
    area.removeFromLeft(3);
    drumModeBtn.setBounds(area.removeFromLeft(58));
    area.removeFromLeft(10);

    recordBtn.setBounds(area.removeFromLeft(78));
    area.removeFromLeft(5);
    openBtn.setBounds(area.removeFromLeft(82));
    area.removeFromLeft(10);

    playBtn.setBounds(area.removeFromLeft(60));
    area.removeFromLeft(5);
    loopBtn.setBounds(area.removeFromLeft(48));
    area.removeFromLeft(8);

    undoBtn.setBounds(area.removeFromLeft(46));
    area.removeFromLeft(4);
    redoBtn.setBounds(area.removeFromLeft(46));
    area.removeFromLeft(10);

    // Right side export controls
    exportBtn.setBounds(area.removeFromRight(84));
    area.removeFromRight(6);
    dragChip.setBounds(area.removeFromRight(132));
    area.removeFromRight(10);

    // Mix slider in remaining center space
    if (area.getWidth() >= 115)
    {
        const int mixWidth = std::min(175, area.getWidth());
        auto mixBox = area.withSizeKeepingCentre(mixWidth, area.getHeight());
        mixAudioLbl.setBounds(mixBox.removeFromLeft(36));
        mixMidiLbl.setBounds(mixBox.removeFromRight(32));
        mixSlider.setBounds(mixBox.reduced(2, 0));
    }
}

void TopToolbar::refreshFromProcessor()
{
    const bool drumMode = processor.isDrumMode();
    melodicModeBtn.setToggleState(!drumMode, juce::dontSendNotification);
    drumModeBtn.setToggleState(drumMode, juce::dontSendNotification);

    cachedTranscribing = processor.isTranscribing();
    cachedProgress = processor.getTranscriptionProgress();
    cachedRecording = processor.isRecording();
    cachedRecSec = processor.getRecordedDurationSec();
    cachedStatus = processor.getStatusText();

    recordBtn.setToggleState(cachedRecording, juce::dontSendNotification);
    recordBtn.setButtonText(cachedRecording
        ? ("Stop " + juce::String(cachedRecSec, 1) + "s")
        : "Record");

    const bool playing = processor.isPlaying();
    playBtn.setToggleState(playing, juce::dontSendNotification);
    playBtn.setButtonText(playing ? "Stop" : "Play");

    loopBtn.setToggleState(processor.isLoopEnabled(), juce::dontSendNotification);
    undoBtn.setEnabled(processor.canUndo());
    redoBtn.setEnabled(processor.canRedo());

    dragChip.repaint();
    repaint();
}

} // namespace midmaker
