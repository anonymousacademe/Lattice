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
        case ShapePreset::TwinDrums:      return "Twin Drums";
        case ShapePreset::Kalimba:        return "Kalimba";
        case ShapePreset::HarpBoard:      return "Harp Board";
        case ShapePreset::GongChain:      return "Gong Chain";
        default:                          return "?";
    }
}

SceneLayout sceneLayout (ShapePreset s)
{
    switch (s)
    {
        case ShapePreset::String:     return { 0.15f, 0.50f, 0.30f, 0.50f, 0.80f, 0.50f };
        case ShapePreset::Bar:        return { 0.04f, 0.50f, 0.50f, 0.50f, 0.96f, 0.50f };
        case ShapePreset::Cymbal:     return { 0.82f, 0.30f, 0.28f, 0.62f, 0.70f, 0.75f };
        case ShapePreset::TwinDrums:  return { 0.17f, 0.42f, 0.30f, 0.62f, 0.80f, 0.40f };
        case ShapePreset::Kalimba:    return { 0.51f, 0.20f, 0.51f, 0.50f, 0.70f, 0.86f };
        case ShapePreset::HarpBoard:  return { 0.35f, 0.095f, 0.70f, 0.095f, 0.70f, 0.78f };
        case ShapePreset::GongChain:  return { 0.15f, 0.25f, 0.30f, 0.62f, 0.60f, 0.42f };
        default:                      return { 0.31f, 0.37f, 0.62f, 0.58f, 0.72f, 0.35f };
    }
}

float Geometry::maxBending (ShapePreset s)
{
    // Bending makes upper partials inharmonic (plate/bar character) but also
    // raises the highest eigenvalue, which lowers the pitch ceiling of the
    // explicit scheme. These limits keep the ceiling usable at 4x oversampling.
    switch (s)
    {
        case ShapePreset::Plate:
        case ShapePreset::Bar:
        case ShapePreset::Cymbal:
        case ShapePreset::GongChain: return 3.0f;
        case ShapePreset::Kalimba:
        case ShapePreset::HarpBoard: return 1.5f;
        default:                     return 0.5f;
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
namespace
{
    enum class Edge { Fixed, Free, Ends, BottomEnd };
    enum class Kind { Disc, Rect };

    struct Body
    {
        Kind kind = Kind::Rect;
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // Rect: inclusive lattice bounds
        float cx = 0, cy = 0, r = 0;            // Disc
        float tension = 1.0f, mass = 1.0f, bend = 0.0f;
        Edge edge = Edge::Fixed;
        std::vector<std::pair<int, int>> pins;  // lattice coords pinned to z = 0

        bool contains (int x, int y) const
        {
            if (kind == Kind::Disc)
                return std::hypot ((float) x - cx, (float) y - cy) <= r;
            return (float) x >= x0 && (float) x <= x1 && (float) y >= y0 && (float) y <= y1;
        }
    };

    struct BridgeSpec { int ax, ay, bx, by; float k; };

    Body rect (float x0, float y0, float x1, float y1, Edge e, float tension = 1, float mass = 1, float bend = 0)
    {
        Body b; b.kind = Kind::Rect; b.x0 = x0; b.y0 = y0; b.x1 = x1; b.y1 = y1; b.edge = e;
        b.tension = tension; b.mass = mass; b.bend = bend; return b;
    }
    Body disc (float cx, float cy, float r, Edge e, float tension = 1, float mass = 1, float bend = 0)
    {
        Body b; b.kind = Kind::Disc; b.cx = cx; b.cy = cy; b.r = r; b.edge = e;
        b.tension = tension; b.mass = mass; b.bend = bend; return b;
    }

    void describeScene (ShapePreset shape, std::vector<Body>& bodies, std::vector<BridgeSpec>& bridges)
    {
        constexpr int N = Geometry::N;
        const float c = 0.5f * (float) (N - 1);
        switch (shape)
        {
            case ShapePreset::String:
                bodies.push_back (rect (1, N / 2, N - 2, N / 2, Edge::Ends, 1, 1, 1));
                break;
            case ShapePreset::Membrane:
                bodies.push_back (disc (c, c, c - 1.0f, Edge::Fixed, 1, 1, 0));
                break;
            case ShapePreset::SquareMembrane:
                bodies.push_back (rect (1, 1, N - 2, N - 2, Edge::Fixed, 1, 1, 0));
                break;
            case ShapePreset::Plate:
                // Smaller than the membranes: bending makes plates costly and lowers
                // the pitch ceiling, and both scale with size.
                bodies.push_back (rect (8, 8, N - 9, N - 9, Edge::Fixed, 1, 1, 1));
                break;
            case ShapePreset::Bar:
            {
                const int h = 6, y0 = N / 2 - h / 2;
                Body b = rect (0, (float) y0, N - 1, (float) (y0 + h - 1), Edge::Free, 1, 1, 1);
                // Free-free bar nodal points at 22.4% and 77.6%; pin only the centre
                // rows (like a cord through the bar) so the segments stay coupled.
                for (float f : { 0.224f, 0.776f })
                {
                    const int x = (int) std::lround (f * (float) (N - 1));
                    b.pins.push_back ({ x, y0 + h / 2 - 1 });
                    b.pins.push_back ({ x, y0 + h / 2 });
                }
                bodies.push_back (b);
                break;
            }
            case ShapePreset::Cymbal:
            {
                Body b = disc (c, c, 24.0f, Edge::Free, 1, 1, 1);
                for (int y = N / 2 - 2; y <= N / 2 + 1; ++y)
                    for (int x = N / 2 - 2; x <= N / 2 + 1; ++x)
                        b.pins.push_back ({ x, y });
                bodies.push_back (b);
                break;
            }
            case ShapePreset::TwinDrums:
            {
                // Disc frequency ~ sqrt(T)/r: drum B sits a fifth above drum A.
                const float rA = 14.0f, rB = 11.0f;
                const float tB = std::pow (1.5f * rB / rA, 2.0f);
                bodies.push_back (disc (17, 32, rA, Edge::Fixed, 1.0f, 1, 0.3f));
                bodies.push_back (disc (48, 32, rB, Edge::Fixed, tB, 1, 0.3f));
                for (int y : { 28, 32, 36 })
                    bridges.push_back ({ 29, y, 39, y, 0.25f });
                break;
            }
            case ShapePreset::Kalimba:
            {
                // Seven tines clamped at the bottom (free tips) over a heavier soundboard.
                // A clamped-free string-like tine: f ~ sqrt(T) / (4 L).
                bodies.push_back (rect (4, 47, 59, 61, Edge::Fixed, 1.0f, 3.0f, 1.0f));
                const float ratios[7] = { 1.0f, 9.0f / 8.0f, 5.0f / 4.0f, 3.0f / 2.0f, 5.0f / 3.0f, 2.0f, 9.0f / 4.0f };
                const int order[7] = { 6, 4, 2, 0, 1, 3, 5 };   // longest in the middle
                for (int k = 0; k < 7; ++k)
                {
                    const float len = std::round (34.0f / ratios[order[k]]);
                    const int x = 8 + k * 8;
                    Body t = rect ((float) x, 42.0f - len + 1.0f, (float) x, 42.0f, Edge::BottomEnd, 1.0f, 1.0f, 0.3f);
                    bodies.push_back (t);
                    bridges.push_back ({ x, 42, x, 48, 0.35f });
                }
                break;
            }
            case ShapePreset::HarpBoard:
            {
                // Five strings of falling length (same tension), each tied to a soundboard.
                bodies.push_back (rect (6, 38, 57, 61, Edge::Fixed, 1.0f, 2.0f, 1.0f));
                const float ratios[5] = { 1.0f, 5.0f / 4.0f, 3.0f / 2.0f, 2.0f, 5.0f / 2.0f };
                for (int k = 0; k < 5; ++k)
                {
                    const int y = 6 + k * 6;
                    const float len = std::round (56.0f / ratios[k]);
                    bodies.push_back (rect (4, (float) y, 4 + len - 1, (float) y, Edge::Ends, 1.0f, 1.0f, 0.2f));
                    bridges.push_back ({ 10, y, 12 + k * 9, 39, 0.3f });
                }
                break;
            }
            case ShapePreset::GongChain:
            {
                const float cxs[3] = { 14, 37, 55 }, rs[3] = { 12, 9, 6.5f };
                for (int k = 0; k < 3; ++k)
                {
                    Body b = disc (cxs[k], 32, rs[k], Edge::Free, 1, 1, 1);
                    for (int y = 31; y <= 32; ++y)
                        for (int x = (int) cxs[k] - 1; x <= (int) cxs[k]; ++x)
                            b.pins.push_back ({ x, y });
                    bodies.push_back (b);
                }
                bridges.push_back ({ 25, 32, 29, 32, 0.3f });
                bridges.push_back ({ 45, 32, 49, 32, 0.3f });
                break;
            }
            default: break;
        }
    }
}

Geometry Geometry::build (ShapePreset shape, float bendScale)
{
    Geometry g;
    g.shape = shape;
    g.bendScale = std::max (0.0f, bendScale);
    g.type.assign (Len, NodeType::Void);
    g.invMass.assign (Len, 0.0f);
    g.active.assign (Len, 0.0f);
    g.kR.assign (Len, 0.0f);
    g.kD.assign (Len, 0.0f);
    g.bend.assign (Len, 0.0f);

    std::vector<Body> bodies;
    std::vector<BridgeSpec> bridgeSpecs;
    describeScene (shape, bodies, bridgeSpecs);

    std::vector<int> owner ((size_t) Len, -1);
    auto inLattice = [] (int x, int y) { return x >= 0 && y >= 0 && x < N && y < N; };

    // 1. Mass nodes
    for (int b = 0; b < (int) bodies.size(); ++b)
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x)
            {
                const int i = idx (x, y);
                if (owner[(size_t) i] < 0 && bodies[(size_t) b].contains (x, y))
                {
                    owner[(size_t) i] = b;
                    g.type[(size_t) i] = NodeType::Active;
                }
            }

    // 2. Boundaries and pins
    for (int b = 0; b < (int) bodies.size(); ++b)
    {
        const Body& body = bodies[(size_t) b];
        for (auto [px, py] : body.pins)
            if (inLattice (px, py)) g.type[(size_t) idx (px, py)] = NodeType::Anchor;

        if (body.edge == Edge::Free)
            continue;
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x)
            {
                const int i = idx (x, y);
                if (owner[(size_t) i] != b || g.type[(size_t) i] != NodeType::Active)
                    continue;
                auto anchorAt = [&] (int dx, int dy)
                {
                    const int j = idx (x + dx, y + dy);
                    if (g.type[(size_t) j] == NodeType::Void) { g.type[(size_t) j] = NodeType::Anchor; owner[(size_t) j] = b; }
                };
                switch (body.edge)
                {
                    case Edge::Fixed:     anchorAt (1, 0); anchorAt (-1, 0); anchorAt (0, 1); anchorAt (0, -1); break;
                    case Edge::Ends:      anchorAt (1, 0); anchorAt (-1, 0); break;
                    case Edge::BottomEnd: anchorAt (0, 1); break;
                    default: break;
                }
            }
    }

    // 3. Masses, bending, springs
    auto tensionOf = [&] (int i) { return owner[(size_t) i] >= 0 ? bodies[(size_t) owner[(size_t) i]].tension : 0.0f; };
    for (int y = -1; y < N; ++y)
        for (int x = -1; x < N; ++x)
        {
            const int i = idx (x, y);
            if (g.type[(size_t) i] == NodeType::Active)
            {
                const Body& body = bodies[(size_t) owner[(size_t) i]];
                g.invMass[(size_t) i] = 1.0f / body.mass;
                g.active[(size_t) i] = 1.0f;
                g.bend[(size_t) i] = body.bend * g.bendScale;
            }
            for (int dir = 0; dir < 2; ++dir)
            {
                const int j = dir == 0 ? i + 1 : i + P;
                const auto ti = g.type[(size_t) i], tj = g.type[(size_t) j];
                float k = 0.0f;
                if (ti == NodeType::Active && tj == NodeType::Active)
                    k = owner[(size_t) i] == owner[(size_t) j] ? tensionOf (i) : 0.0f;
                else if (ti == NodeType::Active && tj == NodeType::Anchor)
                    k = tensionOf (i);
                else if (ti == NodeType::Anchor && tj == NodeType::Active)
                    k = tensionOf (j);
                (dir == 0 ? g.kR : g.kD)[(size_t) i] = k;
            }
        }

    for (int i = 0; i < Len; ++i)
        if (g.type[(size_t) i] == NodeType::Active)
            g.activeIndex.push_back (i);
    g.numActive = (int) g.activeIndex.size();
    g.hasBending = false;
    for (int i : g.activeIndex) g.hasBending = g.hasBending || g.bend[(size_t) i] > 0.0f;

    // 4. Bridges between the nearest active nodes to the given coordinates
    for (const auto& s : bridgeSpecs)
    {
        const int a = g.nearestActive ((float) s.ax / (float) (N - 1), (float) s.ay / (float) (N - 1));
        const int b = g.nearestActive ((float) s.bx / (float) (N - 1), (float) s.by / (float) (N - 1));
        if (a != b) g.bridges.push_back ({ a, b, s.k });
    }

    g.bx0 = g.by0 = P; g.bx1 = g.by1 = 0;
    for (int i : g.activeIndex)
    {
        const int x = i % P, y = i / P;
        g.bx0 = std::min (g.bx0, x); g.bx1 = std::max (g.bx1, x);
        g.by0 = std::min (g.by0, y); g.by1 = std::max (g.by1, y);
    }
    if (g.numActive == 0) { g.bx0 = g.by0 = 1; g.bx1 = g.by1 = 0; }

    g.computeEigenBounds();
    return g;
}

//==============================================================================
// Extreme eigenvalues of M^-1 K via the symmetric form S = M^-1/2 K M^-1/2.
//   lambdaMax: power iteration (capped by a Gershgorin bound).
//   lambdaMin: inverse iteration, each solve by conjugate gradients (S is SPD
//              because every connected component touches an anchor).
// Done once per geometry change, off the audio thread.
void Geometry::computeEigenBounds()
{
    if (numActive == 0)
        return;

    std::vector<double> sq ((size_t) Len, 0.0);
    for (int i : activeIndex) sq[(size_t) i] = std::sqrt ((double) invMass[(size_t) i]);

    std::vector<double> t ((size_t) Len, 0.0), s2 ((size_t) 2 * Len, 0.0);
    // y = S x
    auto applyS = [&] (const std::vector<double>& x, std::vector<double>& y, bool full)
    {
        for (int i : activeIndex) t[(size_t) i] = sq[(size_t) i] * x[(size_t) i];
        if (full) applyK (t.data(), y.data(), s2.data());
        else      applyKs (t.data(), y.data());
        for (int i : activeIndex) y[(size_t) i] *= sq[(size_t) i];
    };
    auto dot = [this] (const std::vector<double>& x, const std::vector<double>& y)
    {
        double acc = 0.0;
        for (int i : activeIndex) acc += x[(size_t) i] * y[(size_t) i];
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

    std::vector<double> a ((size_t) Len, 0.0), b ((size_t) Len, 0.0);

    // Gershgorin bound on M^-1 Ks: max_i (2 * sum of spring constants at i) / m_i.
    double gershL = 0.0;
    for (int i : activeIndex)
    {
        double ks = kR[(size_t) i] + kR[(size_t) i - 1] + kD[(size_t) i] + kD[(size_t) i - P];
        for (const auto& e : bridges) if (e.a == i || e.b == i) ks += e.k;
        gershL = std::max (gershL, 2.0 * ks * invMass[(size_t) i]);
    }
    double maxBendM = 0.0;
    for (int i : activeIndex) maxBendM = std::max (maxBendM, (double) bend[(size_t) i] / invMass[(size_t) i]);

    auto powerMax = [&] (bool full)
    {
        seed (a, 7);
        normalise (a);
        double lam = 0.0;
        for (int it = 0; it < 2000; ++it)
        {
            applyS (a, b, full);
            lam = dot (a, b);
            a.swap (b);
            normalise (a);
        }
        // Power iteration converges from below; add margin, never exceed Gershgorin.
        const double gersh = full ? gershL + maxBendM * gershL * gershL : gershL;
        return std::min (lam * 1.05, gersh);
    };
    lambdaMaxL = powerMax (false);
    lambdaMax  = hasBending ? powerMax (true) : lambdaMaxL;

    // --- lambdaMin by inverse iteration + CG ------------------------------
    std::vector<double> x ((size_t) Len, 0.0), r ((size_t) Len, 0.0), p ((size_t) Len, 0.0), Kp ((size_t) Len, 0.0);
    seed (a, 1);
    normalise (a);
    double lam = 1.0;
    for (int outer = 0; outer < 40; ++outer)
    {
        std::fill (x.begin(), x.end(), 0.0);
        r = a; p = a;
        double rr = dot (r, r);
        const double tol = 1e-20 * rr;
        for (int k = 0; k < 4000 && rr > tol; ++k)
        {
            applyS (p, Kp, true);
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
        applyS (a, b, true);
        const double newLam = dot (a, b);
        const bool converged = std::abs (newLam - lam) < 1e-7 * std::abs (newLam);
        lam = newLam;
        if (converged) break;
    }
    lambdaMin = std::max (lam, 1e-9);
}

} // namespace ps2d
