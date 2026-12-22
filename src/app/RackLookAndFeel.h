#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Look of the rack app, after the LZM web and app rules: calm surfaces, soft corners,
// hairlines instead of boxes, large hit areas, light and dark equally carefully made.
// Brand colours (logo dot, tally red) stay as they are; the accent carries the rest.
namespace lzrack
{

struct Theme
{
    bool dark = true;
    juce::Colour background, surface, surfaceRaised, outline, text, textMuted, accent, accentText, tally, good,
        warn, bad, meter, meterLoud;

    juce::Colour line (float alpha) const { return outline.withMultipliedAlpha (alpha); }
};

inline Theme darkTheme()
{
    Theme t;
    t.dark = true;
    t.background = juce::Colour (0xff1e1f23);
    t.surface = juce::Colour (0xff28292e);
    t.surfaceRaised = juce::Colour (0xff33343a);
    t.outline = juce::Colour (0xfff6f5f0).withAlpha (0.16f);
    t.text = juce::Colour (0xfff6f5f0);
    t.textMuted = juce::Colour (0xffa9adb6);
    t.accent = juce::Colour (0xffb9c7d8);
    t.accentText = juce::Colour (0xff132040);
    t.tally = juce::Colour (0xffd6402e);
    t.good = juce::Colour (0xff2f7d5c);
    t.warn = juce::Colour (0xffc8892b);
    t.bad = juce::Colour (0xffb04a3f);
    t.meter = juce::Colour (0xff8fb3a4);
    t.meterLoud = juce::Colour (0xffc8892b);
    return t;
}

inline Theme lightTheme()
{
    Theme t;
    t.dark = false;
    t.background = juce::Colour (0xfff6f5f0);
    t.surface = juce::Colour (0xffffffff);
    t.surfaceRaised = juce::Colour (0xffedece7);
    t.outline = juce::Colour (0xff1d324f).withAlpha (0.18f);
    t.text = juce::Colour (0xff22242a);
    t.textMuted = juce::Colour (0xff5e636e);
    t.accent = juce::Colour (0xff1d324f);
    t.accentText = juce::Colour (0xfff6f5f0);
    t.tally = juce::Colour (0xffd6402e);
    t.good = juce::Colour (0xff27684c);
    t.warn = juce::Colour (0xff8a5c14);
    t.bad = juce::Colour (0xff98392f);
    t.meter = juce::Colour (0xff3f7a63);
    t.meterLoud = juce::Colour (0xffc8892b);
    return t;
}

// Corner radii as in the LZM rules: small fields 6, buttons and fields 10, cards 20.
namespace radius
{
constexpr float small = 6.0f, medium = 10.0f, large = 20.0f;
}

class RackLookAndFeel : public juce::LookAndFeel_V4
{
public:
    RackLookAndFeel() { apply (darkTheme()); }

    void apply (const Theme& newTheme)
    {
        current = newTheme;
        setColour (juce::ResizableWindow::backgroundColourId, current.background);
        setColour (juce::DocumentWindow::textColourId, current.text);
        setColour (juce::Label::textColourId, current.text);
        setColour (juce::TextButton::textColourOffId, current.text);
        setColour (juce::TextButton::textColourOnId, current.accentText);
        setColour (juce::TextButton::buttonColourId, current.surfaceRaised);
        setColour (juce::TextButton::buttonOnColourId, current.accent);
        setColour (juce::ComboBox::textColourId, current.text);
        setColour (juce::ComboBox::backgroundColourId, current.surfaceRaised);
        setColour (juce::ComboBox::arrowColourId, current.textMuted);
        setColour (juce::ComboBox::outlineColourId, current.outline);
        setColour (juce::PopupMenu::backgroundColourId, current.surfaceRaised);
        setColour (juce::PopupMenu::textColourId, current.text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, current.accent);
        setColour (juce::PopupMenu::highlightedTextColourId, current.accentText);
        setColour (juce::Slider::textBoxTextColourId, current.text);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::TextEditor::backgroundColourId, current.surfaceRaised);
        setColour (juce::TextEditor::textColourId, current.text);
        setColour (juce::TextEditor::highlightColourId, current.accent);
        setColour (juce::TextEditor::outlineColourId, current.outline);
        setColour (juce::ListBox::backgroundColourId, current.surface);
        setColour (juce::ListBox::textColourId, current.text);
        setColour (juce::ScrollBar::thumbColourId, current.textMuted.withAlpha (0.5f));
        setColour (juce::TooltipWindow::backgroundColourId, current.surfaceRaised);
        setColour (juce::TooltipWindow::textColourId, current.text);
        setColour (juce::AlertWindow::backgroundColourId, current.surface);
        setColour (juce::AlertWindow::textColourId, current.text);
        setColour (juce::AlertWindow::outlineColourId, current.outline);
    }

    const Theme& theme() const noexcept { return current; }

    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                               bool over, bool down) override
    {
        const auto area = button.getLocalBounds().toFloat().reduced (0.5f);
        auto fill = backgroundColour;
        if (down)
            fill = fill.contrasting (0.08f);
        else if (over)
            fill = fill.contrasting (0.04f);
        g.setColour (fill);
        g.fillRoundedRectangle (area, radius::medium);
        if (! button.getToggleState())
        {
            g.setColour (current.line (over ? 1.6f : 1.0f));
            g.drawRoundedRectangle (area, radius::medium, 1.0f);
        }
        if (button.hasKeyboardFocus (false))
        {
            g.setColour (current.tally);
            g.drawRoundedRectangle (area.expanded (1.5f), radius::medium + 1.5f, 2.0f);
        }
    }

    juce::Font getTextButtonFont (juce::TextButton&, int height) override
    {
        return juce::FontOptions (juce::jlimit (13.0f, 15.0f, (float) height * 0.42f), juce::Font::bold);
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool over, bool down) override
    {
        auto area = button.getLocalBounds().toFloat().reduced (0.5f);
        const auto boxSize = juce::jmin (20.0f, area.getHeight() - 4.0f);
        auto box = area.removeFromLeft (boxSize + 8.0f).withSizeKeepingCentre (boxSize, boxSize);
        g.setColour (button.getToggleState() ? current.accent : current.surfaceRaised);
        g.fillRoundedRectangle (box, radius::small);
        g.setColour (current.line (over || down ? 1.6f : 1.0f));
        g.drawRoundedRectangle (box, radius::small, 1.0f);
        if (button.getToggleState())
        {
            juce::Path tick;
            tick.startNewSubPath (box.getX() + box.getWidth() * 0.22f, box.getCentreY());
            tick.lineTo (box.getCentreX() - box.getWidth() * 0.03f, box.getBottom() - box.getHeight() * 0.26f);
            tick.lineTo (box.getRight() - box.getWidth() * 0.18f, box.getY() + box.getHeight() * 0.28f);
            g.setColour (current.accentText);
            g.strokePath (tick, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
        }
        g.setColour (button.isEnabled() ? current.text : current.textMuted);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (button.getButtonText(), area.toNearestInt(), juce::Justification::centredLeft, true);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos, float,
                           float, juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (style != juce::Slider::LinearHorizontal && style != juce::Slider::LinearBar)
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, 0.0f, 0.0f, style, slider);
            return;
        }
        const auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
        const float trackHeight = juce::jmin (8.0f, area.getHeight() * 0.4f);
        auto track = area.withSizeKeepingCentre (area.getWidth(), trackHeight);
        g.setColour (current.dark ? current.background : current.surfaceRaised.darker (0.06f));
        g.fillRoundedRectangle (track, trackHeight * 0.5f);
        auto filled = track.withRight (sliderPos);
        g.setColour (slider.isEnabled() ? current.accent : current.textMuted);
        g.fillRoundedRectangle (filled, trackHeight * 0.5f);

        const float knob = juce::jmin (18.0f, area.getHeight());
        juce::Rectangle<float> thumb (sliderPos - knob * 0.5f, area.getCentreY() - knob * 0.5f, knob, knob);
        g.setColour (current.dark ? current.text : current.surface);
        g.fillEllipse (thumb);
        g.setColour (current.line (1.4f));
        g.drawEllipse (thumb, 1.0f);
    }

    void drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int,
                       juce::ComboBox& box) override
    {
        const auto area = juce::Rectangle<int> (0, 0, width, height).toFloat().reduced (0.5f);
        g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle (area, radius::medium);
        g.setColour (current.line (box.isMouseOver (true) ? 1.6f : 1.0f));
        g.drawRoundedRectangle (area, radius::medium, 1.0f);
        juce::Path arrow;
        const float ax = (float) width - 14.0f, ay = (float) height * 0.5f;
        arrow.addTriangle (ax - 4.5f, ay - 2.5f, ax + 4.5f, ay - 2.5f, ax, ay + 3.5f);
        g.setColour (current.textMuted);
        g.fillPath (arrow);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::FontOptions (13.0f); }
    juce::Font getPopupMenuFont() override { return juce::FontOptions (14.0f); }
    juce::Font getLabelFont (juce::Label&) override { return juce::FontOptions (13.0f); }

    void drawPopupMenuBackgroundWithOptions (juce::Graphics& g, int width, int height,
                                             const juce::PopupMenu::Options&) override
    {
        const auto area = juce::Rectangle<int> (0, 0, width, height).toFloat().reduced (0.5f);
        g.setColour (current.surfaceRaised);
        g.fillRoundedRectangle (area, radius::medium);
        g.setColour (current.line (1.0f));
        g.drawRoundedRectangle (area, radius::medium, 1.0f);
    }

private:
    Theme current;
};

// Helpers used by several components.
inline void fillCard (juce::Graphics& g, const Theme& theme, juce::Rectangle<float> area,
                      float cornerRadius = radius::large)
{
    g.setColour (theme.surface);
    g.fillRoundedRectangle (area, cornerRadius);
    g.setColour (theme.line (1.0f));
    g.drawRoundedRectangle (area.reduced (0.5f), cornerRadius, 1.0f);
}

inline void drawOverline (juce::Graphics& g, const Theme& theme, juce::Rectangle<int> area,
                          const juce::String& text)
{
    g.setColour (theme.textMuted);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold).withKerningFactor (0.08f));
    g.drawText (text.toUpperCase(), area, juce::Justification::centredLeft, true);
}

} // namespace lzrack
