#include "PianoRollComponent.h"

#include <algorithm>
#include <cmath>

namespace midmaker
{

namespace
{
bool isBlackKey(int midiNote) noexcept
{
    const int pc = ((midiNote % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

constexpr std::array<int, 9> kDrumLanes = {
    DrumNotes::Crash,
    DrumNotes::Ride,
    DrumNotes::OpenHat,
    DrumNotes::ClosedHat,
    DrumNotes::HighTom,
    DrumNotes::LowTom,
    DrumNotes::Clap,
    DrumNotes::Snare,
    DrumNotes::Kick
};
} // namespace

int PianoRollComponent::drumLaneIndexForMidi(int midiNote) noexcept
{
    for (int i = 0; i < static_cast<int>(kDrumLanes.size()); ++i)
        if (kDrumLanes[static_cast<size_t>(i)] == midiNote)
            return i;
    // Fallback nearest drum lane
    if (midiNote <= 37) return 8; // Kick
    if (midiNote <= 40) return 7; // Snare
    if (midiNote <= 44) return 3; // Closed HH
    if (midiNote <= 46) return 2; // Open HH
    if (midiNote <= 48) return 4; // High Tom
    return 0;                     // Crash
}

int PianoRollComponent::midiForDrumLaneIndex(int laneIndex) noexcept
{
    const int idx = std::clamp(laneIndex, 0, static_cast<int>(kDrumLanes.size()) - 1);
    return kDrumLanes[static_cast<size_t>(idx)];
}

juce::Colour PianoRollComponent::colorForDrumMidi(int midiNote)
{
    switch (midiNote)
    {
        case DrumNotes::Kick:      return Theme::accentRed;
        case DrumNotes::Snare:     return Theme::accentAmber;
        case DrumNotes::Clap:      return juce::Colour(0xfff97316);
        case DrumNotes::ClosedHat: return Theme::accentCyan;
        case DrumNotes::OpenHat:   return juce::Colour(0xff38bdf8);
        case DrumNotes::LowTom:    return Theme::accentPurple;
        case DrumNotes::HighTom:   return juce::Colour(0xffa78bfa);
        case DrumNotes::Crash:     return Theme::accentGreen;
        case DrumNotes::Ride:      return juce::Colour(0xff34d399);
        default:                   return Theme::accentBlue;
    }
}

PianoRollComponent::PianoRollComponent(MidMakerAudioProcessor& proc)
    : processor(proc)
{
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
    hScrollBar.setAutoHide(false);
    hScrollBar.addListener(this);
    addAndMakeVisible(hScrollBar);
}

int PianoRollComponent::topGridOffset() const noexcept
{
    return processor.isDrumMode() ? kRulerHeight : (kRulerHeight + kChordLaneHeight);
}

float PianoRollComponent::activeRowHeight() const noexcept
{
    if (!processor.isDrumMode())
        return rowHeight;
    const auto grid = getGridArea();
    return std::max(26.0f, static_cast<float>(grid.getHeight()) / static_cast<float>(kDrumLanes.size()));
}

juce::Rectangle<int> PianoRollComponent::getRulerArea() const
{
    return { kGutterWidth, 0, std::max(0, getWidth() - kGutterWidth), kRulerHeight };
}

juce::Rectangle<int> PianoRollComponent::getChordLaneArea() const
{
    if (processor.isDrumMode())
        return {};
    return { kGutterWidth, kRulerHeight, std::max(0, getWidth() - kGutterWidth), kChordLaneHeight };
}

juce::Rectangle<int> PianoRollComponent::getKeysArea() const
{
    const int top = topGridOffset();
    const int h = std::max(0, getHeight() - top - kVelocityLaneHeight - kHScrollHeight);
    return { 0, top, kGutterWidth, h };
}

juce::Rectangle<int> PianoRollComponent::getGridArea() const
{
    const int top = topGridOffset();
    const int h = std::max(0, getHeight() - top - kVelocityLaneHeight - kHScrollHeight);
    return { kGutterWidth, top, std::max(0, getWidth() - kGutterWidth), h };
}

juce::Rectangle<int> PianoRollComponent::getVelocityArea() const
{
    return { kGutterWidth, std::max(topGridOffset(), getHeight() - kVelocityLaneHeight - kHScrollHeight),
             std::max(0, getWidth() - kGutterWidth), kVelocityLaneHeight };
}

float PianoRollComponent::secToX(double sec) const noexcept
{
    return static_cast<float>(kGutterWidth) + static_cast<float>((sec - scrollSec) * pxPerSec);
}

double PianoRollComponent::xToSec(float x) const noexcept
{
    return std::max(0.0, scrollSec + static_cast<double>(x - static_cast<float>(kGutterWidth)) / pxPerSec);
}

float PianoRollComponent::midiToY(int midiNote) const noexcept
{
    const int top = topGridOffset();
    if (processor.isDrumMode())
    {
        const int lane = drumLaneIndexForMidi(midiNote);
        return static_cast<float>(top) + static_cast<float>(lane) * activeRowHeight();
    }
    const int rowFromTop = kMaxMidi - midiNote;
    return static_cast<float>(top) + static_cast<float>(rowFromTop) * rowHeight - scrollY;
}

int PianoRollComponent::yToMidi(float y) const noexcept
{
    const int top = topGridOffset();
    if (processor.isDrumMode())
    {
        const int lane = static_cast<int>(std::floor((y - static_cast<float>(top)) / activeRowHeight()));
        return midiForDrumLaneIndex(lane);
    }
    const float relY = (y - static_cast<float>(top)) + scrollY;
    const int rowFromTop = static_cast<int>(std::floor(relY / rowHeight));
    return std::clamp(kMaxMidi - rowFromTop, kMinMidi, kMaxMidi);
}

juce::Rectangle<float> PianoRollComponent::noteRect(const NoteEvent& n) const noexcept
{
    const float x = secToX(n.startSec);
    if (processor.isDrumMode())
    {
        const float rh = activeRowHeight();
        const float y = midiToY(n.midiNote) + 4.0f;
        const float h = std::max(14.0f, rh - 8.0f);
        const float w = std::max(16.0f, std::min(34.0f, static_cast<float>(n.durationSec * pxPerSec)));
        return { x - 2.0f, y, w, h };
    }
    const float w = std::max(6.0f, static_cast<float>(n.durationSec * pxPerSec));
    const float y = midiToY(n.midiNote) + 1.0f;
    const float h = std::max(4.0f, rowHeight - 2.0f);
    return { x, y, w, h };
}

void PianoRollComponent::clampScroll()
{
    const auto grid = getGridArea();
    const float totalGridH = static_cast<float>(kTotalKeys) * rowHeight;
    const float maxScrollY = std::max(0.0f, totalGridH - static_cast<float>(grid.getHeight()));
    scrollY = juce::jlimit(0.0f, maxScrollY, scrollY);

    const double totalDur = processor.getTotalTimelineDurationSec();
    const double visibleSec = static_cast<double>(std::max(1, grid.getWidth())) / pxPerSec;
    const double maxScrollSec = std::max(0.0, totalDur - visibleSec * 0.25);
    scrollSec = juce::jlimit(0.0, maxScrollSec, scrollSec);
    updateHorizontalScrollBar();
}

void PianoRollComponent::updateHorizontalScrollBar()
{
    const auto grid = getGridArea();
    const double totalDur = std::max(1.0, processor.getTotalTimelineDurationSec());
    const double visibleSec = static_cast<double>(std::max(1, grid.getWidth())) / pxPerSec;
    updatingScrollBar = true;
    hScrollBar.setRangeLimits(0.0, std::max(totalDur, visibleSec), juce::dontSendNotification);
    hScrollBar.setCurrentRange(scrollSec, visibleSec, juce::dontSendNotification);
    updatingScrollBar = false;
}

void PianoRollComponent::scrollBarMoved(juce::ScrollBar* sb, double newRangeStart)
{
    if (updatingScrollBar || sb != &hScrollBar)
        return;
    scrollSec = std::max(0.0, newRangeStart);
    notifyTimeView();
    repaint();
}

void PianoRollComponent::followPlayheadIfNeeded()
{
    if (!processor.isPlaying() || dragMode == DragMode::ScrubPlayhead)
        return;

    const auto grid = getGridArea();
    if (grid.getWidth() <= 0)
        return;

    const double playSec = processor.getPlayheadSec();
    const double visibleSec = static_cast<double>(grid.getWidth()) / pxPerSec;
    if (playSec < scrollSec || playSec > scrollSec + visibleSec * 0.92)
    {
        scrollSec = std::max(0.0, playSec - visibleSec * 0.15);
        clampScroll();
        notifyTimeView();
    }
}

void PianoRollComponent::notifyTimeView()
{
    if (onTimeViewChanged)
        onTimeViewChanged(pxPerSec, scrollSec, kGutterWidth);
}

void PianoRollComponent::syncFromProcessor(bool autoFramePitchAndTime)
{
    notes = processor.getNotes();
    chords = processor.getDetectedChords();
    if (autoFramePitchAndTime && !notes.empty())
        centerOnNotes();
    clampScroll();
    notifyTimeView();
    repaint();
}

void PianoRollComponent::centerOnNotes()
{
    const auto grid = getGridArea();
    if (grid.getHeight() <= 0 || grid.getWidth() <= 0)
        return;

    if (!notes.empty())
    {
        int sumMidi = 0;
        double maxEnd = 4.0;
        for (const auto& n : notes)
        {
            sumMidi += n.midiNote;
            maxEnd = std::max(maxEnd, n.endSec());
        }
        const int avgMidi = sumMidi / static_cast<int>(notes.size());
        const float targetRow = static_cast<float>(kMaxMidi - avgMidi) * rowHeight;
        scrollY = targetRow - static_cast<float>(grid.getHeight()) * 0.5f;

        const double totalDur = std::max(maxEnd + 0.5, processor.getAudioDurationSec());
        if (totalDur > 0.5 && totalDur < 60.0)
            pxPerSec = juce::jlimit(45.0, 260.0, static_cast<double>(grid.getWidth() - 24) / totalDur);
        scrollSec = 0.0;
    }
    else
    {
        // Default center on Middle C (60)
        const float targetRow = static_cast<float>(kMaxMidi - 60) * rowHeight;
        scrollY = targetRow - static_cast<float>(grid.getHeight()) * 0.5f;
    }
    clampScroll();
    notifyTimeView();
}

void PianoRollComponent::resized()
{
    hScrollBar.setBounds(kGutterWidth, std::max(0, getHeight() - kHScrollHeight),
                         std::max(0, getWidth() - kGutterWidth), kHScrollHeight);
    clampScroll();
    notifyTimeView();
}

int PianoRollComponent::hitTestNote(juce::Point<float> pos, bool& hitLeftEdge, bool& hitRightEdge) const
{
    hitLeftEdge = false;
    hitRightEdge = false;

    for (int i = static_cast<int>(notes.size()) - 1; i >= 0; --i)
    {
        const auto r = noteRect(notes[static_cast<size_t>(i)]);
        if (r.expanded(2.0f, 1.0f).contains(pos))
        {
            const float edgeZone = std::min(7.0f, r.getWidth() * 0.28f);
            if (pos.x <= r.getX() + edgeZone)
                hitLeftEdge = true;
            else if (pos.x >= r.getRight() - edgeZone)
                hitRightEdge = true;
            return i;
        }
    }
    return -1;
}

double PianoRollComponent::snapTimeIfEnabled(double sec) const
{
    const auto pp = processor.getPostProcessSettings();
    const double stepBeats = MusicTheory::quantizeStepBeats(pp.quantizeGrid);
    if (stepBeats <= 0.0)
        return std::max(0.0, sec);

    const double bpm = pp.syncToHostBpm ? processor.getHostBpm() : pp.bpm;
    const double stepSec = stepBeats * 60.0 / std::clamp(bpm, 20.0, 300.0);
    return std::max(0.0, std::round(sec / stepSec) * stepSec);
}

void PianoRollComponent::commitNotesToProcessor(bool pushUndo)
{
    processor.setEditedNotes(notes, pushUndo);
    repaint();
}

//==============================================================================
void PianoRollComponent::paint(juce::Graphics& g)
{
    g.fillAll(Theme::bgRoot);

    const bool drums = processor.isDrumMode();

    // Top-left corner cell
    g.setColour(Theme::bgPanel);
    g.fillRect(0, 0, kGutterWidth, topGridOffset());
    g.setColour(Theme::border);
    g.fillRect(0, kRulerHeight - 1, getWidth(), 1);
    if (!drums)
        g.fillRect(0, topGridOffset() - 1, getWidth(), 1);
    g.fillRect(kGutterWidth - 1, 0, 1, getHeight());

    g.setColour(drums ? Theme::accentAmber : Theme::textMuted);
    g.setFont(juce::FontOptions(10.0f).withStyle("Bold"));
    g.drawText(drums ? "DRUM KIT" : "TIME", 0, 0, kGutterWidth, kRulerHeight, juce::Justification::centred, false);

    if (!drums)
    {
        g.setColour(Theme::accentCyan);
        g.setFont(juce::FontOptions(9.5f).withStyle("Bold"));
        g.drawText("CHORDS", 0, kRulerHeight, kGutterWidth, kChordLaneHeight, juce::Justification::centred, false);
        drawChordLane(g, getChordLaneArea());
    }

    drawRuler(g, getRulerArea());
    if (drums)
        drawDrumLaneHeaders(g, getKeysArea());
    else
        drawPianoKeys(g, getKeysArea());
    drawGridAndNotes(g, getGridArea());
    drawVelocityLane(g, getVelocityArea());
}

void PianoRollComponent::drawChordLane(juce::Graphics& g, juce::Rectangle<int> area)
{
    if (area.isEmpty())
        return;

    g.saveState();
    g.reduceClipRegion(area);
    g.fillAll(Theme::bgRoot.brighter(0.04f));

    const double playSec = processor.getPlayheadSec();
    const bool playing = processor.isPlaying();

    if (chords.empty())
    {
        g.setColour(Theme::textMuted.withAlpha(0.65f));
        g.setFont(juce::FontOptions(10.5f));
        g.drawText("Chords auto-detected from polyphonic notes appear here (click a chord pill to audition)",
                   area.reduced(8, 0), juce::Justification::centredLeft, true);
        g.restoreState();
        return;
    }

    for (const auto& c : chords)
    {
        const float x0 = secToX(c.startSec);
        const float x1 = secToX(c.endSec);
        if (x1 < area.getX() || x0 > area.getRight())
            continue;

        const juce::Rectangle<float> pill(x0 + 1.5f, static_cast<float>(area.getY() + 2),
                                          std::max(24.0f, x1 - x0 - 3.0f),
                                          static_cast<float>(area.getHeight() - 4));
        const bool active = playing && playSec >= c.startSec && playSec <= c.endSec;

        // Color subtly tied to Circle of 5ths position
        const int fifthsIdx = MusicTheory::rootToFifthsIndex(c.isMinor ? MusicTheory::relativeMajorRoot(c.root) : c.root);
        const float hue = std::fmod(0.56f + static_cast<float>(fifthsIdx) / 12.0f, 1.0f);
        const juce::Colour pillCol = juce::Colour::fromHSV(hue, 0.55f, 0.72f, 1.0f);

        g.setColour(active ? Theme::accentAmber.withAlpha(0.88f) : pillCol.withAlpha(0.28f));
        g.fillRoundedRectangle(pill, 4.0f);
        g.setColour(active ? Theme::accentAmber : pillCol.withAlpha(0.80f));
        g.drawRoundedRectangle(pill, 4.0f, 1.0f);

        g.setColour(active ? Theme::bgRoot : Theme::textPrimary);
        g.setFont(juce::FontOptions(11.0f).withStyle("Bold"));
        const juce::String text = (pill.getWidth() >= 68.0f && !c.roman.empty())
            ? (juce::String(c.label) + "  " + juce::String(c.roman))
            : juce::String(c.label);
        g.drawText(text, pill.reduced(4.0f, 0.0f), juce::Justification::centred, true);
    }

    const float px = secToX(playSec);
    if (px >= area.getX() && px <= area.getRight())
    {
        g.setColour(Theme::accentAmber);
        g.fillRect(px - 1.0f, static_cast<float>(area.getY()), 2.0f, static_cast<float>(area.getHeight()));
    }

    g.restoreState();
}

void PianoRollComponent::drawDrumLaneHeaders(juce::Graphics& g, juce::Rectangle<int> area)
{
    g.saveState();
    g.reduceClipRegion(area);

    const float rh = activeRowHeight();
    const double playSec = processor.getPlayheadSec();
    const bool isPlaying = processor.isPlaying();

    for (int lane = 0; lane < static_cast<int>(kDrumLanes.size()); ++lane)
    {
        const int midi = kDrumLanes[static_cast<size_t>(lane)];
        const float y = static_cast<float>(area.getY()) + static_cast<float>(lane) * rh;
        const juce::Rectangle<float> cell(0.0f, y, static_cast<float>(kGutterWidth - 1), rh);
        const auto col = colorForDrumMidi(midi);

        bool active = (midi == auditionedKey);
        if (!active && isPlaying)
        {
            for (const auto& n : notes)
            {
                if (n.midiNote == midi && playSec >= n.startSec && playSec <= n.startSec + 0.09)
                {
                    active = true;
                    break;
                }
            }
        }

        g.setColour(active ? col.withAlpha(0.35f) : (lane % 2 == 0 ? Theme::bgPanel : Theme::bgCard.withAlpha(0.65f)));
        g.fillRect(cell);
        g.setColour(col);
        g.fillRect(0.0f, y + 2.0f, 4.0f, rh - 4.0f);

        g.setColour(Theme::border.withAlpha(0.55f));
        g.drawHorizontalLine(static_cast<int>(std::round(y + rh - 1.0f)), 0.0f, static_cast<float>(kGutterWidth - 1));

        g.setColour(active ? juce::Colours::white : Theme::textPrimary);
        g.setFont(juce::FontOptions(11.0f).withStyle("Bold"));
        g.drawText(MusicTheory::drumNoteName(midi),
                   cell.withTrimmedLeft(8.0f).withTrimmedRight(4.0f),
                   juce::Justification::centredLeft, true);
    }

    g.restoreState();
}

void PianoRollComponent::drawRuler(juce::Graphics& g, juce::Rectangle<int> area)
{
    g.saveState();
    g.reduceClipRegion(area);
    g.fillAll(Theme::bgPanel);

    const auto pp = processor.getPostProcessSettings();
    const double bpm = std::clamp(pp.syncToHostBpm ? processor.getHostBpm() : pp.bpm, 20.0, 300.0);
    const double secPerBeat = 60.0 / bpm;
    const double startSec = scrollSec;
    const double endSec = xToSec(static_cast<float>(area.getRight()));

    // Loop bracket highlight on ruler
    const auto [lStart, lEnd] = processor.getLoopRegion();
    if (processor.isLoopEnabled() && lEnd > lStart + 0.05)
    {
        const float lx0 = secToX(lStart);
        const float lx1 = secToX(lEnd);
        g.setColour(Theme::accentBlue.withAlpha(0.28f));
        g.fillRect(lx0, 0.0f, lx1 - lx0, 6.0f);
    }

    const int firstBeat = std::max(0, static_cast<int>(std::floor(startSec / secPerBeat)));
    const int lastBeat = static_cast<int>(std::ceil(endSec / secPerBeat)) + 1;

    g.setFont(juce::FontOptions(10.5f));
    for (int beat = firstBeat; beat <= lastBeat; ++beat)
    {
        const double t = static_cast<double>(beat) * secPerBeat;
        const float x = secToX(t);
        const bool isBar = (beat % 4) == 0;

        g.setColour(isBar ? Theme::borderBright : Theme::border.withAlpha(0.6f));
        g.drawVerticalLine(static_cast<int>(std::round(x)),
                           isBar ? 5.0f : 14.0f,
                           static_cast<float>(area.getBottom()));

        if (isBar)
        {
            const int barNum = (beat / 4) + 1;
            g.setColour(Theme::textSecondary);
            g.drawText(juce::String(barNum) + "  (" + juce::String(t, 1) + "s)",
                       static_cast<int>(x) + 4, 6, 72, 16,
                       juce::Justification::centredLeft, false);
        }
    }

    // Playhead triangle
    const float px = secToX(processor.getPlayheadSec());
    if (px >= area.getX() - 6 && px <= area.getRight() + 6)
    {
        juce::Path tri;
        tri.addTriangle(px - 6.0f, 2.0f, px + 6.0f, 2.0f, px, 13.0f);
        g.setColour(Theme::accentAmber);
        g.fillPath(tri);
    }

    g.restoreState();
}

void PianoRollComponent::drawPianoKeys(juce::Graphics& g, juce::Rectangle<int> area)
{
    g.saveState();
    g.reduceClipRegion(area);

    const double playSec = processor.getPlayheadSec();
    const bool isPlaying = processor.isPlaying();
    const int liveMidi = processor.getLiveDetectedMidiNote();

    for (int midi = kMinMidi; midi <= kMaxMidi; ++midi)
    {
        const float y = midiToY(midi);
        if (y + rowHeight < area.getY() || y > area.getBottom())
            continue;

        const bool black = isBlackKey(midi);
        bool active = (midi == auditionedKey) || (midi == liveMidi);
        if (!active && isPlaying)
        {
            for (const auto& n : notes)
            {
                if (n.midiNote == midi && playSec >= n.startSec && playSec <= n.endSec())
                {
                    active = true;
                    break;
                }
            }
        }

        const juce::Rectangle<float> keyRect(0.0f, y, static_cast<float>(kGutterWidth - 1), rowHeight);
        if (active)
            g.setColour(Theme::accentCyan);
        else
            g.setColour(black ? juce::Colour(0xff141923) : juce::Colour(0xffd8e0ec));
        g.fillRect(keyRect);

        // Subtle key divider
        g.setColour(Theme::bgRoot.withAlpha(0.65f));
        g.drawHorizontalLine(static_cast<int>(std::round(y + rowHeight - 1.0f)), 0.0f, static_cast<float>(kGutterWidth - 1));

        // Draw octave C labels (and hovered/active note names)
        const bool isC = (midi % 12) == 0;
        if (isC || active || rowHeight >= 18.0f)
        {
            g.setColour(active ? Theme::bgRoot : (black ? Theme::textSecondary : juce::Colour(0xff2b3548)));
            g.setFont(juce::FontOptions(isC ? 10.5f : 9.5f).withStyle(isC ? "Bold" : "Plain"));
            g.drawText(MusicTheory::midiNoteName(midi),
                       keyRect.reduced(5.0f, 0.0f),
                       juce::Justification::centredRight, false);
        }
    }

    g.restoreState();
}

void PianoRollComponent::drawGridAndNotes(juce::Graphics& g, juce::Rectangle<int> area)
{
    g.saveState();
    g.reduceClipRegion(area);

    const auto pp = processor.getPostProcessSettings();
    const bool drums = processor.isDrumMode();
    const bool showScaleHighlight = (!drums && pp.scaleType != ScaleType::Chromatic);

    // 1. Horizontal lanes (Drum lanes vs 88 Piano keys)
    if (drums)
    {
        const float rh = activeRowHeight();
        for (int lane = 0; lane < static_cast<int>(kDrumLanes.size()); ++lane)
        {
            const float y = static_cast<float>(area.getY()) + static_cast<float>(lane) * rh;
            g.setColour((lane % 2 == 0) ? juce::Colour(0xff0e131d) : juce::Colour(0xff121825));
            g.fillRect(static_cast<float>(area.getX()), y, static_cast<float>(area.getWidth()), rh);
            g.setColour(Theme::border.withAlpha(0.45f));
            g.drawHorizontalLine(static_cast<int>(std::round(y + rh - 1.0f)),
                                 static_cast<float>(area.getX()), static_cast<float>(area.getRight()));
        }
    }
    else
    {
        for (int midi = kMinMidi; midi <= kMaxMidi; ++midi)
        {
            const float y = midiToY(midi);
            if (y + rowHeight < area.getY() || y > area.getBottom())
                continue;

            const bool black = isBlackKey(midi);
            const bool inScale = !showScaleHighlight || MusicTheory::isNoteInScale(midi, pp.scaleRoot, pp.scaleType);

            juce::Colour rowCol = black ? juce::Colour(0xff0d1119) : juce::Colour(0xff111622);
            if (showScaleHighlight && inScale)
                rowCol = rowCol.interpolatedWith(Theme::accentBlue, 0.08f);
            if ((midi % 12) == 0)
                rowCol = rowCol.brighter(0.03f);

            g.setColour(rowCol);
            g.fillRect(static_cast<float>(area.getX()), y, static_cast<float>(area.getWidth()), rowHeight);

            g.setColour((midi % 12 == 0) ? Theme::border.withAlpha(0.75f) : Theme::border.withAlpha(0.24f));
            g.drawHorizontalLine(static_cast<int>(std::round(y + rowHeight - 1.0f)),
                                 static_cast<float>(area.getX()), static_cast<float>(area.getRight()));
        }
    }

    // 2. Vertical beat / subdivision lines
    const double bpm = std::clamp(pp.syncToHostBpm ? processor.getHostBpm() : pp.bpm, 20.0, 300.0);
    const double secPerBeat = 60.0 / bpm;
    const double startSec = scrollSec;
    const double endSec = xToSec(static_cast<float>(area.getRight()));

    double subBeats = MusicTheory::quantizeStepBeats(pp.quantizeGrid);
    if (subBeats <= 0.0)
        subBeats = 0.5;
    const double subSec = subBeats * secPerBeat;

    if (subSec * pxPerSec >= 10.0)
    {
        const int firstSub = std::max(0, static_cast<int>(std::floor(startSec / subSec)));
        const int lastSub = static_cast<int>(std::ceil(endSec / subSec)) + 1;
        g.setColour(Theme::border.withAlpha(0.18f));
        for (int s = firstSub; s <= lastSub; ++s)
        {
            const float x = secToX(static_cast<double>(s) * subSec);
            g.drawVerticalLine(static_cast<int>(std::round(x)), static_cast<float>(area.getY()), static_cast<float>(area.getBottom()));
        }
    }

    const int firstBeat = std::max(0, static_cast<int>(std::floor(startSec / secPerBeat)));
    const int lastBeat = static_cast<int>(std::ceil(endSec / secPerBeat)) + 1;
    for (int b = firstBeat; b <= lastBeat; ++b)
    {
        const float x = secToX(static_cast<double>(b) * secPerBeat);
        const bool isBar = (b % 4) == 0;
        g.setColour(isBar ? Theme::borderBright.withAlpha(0.65f) : Theme::border.withAlpha(0.35f));
        g.drawVerticalLine(static_cast<int>(std::round(x)), static_cast<float>(area.getY()), static_cast<float>(area.getBottom()));
    }

    // 3. Draw Note Events
    const double playSec = processor.getPlayheadSec();
    const bool isPlaying = processor.isPlaying();

    for (const auto& n : notes)
    {
        const auto r = noteRect(n);
        if (r.getRight() < area.getX() || r.getX() > area.getRight()
            || r.getBottom() < area.getY() || r.getY() > area.getBottom())
            continue;

        const bool activeNow = isPlaying && playSec >= n.startSec && playSec <= n.endSec();
        const float velShade = juce::jlimit(0.35f, 1.0f, n.velocity);

        if (drums)
        {
            const auto col = colorForDrumMidi(n.midiNote);
            const float cx = secToX(n.startSec) + 7.0f;
            const float cy = r.getCentreY();
            const float rad = std::min(r.getHeight() * 0.44f, 10.0f) * (0.65f + 0.35f * velShade);

            juce::Path diamond;
            diamond.startNewSubPath(cx, cy - rad);
            diamond.lineTo(cx + rad * 1.15f, cy);
            diamond.lineTo(cx, cy + rad);
            diamond.lineTo(cx - rad * 1.15f, cy);
            diamond.closeSubPath();

            g.setColour(activeNow ? juce::Colours::white : col.withAlpha(0.45f + 0.55f * velShade));
            g.fillPath(diamond);
            g.setColour(n.selected ? juce::Colours::white : col.brighter(0.3f));
            g.strokePath(diamond, juce::PathStrokeType(n.selected ? 2.0f : 1.1f));
            continue;
        }

        const juce::Colour baseLeft = Theme::accentBlue.interpolatedWith(Theme::accentCyan, velShade * 0.65f);
        const juce::Colour baseRight = Theme::accentPurple.interpolatedWith(Theme::accentCyan, velShade * 0.45f);
        juce::ColourGradient grad(
            activeNow ? baseLeft.brighter(0.35f) : baseLeft, r.getX(), r.getY(),
            activeNow ? baseRight.brighter(0.35f) : baseRight, r.getRight(), r.getBottom(),
            false);

        g.setGradientFill(grad);
        g.fillRoundedRectangle(r, 3.5f);

        // Pitch bend curve overlay if present
        if (n.pitchBends.size() >= 2 && r.getWidth() > 14.0f)
        {
            juce::Path bendPath;
            const float cy = r.getCentreY();
            for (size_t i = 0; i < n.pitchBends.size(); ++i)
            {
                const float frac = static_cast<float>(i) / static_cast<float>(n.pitchBends.size() - 1);
                const float bx = r.getX() + frac * r.getWidth();
                const float semiShift = static_cast<float>(n.pitchBends[i]) / 3.0f;
                const float by = cy - semiShift * rowHeight * 0.45f;
                if (i == 0)
                    bendPath.startNewSubPath(bx, by);
                else
                    bendPath.lineTo(bx, by);
            }
            g.setColour(juce::Colours::white.withAlpha(0.55f));
            g.strokePath(bendPath, juce::PathStrokeType(1.3f));
        }

        // Border
        g.setColour(n.selected ? juce::Colours::white : (activeNow ? Theme::accentAmber : Theme::bgRoot.withAlpha(0.75f)));
        g.drawRoundedRectangle(r, 3.5f, n.selected ? 1.8f : 1.0f);

        // Pitch text inside wider notes
        if (r.getWidth() >= 30.0f && r.getHeight() >= 10.0f)
        {
            g.setColour(Theme::bgRoot.withAlpha(0.92f));
            g.setFont(juce::FontOptions(std::min(11.0f, r.getHeight() - 1.5f)).withStyle("Bold"));
            g.drawText(MusicTheory::midiNoteName(n.midiNote),
                       r.reduced(4.0f, 0.0f),
                       juce::Justification::centredLeft, false);
        }
    }

    // 4. Marquee selection box
    if (dragMode == DragMode::MarqueeSelect && !marqueeRect.isEmpty())
    {
        g.setColour(Theme::accentCyan.withAlpha(0.14f));
        g.fillRect(marqueeRect);
        g.setColour(Theme::accentCyan.withAlpha(0.85f));
        g.drawRect(marqueeRect, 1.2f);
    }

    // 5. Playhead cursor
    const float playX = secToX(playSec);
    if (playX >= area.getX() && playX <= area.getRight())
    {
        g.setColour(Theme::accentAmber);
        g.fillRect(playX - 1.0f, static_cast<float>(area.getY()), 2.0f, static_cast<float>(area.getHeight()));
    }

    // Empty hint if no notes yet
    if (notes.empty())
    {
        g.setColour(Theme::textMuted.withAlpha(0.75f));
        g.setFont(juce::FontOptions(13.0f));
        g.drawText("Transcribed notes will appear here  |  Double-click anywhere to draw notes manually",
                   area, juce::Justification::centred, false);
    }

    g.restoreState();
}

void PianoRollComponent::drawVelocityLane(juce::Graphics& g, juce::Rectangle<int> area)
{
    // Left gutter label
    const juce::Rectangle<int> gutter(0, area.getY(), kGutterWidth, area.getHeight());
    g.setColour(Theme::bgPanel);
    g.fillRect(gutter);
    g.setColour(Theme::border);
    g.fillRect(0, area.getY(), getWidth(), 1);
    g.fillRect(kGutterWidth - 1, area.getY(), 1, area.getHeight());

    g.setColour(Theme::textMuted);
    g.setFont(juce::FontOptions(10.0f).withStyle("Bold"));
    g.drawText("VELOCITY", gutter.reduced(4), juce::Justification::centred, false);

    g.saveState();
    g.reduceClipRegion(area);
    g.fillAll(Theme::bgRoot.brighter(0.02f));

    // 50% velocity guide line
    const float midY = static_cast<float>(area.getY()) + static_cast<float>(area.getHeight()) * 0.5f;
    g.setColour(Theme::border.withAlpha(0.35f));
    g.drawHorizontalLine(static_cast<int>(midY), static_cast<float>(area.getX()), static_cast<float>(area.getRight()));

    const float laneTop = static_cast<float>(area.getY() + 8);
    const float laneBot = static_cast<float>(area.getBottom() - 4);
    const float laneH = std::max(8.0f, laneBot - laneTop);

    for (const auto& n : notes)
    {
        const float x = secToX(n.startSec);
        if (x < area.getX() - 4 || x > area.getRight() + 4)
            continue;

        const float vel = juce::jlimit(0.05f, 1.0f, n.velocity);
        const float topY = laneBot - vel * laneH;
        const auto col = n.selected ? Theme::accentAmber : Theme::accentCyan.interpolatedWith(Theme::accentBlue, 1.0f - vel);

        g.setColour(col.withAlpha(0.85f));
        g.fillRect(x - 1.5f, topY, 3.0f, laneBot - topY);
        g.fillEllipse(x - 3.5f, topY - 3.5f, 7.0f, 7.0f);
    }

    // Playhead
    const float playX = secToX(processor.getPlayheadSec());
    if (playX >= area.getX() && playX <= area.getRight())
    {
        g.setColour(Theme::accentAmber.withAlpha(0.8f));
        g.fillRect(playX - 0.75f, static_cast<float>(area.getY()), 1.5f, static_cast<float>(area.getHeight()));
    }

    g.restoreState();
}

//==============================================================================
void PianoRollComponent::mouseMove(const juce::MouseEvent& e)
{
    const bool drums = processor.isDrumMode();
    const auto pp = processor.getPostProcessSettings();
    const auto detKey = processor.getDetectedKey();
    const int activeRoot = (pp.scaleType != ScaleType::Chromatic) ? pp.scaleRoot : detKey.root;
    const ScaleType activeScale = (pp.scaleType != ScaleType::Chromatic) ? pp.scaleType : detKey.scale;

    if (!drums && getChordLaneArea().contains(e.getPosition()))
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        const double hoverSec = xToSec(e.position.x);
        for (const auto& c : chords)
        {
            if (hoverSec >= c.startSec && hoverSec <= c.endSec)
            {
                setTooltip(MusicTheory::describeChordEvent(c, activeRoot, activeScale));
                return;
            }
        }
        setTooltip("Chord Track: Automatically shows the chords detected in your audio. Hover any chord pill to learn its notes & mood, or click to hear it!");
        return;
    }

    if (getKeysArea().contains(e.getPosition()))
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        const int midi = yToMidi(e.position.y);
        if (drums)
        {
            juce::String desc;
            switch (midi)
            {
                case DrumNotes::Kick:      desc = "Kick (GM MIDI 36 / C1): Deep low-end bass drum pulse. Click to hear!"; break;
                case DrumNotes::Snare:     desc = "Snare (GM MIDI 38 / D1): Crisp backbeat crack on beats 2 & 4. Click to hear!"; break;
                case DrumNotes::Clap:      desc = "Clap (GM MIDI 39 / D#1): Snappy handclap layer. Click to hear!"; break;
                case DrumNotes::ClosedHat: desc = "Closed Hi-Hat (GM MIDI 42 / F#1): Tight rhythmic ticking (automatically stops Open HH). Click to hear!"; break;
                case DrumNotes::OpenHat:   desc = "Open Hi-Hat (GM MIDI 46 / A#1): Sizzling, sustained off-beat hat. Click to hear!"; break;
                case DrumNotes::LowTom:    desc = "Low Tom (GM MIDI 45 / A1): Deep resonant tom drum for fills. Click to hear!"; break;
                case DrumNotes::HighTom:   desc = "High Tom (GM MIDI 48 / C2): Higher pitched tom drum for fills. Click to hear!"; break;
                case DrumNotes::Crash:     desc = "Crash Cymbal (GM MIDI 49 / C#2): Explosive accent on bar 1 / chorus drops. Click to hear!"; break;
                case DrumNotes::Ride:      desc = "Ride Cymbal (GM MIDI 51 / D#2): Steady shimmering cymbal pulse. Click to hear!"; break;
                default:                   desc = MusicTheory::drumNoteName(midi) + " (Click to audition)"; break;
            }
            setTooltip(desc);
        }
        else
        {
            const juce::String name = MusicTheory::midiNoteName(midi);
            if (pp.scaleType != ScaleType::Chromatic)
            {
                const bool inScale = MusicTheory::isNoteInScale(midi, pp.scaleRoot, pp.scaleType);
                const juce::String keyLabel = MusicTheory::pitchClassName(pp.scaleRoot) + " " + MusicTheory::scaleName(pp.scaleType);
                setTooltip(name + (inScale
                    ? (" — IN SCALE (" + keyLabel + "): Safe note that sounds great in this key! Click to hear.")
                    : (" — OUTSIDE " + keyLabel + ": Adds tension/color (or enable 'Snap Notes to Scale' to auto-correct). Click to hear.")));
            }
            else
            {
                setTooltip("Piano Key " + name + " (MIDI " + juce::String(midi) + "): Click or drag vertically to hear notes.");
            }
        }
        return;
    }

    if (getGridArea().contains(e.getPosition()))
    {
        bool hitL = false, hitR = false;
        const int idx = hitTestNote(e.position, hitL, hitR);
        if (idx >= 0 && (hitL || hitR))
        {
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
            setTooltip("Drag left/right edge to make this note shorter or longer.");
        }
        else if (idx >= 0)
        {
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            const auto& n = notes[static_cast<size_t>(idx)];
            const juce::String nName = drums ? MusicTheory::drumNoteName(n.midiNote) : MusicTheory::midiNoteName(n.midiNote);
            setTooltip(nName + "  |  Velocity: " + juce::String(static_cast<int>(std::round(n.velocity * 100.0f)))
                       + "%  |  Drag to move, drag edges to resize, right-click to delete.");
        }
        else
        {
            setMouseCursor(juce::MouseCursor::NormalCursor);
            setTooltip(drums
                ? "Drum Grid: Double-click any lane to add a drum hit, drag hits to move, right-click to delete, Ctrl+Wheel to zoom."
                : "Piano Roll: Double-click to draw a note, drag to select multiple notes, right-click to delete, Ctrl+Wheel to zoom.");
        }
    }
    else if (getVelocityArea().contains(e.getPosition()))
    {
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        setTooltip("Velocity Lane (Loudness / Feel): Taller bars = harder, louder hits; shorter bars = softer ghost notes. Click & drag across bars to sculpt dynamics!");
    }
    else if (getRulerArea().contains(e.getPosition()))
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setTooltip("Time Ruler (Bars & Seconds): Click or drag to scrub playback position anywhere in your song.");
    }
    else
    {
        setMouseCursor(juce::MouseCursor::NormalCursor);
    }
}

void PianoRollComponent::mouseDown(const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    dragStartPos = e.position;
    dragMode = DragMode::None;
    dragAnchorIndex = -1;
    velocityDragDirty = false;

    // 1. Ruler scrub
    if (getRulerArea().contains(e.getPosition()))
    {
        dragMode = DragMode::ScrubPlayhead;
        processor.scrubToSec(xToSec(e.position.x));
        repaint();
        if (onPlayheadChanged)
            onPlayheadChanged();
        return;
    }

    // 1b. Chord strip click -> audition chord & move playhead there
    if (!processor.isDrumMode() && getChordLaneArea().contains(e.getPosition()))
    {
        const double clickSec = xToSec(e.position.x);
        for (const auto& c : chords)
        {
            if (clickSec >= c.startSec && clickSec <= c.endSec)
            {
                processor.setPlayheadSec(c.startSec);
                processor.auditionChord(c.root, c.isMinor, 0.72f);
                repaint();
                if (onPlayheadChanged)
                    onPlayheadChanged();
                return;
            }
        }
        return;
    }

    // 2. Piano keyboard audition
    if (getKeysArea().contains(e.getPosition()))
    {
        dragMode = DragMode::PianoKeyAudition;
        auditionedKey = yToMidi(e.position.y);
        processor.auditionNoteOn(auditionedKey, 0.85f);
        repaint();
        return;
    }

    // 3. Velocity lane edit
    if (getVelocityArea().contains(e.getPosition()))
    {
        dragMode = DragMode::EditVelocity;
        dragInitialNotes = notes;
        editVelocityAt(e.position);
        return;
    }

    // 4. Piano roll grid interactions
    if (!getGridArea().contains(e.getPosition()))
        return;

    bool hitL = false, hitR = false;
    const int idx = hitTestNote(e.position, hitL, hitR);

    // Right-click deletes note directly
    if (e.mods.isRightButtonDown())
    {
        if (idx >= 0)
        {
            notes.erase(notes.begin() + idx);
            commitNotesToProcessor(true);
        }
        return;
    }

    if (idx >= 0)
    {
        if (e.mods.isShiftDown())
        {
            notes[static_cast<size_t>(idx)].selected = !notes[static_cast<size_t>(idx)].selected;
        }
        else if (!notes[static_cast<size_t>(idx)].selected)
        {
            for (auto& n : notes)
                n.selected = false;
            notes[static_cast<size_t>(idx)].selected = true;
        }

        dragAnchorIndex = idx;
        dragInitialNotes = notes;
        if (hitL)
            dragMode = DragMode::ResizeNoteLeft;
        else if (hitR)
            dragMode = DragMode::ResizeNoteRight;
        else
            dragMode = DragMode::MoveNotes;

        lastDragAuditionMidi = notes[static_cast<size_t>(idx)].midiNote;
        processor.auditionNoteOn(lastDragAuditionMidi, notes[static_cast<size_t>(idx)].velocity);
        repaint();
    }
    else
    {
        if (!e.mods.isShiftDown())
        {
            for (auto& n : notes)
                n.selected = false;
        }
        dragMode = DragMode::MarqueeSelect;
        marqueeRect = { e.position.x, e.position.y, 0.0f, 0.0f };
        repaint();
    }
}

void PianoRollComponent::mouseDrag(const juce::MouseEvent& e)
{
    switch (dragMode)
    {
        case DragMode::ScrubPlayhead:
            processor.scrubToSec(xToSec(e.position.x));
            repaint();
            if (onPlayheadChanged)
                onPlayheadChanged();
            break;

        case DragMode::PianoKeyAudition:
        {
            const int newKey = yToMidi(e.position.y);
            if (newKey != auditionedKey)
            {
                if (auditionedKey >= 0)
                    processor.auditionNoteOff(auditionedKey);
                auditionedKey = newKey;
                processor.auditionNoteOn(auditionedKey, 0.85f);
                repaint();
            }
            break;
        }

        case DragMode::MoveNotes:
        {
            if (dragAnchorIndex < 0 || dragAnchorIndex >= static_cast<int>(dragInitialNotes.size()))
                break;

            const double deltaSec = static_cast<double>(e.position.x - dragStartPos.x) / pxPerSec;
            const auto pp = processor.getPostProcessSettings();
            const bool drums = processor.isDrumMode();
            const int deltaRow = drums
                ? static_cast<int>(std::round((e.position.y - dragStartPos.y) / activeRowHeight()))
                : static_cast<int>(std::round((dragStartPos.y - e.position.y) / rowHeight));

            for (size_t i = 0; i < notes.size() && i < dragInitialNotes.size(); ++i)
            {
                if (!dragInitialNotes[i].selected)
                    continue;
                double newStart = std::max(0.0, dragInitialNotes[i].startSec + deltaSec);
                if (!e.mods.isAltDown())
                    newStart = snapTimeIfEnabled(newStart);
                int newMidi = dragInitialNotes[i].midiNote;
                if (drums)
                {
                    const int startLane = drumLaneIndexForMidi(dragInitialNotes[i].midiNote);
                    newMidi = midiForDrumLaneIndex(startLane + deltaRow);
                }
                else
                {
                    newMidi = std::clamp(dragInitialNotes[i].midiNote + deltaRow, kMinMidi, kMaxMidi);
                    if (pp.snapToScale && pp.scaleType != ScaleType::Chromatic && !e.mods.isAltDown())
                        newMidi = MusicTheory::snapNoteToScale(newMidi, pp.scaleRoot, pp.scaleType);
                }

                notes[i].startSec = newStart;
                notes[i].midiNote = newMidi;
            }

            const int anchorMidi = notes[static_cast<size_t>(dragAnchorIndex)].midiNote;
            if (anchorMidi != lastDragAuditionMidi)
            {
                if (lastDragAuditionMidi >= 0)
                    processor.auditionNoteOff(lastDragAuditionMidi);
                lastDragAuditionMidi = anchorMidi;
                processor.auditionNoteOn(lastDragAuditionMidi, 0.8f);
            }
            repaint();
            break;
        }

        case DragMode::ResizeNoteRight:
        {
            const double deltaSec = static_cast<double>(e.position.x - dragStartPos.x) / pxPerSec;
            for (size_t i = 0; i < notes.size() && i < dragInitialNotes.size(); ++i)
            {
                if (!dragInitialNotes[i].selected)
                    continue;
                double newEnd = std::max(dragInitialNotes[i].startSec + 0.03, dragInitialNotes[i].endSec() + deltaSec);
                if (!e.mods.isAltDown())
                    newEnd = std::max(dragInitialNotes[i].startSec + 0.03, snapTimeIfEnabled(newEnd));
                notes[i].durationSec = std::max(0.03, newEnd - dragInitialNotes[i].startSec);
            }
            repaint();
            break;
        }

        case DragMode::ResizeNoteLeft:
        {
            const double deltaSec = static_cast<double>(e.position.x - dragStartPos.x) / pxPerSec;
            for (size_t i = 0; i < notes.size() && i < dragInitialNotes.size(); ++i)
            {
                if (!dragInitialNotes[i].selected)
                    continue;
                const double fixedEnd = dragInitialNotes[i].endSec();
                double newStart = std::clamp(dragInitialNotes[i].startSec + deltaSec, 0.0, fixedEnd - 0.03);
                if (!e.mods.isAltDown())
                    newStart = std::clamp(snapTimeIfEnabled(newStart), 0.0, fixedEnd - 0.03);
                notes[i].startSec = newStart;
                notes[i].durationSec = std::max(0.03, fixedEnd - newStart);
            }
            repaint();
            break;
        }

        case DragMode::MarqueeSelect:
        {
            marqueeRect = juce::Rectangle<float>::leftTopRightBottom(
                std::min(dragStartPos.x, e.position.x),
                std::min(dragStartPos.y, e.position.y),
                std::max(dragStartPos.x, e.position.x),
                std::max(dragStartPos.y, e.position.y));
            for (auto& n : notes)
                n.selected = marqueeRect.intersects(noteRect(n));
            repaint();
            break;
        }

        case DragMode::EditVelocity:
            editVelocityAt(e.position);
            break;

        case DragMode::None:
            break;
    }
}

void PianoRollComponent::mouseUp(const juce::MouseEvent&)
{
    if (auditionedKey >= 0)
    {
        processor.auditionNoteOff(auditionedKey);
        auditionedKey = -1;
    }
    if (lastDragAuditionMidi >= 0)
    {
        processor.auditionNoteOff(lastDragAuditionMidi);
        lastDragAuditionMidi = -1;
    }

    if (dragMode == DragMode::ScrubPlayhead)
    {
        processor.stopScrubbing();
    }
    else if (dragMode == DragMode::MoveNotes || dragMode == DragMode::ResizeNoteLeft || dragMode == DragMode::ResizeNoteRight)
    {
        commitNotesToProcessor(true);
    }
    else if (dragMode == DragMode::EditVelocity && velocityDragDirty)
    {
        commitNotesToProcessor(true);
    }

    dragMode = DragMode::None;
    marqueeRect = {};
    repaint();
}

void PianoRollComponent::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (!getGridArea().contains(e.getPosition()))
        return;

    bool hitL = false, hitR = false;
    const int idx = hitTestNote(e.position, hitL, hitR);
    if (idx >= 0)
        return;

    const auto pp = processor.getPostProcessSettings();
    const double bpm = std::clamp(pp.syncToHostBpm ? processor.getHostBpm() : pp.bpm, 20.0, 300.0);
    double stepBeats = MusicTheory::quantizeStepBeats(pp.quantizeGrid);
    if (stepBeats <= 0.0)
        stepBeats = 0.5;
    const double defaultDur = std::max(0.08, stepBeats * 60.0 / bpm);

    int midi = yToMidi(e.position.y);
    if (!processor.isDrumMode() && pp.snapToScale && pp.scaleType != ScaleType::Chromatic)
        midi = MusicTheory::snapNoteToScale(midi, pp.scaleRoot, pp.scaleType);

    for (auto& n : notes)
        n.selected = false;

    NoteEvent created;
    created.id = processor.allocateNoteId();
    created.midiNote = midi;
    created.startSec = snapTimeIfEnabled(xToSec(e.position.x));
    created.durationSec = processor.isDrumMode() ? 0.14 : defaultDur;
    created.velocity = 0.82f;
    created.amplitude = 0.82f;
    created.selected = true;
    notes.push_back(created);

    processor.auditionNoteOn(midi, 0.82f);
    juce::Timer::callAfterDelay(200, [safeThis = juce::Component::SafePointer<PianoRollComponent>(this), midi] {
        if (safeThis != nullptr)
            safeThis->processor.auditionNoteOff(midi);
    });

    commitNotesToProcessor(true);
}

void PianoRollComponent::editVelocityAt(juce::Point<float> pos)
{
    const auto area = getVelocityArea();
    const float laneTop = static_cast<float>(area.getY() + 8);
    const float laneBot = static_cast<float>(area.getBottom() - 4);
    const float newVel = juce::jlimit(0.08f, 1.0f, (laneBot - pos.y) / std::max(8.0f, laneBot - laneTop));

    bool anySelected = false;
    for (const auto& n : notes)
        if (n.selected) { anySelected = true; break; }

    for (auto& n : notes)
    {
        if (anySelected && !n.selected)
            continue;
        const float nx = secToX(n.startSec);
        if (std::abs(nx - pos.x) <= 14.0f)
        {
            n.velocity = newVel;
            velocityDragDirty = true;
        }
    }
    repaint();
}

void PianoRollComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCtrlDown())
    {
        // Horizontal zoom centered around mouse cursor
        const double anchorSec = xToSec(e.position.x);
        const double zoomFactor = (wheel.deltaY > 0.0f) ? 1.18 : (1.0 / 1.18);
        pxPerSec = juce::jlimit(25.0, 900.0, pxPerSec * zoomFactor);
        scrollSec = std::max(0.0, anchorSec - static_cast<double>(e.position.x - static_cast<float>(kGutterWidth)) / pxPerSec);
    }
    else if (e.mods.isAltDown())
    {
        // Vertical zoom
        const float factor = (wheel.deltaY > 0.0f) ? 1.12f : (1.0f / 1.12f);
        rowHeight = juce::jlimit(8.0f, 34.0f, rowHeight * factor);
    }
    else if (e.mods.isShiftDown() || std::abs(wheel.deltaX) > std::abs(wheel.deltaY))
    {
        const float delta = (std::abs(wheel.deltaX) > 0.001f) ? wheel.deltaX : wheel.deltaY;
        scrollSec -= static_cast<double>(delta) * (240.0 / pxPerSec);
    }
    else
    {
        scrollY -= wheel.deltaY * 120.0f;
    }

    clampScroll();
    notifyTimeView();
    repaint();
}

bool PianoRollComponent::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey)
    {
        processor.setPlaying(!processor.isPlaying());
        return true;
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        const size_t before = notes.size();
        notes.erase(std::remove_if(notes.begin(), notes.end(), [](const NoteEvent& n) { return n.selected; }), notes.end());
        if (notes.size() != before)
            commitNotesToProcessor(true);
        return true;
    }
    if (key == juce::KeyPress('z', juce::ModifierKeys::ctrlModifier, 0))
    {
        processor.undo();
        return true;
    }
    if (key == juce::KeyPress('y', juce::ModifierKeys::ctrlModifier, 0)
        || key == juce::KeyPress('z', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier, 0))
    {
        processor.redo();
        return true;
    }
    if (key == juce::KeyPress('a', juce::ModifierKeys::ctrlModifier, 0))
    {
        for (auto& n : notes)
            n.selected = true;
        repaint();
        return true;
    }
    if (key.getKeyCode() == juce::KeyPress::upKey || key.getKeyCode() == juce::KeyPress::downKey)
    {
        const int step = (key.getKeyCode() == juce::KeyPress::upKey ? 1 : -1)
                       * (key.getModifiers().isShiftDown() ? 12 : 1);
        bool moved = false;
        for (auto& n : notes)
        {
            if (n.selected)
            {
                n.midiNote = std::clamp(n.midiNote + step, kMinMidi, kMaxMidi);
                moved = true;
            }
        }
        if (moved)
            commitNotesToProcessor(true);
        return moved;
    }
    return false;
}

} // namespace midmaker
