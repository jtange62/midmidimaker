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
} // namespace

PianoRollComponent::PianoRollComponent(MidMakerAudioProcessor& proc)
    : processor(proc)
{
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
    hScrollBar.setAutoHide(false);
    hScrollBar.addListener(this);
    addAndMakeVisible(hScrollBar);
}

juce::Rectangle<int> PianoRollComponent::getRulerArea() const
{
    return { kGutterWidth, 0, std::max(0, getWidth() - kGutterWidth), kRulerHeight };
}

juce::Rectangle<int> PianoRollComponent::getKeysArea() const
{
    const int h = std::max(0, getHeight() - kRulerHeight - kVelocityLaneHeight - kHScrollHeight);
    return { 0, kRulerHeight, kGutterWidth, h };
}

juce::Rectangle<int> PianoRollComponent::getGridArea() const
{
    const int h = std::max(0, getHeight() - kRulerHeight - kVelocityLaneHeight - kHScrollHeight);
    return { kGutterWidth, kRulerHeight, std::max(0, getWidth() - kGutterWidth), h };
}

juce::Rectangle<int> PianoRollComponent::getVelocityArea() const
{
    return { kGutterWidth, std::max(kRulerHeight, getHeight() - kVelocityLaneHeight - kHScrollHeight),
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
    const int rowFromTop = kMaxMidi - midiNote;
    return static_cast<float>(kRulerHeight) + static_cast<float>(rowFromTop) * rowHeight - scrollY;
}

int PianoRollComponent::yToMidi(float y) const noexcept
{
    const float relY = (y - static_cast<float>(kRulerHeight)) + scrollY;
    const int rowFromTop = static_cast<int>(std::floor(relY / rowHeight));
    return std::clamp(kMaxMidi - rowFromTop, kMinMidi, kMaxMidi);
}

juce::Rectangle<float> PianoRollComponent::noteRect(const NoteEvent& n) const noexcept
{
    const float x = secToX(n.startSec);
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

    // Top-left corner cell
    g.setColour(Theme::bgPanel);
    g.fillRect(0, 0, kGutterWidth, kRulerHeight);
    g.setColour(Theme::border);
    g.fillRect(0, kRulerHeight - 1, getWidth(), 1);
    g.fillRect(kGutterWidth - 1, 0, 1, getHeight());

    g.setColour(Theme::textMuted);
    g.setFont(juce::FontOptions(10.0f).withStyle("Bold"));
    g.drawText("KEYS", 0, 0, kGutterWidth, kRulerHeight, juce::Justification::centred, false);

    drawRuler(g, getRulerArea());
    drawPianoKeys(g, getKeysArea());
    drawGridAndNotes(g, getGridArea());
    drawVelocityLane(g, getVelocityArea());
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
    const bool showScaleHighlight = (pp.scaleType != ScaleType::Chromatic);

    // 1. Horizontal note lanes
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
    if (getGridArea().contains(e.getPosition()))
    {
        bool hitL = false, hitR = false;
        const int idx = hitTestNote(e.position, hitL, hitR);
        if (idx >= 0 && (hitL || hitR))
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        else if (idx >= 0)
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        else
            setMouseCursor(juce::MouseCursor::NormalCursor);
    }
    else if (getVelocityArea().contains(e.getPosition()))
    {
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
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
            const int deltaMidi = static_cast<int>(std::round((dragStartPos.y - e.position.y) / rowHeight));
            const auto pp = processor.getPostProcessSettings();

            for (size_t i = 0; i < notes.size() && i < dragInitialNotes.size(); ++i)
            {
                if (!dragInitialNotes[i].selected)
                    continue;
                double newStart = std::max(0.0, dragInitialNotes[i].startSec + deltaSec);
                if (!e.mods.isAltDown())
                    newStart = snapTimeIfEnabled(newStart);
                int newMidi = std::clamp(dragInitialNotes[i].midiNote + deltaMidi, kMinMidi, kMaxMidi);
                if (pp.snapToScale && pp.scaleType != ScaleType::Chromatic && !e.mods.isAltDown())
                    newMidi = MusicTheory::snapNoteToScale(newMidi, pp.scaleRoot, pp.scaleType);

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
    if (pp.snapToScale && pp.scaleType != ScaleType::Chromatic)
        midi = MusicTheory::snapNoteToScale(midi, pp.scaleRoot, pp.scaleType);

    for (auto& n : notes)
        n.selected = false;

    NoteEvent created;
    created.id = processor.allocateNoteId();
    created.midiNote = midi;
    created.startSec = snapTimeIfEnabled(xToSec(e.position.x));
    created.durationSec = defaultDur;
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
