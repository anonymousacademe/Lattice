#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "PluginProcessor.h"
#include "ui/MeshCanvas.h"

class LatticeEditor : public juce::AudioProcessorEditor,
                      private juce::Timer
{
public:
    explicit LatticeEditor (LatticeProcessor&);
    ~LatticeEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    struct Row
    {
        juce::Label label;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::ComboBox> combo;
        std::unique_ptr<SliderAttachment> sAtt;
        std::unique_ptr<ComboAttachment> cAtt;
    };
    struct Section { juce::String title; std::vector<std::unique_ptr<Row>> rows; };

    void addSlider (Section&, const char* paramId, const juce::String& label);
    void addCombo (Section&, const char* paramId, const juce::String& label);
    void setChoice (const char* paramId, int index);
    void timerCallback() override;

    LatticeProcessor& proc;
    juce::LookAndFeel_V4 lnf;

    MeshCanvas canvas;
    juce::ComboBox shapeBox;
    std::unique_ptr<ComboAttachment> shapeAtt;
    juce::Label status;

    std::vector<Section> sections;

    juce::OwnedArray<juce::TextButton> shapeTiles, exciterTiles;

    juce::MidiKeyboardComponent keyboard;
    std::array<juce::Slider, 4> macros;
    std::array<juce::Label, 4> macroLabels;
    std::array<std::unique_ptr<SliderAttachment>, 4> macroAtts;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LatticeEditor)
};
