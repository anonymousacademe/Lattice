// Headless checks for the physics engine: tuning accuracy, stability, cost.
// Build: cmake -B build -DPS2D_BUILD_PLUGIN=OFF && cmake --build build && ./build/engine_tests

#include "../Source/engine/Engine.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

using namespace ps2d;

static int failures = 0;
#define CHECK(cond, ...) do { if (! (cond)) { ++failures; std::printf ("  FAIL: " __VA_ARGS__); std::printf ("\n"); } } while (0)

static constexpr double kFs = 48000.0;

static std::vector<float> render (Engine& e, const EngineParams& p, int note, float vel, double seconds)
{
    e.setParams (p);
    const int total = (int) (seconds * kFs), block = 256;
    std::vector<float> out ((size_t) total), l (block), r (block);
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        NoteEvent ev { 0, NoteEvent::NoteOn, note, vel };
        e.process (nullptr, 0, l.data(), r.data(), n, &ev, pos == 0 ? 1 : 0);
        for (int i = 0; i < n; ++i) out[(size_t) (pos + i)] = 0.5f * (l[(size_t) i] + r[(size_t) i]);
    }
    return out;
}

// Strongest spectral peak between lo and hi Hz (Goertzel scan, Hann window).
static double peakHz (const std::vector<float>& x, size_t start, size_t len, double lo, double hi)
{
    double best = 0.0, bestHz = 0.0;
    for (double f = lo; f <= hi; f += 0.25)
    {
        const double w = 2.0 * M_PI * f / kFs, c = 2.0 * std::cos (w);
        double s1 = 0.0, s2 = 0.0;
        for (size_t i = 0; i < len; ++i)
        {
            const double win = 0.5 - 0.5 * std::cos (2.0 * M_PI * (double) i / (double) (len - 1));
            const double s0 = x[start + i] * win + c * s1 - s2;
            s2 = s1; s1 = s0;
        }
        const double mag = s1 * s1 + s2 * s2 - c * s1 * s2;
        if (mag > best) { best = mag; bestHz = f; }
    }
    return bestHz;
}

static std::unique_ptr<Engine> makeEngine (ShapePreset shape, float beta)
{
    auto e = std::make_unique<Engine>();
    e->prepare (kFs, 256);
    e->publishGeometry (std::make_unique<Geometry> (Geometry::build (shape, beta)));
    std::vector<float> l (16), r (16);
    e->process (nullptr, 0, l.data(), r.data(), 16, nullptr, 0); // takes the geometry
    e->collectGarbage();
    return e;
}

int main()
{
    std::printf ("Geometry (64 x 64 lattice)\n");
    for (int s = 0; s < (int) ShapePreset::NumPresets; ++s)
    {
        const auto shape = (ShapePreset) s;
        const float beta = (shape == ShapePreset::Plate || shape == ShapePreset::Bar || shape == ShapePreset::Cymbal) ? 2.0f : 0.0f;
        const auto t0 = std::chrono::steady_clock::now();
        const Geometry g = Geometry::build (shape, beta);
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
        const double fMax = kFs / M_PI * std::asin (std::min (1.0, std::sqrt (0.95 * 4.0 / g.lambdaMax * g.lambdaMin) / 2.0));
        std::printf ("  %-9s active=%4d  lamMin=%.3e  lamMax=%8.2f  maxPlayable@48k=%7.1f Hz  build=%.0f ms\n",
                     shapeName (shape), g.numActive, g.lambdaMin, g.lambdaMax, fMax, ms);
        CHECK (g.numActive > 0, "%s has no active masses", shapeName (shape));
        CHECK (g.lambdaMin > 0.0 && g.lambdaMin < g.lambdaMax, "%s eigen bounds invalid", shapeName (shape));
    }

    // Analytic check: string of n free masses between anchors, lambdaMin = 2 - 2cos(pi/(n+1)).
    {
        const Geometry g = Geometry::build (ShapePreset::String, 0.0f);
        const double expect = 2.0 - 2.0 * std::cos (M_PI / (g.numActive + 1));
        std::printf ("\nString lambdaMin %.6e vs analytic %.6e\n", g.lambdaMin, expect);
        CHECK (std::abs (g.lambdaMin / expect - 1.0) < 1e-3, "string eigenvalue off");
    }

    std::printf ("\nTuning (fundamental at the requested MIDI pitch)\n");
    struct Case { ShapePreset shape; float beta; int note; };
    for (const Case c : { Case { ShapePreset::String, 0.0f, 45 }, Case { ShapePreset::String, 0.0f, 57 },
                          Case { ShapePreset::SquareMembrane, 0.0f, 45 }, Case { ShapePreset::Membrane, 0.0f, 50 },
                          Case { ShapePreset::Plate, 2.0f, 45 }, Case { ShapePreset::Bar, 2.0f, 57 }, Case { ShapePreset::Membrane, 0.0f, 69 }, Case { ShapePreset::SquareMembrane, 0.0f, 81 } })
    {
        auto e = makeEngine (c.shape, c.beta);
        EngineParams p;
        p.tensionMod = 0.0f; p.decaySec = 8.0f; p.brightness = 1.0f;
        p.micMode = MicMode::Displacement;
        p.exciterX = 0.5f; p.exciterY = 0.5f; p.micLX = p.micRX = 0.5f; p.micLY = p.micRY = 0.5f;
        if (c.shape == ShapePreset::String) { p.exciterX = 0.3f; p.micLX = p.micRX = 0.4f; }
        if (c.shape == ShapePreset::Bar)    { p.exciterX = 0.02f; p.micLX = p.micRX = 0.98f; p.micMode = MicMode::Velocity; }
        const double expect = 440.0 * std::pow (2.0, (c.note - 69) / 12.0);
        const auto y = render (*e, p, c.note, 0.5f, 1.5f);
        const int osUsed = e->voiceOversampling (0);
        const double f = peakHz (y, 2400, 48000, expect * 0.8, expect * 1.2);
        const double cents = 1200.0 * std::log2 (f / expect);
        std::printf ("  %-9s note %d: expected %7.2f Hz, measured %7.2f Hz (%+.1f cents, %dx rate)\n",
                     shapeName (c.shape), c.note, expect, f, cents, osUsed);
        CHECK (std::abs (cents) < 10.0, "%s tuning off by %.1f cents", shapeName (c.shape), cents);
    }

    std::printf ("\nTension modulation raises pitch on a hard hit (square membrane, A2)\n");
    {
        EngineParams p;
        p.decaySec = 8.0f; p.brightness = 1.0f; p.micMode = MicMode::Displacement;
        p.exciterX = p.exciterY = p.micLX = p.micRX = p.micLY = p.micRY = 0.5f;
        auto e0 = makeEngine (ShapePreset::SquareMembrane, 0.0f);
        p.tensionMod = 0.0f;
        const double f0 = peakHz (render (*e0, p, 45, 1.0f, 0.4f), 480, 9600, 80, 160);
        auto e1 = makeEngine (ShapePreset::SquareMembrane, 0.0f);
        p.tensionMod = 1.0f;
        e1->setParams (p);
        std::vector<float> l (256), r (256);
        NoteEvent ev { 0, NoteEvent::NoteOn, 45, 1.0f };
        float peakE = 0.0f;
        for (int b = 0; b < 40; ++b) { e1->process (nullptr, 0, l.data(), r.data(), 256, &ev, b == 0 ? 1 : 0); peakE = std::max (peakE, e1->voiceEnergy (0)); }
        std::printf ("  peak mean u.Lu at velocity 1: %.3e\n", peakE);
        auto e2 = makeEngine (ShapePreset::SquareMembrane, 0.0f);
        const double f1 = peakHz (render (*e2, p, 45, 1.0f, 0.4f), 480, 9600, 80, 160);
        std::printf ("  first 200 ms: %.1f Hz (off) vs %.1f Hz (on), %+.0f cents\n", f0, f1, 1200.0 * std::log2 (f1 / f0));
        CHECK (f1 > f0 * 1.005, "tension modulation had no audible effect");
    }

    std::printf ("\nStability (5 s, worst-case settings, every shape)\n");
    for (int s = 0; s < (int) ShapePreset::NumPresets; ++s)
    {
        for (int os : { 1, 4 })
        {
            const auto shape = (ShapePreset) s;
            auto e = makeEngine (shape, Geometry::maxBending (shape));
            EngineParams p;
            p.tensionMod = 1.0f; p.hardness = 1.0f; p.brightness = 1.0f; p.decaySec = 10.0f; p.oversampling = os; p.micMode = MicMode::Displacement;
            const auto y = render (*e, p, 96, 1.0f, 5.0);
            float peak = 0.0f; bool finite = true;
            for (float v : y) { finite &= std::isfinite (v); peak = std::max (peak, std::abs (v)); }
            float tail = 0.0f;
            for (size_t i = y.size() - 4800; i < y.size(); ++i) tail = std::max (tail, std::abs (y[i]));
            std::printf ("  %-9s os=%d peak=%.3f tail=%.4f %s\n", shapeName (shape), os, peak, tail, finite ? "" : "NaN!");
            CHECK (finite && peak <= 1.0f, "%s unstable", shapeName (shape));
        }
    }

    std::printf ("\nLoudness at velocity 1, default settings (peak dBFS)\n");
    for (int s = 0; s < (int) ShapePreset::NumPresets; ++s)
    {
        const auto shape = (ShapePreset) s;
        auto e = makeEngine (shape, (shape == ShapePreset::Plate || shape == ShapePreset::Bar || shape == ShapePreset::Cymbal) ? 2.0f : 0.0f);
        EngineParams p;
        const auto y = render (*e, p, 48, 1.0f, 1.0);
        float peak = 0.0f;
        for (float v : y) peak = std::max (peak, std::abs (v));
        std::printf ("  %-9s %6.1f dB\n", shapeName (shape), 20.0 * std::log10 (std::max (peak, 1e-9f)));
        CHECK (peak > 0.1f && peak < 0.6f, "%s level out of range", shapeName (shape));
    }

    std::printf ("\nResonator mode: white-noise audio input drives the body\n");
    {
        auto e = makeEngine (ShapePreset::Plate, 2.0f);
        EngineParams p;
        p.playMode = PlayMode::Resonator; p.exciter = ExciterType::AudioOnly; p.inputGain = 1.0f;
        e->setParams (p);
        std::vector<float> in (256), l (256), r (256);
        unsigned st = 1u;
        float peak = 0.0f; bool finite = true;
        for (int b = 0; b < 400; ++b)
        {
            for (auto& v : in) { st = st * 1664525u + 1013904223u; v = 0.3f * (((float) (st >> 9) / (float) (1u << 23)) * 2.0f - 1.0f); }
            const float* ins[1] = { in.data() };
            e->process (ins, 1, l.data(), r.data(), 256, nullptr, 0);
            for (float v : l) { finite &= std::isfinite (v); peak = std::max (peak, std::abs (v)); }
        }
        std::printf ("  2 s of noise at -10 dBFS: output peak %.1f dB\n", 20.0 * std::log10 (std::max (peak, 1e-9f)));
        CHECK (finite && peak > 0.03f && peak < 0.7f, "resonator mode did not respond to input");
    }

    std::printf ("\nCost per voice (real-time factor = CPU time / audio time, single core)\n");
    for (int s = 0; s < (int) ShapePreset::NumPresets; ++s)
    {
        const auto shape = (ShapePreset) s;
        auto e = makeEngine (shape, (shape == ShapePreset::Plate || shape == ShapePreset::Bar || shape == ShapePreset::Cymbal) ? 2.0f : 0.0f);
        EngineParams p;
        p.decaySec = 30.0f; p.polyphony = 1;
        const auto t0 = std::chrono::steady_clock::now();
        render (*e, p, 48, 1.0f, 2.0);
        const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("  %-9s %.1f%% of one core per voice\n", shapeName (shape), 100.0 * sec / 2.0);
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
