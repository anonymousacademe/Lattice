#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "Theme.h"

using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

inline float textWidth (const juce::Font& font, const juce::String& s)
{
    juce::GlyphArrangement ga;
    ga.addLineOfText (font, s, 0.0f, 0.0f);
    return ga.getBoundingBox (0, -1, true).getWidth();
}

// Dot, caps title and a hairline that fills the rest of the row (the Gravity section header).
class SectionHeader : public juce::Component
{
public:
    explicit SectionHeader (const juce::String& t) : title (t.toUpperCase()) { setInterceptsMouseClicks (false, false); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (Theme::accent);
        g.fillEllipse (2.0f, r.getCentreY() - 2.5f, 5.0f, 5.0f);

        const juce::Font font (juce::FontOptions (10.0f, juce::Font::bold));
        g.setFont (font);
        g.setColour (Theme::text);
        const float tw = textWidth (font, title) + 1.0f * (float) title.length();   // + tracking
        g.drawText (title, juce::Rectangle<float> (14.0f, 0.0f, tw + 4.0f, r.getHeight()), juce::Justification::centredLeft, false);

        g.setColour (Theme::panelEdge);
        g.drawHorizontalLine ((int) r.getCentreY(), 14.0f + tw + 10.0f, r.getRight());
    }

private:
    juce::String title;
};

// A rotary slider bound to a parameter, with a caps name above the value.
class KnobCell : public juce::Component
{
public:
    KnobCell (juce::AudioProcessorValueTreeState& apvts, const char* paramId, const juce::String& name)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        attachment = std::make_unique<SliderAttachment> (apvts, paramId, slider);
        addAndMakeVisible (slider);

        for (auto* l : { &nameLabel, &valueLabel })
        {
            l->setJustificationType (juce::Justification::centred);
            l->setInterceptsMouseClicks (false, false);
            addAndMakeVisible (*l);
        }
        nameLabel.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
        nameLabel.setColour (juce::Label::textColourId, Theme::textDim);
        valueLabel.setFont (juce::Font (juce::FontOptions (10.0f)));
        valueLabel.setColour (juce::Label::textColourId, Theme::text);
        setCaption (name);

        slider.onValueChange = [this] { refreshValue(); };
        refreshValue();
    }

    void setCaption (const juce::String& n)
    {
        nameLabel.setText (n.toUpperCase(), juce::dontSendNotification);
    }

    void resized() override
    {
        // Dial on top (capped at the design's 52 px), name and value stacked directly under it.
        auto r = getLocalBounds();
        const int d = juce::jmax (24, juce::jmin ({ r.getWidth(), 52, r.getHeight() - 30 }));
        slider.setBounds (r.removeFromTop (d).withSizeKeepingCentre (d, d));
        r.removeFromTop (3);
        nameLabel.setBounds (r.removeFromTop (13));
        valueLabel.setBounds (r.removeFromTop (13));
    }

private:
    void refreshValue() { valueLabel.setText (slider.getTextFromValue (slider.getValue()), juce::dontSendNotification); }

    juce::Slider slider;
    juce::Label nameLabel, valueLabel;
    std::unique_ptr<SliderAttachment> attachment;
};

// A caps label above a choice parameter's combo box.
class ComboCell : public juce::Component
{
public:
    ComboCell (juce::AudioProcessorValueTreeState& apvts, const char* paramId, const juce::String& name)
    {
        label.setText (name.toUpperCase(), juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
        label.setColour (juce::Label::textColourId, Theme::textDim);
        box.addItemList (apvts.getParameter (paramId)->getAllValueStrings(), 1);
        attachment = std::make_unique<ComboAttachment> (apvts, paramId, box);
        addAndMakeVisible (label);
        addAndMakeVisible (box);
    }

    void setCaption (const juce::String& n) { label.setText (n.toUpperCase(), juce::dontSendNotification); }

    void resized() override
    {
        auto r = getLocalBounds();
        label.setBounds (r.removeFromTop (14));
        box.setBounds (r.removeFromBottom (26));
    }

private:
    juce::Label label;
    juce::ComboBox box;
    std::unique_ptr<ComboAttachment> attachment;
};
