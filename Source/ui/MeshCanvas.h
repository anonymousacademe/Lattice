#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "../PluginProcessor.h"

// Top-down 2D view of the lattice. Colour = out-of-plane displacement.
// Drag the mallet and the two mics; click anywhere on the body to strike it.
class MeshCanvas : public juce::Component,
                   private juce::Timer
{
public:
    explicit MeshCanvas (LatticeProcessor& p);
    ~MeshCanvas() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    enum class Handle { None, Exciter, MicL, MicR };

    void timerCallback() override;
    void rebuildImage();
    juce::Point<float> toScreen (float nx, float ny) const;
    juce::Point<float> toNorm (juce::Point<float> screen) const;
    juce::Point<float> handlePos (Handle h) const;
    juce::Point<float> snapped (float nx, float ny) const;   // nearest active node, on screen
    Handle hitHandle (juce::Point<float> pos) const;
    void setHandle (Handle h, juce::Point<float> norm);
    float param (const char* id) const;

    LatticeProcessor& proc;
    juce::Image field { juce::Image::ARGB, ps2d::Geometry::N, ps2d::Geometry::N, true };
    std::vector<float> snapshot;
    std::shared_ptr<const ps2d::Geometry> geometry;
    juce::Rectangle<float> area;
    Handle dragging = Handle::None, hover = Handle::None;
    struct Ripple { juce::Point<float> pos; float age = 0.0f; };
    std::vector<Ripple> ripples;
    float visPeak = 1.0e-9f;
};
