#pragma once
// The CHORDS panel: common chord progressions (Progressions.h) in any key and rhythm. PLAY loops it on the current
// sound (the chord playing lights up); the handle drags it into the DAW as a MIDI file with the chord names as
// markers. Its choices are kept in the plugin state (properties prog*), so a project reopens with them.
#include "PluginProcessor.h"
#include "HardwareLook.h"

class ChordsPanel : public juce::Component, private juce::Timer
{
public:
    explicit ChordsPanel (SynthForgeProcessor& p) : proc (p)
    {
        using namespace synth::prog;
        // one sub-menu per style (item id = list index + 1, as saved in progIndex), major keys first
        const auto& all = progressions();
        for (const auto& group : groups())
        {
            juce::PopupMenu sub;
            int majors = 0, minors = 0;
            for (const auto& pr : all)
                if (pr.group == group) ++(pr.minor ? minors : majors);
            for (int minor = 0; minor < 2; ++minor)
            {
                if (majors > 0 && minors > 0) sub.addSectionHeader (minor ? "Minor keys" : "Major keys");
                for (size_t i = 0; i < all.size(); ++i)
                    if (all[i].group == group && all[i].minor == (minor == 1))
                        sub.addItem ((int) i + 1, juce::String::fromUTF8 (all[i].name.c_str()) + "   (" + juce::String::fromUTF8 (all[i].style.c_str()) + ")");
            }
            if (majors + minors > 0) progBox.getRootMenu()->addSubMenu (juce::String::fromUTF8 (group.c_str()), sub);
        }
        for (int k = 0; k < 12; ++k) keyBox.addItem (kNoteNames[k], k + 1);
        for (int r = 0; r < kNumRhythms; ++r) rhythmBox.addItem (kRhythmNames[r], r + 1);
        lengthBox.addItem ("Half a bar each", 1);
        lengthBox.addItem ("One bar each", 2);
        lengthBox.addItem ("Two bars each", 3);

        auto& st = proc.apvts.state;
        progBox.setSelectedId ((int) st.getProperty ("progIndex", 0) + 1, juce::dontSendNotification);
        keyBox.setSelectedId ((int) st.getProperty ("progKey", 0) + 1, juce::dontSendNotification);
        rhythmBox.setSelectedId ((int) st.getProperty ("progRhythm", 0) + 1, juce::dontSendNotification);
        lengthBox.setSelectedId ((int) st.getProperty ("progLength", 1) + 1, juce::dontSendNotification);
        if (progBox.getSelectedId() == 0) progBox.setSelectedId (1, juce::dontSendNotification);

        for (auto* b : { &progBox, &keyBox, &rhythmBox, &lengthBox })
        {
            b->onChange = [this] { changed(); };
            addAndMakeVisible (b);
        }
        progBox.setTooltip ("A chord progression, by style: the Roman numerals are the chords' steps in the key");
        keyBox.setTooltip ("The key (the first chord's root for most progressions)");
        lengthBox.setTooltip ("How long each chord lasts (blues forms and other song forms keep their bars)");

        playButton.setClickingTogglesState (true);
        playButton.setColour (juce::TextButton::buttonOnColourId, Colours::shared);
        playButton.setTooltip ("Play the progression on this sound, over and over (follows the song's tempo)");
        playButton.onClick = [this] { if (playButton.getToggleState()) play(); else proc.stopProgression(); };
        addAndMakeVisible (playButton);
        drag.panel = this;
        addAndMakeVisible (drag);
        build();
        startTimerHz (20);
    }
    ~ChordsPanel() override { stopTimer(); proc.stopProgression(); }   // no loop left running with the window closed

    void stopPlaying() { playButton.setToggleState (false, juce::dontSendNotification); proc.stopProgression(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 10).withTrimmedTop (30);
        auto row = r.removeFromTop (26);
        progBox.setBounds (row.removeFromLeft (juce::jmax (200, row.getWidth() - 3 * 150)).reduced (0, 1));
        row.removeFromLeft (8);
        keyBox.setBounds (row.removeFromLeft (70).reduced (0, 1));
        row.removeFromLeft (8);
        rhythmBox.setBounds (row.removeFromLeft (170).reduced (0, 1));
        row.removeFromLeft (8);
        lengthBox.setBounds (row.reduced (0, 1));
        r.removeFromTop (10);
        auto bottom = r.removeFromBottom (30);
        playButton.setBounds (bottom.removeFromLeft (90));
        bottom.removeFromLeft (10);
        drag.setBounds (bottom.removeFromLeft (190));
        tempoArea = bottom.withTrimmedLeft (12);
        r.removeFromBottom (8);
        chordArea = r;
    }

    void paint (juce::Graphics& g) override
    {
        auto bg = getLocalBounds().toFloat();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xf0181b20), 0.0f, bg.getY(), juce::Colour (0xf808090b), 0.0f, bg.getBottom(), false));
        g.fillRoundedRectangle (bg, 6.0f);
        g.setColour (juce::Colours::black.withAlpha (0.8f));
        g.drawRoundedRectangle (bg.reduced (0.5f), 6.0f, 1.0f);
        g.setColour (Colours::shared.withAlpha (0.65f));
        g.fillRect (bg.getX() + 1.0f, bg.getY() + 3.0f, 2.0f, bg.getHeight() - 6.0f);
        g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        hw::engraved (g, "CHORD PROGRESSIONS", { 18.0f, 8.0f, 300.0f, 20.0f }, juce::Justification::centredLeft, Colours::shared);

        // the chords, as LCD cells; the one playing lights up
        const int n = (int) chords.size();
        if (n > 0 && ! chordArea.isEmpty())
        {
            const int perRow = n <= 8 ? n : (n + 1) / 2;
            const int rows = (n + perRow - 1) / perRow;
            const float cw = (float) chordArea.getWidth() / (float) perRow, ch = (float) chordArea.getHeight() / (float) rows;
            for (int i = 0; i < n; ++i)
            {
                const juce::Rectangle<float> cell (chordArea.getX() + cw * (float) (i % perRow), chordArea.getY() + ch * (float) (i / perRow), cw, ch);
                const auto c = cell.reduced (4.0f);
                const bool lit = i == litChord;
                g.setColour (Colours::lcd);
                g.fillRoundedRectangle (c, 4.0f);
                g.setColour (lit ? Colours::shared : juce::Colours::white.withAlpha (0.12f));
                g.drawRoundedRectangle (c, 4.0f, lit ? 2.0f : 1.0f);
                g.setFont (juce::Font (juce::FontOptions (juce::jmin (26.0f, c.getHeight() * 0.42f), juce::Font::bold)));
                g.setColour (lit ? Colours::shared : Colours::text.withAlpha (0.85f));
                g.drawFittedText (chords[(size_t) i].name, c.reduced (4.0f, 2.0f).toNearestInt(), juce::Justification::centred, 1, 0.6f);
            }
        }
        g.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
        const double host = proc.hostBpm();
        hw::engraved (g, host > 0 ? "Tempo " + juce::String (host, 0) + " (the song's)" : "Tempo 110 (no song tempo yet)",
                      tempoArea.toFloat(), juce::Justification::centredLeft, Colours::dimText);
    }

private:
    SynthForgeProcessor& proc;
    juce::ComboBox progBox, keyBox, rhythmBox, lengthBox;
    juce::TextButton playButton { "PLAY" };
    std::vector<synth::prog::Chord> chords;
    std::shared_ptr<synth::prog::Sequence> seq;
    juce::Rectangle<int> chordArea, tempoArea;
    int litChord = -1;
    double builtBpm = 0;

    const synth::prog::Progression& current() const
    {
        const auto& all = synth::prog::progressions();
        return all[(size_t) juce::jlimit (0, (int) all.size() - 1, progBox.getSelectedId() - 1)];
    }
    int key() const { return juce::jlimit (0, 11, keyBox.getSelectedId() - 1); }
    synth::prog::Rhythm rhythm() const { return (synth::prog::Rhythm) juce::jlimit (0, synth::prog::kNumRhythms - 1, rhythmBox.getSelectedId() - 1); }
    double scale() const { const int l = lengthBox.getSelectedId(); return l == 1 ? 0.5 : l == 3 ? 2.0 : 1.0; }
    double bpm() const { const double h = proc.hostBpm(); return h > 0 ? h : 110.0; }

    void changed()
    {
        auto& st = proc.apvts.state;
        st.setProperty ("progIndex", progBox.getSelectedId() - 1, nullptr);
        st.setProperty ("progKey", key(), nullptr);
        st.setProperty ("progRhythm", (int) rhythm(), nullptr);
        st.setProperty ("progLength", lengthBox.getSelectedId() - 1, nullptr);
        build();
        if (playButton.getToggleState()) play();
    }

    void build()
    {
        using namespace synth::prog;
        const auto& p = current();
        // a form (12-bar blues ...) keeps its bars: it is not a loop of chords
        const double sc = p.form ? 1.0 : scale();
        chords = chordsOf (p, key(), sc);
        const auto notes = notesOfScaled (p, sc);
        builtBpm = bpm();
        seq = std::make_shared<Sequence> (toSequence (notes, chords, lengthBeats (p, sc), builtBpm));
        litChord = -1;
        repaint();
    }

    // the notes with each chord's length scaled (voicings stay the same)
    std::vector<synth::prog::Note> notesOfScaled (const synth::prog::Progression& p, double sc) const
    {
        auto q = p;
        for (auto& s : q.steps) s.beats *= sc;
        return synth::prog::notesOf (q, key(), rhythm());
    }

    void play()
    {
        if (seq != nullptr) proc.playProgression (seq);
    }

    void timerCallback() override
    {
        // the song's tempo changed: build it again at the new one
        if (std::abs (bpm() - builtBpm) > 0.01)
        {
            build();
            if (playButton.getToggleState()) play();
            repaint (tempoArea);
        }
        const auto playing = proc.playingProgression();
        int lit = -1;
        if (playing != nullptr && playing == seq)
        {
            const double t = proc.progressionPosition();
            for (const auto& [start, idx] : seq->chordStarts)
                if (t >= start) lit = idx;
        }
        if (lit != litChord) { litChord = lit; repaint (chordArea); }
    }

    // ---------------------------------------------------------------- MIDI file and drag
    juce::File writeMidi() const
    {
        using namespace synth::prog;
        const auto& p = current();
        const double sc = p.form ? 1.0 : scale();
        const auto notes = notesOfScaled (p, sc);
        constexpr int ppq = 960;
        juce::MidiMessageSequence ms;
        juce::String name;
        for (const auto& c : chords) name << (name.isEmpty() ? "" : " ") << juce::String (c.name);
        ms.addEvent (juce::MidiMessage::textMetaEvent (3, name), 0.0);
        ms.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / bpm())), 0.0);
        ms.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
        for (const auto& c : chords)
            ms.addEvent (juce::MidiMessage::textMetaEvent (6, juce::String (c.name)), std::round (c.beat * ppq));   // 6 = marker
        for (const auto& n : notes)
        {
            const auto vel = (juce::uint8) juce::jlimit (1, 127, (int) std::lround (n.velocity * 127.0f));
            ms.addEvent (juce::MidiMessage::noteOn (1, n.note, vel), std::round (n.beat * ppq));
            ms.addEvent (juce::MidiMessage::noteOff (1, n.note), std::round ((n.beat + n.length) * ppq));
        }
        ms.sort();
        ms.updateMatchedPairs();
        juce::MidiFile mf;
        mf.setTicksPerQuarterNote (ppq);
        mf.addTrack (ms);

        // a plain file name (letters, digits, - and _): REAPER on Linux fails on spaces in a dragged path
        juce::String fileName;
        const auto plain = name.replace ("#", "sharp") + " " + synth::prog::kRhythmNames[(int) rhythm()];
        for (auto c : plain)
            fileName << (juce::CharacterFunctions::isLetterOrDigit (c) || c == '-' ? juce::String::charToString (c) : "_");
        const auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SynthForge").getChildFile ("Progressions");
        dir.createDirectory();
        auto f = dir.getChildFile (fileName.substring (0, 80) + ".mid");
        f.deleteFile();
        juce::FileOutputStream out (f);
        if (out.openedOk()) mf.writeTo (out, 1);
        return f;
    }

    struct DragHandle : public juce::Component, public juce::SettableTooltipClient
    {
        ChordsPanel* panel = nullptr;
        bool dragging = false;
        DragHandle() { setTooltip ("Drag this onto a track: the progression as MIDI, with the chord names as markers"); }
        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (Colours::lcd);
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour ((isMouseOver() ? Colours::shared : juce::Colours::white).withAlpha (isMouseOver() ? 0.9f : 0.25f));
            g.drawRoundedRectangle (r, 4.0f, 1.0f);
            g.setColour (Colours::text);
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 2; ++j)
                    g.fillEllipse (r.getX() + 9.0f + 5.0f * (float) j, r.getCentreY() - 6.0f + 5.0f * (float) i, 2.5f, 2.5f);
            g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
            g.drawText ("Drag MIDI to a track", r.withTrimmedLeft (22.0f), juce::Justification::centred);
        }
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override  { repaint(); }
        juce::MouseCursor getMouseCursor() override { return juce::MouseCursor::DraggingHandCursor; }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragging || e.getDistanceFromDragStart() < 4 || panel == nullptr) return;
            const auto f = panel->writeMidi();
            if (! f.existsAsFile()) return;
            dragging = true;
           #if JUCE_LINUX || JUCE_BSD
            const auto address = juce::URL (f).toString (false) + "\r\n";   // JUCE passes paths unescaped on Linux
           #else
            const auto address = f.getFullPathName();
           #endif
            juce::DragAndDropContainer::performExternalDragDropOfFiles ({ address }, false, this,
                [safe = juce::Component::SafePointer<DragHandle> (this)] { if (safe != nullptr) safe->dragging = false; });
        }
    } drag;
};
