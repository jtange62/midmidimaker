#include "CircleOfFifthsComponent.h"

#include <cmath>

namespace midmaker
{

namespace
{
constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr const char* kOuterLabels[12] = { "C", "G", "D", "A", "E", "B", "F#", "Db", "Ab", "Eb", "Bb", "F" };
constexpr const char* kInnerLabels[12] = { "Am", "Em", "Bm", "F#m", "C#m", "G#m", "Ebm", "Bbm", "Fm", "Cm", "Gm", "Dm" };
} // namespace

CircleOfFifthsComponent::CircleOfFifthsComponent(MidMakerAudioProcessor& proc)
    : processor(proc)
{
    setTooltip("Circle of 5ths: A map of chords that sound great together!\n"
               "- Outer ring = Major (happy/bright) chords\n"
               "- Inner ring = Minor (emotional/warm) chords\n"
               "- Blue glow = chords that belong to your song's key\n"
               "- Gold glow = chord playing right now\n"
               "Click to set key & hear | Double-click to insert chord | Right-click to preview.");
}

juce::Colour CircleOfFifthsComponent::colorForFifthsIndex(int idx)
{
    const float hue = std::fmod(0.56f + static_cast<float>(((idx % 12) + 12) % 12) / 12.0f, 1.0f);
    return juce::Colour::fromHSV(hue, 0.65f, 0.92f, 1.0f);
}

CircleOfFifthsComponent::HitResult CircleOfFifthsComponent::hitTestWheel(juce::Point<float> pos) const
{
    HitResult res;
    const auto b = getLocalBounds().toFloat();
    const float cx = b.getCentreX();
    const float cy = b.getCentreY();
    const float maxR = std::min(b.getWidth(), b.getHeight()) * 0.48f;
    const float rMid = maxR * 0.68f;
    const float rInner = maxR * 0.40f;

    const float dx = pos.x - cx;
    const float dy = pos.y - cy;
    const float dist = std::sqrt(dx * dx + dy * dy);

    if (dist < rInner)
    {
        res.isCenterHub = true;
        return res;
    }
    if (dist > maxR)
        return res;

    // Angle 0 at 12 o'clock, increasing clockwise
    float angle = std::atan2(dx, -dy);
    if (angle < 0.0f)
        angle += kTwoPi;

    const float sector = kTwoPi / 12.0f;
    const int idx = static_cast<int>(std::floor((angle + sector * 0.5f) / sector)) % 12;
    res.fifthsIndex = idx;
    res.isMinorRing = (dist < rMid);
    return res;
}

juce::Point<float> CircleOfFifthsComponent::wedgeCenter(
    int fifthsIndex, bool minorRing,
    float cx, float cy, float rOuter, float rMid, float rInner) const
{
    const float angle = (static_cast<float>(fifthsIndex) / 12.0f) * kTwoPi;
    const float r = minorRing ? (rInner + rMid) * 0.5f : (rMid + rOuter) * 0.5f;
    return { cx + std::sin(angle) * r, cy - std::cos(angle) * r };
}

void CircleOfFifthsComponent::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const float cx = b.getCentreX();
    const float cy = b.getCentreY();
    const float rOuter = std::min(b.getWidth(), b.getHeight()) * 0.48f;
    const float rMid = rOuter * 0.68f;
    const float rInner = rOuter * 0.40f;

    if (rOuter < 30.0f)
        return;

    const auto pp = processor.getPostProcessSettings();
    const auto detKey = processor.getDetectedKey();
    const bool usingManualKey = (pp.scaleType != ScaleType::Chromatic);
    const int activeKeyRoot = usingManualKey ? pp.scaleRoot : detKey.root;
    const ScaleType activeKeyScale = usingManualKey ? pp.scaleType : detKey.scale;
    const bool activeKeyIsMinor = (activeKeyScale == ScaleType::Minor || activeKeyScale == ScaleType::HarmonicMinor
                                   || activeKeyScale == ScaleType::Dorian || activeKeyScale == ScaleType::Phrygian
                                   || activeKeyScale == ScaleType::PentatonicMinor || activeKeyScale == ScaleType::Blues);

    const auto chords = processor.getDetectedChords();
    const double playSec = processor.getPlayheadSec();

    // Find active chord under playhead (or live detected note)
    const ChordEvent* activeChord = nullptr;
    for (const auto& c : chords)
    {
        if (playSec >= c.startSec && playSec <= c.endSec)
        {
            activeChord = &c;
            break;
        }
    }

    const int liveMidi = processor.getLiveDetectedMidiNote();
    const int livePc = (liveMidi >= 0) ? (liveMidi % 12) : -1;

    // Count chord usage across progression to subtly illuminate progression chords
    std::array<bool, 12> usedMajor {}, usedMinor {};
    for (const auto& c : chords)
    {
        if (c.isMinor)
        {
            const int majEquiv = MusicTheory::relativeMajorRoot(c.root);
            usedMinor[static_cast<size_t>(MusicTheory::rootToFifthsIndex(majEquiv))] = true;
        }
        else
        {
            usedMajor[static_cast<size_t>(MusicTheory::rootToFifthsIndex(c.root))] = true;
        }
    }

    const float sector = kTwoPi / 12.0f;

    auto drawWedge = [&](int idx, bool minorRing) {
        const float a0 = (static_cast<float>(idx) - 0.5f) * sector;
        const float a1 = (static_cast<float>(idx) + 0.5f) * sector;
        const float r0 = minorRing ? rInner : rMid;
        const float r1 = minorRing ? rMid : rOuter;

        juce::Path p;
        p.addPieSegment(cx - r1, cy - r1, r1 * 2.0f, r1 * 2.0f, a0, a1, r0 / r1);

        const int wedgeRoot = minorRing
            ? MusicTheory::circleOfFifthsMinorRoot(idx)
            : MusicTheory::circleOfFifthsMajorRoot(idx);

        const bool isTonic = (wedgeRoot == activeKeyRoot && minorRing == activeKeyIsMinor);
        const bool isDiatonic = MusicTheory::isChordDiatonicToKey(wedgeRoot, minorRing, activeKeyRoot, activeKeyScale);
        const bool isHovered = (hovered.fifthsIndex == idx && hovered.isMinorRing == minorRing);
        const bool isPlayingChord = (activeChord != nullptr && activeChord->root == wedgeRoot && activeChord->isMinor == minorRing);
        const bool isLiveNote = (!minorRing && livePc == wedgeRoot);
        const bool inProgression = minorRing ? usedMinor[static_cast<size_t>(idx)] : usedMajor[static_cast<size_t>(idx)];

        juce::Colour fill = minorRing ? Theme::bgRoot.brighter(0.05f) : Theme::bgCard.brighter(0.03f);
        if (isDiatonic)
            fill = Theme::accentBlue.withAlpha(minorRing ? 0.20f : 0.27f);
        if (inProgression)
            fill = fill.interpolatedWith(Theme::accentCyan, 0.24f);
        if (isTonic)
            fill = Theme::accentBlue.withAlpha(0.72f);
        if (isPlayingChord || isLiveNote)
            fill = Theme::accentAmber.withAlpha(0.88f);
        if (isHovered)
            fill = fill.brighter(0.24f);

        g.setColour(fill);
        g.fillPath(p);

        g.setColour(isPlayingChord ? Theme::accentAmber.brighter(0.3f)
                   : isTonic       ? Theme::accentCyan
                   : isDiatonic    ? Theme::accentBlue.withAlpha(0.65f)
                                   : Theme::border);
        g.strokePath(p, juce::PathStrokeType(isTonic || isPlayingChord ? 1.6f : 0.9f));

        // Wedge label
        const auto pt = wedgeCenter(idx, minorRing, cx, cy, rOuter, rMid, rInner);
        const bool brightText = isTonic || isPlayingChord || isDiatonic || isHovered || inProgression;
        g.setColour(isPlayingChord ? Theme::bgRoot : (brightText ? Theme::textPrimary : Theme::textMuted));
        g.setFont(juce::FontOptions(minorRing ? 10.0f : 11.5f).withStyle((isTonic || isPlayingChord) ? "Bold" : "Plain"));
        g.drawText(minorRing ? kInnerLabels[idx] : kOuterLabels[idx],
                   static_cast<int>(pt.x - 16.0f), static_cast<int>(pt.y - 8.0f),
                   32, 16, juce::Justification::centred, false);
    };

    // Draw outer Major ring and inner Minor ring
    for (int i = 0; i < 12; ++i)
    {
        drawWedge(i, false);
        drawWedge(i, true);
    }

    // Center hub background
    g.setColour(Theme::bgRoot);
    g.fillEllipse(cx - rInner, cy - rInner, rInner * 2.0f, rInner * 2.0f);
    g.setColour(Theme::borderBright);
    g.drawEllipse(cx - rInner, cy - rInner, rInner * 2.0f, rInner * 2.0f, 1.2f);

    // Draw harmonic progression flow arcs inside the hub connecting detected chords
    if (chords.size() >= 2)
    {
        const float arcR = rInner * 0.86f;
        for (size_t i = 0; i + 1 < chords.size() && i < 16; ++i)
        {
            const auto& c0 = chords[i];
            const auto& c1 = chords[i + 1];
            const int idx0 = MusicTheory::rootToFifthsIndex(c0.isMinor ? MusicTheory::relativeMajorRoot(c0.root) : c0.root);
            const int idx1 = MusicTheory::rootToFifthsIndex(c1.isMinor ? MusicTheory::relativeMajorRoot(c1.root) : c1.root);
            if (idx0 == idx1 && c0.isMinor == c1.isMinor)
                continue;

            const float a0 = (static_cast<float>(idx0) / 12.0f) * kTwoPi;
            const float a1 = (static_cast<float>(idx1) / 12.0f) * kTwoPi;
            const juce::Point<float> p0(cx + std::sin(a0) * arcR, cy - std::cos(a0) * arcR);
            const juce::Point<float> p1(cx + std::sin(a1) * arcR, cy - std::cos(a1) * arcR);

            juce::Path arc;
            arc.startNewSubPath(p0);
            arc.quadraticTo(cx, cy, p1.x, p1.y);
            const bool activeArc = (activeChord == &c0 || activeChord == &c1);
            g.setColour(activeArc ? Theme::accentAmber.withAlpha(0.65f) : Theme::accentCyan.withAlpha(0.22f));
            g.strokePath(arc, juce::PathStrokeType(activeArc ? 1.8f : 1.0f));
        }
    }

    // Center hub text: active chord (if playing/detected) + active Key
    const juce::Rectangle<float> hubRect(cx - rInner + 6.0f, cy - rInner + 8.0f,
                                         (rInner - 6.0f) * 2.0f, (rInner - 8.0f) * 2.0f);
    if (activeChord != nullptr)
    {
        g.setColour(Theme::accentAmber);
        g.setFont(juce::FontOptions(15.5f).withStyle("Bold"));
        g.drawText(juce::String(activeChord->label), hubRect.withTrimmedBottom(hubRect.getHeight() * 0.42f),
                   juce::Justification::centred, false);

        g.setColour(Theme::accentCyan);
        g.setFont(juce::FontOptions(11.0f).withStyle("Bold"));
        g.drawText(juce::String(activeChord->roman), hubRect.withTrimmedTop(hubRect.getHeight() * 0.45f).withTrimmedBottom(14.0f),
                   juce::Justification::centred, false);

        g.setColour(Theme::textMuted);
        g.setFont(juce::FontOptions(9.5f));
        g.drawText(MusicTheory::pitchClassName(activeKeyRoot) + (activeKeyIsMinor ? "m" : " Maj"),
                   hubRect.withTrimmedTop(hubRect.getHeight() - 16.0f),
                   juce::Justification::centred, false);
    }
    else
    {
        g.setColour(Theme::textPrimary);
        g.setFont(juce::FontOptions(14.0f).withStyle("Bold"));
        g.drawText(MusicTheory::pitchClassName(activeKeyRoot) + (activeKeyIsMinor ? " Minor" : " Major"),
                   hubRect.withTrimmedBottom(14.0f), juce::Justification::centred, false);

        g.setColour(Theme::textMuted);
        g.setFont(juce::FontOptions(9.5f));
        g.drawText(chords.empty() ? "Click key" : (juce::String(chords.size()) + " chords"),
                   hubRect.withTrimmedTop(24.0f), juce::Justification::centred, false);
    }
}

void CircleOfFifthsComponent::mouseMove(const juce::MouseEvent& e)
{
    const auto hit = hitTestWheel(e.position);
    if (hit.fifthsIndex != hovered.fifthsIndex || hit.isMinorRing != hovered.isMinorRing || hit.isCenterHub != hovered.isCenterHub)
    {
        hovered = hit;
        setMouseCursor(hit.fifthsIndex >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);

        const auto pp = processor.getPostProcessSettings();
        const auto detKey = processor.getDetectedKey();
        const bool usingManualKey = (pp.scaleType != ScaleType::Chromatic);
        const int activeKeyRoot = usingManualKey ? pp.scaleRoot : detKey.root;
        const ScaleType activeKeyScale = usingManualKey ? pp.scaleType : detKey.scale;

        if (hit.fifthsIndex >= 0)
        {
            const int wedgeRoot = hit.isMinorRing
                ? MusicTheory::circleOfFifthsMinorRoot(hit.fifthsIndex)
                : MusicTheory::circleOfFifthsMajorRoot(hit.fifthsIndex);
            const std::string qual = hit.isMinorRing ? "m" : "";
            const juce::String label = hit.isMinorRing ? kInnerLabels[hit.fifthsIndex] : kOuterLabels[hit.fifthsIndex];
            const juce::String fullType = hit.isMinorRing ? " Minor" : " Major";
            const juce::String roman = MusicTheory::romanNumeralForChord(wedgeRoot, qual, activeKeyRoot, activeKeyScale);
            const juce::String notesStr = MusicTheory::chordNotesSummary(wedgeRoot, qual);
            const juce::String role = MusicTheory::describeChordRoleInKey(wedgeRoot, hit.isMinorRing, activeKeyRoot, activeKeyScale);

            const juce::String title = label + " (" + roman + ")  |  " + notesStr;
            const juce::String tip = label + fullType + " (" + roman + ")  |  Notes: " + notesStr + "\n"
                                   + role + "\n"
                                   + "Click: set key & hear  |  Dbl-Click: drop into song  |  Right-Click: preview";
            setTooltip(tip);
            if (onHoverInfoChanged)
                onHoverInfoChanged(title, role);
        }
        else
        {
            const juce::String defaultTip =
                "Circle of 5ths: Neighbors on this wheel share almost all the same notes, so moving between glowing blue chords always sounds musical!\n"
                "Hover any wedge to see its notes and emotional role. Click to set key, double-click to insert a chord.";
            setTooltip(defaultTip);
            if (onHoverInfoChanged)
                onHoverInfoChanged({}, {});
        }
        repaint();
    }
}

void CircleOfFifthsComponent::mouseExit(const juce::MouseEvent&)
{
    hovered = {};
    setMouseCursor(juce::MouseCursor::NormalCursor);
    if (onHoverInfoChanged)
        onHoverInfoChanged({}, {});
    repaint();
}

void CircleOfFifthsComponent::mouseDown(const juce::MouseEvent& e)
{
    const auto hit = hitTestWheel(e.position);
    if (hit.fifthsIndex < 0)
        return;

    const int root = hit.isMinorRing
        ? MusicTheory::circleOfFifthsMinorRoot(hit.fifthsIndex)
        : MusicTheory::circleOfFifthsMajorRoot(hit.fifthsIndex);

    processor.auditionChord(root, hit.isMinorRing, 0.72f);

    if (e.mods.isRightButtonDown())
        return;

    const ScaleType scale = hit.isMinorRing ? ScaleType::Minor : ScaleType::Major;
    if (onKeySelected)
        onKeySelected(root, scale);
    repaint();
}

void CircleOfFifthsComponent::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto hit = hitTestWheel(e.position);
    if (hit.fifthsIndex < 0)
        return;

    const int root = hit.isMinorRing
        ? MusicTheory::circleOfFifthsMinorRoot(hit.fifthsIndex)
        : MusicTheory::circleOfFifthsMajorRoot(hit.fifthsIndex);
    processor.insertChordAtPlayhead(root, hit.isMinorRing);
}

} // namespace midmaker
