#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "engine/Engine.h"

namespace ParamID
{
    inline constexpr const char* shape        = "shape";
    inline constexpr const char* stiffness    = "stiffness";
    inline constexpr const char* decay        = "decay";
    inline constexpr const char* brightness   = "brightness";
    inline constexpr const char* tension      = "tension";
    inline constexpr const char* releaseMute  = "releaseMute";
    inline constexpr const char* exciter      = "exciter";
    inline constexpr const char* hardness     = "hardness";
    inline constexpr const char* exciterX     = "exciterX";
    inline constexpr const char* exciterY     = "exciterY";
    inline constexpr const char* micLX        = "micLX";
    inline constexpr const char* micLY        = "micLY";
    inline constexpr const char* micRX        = "micRX";
    inline constexpr const char* micRY        = "micRY";
    inline constexpr const char* micMode      = "micMode";
    inline constexpr const char* gain         = "gain";
    inline constexpr const char* polyphony    = "polyphony";
    inline constexpr const char* playMode     = "playMode";
    inline constexpr const char* inputGain    = "inputGain";
    inline constexpr const char* resonatorNote = "resonatorNote";
    inline constexpr const char* bendRange    = "bendRange";
    inline constexpr const char* oversampling = "oversampling";
    inline constexpr const char* transpose    = "transpose";
    inline constexpr const char* bowSpeed     = "bowSpeed";
    inline constexpr const char* rollRate     = "rollRate";
    inline constexpr const char* rollJitter   = "rollJitter";
    inline constexpr const char* rattle       = "rattle";
    inline constexpr const char* rattleGap    = "rattleGap";
    inline constexpr const char* lfo1Rate     = "lfo1Rate";
    inline constexpr const char* lfo1Depth    = "lfo1Depth";
    inline constexpr const char* lfo1Shape    = "lfo1Shape";
    inline constexpr const char* lfo1Target   = "lfo1Target";
    inline constexpr const char* lfo2Rate     = "lfo2Rate";
    inline constexpr const char* lfo2Depth    = "lfo2Depth";
    inline constexpr const char* lfo2Shape    = "lfo2Shape";
    inline constexpr const char* lfo2Target   = "lfo2Target";
    inline constexpr const char* reverbMix    = "reverbMix";
    inline constexpr const char* reverbSize   = "reverbSize";
}

class LatticeProcessor : public juce::AudioProcessor,
                         private juce::Timer
{
public:
    LatticeProcessor();
    ~LatticeProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // --- for the editor (message thread) ---
    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboardState;
    ps2d::Engine& getEngine() { return engine; }
    std::shared_ptr<const ps2d::Geometry> getDisplayGeometry() const { return displayGeometry; }
    double getCpuLoad() const { return loadMeasurer.getLoadAsProportion(); }
    void strikeAt (float nx, float ny, float velocity) { engine.pushUiStrike ({ nx, ny, velocity }); }
    // Move the mallet and mics to where they sound best on this shape.
    void applySceneLayout (int shapeIndex);
    void setParam (const char* id, float plainValue);

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

private:
    void timerCallback() override;
    void rebuildGeometryIfNeeded (bool force);
    ps2d::EngineParams readParams() const;

    ps2d::Engine engine;
    std::shared_ptr<const ps2d::Geometry> displayGeometry;
    int builtShape = -1;
    float builtStiffness = -1.0f;
    juce::uint32 lastParamChangeMs = 0;
    float pendingStiffness = -1.0f;
    int pendingShape = -1;

    std::vector<ps2d::NoteEvent> events;
    juce::Reverb reverb;
    int currentProgram = 0;
    juce::AudioProcessLoadMeasurer loadMeasurer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LatticeProcessor)
};
