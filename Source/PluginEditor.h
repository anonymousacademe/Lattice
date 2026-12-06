#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "PluginProcessor.h"
#include "ui/LatticeLookAndFeel.h"
#include "ui/MeshCanvas.h"
#include "ui/Widgets.h"

class LatticeEditor : public juce::AudioProcessorEditor,
                      private juce::Timer
{
public:
    explicit LatticeEditor (LatticeProcessor&);
    ~LatticeEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Which LFO the modulation section shows (0 or 1); also used by the snapshot tool.
    void showLfo (int index);

private:
    KnobCell* addKnob (const char* paramId, const juce::String& name);
    ComboCell* addCombo (const char* paramId, const juce::String& name);
    juce::TextButton* addPill (juce::OwnedArray<juce::TextButton>& into, const juce::String& text, bool pill);
    SectionHeader* addSection (const juce::String& title);

    void setChoice (const char* paramId, int index);
    void pickShape (int index);
    void pickPreset (int index);
    void timerCallback() override;

    LatticeProcessor& proc;
    LatticeLookAndFeel lnf;

    MeshCanvas canvas;
    juce::ComboBox presetBox;
    juce::ArrowButton prevPreset { "prev", 0.5f, Theme::textDim }, nextPreset { "next", 0.0f, Theme::textDim };
    juce::Label status;

    juce::OwnedArray<KnobCell> knobStore;
    juce::OwnedArray<ComboCell> comboStore;
    juce::OwnedArray<SectionHeader> sectionStore;

    // Left panel
    SectionHeader *secExciter = nullptr, *secBody = nullptr, *secRattle = nullptr;
    juce::OwnedArray<juce::TextButton> exciterTiles;
    std::vector<KnobCell*> exciterKnobs, bodyKnobs, rattleKnobs;
    ComboCell* modeCombo = nullptr;

    // Centre
    juce::OwnedArray<juce::TextButton> shapeTiles;

    // Right panel
    SectionHeader *secMod = nullptr, *secOut = nullptr;
    juce::OwnedArray<juce::TextButton> lfoTabs;
    ComboCell* lfoCombos[2][2] {};
    std::vector<KnobCell*> lfoKnobs[2], outputKnobs, voiceKnobs;
    ComboCell *micCombo = nullptr, *oversampleCombo = nullptr;
    int currentLfo = 0;

    juce::Rectangle<int> wellBounds, pagerBounds;
    juce::MidiKeyboardComponent keyboard;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LatticeEditor)
};
