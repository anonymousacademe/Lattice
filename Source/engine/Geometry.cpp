#include "Geometry.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ps2d
{

const char* shapeName (ShapePreset s)
{
    switch (s)
    {
        case ShapePreset::String:         return "String";
        case ShapePreset::Membrane:       return "Membrane";
        case ShapePreset::SquareMembrane: return "Square";
        case ShapePreset::Plate:          return "Plate";
        case ShapePreset::Bar:            return "Bar";
        case ShapePreset::Cymbal:         return "Cymbal";
        default:                          return "?";
    }
}

//==============================================================================
float Geometry::maxBending (ShapePreset s)
{
    // Bending makes upper partials inharmonic (plate/bar character) but also
    // raises the highest eigenvalue, which lowers the pitch ceiling of the
    // explicit scheme. These limits keep the ceiling usable at 4x oversampling.
    switch (s)
    {
        case ShapePreset::Plate:
        case ShapePreset::Bar:
        case ShapePreset::Cymbal: return 3.0f;
        default:                  return 0.5f;
    }
}

int Geometry::nearestActive (float nx, float ny) const
{
    const float fx = std::clamp (nx, 0.0f, 1.0f) * (float) (N - 1);
    const float fy = std::clamp (ny, 0.0f, 1.0f) * (float) (N - 1);
    int best = activeIndex.empty() ? idx (N / 2, N / 2) : activeIndex.front();
    float bestD = std::numeric_limits<float>::max();
    for (int i : activeIndex)
    {
        const float x = (float) (i % P - 1), y = (float) (i / P - 1);
        const float d = (x - fx) * (x - fx) + (y - fy) * (y - fy);
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

//==============================================================================
Geometry Geometry::build (ShapePreset shape, float bending)
{
    Geometry g;
    g.shape = shape;
    g.bending = std::max (0.0f, bending);
    g.type.assign (Len, NodeType::Void);

    auto set = [&g] (int x, int y, NodeType t) { g.type[(size_t) idx (x, y)] = t; };
    const float c = 0.5f * (float) (N - 1);

    switch (shape)
    {
        case ShapePreset::String:
        {
            const int y = N / 2;
            for (int x = 0; x < N; ++x)
                set (x, y, (x == 0 || x == N - 1) ? NodeType::Anchor : NodeType::Active);
            break;
        }
        case ShapePreset::Membrane:
        case ShapePreset::Cymbal:
        {
            const float R = c;   // radius in lattice units
            for (int y = 0; y < N; ++y)
                for (int x = 0; x < N; ++x)
                {
                    const float r = std::hypot ((float) x - c, (float) y - c);
                    if (r <= R - 1.0f)       set (x, y, NodeType::Active);
                    else if (r <= R + 0.5f)  set (x, y, shape == ShapePreset::Membrane ? NodeType::Anchor
                                                                                       : NodeType::Void);
                }
            if (shape == ShapePreset::Cymbal)
                for (int y = N / 2 - 2; y <= N / 2 + 1; ++y)
                    for (int x = N / 2 - 2; x <= N / 2 + 1; ++x)
                        set (x, y, NodeType::Anchor);
            break;
        }
        case ShapePreset::SquareMembrane:
        case ShapePreset::Plate:
        {
            for (int y = 0; y < N; ++y)
                for (int x = 0; x < N; ++x)
                    set (x, y, (x == 0 || y == 0 || x == N - 1 || y == N - 1) ? NodeType::Anchor
                                                                              : NodeType::Active);
            break;
        }
        case ShapePreset::Bar:
        {
            const int h = 6, y0 = N / 2 - h / 2;
            for (int y = y0; y < y0 + h; ++y)
                for (int x = 0; x < N; ++x)
                    set (x, y, NodeType::Active);
            // Free-free bar nodal points sit at 22.4% and 77.6% of the length.
            // Pin only the centre rows (like a cord through the bar) so the three
            // segments stay coupled through the outer rows.
            for (float f : { 0.224f, 0.776f })
            {
                const int x = (int) std::lround (f * (float) (N - 1));
                for (int y = y0 + h / 2 - 1; y <= y0 + h / 2; ++y)
                    set (x, y, NodeType::Anchor);
            }
            break;
        }
        default: break;
    }

    g.finalise();
    g.computeEigenBounds();
    return g;
}

void Geometry::finalise()
{
    active.assign (Len, 0.0f);
    degree.assign (Len, 0.0f);
    activeIndex.clear();

    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x)
        {
            const int i = idx (x, y);
            if (type[(size_t) i] != NodeType::Active)
                continue;
            active[(size_t) i] = 1.0f;
            activeIndex.push_back (i);
            int d = 0;
            for (int j : { i - 1, i + 1, i - P, i + P })
                if (type[(size_t) j] != NodeType::Void)
                    ++d;
            degree[(size_t) i] = (float) d;
        }
    numActive = (int) activeIndex.size();
}

//==============================================================================
// Extreme eigenvalues of K restricted to active nodes.
//   lambdaMax: power iteration.
//   lambdaMin: inverse iteration, each solve by conjugate gradients (K is SPD
//              because every connected component touches at least one anchor).
// Done once per geometry change, on the message thread.
void Geometry::computeEigenBounds()
{
    if (numActive == 0)
        return;

    std::vector<double> a ((size_t) Len, 0.0), b ((size_t) Len, 0.0), s ((size_t) Len, 0.0);

    auto dot = [this] (const std::vector<double>& x, const std::vector<double>& y)
    {
        double acc = 0.0;
        for (int i : activeIndex) acc += (double) x[(size_t) i] * (double) y[(size_t) i];
        return acc;
    };
    auto normalise = [&] (std::vector<double>& x)
    {
        const double n = std::sqrt (dot (x, x));
        if (n > 0.0) for (int i : activeIndex) x[(size_t) i] /= n;
    };
    auto seed = [this] (std::vector<double>& x, unsigned salt)
    {
        unsigned st = 12345u + salt;
        std::fill (x.begin(), x.end(), 0.0);
        for (int i : activeIndex)
        {
            st = st * 1664525u + 1013904223u;
            x[(size_t) i] = 0.5 + (double) (st >> 8) / (double) (1u << 24);   // positive bias -> overlaps fundamental
        }
    };

    // --- lambdaMax of L (for damping) and of K (for stability) -------------
    auto powerMax = [&] (bool useK)
    {
        seed (a, 7);
        normalise (a);
        double lam = 0.0;
        for (int it = 0; it < 2000; ++it)
        {
            if (useK) applyK (a.data(), b.data(), s.data()); else applyL (a.data(), b.data());
            lam = dot (a, b);
            a.swap (b);
            normalise (a);
        }
        // Power iteration converges from below; add margin, and never exceed the
        // Gershgorin bound (deg <= 4 -> lambda(L) <= 8, lambda(K) <= 8 + 64 beta).
        const double gersh = useK ? 8.0 + 64.0 * bending : 8.0;
        return std::min (lam * 1.05, gersh);
    };
    lambdaMaxL = powerMax (false);
    lambdaMax  = bending > 0.0f ? powerMax (true) : lambdaMaxL;

    // --- lambdaMin by inverse iteration + CG ------------------------------
    std::vector<double> x ((size_t) Len, 0.0), r ((size_t) Len, 0.0), p ((size_t) Len, 0.0), Kp ((size_t) Len, 0.0);
    seed (a, 1);
    normalise (a);
    double lam = 1.0;
    for (int outer = 0; outer < 40; ++outer)
    {
        // Solve K x = a
        std::fill (x.begin(), x.end(), 0.0);
        r = a; p = a;
        double rr = dot (r, r);
        const double tol = 1e-20 * rr;
        for (int k = 0; k < 4000 && rr > tol; ++k)
        {
            applyK (p.data(), Kp.data(), s.data());
            const double alpha = rr / dot (p, Kp);
            for (int i : activeIndex)
            {
                x[(size_t) i] += alpha * p[(size_t) i];
                r[(size_t) i] -= alpha * Kp[(size_t) i];
            }
            const double rrNew = dot (r, r);
            const double beta = rrNew / rr;
            rr = rrNew;
            for (int i : activeIndex)
                p[(size_t) i] = r[(size_t) i] + beta * p[(size_t) i];
        }
        a = x;
        normalise (a);
        applyK (a.data(), b.data(), s.data());
        const double newLam = dot (a, b);
        const bool converged = std::abs (newLam - lam) < 1e-7 * std::abs (newLam);
        lam = newLam;
        if (converged) break;
    }
    lambdaMin = std::max (lam, 1e-9);
}

} // namespace ps2d
