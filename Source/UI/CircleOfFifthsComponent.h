#pragma once

#include "../PluginProcessor.h"
#include "MidMakerLookAndFeel.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace midmaker
{

// Interactive, live-animated Circle of 5ths woven into MidMaker:
// - Outer ring: 12 Major keys; Inner ring: 12 Relative Minor keys
// - Highlights the 6 diatonic chords of the active key
// - Draws harmonic progression arcs & lights up the live chord under the playhead
// - Click wedge: set Key & Scale + audition triad
// - Double-click wedge: insert chord at playhead
// - Right-click wedge: audition triad without changing key
class CircleOfFifthsComponent : public juce::Component,
                                public juce::SettableTooltipClient
{
public:
    explicit CircleOfFifthsComponent(MidMakerAudioProcessor& proc);

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;

    std::function<void(int root, ScaleType scale)> onKeySelected;
    std::function<void(const juce::String& title, const juce::String& detail)> onHoverInfoChanged;

private:
    struct HitResult
    {
        int fifthsIndex = -1; // 0..11
        bool isMinorRing = false;
        bool isCenterHub = false;
    };

    HitResult hitTestWheel(juce::Point<float> pos) const;
    juce::Point<float> wedgeCenter(int fifthsIndex, bool minorRing, float cx, float cy, float rOuter, float rMid, float rInner) const;
    static juce::Colour colorForFifthsIndex(int idx);

    MidMakerAudioProcessor& processor;
    HitResult hovered;
};

} // namespace midmaker
