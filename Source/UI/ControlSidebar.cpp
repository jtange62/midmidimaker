#include "ControlSidebar.h"

#include <cmath>

namespace midmaker
{

//==============================================================================
void LiveTunerMeter::paint(juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour(Theme::bgRoot);
    g.fillRoundedRectangle(b, 6.0f);
    g.setColour(Theme::border);
    g.drawRoundedRectangle(b, 6.0f, 1.0f);

    const int midi = processor.getLiveDetectedMidiNote();
    const float cents = processor.getLiveDetectedCents();
    const float freq = processor.getLiveDetectedFreq();
    const float db = processor.getInputLevelDb();

    // Left: note name readout
    auto left = b.removeFromLeft(88.0f).reduced(6.0f, 4.0f);
    g.setColour(midi >= 0 ? Theme::accentGreen : Theme::textMuted);
    g.setFont(juce::FontOptions(19.0f).withStyle("Bold"));
    g.drawText(midi >= 0 ? MusicTheory::midiNoteName(midi) : "--",
               left.withHeight(22.0f), juce::Justification::centred, false);

    g.setColour(Theme::textSecondary);
    g.setFont(juce::FontOptions(10.0f));
    const juce::String sub = (midi >= 0)
        ? (juce::String(freq, 1) + " Hz  " + (cents >= 0 ? "+" : "") + juce::String(static_cast<int>(std::round(cents))) + "c")
        : (juce::String(static_cast<int>(std::round(db))) + " dB");
    g.drawText(sub, left.withTrimmedTop(22.0f), juce::Justification::centred, false);

    // Right: cents tuning bar + input level meter
    auto right = b.reduced(8.0f, 8.0f);
    auto centsBar = right.removeFromTop(14.0f);
    g.setColour(Theme::bgCard);
    g.fillRoundedRectangle(centsBar, 4.0f);

    const float cx = centsBar.getCentreX();
    g.setColour(Theme::borderBright);
    g.fillRect(cx - 0.75f, centsBar.getY(), 1.5f, centsBar.getHeight());

    if (midi >= 0)
    {
        const float norm = juce::jlimit(-1.0f, 1.0f, cents / 50.0f);
        const float dotX = cx + norm * (centsBar.getWidth() * 0.44f);
        const bool inTune = std::abs(cents) < 12.0f;
        g.setColour(inTune ? Theme::accentGreen : Theme::accentAmber);
        g.fillEllipse(dotX - 4.5f, centsBar.getCentreY() - 4.5f, 9.0f, 9.0f);
    }

    right.removeFromTop(6.0f);
    auto lvlBar = right.removeFromTop(8.0f);
    g.setColour(Theme::bgCard);
    g.fillRoundedRectangle(lvlBar, 3.0f);
    const float lvlNorm = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
    g.setColour(lvlNorm > 0.85f ? Theme::accentRed : Theme::accentCyan);
    g.fillRoundedRectangle(lvlBar.withWidth(lvlBar.getWidth() * lvlNorm), 3.0f);
}

//==============================================================================
ControlSidebarContent::ControlSidebarContent(MidMakerAudioProcessor& proc)
    : processor(proc), liveTuner(proc)
{
    auto styleLabel = [this](juce::Label& l) {
        l.setFont(juce::FontOptions(11.5f));
        l.setColour(juce::Label::textColourId, Theme::textSecondary);
        addAndMakeVisible(l);
    };

    auto styleSlider = [this](juce::Slider& s, double minV, double maxV, double step, const juce::String& suffix = {}) {
        s.setSliderStyle(juce::Slider::LinearHorizontal);
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 20);
        s.setRange(minV, maxV, step);
        if (suffix.isNotEmpty())
            s.setTextValueSuffix(suffix);
        addAndMakeVisible(s);
    };

    // --- Section 1: Basic Pitch AI ---
    styleLabel(onsetLabel);
    styleSlider(onsetSlider, 0.05, 0.95, 0.01);
    onsetSlider.onValueChange = [this] { pushTranscriptionSettings(); };

    styleLabel(frameLabel);
    styleSlider(frameSlider, 0.05, 0.95, 0.01);
    frameSlider.onValueChange = [this] { pushTranscriptionSettings(); };

    styleLabel(minLenLabel);
    styleSlider(minLenSlider, 30.0, 600.0, 5.0, " ms");
    minLenSlider.onValueChange = [this] { pushTranscriptionSettings(); };

    styleLabel(rangeLabel);
    for (int m = 21; m <= 108; ++m)
    {
        minNoteBox.addItem(MusicTheory::midiNoteName(m), m);
        maxNoteBox.addItem(MusicTheory::midiNoteName(m), m);
    }
    minNoteBox.onChange = [this] { pushTranscriptionSettings(); };
    maxNoteBox.onChange = [this] { pushTranscriptionSettings(); };
    addAndMakeVisible(minNoteBox);
    addAndMakeVisible(maxNoteBox);

    pitchBendToggle.onClick = [this] { pushTranscriptionSettings(); };
    melodiaToggle.onClick = [this] { pushTranscriptionSettings(); };
    addAndMakeVisible(pitchBendToggle);
    addAndMakeVisible(melodiaToggle);

    resetEditsBtn.onClick = [this] { processor.resetEditsToRawDecoded(); };
    addAndMakeVisible(resetEditsBtn);

    // --- Section 2: Key, Scale & Quantize ---
    styleLabel(bpmLabel);
    styleSlider(bpmSlider, 40.0, 240.0, 0.5);
    bpmSlider.onValueChange = [this] { pushPostProcessSettings(); };
    syncBpmToggle.onClick = [this] { pushPostProcessSettings(); };
    addAndMakeVisible(syncBpmToggle);

    styleLabel(quantLabel);
    for (int i = 0; i <= static_cast<int>(QuantizeGrid::SixteenthTriplet); ++i)
        quantGridBox.addItem(MusicTheory::quantizeGridName(static_cast<QuantizeGrid>(i)), i + 1);
    quantGridBox.onChange = [this] { pushPostProcessSettings(); };
    addAndMakeVisible(quantGridBox);

    styleLabel(quantStrLabel);
    styleSlider(quantStrSlider, 0.0, 100.0, 1.0, "%");
    quantStrSlider.onValueChange = [this] { pushPostProcessSettings(); };

    styleLabel(scaleLabel);
    for (int r = 0; r < 12; ++r)
        rootBox.addItem(MusicTheory::pitchClassName(r), r + 1);
    for (int s = 0; s <= static_cast<int>(ScaleType::HarmonicMinor); ++s)
        scaleBox.addItem(MusicTheory::scaleName(static_cast<ScaleType>(s)), s + 1);
    rootBox.onChange = [this] { pushPostProcessSettings(); };
    scaleBox.onChange = [this] { pushPostProcessSettings(); };
    addAndMakeVisible(rootBox);
    addAndMakeVisible(scaleBox);

    detectKeyBtn.setColour(juce::TextButton::buttonColourId, Theme::accentBlue.withAlpha(0.30f));
    detectKeyBtn.onClick = [this] {
        processor.autoDetectAndApplyKey(true);
        refreshFromProcessor();
    };
    addAndMakeVisible(detectKeyBtn);

    snapScaleToggle.onClick = [this] { pushPostProcessSettings(); };
    addAndMakeVisible(snapScaleToggle);

    styleLabel(transposeLabel);
    styleSlider(transposeSlider, -24.0, 24.0, 1.0, " st");
    transposeSlider.onValueChange = [this] { pushPostProcessSettings(); };

    applyPostBtn.onClick = [this] { processor.applyPostProcessingToEditedNotes(); };
    addAndMakeVisible(applyPostBtn);

    // --- Section 3: Live Audio-to-MIDI Out ---
    liveEnableToggle.setColour(juce::ToggleButton::tickColourId, Theme::accentGreen);
    liveEnableToggle.onClick = [this] { pushLiveSettings(); };
    liveMonitorToggle.onClick = [this] { pushLiveSettings(); };
    liveBendToggle.onClick = [this] { pushLiveSettings(); };
    addAndMakeVisible(liveEnableToggle);
    addAndMakeVisible(liveMonitorToggle);
    addAndMakeVisible(liveBendToggle);

    styleLabel(liveGateLabel);
    styleSlider(liveGateSlider, -60.0, -6.0, 1.0, " dB");
    liveGateSlider.onValueChange = [this] { pushLiveSettings(); };

    styleLabel(liveStabLabel);
    styleSlider(liveStabSlider, 1.0, 6.0, 1.0);
    liveStabSlider.onValueChange = [this] { pushLiveSettings(); };

    addAndMakeVisible(liveTuner);

    refreshFromProcessor();
}

void ControlSidebarContent::paint(juce::Graphics& g)
{
    g.fillAll(Theme::bgPanel);

    auto drawCard = [&g](juce::Rectangle<int> bounds, const juce::String& title, juce::Colour accent) {
        auto rf = bounds.toFloat();
        g.setColour(Theme::bgCard);
        g.fillRoundedRectangle(rf, 8.0f);
        g.setColour(Theme::border);
        g.drawRoundedRectangle(rf, 8.0f, 1.0f);

        // Accent dot + card title
        g.setColour(accent);
        g.fillEllipse(rf.getX() + 12.0f, rf.getY() + 12.0f, 7.0f, 7.0f);
        g.setColour(Theme::textPrimary);
        g.setFont(juce::FontOptions(12.5f).withStyle("Bold"));
        g.drawText(title, static_cast<int>(rf.getX() + 25.0f), static_cast<int>(rf.getY() + 6.0f),
                   bounds.getWidth() - 32, 20, juce::Justification::centredLeft, false);
    };

    drawCard(card1Bounds, "BASIC PITCH AI", Theme::accentCyan);
    drawCard(card2Bounds, "KEY, SCALE & QUANTIZE", Theme::accentBlue);
    drawCard(card3Bounds, "LIVE MIDI OUT (REAL-TIME)", Theme::accentGreen);
}

void ControlSidebarContent::resized()
{
    const int pad = 10;
    const int w = getWidth() - pad * 2;
    int y = pad;

    auto layoutSliderRow = [&](juce::Label& lbl, juce::Slider& s, int x, int rowW, int& cy) {
        lbl.setBounds(x, cy, rowW, 16);
        cy += 16;
        s.setBounds(x, cy, rowW, 22);
        cy += 26;
    };

    // --- Card 1: Basic Pitch AI ---
    const int c1Top = y;
    int cy = c1Top + 32;
    const int ix = pad + 10;
    const int iw = w - 20;

    layoutSliderRow(onsetLabel, onsetSlider, ix, iw, cy);
    layoutSliderRow(frameLabel, frameSlider, ix, iw, cy);
    layoutSliderRow(minLenLabel, minLenSlider, ix, iw, cy);

    rangeLabel.setBounds(ix, cy, iw, 16);
    cy += 18;
    minNoteBox.setBounds(ix, cy, (iw - 8) / 2, 24);
    maxNoteBox.setBounds(ix + (iw - 8) / 2 + 8, cy, (iw - 8) / 2, 24);
    cy += 30;

    pitchBendToggle.setBounds(ix, cy, iw, 22);
    cy += 24;
    melodiaToggle.setBounds(ix, cy, iw, 22);
    cy += 26;
    resetEditsBtn.setBounds(ix, cy, iw, 24);
    cy += 34;

    card1Bounds = { pad, c1Top, w, cy - c1Top };
    y = card1Bounds.getBottom() + 10;

    // --- Card 2: Key, Scale & Quantize ---
    const int c2Top = y;
    cy = c2Top + 32;

    bpmLabel.setBounds(ix, cy, iw - 92, 16);
    syncBpmToggle.setBounds(ix + iw - 92, cy - 2, 92, 20);
    cy += 18;
    bpmSlider.setBounds(ix, cy, iw, 22);
    cy += 28;

    quantLabel.setBounds(ix, cy, iw, 16);
    cy += 18;
    quantGridBox.setBounds(ix, cy, iw, 24);
    cy += 28;
    layoutSliderRow(quantStrLabel, quantStrSlider, ix, iw, cy);

    scaleLabel.setBounds(ix, cy, iw, 16);
    cy += 18;
    rootBox.setBounds(ix, cy, 62, 24);
    scaleBox.setBounds(ix + 68, cy, iw - 68, 24);
    cy += 30;

    detectKeyBtn.setBounds(ix, cy, iw, 26);
    cy += 30;
    snapScaleToggle.setBounds(ix, cy, iw, 22);
    cy += 26;

    layoutSliderRow(transposeLabel, transposeSlider, ix, iw, cy);
    applyPostBtn.setBounds(ix, cy, iw, 24);
    cy += 34;

    card2Bounds = { pad, c2Top, w, cy - c2Top };
    y = card2Bounds.getBottom() + 10;

    // --- Card 3: Live Real-Time Audio-to-MIDI Out ---
    const int c3Top = y;
    cy = c3Top + 32;

    liveEnableToggle.setBounds(ix, cy, iw, 24);
    cy += 26;
    liveMonitorToggle.setBounds(ix, cy, iw, 22);
    cy += 24;
    liveBendToggle.setBounds(ix, cy, iw, 22);
    cy += 26;

    layoutSliderRow(liveGateLabel, liveGateSlider, ix, iw, cy);
    layoutSliderRow(liveStabLabel, liveStabSlider, ix, iw, cy);

    liveTuner.setBounds(ix, cy, iw, 48);
    cy += 58;

    card3Bounds = { pad, c3Top, w, cy - c3Top };
    y = card3Bounds.getBottom() + pad;

    if (getHeight() != y)
        setSize(getWidth(), y);
}

void ControlSidebarContent::pushTranscriptionSettings()
{
    if (updatingFromProcessor)
        return;

    TranscriptionSettings s = processor.getTranscriptionSettings();
    s.onsetThreshold = static_cast<float>(onsetSlider.getValue());
    s.frameThreshold = static_cast<float>(frameSlider.getValue());
    s.minNoteLengthMs = static_cast<float>(minLenSlider.getValue());
    s.minMidiNote = std::clamp(minNoteBox.getSelectedId(), 21, 108);
    s.maxMidiNote = std::clamp(maxNoteBox.getSelectedId(), s.minMidiNote, 108);
    s.includePitchBends = pitchBendToggle.getToggleState();
    s.melodiaTrick = melodiaToggle.getToggleState();
    processor.setTranscriptionSettings(s, true);
}

void ControlSidebarContent::pushPostProcessSettings()
{
    if (updatingFromProcessor)
        return;

    PostProcessSettings pp = processor.getPostProcessSettings();
    pp.bpm = bpmSlider.getValue();
    pp.syncToHostBpm = syncBpmToggle.getToggleState();
    pp.quantizeGrid = static_cast<QuantizeGrid>(std::max(0, quantGridBox.getSelectedId() - 1));
    pp.quantizeStrength = static_cast<float>(quantStrSlider.getValue() * 0.01);
    pp.scaleRoot = std::clamp(rootBox.getSelectedId() - 1, 0, 11);
    pp.scaleType = static_cast<ScaleType>(std::max(0, scaleBox.getSelectedId() - 1));
    pp.snapToScale = snapScaleToggle.getToggleState();
    pp.transposeSemitones = static_cast<int>(std::round(transposeSlider.getValue()));

    bpmSlider.setEnabled(!pp.syncToHostBpm);
    processor.setPostProcessSettings(pp, true);

    // Mirror key/scale snap to Live MIDI tracker too
    LiveMidiSettings ls = processor.getLiveMidiSettings();
    ls.snapToScale = pp.snapToScale;
    ls.scaleRoot = pp.scaleRoot;
    ls.scaleType = pp.scaleType;
    processor.setLiveMidiSettings(ls);
}

void ControlSidebarContent::pushLiveSettings()
{
    if (updatingFromProcessor)
        return;

    LiveMidiSettings ls = processor.getLiveMidiSettings();
    ls.enabled = liveEnableToggle.getToggleState();
    ls.monitorSynth = liveMonitorToggle.getToggleState();
    ls.sendPitchBend = liveBendToggle.getToggleState();
    ls.gateThresholdDb = static_cast<float>(liveGateSlider.getValue());
    ls.stabilityFrames = static_cast<int>(std::round(liveStabSlider.getValue()));
    processor.setLiveMidiSettings(ls);
}

void ControlSidebarContent::refreshFromProcessor()
{
    updatingFromProcessor = true;

    const auto ts = processor.getTranscriptionSettings();
    onsetSlider.setValue(ts.onsetThreshold, juce::dontSendNotification);
    frameSlider.setValue(ts.frameThreshold, juce::dontSendNotification);
    minLenSlider.setValue(ts.minNoteLengthMs, juce::dontSendNotification);
    minNoteBox.setSelectedId(ts.minMidiNote, juce::dontSendNotification);
    maxNoteBox.setSelectedId(ts.maxMidiNote, juce::dontSendNotification);
    pitchBendToggle.setToggleState(ts.includePitchBends, juce::dontSendNotification);
    melodiaToggle.setToggleState(ts.melodiaTrick, juce::dontSendNotification);

    const auto pp = processor.getPostProcessSettings();
    bpmSlider.setValue(pp.syncToHostBpm ? processor.getHostBpm() : pp.bpm, juce::dontSendNotification);
    bpmSlider.setEnabled(!pp.syncToHostBpm);
    syncBpmToggle.setToggleState(pp.syncToHostBpm, juce::dontSendNotification);
    quantGridBox.setSelectedId(static_cast<int>(pp.quantizeGrid) + 1, juce::dontSendNotification);
    quantStrSlider.setValue(pp.quantizeStrength * 100.0, juce::dontSendNotification);
    rootBox.setSelectedId(pp.scaleRoot + 1, juce::dontSendNotification);
    scaleBox.setSelectedId(static_cast<int>(pp.scaleType) + 1, juce::dontSendNotification);
    snapScaleToggle.setToggleState(pp.snapToScale, juce::dontSendNotification);
    transposeSlider.setValue(pp.transposeSemitones, juce::dontSendNotification);

    const auto ls = processor.getLiveMidiSettings();
    liveEnableToggle.setToggleState(ls.enabled, juce::dontSendNotification);
    liveMonitorToggle.setToggleState(ls.monitorSynth, juce::dontSendNotification);
    liveBendToggle.setToggleState(ls.sendPitchBend, juce::dontSendNotification);
    liveGateSlider.setValue(ls.gateThresholdDb, juce::dontSendNotification);
    liveStabSlider.setValue(ls.stabilityFrames, juce::dontSendNotification);

    updatingFromProcessor = false;
    liveTuner.repaint();
}

void ControlSidebarContent::refreshLiveMeter()
{
    liveTuner.repaint();
}

//==============================================================================
ControlSidebar::ControlSidebar(MidMakerAudioProcessor& proc)
    : content(proc)
{
    viewport.setViewedComponent(&content, false);
    viewport.setScrollBarsShown(true, false);
    addAndMakeVisible(viewport);
}

void ControlSidebar::paint(juce::Graphics& g)
{
    g.fillAll(Theme::bgPanel);
    g.setColour(Theme::border);
    g.fillRect(0, 0, 1, getHeight());
}

void ControlSidebar::resized()
{
    auto area = getLocalBounds().withTrimmedLeft(1);
    viewport.setBounds(area);
    const int contentW = std::max(200, area.getWidth() - viewport.getScrollBarThickness());
    content.setSize(contentW, std::max(content.getHeight(), area.getHeight()));
    content.resized();
}

} // namespace midmaker
