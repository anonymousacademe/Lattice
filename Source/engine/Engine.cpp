#include "Engine.h"

#include <algorithm>
#include <cmath>

namespace ps2d
{

namespace
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr float kStrikeImpulse = 1.0f;    // total momentum a full-velocity strike injects
    constexpr float kOutScale      = 6.0f;
    constexpr float kVisScale      = 25.0f;
    constexpr float kTensionGain   = 4.0e4f;  // maps mean u.Ks.u to fractional stiffness increase
    constexpr float kMaxTensionRise = 1.0f;   // never more than double the stiffness (~ +1 octave)
    constexpr float kSilence       = 2.0e-6f;
    constexpr int   kSubBlock      = 32;      // modulation update interval (samples)
    constexpr float kBowSpeed      = 0.004f;  // bow speed scale (displacement increment per step at 1x)
    constexpr float kDroneDrive    = 0.25f;   // drone force scale (times the per-step loss)
    constexpr float kRattleScale   = 0.06f;   // displacement scale for the rattle gap

    // Level trims (linear) so every shape peaks near -12 dBFS at velocity 1 with
    // its default layout; measured by tests/engine_tests.cpp.
    float shapeTrim (ShapePreset s)
    {
        switch (s)
        {
            case ShapePreset::String:         return 4.3f;
            case ShapePreset::Membrane:       return 28.0f;
            case ShapePreset::SquareMembrane: return 35.0f;
            case ShapePreset::Plate:          return 20.0f;
            case ShapePreset::Bar:            return 7.0f;
            case ShapePreset::Cymbal:         return 34.0f;
            case ShapePreset::TwinDrums:      return 12.0f;
            case ShapePreset::Kalimba:        return 2.5f;
            case ShapePreset::HarpBoard:      return 2.4f;
            case ShapePreset::GongChain:      return 15.0f;
            default:                          return 1.0f;
        }
    }
}

const char* lfoShapeName (LfoShape s)
{
    switch (s)
    {
        case LfoShape::Sine:       return "Sine";
        case LfoShape::Triangle:   return "Triangle";
        case LfoShape::SampleHold: return "Random steps";
        case LfoShape::Drift:      return "Drift";
        default:                   return "?";
    }
}

const char* lfoTargetName (LfoTarget t)
{
    switch (t)
    {
        case LfoTarget::Off:            return "Off";
        case LfoTarget::MicOrbit:       return "Mic orbit";
        case LfoTarget::MalletPosition: return "Mallet position";
        case LfoTarget::Pitch:          return "Pitch";
        case LfoTarget::Tension:        return "Tension mod";
        case LfoTarget::Brightness:     return "Brightness";
        case LfoTarget::Decay:          return "Decay";
        case LfoTarget::ExciterLevel:   return "Exciter level";
        case LfoTarget::Rattle:         return "Rattle";
        default:                        return "?";
    }
}

//==============================================================================
void Engine::Voice::allocate()
{
    for (auto* a : { &u, &p, &Lu, &LuPrev })
        a->assign ((size_t) Geometry::Len, 0.0f);
    scratch.assign ((size_t) 2 * Geometry::Len, 0.0f);
}

void Engine::Voice::clear()
{
    for (auto* a : { &u, &p, &Lu, &LuPrev, &scratch })
        std::fill (a->begin(), a->end(), 0.0f);
    energy = 0.0f;
    tension = 0.0f;
    attackSteps = 0;
    envelope = 0.0f;
    silentSamples = 0;
    pulseLen = pulsePos = 0;
    sustain = 0.0f;
    fade = 1.0f;
    stealing = false;
}

//==============================================================================
Engine::Engine()
{
    for (size_t i = 0; i < voices.size(); ++i)
    {
        voices[i].allocate();
        voices[i].rng = 22222u + 7919u * (unsigned) i;
    }
    for (auto& b : snap)
        b.assign ((size_t) N * N, 0.0f);
    geo = new Geometry (Geometry::build (ShapePreset::SquareMembrane, 0.0f));
    for (auto& a : livePos) a.store (0.5f);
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

Engine::LivePositions Engine::getLivePositions() const
{
    return { livePos[0].load(), livePos[1].load(), livePos[2].load(), livePos[3].load(), livePos[4].load(), livePos[5].load() };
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
    const float semis = (float) (note + params.transpose - 69) + bendSemis + pitchModSemis;
    return 440.0f * std::pow (2.0f, semis / 12.0f);
}

double Engine::costOf (int os) const
{
    const double area = (double) std::max (0, geo->bx1 - geo->bx0 + 1) * (double) std::max (0, geo->by1 - geo->by0 + 1);
    return area * os * (geo->hasBending ? 2.3 : 1.0);
}

double Engine::activeCost (const Voice* except) const
{
    double c = 0.0;
    for (const auto& v : voices)
        if (v.on && &v != except) c += costOf (v.os);
    return c;
}

void Engine::enforceBudget (const Voice& keep)
{
    // Steal the oldest voices (with a short fade) until the new note fits.
    for (int guard = 0; guard < MaxVoices; ++guard)
    {
        double others = 0.0;
        for (const auto& v : voices)
            if (v.on && &v != &keep && ! v.stealing) others += costOf (v.os);
        if (others + costOf (keep.os) <= CpuBudget)
            return;
        Voice* oldest = nullptr;
        for (auto& v : voices)
            if (v.on && &v != &keep && ! v.stealing && (oldest == nullptr || v.age < oldest->age))
                oldest = &v;
        if (oldest == nullptr)
            return;
        oldest->stealing = true;
    }
}

void Engine::updateVoiceCoefficients (Voice& v)
{
    // Stability of the damped symplectic scheme: s * lambdaMax(K) + 2 d1 lambdaMax(Ks) < 4.
    // The pitch ceiling at internal rate fsi is where s hits that limit, so each
    // voice picks the smallest oversampling factor (>= the user minimum) that
    // reaches its note, within the CPU budget.
    const double hz = (double) noteToHz (v.note);
    const float dark = 1.0f - std::clamp (live.brightness, 0.0f, 1.0f);
    v.d1 = (float) (0.3 / geo->lambdaMaxL * dark * dark);
    const double sMax = 0.95 * (4.0 - 2.0 * v.d1 * geo->lambdaMaxL) / geo->lambdaMax;
    const double ceilingStep = 2.0 * std::asin (std::min (1.0, std::sqrt (sMax * geo->lambdaMin) / 2.0)); // rad/step

    int os = std::clamp (params.oversampling, 1, 4);
    while (os < 4 && 2.0 * kPi * hz / (sampleRate * os) > ceilingStep && costOf (os * 2) <= CpuBudget)
        os *= 2;
    const int oldOs = v.os;
    v.os = os;
    const double fsi = sampleRate * os;

    const double wd = 2.0 * std::sin (std::min (kPi * hz / fsi, kPi / 2.0));
    v.s = std::min (wd * wd / geo->lambdaMin, sMax);
    v.omegaDt = 2.0 * std::asin (std::min (1.0, std::sqrt (v.s * geo->lambdaMin) / 2.0));

    float t60 = std::max (0.02f, live.decaySec);
    if (! v.held && params.releaseMute > 0.0f && params.playMode == PlayMode::Instrument)
        t60 = t60 + (0.12f - t60) * params.releaseMute;
    const double n = std::max (1.0, (double) t60 * fsi);
    v.d0 = (float) (2.0 * (1.0 - std::pow (10.0, -3.0 / n)));

    if (os != oldOs && v.on)
    {
        // p is a per-step increment: rescale so the physical velocity is unchanged,
        // and rebuild Ks u[n-1] for the damping term. Rare (only on a rate switch).
        const float k = (float) oldOs / (float) os;
        for (int i : geo->activeIndex)
        {
            v.p[(size_t) i] *= k;
            v.scratch[(size_t) i] = v.u[(size_t) i] - v.p[(size_t) i];
        }
        geo->applyKs (v.scratch.data(), v.LuPrev.data());
        geo->applyKs (v.u.data(), v.Lu.data());
    }
}

void Engine::retune (Voice& v)
{
    updateVoiceCoefficients (v);
}

void Engine::strike (Voice& v, float velocity, float exX, float exY)
{
    const double fsi = sampleRate * v.os;
    v.exX = exX; v.exY = exY;
    v.brush = (live.exciter == ExciterType::Brush);
    v.attackSteps = (int) (0.04 * fsi);
    if (live.exciter != ExciterType::Mallet && live.exciter != ExciterType::Brush)
        return;
    // Harder hits are also shorter (brighter), like a real mallet compressing less.
    const float h = std::clamp (live.hardness + 0.25f * (velocity - 0.5f), 0.0f, 1.0f);
    const double seconds = v.brush ? (0.080 - 0.060 * h) : (0.006 - 0.0057 * h);
    v.pulseLen = std::max (2, (int) std::lround (seconds * fsi));
    v.pulsePos = 0;
    // Raised-cosine pulse: sum over the pulse = amp * len / 2  ->  fixed impulse.
    v.pulseAmp = velocity * kStrikeImpulse * 2.0f / (float) v.pulseLen;
}

void Engine::noteOn (int note, float velocity)
{
    if (params.playMode == PlayMode::Resonator)
    {
        Voice& v = voices[0];
        v.note = note; v.held = true; v.on = true; v.velocity = velocity;
        retune (v);
        strike (v, velocity, live.exciterX, live.exciterY);
        return;
    }

    const int poly = std::clamp (params.polyphony, 1, MaxVoices);
    Voice* target = nullptr;
    for (int i = 0; i < poly && target == nullptr; ++i)
        if (voices[(size_t) i].on && voices[(size_t) i].note == note && ! voices[(size_t) i].stealing) target = &voices[(size_t) i];
    for (int i = 0; i < poly && target == nullptr; ++i)
        if (! voices[(size_t) i].on) target = &voices[(size_t) i];
    if (target == nullptr)
    {
        target = &voices[0];
        for (int i = 1; i < poly; ++i)
            if (voices[(size_t) i].age < target->age) target = &voices[(size_t) i];
    }
    Voice& v = *target;
    if (! v.on || v.note != note || v.stealing)
        v.clear();
    v.on = true; v.held = true; v.note = note; v.velocity = velocity; v.age = ++ageCounter;
    v.rollCountdown = 0;
    retune (v);
    enforceBudget (v);
    strike (v, velocity, live.exciterX, live.exciterY);
    if (params.rollRate > 0.0f)
        v.rollCountdown = (int) (sampleRate / params.rollRate);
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
Engine::Tap Engine::makeTap (float nx, float ny) const
{
    // Bilinear weights over the 4 surrounding nodes, restricted to active ones,
    // so mics and exciters move smoothly (no zipper noise when modulated).
    Tap t {};
    const float fx = std::clamp (nx, 0.0f, 1.0f) * (float) (N - 1);
    const float fy = std::clamp (ny, 0.0f, 1.0f) * (float) (N - 1);
    const int x0 = std::min ((int) fx, N - 2), y0 = std::min ((int) fy, N - 2);
    const float ax = fx - (float) x0, ay = fy - (float) y0;
    const int ids[4] = { Geometry::idx (x0, y0), Geometry::idx (x0 + 1, y0), Geometry::idx (x0, y0 + 1), Geometry::idx (x0 + 1, y0 + 1) };
    const float ws[4] = { (1 - ax) * (1 - ay), ax * (1 - ay), (1 - ax) * ay, ax * ay };
    float sum = 0.0f;
    for (int k = 0; k < 4; ++k)
    {
        t.idx[k] = ids[k];
        t.w[k] = ws[k] * geo->active[(size_t) ids[k]];
        sum += t.w[k];
    }
    if (sum < 1.0e-4f)
    {
        t.idx[0] = geo->nearestActive (nx, ny); t.w[0] = 1.0f;
        for (int k = 1; k < 4; ++k) { t.idx[k] = t.idx[0]; t.w[k] = 0.0f; }
        return t;
    }
    for (auto& w : t.w) w /= sum;
    return t;
}

//==============================================================================
// One internal time step of one voice. Symplectic (semi-implicit) Euler in
// "increment" form: p = u[n] - u[n-1]. Per active node i (m_i = mass):
//   p_i <- (1 - d0) p_i - (s_eff (K u)_i + d1 (Ks p)_i) / m_i + f_i / m_i
//   u_i <- u_i + p_i
// with K = Ks + Ks B Ks and Ks p computed as Ks u[n] - Ks u[n-1] (no extra stencil).
void Engine::stepVoice (Voice& v, float drive, const Tap& exTap, const Tap& micL, const Tap& micR, float& outL, float& outR)
{
    const Geometry& g = *geo;
    constexpr int P = Geometry::P;
    float* u = v.u.data();
    float* p = v.p.data();
    float* Lu = v.Lu.data();
    float* LuPrev = v.LuPrev.data();
    float* sc = v.scratch.data();
    const float* act = g.active.data();
    const float* im = g.invMass.data();
    const float osScale = 1.0f / (float) v.os;

    // --- strike / brush pulse, at the voice's own strike position
    if (v.pulsePos < v.pulseLen)
    {
        const float ph = (float) v.pulsePos / (float) v.pulseLen;
        float f;
        if (v.brush)
        {
            const float noise = v.random01() * 2.0f - 1.0f;
            f = noise * v.pulseAmp * 2.0f * (1.0f - ph) * (1.0f - ph);
        }
        else
        {
            f = v.pulseAmp * 0.5f * (1.0f - std::cos (2.0f * (float) kPi * ph));
        }
        ++v.pulsePos;
        const Tap st = makeTap (v.exX, v.exY);
        for (int k = 0; k < 4; ++k) p[st.idx[k]] += f * st.w[k] * im[st.idx[k]];
    }

    // --- continuous excitation at the live exciter position
    float fc = drive;
    if (v.sustain > 0.0f)
    {
        const float level = v.sustain * std::max (0.0f, v.velocity);
        if (live.exciter == ExciterType::Bow)
        {
            // Handled after the stiffness update (implicit friction solve), see below.
        }
        else if (live.exciter == ExciterType::Drone)
        {
            // Sinusoidal drive near the fundamental, scaled by the loss so the steady
            // level doesn't depend on Decay. Bow speed adds detune and breath noise.
            const double hz = noteToHz (v.note) * (1.0 + 0.01 * live.bowSpeed);
            v.dronePhase += 2.0 * kPi * hz / (sampleRate * v.os);
            if (v.dronePhase > 2.0 * kPi) v.dronePhase -= 2.0 * kPi;
            const float loss = std::max (v.d0, 2.0e-5f);
            const float noise = (v.random01() * 2.0f - 1.0f) * live.bowSpeed * 0.5f;
            fc += level * std::clamp (live.hardness, 0.0f, 1.0f) * kDroneDrive * loss * ((float) std::sin (v.dronePhase) + noise) * 40.0f;
        }
    }
    if (fc != 0.0f)
        for (int k = 0; k < 4; ++k) p[exTap.idx[k]] += fc * exTap.w[k] * im[exTap.idx[k]];

    // --- stiffness forces
    g.applyKs (u, Lu);
    const bool bending = g.hasBending;
    float* sc2 = sc + Geometry::Len;
    if (bending)
    {
        const float* B = g.bend.data();
        for (int y = g.by0; y <= g.by1; ++y)
            for (int i = y * P + g.bx0; i <= y * P + g.bx1; ++i)
                sc[i] = B[i] * Lu[i];
        g.applyKs (sc, sc2);
    }

    // Sustained exciters hold the energy up, so a full pitch glide would leave the
    // note permanently sharp; let them only add a little "bloom".
    const bool sustained = v.sustain > 0.0f && (live.exciter == ExciterType::Bow || live.exciter == ExciterType::Drone);
    const float target = std::min (sustained ? 0.12f * std::clamp (live.tensionMod, 0.0f, 1.0f) : kMaxTensionRise,
                                   std::clamp (live.tensionMod, 0.0f, 1.0f) * kTensionGain * v.energy / (float) std::max (1, g.numActive));
    // Lowering the stiffness only removes energy, but raising it while the body
    // swings can pump energy in. So the pitch may jump up during a strike and then
    // only glide down (sustained exciters may creep up slowly to their small cap).
    if (target <= v.tension)          v.tension = target;
    else if (v.attackSteps > 0)       v.tension += 0.05f * (target - v.tension);
    else if (sustained)               v.tension += 2.0e-5f * (target - v.tension);
    if (v.attackSteps > 0) --v.attackSteps;
    const float tension = v.tension;
    const float sEff = (float) std::min (v.s * (1.0 + tension),
                                         0.95 * (4.0 - 2.0 * v.d1 * g.lambdaMaxL) / g.lambdaMax);
    const float keep = 1.0f - v.d0;
    const float d1 = v.d1;

    float energy = 0.0f;
    const int x0 = g.bx0, x1 = g.bx1;
    if (bending)
    {
        for (int y = g.by0; y <= g.by1; ++y)
        {
            const int row = y * P;
            for (int i = row + x0; i <= row + x1; ++i)
            {
                const float K = Lu[i] + sc2[i];
                const float pn = act[i] * keep * p[i] - im[i] * (sEff * K + d1 * (Lu[i] - LuPrev[i]));
                p[i] = pn;
                u[i] += pn;
                energy += u[i] * Lu[i];
            }
        }
    }
    else
    {
        for (int y = g.by0; y <= g.by1; ++y)
        {
            const int row = y * P;
            for (int i = row + x0; i <= row + x1; ++i)
            {
                const float pn = act[i] * keep * p[i] - im[i] * (sEff * Lu[i] + d1 * (Lu[i] - LuPrev[i]));
                p[i] = pn;
                u[i] += pn;
                energy += u[i] * Lu[i];
            }
        }
    }
    // Stretching energy swings at twice the note frequency; feeding that straight
    // back into the stiffness pumps the mode parametrically (it grows until the
    // guard kills the voice). Average it over about a period and a half instead.
    const float alpha = std::clamp ((float) v.omegaDt * 0.106f, 1.0e-4f, 1.0f);
    v.energy += alpha * (energy - v.energy);
    v.Lu.swap (v.LuPrev);

    // --- bow: stick-slip friction solved implicitly at the contact point.
    // Find the contact velocity v that satisfies  v = vFree + G * Fb * phi((vb - v) / w),
    // phi(x) = x exp(0.5 - x^2/2) (peak 1 at x = 1), so sticking is possible at any
    // pressure without the explicit-step stability limit.
    if (v.sustain > 0.0f && live.exciter == ExciterType::Bow)
    {
        float vFree = 0.0f, G = 0.0f;
        for (int k = 0; k < 4; ++k)
        {
            vFree += exTap.w[k] * p[exTap.idx[k]];
            G += exTap.w[k] * exTap.w[k] * im[exTap.idx[k]];
        }
        // Bow hair noise kick-starts the stick-slip cycle.
        const float vb = kBowSpeed * (0.15f + 1.7f * live.bowSpeed) * osScale * (1.0f + 0.04f * (v.random01() - 0.5f));
        const float w  = 0.25f * vb;
        // Scale the bow force by the local restoring stiffness so the same pressure
        // setting sticks and slips similarly on a slack string or a stiff plate.
        float kdiag = 0.0f, spread = 0.0f;
        for (int k = 0; k < 4; ++k)
        {
            const int i = exTap.idx[k];
            const float deg = g.kR[(size_t) i] + g.kR[(size_t) i - 1] + g.kD[(size_t) i] + g.kD[(size_t) i - P];
            kdiag += exTap.w[k] * deg * (1.0f + g.bend[(size_t) i] * deg * 1.25f) * im[i];
            const int nb = (g.kR[(size_t) i] > 0) + (g.kR[(size_t) i - 1] > 0) + (g.kD[(size_t) i] > 0) + (g.kD[(size_t) i - P] > 0);
            spread += exTap.w[k] * (float) nb;
        }
        // A point on a 2D sheet radiates energy away in every direction, so it needs
        // more grip than a point on a string to sustain the stick-slip cycle.
        kdiag *= std::max (1.0f, spread * spread * spread / 8.0f);
        const float pressure = v.sustain * std::max (0.0f, v.velocity) * (0.1f + 1.9f * std::clamp (live.hardness, 0.0f, 1.0f));
        const float Fb = pressure * 0.08f * sEff * kdiag * vb / (float) std::max (v.omegaDt, 1.0e-5);
        auto phi = [w, vb] (float vc) { const float x = (vb - vc) / w; return 2.0f * x / (1.0f + x * x); };
        float lo = vFree - 1.2f * G * Fb, hi = vFree + 1.2f * G * Fb;
        // Residual is negative at lo and positive at hi (|phi| <= 1); bisect.
        for (int it = 0; it < 24; ++it)
        {
            const float mid = 0.5f * (lo + hi);
            if (mid - vFree - G * Fb * phi (mid) > 0.0f) hi = mid; else lo = mid;
        }
        const float vc = 0.5f * (lo + hi);
        const float F = G > 0.0f ? (vc - vFree) / G : 0.0f;
        for (int k = 0; k < 4; ++k)
        {
            const float dp = F * exTap.w[k] * im[exTap.idx[k]];
            p[exTap.idx[k]] += dp;
            u[exTap.idx[k]] += dp;
        }
    }

    // --- rattle: a one-sided stop below the body (snare wires, sitar bridge buzz)
    if (live.rattle > 0.0f)
    {
        // Gap in units of a typical playing amplitude for this scene (the trim maps
        // that amplitude to a sensible output level), so Gap means the same everywhere.
        const float typical = 0.05f / shapeTrim (g.shape);
        const float gap = typical * (0.02f + 1.6f * live.rattleGap * live.rattleGap) / (float) std::max (v.omegaDt, 1.0e-4);
        const float c = 0.35f * std::min (1.0f, live.rattle);
        for (int y = g.by0; y <= g.by1; ++y)
        {
            const int row = y * P;
            for (int i = row + x0; i <= row + x1; ++i)
            {
                const float e = std::min (0.0f, u[i] + gap);   // penetration (negative)
                p[i] -= c * e * act[i];
            }
        }
    }

    if (params.micMode == MicMode::Velocity)
    {
        outL = micL.w[0] * p[micL.idx[0]] + micL.w[1] * p[micL.idx[1]] + micL.w[2] * p[micL.idx[2]] + micL.w[3] * p[micL.idx[3]];
        outR = micR.w[0] * p[micR.idx[0]] + micR.w[1] * p[micR.idx[1]] + micR.w[2] * p[micR.idx[2]] + micR.w[3] * p[micR.idx[3]];
    }
    else
    {
        const float k = (float) v.omegaDt;
        outL = k * (micL.w[0] * u[micL.idx[0]] + micL.w[1] * u[micL.idx[1]] + micL.w[2] * u[micL.idx[2]] + micL.w[3] * u[micL.idx[3]]);
        outR = k * (micR.w[0] * u[micR.idx[0]] + micR.w[1] * u[micR.idx[1]] + micR.w[2] * u[micR.idx[2]] + micR.w[3] * u[micR.idx[3]]);
    }
}

//==============================================================================
void Engine::advanceLfos (int numSamples)
{
    pitchModSemis = 0.0f;
    live = params;
    float exDX = 0, exDY = 0, micDX = 0, micDY = 0, levelMul = 1.0f;

    for (size_t k = 0; k < 2; ++k)
    {
        const auto& L = params.lfo[k];
        const double prev = lfoPhase[k];
        lfoPhase[k] += (double) std::max (0.01f, L.rateHz) * numSamples / sampleRate;
        const bool wrapped = lfoPhase[k] >= 1.0;
        lfoPhase[k] -= std::floor (lfoPhase[k]);
        const double ph = lfoPhase[k];

        float val = 0.0f, valQ = 0.0f;
        switch (L.shape)
        {
            case LfoShape::Sine:
                val = (float) std::sin (2.0 * kPi * ph);
                valQ = (float) std::cos (2.0 * kPi * ph);
                break;
            case LfoShape::Triangle:
            {
                auto tri = [] (double x) { x -= std::floor (x); return (float) (x < 0.5 ? 4.0 * x - 1.0 : 3.0 - 4.0 * x); };
                val = tri (ph); valQ = tri (ph + 0.25);
                break;
            }
            case LfoShape::SampleHold:
            case LfoShape::Drift:
            {
                if (wrapped || prev == 0.0)
                {
                    lfoHeld[k] = lfoNext[k];
                    lfoRng = lfoRng * 1664525u + 1013904223u;
                    lfoNext[k] = (float) (lfoRng >> 8) / (float) (1u << 23) - 1.0f;
                }
                if (L.shape == LfoShape::SampleHold)
                    val = lfoNext[k];
                else
                {
                    const float s = (float) (0.5 - 0.5 * std::cos (kPi * ph));   // smooth glide between targets
                    val = lfoHeld[k] + (lfoNext[k] - lfoHeld[k]) * s;
                }
                valQ = val * (k == 0 ? -1.0f : 1.0f) * 0.7f + (float) std::sin (2.0 * kPi * ph) * 0.3f;
                break;
            }
            default: break;
        }
        lfoValue[k] = val;
        const float d = std::clamp (L.depth, 0.0f, 1.0f);
        switch (L.target)
        {
            case LfoTarget::MicOrbit:       micDX += d * 0.15f * valQ; micDY += d * 0.15f * val; break;
            case LfoTarget::MalletPosition: exDX += d * 0.2f * valQ;   exDY += d * 0.2f * val;   break;
            case LfoTarget::Pitch:          pitchModSemis += d * 1.0f * val; break;
            case LfoTarget::Tension:        live.tensionMod += d * 0.5f * (val + 1.0f); break;
            case LfoTarget::Brightness:     live.brightness += d * 0.5f * val; break;
            case LfoTarget::Decay:          live.decaySec *= std::pow (2.0f, d * 2.0f * val); break;
            case LfoTarget::ExciterLevel:   levelMul *= std::max (0.0f, 1.0f + d * val); break;
            case LfoTarget::Rattle:         live.rattle += d * 0.5f * (val + 1.0f); break;
            default: break;
        }
    }

    live.exciterX = std::clamp (params.exciterX + exDX, 0.0f, 1.0f);
    live.exciterY = std::clamp (params.exciterY + exDY, 0.0f, 1.0f);
    live.micLX = std::clamp (params.micLX + micDX, 0.0f, 1.0f);
    live.micLY = std::clamp (params.micLY + micDY, 0.0f, 1.0f);
    live.micRX = std::clamp (params.micRX - micDX, 0.0f, 1.0f);
    live.micRY = std::clamp (params.micRY - micDY, 0.0f, 1.0f);
    live.brightness = std::clamp (live.brightness, 0.0f, 1.0f);
    live.tensionMod = std::clamp (live.tensionMod, 0.0f, 1.0f);
    live.rattle = std::clamp (live.rattle, 0.0f, 1.0f);
    live.hardness = std::clamp (params.hardness * levelMul, 0.0f, 1.0f);
    live.inputGain = params.inputGain * levelMul;

    livePos[0].store (live.exciterX); livePos[1].store (live.exciterY);
    livePos[2].store (live.micLX);    livePos[3].store (live.micLY);
    livePos[4].store (live.micRX);    livePos[5].store (live.micRY);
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
        if (! v0.on) { v0.clear(); v0.on = true; v0.note = params.resonatorNote; v0.held = true; v0.velocity = 0.8f; }
        for (int i = 1; i < MaxVoices; ++i) voices[(size_t) i].on = false;
    }

    const float decayEnv = 1.0f - (float) (1.0 / (0.05 * sampleRate));
    const float dcR = 1.0f - (float) (2.0 * kPi * 10.0 / sampleRate);
    const float sustainAttack  = (float) (1.0 / (0.03 * sampleRate));
    const float sustainRelease = (float) (1.0 / (0.12 * sampleRate));
    const float fadeStep = (float) (1.0 / (0.01 * sampleRate));
    const bool continuous = params.exciter == ExciterType::Bow || params.exciter == ExciterType::Drone;
    int ev = 0;

    for (int start = 0; start < numSamples; start += kSubBlock)
    {
        const int end = std::min (numSamples, start + kSubBlock);
        advanceLfos (end - start);

        // GUI strikes act like a short note at the clicked spot.
        while (strikeRead.load (std::memory_order_relaxed) != strikeWrite.load (std::memory_order_acquire))
        {
            const int r = strikeRead.load (std::memory_order_relaxed);
            const UiStrike s = strikes[(size_t) r];
            strikeRead.store ((r + 1) % StrikeQueue, std::memory_order_release);
            const float saveX = live.exciterX, saveY = live.exciterY;
            const auto saveEx = live.exciter;
            live.exciterX = s.x; live.exciterY = s.y;
            if (continuous || live.exciter == ExciterType::AudioOnly) live.exciter = ExciterType::Mallet;
            const int note = params.playMode == PlayMode::Resonator ? voices[0].note : 48;
            noteOn (note, s.velocity);
            noteOff (note);
            live.exciterX = saveX; live.exciterY = saveY; live.exciter = saveEx;
        }

        for (auto& v : voices)
            if (v.on) updateVoiceCoefficients (v);

        const Tap micL = makeTap (live.micLX, live.micLY);
        const Tap micR = makeTap (live.micRX, live.micRY);
        const Tap exTap = makeTap (live.exciterX, live.exciterY);

        for (int n = start; n < end; ++n)
        {
            while (ev < numEvents && events[ev].sampleOffset <= n)
                handleEvent (events[ev++]);

            float in = 0.0f;
            if (input != nullptr && numInputChannels > 0)
            {
                for (int c = 0; c < numInputChannels; ++c) in += input[c][n];
                in /= (float) numInputChannels;
            }
            const float drive = in * live.inputGain * kStrikeImpulse * 0.012f;

            float sumL = 0.0f, sumR = 0.0f;
            for (auto& v : voices)
            {
                if (! v.on) continue;

                // Sustained exciters follow the key; rolls re-strike while held.
                const bool sustaining = continuous && v.held && ! v.stealing;
                v.sustain = sustaining ? std::min (1.0f, v.sustain + sustainAttack)
                                       : std::max (0.0f, v.sustain - sustainRelease);
                if (params.rollRate > 0.0f && v.held && ! continuous && --v.rollCountdown <= 0)
                {
                    const float j = std::clamp (params.rollJitter, 0.0f, 1.0f);
                    const float vel = v.velocity * (1.0f - 0.45f * j * v.random01());
                    strike (v, vel, live.exciterX + j * 0.06f * (v.random01() - 0.5f),
                                    live.exciterY + j * 0.06f * (v.random01() - 0.5f));
                    v.rollCountdown = std::max (1, (int) (sampleRate / params.rollRate * (1.0 + 0.5 * j * (v.random01() - 0.5))));
                }

                float accL = 0.0f, accR = 0.0f;
                const float d = drive / (float) v.os;
                for (int k = 0; k < v.os; ++k)
                {
                    float l = 0.0f, r = 0.0f;
                    stepVoice (v, d, exTap, micL, micR, l, r);
                    accL += l; accR += r;
                }
                accL /= (float) v.os; accR /= (float) v.os;

                if (! std::isfinite (accL) || ! std::isfinite (accR) || std::abs (accL) > 10.0f)
                {
                    v.clear();       // safety: never let a blow-up reach the speakers
                    accL = accR = 0.0f;
                }
                if (v.stealing)
                {
                    v.fade -= fadeStep;
                    if (v.fade <= 0.0f) { v.on = false; v.clear(); continue; }
                }
                sumL += accL * v.fade; sumR += accR * v.fade;

                const float a = std::abs (accL) + std::abs (accR);
                v.envelope = std::max (a, v.envelope * decayEnv);
                const bool excitingNow = v.pulsePos < v.pulseLen || live.inputGain > 0.0f || v.sustain > 0.0f;
                if (v.envelope < kSilence && ! v.held && ! excitingNow) ++v.silentSamples; else v.silentSamples = 0;
                if (v.silentSamples > (int) (0.1 * sampleRate) && params.playMode == PlayMode::Instrument)
                {
                    v.on = false;
                    v.clear();
                }
            }

            // DC blocker + gentle limiter
            const float outGain = kOutScale * shapeTrim (geo->shape) * params.gain;
            const float yl = sumL * outGain, yr = sumR * outGain;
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
    }

    int count = 0;
    for (auto& v : voices) count += v.on ? 1 : 0;
    activeVoices.store (count);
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
        const float k = (float) v.omegaDt * kVisScale * v.fade;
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
