#include "WaveformHeader.h"
#include <algorithm>
#include <cmath>

namespace midmaker
{

WaveformHeader::WaveformHeader(MidMakerAudioProcessor& proc)
    : processor(proc)
{
    setTooltip("Audio Waveform: Click or drag anywhere to scrub & audition. Hold Shift + drag to select a loop range. Drop any audio file here to transcribe!");
}

void WaveformHeader::setTimeView(double pixelsPerSec, double scrollOffsetSec, int leftGutterPx)
{
    pxPerSec = std::max(20.0, pixelsPerSec);
    scrollSec = std::max(0.0, scrollOffsetSec);
    gutterWidth = leftGutterPx;
    repaint();
}

void WaveformHeader::rebuildPeaks()
{
    cachedAudioDur = processor.getAudioDurationSec();
    cachedPeaks = processor.getWaveformPeaks(1600);
    repaint();
}

double WaveformHeader::xToSec(float x) const noexcept
{
    return std::max(0.0, scrollSec + static_cast<double>(x - static_cast<float>(gutterWidth)) / pxPerSec);
}

float WaveformHeader::secToX(double sec) const noexcept
{
    return static_cast<float>(gutterWidth) + static_cast<float>((sec - scrollSec) * pxPerSec);
}

void WaveformHeader::paint(juce::Graphics& g)
{
    g.fillAll(Theme::bgRoot.brighter(0.03f));

    // Left gutter label
    auto gutter = getLocalBounds().removeFromLeft(gutterWidth);
    g.setColour(Theme::bgPanel);
    g.fillRect(gutter);
    g.setColour(Theme::border);
    g.fillRect(gutter.getRight() - 1, 0, 1, getHeight());

    g.setColour(Theme::textMuted);
    g.setFont(juce::FontOptions(10.5f).withStyle("Bold"));
    g.drawText("AUDIO", gutter.reduced(4), juce::Justification::centred, false);

    auto waveArea = getLocalBounds().withTrimmedLeft(gutterWidth);
    g.saveState();
    g.reduceClipRegion(waveArea);

    const bool isRec = processor.isRecording();
    const bool hasAudio = processor.hasAudioLoaded() && cachedAudioDur > 0.001 && !cachedPeaks.empty();

    if (isRec)
    {
        // Glowing recording banner + live level bar
        g.setColour(Theme::accentRed.withAlpha(0.12f));
        g.fillRect(waveArea);

        const float levelDb = processor.getInputLevelDb();
        const float norm = juce::jlimit(0.0f, 1.0f, (levelDb + 60.0f) / 60.0f);
        auto meter = waveArea.reduced(20, 26).toFloat();
        g.setColour(Theme::bgPanel);
        g.fillRoundedRectangle(meter, 6.0f);
        g.setColour(Theme::accentRed);
        g.fillRoundedRectangle(meter.withWidth(meter.getWidth() * norm), 6.0f);

        g.setColour(Theme::textPrimary);
        g.setFont(juce::FontOptions(13.0f).withStyle("Bold"));
        g.drawText("RECORDING LIVE AUDIO  (" + juce::String(processor.getRecordedDurationSec(), 1)
                       + " s)  —  Click Stop to transcribe with Basic Pitch AI",
                   waveArea.reduced(16, 4), juce::Justification::centredTop, false);
    }
    else if (!hasAudio)
    {
        auto box = waveArea.reduced(12, 8).toFloat();
        g.setColour(Theme::bgCard.withAlpha(0.65f));
        g.fillRoundedRectangle(box, 8.0f);

        const float dashes[] = { 6.0f, 4.0f };
        juce::Path borderPath;
        borderPath.addRoundedRectangle(box, 8.0f);
        juce::PathStrokeType stroke(1.3f);
        juce::Path dashed;
        stroke.createDashedStroke(dashed, borderPath, dashes, 2);
        g.setColour(Theme::accentBlue.withAlpha(0.65f));
        g.fillPath(dashed);

        g.setColour(Theme::textPrimary);
        g.setFont(juce::FontOptions(13.5f).withStyle("Bold"));
        g.drawText("Drop an audio file here (WAV, MP3, FLAC, OGG, M4A) — or click Open / Record",
                   box.withTrimmedBottom(16.0f), juce::Justification::centred, false);

        g.setColour(Theme::textSecondary);
        g.setFont(juce::FontOptions(11.5f));
        g.drawText(processor.getStatusText(), box.withTrimmedTop(24.0f), juce::Justification::centred, false);
    }
    else
    {
        // Draw loop shading
        const auto [lStart, lEnd] = processor.getLoopRegion();
        if (processor.isLoopEnabled() && lEnd > lStart + 0.05)
        {
            const float lx0 = secToX(lStart);
            const float lx1 = secToX(lEnd);
            g.setColour(Theme::accentBlue.withAlpha(0.08f));
            g.fillRect(lx0, 0.0f, lx1 - lx0, static_cast<float>(getHeight()));
        }

        // Center line
        const float midY = static_cast<float>(getHeight()) * 0.5f;
        const float halfH = static_cast<float>(getHeight()) * 0.42f;
        g.setColour(Theme::border.withAlpha(0.5f));
        g.drawHorizontalLine(static_cast<int>(midY), static_cast<float>(waveArea.getX()), static_cast<float>(waveArea.getRight()));

        // Draw waveform peaks aligned exactly to piano roll timeline
        juce::Path topPath, bottomPath;
        const int numPeaks = static_cast<int>(cachedPeaks.size());
        const float audioEndX = secToX(cachedAudioDur);
        const int startPx = std::max(waveArea.getX(), static_cast<int>(std::floor(secToX(0.0))));
        const int endPx = std::min(waveArea.getRight(), static_cast<int>(std::ceil(audioEndX)));

        if (endPx > startPx)
        {
            juce::ColourGradient waveGrad(Theme::accentBlue.withAlpha(0.75f), 0.0f, midY - halfH,
                                          Theme::accentCyan.withAlpha(0.55f), 0.0f, midY + halfH, false);
            g.setGradientFill(waveGrad);

            for (int px = startPx; px < endPx; ++px)
            {
                const double t0 = xToSec(static_cast<float>(px));
                const double t1 = xToSec(static_cast<float>(px + 1));
                const int b0 = std::clamp(static_cast<int>(std::floor((t0 / cachedAudioDur) * numPeaks)), 0, numPeaks - 1);
                const int b1 = std::clamp(static_cast<int>(std::ceil((t1 / cachedAudioDur) * numPeaks)), b0 + 1, numPeaks);

                float lo = 0.0f, hi = 0.0f;
                for (int b = b0; b < b1; ++b)
                {
                    lo = std::min(lo, cachedPeaks[static_cast<size_t>(b)].first);
                    hi = std::max(hi, cachedPeaks[static_cast<size_t>(b)].second);
                }
                const float yTop = midY - hi * halfH;
                const float yBot = midY - lo * halfH;
                g.fillRect(static_cast<float>(px), yTop, 1.0f, std::max(1.5f, yBot - yTop));
            }
        }

        // Source file badge top-left
        auto badgeText = processor.getSourceName() + "  (" + juce::String(cachedAudioDur, 1) + "s)  |  " + processor.getStatusText();
        g.setFont(juce::FontOptions(11.0f));
        const int badgeW = std::min(waveArea.getWidth() - 16, static_cast<int>(juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), badgeText)) + 16);
        const juce::Rectangle<float> badge(static_cast<float>(waveArea.getX() + 8), 5.0f, static_cast<float>(badgeW), 18.0f);
        g.setColour(Theme::bgRoot.withAlpha(0.78f));
        g.fillRoundedRectangle(badge, 4.0f);
        g.setColour(Theme::textSecondary);
        g.drawText(badgeText, badge.reduced(6.0f, 0.0f), juce::Justification::centredLeft, true);

        // Playhead line + grab handle + live scrub timestamp
        const double playSec = processor.getPlayheadSec();
        const float playX = secToX(playSec);
        if (playX >= waveArea.getX() - 6 && playX <= waveArea.getRight() + 6)
        {
            g.setColour(Theme::accentAmber);
            g.fillRect(playX - 1.25f, 0.0f, 2.5f, static_cast<float>(getHeight()));

            juce::Path cap;
            cap.addTriangle(playX - 6.0f, 0.0f, playX + 6.0f, 0.0f, playX, 9.0f);
            g.fillPath(cap);

            if (isScrubbing)
            {
                const int mins = static_cast<int>(playSec) / 60;
                const double secs = playSec - mins * 60.0;
                const juce::String timeStr = juce::String(mins) + ":" + (secs < 10.0 ? "0" : "") + juce::String(secs, 2);
                const float pillW = 54.0f;
                const float pillX = juce::jlimit(static_cast<float>(waveArea.getX() + 4),
                                                 static_cast<float>(waveArea.getRight()) - pillW - 4.0f,
                                                 playX + 6.0f);
                const juce::Rectangle<float> pill(pillX, static_cast<float>(getHeight() - 22), pillW, 18.0f);
                g.setColour(Theme::accentAmber);
                g.fillRoundedRectangle(pill, 4.0f);
                g.setColour(Theme::bgRoot);
                g.setFont(juce::FontOptions(11.0f).withStyle("Bold"));
                g.drawText(timeStr, pill, juce::Justification::centred, false);
            }
        }
    }

    g.restoreState();

    // Bottom separator
    g.setColour(Theme::border);
    g.fillRect(0, getHeight() - 1, getWidth(), 1);
}

void WaveformHeader::resized() {}

void WaveformHeader::mouseMove(const juce::MouseEvent& e)
{
    if (processor.hasAudioLoaded() && e.x >= gutterWidth)
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    else
        setMouseCursor(juce::MouseCursor::NormalCursor);
}

void WaveformHeader::mouseDown(const juce::MouseEvent& e)
{
    if (!processor.hasAudioLoaded() && !processor.isRecording())
    {
        if (onDropZoneClicked)
            onDropZoneClicked();
        return;
    }

    if (e.x >= gutterWidth)
    {
        const double sec = juce::jlimit(0.0, std::max(cachedAudioDur, processor.getTotalTimelineDurationSec()),
                                        xToSec(static_cast<float>(e.x)));
        if (e.mods.isShiftDown())
        {
            isDraggingLoop = true;
            loopDragAnchorSec = sec;
            processor.setLoopRegion(sec, sec);
        }
        else
        {
            isScrubbing = true;
            processor.scrubToSec(sec);
        }
        repaint();
        if (onPlayheadChanged)
            onPlayheadChanged();
    }
}

void WaveformHeader::mouseDrag(const juce::MouseEvent& e)
{
    if (!processor.hasAudioLoaded())
        return;

    const double maxDur = std::max(cachedAudioDur, processor.getTotalTimelineDurationSec());
    const double sec = juce::jlimit(0.0, maxDur, xToSec(static_cast<float>(e.x)));

    if (isDraggingLoop)
    {
        processor.setLoopRegion(loopDragAnchorSec, sec);
        processor.setLoopEnabled(true);
    }
    else if (isScrubbing)
    {
        processor.scrubToSec(sec);
    }

    repaint();
    if (onPlayheadChanged)
        onPlayheadChanged();
}

void WaveformHeader::mouseUp(const juce::MouseEvent&)
{
    if (isScrubbing)
    {
        isScrubbing = false;
        processor.stopScrubbing();
        repaint();
    }
    isDraggingLoop = false;
}

} // namespace midmaker
