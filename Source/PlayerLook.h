#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// Flat take on a black amp pedal: charcoal body, white legends, a blue-black colour display
// and red LED rings on the switches.
namespace PlayerColours
{
    const juce::Colour body      { 0xff1b1c1e };
    const juce::Colour plate     { 0xff26282b };
    const juce::Colour frame     { 0xff3a3d42 };
    const juce::Colour legend    { 0xffeeeeee };
    const juce::Colour dim       { 0xff8a8e94 };
    const juce::Colour accent    { 0xffe8432e }; // LED red
    const juce::Colour accentOff { 0xff4a1a15 };
    const juce::Colour lcd       { 0xff0a1424 };
    const juce::Colour lcdText   { 0xffffffff };
    const juce::Colour lcdDim    { 0xff7d93b5 };
    const juce::Colour lcdHi     { 0xff3fa9ff };
    const juce::Colour knob      { 0xff111213 };
}

class PlayerLook : public juce::LookAndFeel_V4
{
public:
    PlayerLook()
    {
        using namespace PlayerColours;
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff202124));
        setColour (juce::PopupMenu::textColourId, legend);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.darker (0.3f));
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour (juce::ComboBox::backgroundColourId, lcd);
        setColour (juce::ComboBox::textColourId, lcdText);
        setColour (juce::ComboBox::outlineColourId, frame);
        setColour (juce::ComboBox::arrowColourId, lcdDim);
        setColour (juce::TextButton::buttonColourId, plate);
        setColour (juce::TextButton::buttonOnColourId, accent);
        setColour (juce::TextButton::textColourOffId, legend);
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        setColour (juce::ToggleButton::textColourId, legend);
        setColour (juce::ToggleButton::tickColourId, accent);
        setColour (juce::ToggleButton::tickDisabledColourId, dim);
        setColour (juce::Label::textColourId, legend);
        setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff202124));
        setColour (juce::TooltipWindow::textColourId, legend);
    }

    static juce::Font font (float size = 11.0f, bool bold = true)
    {
        static const juce::String name = []
        {
            const auto installed = juce::Font::findAllTypefaceNames();
            for (auto* wanted : { "Helvetica Neue", "Inter", "Arial", "DejaVu Sans" })
                if (installed.contains (wanted))
                    return juce::String (wanted);
            return juce::Font::getDefaultSansSerifFontName();
        }();
        return juce::Font (juce::FontOptions (name, size, bold ? juce::Font::bold : juce::Font::plain));
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return font (juce::jmin (12.0f, h * 0.45f)); }
    juce::Font getComboBoxFont (juce::ComboBox&) override             { return font (12.0f, false); }
    juce::Font getPopupMenuFont() override                            { return font (13.0f, false); }
    juce::Font getLabelFont (juce::Label&) override                   { return font (11.0f); }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto c = b.getToggleState() ? findColour (juce::TextButton::buttonOnColourId) : bg;
        if (down) c = c.brighter (0.15f); else if (over) c = c.brighter (0.07f);
        g.setColour (c);
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (PlayerColours::frame);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float start, float end, juce::Slider& s) override
    {
        using namespace PlayerColours;
        const bool live = s.getProperties()["touched"];
        const auto size = (float) juce::jmin (w, h) - 6.0f;
        const auto c = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).getCentre();
        const auto r = size * 0.5f;
        const auto angle = start + pos * (end - start);

        // Track and value arc
        juce::Path track, value;
        track.addCentredArc (c.x, c.y, r, r, 0.0f, start, end, true);
        value.addCentredArc (c.x, c.y, r, r, 0.0f, start, angle, true);
        g.setColour (frame);
        g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (live ? accent : dim.withAlpha (0.55f));
        g.strokePath (value, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Knob cap
        const auto kr = r - 7.0f;
        g.setColour (knob);
        g.fillEllipse (c.x - kr, c.y - kr, kr * 2, kr * 2);
        g.setColour (frame.brighter (0.2f));
        g.drawEllipse (c.x - kr, c.y - kr, kr * 2, kr * 2, 1.0f);
        juce::Path pointer;
        pointer.addRoundedRectangle (-1.5f, -kr + 3.0f, 3.0f, kr * 0.55f, 1.5f);
        g.setColour (live ? legend : dim);
        g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (c));
    }
};
