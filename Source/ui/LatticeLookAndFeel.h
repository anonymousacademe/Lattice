#pragma once

#include "Theme.h"

// Draws the controls the way the FigCraft design specifies: arc knobs, pills, tiles, flat combo boxes.
class LatticeLookAndFeel : public juce::LookAndFeel_V4
{
public:
    LatticeLookAndFeel()
    {
        using namespace juce;
        auto scheme = getMidnightColourScheme();
        scheme.setUIColour (ColourScheme::windowBackground, Theme::windowBg);
        scheme.setUIColour (ColourScheme::widgetBackground, Theme::panelRaised);
        scheme.setUIColour (ColourScheme::menuBackground, Theme::panelRaised);
        scheme.setUIColour (ColourScheme::outline, Theme::panelEdge);
        scheme.setUIColour (ColourScheme::defaultText, Theme::text);
        scheme.setUIColour (ColourScheme::defaultFill, Theme::accent);
        scheme.setUIColour (ColourScheme::highlightedText, Theme::text);
        scheme.setUIColour (ColourScheme::highlightedFill, Theme::accentFill);
        scheme.setUIColour (ColourScheme::menuText, Theme::text);
        setColourScheme (scheme);

        setColour (PopupMenu::backgroundColourId, Theme::panelRaised);
        setColour (PopupMenu::textColourId, Theme::text);
        setColour (PopupMenu::highlightedBackgroundColourId, Theme::accentFill);
        setColour (PopupMenu::highlightedTextColourId, Theme::text);
        setColour (ComboBox::textColourId, Theme::text);
        setColour (TooltipWindow::backgroundColourId, Theme::panelRaised);
        setColour (TooltipWindow::textColourId, Theme::text);
        setColour (TooltipWindow::outlineColourId, Theme::panelEdge);
    }

    // ---- Knob: cyan value arc over a dim track, dark cap, warm pointer tick between cap and arc.
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                           float startAngle, float endAngle, juce::Slider& slider) override
    {
        using namespace juce;
        const auto b = Rectangle<int> (x, y, width, height).toFloat();
        const float size = jmin (b.getWidth(), b.getHeight());
        const float s = size / 52.0f;                       // the design's dial is 52 px
        const auto c = b.getCentre();
        const float arcR = 24.5f * s, w = jmax (2.0f, 3.0f * s);
        const float angle = startAngle + pos * (endAngle - startAngle);

        Path track;
        track.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (Theme::arcTrack);
        g.strokePath (track, PathStrokeType (w, PathStrokeType::curved, PathStrokeType::rounded));

        if (pos > 0.002f)
        {
            Path value;
            value.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, startAngle, angle, true);
            g.setColour (slider.isEnabled() ? Theme::accent : Theme::accent.withAlpha (0.3f));
            g.strokePath (value, PathStrokeType (w, PathStrokeType::curved, PathStrokeType::rounded));
        }

        const float capR = 19.0f * s;
        g.setColour (Theme::knobBody);
        g.fillEllipse (c.x - capR, c.y - capR, 2.0f * capR, 2.0f * capR);
        g.setColour (slider.isMouseOverOrDragging() ? Theme::textDim : Theme::panelEdge);
        g.drawEllipse (c.x - capR, c.y - capR, 2.0f * capR, 2.0f * capR, 1.0f);

        // Pointer: a thin warm line from near the centre out to the ring, like the design's arc wedge.
        const float a0 = 6.0f * s, a1 = 22.5f * s;
        const float sx = std::sin (angle), cy = -std::cos (angle);
        g.setColour (Theme::warm);
        g.drawLine (c.x + sx * a0, c.y + cy * a0, c.x + sx * a1, c.y + cy * a1, jmax (1.5f, 2.0f * s));
    }

    // ---- Pills and tiles. A button with the "pill" property is fully rounded; others are tiles.
    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                               bool highlighted, bool down) override
    {
        const auto r = button.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = button.getToggleState();
        const float radius = button.getProperties().contains ("pill") ? r.getHeight() * 0.5f : 6.0f;
        auto fill = on ? Theme::accentFill : Theme::panelRaised;
        if (highlighted) fill = fill.brighter (0.12f);
        if (down)        fill = fill.brighter (0.2f);
        g.setColour (fill);
        g.fillRoundedRectangle (r, radius);
        g.setColour (on ? Theme::accent : Theme::panelEdge);
        g.drawRoundedRectangle (r, radius, 1.0f);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int) override
    {
        return juce::Font (juce::FontOptions (11.0f, juce::Font::bold));
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        g.setFont (getTextButtonFont (b, b.getHeight()));
        g.setColour (b.getToggleState() ? Theme::text : Theme::textDim);
        g.drawText (b.getButtonText(), b.getLocalBounds().reduced (4, 0), juce::Justification::centred, true);
    }

    // ---- Combo boxes: a raised box with a chevron; "flat" ones (the preset name) draw only text.
    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        if (box.getProperties().contains ("flat"))
            return;
        const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h).reduced (0.5f);
        g.setColour (Theme::panelRaised);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (box.hasKeyboardFocus (true) ? Theme::accent : Theme::panelEdge);
        g.drawRoundedRectangle (r, 6.0f, 1.0f);

        juce::Path chevron;
        const float cx = (float) w - 16.0f, cy = (float) h * 0.5f;
        chevron.startNewSubPath (cx - 4.0f, cy - 2.0f);
        chevron.lineTo (cx, cy + 2.0f);
        chevron.lineTo (cx + 4.0f, cy - 2.0f);
        g.setColour (Theme::textDim);
        g.strokePath (chevron, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    juce::Font getComboBoxFont (juce::ComboBox& box) override
    {
        return juce::Font (juce::FontOptions (box.getProperties().contains ("flat") ? 14.0f : 12.0f));
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        const bool flat = box.getProperties().contains ("flat");
        label.setBounds (flat ? box.getLocalBounds() : box.getLocalBounds().withTrimmedLeft (10).withTrimmedRight (26));
        label.setFont (getComboBoxFont (box));
        label.setJustificationType (flat ? juce::Justification::centred : juce::Justification::centredLeft);
    }
};
