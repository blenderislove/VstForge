#pragma once
// The Grooves page's character controls: the groove map (Simple .. Busy across, Soft .. Loud up), sliders for the
// axes that go two ways from "as the style plays it" (straight .. swung, laid back .. pushed, tight .. loose,
// closed .. washy hats), step choices (fills), and the drummer's shape (six corners dragged out for more of each).
// They only draw and report; GroovesView maps them onto beatgen::Settings.
#include <juce_gui_basics/juce_gui_basics.h>
#include "HardwareLook.h"
#include <algorithm>
#include <array>
#include <functional>

namespace groovechar
{
inline juce::Font font (float h, bool bold = false) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }

// ---------------------------------------------------------------- the map: x 0..1 (busy), y -1..1 (loud)
class MapPad : public juce::Component, public juce::SettableTooltipClient
{
public:
    float x = 0.3f, y = 0.0f;
    struct Mark { float x, y; uint32_t seed; };
    std::vector<Mark> trail;   // earlier places (click one to go back), newest last
    std::function<void (bool done)> onMove;
    std::function<void (int)> onPickMark;

    MapPad() { setTooltip ("Drag the big dot: across = simple .. busy, up = soft .. loud. The small numbered dots are where it was before "
                           "(1 = the oldest): click one to go back to it."); }

    // what a place on the map plays like, in words
    static juce::String describe (float px, float py)
    {
        const char* busy = px < 0.25f ? "simple" : px < 0.5f ? "steady" : px < 0.75f ? "busy" : "very busy";
        const char* loud = py < -0.5f ? "soft" : py < 0.0f ? "gentle" : py < 0.5f ? "strong" : "loud";
        return juce::String (busy) + ", " + loud;
    }
    // a new place to go back to; one close to an older one replaces it (no pile of dots in one spot)
    void remember (Mark m)
    {
        trail.erase (std::remove_if (trail.begin(), trail.end(), [&] (const Mark& o) { return std::abs (o.x - m.x) + std::abs (o.y - m.y) * 0.5f < 0.06f; }),
                     trail.end());
        trail.push_back (m);
        if (trail.size() > 6) trail.erase (trail.begin());
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = pad();
        g.setColour (Colours::lcd.withAlpha (0.85f));
        g.fillRoundedRectangle (r, 8.0f);
        // a warm glow toward busy and loud
        juce::ColourGradient glow (Colours::accent.withAlpha (0.22f), r.getRight(), r.getY(), Colours::accent.withAlpha (0.0f), r.getX() + r.getWidth() * 0.3f,
                                   r.getBottom(), true);
        g.setGradientFill (glow);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (Colours::outline);
        for (int k = 1; k < 4; ++k)
        {
            g.drawVerticalLine ((int) (r.getX() + r.getWidth() * (float) k / 4.0f), r.getY() + 4.0f, r.getBottom() - 4.0f);
            g.drawHorizontalLine ((int) (r.getY() + r.getHeight() * (float) k / 4.0f), r.getX() + 4.0f, r.getRight() - 4.0f);
        }
        g.drawRoundedRectangle (r, 8.0f, 1.0f);
        auto in = r.reduced (8.0f);
        g.setColour (Colours::dimText);
        g.setFont (font (11.0f, true));
        g.drawText ("SIMPLE", in.removeFromBottom (14.0f), juce::Justification::left);
        in = r.reduced (8.0f);
        g.drawText ("BUSY", in.removeFromBottom (14.0f), juce::Justification::right);
        g.drawText ("SOFT", in.removeFromBottom (14.0f), juce::Justification::centred);
        g.drawText ("LOUD", r.reduced (8.0f).removeFromTop (14.0f), juce::Justification::centred);
        g.setFont (font (10.0f));
        g.setColour (Colours::dimText.withAlpha (0.6f));
        auto hint = r.reduced (10.0f);
        g.drawText ("half-time stomp", hint.removeFromTop (14.0f), juce::Justification::left);
        hint = r.reduced (10.0f);
        g.drawText ("everything, loud", hint.removeFromTop (14.0f), juce::Justification::right);
        hint = r.reduced (10.0f).withTrimmedBottom (16.0f);
        g.drawText ("ballad, brushes", hint.removeFromBottom (12.0f), juce::Justification::left);
        hint = r.reduced (10.0f).withTrimmedBottom (16.0f);
        g.drawText ("ghost-note funk", hint.removeFromBottom (12.0f), juce::Justification::right);
        if (hoverMark >= (int) trail.size()) hoverMark = -1;
        // where it was before: small numbered dots to click back to (the one under the mouse says so)
        for (size_t i = 0; i < trail.size(); ++i)
        {
            const auto q = toScreen (trail[i].x, trail[i].y);
            const bool hot = (int) i == hoverMark;
            g.setColour (Colours::lcd);
            g.fillEllipse (q.x - 8.0f, q.y - 8.0f, 16.0f, 16.0f);
            g.setColour (Colours::accent2.withAlpha (hot ? 1.0f : 0.6f));
            g.drawEllipse (q.x - 8.0f, q.y - 8.0f, 16.0f, 16.0f, hot ? 2.0f : 1.2f);
            g.setFont (font (10.0f, hot));
            g.drawText (juce::String ((int) i + 1), juce::Rectangle<float> (q.x - 8.0f, q.y - 8.0f, 16.0f, 16.0f), juce::Justification::centred);
        }
        const auto p = toScreen (x, y);
        g.setColour (Colours::accent2.withAlpha (0.18f));
        g.fillEllipse (p.x - 24.0f, p.y - 24.0f, 48.0f, 48.0f);
        g.setColour (Colours::accent2);
        g.fillEllipse (p.x - 10.0f, p.y - 10.0f, 20.0f, 20.0f);
        g.setColour (Colours::lcd);
        g.fillEllipse (p.x - 3.5f, p.y - 3.5f, 7.0f, 7.0f);
        // what the big dot plays like, beside it (on the side with room)
        {
            const auto words = hoverMark >= 0 ? "back to " + juce::String (hoverMark + 1) + ": " + describe (trail[(size_t) hoverMark].x, trail[(size_t) hoverMark].y)
                                              : describe (x, y);
            const auto at = hoverMark >= 0 ? toScreen (trail[(size_t) hoverMark].x, trail[(size_t) hoverMark].y) : p;
            const float w = 150.0f;
            const bool leftSide = at.x > r.getCentreX();
            juce::Rectangle<float> box (leftSide ? at.x - 28.0f - w : at.x + 28.0f, at.y - 9.0f, w, 18.0f);
            box = box.constrainedWithin (r.reduced (4.0f));
            g.setColour (Colours::lcd.withAlpha (0.85f));
            g.fillRoundedRectangle (box.withWidth (juce::jmin (w, font (11.0f, true).getStringWidthFloat (words) + 12.0f))
                                        .withX (leftSide ? box.getRight() - juce::jmin (w, font (11.0f, true).getStringWidthFloat (words) + 12.0f) : box.getX()), 4.0f);
            g.setColour (Colours::text);
            g.setFont (font (11.0f, true));
            g.drawText (words, box.reduced (6.0f, 0.0f), leftSide ? juce::Justification::centredRight : juce::Justification::centredLeft);
        }
        // how it works, under the map
        g.setColour (Colours::dimText);
        g.setFont (font (10.5f));
        g.drawFittedText ("Drag the big dot to change how the beat plays. Numbered dots: earlier places (1 = oldest), click one to go back.",
                          getLocalBounds().withTop ((int) r.getBottom() + 2).reduced (4, 0), juce::Justification::centred, 2, 0.9f);
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        int h = -1;
        for (size_t i = 0; i < trail.size(); ++i)
            if (toScreen (trail[i].x, trail[i].y).getDistanceFrom (e.position) < 10.0f) h = (int) i;
        if (h != hoverMark) { hoverMark = h; repaint(); }
    }
    void mouseExit (const juce::MouseEvent&) override { if (hoverMark >= 0) { hoverMark = -1; repaint(); } }

    void mouseDown (const juce::MouseEvent& e) override
    {
        for (size_t i = 0; i < trail.size(); ++i)
            if (toScreen (trail[i].x, trail[i].y).getDistanceFrom (e.position) < 10.0f && toScreen (x, y).getDistanceFrom (e.position) > 10.0f)
            {
                picking = true;
                if (onPickMark) onPickMark ((int) i);
                return;
            }
        picking = false;
        mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (picking) return;
        const auto r = pad();
        x = juce::jlimit (0.0f, 1.0f, (e.position.x - r.getX()) / r.getWidth());
        y = juce::jlimit (-1.0f, 1.0f, 1.0f - 2.0f * (e.position.y - r.getY()) / r.getHeight());
        repaint();
        if (onMove) onMove (false);
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (! picking && onMove) onMove (true);
        picking = false;
    }

private:
    bool picking = false;
    int hoverMark = -1;
    juce::Rectangle<float> pad() const { return getLocalBounds().toFloat().reduced (2.0f).withTrimmedBottom (28.0f); }
    juce::Point<float> toScreen (float px, float py) const
    {
        const auto r = pad().reduced (12.0f);
        return { r.getX() + r.getWidth() * px, r.getY() + r.getHeight() * (1.0f - (py + 1.0f) * 0.5f) };
    }
};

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
