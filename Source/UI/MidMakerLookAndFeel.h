#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace midmaker
{

namespace Theme
{
    inline const juce::Colour bgRoot        { 0xff0b0e14 };
    inline const juce::Colour bgPanel       { 0xff121722 };
    inline const juce::Colour bgCard        { 0xff181f2e };
    inline const juce::Colour bgCardHover   { 0xff1f283b };
    inline const juce::Colour border        { 0xff263147 };
    inline const juce::Colour borderBright  { 0xff3b4d70 };

    inline const juce::Colour textPrimary   { 0xfff1f5f9 };
    inline const juce::Colour textSecondary { 0xff94a3b8 };
    inline const juce::Colour textMuted     { 0xff64748b };

    inline const juce::Colour accentBlue    { 0xff4f8cff };
    inline const juce::Colour accentCyan    { 0xff22d3ee };
    inline const juce::Colour accentPurple  { 0xff818cf8 };
    inline const juce::Colour accentRed     { 0xfff43f5e };
    inline const juce::Colour accentGreen   { 0xff10b981 };
    inline const juce::Colour accentAmber   { 0xfff59e0b };
}

class MidMakerLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MidMakerLookAndFeel()
    {
        setColour(juce::ResizableWindow::backgroundColourId, Theme::bgRoot);
        setColour(juce::Label::textColourId, Theme::textPrimary);
        setColour(juce::TextButton::buttonColourId, Theme::bgCard);
        setColour(juce::TextButton::buttonOnColourId, Theme::accentBlue);
        setColour(juce::TextButton::textColourOffId, Theme::textPrimary);
        setColour(juce::TextButton::textColourOnId, juce::Colours::white);
        setColour(juce::ComboBox::backgroundColourId, Theme::bgCard);
        setColour(juce::ComboBox::outlineColourId, Theme::border);
        setColour(juce::ComboBox::textColourId, Theme::textPrimary);
        setColour(juce::ComboBox::arrowColourId, Theme::textSecondary);
        setColour(juce::PopupMenu::backgroundColourId, Theme::bgPanel);
        setColour(juce::PopupMenu::textColourId, Theme::textPrimary);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, Theme::accentBlue.withAlpha(0.28f));
        setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour(juce::Slider::backgroundColourId, Theme::bgRoot);
        setColour(juce::Slider::trackColourId, Theme::accentBlue);
        setColour(juce::Slider::thumbColourId, Theme::accentCyan);
        setColour(juce::Slider::textBoxTextColourId, Theme::textPrimary);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::ToggleButton::textColourId, Theme::textPrimary);
        setColour(juce::ToggleButton::tickColourId, Theme::accentCyan);
        setColour(juce::ScrollBar::thumbColourId, Theme::borderBright);
        setColour(juce::ScrollBar::trackColourId, Theme::bgRoot);
        setColour(juce::TooltipWindow::backgroundColourId, Theme::bgCard);
        setColour(juce::TooltipWindow::textColourId, Theme::textPrimary);
        setColour(juce::TooltipWindow::outlineColourId, Theme::accentCyan.withAlpha(0.65f));
    }

    juce::Rectangle<int> getTooltipBounds(const juce::String& tipText, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override
    {
        juce::AttributedString s;
        s.setJustification(juce::Justification::centredLeft);
        s.append(tipText, juce::FontOptions(12.5f), Theme::textPrimary);
        juce::TextLayout tl;
        tl.createLayout(s, 330.0f);

        const int w = static_cast<int>(std::ceil(tl.getWidth())) + 20;
        const int h = static_cast<int>(std::ceil(tl.getHeight())) + 16;

        return juce::Rectangle<int>(screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 14) : screenPos.x + 14,
                                     screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 10) : screenPos.y + 16,
                                     w, h).constrainedWithin(parentArea.reduced(6));
    }

    void drawTooltip(juce::Graphics& g, const juce::String& text, int width, int height) override
    {
        const auto bounds = juce::Rectangle<float>(0.5f, 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f);
        g.setColour(Theme::bgPanel.brighter(0.06f));
        g.fillRoundedRectangle(bounds, 7.0f);
        g.setColour(Theme::accentCyan.withAlpha(0.75f));
        g.drawRoundedRectangle(bounds, 7.0f, 1.2f);

        juce::AttributedString s;
        s.setJustification(juce::Justification::centredLeft);
        s.append(text, juce::FontOptions(12.5f), Theme::textPrimary);
        juce::TextLayout tl;
        tl.createLayout(s, static_cast<float>(width - 20));
        tl.draw(g, juce::Rectangle<float>(10.0f, 8.0f, static_cast<float>(width - 20), static_cast<float>(height - 16)));
    }

    void drawButtonBackground(juce::Graphics& g,
                              juce::Button& button,
                              const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted,
                              bool shouldDrawButtonAsDown) override
    {
        auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        auto base = backgroundColour;
        if (shouldDrawButtonAsDown)
            base = base.brighter(0.16f);
        else if (shouldDrawButtonAsHighlighted)
            base = base.brighter(0.08f);

        g.setColour(base);
        g.fillRoundedRectangle(bounds, 6.0f);

        g.setColour(button.getToggleState() ? base.brighter(0.35f) : Theme::border);
        g.drawRoundedRectangle(bounds, 6.0f, 1.0f);
    }

    void drawLinearSlider(juce::Graphics& g,
                          int x, int y, int width, int height,
                          float sliderPos,
                          float /*minSliderPos*/, float /*maxSliderPos*/,
                          const juce::Slider::SliderStyle style,
                          juce::Slider& slider) override
    {
        if (style != juce::Slider::LinearHorizontal)
        {
            LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos, 0.0f, 0.0f, style, slider);
            return;
        }

        const float trackH = 4.0f;
        const float cy = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
        const juce::Rectangle<float> track(static_cast<float>(x), cy - trackH * 0.5f, static_cast<float>(width), trackH);

        g.setColour(Theme::bgRoot.brighter(0.12f));
        g.fillRoundedRectangle(track, 2.0f);

        const float fillW = juce::jlimit(0.0f, static_cast<float>(width), sliderPos - static_cast<float>(x));
        if (fillW > 0.5f)
        {
            juce::ColourGradient grad(Theme::accentBlue, track.getX(), cy,
                                      Theme::accentCyan, track.getRight(), cy, false);
            g.setGradientFill(grad);
            g.fillRoundedRectangle(track.withWidth(fillW), 2.0f);
        }

        const float thumbR = slider.isMouseOverOrDragging() ? 6.5f : 5.5f;
        const float tx = juce::jlimit(track.getX(), track.getRight(), sliderPos);
        g.setColour(juce::Colours::white);
        g.fillEllipse(tx - thumbR, cy - thumbR, thumbR * 2.0f, thumbR * 2.0f);
        g.setColour(Theme::accentBlue);
        g.drawEllipse(tx - thumbR, cy - thumbR, thumbR * 2.0f, thumbR * 2.0f, 1.5f);
    }

    void drawToggleButton(juce::Graphics& g,
                          juce::ToggleButton& button,
                          bool shouldDrawButtonAsHighlighted,
                          bool /*shouldDrawButtonAsDown*/) override
    {
        auto bounds = button.getLocalBounds().toFloat();
        const float pillW = 32.0f;
        const float pillH = 18.0f;
        const juce::Rectangle<float> pill(bounds.getX() + 2.0f,
                                          bounds.getCentreY() - pillH * 0.5f,
                                          pillW, pillH);

        const bool on = button.getToggleState();
        const auto onCol = button.findColour(juce::ToggleButton::tickColourId);
        g.setColour(on ? onCol.withAlpha(0.85f) : Theme::bgRoot.brighter(0.15f));
        g.fillRoundedRectangle(pill, pillH * 0.5f);
        g.setColour(on ? onCol : (shouldDrawButtonAsHighlighted ? Theme::borderBright : Theme::border));
        g.drawRoundedRectangle(pill, pillH * 0.5f, 1.0f);

        const float knobD = pillH - 4.0f;
        const float knobX = on ? (pill.getRight() - knobD - 2.0f) : (pill.getX() + 2.0f);
        g.setColour(juce::Colours::white);
        g.fillEllipse(knobX, pill.getY() + 2.0f, knobD, knobD);

        g.setColour(button.isEnabled() ? Theme::textPrimary : Theme::textMuted);
        g.setFont(juce::FontOptions(12.5f));
        g.drawFittedText(button.getButtonText(),
                         static_cast<int>(pill.getRight() + 8.0f),
                         0,
                         std::max(10, button.getWidth() - static_cast<int>(pill.getRight() + 10.0f)),
                         button.getHeight(),
                         juce::Justification::centredLeft, 1);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool /*isButtonDown*/,
                      int /*buttonX*/, int /*buttonY*/, int /*buttonW*/, int /*buttonH*/,
                      juce::ComboBox& box) override
    {
        auto bounds = juce::Rectangle<float>(0.5f, 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f);
        g.setColour(Theme::bgCard);
        g.fillRoundedRectangle(bounds, 6.0f);
        g.setColour(box.isPopupActive() ? Theme::accentBlue : Theme::border);
        g.drawRoundedRectangle(bounds, 6.0f, 1.0f);

        // Clean chevron arrow
        juce::Path arrow;
        const float cx = static_cast<float>(width) - 13.0f;
        const float cy = static_cast<float>(height) * 0.5f;
        arrow.startNewSubPath(cx - 4.0f, cy - 2.0f);
        arrow.lineTo(cx, cy + 2.5f);
        arrow.lineTo(cx + 4.0f, cy - 2.0f);
        g.setColour(Theme::textSecondary);
        g.strokePath(arrow, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
};

} // namespace midmaker
