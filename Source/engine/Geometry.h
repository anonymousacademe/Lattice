#pragma once

// A fixed 2D lattice of point masses. Every node is one of:
//   Active  - a mass that moves (out of plane, displacement z)
//   Anchor  - pinned, z == 0 always (Dirichlet boundary)
//   Void    - empty space; springs to it do not exist (free / Neumann boundary)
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
    NumPresets
};

const char* shapeName (ShapePreset s);

struct Geometry
{
    static constexpr int N   = 64;        // masses per side
    static constexpr int P   = N + 2;     // padded side (one ring of void/anchor)
    static constexpr int Len = P * P;

    ShapePreset shape = ShapePreset::SquareMembrane;
    float bending = 0.0f;                 // beta in K = L + beta * L^2

    std::vector<NodeType> type;           // size Len
    std::vector<float> active;            // 1 for active nodes, else 0 (size Len)
    std::vector<float> degree;            // # non-void neighbours (size Len)
    std::vector<int> activeIndex;         // padded indices of active nodes
    int numActive = 0;

    // Extreme eigenvalues of the per-unit stiffness operator K on active nodes.
    double lambdaMin = 1.0;
    double lambdaMax = 8.0;
    double lambdaMaxL = 8.0;              // largest eigenvalue of L alone (for damping limits)

    static int idx (int x, int y) { return (y + 1) * P + (x + 1); } // x,y in [-1, N]

    // Graph Laplacian with Dirichlet anchors and Neumann voids:
    // (L u)_i = deg_i * u_i - sum_{active nbrs j} u_j     (anchors/voids hold u = 0)
    template <typename T> void applyL (const T* u, T* out) const
    {
        // Branch-free: non-active nodes hold u == 0, so summing all 4 neighbours is
        // exact, and multiplying by `active` zeroes the output off the mesh.
        const float* a = active.data();
        const float* d = degree.data();
        for (int y = 1; y <= N; ++y)
        {
            const int row = y * P;
            for (int x = 1; x <= N; ++x)
            {
                const int i = row + x;
                out[i] = (T) a[i] * ((T) d[i] * u[i] - (u[i - 1] + u[i + 1] + u[i - P] + u[i + P]));
            }
        }
    }
    // K u = L u + beta * L(L u)
    template <typename T> void applyK (const T* u, T* out, T* scratch) const
    {
        applyL (u, out);
        if (bending <= 0.0f)
            return;
        applyL (out, scratch);
        for (int i = 0; i < Len; ++i)
            out[i] += (T) bending * scratch[i];
    }

    // Largest bending coefficient the Stiffness control reaches for this shape.
    static float maxBending (ShapePreset s);

    // Nearest active node (padded index) to normalised coordinates (0..1, 0..1).
    int nearestActive (float nx, float ny) const;

    static Geometry build (ShapePreset shape, float bending);

private:
    void finalise();
    void computeEigenBounds();
};

} // namespace ps2d
