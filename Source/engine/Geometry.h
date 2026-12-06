#pragma once

// A fixed 2D lattice of point masses. Every node is one of:
//   Active  - a mass that moves (out of plane, displacement z)
//   Anchor  - pinned, z == 0 always (Dirichlet boundary)
//   Void    - empty space; springs to it do not exist (free / Neumann boundary)
//
// A scene places one or more *bodies* (discs, rectangles, lines) on the lattice.
// Each body has its own tension, mass density and bending stiffness; bodies can be
// coupled by explicit "bridge" springs between any two nodes.
//
// Stiffness operator (symmetric, positive definite on active nodes):
//   Ks u  - weighted graph Laplacian (spring network)
//   K  u  = Ks u + Ks (B (Ks u))   with B = diag(bending per node)
// Equation of motion: M u'' = -c^2 K u, M = diag(mass).
//
// The engine is plain C++17 with no JUCE dependency so it can be unit-tested,
// benchmarked, and later wrapped for Python to generate surrogate training data.

#include <cstdint>
#include <string>
#include <vector>

namespace ps2d
{

enum class NodeType : std::uint8_t { Void = 0, Active = 1, Anchor = 2 };

enum class ShapePreset : int
{
    String = 0,     // 1 x N chain, fixed ends
    Membrane,       // circular drumhead, fixed rim
    SquareMembrane, // square drumhead, fixed edges
    Plate,          // square plate with bending stiffness, clamped edges
    Bar,            // narrow bar with bending, held at its two free-free nodal points
    Cymbal,         // circular plate held at the centre, free rim
    TwinDrums,      // two drums a fifth apart, coupled by bridge springs
    Kalimba,        // seven tuned tines clamped to a shared soundboard
    HarpBoard,      // five tuned strings coupled to a soundboard
    GongChain,      // three centre-held plates of falling size, chained
    NumPresets
};

const char* shapeName (ShapePreset s);

// Where the mallet and the two mics start for each scene (normalised 0..1).
struct SceneLayout { float exX, exY, micLX, micLY, micRX, micRY; };
SceneLayout sceneLayout (ShapePreset s);

struct Geometry
{
    static constexpr int N   = 64;        // masses per side
    static constexpr int P   = N + 2;     // padded side (one ring of void/anchor)
    static constexpr int Len = P * P;

    struct Bridge { int a = 0, b = 0; float k = 0.0f; };

    ShapePreset shape = ShapePreset::SquareMembrane;
    float bendScale = 0.0f;               // global multiplier on per-body bending

    std::vector<NodeType> type;           // size Len
    std::vector<float> invMass;           // 1/m for active nodes, else 0 (size Len)
    std::vector<float> active;            // 1 for active nodes, else 0 (size Len)
    std::vector<float> kR, kD;            // spring to the right / below neighbour (size Len)
    std::vector<float> bend;              // B diagonal (size Len)
    std::vector<Bridge> bridges;          // extra springs between arbitrary active nodes
    std::vector<int> activeIndex;         // padded indices of active nodes
    int numActive = 0;
    bool hasBending = false;

    // Bounding box of active nodes in padded coordinates (inclusive). Loops
    // only visit this box, so a string or a small scene costs far less than a plate.
    int bx0 = 1, bx1 = N, by0 = 1, by1 = N;

    // Extreme eigenvalues of M^-1 K (the squared angular frequencies per unit c^2).
    double lambdaMin = 1.0;
    double lambdaMax = 8.0;
    double lambdaMaxL = 8.0;              // of M^-1 Ks alone (bounds the damping term)

    static int idx (int x, int y) { return (y + 1) * P + (x + 1); } // x,y in [-1, N]

    // out = Ks u over the bounding box (non-active nodes hold u == 0).
    template <typename T> void applyKs (const T* u, T* out) const
    {
        const float* r = kR.data();
        const float* d = kD.data();
        const float* a = active.data();
        for (int y = by0; y <= by1; ++y)
        {
            const int row = y * P;
            for (int i = row + bx0; i <= row + bx1; ++i)
            {
                const T ui = u[i];
                const T f = (T) r[i] * (ui - u[i + 1]) + (T) r[i - 1] * (ui - u[i - 1])
                          + (T) d[i] * (ui - u[i + P]) + (T) d[i - P] * (ui - u[i - P]);
                out[i] = (T) a[i] * f;
            }
        }
        for (const auto& e : bridges)
        {
            const T f = (T) e.k * (u[e.a] - u[e.b]);
            out[e.a] += f;
            out[e.b] -= f;
        }
    }

    // out = K u = Ks u + Ks (B Ks u); scratch is clobbered.
    template <typename T> void applyK (const T* u, T* out, T* scratch) const
    {
        applyKs (u, out);
        if (! hasBending)
            return;
        for (int y = by0; y <= by1; ++y)
            for (int i = y * P + bx0; i <= y * P + bx1; ++i)
                scratch[i] = (T) bend[i] * out[i];
        applyKs (scratch, scratch + Len);   // scratch must hold 2 * Len
        for (int y = by0; y <= by1; ++y)
            for (int i = y * P + bx0; i <= y * P + bx1; ++i)
                out[i] += scratch[Len + i];
    }

    // Largest bending coefficient the Stiffness control reaches for this shape.
    static float maxBending (ShapePreset s);

    // Nearest active node (padded index) to normalised coordinates (0..1, 0..1).
    int nearestActive (float nx, float ny) const;

    static Geometry build (ShapePreset shape, float bendScale);

private:
    void computeEigenBounds();
};

} // namespace ps2d
