#pragma once

// Factory presets. Each one starts from the parameter defaults, moves the mallet
// and mics to the shape's default layout, then applies its own values (plain units).

#include <initializer_list>
#include <utility>

namespace presets
{
struct Preset
{
    const char* name;
    std::initializer_list<std::pair<const char*, float>> values;
};

// Shape indices: 0 String, 1 Membrane, 2 Square, 3 Plate, 4 Bar, 5 Cymbal,
// 6 Twin Drums, 7 Kalimba, 8 Harp Board, 9 Gong Chain.
// Exciter: 0 Mallet, 1 Brush, 2 Bow, 3 Drone, 4 Audio only.
// LFO shape: 0 Sine, 1 Triangle, 2 Random steps, 3 Drift.
// LFO target: 0 Off, 1 Mic orbit, 2 Mallet position, 3 Pitch, 4 Tension, 5 Brightness,
//             6 Decay, 7 Exciter level, 8 Rattle.
inline const Preset factory[] = {
    { "Init: Drumhead",      {  { "gain", 4.0f },{ "shape", 2 } } },
    { "Bowed Cymbal",        {  { "gain", -6.0f },{ "shape", 5 }, { "exciter", 2 }, { "hardness", 0.55f }, { "bowSpeed", 0.45f }, { "decay", 6.0f },
                               { "brightness", 0.5f }, { "releaseMute", 0.0f }, { "reverbMix", 0.35f }, { "reverbSize", 0.8f },
                               { "lfo1Target", 1 }, { "lfo1Shape", 3 }, { "lfo1Rate", 0.15f }, { "lfo1Depth", 0.6f } } },
    { "Kalimba Box",         {  { "gain", -6.0f },{ "shape", 7 }, { "hardness", 0.75f }, { "decay", 2.5f }, { "brightness", 0.7f }, { "tension", 0.15f },
                               { "reverbMix", 0.2f }, { "reverbSize", 0.45f } } },
    { "Snare Roll",          {  { "gain", 3.0f },{ "shape", 1 }, { "rollRate", 16.0f }, { "rollJitter", 0.45f }, { "rattle", 0.85f }, { "rattleGap", 0.25f },
                               { "decay", 0.5f }, { "brightness", 0.85f }, { "hardness", 0.55f }, { "tension", 0.1f }, { "releaseMute", 0.6f },
                               { "reverbMix", 0.15f } } },
    { "Buzz Bridge Sitar",   { { "gain", -3.0f }, { "shape", 0 }, { "exciter", 0 }, { "hardness", 0.85f }, { "rattle", 0.6f }, { "rattleGap", 0.35f },
                               { "decay", 4.0f }, { "brightness", 0.8f }, { "tension", 0.2f }, { "reverbMix", 0.2f },
                               { "lfo1Target", 1 }, { "lfo1Shape", 0 }, { "lfo1Rate", 0.3f }, { "lfo1Depth", 0.4f } } },
    { "Gong Swells",         {  { "gain", 10.0f },{ "shape", 9 }, { "exciter", 3 }, { "hardness", 0.6f }, { "bowSpeed", 0.2f }, { "decay", 9.0f },
                               { "brightness", 0.7f }, { "tension", 0.5f }, { "reverbMix", 0.45f }, { "reverbSize", 0.9f },
                               { "lfo1Target", 7 }, { "lfo1Shape", 0 }, { "lfo1Rate", 0.2f }, { "lfo1Depth", 0.8f },
                               { "lfo2Target", 1 }, { "lfo2Shape", 3 }, { "lfo2Rate", 0.1f }, { "lfo2Depth", 0.7f } } },
    { "Harp Board Shimmer",  {  { "gain", 3.0f },{ "shape", 8 }, { "exciter", 0 }, { "hardness", 0.45f },  { "decay", 5.0f }, { "brightness", 0.9f },
                               { "rollRate", 5.0f }, { "rollJitter", 0.7f }, { "reverbMix", 0.4f }, { "reverbSize", 0.75f },
                               { "lfo1Target", 2 }, { "lfo1Shape", 3 }, { "lfo1Rate", 0.4f }, { "lfo1Depth", 0.35f },
                               { "lfo2Target", 1 }, { "lfo2Shape", 0 }, { "lfo2Rate", 0.25f }, { "lfo2Depth", 0.5f } } },
    { "Twin Tom Tumble",     {  { "gain", 4.0f },{ "shape", 6 }, { "rollRate", 7.0f }, { "rollJitter", 0.8f }, { "tension", 0.7f }, { "decay", 1.2f },
                               { "hardness", 0.65f }, { "reverbMix", 0.2f },
                               { "lfo1Target", 2 }, { "lfo1Shape", 2 }, { "lfo1Rate", 3.5f }, { "lfo1Depth", 0.8f } } },
    { "Bowed Bar",           {  { "gain", -4.0f },{ "shape", 4 }, { "exciter", 2 }, { "hardness", 0.6f }, { "bowSpeed", 0.45f }, { "decay", 5.0f },
                               { "brightness", 0.6f }, { "reverbMix", 0.3f }, { "reverbSize", 0.6f } } },
    { "Glitch Plate",        {  { "gain", -6.0f },{ "shape", 3 }, { "hardness", 0.9f }, { "decay", 1.5f }, { "brightness", 0.75f }, { "rollRate", 6.0f },
                               { "rollJitter", 0.2f }, { "rattle", 0.4f }, { "rattleGap", 0.4f },
                               { "lfo1Target", 3 }, { "lfo1Shape", 2 }, { "lfo1Rate", 6.0f }, { "lfo1Depth", 0.5f },
                               { "lfo2Target", 5 }, { "lfo2Shape", 2 }, { "lfo2Rate", 3.0f }, { "lfo2Depth", 0.6f } } },
    { "Drifting Drone Head", {  { "gain", 6.0f },{ "shape", 1 }, { "exciter", 3 }, { "hardness", 0.7f }, { "bowSpeed", 0.35f }, { "decay", 6.0f },
                               { "brightness", 0.6f }, { "reverbMix", 0.4f }, { "reverbSize", 0.85f },
                               { "lfo1Target", 1 }, { "lfo1Shape", 3 }, { "lfo1Rate", 0.12f }, { "lfo1Depth", 1.0f },
                               { "lfo2Target", 3 }, { "lfo2Shape", 0 }, { "lfo2Rate", 4.5f }, { "lfo2Depth", 0.12f } } },
    { "Plate Reverb (audio in)", {  { "gain", 3.0f },{ "shape", 3 }, { "playMode", 1 }, { "exciter", 4 }, { "inputGain", 3.0f }, { "decay", 4.0f },
                               { "brightness", 0.8f }, { "stiffness", 0.5f } } },
};

inline constexpr int numFactory = (int) (sizeof (factory) / sizeof (factory[0]));
} // namespace presets
