# Lattice

A playable 2D physical-modelling instrument (VST3 / AU / Standalone). A 64 × 64 lattice of point masses joined by springs vibrates out of the plane; you strike it, roll on it, bow it, drive it, rattle it or feed it audio, and two virtual mics pick up the sound.

The engine is plain physics, no samples. It is also the training-data generator for the next step: a physics-informed ML surrogate that replaces the expensive mass-spring core.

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

Start with the **preset pager** in the top bar (click the name for the list, or use the arrows). Each preset is a starting point: change the body, the exciter or the modulation and listen to what happens.

| Preset | What it shows |
| --- | --- |
| Init: Drumhead | A plain square drum |
| Bowed Cymbal | Stick-slip bow on a free-rim cymbal, mics drifting |
| Kalimba Box | Seven tuned tines on a shared soundboard |
| Snare Roll | Held-key mallet roll with snare-wire rattle |
| Buzz Bridge Sitar | Plucked string buzzing against a bridge |
| Gong Swells | Driven gong chain, swelling level and drifting mics |
| Harp Board Shimmer | Rolled strikes across strings coupled to a soundboard |
| Twin Tom Tumble | Two drums a fifth apart, random strike positions |
| Bowed Bar | A bowed metal bar |
| Glitch Plate | Random pitch and brightness steps on a rattling plate |
| Drifting Drone Head | Driven membrane, mics wandering, light vibrato |
| Plate Reverb (audio in) | Effect mode: your audio drives a plate |

- **Body tiles** (two rows above the instrument) pick a scene: String, Membrane, Square, Plate, Bar, Cymbal, and the coupled scenes Twin Drums, Kalimba, Harp Board and Gong Chain. Picking one by hand also moves the exciter and mics to good spots for it.
- **Exciter pills** (top of the left panel): Mallet (one strike, or a roll), Brush, **Bow** and **Drone** (both sustain while the key is held), and Audio in.
- **Click the canvas** to strike at that spot (shift-click = soft). **Drag** the exciter and the L/R mics; their positions change the timbre as much as the material does. When an LFO moves them, a small ring shows where they are right now.
- **MIDI notes** tune the body to the note. Velocity sets strike force or bow pressure.
- **Resonator mode + Input drive** turns Lattice into an effect: incoming audio pushes on the body at the exciter position, and MIDI notes retune it.

Every control is on screen as a knob (double-click resets it); the layout follows the FigCraft design in [`design/`](design/):

| Where | Controls |
| --- | --- |
| Left panel, Exciter | Type pills; Hardness (mallet hardness, brush length, bow pressure or drone level); Bow speed (or drone detune + air); Roll rate and Jitter (re-strikes while a key is held); Input drive, Resonator note and Mode (audio input) |
| Left panel, Body | Stiffness (bending: metallic, inharmonic), Decay, Brightness, Tension mod (hard hits bend the pitch), Release mute, Transpose; Rattle and Gap (a one-sided stop under the body: snare wires, sitar bridge) |
| Right panel, Modulation | LFO 1 / LFO 2 tabs: Target, Shape, Rate, Depth (sine, triangle, random steps, smooth drift aimed at mic orbit, exciter position, pitch, tension, brightness, decay, exciter level or rattle) |
| Right panel, Output | Gain, Reverb mix and size, Mics read (velocity = brighter, displacement = rounder), Oversampling, Polyphony, Bend range |

## CPU

Each scene only computes the part of the grid it occupies, and the engine keeps a fixed budget: if a new note would go over it, the oldest note fades out over 10 ms. Strings and bars are cheap; Cymbal, Kalimba and Harp Board are the heaviest. The Windows build uses clang with AVX2, so it needs a CPU from 2013 or later (Intel Haswell, AMD Ryzen or newer).

## Engine notes

The engine (`Source/engine/`) is plain C++17 with no JUCE dependency, so it can be tested headless and later wrapped for Python.

- **Model.** Nodes are Active (moving mass), Anchor (pinned, Dirichlet) or Void (empty, free/Neumann). The stiffness operator is K = L + β L², where L is the masked graph Laplacian and β the bending term.
- **Integrator.** Symplectic (semi-implicit) Euler: `p ← (1−d0)p − s·Ku − d1·Lp + f`, `u ← u + p`. Damping `Lp` reuses `Lu[n] − Lu[n−1]`, so it needs no extra stencil.
- **Exact tuning.** When the shape changes, `Geometry` finds λmin(K) by inverse iteration with conjugate gradients and λmax by power iteration (capped by the Gershgorin bound). Each note sets `s = (2 sin(πf/fs))² / λmin`, which puts the fundamental exactly on pitch, and clamps `s` below the stability limit.
- **Pitch ceiling.** An explicit scheme on a 64-node grid can only reach a fundamental of about fs·√(λmin/λmax)/π. That is ~370 Hz at 48 kHz for a membrane, and lower for stiff plates. Each voice therefore oversamples itself (1×, 2× or 4×) as its note requires. The status bar shows the highest reachable pitch. This ceiling, and the CPU cost of stiff shapes, is exactly what the ML surrogate is meant to remove.
- **Real-time safety.** The audio thread does not allocate or lock. Geometry hand-off and GUI snapshots use atomics, and a NaN/overflow guard resets a voice before anything reaches the output.

`tests/engine_tests.cpp` checks the string eigenvalue against the analytic value, tuning on 8 cases (within 1.4 cents), the tension-mod pitch glide, stability of every scene under worst-case settings, level balance, that held notes always decay, that bow and drone sustain on every scene, the bowed string's pitch, rattle, rolls, and every LFO target and shape.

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
3. Custom-drawn meshes, more coupling types, MIDI-mappable modulation, user presets.

## Licence

Lattice uses [JUCE](https://juce.com), which is dual-licensed under AGPLv3 and a commercial licence. The free JUCE Starter licence covers personal and small-revenue use; check JUCE's terms before distributing.
