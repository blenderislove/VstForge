#pragma once
// The Drum page: everything you shape a real (or generated) drum with, on one page, and a picture of what it does.
// The picture renders one hit of the selected pad offline (perc::HitPreview) at the chosen velocity:
//   grey   = the hit as recorded
//   teal   = after Attack / Hold / Decay, the cuts, Punch / Sustain and EQ (what the compressor hears)
//   orange = after the compressor;  red from the top = gain reduction;  dashed line = compressor threshold
// "Attack" view shows the first 120 ms (where Punch and the compressor's attack act), "Whole hit" the full ring.

#include "PluginProcessor.h"
#include "HardwareLook.h"

class DrumView : public juce::Component
{
public:
    explicit DrumView (PercForgeProcessor& p) : proc (p)
    {
        auto add = [this] (int section, const char* id, const char* label)
        {
            auto c = std::make_unique<Ctl>();
            c->field = perc::fieldIndex (id);
            c->section = section;
            c->label.setText (label, juce::dontSendNotification);
            c->label.setJustificationType (juce::Justification::centred);
            c->label.setFont (juce::FontOptions (11.0f));
            c->label.setColour (juce::Label::textColourId, Colours::dimText);
            c->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            c->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 72, 15);
            c->slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            c->slider.setColour (juce::Slider::rotarySliderFillColourId, sectionColour (section));
            const juce::String sid (id);
            const juce::String unit (perc::kSpecs[c->field].unit);
            // plain words where a value means "off"
            c->textFn = [sid, unit] (double v)
            {
                if (sid == "sampleLength" && v >= 9990.0) return juce::String ("Whole");
                if (sid == "lowCut" && v <= 20.5)         return juce::String ("Off");
                if (sid == "highCut" && v >= 19990.0)     return juce::String ("Off");
                if (sid == "bus")                         return juce::String (perc::busName ((int) std::lround (v)));
                if (sid == "compRatio" && v <= 1.001)     return juce::String ("Off");
                if (sid.startsWith ("mic") && v <= -39.9) return juce::String ("Off");
                const auto num = std::abs (v) >= 100.0 ? juce::String (juce::roundToInt (v)) : juce::String (v, 2);
                return unit.isEmpty() ? num : num + " " + (unit == ":1" ? juce::String (":1") : unit);
            };
            addAndMakeVisible (c->slider);
            addAndMakeVisible (c->label);
            ctls.push_back (std::move (c));
        };
        // SHAPE: how the hit starts and ends
        add (0, "sampleTune", "Tune");     add (0, "sampleStart", "Start");   add (0, "attack", "Attack");
        add (0, "sampleHold", "Hold");     add (0, "sampleLength", "Decay");  add (0, "punch", "Punch");
        add (0, "sustain", "Sustain");
        // MICS (Full packs)
        add (4, "micClose", "Close");      add (4, "micOH", "Overheads");     add (4, "micRoom", "Room Mic");
        add (4, "width", "Width");
        // TONE
        add (1, "lowCut", "Low Cut");      add (1, "eqLow", "Low");           add (1, "eqMid", "Mid");
        add (1, "eqMidFreq", "Mid Freq");  add (1, "eqHigh", "High");         add (1, "highCut", "High Cut");
        // COMPRESSOR
        add (2, "compThresh", "Threshold"); add (2, "compRatio", "Ratio");    add (2, "compAttack", "Attack");
        add (2, "compRelease", "Release"); add (2, "compMakeup", "Makeup");
        // OUT
        add (3, "level", "Volume");        add (3, "pan", "Pan");             add (3, "space", "Room");
        add (3, "velSens", "Velocity");    add (3, "bus", "Bus");

        playButton.getProperties().set ("noLed", true);
        playButton.onClick = [this] { proc.auditionPad (pad, (float) velSlider.getValue() / 127.0f); };
        addAndMakeVisible (playButton);
        for (auto* b : { &attackView, &wholeView })
        {
            b->setRadioGroupId (77);
            b->setClickingTogglesState (true);
            b->onClick = [this] { dirty = true; repaint(); };
            addAndMakeVisible (b);
        }
        wholeView.setToggleState (true, juce::dontSendNotification);
        attackView.setTooltip ("The first 120 ms: Punch, the compressor's attack");
        wholeView.setTooltip ("The whole hit: Hold, Decay, Sustain, the compressor's release");
        velSlider.setSliderStyle (juce::Slider::LinearHorizontal);
        velSlider.setRange (1.0, 127.0, 1.0);
        velSlider.setValue (100.0, juce::dontSendNotification);
        velSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 20);
        velSlider.setColour (juce::Slider::trackColourId, Colours::accent2);
        velSlider.onValueChange = [this] { dirty = true; };
        addAndMakeVisible (velSlider);
        for (int sec = 0; sec < 5; ++sec)
        {
            auto& b = presetButtons[(size_t) sec];
            b.getProperties().set ("noLed", true);
            b.setTooltip ("Reset this section of the selected drum, or start from a preset");
            b.onClick = [this, sec]
            {
                showPresetMenu (presetButtons[(size_t) sec], presets::drumSection (sec),
                                [this, sec] (int i) { proc.applySection (presets::drumSection (sec), i, pad); dirty = true; });
            };
            addAndMakeVisible (b);
        }
        setPad (0);
    }

    void setPad (int newPad)
    {
        pad = newPad;
        for (auto& c : ctls)
        {
            c->attachment.reset();
            c->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
                proc.apvts, PercForgeProcessor::paramId (pad, c->field), c->slider);
            c->slider.textFromValueFunction = c->textFn;   // after the attachment, which installs its own
            c->slider.updateText();
            proc.resetOnDoubleClick (c->slider, PercForgeProcessor::paramId (pad, c->field));
        }
        dirty = true;
    }

    // called by the editor's timer: re-renders the picture when something changed (at most ~12 times a second)
    void tick()
    {
        if (! isVisible())
            return;
        const auto prm = proc.getPadParams (pad);
        auto set = proc.getSampleSet (pad);
        const auto key = paramsKey (prm) + (juce::int64) (juce::pointer_sized_int) set.get() + (juce::int64) velSlider.getValue() * 7919;
        if (key != lastKey) { lastKey = key; dirty = true; }
        const auto now = juce::Time::getMillisecondCounter();
        if (! dirty || now - lastRender < 80)
            return;
        dirty = false;
        lastRender = now;
        params = prm;
        const float vel = (float) velSlider.getValue() / 127.0f;
        const auto* smp = pickHit (set.get(), vel);
        hasSample = smp != nullptr;
        hasMics = smp != nullptr && smp->multiMic;
        for (auto& c : ctls) if (c->section == 4) { c->slider.setAlpha (hasMics ? 1.0f : 0.4f); c->label.setAlpha (hasMics ? 1.0f : 0.4f); }
        heldSet = set;   // keeps the hit alive while drawing
        preview.render (prm, smp, vel, 48000.0, wholeView.getToggleState() ? 6000.0f : 120.0f);
        // draw the level as a meter would show it: peaks held, falling at most 0.6 dB per ms
        const float fall = 0.6f * perc::HitPreview::kStepMs * (wholeView.getToggleState() ? 1.0f : 4.0f);
        for (auto* v : { &preview.raw, &preview.shaped, &preview.out })
            for (size_t i = 1; i < v->size(); ++i)
                (*v)[i] = std::max ((*v)[i], (*v)[i - 1] - fall);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        drawHit (g, graphRect);
        for (int s = 0; s < 5; ++s)
        {
            const auto r = sectionRects[(size_t) s];
            g.setColour (Colours::bg.withAlpha (0.55f));
            g.fillRoundedRectangle (r.toFloat(), 6.0f);
            g.setColour (Colours::outline);
            g.drawRoundedRectangle (r.toFloat(), 6.0f, 1.0f);
            g.setColour (sectionColour (s));
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            static const char* titles[5] { "SHAPE: how the hit starts and ends", "TONE: cuts and EQ",
                                           "COMPRESSOR", "OUT", hasMics ? "MICS" : "MICS (Full packs)" };
            g.drawText (titles[s], r.getX() + 8, r.getY() + 3, r.getWidth() - 16, 14, juce::Justification::centredLeft);
        }
        drawEq (g, eqRect);
        drawTransfer (g, transferRect);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (4);
        auto top = r.removeFromTop (28);
        playButton.setBounds (top.removeFromLeft (70).reduced (0, 2));
        top.removeFromLeft (10);
        velSlider.setBounds (top.removeFromLeft (220));
        top.removeFromLeft (10);
        wholeView.setBounds (top.removeFromRight (90).reduced (0, 2));
        top.removeFromRight (4);
        attackView.setBounds (top.removeFromRight (90).reduced (0, 2));
        r.removeFromTop (4);
        graphRect = r.removeFromTop (juce::jmax (180, (int) ((float) r.getHeight() * 0.36f)));
        r.removeFromTop (8);

        const int rowH = (r.getHeight() - 3 * 8) / 3;
        const int knobW = juce::jlimit (50, 90, (r.getWidth() - 36) / 10);
        auto placeRow = [&] (juce::Rectangle<int> box, int section)
        {
            auto inner = box.reduced (6);
            inner.removeFromTop (16);
            for (auto& c : ctls)
                if (c->section == section)
                {
                    auto cell = inner.removeFromLeft (knobW);
                    c->label.setBounds (cell.removeFromTop (14));
                    c->slider.setBounds (cell);
                }
        };
        auto row = r.removeFromTop (rowH);
        sectionRects[0] = row.removeFromLeft (7 * knobW + 12);
        placeRow (sectionRects[0], 0);
        row.removeFromLeft (8);
        sectionRects[4] = row;
        {
            auto inner = row.reduced (6);
            inner.removeFromTop (16);
            const int w = inner.getWidth() / 3;
            for (auto& c : ctls)
                if (c->section == 4)
                {
                    auto cell = inner.removeFromLeft (w);
                    c->label.setBounds (cell.removeFromTop (14));
                    c->slider.setBounds (cell);
                }
        }
        r.removeFromTop (8);
        row = r.removeFromTop (rowH);
        sectionRects[1] = row.removeFromLeft (6 * knobW + 12);
        placeRow (sectionRects[1], 1);
        row.removeFromLeft (8);
        eqRect = row.reduced (0, 4);
        r.removeFromTop (8);
        row = r.removeFromTop (rowH);
        sectionRects[2] = row.removeFromLeft (5 * knobW + 12);
        placeRow (sectionRects[2], 2);
        row.removeFromLeft (8);
        transferRect = row.removeFromLeft (juce::jmin (row.getHeight() + 20, row.getWidth() / 3)).reduced (0, 4);
        row.removeFromLeft (8);
        sectionRects[3] = row;
        {
            auto inner = row.reduced (6);
            inner.removeFromTop (16);
            const int w = inner.getWidth() / 5;
            for (auto& c : ctls)
                if (c->section == 3)
                {
                    auto cell = inner.removeFromLeft (w);
                    c->label.setBounds (cell.removeFromTop (14));
                    c->slider.setBounds (cell);
                }
        }
        for (int sec = 0; sec < 5; ++sec)
        {
            const auto box = sectionRects[(size_t) sec];
            presetButtons[(size_t) sec].setBounds (box.getRight() - 84, box.getY() + 2, 78, 17);
        }
        dirty = true;
    }

private:
    struct Ctl
    {
        int field = 0, section = 0;
        std::function<juce::String (double)> textFn;
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    static juce::Colour sectionColour (int s)
    {
        const juce::Colour c[5] { Colours::accent2, Colours::tone, Colours::character, Colours::output, Colours::motion };
        return c[juce::jlimit (0, 4, s)];
    }

    static juce::int64 paramsKey (const perc::PadParams& p)
    {
        double h = 0.0;
        for (int f = 0; f < perc::kNumSpecs; ++f)
            h = h * 1.000003 + perc::getField (p, f) * (f + 1);
        return (juce::int64) (h * 1000.0);
    }

    // the hit recorded closest to this velocity (always the same one, so the picture doesn't flicker)
    static const perc::Sample* pickHit (const perc::SampleSet* set, float vel)
    {
        if (set == nullptr) return nullptr;
        const perc::Sample* best = nullptr;
        float bestD = 1e9f;
        for (const auto& b : set->buckets)
            for (const auto& s : b)
            {
                const float d = s->recVel > 0.0f ? std::abs (s->recVel - vel * 127.0f) : 1000.0f;
                if (best == nullptr || d < bestD) { best = s.get(); bestD = d; }
            }
        if (best != nullptr && best->recVel <= 0.0f)   // plain samples: the bucket for this velocity
        {
            const auto& b = set->buckets[(size_t) perc::bucketForVelocity (vel)];
            if (! b.empty()) best = b.front().get();
        }
        return best;
    }

    void drawHit (juce::Graphics& g, juce::Rectangle<int> area)
    {
        g.setColour (Colours::lcd.withAlpha (0.9f));
        g.fillRoundedRectangle (area.toFloat(), 6.0f);
        g.setColour (Colours::outline);
        g.drawRoundedRectangle (area.toFloat(), 6.0f, 1.0f);
        auto r = area.reduced (10).toFloat();
        r.removeFromTop (18);      // legend
        r.removeFromLeft (28);     // dB scale
        r.removeFromBottom (14);   // time scale
        const auto& raw = preview.raw;
        if (raw.empty()) return;

        float hitPeak = -120.0f;
        for (float x : raw) hitPeak = std::max (hitPeak, x);
        const float topDb = 6.0f, botDb = std::min (-60.0f, std::floor ((hitPeak - 66.0f) / 12.0f) * 12.0f);   // quiet hits keep their tail
        const float ms = (float) raw.size() * perc::HitPreview::kStepMs;
        // time span: until the loudest of the three has fallen 60 dB below its peak (Attack view: fixed 120 ms)
        float span = ms;
        if (wholeView.getToggleState())
        {
            float peak = -120.0f;
            for (auto* v : { &preview.raw, &preview.out }) for (float x : *v) peak = std::max (peak, x);
            size_t last = 0;
            for (auto* v : { &preview.raw, &preview.out })
                for (size_t i = 0; i < v->size(); ++i) if ((*v)[i] > peak - 60.0f) last = std::max (last, i);
            span = juce::jlimit (60.0f, ms, (float) (last + 1) * perc::HitPreview::kStepMs * 1.08f);
        }
        auto xOf = [&] (float t) { return r.getX() + r.getWidth() * t / span; };
        auto yOf = [&] (float db) { return r.getY() + r.getHeight() * (topDb - juce::jlimit (botDb, topDb, db)) / (topDb - botDb); };

        // grid
        g.setFont (juce::FontOptions (9.5f));
        for (float db = 0.0f; db > botDb; db -= 12.0f)
        {
            g.setColour (Colours::outline.withAlpha (0.6f));
            g.drawHorizontalLine ((int) yOf (db), r.getX(), r.getRight());
            g.setColour (Colours::dimText);
            g.drawText (juce::String ((int) db), (int) r.getX() - 30, (int) yOf (db) - 6, 26, 12, juce::Justification::centredRight);
        }
        const float tick = span > 3000 ? 1000 : span > 1200 ? 500 : span > 400 ? 100 : span > 150 ? 50 : 10;
        for (float t = 0; t <= span; t += tick)
        {
            g.setColour (Colours::outline.withAlpha (0.4f));
            g.drawVerticalLine ((int) xOf (t), r.getY(), r.getBottom());
            g.setColour (Colours::dimText);
            g.drawText (t >= 1000 ? juce::String (t / 1000.0f, 1) + " s" : juce::String ((int) t) + " ms",
                        (int) xOf (t) - 30, (int) r.getBottom() + 1, 60, 12, juce::Justification::centred);
        }

        auto curve = [&] (const std::vector<float>& v, bool fill)
        {
            juce::Path p;
            const int cols = (int) r.getWidth();
            p.startNewSubPath (r.getX(), yOf (botDb));
            for (int x = 0; x <= cols; ++x)
            {
                // peak over the points under this pixel column
                const float t0 = span * (float) x / (float) cols, t1 = span * (float) (x + 1) / (float) cols;
                const size_t i0 = (size_t) (t0 / perc::HitPreview::kStepMs);
                const size_t i1 = std::max (i0 + 1, (size_t) (t1 / perc::HitPreview::kStepMs));
                float pk = -120.0f;
                for (size_t i = i0; i < i1 && i < v.size(); ++i) pk = std::max (pk, v[i]);
                p.lineTo (r.getX() + (float) x, yOf (pk));
            }
            if (fill)
            {
                p.lineTo (r.getRight(), yOf (botDb));
                p.closeSubPath();
            }
            return p;
        };
        g.setColour (Colours::dimText.withAlpha (0.35f));
        g.fillPath (curve (preview.raw, true));
        g.setColour (Colours::accent2.withAlpha (0.9f));
        g.strokePath (curve (preview.shaped, false), juce::PathStrokeType (1.4f));
        g.setColour (Colours::accent);
        g.strokePath (curve (preview.out, false), juce::PathStrokeType (1.8f));

        // gain reduction from the top (0..24 dB over a quarter of the height)
        float maxGr = 0.0f;
        if (params.compRatio > 1.001f)
        {
            juce::Path p;
            const int cols = (int) r.getWidth();
            p.startNewSubPath (r.getX(), r.getY());
            for (int x = 0; x <= cols; ++x)
            {
                const size_t i = (size_t) (span * (float) x / (float) cols / perc::HitPreview::kStepMs);
                const float grv = i < preview.gr.size() ? preview.gr[i] : 0.0f;
                maxGr = std::max (maxGr, grv);
                p.lineTo (r.getX() + (float) x, r.getY() + r.getHeight() * 0.25f * juce::jlimit (0.0f, 1.0f, grv / 24.0f));
            }
            p.lineTo (r.getRight(), r.getY());
            p.closeSubPath();
            g.setColour (Colours::blood.withAlpha (0.55f));
            g.fillPath (p);
            // threshold
            const float ty = yOf (params.compThresh);
            const float dashes[] { 5.0f, 4.0f };
            juce::Path tl;
            tl.startNewSubPath (r.getX(), ty);
            tl.lineTo (r.getRight(), ty);
            juce::Path dashed;
            juce::PathStrokeType (1.0f).createDashedStroke (dashed, tl, dashes, 2);
            g.setColour (Colours::blood);
            g.fillPath (dashed);
            g.setFont (juce::FontOptions (10.0f));
            g.drawText ("threshold", (int) r.getRight() - 70, (int) ty - 13, 68, 12, juce::Justification::centredRight);
        }

        // Attack / Hold / Decay markers (the envelope the pad puts on the hit)
        const float atk = params.attack, hold = params.sampleLength < 9990.0f ? params.sampleHold : 0.0f;
        auto marker = [&] (float t, const juce::String& text, juce::Colour c)
        {
            if (t <= 0.0f || t > span) return;
            g.setColour (c.withAlpha (0.8f));
            g.drawVerticalLine ((int) xOf (t), r.getY(), r.getBottom());
            g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
            g.drawText (text, (int) xOf (t) + 3, (int) r.getBottom() - 26, 90, 12, juce::Justification::centredLeft);
        };
        marker (atk, "attack " + juce::String ((int) atk) + " ms", Colours::accent2);
        if (params.sampleLength < 9990.0f)
        {
            marker (atk + hold, hold > 0 ? "hold ends" : "decay starts", Colours::output);
            marker (atk + hold + params.sampleLength, "decay -60 dB", Colours::output.withAlpha (0.7f));
        }

        // legend + numbers
        auto leg = area.reduced (12).removeFromTop (14).toFloat();
        leg.removeFromLeft (30);
        g.setFont (juce::FontOptions (10.5f));
        auto item = [&] (juce::Colour c, const juce::String& t)
        {
            g.setColour (c);
            g.fillRect (leg.removeFromLeft (10).reduced (0, 3));
            leg.removeFromLeft (4);
            g.setColour (Colours::text);
            const float w = (float) juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), t) + 14.0f;
            g.drawText (t, leg.removeFromLeft (w), juce::Justification::centredLeft);
        };
        item (Colours::dimText.withAlpha (0.6f), "as recorded");
        item (Colours::accent2, "shaped (what the compressor hears)");
        item (Colours::accent, "out");
        if (params.compRatio > 1.001f)
            item (Colours::blood, "gain reduction, max " + juce::String (maxGr, 1) + " dB");
        if (! hasSample)
            item (Colours::dimText, "(generated sound)");
    }

    void drawEq (juce::Graphics& g, juce::Rectangle<int> area)
    {
        g.setColour (Colours::lcd.withAlpha (0.9f));
        g.fillRoundedRectangle (area.toFloat(), 6.0f);
        g.setColour (Colours::outline);
        g.drawRoundedRectangle (area.toFloat(), 6.0f, 1.0f);
        auto r = area.reduced (8).toFloat();
        g.setFont (juce::FontOptions (9.5f));
        g.setColour (Colours::dimText);
        g.drawText ("EQ  +-18 dB", r.removeFromTop (12), juce::Justification::centredLeft);
        auto xOf = [&] (double f) { return r.getX() + r.getWidth() * (float) (std::log (f / 20.0) / std::log (1000.0)); };
        for (double f : { 100.0, 1000.0, 10000.0 })
        {
            g.setColour (Colours::outline.withAlpha (0.6f));
            g.drawVerticalLine ((int) xOf (f), r.getY(), r.getBottom());
            g.setColour (Colours::dimText);
            g.drawText (f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f), (int) xOf (f) + 2, (int) r.getBottom() - 11, 30, 10,
                        juce::Justification::centredLeft);
        }
        const float mid = r.getCentreY();
        g.setColour (Colours::outline);
        g.drawHorizontalLine ((int) mid, r.getX(), r.getRight());
        juce::Path p;
        for (int x = 0; x <= (int) r.getWidth(); ++x)
        {
            const double f = 20.0 * std::pow (1000.0, (double) x / r.getWidth());
            const float db = perc::HitPreview::eqResponseDb (params, f, 48000.0);
            const float y = mid - juce::jlimit (-18.0f, 18.0f, db) / 18.0f * r.getHeight() * 0.5f;
            if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y);
        }
        g.setColour (Colours::tone);
        g.strokePath (p, juce::PathStrokeType (1.8f));
    }

    void drawTransfer (juce::Graphics& g, juce::Rectangle<int> area)
    {
        g.setColour (Colours::lcd.withAlpha (0.9f));
        g.fillRoundedRectangle (area.toFloat(), 6.0f);
        g.setColour (Colours::outline);
        g.drawRoundedRectangle (area.toFloat(), 6.0f, 1.0f);
        auto r = area.reduced (8).toFloat();
        g.setFont (juce::FontOptions (9.5f));
        g.setColour (Colours::dimText);
        g.drawText ("in -> out", r.removeFromTop (12), juce::Justification::centredLeft);
        r = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()), juce::jmin (r.getWidth(), r.getHeight()));
        const float lo = -60.0f;
        auto px = [&] (float db) { return r.getX() + r.getWidth() * (db - lo) / -lo; };
        auto py = [&] (float db) { return r.getBottom() - r.getHeight() * (juce::jlimit (lo, 0.0f, db) - lo) / -lo; };
        g.setColour (Colours::outline);
        g.drawLine (px (lo), py (lo), px (0), py (0), 1.0f);
        const float thr = params.compThresh, ratio = std::max (1.0f, params.compRatio), knee = 6.0f, slope = 1.0f - 1.0f / ratio;
        juce::Path p;
        for (int i = 0; i <= 120; ++i)
        {
            const float in = lo + -lo * (float) i / 120.0f;
            const float over = in - thr;
            float gr = 0.0f;
            if (over >= knee * 0.5f)       gr = slope * over;
            else if (over > -knee * 0.5f)  gr = slope * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee);
            const float outDb = in - gr + params.compMakeup;
            if (i == 0) p.startNewSubPath (px (in), py (outDb)); else p.lineTo (px (in), py (outDb));
        }
        g.setColour (Colours::character);
        g.strokePath (p, juce::PathStrokeType (1.8f));
        // where this hit's peak lands
        float peak = -120.0f;
        for (float x : preview.shaped) peak = std::max (peak, x);
        if (peak > lo)
        {
            g.setColour (Colours::accent);
            const float over = peak - thr;
            float gr = 0.0f;
            if (over >= knee * 0.5f)       gr = slope * over;
            else if (over > -knee * 0.5f)  gr = slope * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee);
            g.fillEllipse (px (peak) - 3.5f, py (peak - gr + params.compMakeup) - 3.5f, 7.0f, 7.0f);
        }
    }

    PercForgeProcessor& proc;
    std::vector<std::unique_ptr<Ctl>> ctls;
    std::array<juce::TextButton, 5> presetButtons { juce::TextButton ("Presets"), juce::TextButton ("Presets"), juce::TextButton ("Presets"),
                                                    juce::TextButton ("Presets"), juce::TextButton ("Presets") };
    juce::TextButton playButton { "Play" }, attackView { "Attack" }, wholeView { "Whole hit" };
    juce::Slider velSlider;
    juce::Rectangle<int> graphRect, eqRect, transferRect;
    std::array<juce::Rectangle<int>, 5> sectionRects;
    bool hasMics = false;
    int pad = 0;
    bool dirty = true, hasSample = false;
    juce::int64 lastKey = 0;
    juce::uint32 lastRender = 0;
    perc::PadParams params;
    perc::HitPreview preview;
    std::shared_ptr<perc::SampleSet> heldSet;
};
