#include "Engine.h"

#include <algorithm>
#include <cmath>

namespace ps2d
{

namespace
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr float kStrikeImpulse = 1.0f;    // total momentum a full-velocity strike injects
    constexpr float kOutScale      = 6.0f;    // calibrates pickup level to roughly -10 dBFS peaks
    constexpr float kVisScale      = 25.0f;
    constexpr float kTensionGain   = 4.0e4f;  // maps mean u.Lu to fractional stiffness increase
    constexpr float kMaxTensionRise = 1.0f;   // never more than double the stiffness (~ +1 octave)
    constexpr float kSilence       = 2.0e-6f;

    // Level trims (linear) so every shape peaks near -12 dBFS at velocity 1 with
    // default positions; measured by tests/engine_tests.cpp.
    float shapeTrim (ShapePreset s)
    {
        switch (s)
        {
            case ShapePreset::String:         return 1.8f;    // +5 dB
            case ShapePreset::Membrane:       return 28.0f;   // +29 dB
            case ShapePreset::SquareMembrane: return 35.0f;   // +31 dB
            case ShapePreset::Plate:          return 35.0f;   // +31 dB
            case ShapePreset::Bar:            return 7.0f;    // +17 dB
            case ShapePreset::Cymbal:         return 90.0f;   // +39 dB
            default:                          return 1.0f;
        }
    }
}

//==============================================================================
void Engine::Voice::allocate()
{
    for (auto* a : { &u, &p, &Lu, &LuPrev, &scratch })
        a->assign ((size_t) Geometry::Len, 0.0f);
}

void Engine::Voice::clear()
{
    for (auto* a : { &u, &p, &Lu, &LuPrev, &scratch })
        std::fill (a->begin(), a->end(), 0.0f);
    energy = 0.0f;
    envelope = 0.0f;
    silentSamples = 0;
    pulseLen = pulsePos = 0;
}

//==============================================================================
Engine::Engine()
{
    for (auto& v : voices)
        v.allocate();
    for (auto& b : snap)
        b.assign ((size_t) N * N, 0.0f);
    geo = new Geometry (Geometry::build (ShapePreset::SquareMembrane, 0.0f));
}

Engine::~Engine()
{
    delete geo;
    delete pending.exchange (nullptr);
    delete retired.exchange (nullptr);
}

void Engine::prepare (double sr, int)
{
    sampleRate = sr;
    for (auto& v : voices) { v.clear(); v.on = false; v.held = false; }
    dcX1L = dcY1L = dcX1R = dcY1R = 0.0f;
}

void Engine::publishGeometry (std::unique_ptr<Geometry> g)
{
    collectGarbage();
    delete pending.exchange (g.release());   // a geometry the audio thread never took
}

void Engine::collectGarbage()
{
    delete retired.exchange (nullptr);
}

void Engine::pushUiStrike (UiStrike s)
{
    const int w = strikeWrite.load (std::memory_order_relaxed);
    const int next = (w + 1) % StrikeQueue;
    if (next == strikeRead.load (std::memory_order_acquire))
        return; // full: drop
    strikes[(size_t) w] = s;
    strikeWrite.store (next, std::memory_order_release);
}

//==============================================================================
void Engine::takePendingGeometry()
{
    if (pending.load (std::memory_order_acquire) == nullptr || retired.load (std::memory_order_acquire) != nullptr)
        return;
    Geometry* g = pending.exchange (nullptr);
    if (g == nullptr)
        return;
    const bool maskChanged = (g->type != geo->type);
    retired.store (geo, std::memory_order_release);
    geo = g;
    if (maskChanged)
        for (auto& v : voices) v.clear();
}

float Engine::noteToHz (int note) const
{
    const float semis = (float) (note + params.transpose - 69) + bendSemis;
    return 440.0f * std::pow (2.0f, semis / 12.0f);
}

void Engine::updateVoiceCoefficients (Voice& v)
{
    // Stability of the damped symplectic scheme: s * lambdaMax(K) + 2 d1 lambdaMax(L) < 4.
    // The pitch ceiling at internal rate fsi is where s hits that limit, so each
    // voice picks the smallest oversampling factor (>= the user minimum) that
    // reaches its note.
    const double hz = (double) noteToHz (v.note);
    const float dark = 1.0f - std::clamp (params.brightness, 0.0f, 1.0f);
    v.d1 = (float) (0.3 / geo->lambdaMaxL * dark * dark);
    const double sMax = 0.95 * (4.0 - 2.0 * v.d1 * geo->lambdaMaxL) / geo->lambdaMax;
    const double ceilingStep = 2.0 * std::asin (std::min (1.0, std::sqrt (sMax * geo->lambdaMin) / 2.0)); // rad/step

    int os = std::clamp (params.oversampling, 1, 4);
    while (os < 4 && 2.0 * kPi * hz / (sampleRate * os) > ceilingStep)
        os *= 2;
    const int oldOs = v.os;
    v.os = os;
    const double fsi = sampleRate * os;

    const double wd = 2.0 * std::sin (std::min (kPi * hz / fsi, kPi / 2.0));
    v.s = std::min (wd * wd / geo->lambdaMin, sMax);
    v.omegaDt = 2.0 * std::asin (std::min (1.0, std::sqrt (v.s * geo->lambdaMin) / 2.0));

    float t60 = std::max (0.02f, params.decaySec);
    if (! v.held && params.releaseMute > 0.0f && params.playMode == PlayMode::Instrument)
        t60 = t60 + (0.12f - t60) * params.releaseMute;
    const double n = std::max (1.0, (double) t60 * fsi);
    v.d0 = (float) (2.0 * (1.0 - std::pow (10.0, -3.0 / n)));

    if (os != oldOs && v.on)
    {
        // p is a per-step increment: rescale so the physical velocity is unchanged,
        // and rebuild L u[n-1] for the damping term. Rare (only on a rate switch).
        const float k = (float) oldOs / (float) os;
        for (int i : geo->activeIndex)
        {
            v.p[(size_t) i] *= k;
            v.scratch[(size_t) i] = v.u[(size_t) i] - v.p[(size_t) i];
        }
        geo->applyL (v.scratch.data(), v.LuPrev.data());
        geo->applyL (v.u.data(), v.Lu.data());
    }
}

void Engine::retune (Voice& v)
{
    updateVoiceCoefficients (v);
}

void Engine::strike (Voice& v, float velocity, int node)
{
    const double fsi = sampleRate * v.os;
    v.exNode = node;
    v.brush = (params.exciter == ExciterType::Brush);
    if (params.exciter == ExciterType::AudioOnly)
        return;
    const float h = std::clamp (params.hardness, 0.0f, 1.0f);
    const double seconds = v.brush ? (0.080 - 0.060 * h) : (0.006 - 0.0057 * h);
    v.pulseLen = std::max (2, (int) std::lround (seconds * fsi));
    v.pulsePos = 0;
    // Raised-cosine pulse: sum over the pulse = amp * len / 2  ->  fixed impulse.
    v.pulseAmp = velocity * kStrikeImpulse * 2.0f / (float) v.pulseLen;
}

void Engine::noteOn (int note, float velocity)
{
    const int exNode = geo->nearestActive (params.exciterX, params.exciterY);

    if (params.playMode == PlayMode::Resonator)
    {
        Voice& v = voices[0];
        v.note = note; v.held = true; v.on = true;
        retune (v);
        strike (v, velocity, exNode);
        return;
    }

    const int poly = std::clamp (params.polyphony, 1, MaxVoices);
    Voice* target = nullptr;
    for (int i = 0; i < poly && target == nullptr; ++i)
        if (voices[(size_t) i].on && voices[(size_t) i].note == note) target = &voices[(size_t) i];
    for (int i = 0; i < poly && target == nullptr; ++i)
        if (! voices[(size_t) i].on) target = &voices[(size_t) i];
    if (target == nullptr)
    {
        target = &voices[0];
        for (int i = 1; i < poly; ++i)
            if (voices[(size_t) i].age < target->age) target = &voices[(size_t) i];
    }
    Voice& v = *target;
    if (! v.on || v.note != note)
        v.clear();
    v.on = true; v.held = true; v.note = note; v.age = ++ageCounter;
    retune (v);
    strike (v, velocity, exNode);
}

void Engine::noteOff (int note)
{
    for (auto& v : voices)
        if (v.on && v.note == note) v.held = false;
}

void Engine::handleEvent (const NoteEvent& e)
{
    switch (e.kind)
    {
        case NoteEvent::NoteOn:     if (e.value > 0.0f) noteOn (e.note, e.value); else noteOff (e.note); break;
        case NoteEvent::NoteOff:    noteOff (e.note); break;
        case NoteEvent::PitchBend:  bendSemis = e.value * params.bendRangeSemis;
                                    for (auto& v : voices) if (v.on) retune (v);
                                    break;
        case NoteEvent::AllNotesOff: for (auto& v : voices) v.held = false; break;
    }
}

//==============================================================================
// One internal time step of one voice. Symplectic (semi-implicit) Euler in
// "increment" form: p = u[n] - u[n-1]. Per active node i:
//   p_i <- (1 - d0) p_i - s_eff (K u)_i - d1 (L p)_i + f_i
//   u_i <- u_i + p_i
// with K = L + beta L^2 and L p computed as L u[n] - L u[n-1] (no extra stencil).
void Engine::stepVoice (Voice& v, float drive, int micNodeL, int micNodeR, float& micL, float& micR)
{
    const Geometry& g = *geo;
    constexpr int P = Geometry::P;
    float* u = v.u.data();
    float* p = v.p.data();
    float* Lu = v.Lu.data();
    float* LuPrev = v.LuPrev.data();
    float* sc = v.scratch.data();
    const float* act = g.active.data();

    // --- excitation (applied at the exciter node, spread to its 4 neighbours)
    float f = drive;
    if (v.pulsePos < v.pulseLen)
    {
        const float ph = (float) v.pulsePos / (float) v.pulseLen;
        if (v.brush)
        {
            v.rng = v.rng * 1664525u + 1013904223u;
            const float noise = ((float) (v.rng >> 9) / (float) (1u << 23)) * 2.0f - 1.0f;
            f += noise * v.pulseAmp * 2.0f * (1.0f - ph) * (1.0f - ph);
        }
        else
        {
            f += v.pulseAmp * 0.5f * (1.0f - std::cos (2.0f * (float) kPi * ph));
        }
        ++v.pulsePos;
    }
    if (f != 0.0f)
    {
        const int e = v.exNode;
        p[e] += f * 0.5f * act[e];
        for (int j : { e - 1, e + 1, e - P, e + P })
            p[j] += f * 0.125f * act[j];
    }

    // --- stiffness forces
    g.applyL (u, Lu);
    const float beta = g.bending;
    if (beta > 0.0f)
        g.applyL (Lu, sc);

    const float tension = std::min (kMaxTensionRise,
                                    params.tensionMod * kTensionGain * v.energy / (float) std::max (1, g.numActive));
    const float sEff = (float) std::min (v.s * (1.0 + tension),
                                         0.95 * (4.0 - 2.0 * v.d1 * g.lambdaMaxL) / g.lambdaMax);
    const float keep = 1.0f - v.d0;
    const float d1 = v.d1;

    float energy = 0.0f;
    for (int y = 1; y <= Geometry::N; ++y)
    {
        const int row = y * P;
        for (int x = 1; x <= Geometry::N; ++x)
        {
            const int i = row + x;
            const float K = beta > 0.0f ? Lu[i] + beta * sc[i] : Lu[i];
            const float pn = act[i] * (keep * p[i] - sEff * K - d1 * (Lu[i] - LuPrev[i]));
            p[i] = pn;
            u[i] += pn;
            energy += u[i] * Lu[i];
        }
    }
    v.energy = energy;
    v.Lu.swap (v.LuPrev);

    if (params.micMode == MicMode::Velocity)
    {
        micL = p[micNodeL];
        micR = p[micNodeR];
    }
    else
    {
        const float k = (float) v.omegaDt;
        micL = u[micNodeL] * k;
        micR = u[micNodeR] * k;
    }
}

//==============================================================================
void Engine::process (const float* const* input, int numInputChannels,
                      float* outL, float* outR, int numSamples,
                      const NoteEvent* events, int numEvents)
{
    takePendingGeometry();

    if (params.playMode == PlayMode::Resonator)
    {
        Voice& v0 = voices[0];
        if (! v0.on) { v0.clear(); v0.on = true; v0.note = params.resonatorNote; v0.held = true; }
        for (int i = 1; i < MaxVoices; ++i) voices[(size_t) i].on = false;
    }

    // GUI strikes act like a note at the voice's current pitch, at the clicked spot.
    while (strikeRead.load (std::memory_order_relaxed) != strikeWrite.load (std::memory_order_acquire))
    {
        const int r = strikeRead.load (std::memory_order_relaxed);
        const UiStrike s = strikes[(size_t) r];
        strikeRead.store ((r + 1) % StrikeQueue, std::memory_order_release);
        const float saveX = params.exciterX, saveY = params.exciterY;
        params.exciterX = s.x; params.exciterY = s.y;
        const int note = params.playMode == PlayMode::Resonator ? voices[0].note : 48;
        noteOn (note, s.velocity);
        noteOff (note);
        params.exciterX = saveX; params.exciterY = saveY;
    }

    for (auto& v : voices)
        if (v.on) updateVoiceCoefficients (v);

    const int micNodeL = geo->nearestActive (params.micLX, params.micLY);
    const int micNodeR = geo->nearestActive (params.micRX, params.micRY);
    const int exNode   = geo->nearestActive (params.exciterX, params.exciterY);
    for (auto& v : voices)
        if (v.on && params.exciter == ExciterType::AudioOnly) v.exNode = exNode;

    const float decayEnv = 1.0f - (float) (1.0 / (0.05 * sampleRate));
    const float dcR = 1.0f - (float) (2.0 * kPi * 10.0 / sampleRate);
    int ev = 0;

    for (int n = 0; n < numSamples; ++n)
    {
        while (ev < numEvents && events[ev].sampleOffset <= n)
        {
            handleEvent (events[ev++]);
            for (auto& v : voices) if (v.on) updateVoiceCoefficients (v);
        }

        float in = 0.0f;
        if (input != nullptr && numInputChannels > 0)
        {
            for (int c = 0; c < numInputChannels; ++c) in += input[c][n];
            in /= (float) numInputChannels;
        }
        const float drive = in * params.inputGain * kStrikeImpulse * 0.012f;

        float sumL = 0.0f, sumR = 0.0f;
        for (auto& v : voices)
        {
            if (! v.on) continue;
            float accL = 0.0f, accR = 0.0f;
            const float d = drive / (float) v.os;
            for (int k = 0; k < v.os; ++k)
            {
                float l = 0.0f, r = 0.0f;
                stepVoice (v, d, micNodeL, micNodeR, l, r);
                accL += l; accR += r;
            }
            accL /= (float) v.os; accR /= (float) v.os;

            if (! std::isfinite (accL) || ! std::isfinite (accR) || std::abs (accL) > 10.0f)
            {
                v.clear();       // safety: never let a blow-up reach the speakers
                accL = accR = 0.0f;
            }
            sumL += accL; sumR += accR;

            const float a = std::abs (accL) + std::abs (accR);
            v.envelope = std::max (a, v.envelope * decayEnv);
            const bool excitingNow = v.pulsePos < v.pulseLen || params.inputGain > 0.0f;
            if (v.envelope < kSilence && ! v.held && ! excitingNow) ++v.silentSamples; else v.silentSamples = 0;
            if (v.silentSamples > (int) (0.1 * sampleRate) && params.playMode == PlayMode::Instrument)
            {
                v.on = false;
                v.clear();
            }
        }

        // DC blocker + gentle limiter
        const float outGain = kOutScale * shapeTrim (geo->shape) * params.gain;
        float yl = sumL * outGain;
        float yr = sumR * outGain;
        const float hl = yl - dcX1L + dcR * dcY1L; dcX1L = yl; dcY1L = hl;
        const float hr = yr - dcX1R + dcR * dcY1R; dcX1R = yr; dcY1R = hr;
        outL[n] = std::tanh (hl);
        outR[n] = std::tanh (hr);

        if (--snapCountdown <= 0)
        {
            snapCountdown = (int) (sampleRate / 60.0);
            writeSnapshot();
        }
    }

    int count = 0;
    for (auto& v : voices) count += v.on ? 1 : 0;
    activeVoices.store (count);
    const double sMax = 0.95 * 4.0 / geo->lambdaMax;
    maxPlayableHz.store (sampleRate * 4.0 / kPi * std::asin (std::min (1.0, std::sqrt (sMax * geo->lambdaMin) / 2.0)));
}

//==============================================================================
void Engine::writeSnapshot()
{
    const int latest = snapLatest.load (std::memory_order_acquire);
    const int reading = snapReading.load (std::memory_order_acquire);
    int w = 0;
    while (w == latest || w == reading) ++w;

    auto& buf = snap[(size_t) w];
    std::fill (buf.begin(), buf.end(), 0.0f);
    for (auto& v : voices)
    {
        if (! v.on) continue;
        const float k = (float) v.omegaDt * kVisScale;
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x)
                buf[(size_t) (y * N + x)] += v.u[(size_t) Geometry::idx (x, y)] * k;
    }
    snapLatest.store (w, std::memory_order_release);
}

bool Engine::readSnapshot (std::vector<float>& field) const
{
    int r;
    do
    {
        r = snapLatest.load (std::memory_order_acquire);
        if (r < 0) return false;
        snapReading.store (r, std::memory_order_release);
    } while (r != snapLatest.load (std::memory_order_acquire));
    field = snap[(size_t) r];
    snapReading.store (-1, std::memory_order_release);
    return true;
}

} // namespace ps2d
