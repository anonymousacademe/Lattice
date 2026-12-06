# Lattice

A playable 2D physical-modelling instrument (VST3 / AU / Standalone). A 64 × 64 lattice of point masses joined by springs vibrates out of the plane; you strike it with a mallet, brush it, or drive it with audio, and two virtual mics pick up the sound.

Version 1 is a plain physics engine. It is also the training-data generator for the next step: a physics-informed ML surrogate that replaces the expensive mass-spring core.

## Install

Every push builds the plugin on GitHub Actions. Open the latest run under **Actions → Build**, download `Lattice-macOS` or `Lattice-Windows`, and unzip.

| OS | Copy | To |
| --- | --- | --- |
| macOS | `Lattice.vst3` | `~/Library/Audio/Plug-Ins/VST3/` |
| macOS | `Lattice.component` | `~/Library/Audio/Plug-Ins/Components/` |
| Windows | `Lattice.vst3` | `C:\Program Files\Common Files\VST3\` |

The macOS builds are ad-hoc signed, not notarised. After copying, clear the download quarantine once:

```sh
xattr -cr ~/Library/Audio/Plug-Ins/VST3/Lattice.vst3 ~/Library/Audio/Plug-Ins/Components/Lattice.component
```

Then rescan plug-ins in your DAW (Ableton: Settings → Plug-Ins → Rescan).

## Playing it

- **Body tiles** pick a preset shape: String, Membrane (round drum), Square, Plate, Bar, Cymbal (held at the centre, free rim).
- **Click the canvas** to strike at that spot (shift-click = soft). **Drag** the mallet and the L/R mics; their positions change the timbre as much as the material does.
- **MIDI notes** tune the body to the note and strike it at the mallet position. Velocity sets strike force.
- **Resonator mode + Input drive** turns Lattice into an effect: incoming audio pushes on the body at the mallet position, and MIDI notes retune it. Route audio into the plugin's input (in Ableton, from the track's audio-from chooser into the instrument's input/sidechain, depending on version).

| Control | What it does |
| --- | --- |
| Stiffness | Bending stiffness. Higher = more inharmonic, metallic partials (strongest on Plate, Bar, Cymbal) |
| Decay | Ring time (T60 of the low modes) |
| Brightness | Extra loss on high modes; lower = darker, woodier |
| Tension mod | Geometric nonlinearity: hard hits bend the pitch upward, like a real drumhead |
| Hardness | Mallet contact time (soft felt ↔ hard stick), or brush length |
| Mics read | Velocity (brighter) or displacement (rounder) |
| Release mute | How fast a note is choked on key release (0 = rings on) |
| Min oversampling | Internal rate floor; each note also raises its own rate automatically when needed |

## Engine notes

The engine (`Source/engine/`) is plain C++17 with no JUCE dependency, so it can be tested headless and later wrapped for Python.

- **Model.** Nodes are Active (moving mass), Anchor (pinned, Dirichlet) or Void (empty, free/Neumann). The stiffness operator is K = L + β L², where L is the masked graph Laplacian and β the bending term.
- **Integrator.** Symplectic (semi-implicit) Euler: `p ← (1−d0)p − s·Ku − d1·Lp + f`, `u ← u + p`. Damping `Lp` reuses `Lu[n] − Lu[n−1]`, so it needs no extra stencil.
- **Exact tuning.** When the shape changes, `Geometry` finds λmin(K) by inverse iteration with conjugate gradients and λmax by power iteration (capped by the Gershgorin bound). Each note sets `s = (2 sin(πf/fs))² / λmin`, which puts the fundamental exactly on pitch, and clamps `s` below the stability limit.
- **Pitch ceiling.** An explicit scheme on a 64-node grid can only reach a fundamental of about fs·√(λmin/λmax)/π. That is ~370 Hz at 48 kHz for a membrane, and lower for stiff plates. Each voice therefore oversamples itself (1×, 2× or 4×) as its note requires. The status bar shows the highest reachable pitch. This ceiling, and the CPU cost of stiff shapes, is exactly what the ML surrogate is meant to remove.
- **Real-time safety.** The audio thread does not allocate or lock. Geometry hand-off and GUI snapshots use atomics, and a NaN/overflow guard resets a voice before anything reaches the output.

`tests/engine_tests.cpp` results (single core, 48 kHz):

| Check | Result |
| --- | --- |
| String λmin vs analytic 2−2cos(π/(n+1)) | matches to 7 digits |
| Tuning, 8 cases (string, membranes, plate, bar; up to A5) | within 1.4 cents |
| Tension mod, hard hit on A2 | +193 cents pitch glide in first 200 ms |
| Stability, 5 s worst-case settings, all shapes | bounded, no NaN |
| Level at velocity 1, all shapes | −12 to −13 dBFS |
| CPU per voice | 14% (string/membranes), 41% (plate/bar at 4×), 80% (cymbal at 4×) |

Run them with:

```sh
cmake -B build-test -DPS2D_BUILD_PLUGIN=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-test && ./build-test/engine_tests
```

## Building locally

Requires CMake ≥ 3.22 and a C++17 compiler (Xcode on macOS, Visual Studio 2022 on Windows). JUCE 8.0.10 is fetched automatically.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Artefacts land in `build/Lattice_artefacts/Release/`. On Linux, `-DPS2D_BUILD_DEV_TOOLS=ON` adds `ui_snapshot`, which renders the editor to PNG headlessly.

## Roadmap

1. Python bindings to the engine to generate training data across shapes and parameters.
2. Learned reduced-order surrogate of the mesh (see the scoping doc), swapped in behind the same exciters and mics.
3. Custom-drawn meshes, collision and friction links, bow exciter, modulators.

## Licence

Lattice uses [JUCE](https://juce.com), which is dual-licensed under AGPLv3 and a commercial licence. The free JUCE Starter licence covers personal and small-revenue use; check JUCE's terms before distributing.
