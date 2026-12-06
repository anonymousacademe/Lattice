#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Lattice design tokens. Source of truth: the FigCraft design (design/lattice-ui-design-spec.md).
// Neutral charcoal surfaces with a cyan selection accent (after Modus), warm and cool kept for
// the vibrating body (positive and negative displacement).
namespace Theme
{
    // Surfaces
    inline const juce::Colour windowBg       { 0xff121212 };
    inline const juce::Colour panelBg        { 0xff1b1b1b };
    inline const juce::Colour panelRaised    { 0xff262626 };
    inline const juce::Colour panelEdge      { 0xff333333 };
    inline const juce::Colour canvasBg       { 0xff0e0e0f };
    inline const juce::Colour grid           { 0xff1e222a };

    // Controls
    inline const juce::Colour accent         { 0xff3fa7b8 };   // selection outline, knob arc
    inline const juce::Colour accentFill     { 0xff1f4f58 };   // selected tile / pill fill
    inline const juce::Colour knobBody       { 0xff141414 };
    inline const juce::Colour arcTrack       { 0xff333333 };
    inline const juce::Colour warm           { 0xffffb35c };   // pointer tick, positive displacement
    inline const juce::Colour cool           { 0xff5cc8ff };   // negative displacement

    // Text
    inline const juce::Colour text           { 0xffe6e6e8 };
    inline const juce::Colour textDim        { 0xff8c8c8f };

    // The vibrating body and its tools (MeshCanvas)
    inline const juce::Colour bodyRest         { 0xff303744 };
    inline const juce::Colour displacementUp   { warm };
    inline const juce::Colour displacementDown { cool };
    inline const juce::Colour anchor         { 0xff0b0d11 };
    inline const juce::Colour malletHead     { 0xfff2efe6 };
    inline const juce::Colour malletStick    { 0xffc08a50 };
    inline const juce::Colour mic            { 0xffb8c4d6 };
    inline const juce::Colour tileOn         { accentFill };

    // Metrics
    constexpr int topBarH = 48, sidePanelW = 300, keyboardH = 78, pad = 14, gap = 10;
    constexpr int sectionH = 18, pillH = 28, tileH = 30, comboH = 40;
}
