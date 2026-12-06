#include "MeshCanvas.h"

#include "Theme.h"

using ps2d::Geometry;
using ps2d::NodeType;

MeshCanvas::MeshCanvas (LatticeProcessor& p) : proc (p)
{
    snapshot.assign ((size_t) Geometry::N * Geometry::N, 0.0f);
    startTimerHz (60);
}

MeshCanvas::~MeshCanvas() { stopTimer(); }

float MeshCanvas::param (const char* id) const
{
    return proc.apvts.getRawParameterValue (id)->load();
}

void MeshCanvas::resized()
{
    const auto b = getLocalBounds().toFloat().reduced (24.0f);
    const float side = juce::jmin (b.getWidth(), b.getHeight());
    area = juce::Rectangle<float> (side, side).withCentre (b.getCentre());
}

juce::Point<float> MeshCanvas::toScreen (float nx, float ny) const
{
    // Node k sits at the centre of cell k.
    const float cell = area.getWidth() / (float) Geometry::N;
    return { area.getX() + cell * (0.5f + nx * (float) (Geometry::N - 1)),
             area.getY() + cell * (0.5f + ny * (float) (Geometry::N - 1)) };
}

juce::Point<float> MeshCanvas::toNorm (juce::Point<float> s) const
{
    const float cell = area.getWidth() / (float) Geometry::N;
    return { juce::jlimit (0.0f, 1.0f, ((s.x - area.getX()) / cell - 0.5f) / (float) (Geometry::N - 1)),
             juce::jlimit (0.0f, 1.0f, ((s.y - area.getY()) / cell - 0.5f) / (float) (Geometry::N - 1)) };
}

juce::Point<float> MeshCanvas::handlePos (Handle h) const
{
    // Show handles where the engine actually acts: the nearest active node.
    const char* xs = nullptr; const char* ys = nullptr;
    switch (h)
    {
        case Handle::Exciter: xs = ParamID::exciterX; ys = ParamID::exciterY; break;
        case Handle::MicL:    xs = ParamID::micLX;    ys = ParamID::micLY;    break;
        case Handle::MicR:    xs = ParamID::micRX;    ys = ParamID::micRY;    break;
        default: return {};
    }
    float nx = param (xs), ny = param (ys);
    if (geometry != nullptr)
    {
        const int i = geometry->nearestActive (nx, ny);
        nx = (float) (i % Geometry::P - 1) / (float) (Geometry::N - 1);
        ny = (float) (i / Geometry::P - 1) / (float) (Geometry::N - 1);
    }
    return toScreen (nx, ny);
}

MeshCanvas::Handle MeshCanvas::hitHandle (juce::Point<float> pos) const
{
    for (auto h : { Handle::Exciter, Handle::MicL, Handle::MicR })
        if (handlePos (h).getDistanceFrom (pos) < 14.0f)
            return h;
    return Handle::None;
}

void MeshCanvas::setHandle (Handle h, juce::Point<float> n)
{
    const char* xs = h == Handle::Exciter ? ParamID::exciterX : h == Handle::MicL ? ParamID::micLX : ParamID::micRX;
    const char* ys = h == Handle::Exciter ? ParamID::exciterY : h == Handle::MicL ? ParamID::micLY : ParamID::micRY;
    if (auto* px = proc.apvts.getParameter (xs)) px->setValueNotifyingHost (n.x);
    if (auto* py = proc.apvts.getParameter (ys)) py->setValueNotifyingHost (n.y);
}

void MeshCanvas::mouseMove (const juce::MouseEvent& e)
{
    const auto h = hitHandle (e.position);
    if (h != hover) { hover = h; repaint(); }
    setMouseCursor (h != Handle::None ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::CrosshairCursor);
}

void MeshCanvas::mouseDown (const juce::MouseEvent& e)
{
    dragging = hitHandle (e.position);
    if (dragging != Handle::None)
    {
        const char* xs = dragging == Handle::Exciter ? ParamID::exciterX : dragging == Handle::MicL ? ParamID::micLX : ParamID::micRX;
        const char* ys = dragging == Handle::Exciter ? ParamID::exciterY : dragging == Handle::MicL ? ParamID::micLY : ParamID::micRY;
        proc.apvts.getParameter (xs)->beginChangeGesture();
        proc.apvts.getParameter (ys)->beginChangeGesture();
        return;
    }
    if (area.contains (e.position))
    {
        const auto n = toNorm (e.position);
        // Strike harder toward the centre of a click-drag? Keep it simple: shift = soft.
        proc.strikeAt (n.x, n.y, e.mods.isShiftDown() ? 0.35f : 0.85f);
        ripples.push_back ({ e.position, 0.0f });
    }
}

void MeshCanvas::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging != Handle::None)
        setHandle (dragging, toNorm (e.position));
}

void MeshCanvas::mouseUp (const juce::MouseEvent&)
{
    if (dragging != Handle::None)
    {
        const char* xs = dragging == Handle::Exciter ? ParamID::exciterX : dragging == Handle::MicL ? ParamID::micLX : ParamID::micRX;
        const char* ys = dragging == Handle::Exciter ? ParamID::exciterY : dragging == Handle::MicL ? ParamID::micLY : ParamID::micRY;
        proc.apvts.getParameter (xs)->endChangeGesture();
        proc.apvts.getParameter (ys)->endChangeGesture();
    }
    dragging = Handle::None;
}

void MeshCanvas::timerCallback()
{
    geometry = proc.getDisplayGeometry();
    proc.getEngine().readSnapshot (snapshot);
    for (auto& r : ripples) r.age += 1.0f / 60.0f;
    ripples.erase (std::remove_if (ripples.begin(), ripples.end(), [] (const Ripple& r) { return r.age > 0.6f; }), ripples.end());
    rebuildImage();
    repaint();
}

void MeshCanvas::rebuildImage()
{
    if (geometry == nullptr)
        return;
    // Auto-gain so small and large vibrations both read clearly: track the
    // peak with fast attack and slow release.
    float peak = 0.0f;
    for (float v : snapshot) peak = juce::jmax (peak, std::abs (v));
    visPeak = juce::jmax (peak, visPeak * 0.97f, 1.0e-9f);
    const float gain = 1.6f / visPeak;

    juce::Image::BitmapData bd (field, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < Geometry::N; ++y)
        for (int x = 0; x < Geometry::N; ++x)
        {
            const auto t = geometry->type[(size_t) Geometry::idx (x, y)];
            juce::Colour c;
            if (t == NodeType::Void)        c = juce::Colours::transparentBlack;
            else if (t == NodeType::Anchor) c = Theme::anchor;
            else
            {
                const float v = std::tanh (gain * snapshot[(size_t) (y * Geometry::N + x)]);
                c = v >= 0.0f ? Theme::bodyRest.interpolatedWith (Theme::displacementUp, v)
                              : Theme::bodyRest.interpolatedWith (Theme::displacementDown, -v);
            }
            bd.setPixelColour (x, y, c);
        }
}

void MeshCanvas::paint (juce::Graphics& g)
{
    g.fillAll (Theme::canvasBg);

    // Faint lattice grid behind the body
    g.setColour (Theme::grid);
    const float cell = area.getWidth() / (float) Geometry::N;
    for (int k = 0; k <= Geometry::N; k += 8)
    {
        const float o = (float) k * cell;
        g.drawLine (area.getX() + o, area.getY(), area.getX() + o, area.getBottom(), 0.6f);
        g.drawLine (area.getX(), area.getY() + o, area.getRight(), area.getY() + o, 0.6f);
    }

    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
    g.drawImage (field, area, juce::RectanglePlacement::stretchToFit);

    // Strike ripples
    for (const auto& r : ripples)
    {
        const float rad = 6.0f + r.age * 90.0f;
        g.setColour (Theme::accent.withAlpha (juce::jmax (0.0f, 0.7f - r.age)));
        g.drawEllipse (r.pos.x - rad, r.pos.y - rad, 2.0f * rad, 2.0f * rad, 1.5f);
    }

    // Mallet
    {
        const auto p = handlePos (Handle::Exciter);
        const bool hi = hover == Handle::Exciter || dragging == Handle::Exciter;
        g.setColour (Theme::malletStick);
        g.drawLine (p.x - 34.0f, p.y + 2.0f, p.x - 7.0f, p.y, 3.0f);
        g.setColour (hi ? Theme::accent : Theme::malletHead);
        g.fillEllipse (p.x - 8.0f, p.y - 8.0f, 16.0f, 16.0f);
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.drawEllipse (p.x - 8.0f, p.y - 8.0f, 16.0f, 16.0f, 1.0f);
    }
    // Mics
    for (auto h : { Handle::MicL, Handle::MicR })
    {
        const auto p = handlePos (h);
        const bool hi = hover == h || dragging == h;
        g.setColour (hi ? Theme::accent : Theme::mic);
        g.fillRoundedRectangle (p.x - 9.0f, p.y - 9.0f, 18.0f, 18.0f, 4.0f);
        g.setColour (juce::Colours::black);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (h == Handle::MicL ? "L" : "R", juce::Rectangle<float> (p.x - 9.0f, p.y - 9.0f, 18.0f, 18.0f),
                    juce::Justification::centred);
    }

    g.setColour (Theme::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("Click the body to strike (shift = soft). Drag the mallet and mics.",
                getLocalBounds().removeFromBottom (22).reduced (10, 0), juce::Justification::centredLeft);
}
