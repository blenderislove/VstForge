#pragma once
// The Grooves page's character controls: the drummer's shape (six corners dragged out for more of each), sliders
// for the axes that go two ways from "as the style plays it" (laid back .. pushed, tight .. loose, closed .. washy
// hats) and step choices (fill size).
// They only draw and report; GroovesView maps them onto beatgen::Settings.
#include <juce_gui_basics/juce_gui_basics.h>
#include "HardwareLook.h"
#include <algorithm>
#include <array>
#include <functional>

namespace groovechar
{
inline juce::Font font (float h, bool bold = false) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }

// ---------------------------------------------------------------- a two-way slider: -1 .. 1, the middle = as the style plays it
class AxisSlider : public juce::Component, public juce::SettableTooltipClient
{
public:
    float value = 0.0f;
    std::function<void (bool done)> onChange;
    AxisSlider (juce::String leftWord, juce::String rightWord, juce::Colour c, juce::String tip)
        : left (std::move (leftWord)), right (std::move (rightWord)), colour (c)
    {
        setTooltip (tip + " The middle plays it as the style is written; double-click to go back there.");
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setFont (font (11.0f));
        g.setColour (Colours::dimText);
        g.drawText (left, r.removeFromLeft (kWords), juce::Justification::right);
        g.drawText (right, r.removeFromRight (kWords), juce::Justification::left);
        const auto bar = track();
        g.setColour (Colours::outline);
        g.fillRoundedRectangle (bar, 3.0f);
        const float cx = bar.getCentreX(), px = cx + value * bar.getWidth() * 0.5f;
        g.setColour (colour.withAlpha (0.85f));
        g.fillRoundedRectangle (juce::Rectangle<float> (juce::jmin (cx, px), bar.getY(), std::abs (px - cx), bar.getHeight()), 3.0f);
        g.setColour (Colours::dimText);
        g.drawVerticalLine ((int) cx, bar.getY() - 4.0f, bar.getBottom() + 4.0f);
        g.setColour (colour);
        g.fillEllipse (px - 8.0f, bar.getCentreY() - 8.0f, 16.0f, 16.0f);
        g.setColour (Colours::lcd);
        g.fillEllipse (px - 3.0f, bar.getCentreY() - 3.0f, 6.0f, 6.0f);
    }
    void mouseDown (const juce::MouseEvent& e) override { mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto bar = track();
        float v = (e.position.x - bar.getCentreX()) / (bar.getWidth() * 0.5f);
        if (std::abs (v) < 0.06f) v = 0.0f;   // the middle catches
        value = juce::jlimit (-1.0f, 1.0f, v);
        repaint();
        if (onChange) onChange (false);
    }
    void mouseUp (const juce::MouseEvent&) override { if (onChange) onChange (true); }
    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        value = 0.0f;
        repaint();
        if (onChange) onChange (true);
    }
private:
    static constexpr float kWords = 80.0f;
    juce::String left, right;
    juce::Colour colour;
    juce::Rectangle<float> track() const
    {
        auto r = getLocalBounds().toFloat().withTrimmedLeft (kWords + 12.0f).withTrimmedRight (kWords + 12.0f);
        return r.withSizeKeepingCentre (r.getWidth(), 6.0f);
    }
};

// ---------------------------------------------------------------- a row of choices
class StepChoice : public juce::Component, public juce::SettableTooltipClient
{
public:
    int selected = 0;
    std::function<void()> onChange;
    StepChoice (juce::String labelText, juce::StringArray choices, juce::String tip) : label (std::move (labelText)), steps (std::move (choices))
    {
        setTooltip (tip);
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setFont (font (11.0f));
        g.setColour (Colours::dimText);
        g.drawText (label, r.removeFromLeft (80.0f), juce::Justification::right);
        r.removeFromLeft (12.0f);
        const float w = r.getWidth() / (float) steps.size();
        for (int i = 0; i < steps.size(); ++i)
        {
            const auto c = juce::Rectangle<float> (r.getX() + w * (float) i + 1.0f, r.getY(), w - 2.0f, r.getHeight());
            const bool on = i == selected;
            g.setColour (on ? Colours::accent.withAlpha (0.9f) : Colours::panel.brighter (0.12f));
            g.fillRoundedRectangle (c, 4.0f);
            g.setColour (on ? juce::Colours::black : Colours::text);
            g.setFont (font (11.0f, on));
            g.drawText (steps[i], c, juce::Justification::centred);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        auto r = getLocalBounds().toFloat().withTrimmedLeft (92.0f);
        if (e.position.x < r.getX()) return;
        selected = juce::jlimit (0, steps.size() - 1, (int) ((e.position.x - r.getX()) / (r.getWidth() / (float) steps.size())));
        repaint();
        if (onChange) onChange();
    }
private:
    juce::String label;
    juce::StringArray steps;
};

// ---------------------------------------------------------------- the drummer's shape: six corners 0..1
class Radar : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int kAxes = 6;
    std::array<float, kAxes> values {}, style {};   // style = the style as written (drawn dashed)
    std::array<juce::String, kAxes> names, valueText;
    std::function<void (int axis, bool done)> onChange;
    int lastMoved = -1;

    Radar() { setTooltip ("The drummer's character: drag a corner out for more of it, in for less. Dashed = the style as written."); }

    void paint (juce::Graphics& g) override
    {
        const auto c = centre();
        const float R = radius();
        g.setColour (Colours::outline);
        for (float ring : { 0.25f, 0.5f, 0.75f, 1.0f })
            g.strokePath (shape ([ring] (int) { return ring; }), juce::PathStrokeType (1.0f));
        for (int i = 0; i < kAxes; ++i) g.drawLine ({ c, at (i, 1.0f) }, 1.0f);
        juce::Path dashed;
        const float dash[] { 5.0f, 4.0f };
        juce::PathStrokeType (1.5f).createDashedStroke (dashed, shape ([this] (int i) { return style[(size_t) i]; }), dash, 2);
        g.setColour (Colours::dimText);
        g.fillPath (dashed);
        const auto mine = shape ([this] (int i) { return values[(size_t) i]; });
        g.setColour (Colours::accent2.withAlpha (0.25f));
        g.fillPath (mine);
        g.setColour (Colours::accent2);
        g.strokePath (mine, juce::PathStrokeType (2.0f));
        for (int i = 0; i < kAxes; ++i)
        {
            const auto q = at (i, values[(size_t) i]);
            const bool hot = i == lastMoved;
            g.setColour (hot ? Colours::accent : Colours::accent2);
            g.fillEllipse (q.x - 6.0f, q.y - 6.0f, 12.0f, 12.0f);
            const auto lp = at (i, 1.0f) + (at (i, 1.0f) - c) * (18.0f / R);
            g.setColour (hot ? Colours::accent : Colours::text);
            g.setFont (font (12.0f, true));
            g.drawText (names[(size_t) i], juce::Rectangle<float> (lp.x - 60.0f, lp.y - 12.0f, 120.0f, 14.0f), juce::Justification::centred);
            g.setColour (Colours::dimText);
            g.setFont (font (10.0f));
            g.drawText (valueText[(size_t) i], juce::Rectangle<float> (lp.x - 60.0f, lp.y + 1.0f, 120.0f, 12.0f), juce::Justification::centred);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        // the nearest corner (or axis) to the click
        float best = 1e9f;
        dragAxis = -1;
        for (int i = 0; i < kAxes; ++i)
        {
            const float d = at (i, values[(size_t) i]).getDistanceFrom (e.position);
            if (d < best) { best = d; dragAxis = i; }
        }
        if (best > 26.0f)
        {
            // not on a corner: the axis nearest the click direction
            const auto v = e.position - centre();
            float bestDot = -2.0f;
            for (int i = 0; i < kAxes; ++i)
            {
                const auto a = at (i, 1.0f) - centre();
                const float dt = (v.x * a.x + v.y * a.y) / (std::sqrt (v.x * v.x + v.y * v.y) * radius() + 1e-6f);
                if (dt > bestDot) { bestDot = dt; dragAxis = i; }
            }
        }
        mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragAxis < 0) return;
        const auto a = at (dragAxis, 1.0f) - centre();
        const auto v = e.position - centre();
        values[(size_t) dragAxis] = juce::jlimit (0.0f, 1.0f, (v.x * a.x + v.y * a.y) / (radius() * radius()));
        lastMoved = dragAxis;
        repaint();
        if (onChange) onChange (dragAxis, false);
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragAxis >= 0 && onChange) onChange (dragAxis, true);
        dragAxis = -1;
    }

private:
    int dragAxis = -1;
    juce::Point<float> centre() const { return getLocalBounds().toFloat().getCentre(); }
    float radius() const { return juce::jmin ((float) getWidth() * 0.5f - 60.0f, (float) getHeight() * 0.5f - 28.0f); }
    juce::Point<float> at (int i, float v) const
    {
        const float a = -juce::MathConstants<float>::halfPi + juce::MathConstants<float>::twoPi * (float) i / (float) kAxes;
        return centre() + juce::Point<float> (std::cos (a), std::sin (a)) * (radius() * v);
    }
    template <typename F> juce::Path shape (F valueOf) const
    {
        juce::Path p;
        for (int i = 0; i < kAxes; ++i)
        {
            const auto q = at (i, juce::jmax (0.02f, valueOf (i)));
            if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
        }
        p.closeSubPath();
        return p;
    }
};
} // namespace groovechar
