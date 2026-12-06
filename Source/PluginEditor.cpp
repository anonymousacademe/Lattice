#include "PluginEditor.h"

#include "ui/Theme.h"

namespace
{
    constexpr int kTopBar = 44, kInspectorW = 310, kPalette = 64, kKeyboard = 78, kRowH = 26, kHeaderH = 26;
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

    shapeBox.addItemList (proc.apvts.getParameter (ParamID::shape)->getAllValueStrings(), 1);
    shapeAtt = std::make_unique<ComboAttachment> (proc.apvts, ParamID::shape, shapeBox);
    addAndMakeVisible (shapeBox);

    status.setColour (Label::textColourId, Theme::textDim);
    status.setJustificationType (Justification::centredRight);
    addAndMakeVisible (status);

    sections.push_back ({ "BODY", {} });
    addSlider (sections.back(), ParamID::stiffness, "Stiffness");
    addSlider (sections.back(), ParamID::decay, "Decay");
    addSlider (sections.back(), ParamID::brightness, "Brightness");
    addSlider (sections.back(), ParamID::tension, "Tension mod");
    addSlider (sections.back(), ParamID::transpose, "Transpose");

    sections.push_back ({ "EXCITER", {} });
    addCombo (sections.back(), ParamID::exciter, "Type");
    addSlider (sections.back(), ParamID::hardness, "Hardness");
    addCombo (sections.back(), ParamID::playMode, "Mode");
    addSlider (sections.back(), ParamID::inputGain, "Input drive");
    addSlider (sections.back(), ParamID::resonatorNote, "Resonator note");

    sections.push_back ({ "OUTPUT", {} });
    addSlider (sections.back(), ParamID::gain, "Gain");
    addCombo (sections.back(), ParamID::micMode, "Mics read");
    addSlider (sections.back(), ParamID::polyphony, "Polyphony");
    addSlider (sections.back(), ParamID::releaseMute, "Release mute");
    addSlider (sections.back(), ParamID::bendRange, "Bend range");
    addCombo (sections.back(), ParamID::oversampling, "Min oversampling");

    // Bottom palette: shapes and exciters as tiles
    const auto shapes = proc.apvts.getParameter (ParamID::shape)->getAllValueStrings();
    for (int i = 0; i < shapes.size(); ++i)
    {
        auto* b = shapeTiles.add (new TextButton (shapes[i]));
        b->setClickingTogglesState (false);
        b->onClick = [this, i] { setChoice (ParamID::shape, i); };
        addAndMakeVisible (b);
    }
    const StringArray exNames { "Mallet", "Brush", "Audio in" };
    for (int i = 0; i < exNames.size(); ++i)
    {
        auto* b = exciterTiles.add (new TextButton (exNames[i]));
        b->onClick = [this, i] { setChoice (ParamID::exciter, i); };
        addAndMakeVisible (b);
    }

    keyboard.setAvailableRange (24, 96);
    addAndMakeVisible (keyboard);

    const std::array<const char*, 4> macroIds { ParamID::decay, ParamID::brightness, ParamID::hardness, ParamID::tension };
    const std::array<const char*, 4> macroNames { "Decay", "Bright", "Hard", "Tension" };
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

    setResizable (true, true);
    setResizeLimits (980, 680, 2000, 1400);
    setSize (1180, 780);
    startTimerHz (8);
}

LatticeEditor::~LatticeEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void LatticeEditor::addSlider (Section& s, const char* id, const juce::String& text)
{
    auto row = std::make_unique<Row>();
    row->label.setText (text, juce::dontSendNotification);
    row->label.setColour (juce::Label::textColourId, Theme::text);
    row->slider = std::make_unique<juce::Slider> (juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
    row->slider->setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
    row->sAtt = std::make_unique<SliderAttachment> (proc.apvts, id, *row->slider);
    addAndMakeVisible (row->label);
    addAndMakeVisible (*row->slider);
    s.rows.push_back (std::move (row));
}

void LatticeEditor::addCombo (Section& s, const char* id, const juce::String& text)
{
    auto row = std::make_unique<Row>();
    row->label.setText (text, juce::dontSendNotification);
    row->label.setColour (juce::Label::textColourId, Theme::text);
    row->combo = std::make_unique<juce::ComboBox>();
    row->combo->addItemList (proc.apvts.getParameter (id)->getAllValueStrings(), 1);
    row->cAtt = std::make_unique<ComboAttachment> (proc.apvts, id, *row->combo);
    addAndMakeVisible (row->label);
    addAndMakeVisible (*row->combo);
    s.rows.push_back (std::move (row));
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

void LatticeEditor::timerCallback()
{
    const int shape = (int) proc.apvts.getRawParameterValue (ParamID::shape)->load();
    const int ex = (int) proc.apvts.getRawParameterValue (ParamID::exciter)->load();
    for (int i = 0; i < shapeTiles.size(); ++i)   shapeTiles[i]->setToggleState (i == shape, juce::dontSendNotification);
    for (int i = 0; i < exciterTiles.size(); ++i) exciterTiles[i]->setToggleState (i == ex, juce::dontSendNotification);

    // Pitch ceiling of the explicit scheme at the highest (4x) internal rate.
    double maxHz = 0.0;
    if (auto g = proc.getDisplayGeometry())
    {
        const double fs = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0;
        maxHz = fs * 4.0 / juce::MathConstants<double>::pi
              * std::asin (juce::jmin (1.0, std::sqrt (0.95 * 4.0 / g->lambdaMax * g->lambdaMin) / 2.0));
    }
    const int maxNote = maxHz > 0.0 ? (int) std::floor (69.0 + 12.0 * std::log2 (maxHz / 440.0)) : 0;
    status.setText (juce::String::formatted ("Voices %d   CPU %d%%   Highest pitch %s (%.0f Hz)",
                                             proc.getEngine().getActiveVoices(),
                                             (int) std::round (proc.getCpuLoad() * 100.0),
                                             juce::MidiMessage::getMidiNoteName (maxNote, true, true, 4).toRawUTF8(),
                                             maxHz),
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

    // Section headers
    int y = inspector.getY() + 8;
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    for (const auto& s : sections)
    {
        g.setColour (Theme::textDim);
        g.drawText (s.title, inspector.getX() + 14, y, kInspectorW - 28, kHeaderH, juce::Justification::centredLeft);
        g.setColour (Theme::panelEdge);
        g.drawHorizontalLine (y + kHeaderH - 4, (float) inspector.getX() + 14, (float) inspector.getRight() - 14);
        y += kHeaderH + (int) s.rows.size() * kRowH + 6;
    }

    auto palette = getLocalBounds().withTrimmedBottom (kKeyboard).removeFromBottom (kPalette);
    g.setColour (Theme::panelBg);
    g.fillRect (palette);
    g.setColour (Theme::textDim);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("BODY", palette.getX() + 12, palette.getY() + 4, 80, 14, juce::Justification::left);
    const int exX = palette.getX() + 12 + shapeTiles.size() * 96 + 24;
    g.drawText ("EXCITER", exX, palette.getY() + 4, 80, 14, juce::Justification::left);
}

void LatticeEditor::resized()
{
    auto b = getLocalBounds();
    auto top = b.removeFromTop (kTopBar);
    shapeBox.setBounds (top.withTrimmedLeft (140).removeFromLeft (170).reduced (0, 8));
    status.setBounds (top.reduced (16, 0).withTrimmedLeft (340));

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

    auto palette = b.removeFromBottom (kPalette);
    auto tiles = palette.withTrimmedTop (20).reduced (12, 6);
    for (auto* t : shapeTiles)
    {
        t->setBounds (tiles.removeFromLeft (90));
        tiles.removeFromLeft (6);
    }
    tiles.removeFromLeft (24);
    for (auto* t : exciterTiles)
    {
        t->setBounds (tiles.removeFromLeft (90));
        tiles.removeFromLeft (6);
    }

    auto inspector = b.removeFromRight (kInspectorW);
    int y = inspector.getY() + 8;
    for (auto& s : sections)
    {
        y += kHeaderH;
        for (auto& r : s.rows)
        {
            juce::Rectangle<int> row (inspector.getX() + 14, y, kInspectorW - 28, kRowH - 4);
            r->label.setBounds (row.removeFromLeft (108));
            if (r->slider) r->slider->setBounds (row);
            if (r->combo)  r->combo->setBounds (row.reduced (0, 1));
            y += kRowH;
        }
        y += 6;
    }

    canvas.setBounds (b);
}
