#pragma once

#include "../PluginProcessor.h"
#include "MidMakerLookAndFeel.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace midmaker
{

class WaveformHeader : public juce::Component,
                       public juce::SettableTooltipClient
{
public:
    explicit WaveformHeader(MidMakerAudioProcessor& proc);

    void paint(juce::Graphics& g) override;
    void resized() override;

    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

    void setTimeView(double pixelsPerSec, double scrollOffsetSec, int leftGutterPx);
    void rebuildPeaks();

    std::function<void()> onDropZoneClicked;
    std::function<void()> onPlayheadChanged;

private:
    double xToSec(float x) const noexcept;
    float secToX(double sec) const noexcept;

    MidMakerAudioProcessor& processor;
    double pxPerSec = 140.0;
    double scrollSec = 0.0;
    int gutterWidth = 76;
    std::vector<std::pair<float, float>> cachedPeaks;
    double cachedAudioDur = 0.0;
    bool isScrubbing = false;
    bool isDraggingLoop = false;
    double loopDragAnchorSec = 0.0;
};

} // namespace midmaker
