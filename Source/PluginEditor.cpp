#include "PluginEditor.h"

#include "ui/Theme.h"

namespace
{
    constexpr int kTopBar = 44, kInspectorW = 320, kPalette = 84, kKeyboard = 78, kRowH = 26, kTabH = 30;
}

LatticeEditor::LatticeEditor (LatticeProcessor& p)
    : AudioProcessorEditor (&p), proc (p), canvas (p),
      keyboard (p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    using namespace juce;

    auto scheme = LookAndFeel_V4::getMidnightColourScheme();
    scheme.setUIColour (LookAndFeel_V4::ColourScheme::windowBackground, Theme::windowBg);
    scheme.setUIColour (LookAndFeel_V4::ColourScheme::widgetBackground, Theme::panelBg);
    scheme.setUIColour (LookAndFeel_V4::ColourScheme::outline, Theme::panelEdge);
    scheme.setUIColour (LookAndFeel_V4::ColourScheme::defaultFill, Theme::accent);
    scheme.setUIColour (LookAndFeel_V4::ColourScheme::highlightedFill, Theme::tileOn);
    lnf.setColourScheme (scheme);
    lnf.setColour (Slider::thumbColourId, Theme::accent);
    lnf.setColour (Slider::trackColourId, Theme::accent.withAlpha (0.55f));
    lnf.setColour (Slider::rotarySliderFillColourId, Theme::accent);
    lnf.setColour (TextButton::buttonOnColourId, Theme::tileOn);
    lnf.setColour (TextButton::textColourOnId, Theme::accent);
    setLookAndFeel (&lnf);

    addAndMakeVisible (canvas);

    // Presets
    for (int i = 0; i < proc.getNumPrograms(); ++i)
        presetBox.addItem (proc.getProgramName (i), i + 1);
    presetBox.setSelectedItemIndex (proc.getCurrentProgram(), dontSendNotification);
    presetBox.onChange = [this] { pickPreset (presetBox.getSelectedItemIndex()); };
    prevPreset.onClick = [this] { const int n = proc.getNumPrograms(); pickPreset ((proc.getCurrentProgram() + n - 1) % n); };
    nextPreset.onClick = [this] { pickPreset ((proc.getCurrentProgram() + 1) % proc.getNumPrograms()); };
    addAndMakeVisible (presetBox);
    addAndMakeVisible (prevPreset);
    addAndMakeVisible (nextPreset);

    // Shape (not attached: picking a shape by hand also moves the mallet and mics)
    shapeBox.addItemList (proc.apvts.getParameter (ParamID::shape)->getAllValueStrings(), 1);
    shapeBox.setSelectedItemIndex ((int) proc.apvts.getRawParameterValue (ParamID::shape)->load(), dontSendNotification);
    shapeBox.onChange = [this] { pickShape (shapeBox.getSelectedItemIndex()); };
    addAndMakeVisible (shapeBox);

    status.setColour (Label::textColourId, Theme::textDim);
    status.setJustificationType (Justification::centredRight);
    addAndMakeVisible (status);

    // Inspector tabs
    tabs.push_back ({ "BODY", {} });
    addSlider (tabs.back(), ParamID::stiffness, "Stiffness");
    addSlider (tabs.back(), ParamID::decay, "Decay");
    addSlider (tabs.back(), ParamID::brightness, "Brightness");
    addSlider (tabs.back(), ParamID::tension, "Tension mod");
    addSlider (tabs.back(), ParamID::releaseMute, "Release mute");
    addSlider (tabs.back(), ParamID::transpose, "Transpose");
    addHeader (tabs.back(), "Rattle (snare wires, buzzing bridge)");
    addSlider (tabs.back(), ParamID::rattle, "Rattle");
    addSlider (tabs.back(), ParamID::rattleGap, "Gap");

    tabs.push_back ({ "EXCITE", {} });
    addCombo (tabs.back(), ParamID::exciter, "Type");
    addSlider (tabs.back(), ParamID::hardness, "Hardness");
    addSlider (tabs.back(), ParamID::bowSpeed, "Bow speed");
    addHeader (tabs.back(), "Roll (re-strikes while a key is held)");
    addSlider (tabs.back(), ParamID::rollRate, "Roll rate");
    addSlider (tabs.back(), ParamID::rollJitter, "Jitter");
    addHeader (tabs.back(), "Audio input");
    addCombo (tabs.back(), ParamID::playMode, "Mode");
    addSlider (tabs.back(), ParamID::inputGain, "Input drive");
    addSlider (tabs.back(), ParamID::resonatorNote, "Resonator note");

    tabs.push_back ({ "MOD", {} });
    addHeader (tabs.back(), "LFO 1");
    addCombo (tabs.back(), ParamID::lfo1Target, "Target");
    addCombo (tabs.back(), ParamID::lfo1Shape, "Shape");
    addSlider (tabs.back(), ParamID::lfo1Rate, "Rate");
    addSlider (tabs.back(), ParamID::lfo1Depth, "Depth");
    addHeader (tabs.back(), "LFO 2");
    addCombo (tabs.back(), ParamID::lfo2Target, "Target");
    addCombo (tabs.back(), ParamID::lfo2Shape, "Shape");
    addSlider (tabs.back(), ParamID::lfo2Rate, "Rate");
    addSlider (tabs.back(), ParamID::lfo2Depth, "Depth");

    tabs.push_back ({ "OUTPUT", {} });
    addSlider (tabs.back(), ParamID::gain, "Gain");
    addSlider (tabs.back(), ParamID::reverbMix, "Reverb mix");
    addSlider (tabs.back(), ParamID::reverbSize, "Reverb size");
    addCombo (tabs.back(), ParamID::micMode, "Mics read");
    addSlider (tabs.back(), ParamID::polyphony, "Polyphony");
    addSlider (tabs.back(), ParamID::bendRange, "Bend range");
    addCombo (tabs.back(), ParamID::oversampling, "Oversampling");

    for (int i = 0; i < (int) tabs.size(); ++i)
    {
        auto* b = tabButtons.add (new TextButton (tabs[(size_t) i].title));
        b->setConnectedEdges ((i > 0 ? Button::ConnectedOnLeft : 0) | (i + 1 < (int) tabs.size() ? Button::ConnectedOnRight : 0));
        b->onClick = [this, i] { showTab (i); };
        addAndMakeVisible (b);
    }

    // Bottom palette: shapes and exciters as tiles
    const auto shapes = proc.apvts.getParameter (ParamID::shape)->getAllValueStrings();
    for (int i = 0; i < shapes.size(); ++i)
    {
        auto* b = shapeTiles.add (new TextButton (shapes[i]));
        b->onClick = [this, i] { pickShape (i); };
        addAndMakeVisible (b);
    }
    const StringArray exNames { "Mallet", "Brush", "Bow", "Drone", "Audio in" };
    const StringArray exTips { "A single strike; set Roll rate for repeated hits",
                               "A soft, noisy swish",
                               "Stick-slip friction: hold a key to sustain",
                               "A driven coil at the note's pitch: hold a key to sustain",
                               "Only the audio input excites the body" };
    for (int i = 0; i < exNames.size(); ++i)
    {
        auto* b = exciterTiles.add (new TextButton (exNames[i]));
        b->setTooltip (exTips[i]);
        b->onClick = [this, i] { setChoice (ParamID::exciter, i); };
        addAndMakeVisible (b);
    }

    keyboard.setAvailableRange (24, 96);
    addAndMakeVisible (keyboard);

    const std::array<const char*, 4> macroIds { ParamID::decay, ParamID::brightness, ParamID::hardness, ParamID::reverbMix };
    const std::array<const char*, 4> macroNames { "Decay", "Bright", "Hard", "Reverb" };
    for (size_t i = 0; i < 4; ++i)
    {
        macros[i].setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        macros[i].setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        macroAtts[i] = std::make_unique<SliderAttachment> (proc.apvts, macroIds[i], macros[i]);
        addAndMakeVisible (macros[i]);
        macroLabels[i].setText (macroNames[i], dontSendNotification);
        macroLabels[i].setJustificationType (Justification::centred);
        macroLabels[i].setColour (Label::textColourId, Theme::textDim);
        macroLabels[i].setFont (FontOptions (11.0f));
        addAndMakeVisible (macroLabels[i]);
    }

    showTab (0);
    setResizable (true, true);
    setResizeLimits (1000, 700, 2200, 1400);
    setSize (1200, 800);
    timerCallback();
    startTimerHz (8);
}

LatticeEditor::~LatticeEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void LatticeEditor::addSlider (Tab& t, const char* id, const juce::String& text)
{
    auto row = std::make_unique<Row>();
    row->label.setText (text, juce::dontSendNotification);
    row->label.setColour (juce::Label::textColourId, Theme::text);
    row->slider = std::make_unique<juce::Slider> (juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
    row->slider->setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 20);
    row->sAtt = std::make_unique<SliderAttachment> (proc.apvts, id, *row->slider);
    addChildComponent (row->label);
    addChildComponent (*row->slider);
    t.rows.push_back (std::move (row));
}

void LatticeEditor::addCombo (Tab& t, const char* id, const juce::String& text)
{
    auto row = std::make_unique<Row>();
    row->label.setText (text, juce::dontSendNotification);
    row->label.setColour (juce::Label::textColourId, Theme::text);
    row->combo = std::make_unique<juce::ComboBox>();
    row->combo->addItemList (proc.apvts.getParameter (id)->getAllValueStrings(), 1);
    row->cAtt = std::make_unique<ComboAttachment> (proc.apvts, id, *row->combo);
    addChildComponent (row->label);
    addChildComponent (*row->combo);
    t.rows.push_back (std::move (row));
}

void LatticeEditor::addHeader (Tab& t, const juce::String& text)
{
    auto row = std::make_unique<Row>();
    row->header = true;
    row->label.setText (text, juce::dontSendNotification);
    row->label.setColour (juce::Label::textColourId, Theme::textDim);
    row->label.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    addChildComponent (row->label);
    t.rows.push_back (std::move (row));
}

void LatticeEditor::showTab (int index)
{
    currentTab = juce::jlimit (0, (int) tabs.size() - 1, index);
    for (int i = 0; i < (int) tabs.size(); ++i)
    {
        const bool on = i == currentTab;
        tabButtons[i]->setToggleState (on, juce::dontSendNotification);
        for (auto& r : tabs[(size_t) i].rows)
        {
            r->label.setVisible (on);
            if (r->slider) r->slider->setVisible (on);
            if (r->combo)  r->combo->setVisible (on);
        }
    }
    resized();
    repaint();
}

void LatticeEditor::setChoice (const char* id, int index)
{
    if (auto* param = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (id)))
    {
        param->beginChangeGesture();
        *param = index;
        param->endChangeGesture();
    }
}

void LatticeEditor::pickShape (int index)
{
    if (index < 0)
        return;
    const int current = (int) proc.apvts.getRawParameterValue (ParamID::shape)->load();
    if (index == current)
        return;
    setChoice (ParamID::shape, index);
    proc.applySceneLayout (index);
}

void LatticeEditor::pickPreset (int index)
{
    if (index < 0)
        return;
    proc.setCurrentProgram (index);
    presetBox.setSelectedItemIndex (index, juce::dontSendNotification);
    proc.updateHostDisplay (juce::AudioProcessor::ChangeDetails().withProgramChanged (true));
}

void LatticeEditor::timerCallback()
{
    const int shape = (int) proc.apvts.getRawParameterValue (ParamID::shape)->load();
    const int ex = (int) proc.apvts.getRawParameterValue (ParamID::exciter)->load();
    for (int i = 0; i < shapeTiles.size(); ++i)   shapeTiles[i]->setToggleState (i == shape, juce::dontSendNotification);
    for (int i = 0; i < exciterTiles.size(); ++i) exciterTiles[i]->setToggleState (i == ex, juce::dontSendNotification);
    if (shapeBox.getSelectedItemIndex() != shape)
        shapeBox.setSelectedItemIndex (shape, juce::dontSendNotification);
    if (presetBox.getSelectedItemIndex() != proc.getCurrentProgram())
        presetBox.setSelectedItemIndex (proc.getCurrentProgram(), juce::dontSendNotification);

    // The Hardness control means something different for each exciter.
    static const char* hardNames[] = { "Hardness", "Brush length", "Bow pressure", "Drone level", "Hardness" };
    tabs[1].rows[1]->label.setText (hardNames[juce::jlimit (0, 4, ex)], juce::dontSendNotification);
    tabs[1].rows[2]->label.setText (ex == 3 ? "Detune + air" : "Bow speed", juce::dontSendNotification);

    // Pitch ceiling of the explicit scheme at the highest (4x) internal rate.
    double maxHz = 0.0;
    if (auto g = proc.getDisplayGeometry())
    {
        const double fs = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0;
        maxHz = fs * 4.0 / juce::MathConstants<double>::pi
              * std::asin (juce::jmin (1.0, std::sqrt (0.95 * 4.0 / g->lambdaMax * g->lambdaMin) / 2.0));
    }
    const int maxNote = maxHz > 0.0 ? (int) std::floor (69.0 + 12.0 * std::log2 (maxHz / 440.0)) : 0;
    status.setText (juce::String::formatted ("Voices %d   CPU %d%%   Highest pitch %s",
                                             proc.getEngine().getActiveVoices(),
                                             (int) std::round (proc.getCpuLoad() * 100.0),
                                             juce::MidiMessage::getMidiNoteName (maxNote, true, true, 4).toRawUTF8()),
                    juce::dontSendNotification);
}

void LatticeEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::windowBg);
    auto b = getLocalBounds();

    auto top = b.removeFromTop (kTopBar);
    g.setColour (Theme::panelBg);
    g.fillRect (top);
    g.setColour (Theme::accent);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("LATTICE", top.reduced (16, 0), juce::Justification::centredLeft);

    auto inspector = getLocalBounds().withTrimmedTop (kTopBar).withTrimmedBottom (kKeyboard + kPalette)
                                     .removeFromRight (kInspectorW);
    g.setColour (Theme::panelBg);
    g.fillRect (inspector);
    g.setColour (Theme::panelEdge);
    g.drawVerticalLine (inspector.getX(), (float) inspector.getY(), (float) inspector.getBottom());

    auto palette = getLocalBounds().withTrimmedBottom (kKeyboard).removeFromBottom (kPalette);
    g.setColour (Theme::panelBg);
    g.fillRect (palette);
    g.setColour (Theme::panelEdge);
    g.drawHorizontalLine (palette.getY(), (float) palette.getX(), (float) palette.getRight());
    g.setColour (Theme::textDim);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    auto rows = palette.reduced (12, 6);
    g.drawText ("BODY", rows.removeFromTop (rows.getHeight() / 2).removeFromLeft (70), juce::Justification::centredLeft);
    g.drawText ("EXCITER", rows.removeFromLeft (70), juce::Justification::centredLeft);
}

void LatticeEditor::resized()
{
    auto b = getLocalBounds();
    auto top = b.removeFromTop (kTopBar).reduced (0, 8);
    top.removeFromLeft (130);
    prevPreset.setBounds (top.removeFromLeft (26));
    presetBox.setBounds (top.removeFromLeft (210).reduced (2, 0));
    nextPreset.setBounds (top.removeFromLeft (26));
    top.removeFromLeft (14);
    shapeBox.setBounds (top.removeFromLeft (150));
    status.setBounds (top.reduced (16, 0));

    auto keys = b.removeFromBottom (kKeyboard);
    auto macroArea = keys.removeFromRight (kInspectorW).reduced (10, 4);
    const int mw = macroArea.getWidth() / 4;
    for (size_t i = 0; i < 4; ++i)
    {
        auto cell = macroArea.removeFromLeft (mw);
        macroLabels[i].setBounds (cell.removeFromBottom (16));
        macros[i].setBounds (cell);
    }
    keyboard.setBounds (keys.reduced (4));
    const int whiteKeys = 43;   // C1..C7 inclusive (24..96)
    keyboard.setLowestVisibleKey (24);
    keyboard.setKeyWidth ((float) keyboard.getWidth() / (float) whiteKeys);

    auto palette = b.removeFromBottom (kPalette).reduced (12, 6);
    auto shapeRow = palette.removeFromTop (palette.getHeight() / 2).withTrimmedLeft (70).reduced (0, 3);
    auto exRow = palette.withTrimmedLeft (70).reduced (0, 3);
    {
        const int gap = 5, n = shapeTiles.size();
        const int w = (shapeRow.getWidth() - gap * (n - 1)) / n;
        for (auto* t : shapeTiles) { t->setBounds (shapeRow.removeFromLeft (w)); shapeRow.removeFromLeft (gap); }
    }
    for (auto* t : exciterTiles) { t->setBounds (exRow.removeFromLeft (96)); exRow.removeFromLeft (5); }

    auto inspector = b.removeFromRight (kInspectorW).reduced (14, 10);
    auto tabRow = inspector.removeFromTop (kTabH);
    const int tw = tabRow.getWidth() / juce::jmax (1, tabButtons.size());
    for (auto* t : tabButtons) t->setBounds (tabRow.removeFromLeft (tw));
    inspector.removeFromTop (10);

    for (auto& r : tabs[(size_t) currentTab].rows)
    {
        auto row = inspector.removeFromTop (kRowH).withTrimmedBottom (4);
        if (r->header)
        {
            row = row.withTrimmedTop (2);
            r->label.setBounds (row);
            continue;
        }
        r->label.setBounds (row.removeFromLeft (104));
        if (r->slider) r->slider->setBounds (row);
        if (r->combo)  r->combo->setBounds (row.reduced (0, 1));
    }

    canvas.setBounds (b);
}
