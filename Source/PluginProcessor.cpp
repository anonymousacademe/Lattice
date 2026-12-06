#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"

using namespace ps2d;

namespace
{
    juce::StringArray shapeNames()
    {
        juce::StringArray s;
        for (int i = 0; i < (int) ShapePreset::NumPresets; ++i)
            s.add (shapeName ((ShapePreset) i));
        return s;
    }

    float stiffnessToBending (ShapePreset shape, float stiffness)
    {
        return stiffness * stiffness * Geometry::maxBending (shape);
    }
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout LatticeProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    auto pct = [] (const char* id, const char* name, float def)
    {
        return std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (0.0f, 1.0f), def,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (
                                                          [] (float v, int) { return String (roundToInt (v * 100.0f)) + "%"; }));
    };
    auto withUnit = [] (const char* unit, int decimals)
    {
        return AudioParameterFloatAttributes().withLabel (unit).withStringFromValueFunction (
            [unit, decimals] (float v, int) { return String (v, decimals) + " " + unit; });
    };

    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::shape, 1 }, "Shape", shapeNames(), (int) ShapePreset::SquareMembrane));
    p.push_back (pct (ParamID::stiffness, "Stiffness", 0.3f));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::decay, 1 }, "Decay",
                                                        NormalisableRange<float> (0.05f, 15.0f, 0.0f, 0.35f), 2.5f,
                                                        withUnit ("s", 2)));
    p.push_back (pct (ParamID::brightness, "Brightness", 0.6f));
    p.push_back (pct (ParamID::tension, "Tension mod", 0.3f));
    p.push_back (pct (ParamID::releaseMute, "Release mute", 0.0f));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::exciter, 1 }, "Exciter",
                                                         StringArray { "Mallet", "Brush", "Bow", "Drone", "Audio only" }, 0));
    p.push_back (pct (ParamID::hardness, "Hardness", 0.6f));
    p.push_back (pct (ParamID::exciterX, "Exciter X", 0.31f));
    p.push_back (pct (ParamID::exciterY, "Exciter Y", 0.37f));
    p.push_back (pct (ParamID::micLX, "Mic L X", 0.62f));
    p.push_back (pct (ParamID::micLY, "Mic L Y", 0.58f));
    p.push_back (pct (ParamID::micRX, "Mic R X", 0.72f));
    p.push_back (pct (ParamID::micRY, "Mic R Y", 0.35f));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::micMode, 1 }, "Mic reads",
                                                         StringArray { "Velocity", "Displacement" }, 0));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::gain, 1 }, "Gain",
                                                        NormalisableRange<float> (-36.0f, 12.0f), 0.0f,
                                                        withUnit ("dB", 1)));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { ParamID::polyphony, 1 }, "Polyphony", 1, Engine::MaxVoices, 4));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::playMode, 1 }, "Mode",
                                                         StringArray { "Instrument", "Resonator" }, 0));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::inputGain, 1 }, "Input drive",
                                                        NormalisableRange<float> (-60.0f, 12.0f), -60.0f,
                                                        AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction (
                                                            [] (float v, int) { return v <= -59.9f ? String ("Off") : String (v, 1) + " dB"; })));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { ParamID::resonatorNote, 1 }, "Resonator note", 24, 96, 45,
                                                      AudioParameterIntAttributes().withStringFromValueFunction (
                                                          [] (int v, int) { return MidiMessage::getMidiNoteName (v, true, true, 4); })));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::bendRange, 1 }, "Bend range",
                                                        NormalisableRange<float> (0.0f, 24.0f, 1.0f), 2.0f,
                                                        withUnit ("st", 0)));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::oversampling, 1 }, "Min oversampling",
                                                         StringArray { "1x", "2x", "4x" }, 0));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { ParamID::transpose, 1 }, "Transpose", -36, 24, 0,
                                                      AudioParameterIntAttributes().withStringFromValueFunction (
                                                          [] (int v, int) { return (v > 0 ? "+" : "") + String (v) + " st"; })));
    p.push_back (pct (ParamID::bowSpeed, "Bow speed", 0.5f));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::rollRate, 1 }, "Roll rate",
                                                        NormalisableRange<float> (0.0f, 30.0f, 0.0f, 0.5f), 0.0f,
                                                        AudioParameterFloatAttributes().withLabel ("Hz").withStringFromValueFunction (
                                                            [] (float v, int) { return v < 0.05f ? String ("Off") : String (v, 1) + " Hz"; })));
    p.push_back (pct (ParamID::rollJitter, "Roll jitter", 0.3f));
    p.push_back (pct (ParamID::rattle, "Rattle", 0.0f));
    p.push_back (pct (ParamID::rattleGap, "Rattle gap", 0.5f));

    StringArray lfoShapes, lfoTargets;
    for (int i = 0; i < (int) LfoShape::NumShapes; ++i)   lfoShapes.add (lfoShapeName ((LfoShape) i));
    for (int i = 0; i < (int) LfoTarget::NumTargets; ++i) lfoTargets.add (lfoTargetName ((LfoTarget) i));
    const char* lfoIds[2][4] = { { ParamID::lfo1Rate, ParamID::lfo1Depth, ParamID::lfo1Shape, ParamID::lfo1Target },
                                 { ParamID::lfo2Rate, ParamID::lfo2Depth, ParamID::lfo2Shape, ParamID::lfo2Target } };
    for (int k = 0; k < 2; ++k)
    {
        const String n = "LFO " + String (k + 1) + " ";
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { lfoIds[k][0], 1 }, n + "rate",
                                                            NormalisableRange<float> (0.02f, 20.0f, 0.0f, 0.3f), k == 0 ? 0.5f : 2.0f,
                                                            withUnit ("Hz", 2)));
        p.push_back (pct (lfoIds[k][1], (n + "depth").toRawUTF8(), 0.5f));
        p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { lfoIds[k][2], 1 }, n + "shape", lfoShapes, 0));
        p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { lfoIds[k][3], 1 }, n + "target", lfoTargets, 0));
    }
    p.push_back (pct (ParamID::reverbMix, "Reverb mix", 0.0f));
    p.push_back (pct (ParamID::reverbSize, "Reverb size", 0.6f));
    return { p.begin(), p.end() };
}

//==============================================================================
LatticeProcessor::LatticeProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "LatticeState", createLayout())
{
    events.reserve (1024);
    rebuildGeometryIfNeeded (true);
    startTimerHz (20);
}

LatticeProcessor::~LatticeProcessor()
{
    stopTimer();
}

bool LatticeProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono())
        return false;
    const auto in = layouts.getMainInputChannelSet();
    return in.isDisabled() || in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void LatticeProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    loadMeasurer.reset (sampleRate, samplesPerBlock);
    reverb.setSampleRate (sampleRate);
    reverb.reset();
    keyboardState.reset();
}

EngineParams LatticeProcessor::readParams() const
{
    auto f = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    EngineParams e;
    e.decaySec      = f (ParamID::decay);
    e.brightness    = f (ParamID::brightness);
    e.tensionMod    = f (ParamID::tension);
    e.releaseMute   = f (ParamID::releaseMute);
    e.exciter       = (ExciterType) (int) f (ParamID::exciter);
    e.hardness      = f (ParamID::hardness);
    e.exciterX      = f (ParamID::exciterX);
    e.exciterY      = f (ParamID::exciterY);
    e.micLX         = f (ParamID::micLX);
    e.micLY         = f (ParamID::micLY);
    e.micRX         = f (ParamID::micRX);
    e.micRY         = f (ParamID::micRY);
    e.micMode       = (MicMode) (int) f (ParamID::micMode);
    e.gain          = juce::Decibels::decibelsToGain (f (ParamID::gain));
    e.polyphony     = (int) f (ParamID::polyphony);
    e.playMode      = (PlayMode) (int) f (ParamID::playMode);
    const float in  = f (ParamID::inputGain);
    e.inputGain     = in <= -59.9f ? 0.0f : juce::Decibels::decibelsToGain (in);
    e.resonatorNote = (int) f (ParamID::resonatorNote);
    e.bendRangeSemis = f (ParamID::bendRange);
    e.oversampling  = 1 << (int) f (ParamID::oversampling);
    e.transpose     = (int) f (ParamID::transpose);
    e.bowSpeed      = f (ParamID::bowSpeed);
    e.rollRate      = f (ParamID::rollRate) < 0.05f ? 0.0f : f (ParamID::rollRate);
    e.rollJitter    = f (ParamID::rollJitter);
    e.rattle        = f (ParamID::rattle);
    e.rattleGap     = f (ParamID::rattleGap);
    const char* lfoIds[2][4] = { { ParamID::lfo1Rate, ParamID::lfo1Depth, ParamID::lfo1Shape, ParamID::lfo1Target },
                                 { ParamID::lfo2Rate, ParamID::lfo2Depth, ParamID::lfo2Shape, ParamID::lfo2Target } };
    for (size_t k = 0; k < 2; ++k)
    {
        e.lfo[k].rateHz = f (lfoIds[k][0]);
        e.lfo[k].depth  = f (lfoIds[k][1]);
        e.lfo[k].shape  = (LfoShape) (int) f (lfoIds[k][2]);
        e.lfo[k].target = (LfoTarget) (int) f (lfoIds[k][3]);
    }
    return e;
}

void LatticeProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    juce::AudioProcessLoadMeasurer::ScopedTimer timer (loadMeasurer, buffer.getNumSamples());

    const int numSamples = buffer.getNumSamples();
    keyboardState.processNextMidiBuffer (midi, 0, numSamples, true);

    events.clear();
    for (const auto meta : midi)
    {
        if (events.size() >= events.capacity())
            break;
        const auto m = meta.getMessage();
        NoteEvent e;
        e.sampleOffset = meta.samplePosition;
        if (m.isNoteOn())                 { e.kind = NoteEvent::NoteOn;  e.note = m.getNoteNumber(); e.value = m.getFloatVelocity(); }
        else if (m.isNoteOff())           { e.kind = NoteEvent::NoteOff; e.note = m.getNoteNumber(); }
        else if (m.isPitchWheel())        { e.kind = NoteEvent::PitchBend; e.value = (float) (m.getPitchWheelValue() - 8192) / 8192.0f; }
        else if (m.isAllNotesOff() || m.isAllSoundOff()) { e.kind = NoteEvent::AllNotesOff; }
        else continue;
        events.push_back (e);
    }

    engine.setParams (readParams());

    const int numIn = getMainBusNumInputChannels();
    const float* inputs[2] = { nullptr, nullptr };
    for (int c = 0; c < juce::jmin (numIn, 2); ++c)
        inputs[c] = buffer.getReadPointer (c);

    // Output may alias input: copy input first (engine reads input sample n
    // before writing output sample n, so in-place is safe per sample, but the
    // left output would overwrite the right input). Use a small stack copy per chunk.
    constexpr int chunk = 256;
    float inCopy[2][chunk];
    float outL[chunk], outR[chunk];
    int done = 0, evStart = 0;
    while (done < numSamples)
    {
        const int n = juce::jmin (chunk, numSamples - done);
        const float* inPtrs[2];
        for (int c = 0; c < juce::jmin (numIn, 2); ++c)
        {
            std::copy (inputs[c] + done, inputs[c] + done + n, inCopy[c]);
            inPtrs[c] = inCopy[c];
        }
        int evEnd = evStart;
        while (evEnd < (int) events.size() && events[(size_t) evEnd].sampleOffset < done + n)
        {
            events[(size_t) evEnd].sampleOffset -= done;
            ++evEnd;
        }
        engine.process (numIn > 0 ? inPtrs : nullptr, juce::jmin (numIn, 2), outL, outR, n,
                        events.data() + evStart, evEnd - evStart);
        evStart = evEnd;

        const int numOut = getMainBusNumOutputChannels();
        if (numOut >= 2)
        {
            std::copy (outL, outL + n, buffer.getWritePointer (0, done));
            std::copy (outR, outR + n, buffer.getWritePointer (1, done));
        }
        else if (numOut == 1)
        {
            auto* o = buffer.getWritePointer (0, done);
            for (int i = 0; i < n; ++i) o[i] = 0.5f * (outL[i] + outR[i]);
        }
        done += n;
    }
    for (int c = getMainBusNumOutputChannels(); c < buffer.getNumChannels(); ++c)
        buffer.clear (c, 0, numSamples);

    // Reverb (a room around the instrument)
    const float mix = apvts.getRawParameterValue (ParamID::reverbMix)->load();
    if (mix > 0.001f)
    {
        juce::Reverb::Parameters rp;
        rp.roomSize = 0.3f + 0.68f * apvts.getRawParameterValue (ParamID::reverbSize)->load();
        rp.damping = 0.45f;
        rp.width = 1.0f;
        // juce::Reverb scales wet by 3 and dry by 2 internally.
        rp.wetLevel = 0.22f * mix;
        rp.dryLevel = 0.5f * (1.0f - 0.45f * mix);
        reverb.setParameters (rp);
        if (getMainBusNumOutputChannels() >= 2)
            reverb.processStereo (buffer.getWritePointer (0), buffer.getWritePointer (1), numSamples);
        else
            reverb.processMono (buffer.getWritePointer (0), numSamples);
    }
}

//==============================================================================
int LatticeProcessor::getNumPrograms() { return presets::numFactory; }

const juce::String LatticeProcessor::getProgramName (int index)
{
    return juce::isPositiveAndBelow (index, presets::numFactory) ? juce::String (presets::factory[index].name) : juce::String();
}

void LatticeProcessor::setParam (const char* id, float plainValue)
{
    if (auto* prm = apvts.getParameter (id))
        prm->setValueNotifyingHost (prm->convertTo0to1 (plainValue));
}

void LatticeProcessor::applySceneLayout (int shapeIndex)
{
    const auto l = sceneLayout ((ShapePreset) juce::jlimit (0, (int) ShapePreset::NumPresets - 1, shapeIndex));
    setParam (ParamID::exciterX, l.exX);  setParam (ParamID::exciterY, l.exY);
    setParam (ParamID::micLX, l.micLX);   setParam (ParamID::micLY, l.micLY);
    setParam (ParamID::micRX, l.micRX);   setParam (ParamID::micRY, l.micRY);
}

void LatticeProcessor::setCurrentProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, presets::numFactory))
        return;
    currentProgram = index;
    const auto& pr = presets::factory[index];
    // Keep the performance settings (polyphony, bend, transpose, oversampling) the player chose.
    static const juce::StringArray keep { ParamID::polyphony, ParamID::bendRange, ParamID::transpose, ParamID::oversampling };
    for (auto* prm : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm))
            if (! keep.contains (r->getParameterID()))
                r->setValueNotifyingHost (r->getDefaultValue());
    int shape = (int) ShapePreset::SquareMembrane;
    for (const auto& kv : pr.values)
        if (juce::String (kv.first) == ParamID::shape)
            shape = (int) kv.second;
    applySceneLayout (shape);
    for (const auto& kv : pr.values)
        setParam (kv.first, kv.second);
}

//==============================================================================
void LatticeProcessor::rebuildGeometryIfNeeded (bool force)
{
    const int shape = (int) apvts.getRawParameterValue (ParamID::shape)->load();
    const float stiff = apvts.getRawParameterValue (ParamID::stiffness)->load();
    const auto now = juce::Time::getMillisecondCounter();

    if (! force)
    {
        if (shape == builtShape && std::abs (stiff - builtStiffness) < 1e-4f)
            return;
        // Debounce stiffness drags (an eigen solve takes up to ~0.1 s); shape changes apply at once.
        if (shape != pendingShape || std::abs (stiff - pendingStiffness) > 1e-4f)
        {
            pendingShape = shape; pendingStiffness = stiff; lastParamChangeMs = now;
            if (shape == builtShape)
                return;
        }
        else if (shape == builtShape && now - lastParamChangeMs < 150)
            return;
    }

    auto g = std::make_unique<Geometry> (Geometry::build ((ShapePreset) shape, stiffnessToBending ((ShapePreset) shape, stiff)));
    displayGeometry = std::make_shared<const Geometry> (*g);
    engine.publishGeometry (std::move (g));
    builtShape = shape;
    builtStiffness = stiff;
}

void LatticeProcessor::timerCallback()
{
    engine.collectGarbage();
    rebuildGeometryIfNeeded (false);
}

//==============================================================================
void LatticeProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("program", currentProgram, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void LatticeProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml (*xml);
            currentProgram = juce::jlimit (0, presets::numFactory - 1, (int) state.getProperty ("program", 0));
            apvts.replaceState (state);
        }
}

juce::AudioProcessorEditor* LatticeProcessor::createEditor()
{
    return new LatticeEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LatticeProcessor();
}
