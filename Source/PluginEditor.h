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

    // For the snapshot tool.
    void showTab (int index);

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
        bool header = false;
    };
    struct Tab { juce::String title; std::vector<std::unique_ptr<Row>> rows; };

    void addSlider (Tab&, const char* paramId, const juce::String& label);
    void addCombo (Tab&, const char* paramId, const juce::String& label);
    void addHeader (Tab&, const juce::String& text);
    void setChoice (const char* paramId, int index);
    void pickShape (int index);
    void pickPreset (int index);
    void timerCallback() override;

    LatticeProcessor& proc;
    juce::LookAndFeel_V4 lnf;

    MeshCanvas canvas;
    juce::ComboBox presetBox, shapeBox;
    juce::TextButton prevPreset { "<" }, nextPreset { ">" };
    juce::Label status;

    std::vector<Tab> tabs;
    juce::OwnedArray<juce::TextButton> tabButtons;
    int currentTab = 0;

    juce::OwnedArray<juce::TextButton> shapeTiles, exciterTiles;

    juce::MidiKeyboardComponent keyboard;
    std::array<juce::Slider, 4> macros;
    std::array<juce::Label, 4> macroLabels;
    std::array<std::unique_ptr<SliderAttachment>, 4> macroAtts;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LatticeEditor)
};
