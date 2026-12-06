#pragma once

// Real-time 2D mass-spring engine: voice pool, exciters, modulators, pickups.
// No JUCE dependency; no allocation or locks inside process().

#include "Geometry.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace ps2d
{

enum class ExciterType : int { Mallet = 0, Brush, Bow, Drone, AudioOnly, NumTypes };
enum class MicMode : int { Velocity = 0, Displacement };
enum class PlayMode : int { Instrument = 0, Resonator };
enum class LfoShape : int { Sine = 0, Triangle, SampleHold, Drift, NumShapes };
enum class LfoTarget : int { Off = 0, MicOrbit, MalletPosition, Pitch, Tension, Brightness, Decay, ExciterLevel, Rattle, NumTargets };

const char* lfoShapeName (LfoShape s);
const char* lfoTargetName (LfoTarget t);

struct LfoParams
{
    float rateHz = 0.5f;
    float depth  = 0.0f;         // 0..1
    LfoShape shape = LfoShape::Sine;
    LfoTarget target = LfoTarget::Off;
};

struct EngineParams
{
    float decaySec    = 2.5f;    // T60 of the lowest modes
    float brightness  = 0.6f;    // 1 = no extra high-frequency loss
    float tensionMod  = 0.3f;    // geometric nonlinearity: pitch rises on hard hits
    float releaseMute = 0.0f;    // 0 = ring on after note-off, 1 = choke quickly
    ExciterType exciter = ExciterType::Mallet;
    float hardness    = 0.6f;    // mallet hardness / brush length / bow pressure / drone level
    float bowSpeed    = 0.5f;    // bow speed (bow), detune+noise (drone)
    float rollRate    = 0.0f;    // Hz; 0 = single strike. Re-strikes while the key is held.
    float rollJitter  = 0.3f;    // 0..1 randomness of roll timing, force and position
    float rattle      = 0.0f;    // 0..1 strength of the buzzing contact
    float rattleGap   = 0.5f;    // 0..1 how far the body travels before it hits
    float exciterX = 0.31f, exciterY = 0.37f;
    float micLX = 0.62f, micLY = 0.58f, micRX = 0.72f, micRY = 0.35f;
    MicMode micMode   = MicMode::Velocity;
    float gain        = 1.0f;    // linear
    int polyphony     = 4;
    PlayMode playMode = PlayMode::Instrument;
    float inputGain   = 0.0f;    // linear, audio input drive
    int resonatorNote = 45;      // MIDI note the resonator is tuned to before any note arrives
    float bendRangeSemis = 2.0f;
    int oversampling  = 1;       // minimum internal rate multiple: 1, 2 or 4 (raised per note as needed)
    int transpose     = 0;       // semitones
    std::array<LfoParams, 2> lfo {};
};

struct NoteEvent
{
    enum Kind : std::uint8_t { NoteOn, NoteOff, PitchBend, AllNotesOff };
    int sampleOffset = 0;
    Kind kind = NoteOn;
    int note = 60;
    float value = 1.0f;          // velocity 0..1, or bend -1..1
};

// Strike requested from the GUI (click on the canvas). Lock-free SPSC.
struct UiStrike { float x = 0.5f, y = 0.5f, velocity = 0.8f; };

class Engine
{
public:
    static constexpr int MaxVoices = 6;
    static constexpr int N = Geometry::N;
    // CPU budget in "node visits per output sample" (bounding-box area x
    // oversampling x 2.3 if the scene bends). ~16k is about 70% of one core.
    static constexpr double CpuBudget = 16000.0;

    Engine();
    ~Engine();

    void prepare (double sampleRate, int maxBlockSize);
    void setParams (const EngineParams& p) { params = p; }

    // Message thread: hand over a freshly built geometry. Ownership moves to the engine.
    void publishGeometry (std::unique_ptr<Geometry> g);
    // Message thread: free geometries the audio thread has finished with. Call periodically.
    void collectGarbage();
    // Message thread: queue a strike from the GUI.
    void pushUiStrike (UiStrike s);

    // Audio thread.
    void process (const float* const* input, int numInputChannels,
                  float* outL, float* outR, int numSamples,
                  const NoteEvent* events, int numEvents);

    // GUI: latest displacement field (N*N, row-major). False if none yet.
    bool readSnapshot (std::vector<float>& field) const;
    int getActiveVoices() const { return activeVoices.load(); }
    // GUI: where the (modulated) mallet and mics are right now, normalised.
    struct LivePositions { float exX, exY, lX, lY, rX, rY; };
    LivePositions getLivePositions() const;

    // Test / benchmark helpers.
    const Geometry* currentGeometry() const { return geo; }
    float voiceEnergy (int i) const { return voices[(size_t) i].energy / (float) std::max (1, geo->numActive); }
    int voiceOversampling (int i) const { return voices[(size_t) i].os; }
    double voiceCost (int i) const { return costOf (voices[(size_t) i].os); }

private:
    struct Voice
    {
        std::vector<float> u, p, Lu, LuPrev, scratch;
        bool on = false, held = false;
        int note = -1;
        float velocity = 0.0f;
        std::uint64_t age = 0;
        double s = 0.0;               // c^2 dt^2 coefficient for this pitch
        float d0 = 0.0f, d1 = 0.0f;   // broadband and high-frequency loss per step
        int os = 1;                   // internal steps per output sample for this voice
        double omegaDt = 0.0;         // fundamental angular step (for displacement normalisation)
        float energy = 0.0f;          // u . Ks u, smoothed (tension modulation)
        float tension = 0.0f;         // current stiffness rise from tension modulation
        int attackSteps = 0;          // tension may only rise this soon after a strike
        float envelope = 0.0f;
        int silentSamples = 0;
        float fade = 1.0f;            // < 1 while being stolen
        bool stealing = false;
        // Exciter state
        float exX = 0, exY = 0;       // lattice coordinates of the strike
        int pulseLen = 0, pulsePos = 0;
        float pulseAmp = 0.0f;
        bool brush = false;
        float sustain = 0.0f;         // bow / drone level envelope (0..1)
        double dronePhase = 0.0;
        int rollCountdown = 0;
        unsigned rng = 22222u;
        void allocate();
        void clear();
        float random01() { rng = rng * 1664525u + 1013904223u; return (float) (rng >> 8) / (float) (1u << 24); }
    };

    struct Tap { int idx[4]; float w[4]; };   // bilinear position on active nodes

    void handleEvent (const NoteEvent& e);
    void noteOn (int note, float velocity);
    void noteOff (int note);
    void strike (Voice& v, float velocity, float exX, float exY);
    void retune (Voice& v);
    float noteToHz (int note) const;
    void takePendingGeometry();
    void stepVoice (Voice& v, float drive, const Tap& exTap, const Tap& micL, const Tap& micR, float& outL, float& outR);
    void updateVoiceCoefficients (Voice& v);
    double costOf (int os) const;
    double activeCost (const Voice* except) const;
    void enforceBudget (const Voice& keep);
    void advanceLfos (int numSamples);
    Tap makeTap (float nx, float ny) const;
    void writeSnapshot();

    EngineParams params;          // as set by the host
    EngineParams live;            // after modulation, for this block
    double sampleRate = 48000.0;
    float bendSemis = 0.0f;
    std::uint64_t ageCounter = 0;
    std::array<Voice, MaxVoices> voices;

    // LFO state
    std::array<double, 2> lfoPhase { 0.0, 0.25 };
    std::array<float, 2> lfoValue { 0.0f, 0.0f };      // -1..1
    std::array<float, 2> lfoHeld { 0.0f, 0.0f }, lfoNext { 0.0f, 0.0f };
    unsigned lfoRng = 777u;
    float pitchModSemis = 0.0f;

    Geometry* geo = nullptr;
    std::atomic<Geometry*> pending { nullptr };
    std::atomic<Geometry*> retired { nullptr };

    // Output conditioning
    float dcX1L = 0, dcY1L = 0, dcX1R = 0, dcY1R = 0;

    // GUI strikes (SPSC ring)
    static constexpr int StrikeQueue = 32;
    std::array<UiStrike, StrikeQueue> strikes;
    std::atomic<int> strikeWrite { 0 }, strikeRead { 0 };

    // Triple-buffered snapshot for the GUI
    std::array<std::vector<float>, 3> snap;
    mutable std::atomic<int> snapLatest { -1 }, snapReading { -1 };
    int snapCountdown = 0;

    std::atomic<int> activeVoices { 0 };
    std::array<std::atomic<float>, 6> livePos {};
};

} // namespace ps2d
