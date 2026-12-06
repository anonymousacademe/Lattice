#include "PluginEditor.h"

namespace
{
    // Lay out knobs three to a row inside `area`, consuming the rows used.
    void layoutKnobs (juce::Rectangle<int>& area, const std::vector<KnobCell*>& cells, int cellH)
    {
        const int cols = 3, cellW = area.getWidth() / cols;
        for (size_t i = 0; i < cells.size(); i += (size_t) cols)
        {
            auto row = area.removeFromTop (cellH);
            for (size_t k = i; k < juce::jmin (cells.size(), i + (size_t) cols); ++k)
                cells[k]->setBounds (row.removeFromLeft (cellW));
        }
    }

    // Lay out pills by text width (so short and long labels both fit), squeezing if the row is too tight.
    void layoutPills (juce::Rectangle<int> row, const juce::OwnedArray<juce::TextButton>& pills, int gap)
    {
        const juce::Font font (juce::FontOptions (11.0f, juce::Font::bold));
        std::vector<float> w;
        float total = (float) gap * (float) (pills.size() - 1);
        for (auto* p : pills) { w.push_back (textWidth (font, p->getButtonText()) + 20.0f); total += w.back(); }
        const float k = total > (float) row.getWidth() ? ((float) row.getWidth() - (float) gap * (float) (pills.size() - 1)) / (total - (float) gap * (float) (pills.size() - 1)) : 1.0f;
        for (int i = 0; i < pills.size(); ++i)
        {
            pills[i]->setBounds (row.removeFromLeft ((int) std::round (w[(size_t) i] * k)));
            row.removeFromLeft (gap);
        }
    }

    // Equal-width tiles in a row.
    void layoutTiles (juce::Rectangle<int> row, juce::OwnedArray<juce::TextButton>& tiles, int from, int count, int gap)
    {
        const int w = (row.getWidth() - gap * (count - 1)) / count;
        for (int i = from; i < from + count && i < tiles.size(); ++i)
        {
            tiles[i]->setBounds (row.removeFromLeft (w));
            row.removeFromLeft (gap);
        }
    }
}

LatticeEditor::LatticeEditor (LatticeProcessor& p)
    : AudioProcessorEditor (&p), proc (p), canvas (p),
      keyboard (p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    using namespace juce;

    setLookAndFeel (&lnf);
    addAndMakeVisible (canvas);

    // Top bar: preset pager and status
    for (int i = 0; i < proc.getNumPrograms(); ++i)
        presetBox.addItem (proc.getProgramName (i), i + 1);
    presetBox.getProperties().set ("flat", true);
    presetBox.setSelectedItemIndex (proc.getCurrentProgram(), dontSendNotification);
    presetBox.onChange = [this] { pickPreset (presetBox.getSelectedItemIndex()); };
    prevPreset.onClick = [this] { const int n = proc.getNumPrograms(); pickPreset ((proc.getCurrentProgram() + n - 1) % n); };
    nextPreset.onClick = [this] { pickPreset ((proc.getCurrentProgram() + 1) % proc.getNumPrograms()); };
    addAndMakeVisible (presetBox);
    addAndMakeVisible (prevPreset);
    addAndMakeVisible (nextPreset);

    status.setColour (Label::textColourId, Theme::textDim);
    status.setFont (Font (FontOptions (11.0f)));
    status.setJustificationType (Justification::centredRight);
    addAndMakeVisible (status);

    // Left panel: exciter, body, rattle
    secExciter = addSection ("Exciter");
    const StringArray exNames { "Mallet", "Brush", "Bow", "Drone", "Audio in" };
    const StringArray exTips { "A single strike; set Roll rate for repeated hits",
                               "A soft, noisy swish",
                               "Stick-slip friction: hold a key to sustain",
                               "A driven coil at the note's pitch: hold a key to sustain",
                               "Only the audio input excites the body" };
    for (int i = 0; i < exNames.size(); ++i)
    {
        auto* b = addPill (exciterTiles, exNames[i], true);
        b->setTooltip (exTips[i]);
        b->onClick = [this, i] { setChoice (ParamID::exciter, i); };
    }
    exciterKnobs = { addKnob (ParamID::hardness, "Hardness"), addKnob (ParamID::bowSpeed, "Bow speed"),
                     addKnob (ParamID::rollRate, "Roll rate"), addKnob (ParamID::rollJitter, "Jitter"),
                     addKnob (ParamID::inputGain, "Input drive"), addKnob (ParamID::resonatorNote, "Resonator") };
    modeCombo = addCombo (ParamID::playMode, "Mode");

    secBody = addSection ("Body");
    bodyKnobs = { addKnob (ParamID::stiffness, "Stiffness"), addKnob (ParamID::decay, "Decay"),
                  addKnob (ParamID::brightness, "Brightness"), addKnob (ParamID::tension, "Tension"),
                  addKnob (ParamID::releaseMute, "Mute"), addKnob (ParamID::transpose, "Transpose") };
    secRattle = addSection ("Rattle");
    rattleKnobs = { addKnob (ParamID::rattle, "Rattle"), addKnob (ParamID::rattleGap, "Gap") };

    // Centre: body shapes as tiles above the instrument
    const auto shapes = proc.apvts.getParameter (ParamID::shape)->getAllValueStrings();
    for (int i = 0; i < shapes.size(); ++i)
        addPill (shapeTiles, shapes[i], false)->onClick = [this, i] { pickShape (i); };

    // Right panel: modulation (one LFO shown at a time), output
    secMod = addSection ("Modulation");
    for (int i = 0; i < 2; ++i)
        addPill (lfoTabs, "LFO " + String (i + 1), true)->onClick = [this, i] { showLfo (i); };
    lfoCombos[0][0] = addCombo (ParamID::lfo1Target, "Target");
    lfoCombos[0][1] = addCombo (ParamID::lfo1Shape, "Shape");
    lfoCombos[1][0] = addCombo (ParamID::lfo2Target, "Target");
    lfoCombos[1][1] = addCombo (ParamID::lfo2Shape, "Shape");
    lfoKnobs[0] = { addKnob (ParamID::lfo1Rate, "Rate"), addKnob (ParamID::lfo1Depth, "Depth") };
    lfoKnobs[1] = { addKnob (ParamID::lfo2Rate, "Rate"), addKnob (ParamID::lfo2Depth, "Depth") };

    secOut = addSection ("Output");
    outputKnobs = { addKnob (ParamID::gain, "Gain"), addKnob (ParamID::reverbMix, "Reverb mix"), addKnob (ParamID::reverbSize, "Reverb size") };
    micCombo = addCombo (ParamID::micMode, "Mics read");
    oversampleCombo = addCombo (ParamID::oversampling, "Oversampling");
    voiceKnobs = { addKnob (ParamID::polyphony, "Polyphony"), addKnob (ParamID::bendRange, "Bend range") };

    keyboard.setAvailableRange (24, 96);
    keyboard.setColour (MidiKeyboardComponent::keyDownOverlayColourId, Theme::accent.withAlpha (0.55f));
    keyboard.setColour (MidiKeyboardComponent::mouseOverKeyOverlayColourId, Theme::accent.withAlpha (0.25f));
    addAndMakeVisible (keyboard);

    showLfo (0);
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

KnobCell* LatticeEditor::addKnob (const char* paramId, const juce::String& name)
{
    auto* k = knobStore.add (new KnobCell (proc.apvts, paramId, name));
    addAndMakeVisible (k);
    return k;
}

ComboCell* LatticeEditor::addCombo (const char* paramId, const juce::String& name)
{
    auto* c = comboStore.add (new ComboCell (proc.apvts, paramId, name));
    addAndMakeVisible (c);
    return c;
}

SectionHeader* LatticeEditor::addSection (const juce::String& title)
{
    auto* s = sectionStore.add (new SectionHeader (title));
    addAndMakeVisible (s);
    return s;
}

juce::TextButton* LatticeEditor::addPill (juce::OwnedArray<juce::TextButton>& into, const juce::String& text, bool pill)
{
    auto* b = into.add (new juce::TextButton (text));
    if (pill)
        b->getProperties().set ("pill", true);
    addAndMakeVisible (b);
    return b;
}

void LatticeEditor::showLfo (int index)
{
    currentLfo = juce::jlimit (0, 1, index);
    for (int i = 0; i < 2; ++i)
    {
        const bool on = i == currentLfo;
        lfoTabs[i]->setToggleState (on, juce::dontSendNotification);
        lfoCombos[i][0]->setVisible (on);
        lfoCombos[i][1]->setVisible (on);
        for (auto* k : lfoKnobs[i]) k->setVisible (on);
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
    if (presetBox.getSelectedItemIndex() != proc.getCurrentProgram())
        presetBox.setSelectedItemIndex (proc.getCurrentProgram(), juce::dontSendNotification);

    // The Hardness control means something different for each exciter.
    static const char* hardNames[] = { "Hardness", "Brush length", "Bow pressure", "Drone level", "Hardness" };
    exciterKnobs[0]->setCaption (hardNames[juce::jlimit (0, 4, ex)]);
    exciterKnobs[1]->setCaption (ex == 3 ? "Detune + air" : "Bow speed");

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
    using namespace Theme;
    g.fillAll (windowBg);
    auto b = getLocalBounds();

    // Top bar
    auto top = b.removeFromTop (topBarH);
    g.setColour (panelBg);
    g.fillRect (top);
    g.setColour (panelEdge);
    g.drawHorizontalLine (top.getBottom() - 1, 0.0f, (float) getWidth());
    g.setColour (accent);
    g.setFont (juce::Font (juce::FontOptions (20.0f, juce::Font::bold).withKerningFactor (0.12f)));
    g.drawText ("LATTICE", top.reduced (16, 0), juce::Justification::centredLeft);

    // Preset pager
    const auto pager = pagerBounds.toFloat().reduced (0.5f);
    g.setColour (canvasBg);
    g.fillRoundedRectangle (pager, 6.0f);
    g.setColour (panelEdge);
    g.drawRoundedRectangle (pager, 6.0f, 1.0f);

    // Side panels
    auto keys = b.removeFromBottom (keyboardH);
    g.setColour (panelBg);
    g.fillRect (b.removeFromLeft (sidePanelW));
    g.fillRect (b.removeFromRight (sidePanelW));
    g.setColour (panelEdge);
    g.drawVerticalLine (sidePanelW - 1, (float) top.getBottom(), (float) keys.getY());
    g.drawVerticalLine (getWidth() - sidePanelW, (float) top.getBottom(), (float) keys.getY());

    // Instrument well
    g.setColour (panelEdge);
    g.drawRoundedRectangle (wellBounds.toFloat().reduced (0.5f), 4.0f, 1.0f);

    // Keyboard strip
    g.setColour (panelBg);
    g.fillRect (keys);
    g.setColour (panelEdge);
    g.drawHorizontalLine (keys.getY(), 0.0f, (float) getWidth());
}

void LatticeEditor::resized()
{
    using namespace Theme;
    auto b = getLocalBounds();

    // Top bar
    auto top = b.removeFromTop (topBarH).reduced (16, 9);
    top.removeFromLeft (130);
    status.setBounds (top.removeFromRight (330));
    pagerBounds = juce::Rectangle<int> (juce::jmin (380, top.getWidth()), 30).withCentre ({ getWidth() / 2, topBarH / 2 });
    {
        auto r = pagerBounds;
        prevPreset.setBounds (r.removeFromLeft (30).reduced (10, 9));
        nextPreset.setBounds (r.removeFromRight (30).reduced (10, 9));
        presetBox.setBounds (r);
    }

    keyboard.setBounds (b.removeFromBottom (keyboardH).reduced (4));
    keyboard.setLowestVisibleKey (24);
    keyboard.setKeyWidth ((float) keyboard.getWidth() / 43.0f);   // C1..C7 inclusive

    auto left = b.removeFromLeft (sidePanelW).reduced (pad, pad);
    auto right = b.removeFromRight (sidePanelW).reduced (pad, pad);

    // One knob row height for both panels, shrunk when the window is short.
    const int leftFixed = 3 * (sectionH + gap) + (pillH + gap) + (comboH + gap) + 2 * gap;
    const int cellH = juce::jlimit (64, 90, (left.getHeight() - leftFixed) / 5);

    // Left panel
    secExciter->setBounds (left.removeFromTop (sectionH)); left.removeFromTop (gap);
    layoutPills (left.removeFromTop (pillH), exciterTiles, 2); left.removeFromTop (gap);
    layoutKnobs (left, exciterKnobs, cellH);
    left.removeFromTop (4);
    modeCombo->setBounds (left.removeFromTop (comboH).removeFromLeft (132)); left.removeFromTop (gap);
    secBody->setBounds (left.removeFromTop (sectionH)); left.removeFromTop (gap);
    layoutKnobs (left, bodyKnobs, cellH); left.removeFromTop (gap);
    secRattle->setBounds (left.removeFromTop (sectionH)); left.removeFromTop (gap);
    layoutKnobs (left, rattleKnobs, cellH);

    // Right panel
    secMod->setBounds (right.removeFromTop (sectionH)); right.removeFromTop (gap);
    layoutPills (right.removeFromTop (pillH), lfoTabs, 6); right.removeFromTop (gap);
    {
        auto row = right.removeFromTop (comboH);
        const int w = (row.getWidth() - 12) / 2;
        for (int i = 0; i < 2; ++i)
        {
            auto r = row;
            lfoCombos[i][0]->setBounds (r.removeFromLeft (w));
            r.removeFromLeft (12);
            lfoCombos[i][1]->setBounds (r.removeFromLeft (w));
        }
    }
    right.removeFromTop (gap);
    {
        auto a0 = right.removeFromTop (cellH);
        auto a1 = a0;
        layoutKnobs (a0, lfoKnobs[0], cellH);
        layoutKnobs (a1, lfoKnobs[1], cellH);
    }
    right.removeFromTop (gap);
    secOut->setBounds (right.removeFromTop (sectionH)); right.removeFromTop (gap);
    layoutKnobs (right, outputKnobs, cellH); right.removeFromTop (gap);
    {
        auto row = right.removeFromTop (comboH);
        const int w = (row.getWidth() - 12) / 2;
        micCombo->setBounds (row.removeFromLeft (w));
        row.removeFromLeft (12);
        oversampleCombo->setBounds (row.removeFromLeft (w));
    }
    right.removeFromTop (gap);
    layoutKnobs (right, voiceKnobs, cellH);

    // Centre: two rows of body tiles, then the instrument well
    auto centre = b.reduced (12, 12);
    layoutTiles (centre.removeFromTop (tileH), shapeTiles, 0, 5, 6);
    centre.removeFromTop (6);
    layoutTiles (centre.removeFromTop (tileH), shapeTiles, 5, 5, 6);
    centre.removeFromTop (10);
    wellBounds = centre;
    canvas.setBounds (centre.reduced (1));
}
