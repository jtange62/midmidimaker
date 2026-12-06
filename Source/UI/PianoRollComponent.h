#pragma once

#include "../PluginProcessor.h"
#include "MidMakerLookAndFeel.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <vector>

namespace midmaker
{

class PianoRollComponent : public juce::Component,
                           public juce::SettableTooltipClient,
                           private juce::ScrollBar::Listener
{
public:
    static constexpr int kMinMidi = 21;  // A0
    static constexpr int kMaxMidi = 108; // C8
    static constexpr int kTotalKeys = kMaxMidi - kMinMidi + 1;
    static constexpr int kGutterWidth = 76;
    static constexpr int kRulerHeight = 24;
    static constexpr int kChordLaneHeight = 24;
    static constexpr int kVelocityLaneHeight = 68;
    static constexpr int kHScrollHeight = 14;

    explicit PianoRollComponent(MidMakerAudioProcessor& proc);

    void paint(juce::Graphics& g) override;
    void resized() override;

    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed(const juce::KeyPress& key) override;

    void syncFromProcessor(bool autoFramePitchAndTime = false);
    void centerOnNotes();
    void followPlayheadIfNeeded();

    double getPixelsPerSec() const noexcept { return pxPerSec; }
    double getScrollSec() const noexcept { return scrollSec; }

    std::function<void(double, double, int)> onTimeViewChanged;
    std::function<void()> onPlayheadChanged;

private:
    enum class DragMode
    {
        None,
        ScrubPlayhead,
        PianoKeyAudition,
        MoveNotes,
        ResizeNoteLeft,
        ResizeNoteRight,
        MarqueeSelect,
        EditVelocity
    };

    juce::Rectangle<int> getGridArea() const;
    juce::Rectangle<int> getRulerArea() const;
    juce::Rectangle<int> getChordLaneArea() const;
    juce::Rectangle<int> getKeysArea() const;
    juce::Rectangle<int> getVelocityArea() const;

    int topGridOffset() const noexcept;
    float activeRowHeight() const noexcept;
    static int drumLaneIndexForMidi(int midiNote) noexcept;
    static int midiForDrumLaneIndex(int laneIndex) noexcept;
    static juce::Colour colorForDrumMidi(int midiNote);

    float secToX(double sec) const noexcept;
    double xToSec(float x) const noexcept;
    float midiToY(int midiNote) const noexcept;
    int yToMidi(float y) const noexcept;
    juce::Rectangle<float> noteRect(const NoteEvent& n) const noexcept;

    int hitTestNote(juce::Point<float> pos, bool& hitLeftEdge, bool& hitRightEdge) const;
    double snapTimeIfEnabled(double sec) const;
    void clampScroll();
    void updateHorizontalScrollBar();
    void scrollBarMoved(juce::ScrollBar* scrollBarThatHasMoved, double newRangeStart) override;
    void notifyTimeView();
    void commitNotesToProcessor(bool pushUndo = true);
    void editVelocityAt(juce::Point<float> pos);
    void drawPianoKeys(juce::Graphics& g, juce::Rectangle<int> area);
    void drawDrumLaneHeaders(juce::Graphics& g, juce::Rectangle<int> area);
    void drawRuler(juce::Graphics& g, juce::Rectangle<int> area);
    void drawChordLane(juce::Graphics& g, juce::Rectangle<int> area);
    void drawGridAndNotes(juce::Graphics& g, juce::Rectangle<int> area);
    void drawVelocityLane(juce::Graphics& g, juce::Rectangle<int> area);

    MidMakerAudioProcessor& processor;
    std::vector<NoteEvent> notes;
    std::vector<ChordEvent> chords;
    juce::ScrollBar hScrollBar { false };
    bool updatingScrollBar = false;

    // View transform
    double pxPerSec = 140.0;
    double scrollSec = 0.0;
    float rowHeight = 14.0f;
    float scrollY = 380.0f; // Starts centered around C3..C5

    // Drag / interaction state
    DragMode dragMode = DragMode::None;
    int dragAnchorIndex = -1;
    juce::Point<float> dragStartPos;
    std::vector<NoteEvent> dragInitialNotes;
    juce::Rectangle<float> marqueeRect;
    int auditionedKey = -1;
    int lastDragAuditionMidi = -1;
    bool velocityDragDirty = false;
};

} // namespace midmaker
