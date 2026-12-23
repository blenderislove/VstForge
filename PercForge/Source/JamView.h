#pragma once
// The Grooves page's Jam tab: switch Listen on and play; the drummer joins on the 1 (JamSession.h does the work,
// in the processor). Here: what it hears, its options, "Keep this" / "Something else", and the grooves you kept,
// to open in the beat generator or add to the song.
#include "PluginProcessor.h"
#include "HardwareLook.h"

class JamView : public juce::Component, private juce::Timer
{
public:
    std::function<void (const jam::Kept&)> onOpen, onAddToSong;

    JamView (PercForgeProcessor& p, juce::PropertiesFile& s) : proc (p), settings (s)
    {
        auto& ses = proc.jam;
        listenButton.setClickingTogglesState (true);
        listenButton.setTooltip ("Listen to what comes in on PercForge's Trigger input (your guitar) and play along. "
                                 "Play a couple of bars: the drummer works out the tempo and the time signature and comes in on the 1. "
                                 "Stop playing and it stops; start again and it comes back");
        listenButton.setToggleState (ses.listening.load(), juce::dontSendNotification);
        listenButton.onClick = [this] { proc.jam.setListening (listenButton.getToggleState(), proc.groovePlayer); refresh(); };
        addAndMakeVisible (listenButton);

        ses.kickOnAccents = settings.getBoolValue ("jamKick", true);
        ses.followBusy = settings.getBoolValue ("jamBusy", true);
        ses.live = settings.getBoolValue ("jamLive", true);
        ses.earlyMs = settings.getDoubleValue ("jamEarly", 12.0);
        loadLiked();
        auto toggle = [this] (juce::ToggleButton& b, bool on, const char* tip, std::function<void (bool)> set)
        {
            b.setToggleState (on, juce::dontSendNotification);
            b.setColour (juce::ToggleButton::textColourId, Colours::text);
            b.setTooltip (tip);
            b.onClick = [this, &b, set] { set (b.getToggleState()); saveOptions(); };
            addAndMakeVisible (b);
        };
        toggle (kickButton, ses.kickOnAccents, "The kick drum plays where you accent (strong strums, chugs), always with the 1",
                [this] (bool on) { proc.jam.kickOnAccents = on; });
        toggle (busyButton, ses.followBusy, "Play more notes and the drums get busier (more variation, ghost notes); play less and they calm down",
                [this] (bool on) { proc.jam.followBusy = on; });
        toggle (liveButton, ses.live, "Played like a person (fills rush a little, the weaker hand softer on fast runs); off = exactly as written",
                [this] (bool on) { proc.jam.live = on; });

        early.setRange (0.0, 80.0, 1.0);
        early.setValue (ses.earlyMs, juce::dontSendNotification);
        early.setTextValueSuffix (" ms");
        early.setSliderStyle (juce::Slider::LinearHorizontal);
        early.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 20);
        early.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        early.setTooltip ("How much earlier than it hears you the drummer plays, to make up for your audio interface's delay "
                          "(in and out). Drums sound late: move it right. They rush: move it left");
        early.onValueChange = [this] { proc.jam.earlyMs = early.getValue(); saveOptions(); };
        addAndMakeVisible (early);

        keepButton.setTooltip ("I like this one: keep it (see Kept grooves), and play this style the next time you play in this time signature");
        keepButton.onClick = [this] { keepThis(); };
        otherButton.setTooltip ("Another style for what you play, and a new variation, from the next 1");
        otherButton.onClick = [this] { proc.jam.somethingElse (proc.groovePlayer); refresh(); };
        openButton.setTooltip ("Open the kept groove in the beat generator, to shape it (the drummer, the grid) and drag it into your song");
        openButton.onClick = [this] { if (auto* k = selected()) if (onOpen) onOpen (*k); };
        addButton.setTooltip ("Add the kept groove to the song in the beat generator (after the selected section)");
        addButton.onClick = [this] { if (auto* k = selected()) if (onAddToSong) onAddToSong (*k); };
        removeButton.setTooltip ("Forget this kept groove");
        removeButton.onClick = [this]
        {
            const int i = keptBox.getSelectedItemIndex();
            if (! juce::isPositiveAndBelow (i, (int) kept.size())) return;
            kept.erase (kept.begin() + i);
            saveKept();
            fillKept (juce::jmin (i, (int) kept.size() - 1));
        };
        for (auto* b : { &keepButton, &otherButton, &openButton, &addButton, &removeButton })
        {
            b->getProperties().set ("noLed", true);
            addAndMakeVisible (b);
        }
        keptBox.setTextWhenNothingSelected ("Nothing kept yet: press Keep this while it plays");
        addAndMakeVisible (keptBox);
        loadKept();
        fillKept ((int) kept.size() - 1);
        refresh();
        startTimerHz (10);
    }

    void setGeneratorStyle (int id) { proc.jam.generatorStyle = id; }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Colours::lcd.withAlpha (0.55f));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (Colours::outline);
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        // what it hears / does, big
        g.setColour (Colours::lcd.withAlpha (0.9f));
        g.fillRoundedRectangle (statusRect.toFloat(), 5.0f);
        auto s = statusRect.reduced (10, 4);
        g.setColour (stateColour());
        g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
        g.drawText (headline, s.removeFromTop (s.getHeight() / 2), juce::Justification::centredLeft, true);
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (detail, s, juce::Justification::centredLeft, true);
        // what comes in: a level meter (-60 .. 0 dB) and the notes heard lately
        {
            auto m = meterRect.toFloat();
            g.setColour (Colours::lcd);
            g.fillRoundedRectangle (m, 3.0f);
            const float db = proc.jam.listening.load() ? proc.jam.inputDb : -100.0f;
            const float x = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
            g.setColour (db > -3.0f ? Colours::blood : db > -60.0f ? Colours::accent2 : Colours::outline);
            g.fillRoundedRectangle (m.withWidth (juce::jmax (2.0f, m.getWidth() * x)), 3.0f);
            g.setColour (Colours::dimText);
            g.setFont (juce::FontOptions (10.0f));
            g.drawText ("IN", meterRect.translated (0, -12).withHeight (12), juce::Justification::centredLeft, false);
        }
        // where it is: 1 listen, 2 hear a steady beat, 3 come in on the 1, 4 play along (paused = back to 2)
        {
            using S = jam::Session::Shown;
            const auto sh = proc.jam.shown;
            const bool heardBeat = proc.jam.heard.heard;
            const int at = sh == S::off ? 0 : sh == S::playing ? 4 : sh == S::comingIn ? 3 : heardBeat ? 2 : 1;
            const char* steps[] { "1  Listen", "2  Hear a steady beat", "3  Come in on your 1", "4  Play along" };
            auto row = stepsRect;
            const int w = row.getWidth() / 4;
            for (int i = 0; i < 4; ++i)
            {
                auto b = row.removeFromLeft (w).reduced (2, 0).toFloat();
                const bool done = i + 1 < at, now = i + 1 == at;
                g.setColour (now ? Colours::accent2.withAlpha (0.9f) : done ? Colours::accent2.withAlpha (0.35f) : Colours::lcd.withAlpha (0.6f));
                g.fillRoundedRectangle (b, 4.0f);
                g.setColour (now ? Colours::lcd : done ? Colours::text : Colours::dimText);
                g.setFont (juce::FontOptions (12.0f, now ? juce::Font::bold : juce::Font::plain));
                g.drawText (steps[i], b, juce::Justification::centred, true);
            }
            if (sh == S::paused)
            {
                g.setColour (Colours::accent);
                g.setFont (juce::FontOptions (11.0f));
                g.drawText ("paused: play again and it comes back in", stepsRect.translated (0, 15).withHeight (12), juce::Justification::centredRight, false);
            }
        }
        g.setColour (Colours::dimText);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText ("Drums early by", earlyLabel, juce::Justification::centredRight, false);
        g.drawText ("KEPT", keptLabel, juce::Justification::centredLeft, false);
        g.drawFittedText ("Your guitar goes into PercForge's input: in REAPER, a send from the guitar track to the PercForge track "
                          "(Route button > Add new send, channels 1/2), the guitar track armed with monitoring on. While listening, the "
                          "Trigger lanes are off. "
                          "Works with any steady playing: 4/4, shuffles, 3/4, 6/8, 5/4, 7/8, 9/8.",
                          helpRect, juce::Justification::topLeft, 2);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 8);
        auto top = r.removeFromTop (50);
        listenButton.setBounds (top.removeFromLeft (150).reduced (0, 4));
        top.removeFromLeft (10);
        meterRect = top.removeFromRight (120).withSizeKeepingCentre (110, 10).translated (0, 6);
        top.removeFromRight (8);
        statusRect = top;
        r.removeFromTop (6);
        stepsRect = r.removeFromTop (22);
        r.removeFromTop (6);
        auto opts = r.removeFromTop (26);
        kickButton.setBounds (opts.removeFromLeft (170));
        busyButton.setBounds (opts.removeFromLeft (220));
        liveButton.setBounds (opts.removeFromLeft (120));
        earlyLabel = opts.removeFromLeft (100);
        opts.removeFromLeft (6);
        early.setBounds (opts.removeFromLeft (juce::jmin (260, opts.getWidth())));
        r.removeFromTop (8);
        auto act = r.removeFromTop (28);
        keepButton.setBounds (act.removeFromLeft (110).reduced (0, 1));
        act.removeFromLeft (8);
        otherButton.setBounds (act.removeFromLeft (130).reduced (0, 1));
        act.removeFromLeft (18);
        keptLabel = act.removeFromLeft (38);
        removeButton.setBounds (act.removeFromRight (80).reduced (0, 1));
        act.removeFromRight (6);
        addButton.setBounds (act.removeFromRight (110).reduced (0, 1));
        act.removeFromRight (6);
        openButton.setBounds (act.removeFromRight (190).reduced (0, 1));
        act.removeFromRight (8);
        keptBox.setBounds (act.reduced (0, 1));
        r.removeFromTop (8);
        helpRect = r;
    }

private:
    void timerCallback() override { refresh(); }

    juce::Colour stateColour() const
    {
        using S = jam::Session::Shown;
        switch (proc.jam.shown)
        {
            case S::playing:  return Colours::accent2;
            case S::comingIn: return Colours::body;
            case S::paused:   return Colours::accent;
            case S::off:
            case S::listening:
            default:          return Colours::text;
        }
    }

    void refresh()
    {
        using S = jam::Session::Shown;
        auto& ses = proc.jam;
        const bool on = ses.listening.load();
        if (listenButton.getToggleState() != on) listenButton.setToggleState (on, juce::dontSendNotification);
        listenButton.setButtonText (on ? "LISTENING" : "LISTEN");
        juce::String h, d;
        const auto& r = ses.heard;
        const juce::String what = r.heard ? juce::String (jam::meterText (r)) + ", " + juce::String (r.bpm(), 1) + " BPM" : juce::String();
        switch (ses.shown)
        {
            case S::off:       h = "Switch Listen on and play"; d = "The drummer joins you on the 1 after a couple of bars"; break;
            case S::listening:
                if (ses.noInput.load())
                {
                    h = "Nothing is connected to PercForge's input";
                    d = "Route your guitar in: a send from the guitar track to this track (channels 1/2); check the FX's input pins";
                }
                else if (ses.quietFor > 2.0f)
                {
                    h = "Listening... no sound coming in";
                    d = "Check the send from your guitar track (channels 1/2) and that the guitar track is armed, monitoring on";
                }
                else if (r.heard)
                {
                    h = "Hearing " + what;
                    d = "Keep going: coming in on the 1";
                }
                else
                {
                    const auto& gs = ses.guess;
                    h = "Hearing you: " + juce::String (ses.notesHeard) + " notes in the last 4 s";
                    d = gs.confidence > 1.2f && gs.bpm() > 0.0
                            ? "Feels like " + juce::String (jam::meterText (gs)) + " at about " + juce::String (juce::roundToInt (gs.bpm())) + " BPM: keep it steady"
                            : juce::String ("Keep a steady rhythm: strums, a riff, chugs");
                }
                break;
            case S::comingIn:  h = "Coming in: " + what; d = juce::String (ses.styleName()) + " from the next 1"; break;
            case S::playing:   h = "Playing along: " + what;
                               d = juce::String (ses.styleName()) + (ses.kickOnAccents && ! ses.set.kickBeats.empty() ? ", kick on your accents" : "")
                                 + (ses.followBusy ? ", " + juce::String (juce::roundToInt (ses.set.variation * 100.0f)) + " % busy" : juce::String()); break;
            case S::paused:    h = "You stopped: waiting for you"; d = "Start again and it comes back in" + (r.heard ? " (" + what + ")" : juce::String()); break;
        }
        keepButton.setEnabled (ses.shown == S::playing);
        otherButton.setEnabled (ses.shown == S::playing || ses.shown == S::comingIn);
        const bool any = selected() != nullptr;
        openButton.setEnabled (any);
        addButton.setEnabled (any);
        removeButton.setEnabled (any);
        if (h != headline || d != detail) { headline = h; detail = d; repaint (statusRect); }
        repaint (meterRect.expanded (2, 14));
        repaint (stepsRect.expanded (0, 16));
    }

    void keepThis()
    {
        auto k = proc.jam.keepThis();
        kept.push_back (k);
        while (kept.size() > 24) kept.erase (kept.begin());
        saveKept();
        saveLiked();
        fillKept ((int) kept.size() - 1);
        headline = "Kept: " + nameOf (k);
        repaint (statusRect);
    }

    static juce::String nameOf (const jam::Kept& k)
    {
        const auto& st = beatgen::styleOf (k.set.style);
        return juce::String (st.name) + ", " + juce::String (k.bpm, 0) + " BPM" + (k.set.kickBeats.empty() ? "" : ", your kick");
    }
    const jam::Kept* selected() const
    {
        const int i = keptBox.getSelectedItemIndex();
        return juce::isPositiveAndBelow (i, (int) kept.size()) ? &kept[(size_t) i] : nullptr;
    }
    void fillKept (int select)
    {
        keptBox.clear (juce::dontSendNotification);
        for (size_t i = 0; i < kept.size(); ++i) keptBox.addItem (juce::String ((int) i + 1) + ". " + nameOf (kept[i]), (int) i + 1);
        if (select >= 0) keptBox.setSelectedItemIndex (select, juce::dontSendNotification);
        refresh();
    }

    // saved as user settings (like the generator's songs): "bpm|section" lines; "meter=style;" for the liked styles
    void saveKept()
    {
        juce::StringArray lines;
        for (const auto& k : kept) lines.add (juce::String (k.bpm, 2) + "|" + juce::String (beatgen::songToText ({ k.set })));
        settings.setValue ("jamKept", lines.joinIntoString ("\n"));
        settings.saveIfNeeded();
    }
    void loadKept()
    {
        kept.clear();
        for (const auto& line : juce::StringArray::fromLines (settings.getValue ("jamKept")))
        {
            const auto bpm = line.upToFirstOccurrenceOf ("|", false, false).getDoubleValue();
            const auto secs = beatgen::songFromText (line.fromFirstOccurrenceOf ("|", false, false).toStdString());
            if (bpm > 0.0 && ! secs.empty()) kept.push_back ({ secs[0], bpm });
        }
    }
    void saveLiked()
    {
        juce::String t;
        for (const auto& [key, id] : proc.jam.liked) t << juce::String (key) << "=" << id << ";";
        settings.setValue ("jamLiked", t);
        settings.saveIfNeeded();
    }
    void loadLiked()
    {
        proc.jam.liked.clear();
        for (const auto& item : juce::StringArray::fromTokens (settings.getValue ("jamLiked"), ";", ""))
            if (item.contains ("="))
                proc.jam.liked[item.upToFirstOccurrenceOf ("=", false, false).toStdString()] = item.fromFirstOccurrenceOf ("=", false, false).getIntValue();
    }
    void saveOptions()
    {
        settings.setValue ("jamKick", proc.jam.kickOnAccents);
        settings.setValue ("jamBusy", proc.jam.followBusy);
        settings.setValue ("jamLive", proc.jam.live);
        settings.setValue ("jamEarly", proc.jam.earlyMs);
        settings.saveIfNeeded();
    }

    PercForgeProcessor& proc;
    juce::PropertiesFile& settings;
    std::vector<jam::Kept> kept;
    juce::TextButton listenButton { "LISTEN" };
    juce::ToggleButton kickButton { "Kick on my accents" }, busyButton { "Busier when I play busier" }, liveButton { "Live drummer" };
    juce::Slider early;
    juce::TextButton keepButton { "Keep this" }, otherButton { "Something else" }, openButton { "Open in beat generator" },
        addButton { "Add to song" }, removeButton { "Remove" };
    juce::ComboBox keptBox;
    juce::Rectangle<int> statusRect, meterRect, stepsRect, earlyLabel, keptLabel, helpRect;
    juce::String headline, detail;
};
