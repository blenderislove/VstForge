#pragma once
// The mixer page: one channel per group bus (Kick, Snare, Toms, Hats, Cymbals, Perc). Each pad goes to one bus
// (the "Bus" knob of its channel strip); a bus has its own EQ, compressor, room send, pan and level, then the glue
// compressor and master follow. Same signal flow as a drummer's desk: close mics -> group -> mix bus.
// Each bus can also take a plugin (VST3: an outboard compressor, tape, a TONE3000 capture ...), after its own EQ and
// compressor, like an insert on a desk.

#include "PluginProcessor.h"
#include "HardwareLook.h"

class MixerView : public juce::Component
{
public:
    explicit MixerView (PercForgeProcessor& p) : proc (p)
    {
        for (int b = 0; b < perc::kNumBuses; ++b)
            for (int k = 0; k < PercForgeProcessor::kNumBusSpecs; ++k)
            {
                const auto& spec = PercForgeProcessor::kBusSpecs[k];
                auto& c = cells[(size_t) b][(size_t) k];
                const bool fader = juce::String (spec.id) == "level";   // the bus level is a fader, like a desk
                c.slider.setSliderStyle (fader ? juce::Slider::LinearVertical : juce::Slider::RotaryHorizontalVerticalDrag);
                c.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 14);
                if (fader)
                {
                    c.slider.setColour (juce::Slider::trackColourId, busColour (b).withAlpha (0.8f));
                    c.slider.setColour (juce::Slider::backgroundColourId, Colours::lcd);
                    c.slider.setColour (juce::Slider::thumbColourId, Colours::text);
                    c.slider.setSkewFactorFromMidPoint (0.0);
                }
                c.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
                c.slider.setColour (juce::Slider::rotarySliderFillColourId, colourFor (k));
                if (juce::String (spec.unit).isNotEmpty() && juce::String (spec.unit) != ":1")
                    c.slider.setTextValueSuffix (" " + juce::String (spec.unit));
                c.label.setText (spec.name, juce::dontSendNotification);
                c.label.setJustificationType (juce::Justification::centred);
                c.label.setFont (juce::FontOptions (10.5f));
                c.label.setColour (juce::Label::textColourId, Colours::dimText);
                addAndMakeVisible (c.slider);
                addAndMakeVisible (c.label);
                c.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
                    proc.apvts, PercForgeProcessor::busParamId (b, spec.id), c.slider);
                proc.resetOnDoubleClick (c.slider, PercForgeProcessor::busParamId (b, spec.id));
            }
        for (int b = 0; b < perc::kNumBuses; ++b)
        {
            auto& r = resetButtons[(size_t) b];
            r.getProperties().set ("noLed", true);
            r.setTooltip (juce::String ("Everything on the ") + perc::busName (b) + " bus back to flat (no EQ, no compression, centre)");
            r.onClick = [this, b] { proc.resetBus (b); };
            addAndMakeVisible (r);
        }
        for (int b = 0; b < perc::kNumBuses; ++b)
        {
            auto& pb = plugButtons[(size_t) b];
            pb.getProperties().set ("noLed", true);
            pb.onClick = [this, b] { showPluginMenu (b); };
            addAndMakeVisible (pb);
        }
        updatePluginButtons();
        // how hard each bus, and the whole kit, is played (harder / softer takes, not just louder)
        auto setupHarder = [this] (Cell& c, const juce::String& id, const juce::String& name, juce::Colour col, const juce::String& tip)
        {
            c.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            c.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 14);
            c.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            c.slider.setColour (juce::Slider::rotarySliderFillColourId, col);
            c.slider.setTextValueSuffix (" %");
            c.slider.setNumDecimalPlacesToDisplay (0);
            c.slider.setTooltip (tip);
            c.label.setText (name, juce::dontSendNotification);
            c.label.setJustificationType (juce::Justification::centred);
            c.label.setFont (juce::FontOptions (10.5f));
            c.label.setColour (juce::Label::textColourId, Colours::dimText);
            addAndMakeVisible (c.slider);
            addAndMakeVisible (c.label);
            c.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, c.slider);
            proc.resetOnDoubleClick (c.slider, id);
        };
        for (int b = 0; b < perc::kNumBuses; ++b)
            setupHarder (harderCells[(size_t) b], PercForgeProcessor::busParamId (b, "harder"), "Harder", busColour (b),
                         juce::String ("Every hit on the ") + perc::busName (b) + " bus harder (+) or softer (-): harder takes, not just louder");
        setupHarder (harderAll, "harder", "Play harder", Colours::text,
                     "The whole kit harder (+) or softer (-). Automate it in your DAW for a crescendo");
        setupHarder (buzzCell, "snareBuzz", "Snare buzz", busColour (1),
                     "The snare wires buzz along when the kick and toms are hit, as on a real kit (0 = off)");
        buzzCell.slider.setTextValueSuffix ("");
        buzzCell.slider.setNumDecimalPlacesToDisplay (2);
        setupHarder (spotsCell, "cymbalSpots", "Cymbal spots", busColour (4),
                     "Every cymbal stroke lands on a slightly different spot, and a struck cymbal wobbles on its stand: "
                     "small changes in tone beyond the recording (0 = off)");
        spotsCell.slider.setTextValueSuffix ("");
        spotsCell.slider.setNumDecimalPlacesToDisplay (2);
        setupHarder (punchCell, "kickPunch", "Kick punch", busColour (0),
                     "A deep thump and a beater click under every kick, so it cuts through loud guitars (0 = off)");
        punchCell.slider.setTextValueSuffix ("");
        punchCell.slider.setNumDecimalPlacesToDisplay (2);
        setupHarder (monoCell, "monoBass", "Mono bass", busColour (2),
                     "Keeps the kick's and toms' low end in the middle below this frequency (about 100-150 Hz), "
                     "so the bottom stays solid in mono and on any system (0 = off)");
        monoCell.slider.setTextValueSuffix (" Hz");
        monoCell.slider.setNumDecimalPlacesToDisplay (0);
        // separate outputs: each bus, and the room, can go to its own output (to mix the drums in the host)
        for (int k = 0; k < perc::Engine::kNumOuts; ++k)
        {
            auto& ob = outButtons[(size_t) k];
            ob.setClickingTogglesState (true);
            ob.setToggleState (proc.getOwnOutput (k), juce::dontSendNotification);
            ob.setColour (juce::TextButton::buttonOnColourId, k < perc::kNumBuses ? busColour (k) : Colours::motion);
            ob.onClick = [this, k] { proc.setOwnOutput (k, outButtons[(size_t) k].getToggleState()); updateOutButtons(); };
            addAndMakeVisible (ob);
        }
        updateOutButtons();
        presetButton.getProperties().set ("noLed", true);
        presetButton.setTooltip ("Reset the whole mixer, or start from a mix (all six busses and Glue)");
        presetButton.onClick = [this]
        {
            showPresetMenu (presetButton, presets::mixer(), [this] (int i)
            {
                for (int b = 0; b < perc::kNumBuses; ++b) proc.resetBus (b);
                proc.applySection (presets::mixer(), i);
            });
        };
        addAndMakeVisible (presetButton);
    }

    // meters and the list of pads on each bus
    void tick()
    {
        bool changed = false;
        for (int b = 0; b < perc::kNumBuses; ++b)
        {
            const float gr = proc.getBusReduction (b);
            if (std::abs (gr - shownGr[(size_t) b]) > 0.05f) { shownGr[(size_t) b] = gr; changed = true; }
        }
        const int busField = perc::fieldIndex ("bus");
        std::array<juce::String, perc::kNumBuses> lists;
        for (int pad = 0; pad < perc::kNumPads; ++pad)
        {
            const int b = juce::jlimit (0, perc::kNumBuses - 1,
                                        (int) proc.apvts.getRawParameterValue (PercForgeProcessor::paramId (pad, busField))->load());
            auto& l = lists[(size_t) b];
            l << (l.isEmpty() ? "" : ", ") << proc.getPadName (pad).upToFirstOccurrenceOf (" (", false, false);
        }
        if (lists != padLists) { padLists = lists; changed = true; }
        updatePluginButtons();
        updateOutButtons();
        if (changed) repaint();
    }

    void paint (juce::Graphics& g) override
    {
        for (int b = 0; b < perc::kNumBuses; ++b)
        {
            const auto r = columns[(size_t) b];
            g.setColour (Colours::bg.withAlpha (0.55f));
            g.fillRoundedRectangle (r.toFloat(), 6.0f);
            g.setColour (Colours::outline);
            g.drawRoundedRectangle (r.toFloat(), 6.0f, 1.0f);
            g.setColour (busColour (b));
            g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
            g.drawFittedText (juce::String (perc::busName (b)).toUpperCase(), r.getX() + 6, r.getY() + 3, r.getWidth() - 60, 18,
                              juce::Justification::centredLeft, 1, 0.7f);   // the Reset button sits on the right
            g.setColour (Colours::dimText);
            g.setFont (juce::FontOptions (9.5f));
            g.drawFittedText (padLists[(size_t) b].isEmpty() ? juce::String ("no pads") : padLists[(size_t) b],
                              r.getX() + 4, r.getY() + 22, r.getWidth() - 8, 36, juce::Justification::centredTop, 3, 0.9f);

            // section captions
            g.setColour (Colours::text.withAlpha (0.7f));
            g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
            for (auto [y, t] : { std::pair<int, const char*> { eqY, "EQ" }, { compY, "COMPRESSOR" }, { outY, "SEND + OUT" } })
            {
                g.drawText (t, r.getX(), y, r.getWidth(), 12, juce::Justification::centred);
                g.setColour (Colours::outline);
                g.drawHorizontalLine (y - 3, (float) r.getX() + 8.0f, (float) r.getRight() - 8.0f);
                g.setColour (Colours::text.withAlpha (0.7f));
            }

            // gain reduction meter at the bottom
            auto m = juce::Rectangle<int> (r.getX() + 8, r.getBottom() - 20, r.getWidth() - 16, 8);
            g.setColour (Colours::lcd);
            g.fillRoundedRectangle (m.toFloat(), 3.0f);
            const float w = (float) m.getWidth() * juce::jlimit (0.0f, 1.0f, shownGr[(size_t) b] / 20.0f);
            g.setColour (Colours::blood);
            g.fillRoundedRectangle (m.toFloat().removeFromRight (w), 3.0f);
            g.setColour (Colours::dimText);
            g.setFont (juce::FontOptions (9.0f));
            g.drawText ("GR " + juce::String (shownGr[(size_t) b], 1) + " dB", m.translated (0, -12).withHeight (11), juce::Justification::centred);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (4);
        {
            auto row = area.removeFromTop (26);
            presetButton.setBounds (row.removeFromLeft (170).reduced (0, 2));
            outButtons[(size_t) perc::kNumBuses].setBounds (row.removeFromRight (190).reduced (0, 2));   // the room
            // the five kit-wide sliders get a row of their own
            row = area.removeFromTop (26);
            const int each = (row.getWidth() + 10) / 5;
            auto place = [&] (Cell& c, int labelW, int boxW)
            {
                auto cb = row.removeFromLeft (each).withTrimmedRight (10);
                c.label.setBounds (cb.removeFromLeft (labelW));
                c.slider.setSliderStyle (juce::Slider::LinearHorizontal);
                c.slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, boxW, 18);
                c.slider.setBounds (cb);
            };
            place (harderAll, 66, 46);
            place (buzzCell, 64, 38);
            place (spotsCell, 74, 38);
            place (punchCell, 62, 38);
            place (monoCell, 62, 52);
        }
        area.removeFromTop (4);
        const int colW = area.getWidth() / perc::kNumBuses;
        // knob layout per column: EQ 2x2, compressor 3+2, then room / pan / level
        const int top = area.getY() + 88;   // under the pad list and the plugin button
        const int bottom = area.getBottom() - 36;
        const int knobH = juce::jlimit (52, 80, (bottom - top - 3 * 22 - 160) / 5);
        const int step = knobH + 6;   // room between a value and the next label
        eqY = top;
        compY = eqY + 16 + 2 * step + 4;
        outY = compY + 16 + 2 * step + 4;
        for (int b = 0; b < perc::kNumBuses; ++b)
        {
            auto col = area.removeFromLeft (colW).reduced (3, 0);
            columns[(size_t) b] = col;
            resetButtons[(size_t) b].setBounds (col.getRight() - 50, col.getY() + 3, 46, 16);
            plugButtons[(size_t) b].setBounds (col.getX() + 6, col.getY() + 60, col.getWidth() - 12 - 58, 22);
            outButtons[(size_t) b].setBounds (col.getRight() - 6 - 54, col.getY() + 60, 54, 22);
            auto inner = col.reduced (4, 0);
            auto place = [&] (int k, int x, int y, int w, int h)
            {
                auto& c = cells[(size_t) b][(size_t) k];
                auto cell = juce::Rectangle<int> (inner.getX() + x, y, w, h);
                c.label.setBounds (cell.removeFromTop (12));
                c.slider.setBounds (cell);
            };
            const int half = inner.getWidth() / 2, third = inner.getWidth() / 3;
            const int h = knobH;
            // EQ: Low, High / Mid, Mid Freq
            place (0, 0, eqY + 16, half, h);            place (3, half, eqY + 16, half, h);
            place (2, 0, eqY + 16 + step, half, h);     place (1, half, eqY + 16 + step, half, h);
            // compressor: Threshold, Ratio, Makeup / Attack, Release
            place (4, 0, compY + 16, third, h);         place (5, third, compY + 16, third, h);   place (8, 2 * third, compY + 16, third, h);
            place (6, 0, compY + 16 + step, half, h);   place (7, half, compY + 16 + step, half, h);
            // out: Room, Pan, Harder, then the level fader down to the meter
            place (11, 0, outY + 16, third, h);         place (10, third, outY + 16, third, h);
            {
                auto& c = harderCells[(size_t) b];
                auto cell = juce::Rectangle<int> (inner.getX() + 2 * third, outY + 16, third, h);
                c.label.setBounds (cell.removeFromTop (12));
                c.slider.setBounds (cell);
            }
            const int faderTop = outY + 16 + step;
            place (9, inner.getWidth() / 4, faderTop, inner.getWidth() / 2, juce::jmax (60, bottom - 8 - faderTop));
        }
    }

    static juce::Colour busColour (int b)
    {
        const juce::Colour c[perc::kNumBuses] { Colours::body, Colours::character, Colours::tone, Colours::noise, Colours::output, Colours::motion };
        return c[juce::jlimit (0, perc::kNumBuses - 1, b)];
    }

private:
    void updatePluginButtons()
    {
        for (int b = 0; b < perc::kNumBuses; ++b)
        {
            auto& pb = plugButtons[(size_t) b];
            juce::String text = "+ Plug-in", tip = "Put a plugin on this bus (a compressor, tape, a TONE3000 capture ...): "
                                                     "it comes after the bus's EQ and compressor";
            if (proc.hasBusPlugin (b))
            {
                const bool on = proc.isBusPluginOn (b);
                text = proc.getBusPluginName (b) + (on ? "" : " (off)");
                tip = "Click: open it, turn it off, swap or remove it";
                const int lat = proc.getBusPluginLatency (b);
                if (on && lat > 0)
                    tip << ". It delays the sound by " << lat << " samples; the other busses wait for it, so the kit stays together";
            }
            if (pb.getButtonText() != text) pb.setButtonText (text);
            if (pb.getTooltip() != tip) pb.setTooltip (tip);
            pb.setColour (juce::TextButton::textColourOffId, proc.hasBusPlugin (b) && proc.isBusPluginOn (b) ? busColour (b) : Colours::dimText);
        }
    }

    void updateOutButtons()
    {
        for (int k = 0; k < perc::Engine::kNumOuts; ++k)
        {
            auto& ob = outButtons[(size_t) k];
            const bool own = proc.getOwnOutput (k);
            if (ob.getToggleState() != own) ob.setToggleState (own, juce::dontSendNotification);
            const juce::String n = PercForgeProcessor::outputNumber (k) > 0 ? juce::String (PercForgeProcessor::outputNumber (k)) : "";
            const juce::String what = k < perc::kNumBuses ? juce::String ("the ") + perc::busName (k) + " bus" : juce::String ("the room (Space)");
            juce::String text = own ? "Out " + n : "Main";
            if (k == perc::kNumBuses) text = own ? "Room: own output " + n : "Room: main output";
            juce::String tip = own ? what + " plays on PercForge's output " + n + " (stereo), not on the main one"
                                   : "Click: send " + what + " to its own output " + n + ", to mix it on its own track in the host";
            if (own && ! proc.isOwnOutputLive (k))
            {
                text << " (off)";
                tip << ". The host isn't using that output yet, so it still plays on the main one: in REAPER, open the plugin's "
                       "output pins and route output " << n << " to its own track";
            }
            if (ob.getButtonText() != text) ob.setButtonText (text);
            if (ob.getTooltip() != tip) ob.setTooltip (tip);
        }
    }

    void loadPlugin (int b, const juce::File& f)
    {
        const auto err = proc.loadBusPlugin (b, f);
        if (err.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Couldn't load the plugin", err);
        else
            proc.showBusPluginWindow (b);   // most need a choice first (TONE3000: which capture)
        updatePluginButtons();
    }

    void showPluginMenu (int b)
    {
        juce::PopupMenu m;
        if (! proc.canHostPlugins())
        {
            m.addItem (1, "Plugins on the busses work in the VST3 PercForge (this is the LV2)", false);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&plugButtons[(size_t) b]));
            return;
        }
        found = proc.findBusPlugins();
        juce::PopupMenu list;
        for (int i = 0; i < found.size(); ++i)
            list.addItem (100 + i, found[i].getFileNameWithoutExtension());
        if (found.isEmpty())
            list.addItem (2, "No VST3 plugins found in the usual folders", false);
        list.addSeparator();
        list.addItem (99, "Other file...");
        if (proc.hasBusPlugin (b))
        {
            m.addItem (10, "Open " + proc.getBusPluginName (b));
            m.addItem (11, proc.isBusPluginOn (b) ? "Turn it off (bypass)" : "Turn it on");
            m.addSubMenu ("Replace with", list);
            m.addSeparator();
            m.addItem (12, "Remove");
        }
        else
            m = list;
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&plugButtons[(size_t) b]),
                         [this, b] (int id)
        {
            if (id == 10) proc.showBusPluginWindow (b);
            else if (id == 11) proc.setBusPluginOn (b, ! proc.isBusPluginOn (b));
            else if (id == 12) proc.unloadBusPlugin (b);
            else if (id >= 100 && id - 100 < found.size()) loadPlugin (b, found[id - 100]);
            else if (id == 99)
            {
                chooser = std::make_unique<juce::FileChooser> ("Choose a VST3 plugin", juce::File(), "*.vst3");
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                          | juce::FileBrowserComponent::canSelectDirectories,   // a .vst3 is a folder on Linux and macOS
                                      [this, b] (const juce::FileChooser& fc)
                                      {
                                          if (fc.getResult() != juce::File()) loadPlugin (b, fc.getResult());
                                      });
            }
            updatePluginButtons();
        });
    }

    static juce::Colour colourFor (int k)
    {
        if (k < 4) return Colours::tone;          // EQ
        if (k < 9) return Colours::character;     // compressor
        if (k == 11) return Colours::motion;      // room
        return Colours::output;                   // pan, level
    }

    struct Cell
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    PercForgeProcessor& proc;
    juce::TextButton presetButton { "Mixer presets" };
    std::array<juce::TextButton, perc::kNumBuses> resetButtons { juce::TextButton ("Reset"), juce::TextButton ("Reset"), juce::TextButton ("Reset"),
                                                                 juce::TextButton ("Reset"), juce::TextButton ("Reset"), juce::TextButton ("Reset") };
    std::array<std::array<Cell, PercForgeProcessor::kNumBusSpecs>, perc::kNumBuses> cells;
    std::array<juce::TextButton, perc::kNumBuses> plugButtons;
    std::array<juce::TextButton, perc::Engine::kNumOuts> outButtons;
    std::array<Cell, perc::kNumBuses> harderCells;   // "Harder" per bus
    Cell harderAll;                                  // "Play harder": the whole kit
    Cell buzzCell;                                   // "Snare buzz"
    Cell spotsCell;                                  // "Cymbal spots"
    Cell punchCell;                                  // "Kick punch"
    Cell monoCell;                                   // "Mono bass"
    juce::Array<juce::File> found;   // the plugin list of the open menu
    std::unique_ptr<juce::FileChooser> chooser;
    std::array<juce::Rectangle<int>, perc::kNumBuses> columns;
    std::array<float, perc::kNumBuses> shownGr {};
    std::array<juce::String, perc::kNumBuses> padLists;
    int eqY = 0, compY = 0, outY = 0;
};
