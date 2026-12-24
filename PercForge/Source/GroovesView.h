#pragma once
#include <deque>
#include <map>
// The Grooves page: HUMANIZE (live timing / velocity variation of all drum MIDI) on top; then either the beat generator
// (BeatGen.h: style, bars, fills, variation... written to a .mid for dragging) or a folder of your MIDI files: every .mid in it (and its subfolders) is listed. Click one to hear it on
// the kit, see its notes per drum, and drag it into the DAW ("Drag to track" handle or the picture) or save it as a .mid. The folder is a user setting, not part of the project.

#include "PluginProcessor.h"
#include "HardwareLook.h"
#include "BeatGen.h"
#include "TriggerView.h"
#include "StepEditor.h"
#include "FootTech.h"
#include "GrooveCharacter.h"
#include "JamView.h"

// Reads a MIDI file: every track's note-ons in seconds, the length rounded up to whole bars
inline std::shared_ptr<perc::GrooveSeq> loadGroove (const juce::File& f)
{
    juce::FileInputStream in (f);
    juce::MidiFile mf;
    if (! in.openedOk() || ! mf.readFrom (in))
        return nullptr;
    mf.convertTimestampTicksToSeconds();
    auto seq = std::make_shared<perc::GrooveSeq>();
    double secPerQuarter = 0.5;
    int num = 4, den = 4;
    bool tempoFound = false, sigFound = false;
    for (int t = 0; t < mf.getNumTracks(); ++t)
        for (const auto* ev : *mf.getTrack (t))
        {
            const auto& m = ev->message;
            if (m.isTempoMetaEvent() && ! tempoFound) { secPerQuarter = m.getTempoSecondsPerQuarterNote(); tempoFound = true; }
            if (m.isTimeSignatureMetaEvent() && ! sigFound) { m.getTimeSignatureInfo (num, den); sigFound = true; }
            if (m.isNoteOn() && m.getVelocity() > 0)
                seq->events.push_back ({ m.getTimeStamp(), m.getNoteNumber(), m.getFloatVelocity() });
        }
    if (seq->events.empty())
        return nullptr;
    std::sort (seq->events.begin(), seq->events.end(), [] (const auto& a, const auto& b) { return a.time < b.time; });
    seq->bpm = 60.0 / juce::jmax (0.05, secPerQuarter);
    const double barSec = secPerQuarter * 4.0 * num / juce::jmax (1, den);
    seq->bars = juce::jmax (1, (int) std::ceil ((seq->events.back().time + 0.02) / barSec - 1.0e-6));
    seq->length = seq->bars * barSec;
    // konnakol for a file too: each stroke counted inside its beat (Ta Ka Di Mi on 16ths, Ta Ki Ta on triplets,
    // Ta Ka Di Mi Ta Ka Jo Nu on 32nds), the grid picked per beat by how well the strokes sit on it
    {
        size_t i = 0;
        while (i < seq->events.size())
        {
            const int beat = (int) std::floor (seq->events[i].time / secPerQuarter + 1.0e-3);
            size_t j = i;
            std::vector<double> at;   // the beat's stroke positions 0..1
            while (j < seq->events.size() && (int) std::floor (seq->events[j].time / secPerQuarter + 1.0e-3) == beat)
            {
                const double pos = juce::jlimit (0.0, 0.9999, seq->events[j].time / secPerQuarter - beat);
                if (at.empty() || pos - at.back() > 0.03) at.push_back (pos);
                ++j;
            }
            int grid = 4;
            double best = 1.0e9;
            for (int g : { 4, 3, 8, 6 })
            {
                double worst = 0.0;
                for (double pos : at) worst = std::max (worst, std::abs (pos * g - std::round (pos * g)) / g);
                if (worst < 0.04) { grid = g; best = worst; break; }   // the first (simplest) grid that fits
                if (worst < best) { best = worst; grid = g; }
            }
            for (size_t k = i; k < j; ++k)
            {
                const double pos = juce::jlimit (0.0, 0.9999, seq->events[k].time / secPerQuarter - beat);
                seq->events[k].say = beatgen::konnakolWord (grid, (int) std::lround (pos * grid) % grid);
            }
            i = j;
        }
    }
    return seq;
}

// A button-like handle: press and drag it onto a track in the DAW to drop the selected groove there as a MIDI item
class GrooveDragHandle : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<juce::File()> fileToDrag;

    void paint (juce::Graphics& g) override
    {
        const bool on = fileToDrag != nullptr && fileToDrag().existsAsFile();
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour ((on ? Colours::accent2 : Colours::outline).withAlpha (isMouseOver() && on ? 0.55f : 0.3f));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (on ? Colours::accent2 : Colours::outline);
        g.drawRoundedRectangle (r, 4.0f, 1.2f);
        // grip dots
        g.setColour (on ? Colours::text : Colours::dimText);
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 2; ++j)
                g.fillEllipse (r.getX() + 8.0f + 5.0f * (float) j, r.getCentreY() - 6.0f + 5.0f * (float) i, 2.5f, 2.5f);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText ("Drag to track", r.withTrimmedLeft (22.0f), juce::Justification::centred);
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { repaint(); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging || e.getDistanceFromDragStart() < 4 || fileToDrag == nullptr)
            return;
        const auto f = fileToDrag();
        if (! f.existsAsFile())
            return;
        dragging = true;
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ dragAddress (f) }, false, this,
                                                                   [safe = juce::Component::SafePointer<GrooveDragHandle> (this)]
                                                                   { if (safe != nullptr) safe->dragging = false; });
    }
    juce::MouseCursor getMouseCursor() override { return juce::MouseCursor::DraggingHandCursor; }

    // What is handed to the DAW: a copy with a plain name (letters, digits, - and _), as an escaped file:// address.
    // JUCE on Linux passes paths unescaped, and REAPER then fails on spaces and the like ("Could not import items").
    static juce::String dragAddress (const juce::File& f)
    {
        juce::String name;
        for (auto c : f.getFileNameWithoutExtension())
            name << (juce::CharacterFunctions::isLetterOrDigit (c) || c == '-' || c == '_' ? juce::String::charToString (c) : "_");
        const auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("PercForge").getChildFile ("Dragged grooves");
        dir.createDirectory();
        auto copy = dir.getChildFile (name.substring (0, 80) + ".mid");
        if (! f.copyFileTo (copy))
            copy = f;
       #if JUCE_LINUX || JUCE_BSD
        return juce::URL (copy).toString (false) + "\r\n";
       #else
        return copy.getFullPathName();
       #endif
    }

private:
    bool dragging = false;
};

class GroovesView : public juce::Component, private juce::ListBoxModel
{
public:
    // the notes picture over the whole window (a long song gets crowded): the editor gives this page all of it
    juce::TextButton bigButton { "Full screen" };
    bool bigRoll = false;
    std::function<void (bool)> onBigRoll;
    std::vector<juce::Component*> hiddenForBig;
    void setBigRoll (bool on)
    {
        if (on == bigRoll) return;
        bigRoll = on;
        bigButton.setButtonText (on ? "Back" : "Full screen");
        if (on)
        {
            hiddenForBig.clear();
            for (auto* c : getChildren())
                if (c != &bigButton && c != &zeroButton && c->isVisible()) { hiddenForBig.push_back (c); c->setVisible (false); }
        }
        else
        {
            for (auto* c : hiddenForBig) c->setVisible (true);
            hiddenForBig.clear();
        }
        setWantsKeyboardFocus (on);
        if (on) grabKeyboardFocus();
        if (onBigRoll) onBigRoll (on);   // the editor lays the page out again
        resized();
        repaint();
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (bigRoll && k == juce::KeyPress::escapeKey) { setBigRoll (false); return true; }
        if (k == juce::KeyPress::homeKey && zoomed()) { setView (0.0, 1.0); return true; }
        return false;
    }
    struct GenState { beatgen::Settings set; bool own = false; double bpm = 120.0; std::string key; };
    struct Mark { double t; int lane; float ms; bool matched; double wall; };
    explicit GroovesView (PercForgeProcessor& p) : proc (p), trigStrip (p)
    {
        addAndMakeVisible (trigStrip);
        juce::PropertiesFile::Options o;
        o.applicationName = "PercForge";
        o.filenameSuffix = ".settings";
        o.folderName = "PercForge";
        o.osxLibrarySubFolder = "Application Support";
        settings = std::make_unique<juce::PropertiesFile> (o);

        dragHandle.fileToDrag = [this] { return heardOnly (genMode && perDrum.getToggleState() ? perDrumFile (genFile) : currentFile()); };
        dragHandle.setTooltip ("Press here and drag onto a track (or the empty space below the tracks) to put this groove in your song");
        addAndMakeVisible (dragHandle);
        saveButton.setTooltip ("Save this groove as a .mid file, e.g. into your project folder. In REAPER: Insert > Media file.");
        saveButton.onClick = [this] { saveGroove(); };
        for (auto* b : { &openButton, &playButton, &loopButton, &revealButton, &saveButton })
        {
            if (b != &loopButton) b->getProperties().set ("noLed", true);
            addAndMakeVisible (b);
        }
        openButton.onClick = [this] { chooseFolder(); };
        revealButton.onClick = [this] { if (folder.isDirectory()) folder.startAsProcess(); };
        playButton.onClick = [this] { togglePlay(); };
        loopButton.setClickingTogglesState (true);
        loopButton.setToggleState (true, juce::dontSendNotification);
        loopButton.onClick = [this] { proc.groovePlayer.setLoop (loopButton.getToggleState()); };
        autoPlay.setToggleState (true, juce::dontSendNotification);
        autoPlay.setColour (juce::ToggleButton::textColourId, Colours::dimText);
        addAndMakeVisible (autoPlay);
        keepPlaying.setToggleState (settings->getBoolValue ("keepPlaying", true), juce::dontSendNotification);
        keepPlaying.setColour (juce::ToggleButton::textColourId, Colours::dimText);
        keepPlaying.setTooltip ("Keep the preview playing when you close the PercForge window or look at another plugin. "
                                "Off: closing stops it");
        keepPlaying.onClick = [this] { settings->setValue ("keepPlaying", keepPlaying.getToggleState()); settings->saveIfNeeded(); };
        addAndMakeVisible (keepPlaying);
        bigButton.getProperties().set ("noLed", true);
        bigButton.setTooltip ("The notes over the whole window, to see and edit a long or busy groove (Esc or Back to return)");
        bigButton.onClick = [this] { setBigRoll (! bigRoll); };
        addAndMakeVisible (bigButton);
        practiceButton.setColour (juce::ToggleButton::textColourId, Colours::text);
        practiceButton.setTooltip ("Play along on your e-drums: every note you play is marked on the groove's lanes "
                                   "(green = on time, yellow = a bit off, red = off) and each lane shows how early or late you are. "
                                   "Tip: mute (M) the lanes you play to hear only the rest");
        practiceButton.onClick = [this]
        {
            proc.practiceOn.store (practiceButton.getToggleState());
            std::vector<PercForgeProcessor::PracticeHit> drop;
            proc.readPractice (drop);   // start fresh
            marks.clear();
            laneMs.clear();
            practiceSeqs.clear();
            zeroButton.setVisible (practiceButton.getToggleState());
            repaint (rollRect);
        };
        practiceButton.setToggleState (proc.practiceOn.load(), juce::dontSendNotification);
        addAndMakeVisible (practiceButton);
        practiceZeroMs = settings->getDoubleValue ("practiceZero", 0.0);
        zeroButton.getProperties().set ("noLed", true);
        zeroButton.setTooltip ("Your audio interface makes everything you play look a little late: press while playing well to count "
                               "your average as on time");
        zeroButton.onClick = [this]
        {
            double sum = 0.0;
            int n = 0;
            for (const auto& [lane, v] : laneMs) for (float x : v) { sum += x; ++n; }
            practiceZeroMs = n > 0 ? sum / n : 0.0;
            settings->setValue ("practiceZero", practiceZeroMs);
            settings->saveIfNeeded();
            repaint (rollRect);
        };
        addChildComponent (zeroButton);
        zeroButton.setVisible (proc.practiceOn.load());

        // Humanize: works on everything that plays the kit (your MIDI items, live playing, this page's preview)
        humButton.setClickingTogglesState (true);
        humButton.setTooltip ("Live timing and velocity variation of the drum MIDI. Your MIDI items are never changed: "
                              "switch it off and you hear them exactly as written. Notes can land early too: PercForge "
                              "asks the DAW to send the MIDI 'Lookahead' earlier while this is on. With the song stopped "
                              "or while recording only the velocity varies, so playing live has no delay. Playing along "
                              "to a song without recording does get the delay: switch this off for that.");
        addAndMakeVisible (humButton);
        humOnAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "humOn", humButton);
        const char* names[] { "Timing", "Feel", "Snare", "Hats", "Kick tight", "Velocity", "Drift", "Strength", "Repeats", "Lookahead" };
        const char* tips[] {
            "Random timing spread (ms)",
            "Whole kit: - rushes, + lays back (ms)",
            "Snare: + drags behind the beat, - pushes ahead (ms)",
            "Hi-hats and ride: + drag, - push (ms)",
            "How locked the kick stays to the grid (1 = exactly on it)",
            "Random velocity (%)",
            "Slow ups and downs in energy, like a real player (%)",
            "Every hit harder or softer (%)",
            "Quick repeats of the same drum come out softer (%)",
            "How early the DAW sends the MIDI, so notes can also land early. Bigger than your biggest push. While the song "
            "plays, live playing is this much late (0 = no delay, hits then only land late); with the song stopped there is no delay" };
        for (size_t i = 0; i < humKnobs.size(); ++i)
        {
            auto& k = humKnobs[i];
            k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 14);
            k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            k.slider.setColour (juce::Slider::rotarySliderFillColourId, Colours::accent2);
            k.slider.setTooltip (tips[i]);
            k.label.setText (names[i], juce::dontSendNotification);
            k.label.setJustificationType (juce::Justification::centred);
            k.label.setFont (juce::FontOptions (11.0f));
            k.label.setColour (juce::Label::textColourId, Colours::dimText);
            addAndMakeVisible (k.slider);
            addAndMakeVisible (k.label);
            k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
                proc.apvts, PercForgeProcessor::kHumanSpecs[i].id, k.slider);
            proc.resetOnDoubleClick (k.slider, PercForgeProcessor::kHumanSpecs[i].id);
        }
        humPresets.getProperties().set ("noLed", true);
        humPresets.setTooltip ("Reset the Humanize knobs, or pick a feel (switches Humanize on)");
        humPresets.onClick = [this]
        {
            showPresetMenu (humPresets, presets::humanize(), [this] (int i)
            {
                proc.applySection (presets::humanize(), i);
                if (i >= 0) proc.applyValues ("humOn=1");
            });
        };
        addAndMakeVisible (humPresets);

        filter.setTextToShowWhenEmpty ("filter: e.g. jazz, fill, 7-8", Colours::dimText);
        filter.onTextChange = [this] { applyFilter(); };
        addAndMakeVisible (filter);

        list.setModel (this);
        list.setRowHeight (22);
        list.setColour (juce::ListBox::backgroundColourId, Colours::lcd.withAlpha (0.85f));
        list.setColour (juce::ListBox::outlineColourId, Colours::outline);
        list.setOutlineThickness (1);
        addAndMakeVisible (list);

        setFolder (juce::File (settings->getValue ("midiFolder")));
        setupGenerator();
    }

    ~GroovesView() override
    {
        // closing the window stops the preview, unless "Keep playing when closed": then the pass playing now repeats
        // (the next variation is made by this page)
        if (proc.jam.listening.load()) return;   // the jam goes on with the window closed (the processor runs it)
        if (keepPlaying.getToggleState()) dropQueued();
        else proc.groovePlayer.stop();
    }

    // the drummer in the 3D view says the konnakol syllables too ("Say it" on, a generated groove)
    bool sayShown() const { return sayButton.getToggleState(); }
    bool konnakolShown() const { return sayButton.getToggleState(); }
    bool konnakolAloud() const { return speakButton.getToggleState(); }
    void setKonnakol (bool show, bool aloud)
    {
        sayButton.setToggleState (show, juce::dontSendNotification);
        speakButton.setToggleState (aloud, juce::dontSendNotification);
        settings->setValue ("showKonnakol", show);
        settings->setValue ("speakKonnakol", aloud);
        proc.speakLevel.store (show && aloud ? 0.7f : 0.0f);
        if (show && aloud) proc.wantVoice();   // the recorded voice: loaded, or downloaded the first time
        resized();
        repaint (rollRect);
    }

    // Play / Stop: the generated groove, or the MIDI file picked in the list (also from the 3D kit's Play button)
    void togglePlay()
    {
        if (jamMode) { proc.jam.setListening (! proc.jam.listening.load(), proc.groovePlayer); return; }
        if (proc.groovePlayer.nowPlaying() != nullptr) proc.groovePlayer.stop();
        else if (genMode) playCurrent();
        else play (list.getSelectedRow());
    }

    void tick()
    {
        trigStrip.tick();
        followPlayhead();
        // Out loud on but the recorded voice not here (a kit was loading, or no connection): ask again now and then
        if (proc.speakLevel.load() > 0.0f && ++voiceRetry % 1800 == 0) proc.wantVoice();
        if (proc.practiceOn.load()) readPractice();
        const bool playing = proc.groovePlayer.nowPlaying() != nullptr;
        playButton.setButtonText (playing ? "Stop" : "Play");
        if (playing || wasPlaying)
            repaint (rollRect);
        wasPlaying = playing;
        if (genMode && proc.hostBpm.load() > 0.0 && std::abs (proc.hostBpm.load() - genHostBpm) > 0.01)
            regenerate (false);   // the song's tempo changed (the file is written in it, also with an own tempo)
        updateQueue();
        if (jamMode && proc.jam.current != current)
        {
            current = proc.jam.current;   // the jam's groove in the notes picture
            repaint (rollRect);
        }
        if (proc.isListening())
            followButton.setButtonText ("Stop listening (" + juce::String (proc.heardCount()) + " hits)");
    }

    void paint (juce::Graphics& g) override
    {
        if (bigRoll)
        {
            g.fillAll (Colours::lcd.darker (0.4f));
            drawRoll (g, rollRect);
            return;
        }
        g.setColour (Colours::lcd.withAlpha (0.55f));
        g.fillRoundedRectangle (humRect.toFloat(), 6.0f);
        g.setColour (Colours::outline);
        g.drawRoundedRectangle (humRect.toFloat(), 6.0f, 1.0f);
        g.setColour (Colours::dimText);
        g.setFont (juce::FontOptions (11.0f));
        if (genMode)
        {
            g.setColour (Colours::lcd.withAlpha (0.55f));
            g.fillRoundedRectangle (genRect.toFloat(), 6.0f);
            g.setColour (Colours::outline);
            g.drawRoundedRectangle (genRect.toFloat(), 6.0f, 1.0f);
            g.setColour (Colours::dimText);
            g.setFont (juce::FontOptions (11.0f));
            for (const auto& [rect, text] : genLabels)
                g.drawText (text, rect, juce::Justification::centredLeft, true);
            if (! editingRect.isEmpty())
            {
                g.setColour (Colours::accent);
                g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
                g.drawText (editingText(), editingRect, juce::Justification::centredLeft, true);
            }
            drawSong (g);
        }
        g.drawText (savedMessage.isNotEmpty() ? savedMessage
                    : genMode || jamMode ? juce::String()
                    : folder.isDirectory() ? folder.getFullPathName() + "   (" + juce::String (files.size()) + " MIDI files)"
                                           : juce::String ("Choose a folder with MIDI drum grooves (.mid). Subfolders are included."),
                    folderRect, juce::Justification::centredLeft, true);
        drawRoll (g, rollRect);
    }

    void resized() override
    {
        if (bigRoll)
        {
            rollRect = getLocalBounds().reduced (4);
            bigButton.setBounds (rollRect.reduced (8).removeFromTop (18).removeFromRight (88));
            zeroButton.setBounds (bigButton.getBounds().translated (-78, 0).withWidth (70));
            return;
        }
        auto r = getLocalBounds().reduced (4);
        humRect = r.removeFromTop (78);
        {
            auto h = humRect.reduced (4, 4);
            auto left = h.removeFromLeft (110);
            humButton.setBounds (left.removeFromTop (left.getHeight() / 2).withSizeKeepingCentre (110, 26));
            humPresets.setBounds (left.withSizeKeepingCentre (110, 22));
            h.removeFromLeft (8);
            const int w = h.getWidth() / (int) humKnobs.size();
            for (auto& k : humKnobs)
            {
                auto cell = h.removeFromLeft (w);
                k.label.setBounds (cell.removeFromTop (13));
                k.slider.setBounds (cell);
            }
        }
        r.removeFromTop (6);
        trigStrip.setBounds (r.removeFromTop (88));
        r.removeFromTop (8);
        auto top = r.removeFromTop (28);
        filesTab.setBounds (top.removeFromLeft (130).reduced (0, 2));
        genTab.setBounds (top.removeFromLeft (130).reduced (0, 2));
        jamTab.setBounds (top.removeFromLeft (90).reduced (0, 2));
        top.removeFromLeft (14);
        openButton.setBounds (top.removeFromLeft (150).reduced (0, 2));
        top.removeFromLeft (6);
        revealButton.setBounds (top.removeFromLeft (100).reduced (0, 2));
        top.removeFromLeft (10);
        if (genMode) moreButton.setBounds (top.removeFromRight (150).reduced (2, 2));   // the drummer <-> every setting
        folderRect = top;
        r.removeFromTop (6);
        auto bar = r.removeFromTop (28);
        playButton.setBounds (bar.removeFromLeft (80).reduced (0, 2));
        bar.removeFromLeft (6);
        loopButton.setBounds (bar.removeFromLeft (80).reduced (0, 2));
        bar.removeFromLeft (10);
        autoPlay.setBounds (bar.removeFromLeft (130));
        bar.removeFromLeft (10);
        dragHandle.setBounds (bar.removeFromLeft (140).reduced (0, 1));
        bar.removeFromLeft (6);
        saveButton.setBounds (bar.removeFromLeft (100).reduced (0, 2));
        bar.removeFromLeft (10);
        keepPlaying.setBounds (bar.removeFromLeft (190));
        bar.removeFromLeft (6);
        practiceButton.setBounds (bar.removeFromLeft (90));
        zeroButton.setBounds (bar.removeFromLeft (70).reduced (0, 2));
        filter.setBounds (bar.removeFromRight (260).reduced (0, 2));
        r.removeFromTop (6);
        // the generator's settings need a fixed strip; the notes picture gets the rest
        rollRect = genMode ? r.withTrimmedTop (genHeight() + 8)
                 : jamMode ? r.withTrimmedTop (kJamHeight + 8)
                           : r.removeFromBottom (juce::jmax (180, r.getHeight() * 2 / 5));
        if (jamView != nullptr) jamView->setBounds (r.withHeight (kJamHeight));
        if (! genMode && ! jamMode) r.removeFromBottom (6);
        list.setBounds (r);
        genRect = r.withHeight (genHeight());
        layoutGenerator (genRect.reduced (8));
        stepEditor.setBounds (rollRect);
        bigButton.setBounds (rollRect.reduced (8).removeFromTop (18).removeFromRight (88));
        showMode();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        viewDrag = ViewDrag::none;
        if (current != nullptr && current->length > 0.0 && ! editing)
        {
            const auto bar = scrollBarRect();
            if (bar.expanded (0, 3).contains (e.getPosition()))
            {
                // the bar: its ends zoom, the middle scrolls, outside the thumb jumps there
                const float x0 = (float) bar.getX() + (float) bar.getWidth() * (float) viewFrom;
                const float x1 = (float) bar.getX() + (float) bar.getWidth() * (float) viewTo;
                const float px = (float) e.x;
                viewDrag = std::abs (px - x0) < 6.0f ? ViewDrag::barStart : std::abs (px - x1) < 6.0f ? ViewDrag::barEnd : ViewDrag::bar;
                if (viewDrag == ViewDrag::bar && (px < x0 || px > x1))
                    setView ((double) (px - (float) bar.getX()) / bar.getWidth() - 0.5 * viewSpan(), viewSpan());
                dragFrom = viewFrom; dragTo = viewTo;
                gridClick = true;
                return;
            }
            if (rollLanes().withTop (rollRect.getY()).contains (e.getPosition())
                && (e.mods.isMiddleButtonDown() || (e.mods.isAltDown() && e.mods.isLeftButtonDown())))
            {
                viewDrag = e.mods.isCtrlDown() || e.mods.isCommandDown() ? ViewDrag::zoom : ViewDrag::pan;
                dragFrom = viewFrom; dragTo = viewTo;
                gridClick = true;
                return;
            }
        }
        if (int note = 0; const int which = laneButtonAt (e.getPosition(), note))
        {
            auto& set = which == 1 ? proc.laneMute : proc.laneSolo;
            if (e.mods.isAltDown() || e.mods.isPopupMenu()) set.clear();   // alt / right-click: clear all
            else if (! set.insert (note).second) set.erase (note);
            proc.updateLanes();
            gridClick = true;
            repaint (rollRect);
            return;
        }
        if (GridSpot spot; gridSpotAt (e.getPosition(), spot))
        {
            if (e.mods.isPopupMenu()) gridMenu (spot);
            else editGrid (spot, e.mods.isShiftDown() ? 0.4f : 0.85f);   // shift: a soft (ghost) note
            gridClick = true;
            return;
        }
        gridClick = false;
        if (! genMode || ! songRect.contains (e.getPosition())) return;
        for (int i = 0; i < (int) song.size(); ++i)
            if (sectionRect (i).contains (e.position))
            {
                if (editing) closeEditor (false);
                const bool wasOn = songOn.getToggleState();
                songSel = i;
                gen = song[(size_t) i];
                showGenSettings();
                songOn.setToggleState (true, juce::dontSendNotification);
                if (wasOn) { saveGenSettings(); repaint(); }   // just choosing what to edit: the song keeps playing
                else regenerate (false);
                return;
            }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (viewDrag != ViewDrag::none) { viewDrag = ViewDrag::none; return; }
        // a click (not a drag) in the notes picture: the cursor goes there, and playing jumps there
        if (jamMode || dragging || gridClick || e.getDistanceFromDragStart() > 6 || current == nullptr || current->length <= 0.0) return;   // the jam keeps its own time
        auto lanes = rollLanes();
        if (genMode) lanes = rollRect.reduced (8).removeFromTop (16).withLeft (lanes.getX());   // the lanes edit the grid
        if (! lanes.contains (e.getMouseDownPosition())) return;
        cursorSec = juce::jlimit (0.0, current->length, secAt ((float) e.getMouseDownX(), lanes));
        if (proc.groovePlayer.nowPlaying() == current.get()) proc.groovePlayer.seek (cursorSec);
        repaint (rollRect);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (viewDrag != ViewDrag::none)
        {
            const auto lanes = rollLanes();
            const auto bar = scrollBarRect();
            const double span = dragTo - dragFrom;
            switch (viewDrag)
            {
                case ViewDrag::pan:  setView (dragFrom - (double) e.getDistanceFromDragStartX() / juce::jmax (1, lanes.getWidth()) * span, span); break;
                case ViewDrag::zoom:
                {
                    const double ns = juce::jlimit (minSpan(), 1.0, span * std::exp (e.getDistanceFromDragStartY() * 0.01));
                    const double at = (double) (e.getMouseDownX() - lanes.getX()) / juce::jmax (1, lanes.getWidth());
                    setView (dragFrom + at * span - at * ns, ns);
                    break;
                }
                case ViewDrag::bar:  setView (dragFrom + (double) e.getDistanceFromDragStartX() / juce::jmax (1, bar.getWidth()), span); break;
                case ViewDrag::barStart:
                {
                    const double f = juce::jlimit (0.0, dragTo - minSpan(), dragFrom + (double) e.getDistanceFromDragStartX() / juce::jmax (1, bar.getWidth()));
                    setView (f, dragTo - f);
                    break;
                }
                case ViewDrag::barEnd:
                {
                    const double t = juce::jlimit (dragFrom + minSpan(), 1.0, dragTo + (double) e.getDistanceFromDragStartX() / juce::jmax (1, bar.getWidth()));
                    setView (dragFrom, t - dragFrom);
                    break;
                }
                case ViewDrag::none: break;
            }
            return;
        }
        // drag the selected groove out of the picture, into the DAW (not the jam's: keep it, then open it in the generator)
        if (gridClick || jamMode) return;
        if (rollRect.contains (e.getMouseDownPosition()) && e.getDistanceFromDragStart() > 6 && ! dragging)
            if (auto f = heardOnly (currentFile()); f.existsAsFile())
            {
                dragging = true;
                juce::DragAndDropContainer::performExternalDragDropOfFiles ({ GrooveDragHandle::dragAddress (f) }, false, this,
                                                                           [this] { dragging = false; });
            }
    }

private:
    void saveGroove()
    {
        const auto f = currentFile();
        if (! f.existsAsFile()) return;
        const juce::File start (settings->getValue ("saveFolder", juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName()));
        chooser = std::make_unique<juce::FileChooser> ("Save groove as MIDI", start.getChildFile (f.getFileName()), "*.mid");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, f] (const juce::FileChooser& fc)
                              {
                                  auto dest = fc.getResult();
                                  if (dest == juce::File()) return;
                                  if (! dest.hasFileExtension ("mid;midi")) dest = dest.withFileExtension ("mid");
                                  settings->setValue ("saveFolder", dest.getParentDirectory().getFullPathName());
                                  settings->saveIfNeeded();
                                  savedMessage = f.copyFileTo (dest) ? "Saved " + dest.getFullPathName()
                                                                     : "Could not save to " + dest.getFullPathName();
                                  repaint();
                              });
    }

    // ---------------------------------------------------------------- beat generator
    juce::File currentFile() const { return genMode ? genFile : selectedFile(); }

    static void setupCombo (juce::ComboBox& b, const juce::StringArray& items)
    {
        for (int i = 0; i < items.size(); ++i) b.addItem (items[i], i + 1);
    }

    void setupGenerator()
    {
        for (auto* b : { &filesTab, &genTab, &jamTab })
        {
            b->setRadioGroupId (77);
            b->setClickingTogglesState (true);
            addAndMakeVisible (b);
        }
        filesTab.onClick = [this] { if (filesTab.getToggleState()) setMode (false); };
        genTab.onClick   = [this] { if (genTab.getToggleState()) setMode (true); };
        jamTab.setTooltip ("Jam: play your guitar and the drummer plays along (it finds your tempo and time signature)");
        jamTab.onClick   = [this] { if (jamTab.getToggleState()) setJam(); };
        jamView = std::make_unique<JamView> (proc, *settings);
        addChildComponent (*jamView);
        jamView->onOpen = [this] (const jam::Kept& k)
        {
            // the kept groove in the generator, on its own (not the song), at its tempo, playing
            leaveJam();
            gen = k.set;
            songOn.setToggleState (false, juce::dontSendNotification);
            ownTempo.setToggleState (true, juce::dontSendNotification);
            tempo.setValue (k.bpm, juce::dontSendNotification);
            updateTempoEnabled();
            genTab.setToggleState (true, juce::dontSendNotification);
            setMode (true);
            showGenSettings();
            regenerate (true);
        };
        jamView->onAddToSong = [this] (const jam::Kept& k)
        {
            leaveJam();
            if (song.empty())
            {
                ownTempo.setToggleState (true, juce::dontSendNotification);
                tempo.setValue (k.bpm, juce::dontSendNotification);
                updateTempoEnabled();
            }
            const int at = songSel < 0 ? (int) song.size() : songSel + 1;
            song.insert (song.begin() + at, k.set);
            songSel = at;
            gen = k.set;
            songOn.setToggleState (true, juce::dontSendNotification);
            genTab.setToggleState (true, juce::dontSendNotification);
            setMode (true);
            showGenSettings();
            regenerate (true);
        };

        // your own styles (the step editor) are a user setting, like the last generator settings
        beatgen::userStylesFromText (settings->getValue ("userStyles").toStdString());
        const auto& st = beatgen::styles();
        fillStyleBox();
        for (int b : kBarChoices) barsBox.addItem (juce::String (b) + (b == 1 ? " bar" : " bars"), b);
        setupCombo (fillBox, { "No fills", "Fill every bar", "Fill every 2 bars", "Fill every 4 bars", "Fill every 8 bars" });
        setupCombo (fillLenBox, { "1 beat", "2 beats", "Whole bar", "Pickup (the and of 4)", "One hit" });
        for (int i = 0; i < beatgen::kNumStops; ++i) stopsBox.addItem (beatgen::stopsName (i), i + 1);
        stopsBox.setTooltip ("Where the band breaks the groove: a build-up (louder, a snare build, a cymbal swell), a stop at the end "
                             "(one hit, the crash grabbed, a pickup), stop-time (a hit on every 1), band hits, or pushes (the crash on "
                             "the last \"and\" before every 4th bar). In a song, a section before a chorus builds up by itself");
        for (int i = 0; i < 4; ++i) timeFeelBox.addItem (beatgen::feelName (i), i + 1);
        {
            // polyrhythms: in three groups, as they work differently
            const auto& pr = beatgen::polyrhythms();
            polyBox.addItem ("No polyrhythm", 1);
            const char* heads[] { "Tuplets: n even strokes over m beats", "Groupings: accents running across the bar line",
                                  "Polymeter: the drum's own bar, sliding against the others" };
            for (int kind = 0; kind < 3; ++kind)
            {
                polyBox.addSectionHeading (heads[kind]);
                for (int i = 1; i < (int) pr.size(); ++i)
                    if (pr[(size_t) i].kind == kind) polyBox.addItem (pr[(size_t) i].name, i + 1);
            }
            polyBox.setTooltip ("A cross-rhythm: one drum plays against the style while the rest keeps time. Tuplets (3 over 4, "
                                "5 over 4 ...) spread their strokes evenly, off the grid; groupings put an accent every 3, 5 or 7 "
                                "steps until it comes round to the 1 again; a polymeter loops the drum's own part in a shorter bar");
            for (int v = 0; v < beatgen::kNumPolyVoices; ++v) polyVoiceBox.addItem (juce::String ("on: ") + beatgen::polyVoiceName (v), v + 1);
            polyVoiceBox.setTooltip ("Which drum plays the polyrhythm (its usual part makes way)");
        }
        for (int i = 0; i < 5; ++i) crescBox.addItem (beatgen::crescendoName (kCresc[i]), i + 1);
        crescBox.setTooltip ("Over this groove (or song section): play gradually harder, or gradually softer");
        timeFeelBox.setTooltip ("Where the drums sit against the beat: laid back (the snare a little late, hip hop, soul, reggae), "
                            "pushed (on top of the beat, punk, thrash), on the grid, or what the style usually does");
        followButton.getProperties().set ("noLed", true);
        followButton.setTooltip ("The kick plays where the band plays: take the rhythm from a bass or guitar MIDI file, or "
                                 "listen to it on PercForge's Trigger input while your song plays");
        followButton.onClick = [this] { followMenu(); };
        perDrum.setTooltip ("Dragging gives a MIDI file with one track per drum (kick, snare, hi-hat, toms, cymbals...), "
                            "so each lands on its own track");
        perDrum.setToggleState (settings->getBoolValue ("genPerDrum", false), juce::dontSendNotification);
        perDrum.onClick = [this] { settings->setValue ("genPerDrum", perDrum.getToggleState()); regenerate (false); };
        addAndMakeVisible (sayButton);
        sayButton.setTooltip ("Show how the beat is spoken in konnakol (South Indian rhythm syllables: Ta Ka Di Mi, Ta Ki Ta ...) "
                              "under the notes; the syllable being played lights up. Say it along to feel the groupings.");
        sayButton.setToggleState (settings->getBoolValue ("showKonnakol", true), juce::dontSendNotification);
        sayButton.onClick = [this] { settings->setValue ("showKonnakol", sayButton.getToggleState()); repaint (rollRect); };
        speakButton.setColour (juce::ToggleButton::textColourId, Colours::text);
        speakButton.setTooltip ("A voice says the konnakol syllables with the groove (konnakol styles)");
        speakButton.setToggleState (settings->getBoolValue ("speakKonnakol", false), juce::dontSendNotification);
        proc.speakLevel.store (speakButton.getToggleState() && sayButton.getToggleState() ? 0.7f : 0.0f);
        if (speakButton.getToggleState() && sayButton.getToggleState()) proc.wantVoice();
        speakButton.onClick = [this]
        {
            settings->setValue ("speakKonnakol", speakButton.getToggleState());
            proc.speakLevel.store (speakButton.getToggleState() ? 0.7f : 0.0f);
        };
        addAndMakeVisible (speakButton);
        loadFollow();
        dynamicsButton.setTooltip ("Each part at its own level: the verse softer, intro and bridge a little, the chorus full");
        setupCombo (feelBox, { "Auto", "Straight", "Triplets" });
        for (int i = 0; i < beatgen::kNumParts; ++i) partBox.addItem (beatgen::partName (i), i + 1);
        partBox.setTooltip ("Which part of a song this is, played in the chosen style: Intro (the drums come in), Verse "
                            "(closed hats, a fill at the end), Chorus (open hats, crashes), Bridge (half-time on the ride), "
                            "Breakdown (half-time, crashes on the beats), Outro (a fill, then one last hit), Count-in (sticks)");
        wholeSong.setTooltip ("Make a whole song from this style: count-in, intro, verse, chorus, verse, chorus, bridge, "
                              "chorus, outro. Then change any section");
        wholeSong.getProperties().set ("noLed", true);
        wholeSong.onClick = [this] { makeWholeSong(); };
        setupCombo (sameBox, { "New every bar", "For 2 bars", "For 4 bars", "For 8 bars", "Whole groove" });
        setupCombo (varyBox, { "None", "Every 2nd bar", "Every 4th bar", "Every 8th bar" });
        feelBox.setTooltip ("Fills in sixteenths and eighths (Straight), in triplets over the beat (Triplets), or now and then "
                            "triplets (Auto). Triplet styles always fill in their own triplets");
        sameBox.setTooltip ("How long one roll of the dice lasts: the variation (extra kicks, ghost notes, open hats...) "
                            "repeats for this many bars, so the groove stays a groove. \"New every bar\" = every bar different");
        varyBox.setTooltip ("A little extra on top of the groove every Nth bar (the end of a phrase), with its own dice");
        for (int c = 0; c < beatgen::kNumCymbals; ++c) cymBox.addItem (beatgen::cymbalName (c), c + 1);
        styleBox.setTooltip ("The basic pattern");
        barsBox.setTooltip ("How long the groove is");
        fillBox.setTooltip ("A fill at the end of every Nth bar, then a crash");
        fillLenBox.setTooltip ("How long each fill is: a pickup is just the last eighth, one hit = a single big snare before the crash");
        cymBox.setTooltip ("What plays the time: hi-hat, ride, crash, china... (\"Style's own\" = what the style uses)");
        crashStart.setTooltip ("A crash on the very first beat");
        setupCombo (eachLoop, { "Same every loop", "New variation every loop", "Surprise me every loop" });
        eachLoop.setTooltip ("While it loops: play the same, a new variation every pass (new fills, ghost notes...), or a new "
                             "style every pass (\"Surprise me\", the length stays: 4 bars = a new style every 4 bars). "
                             "Dragging takes the pass you are hearing");
        eachLoop.setSelectedId (juce::jlimit (0, 2, settings->getIntValue ("genEachLoop", settings->getBoolValue ("genEveryLoop", true) ? 1 : 0)) + 1,
                                juce::dontSendNotification);
        eachLoop.onChange = [this] { settings->setValue ("genEachLoop", eachLoop.getSelectedId() - 1); settings->saveIfNeeded(); dropQueued(); updateQueue(); };

        // the song: sections one after the other
        song = beatgen::songFromText (settings->getValue ("genSong").toStdString());
        songSel = song.empty() ? -1 : juce::jlimit (0, (int) song.size() - 1, settings->getIntValue ("genSongSel", 0));
        songOn.setToggleState (! song.empty() && settings->getBoolValue ("genSongOn", false), juce::dontSendNotification);
        songOn.setColour (juce::ToggleButton::textColourId, Colours::dimText);
        songOn.setTooltip ("Play (and drag) the whole song: all sections below one after the other. Off: just the settings above");
        songOn.onClick = [this]
        {
            if (songOn.getToggleState() && song.empty()) { songOn.setToggleState (false, juce::dontSendNotification); return; }
            if (songOn.getToggleState() && songSel >= 0) { gen = song[(size_t) songSel]; showGenSettings(); }
            resized();
            regenerate (false);
        };
        addSection.setTooltip ("Add the settings above as a new section after the selected one. Then change them: that edits the new section");
        removeSection.setTooltip ("Remove the selected section");
        moveLeft.setTooltip ("Move the selected section earlier");
        moveRight.setTooltip ("Move the selected section later");
        clearSong.setTooltip ("Remove all sections");
        for (auto* b : { &addSection, &removeSection, &moveLeft, &moveRight, &clearSong }) b->getProperties().set ("noLed", true);
        addSection.onClick = [this]
        {
            const int at = songSel < 0 ? (int) song.size() : songSel + 1;
            song.insert (song.begin() + at, gen);
            songSel = at;
            songOn.setToggleState (true, juce::dontSendNotification);
            regenerate (false);
        };
        removeSection.onClick = [this]
        {
            if (songSel < 0) return;
            song.erase (song.begin() + songSel);
            songSel = song.empty() ? -1 : juce::jmin (songSel, (int) song.size() - 1);
            if (song.empty()) songOn.setToggleState (false, juce::dontSendNotification);
            else { gen = song[(size_t) songSel]; showGenSettings(); }
            regenerate (false);
        };
        moveLeft.onClick = [this]  { moveSection (-1); };
        moveRight.onClick = [this] { moveSection (1); };
        clearSong.onClick = [this]
        {
            song.clear();
            songSel = -1;
            songOn.setToggleState (false, juce::dontSendNotification);
            regenerate (false);
        };
        ownTempo.setTooltip ("Off: the groove follows the song's tempo. On: your own tempo, e.g. a double-time blast over a slower song. "
                             "The dragged MIDI is written in the song's tempo, so it plays at this speed in the song");
        ownTempo.setColour (juce::ToggleButton::textColourId, Colours::dimText);
        tempo.setSliderStyle (juce::Slider::LinearHorizontal);
        tempo.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 18);
        tempo.setColour (juce::Slider::trackColourId, Colours::accent);
        tempo.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        tempo.setRange (40.0, 320.0, 1.0);
        tempo.setTextValueSuffix (" BPM");
        tempo.setTooltip ("The groove's own tempo (switch on \"Own tempo\")");
        crashStart.setColour (juce::ToggleButton::textColourId, Colours::dimText);
        for (auto* k : { &variation, &swing })
        {
            k->setSliderStyle (juce::Slider::LinearHorizontal);
            k->setTextBoxStyle (juce::Slider::TextBoxRight, false, 50, 18);
            k->setColour (juce::Slider::trackColourId, Colours::accent);
            k->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            k->setColour (juce::Slider::rotarySliderFillColourId, Colours::accent);
            k->setRange (0.0, 100.0, 1.0);
            k->setTextValueSuffix (" %");
        }
        variation.setTooltip ("0 = the plain pattern. More = extra kicks, ghost notes, open hats, rolls (how long one roll lasts: "
                              "Same groove)");
        swing.setTooltip ("Swings the off sixteenths (100 % = triplet feel). Triplet styles are already swung");
        newButton.setTooltip ("Roll the dice: the same settings, new variation and fills");
        surpriseButton.setTooltip ("Something really different: any style, a song part, a new drummer character, fills, tempo, sometimes stops or a polyrhythm");
        for (auto* b : { &newButton, &surpriseButton }) b->getProperties().set ("noLed", true);

        // the last settings (a user setting, like the MIDI folder)
        gen.style = settings->getIntValue ("genStyle", 0);
        if (gen.style == beatgen::kEditStyle || (! beatgen::isUserStyle (gen.style) && gen.style >= (int) st.size())) gen.style = 0;
        gen.bars = settings->getIntValue ("genBars", 4);
        gen.fillEvery = settings->getIntValue ("genFillEvery", 4);
        gen.fillLength = settings->getIntValue ("genFillLength", 1);
        gen.stops = settings->getIntValue ("genStops", 0);
        gen.feel = settings->getIntValue ("genFeel", 0);
        gen.follow = settings->getBoolValue ("genFollowOn", false);
        gen.dynamics = settings->getBoolValue ("genDynamics", true);
        gen.live = settings->getBoolValue ("genLive", true);
        gen.crescendo = (float) settings->getDoubleValue ("genCresc", 0.0);
        gen.variation = (float) settings->getDoubleValue ("genVariation", 0.3);
        gen.swing = (float) settings->getDoubleValue ("genSwing", beatgen::styleOf (gen.style).swing);
        gen.cymbal = settings->getIntValue ("genCymbal", 0);
        gen.crashStart = settings->getBoolValue ("genCrash", true);
        gen.seed = (uint32_t) settings->getIntValue ("genSeed", 1);
        gen.diceEvery = settings->getIntValue ("genDiceEvery", 4);
        gen.varyEvery = settings->getIntValue ("genVaryEvery", 4);
        gen.fillFeel = settings->getIntValue ("genFillFeel", 0);
        gen.part = juce::jlimit (0, beatgen::kNumParts - 1, settings->getIntValue ("genPart", 0));
        gen.loud = (float) settings->getDoubleValue ("genLoud", 0.0);
        gen.ghosts = (float) settings->getDoubleValue ("genGhosts", -1.0);
        gen.cymbals = (float) settings->getDoubleValue ("genCymbals", -1.0);
        gen.push = (float) settings->getDoubleValue ("genPush", 0.0);
        gen.loose = (float) settings->getDoubleValue ("genLoose", 0.0);
        gen.hats = (float) settings->getDoubleValue ("genHats", 0.0);
        ownTempo.setToggleState (settings->getBoolValue ("genOwnTempo", false), juce::dontSendNotification);
        tempo.setValue (settings->getDoubleValue ("genTempo", 120.0), juce::dontSendNotification);
        showGenSettings();

        auto changed = [this] { readGenSettings(); regenerate (true); };
        styleBox.onChange = [this]
        {
            // a new style brings its own swing
            gen.swing = beatgen::styleOf (juce::jmax (0, styleBox.getSelectedId() - 1)).swing;
            if (editing) hideEditor();   // a new style chosen: the edit is dropped
            swing.setValue (gen.swing * 100.0, juce::dontSendNotification);
            readGenSettings();
            regenerate (true);
        };
        for (auto* b : { &barsBox, &fillBox, &fillLenBox, &cymBox, &feelBox, &sameBox, &varyBox, &partBox, &stopsBox, &timeFeelBox, &crescBox, &polyBox, &polyVoiceBox }) b->onChange = changed;
        dynamicsButton.onClick = changed;
        liveButton.onClick = changed;
        liveButton.setTooltip ("Plays like a person: fills rush a touch, choruses push ahead, verses sit back, and the "
                               "playing breathes louder and softer over a song");
        crashStart.onClick = changed;
        ownTempo.onClick = [this] { updateTempoEnabled(); regenerate (false); };
        tempo.onDragEnd = [this] { regenerate (false); };
        tempo.onValueChange = [this] { if (! tempo.isMouseButtonDown()) regenerate (false); };
        updateTempoEnabled();
        variation.onDragEnd = changed;
        swing.onDragEnd = changed;
        variation.onValueChange = [this] { if (! variation.isMouseButtonDown()) { readGenSettings(); regenerate (true); } };
        swing.onValueChange = [this] { if (! swing.isMouseButtonDown()) { readGenSettings(); regenerate (true); } };
        newButton.onClick = [this] { gen.seed = (uint32_t) juce::Random::getSystemRandom().nextInt (1000000) + 1; regenerate (true); };
        surpriseButton.onClick = [this] { surprise(); };
        for (auto* b : { &undoButton, &redoButton, &favButton })
        {
            b->getProperties().set ("noLed", true);
            addChildComponent (b);
        }
        undoButton.setTooltip ("Back to the groove before (every Surprise me, dice and change is remembered)");
        redoButton.setTooltip ("Forward again");
        undoButton.onClick = [this] { stepHistory (-1); };
        redoButton.onClick = [this] { stepHistory (1); };
        favButton.setTooltip ("Keep the groove you hear as a favourite, or bring one back");
        favButton.onClick = [this] { favouritesMenu(); };
        updateUndo();

        for (juce::Component* c : genControls()) addChildComponent (c);
        setupCharacter();
        addChildComponent (stepEditor);
        editSteps.getProperties().set ("noLed", true);
        editSteps.setTooltip ("Edit the style's pattern step by step, and save it as your own style");
        editSteps.onClick = [this] { if (editing) closeEditor (false); else openEditor(); };
        stepEditor.onChange = [this] (const StepEditor::Lines& lines)
        {
            beatgen::editedStyle() = beatgen::makeUserStyle (stepEditor.styleName().toStdString(), stepEditor.baseStyle(), lines);
            gen.style = beatgen::kEditStyle;
            regenerate (true);
        };
        stepEditor.onSave = [this] (const juce::String& name, const StepEditor::Lines& lines)
        {
            auto& u = beatgen::userStyles();
            auto made = beatgen::makeUserStyle (name.toStdString(), stepEditor.baseStyle(), lines);
            // saving your own style under its own name changes it; any other name makes a new one
            int idx = editOrigin - beatgen::kUserStyleBase;
            if (! (editOrigin >= beatgen::kUserStyleBase && idx < (int) u.size() && u[(size_t) idx] != nullptr && u[(size_t) idx]->name == made->name))
            {
                idx = (int) u.size();
                u.push_back (nullptr);
            }
            u[(size_t) idx] = std::move (made);
            saveUserStyles();
            editOrigin = beatgen::kUserStyleBase + idx;
            closeEditor (true);
        };
        stepEditor.onDelete = [this]
        {
            auto& u = beatgen::userStyles();
            const int idx = editOrigin - beatgen::kUserStyleBase;
            if (idx >= 0 && idx < (int) u.size()) u[(size_t) idx] = nullptr;   // an empty place: the others keep their numbers
            saveUserStyles();
            editOrigin = stepEditor.baseStyle();
            closeEditor (true);
        };
        stepEditor.onDone = [this] { closeEditor (false); };
        const bool startGen = settings->getBoolValue ("genMode", files.isEmpty());
        (startGen ? genTab : filesTab).setToggleState (true, juce::dontSendNotification);
        genMode = startGen;
        if (proc.jam.listening.load())   // jamming with the window closed: back on the Jam tab
        {
            jamTab.setToggleState (true, juce::dontSendNotification);
            genMode = false;
            jamMode = true;
            current = proc.jam.current;
            showMode();
            return;
        }
        if (auto playing = proc.playingGroove())
            adopt (playing);   // it kept playing with the window closed: show it, don't restart it
        else if (genMode)
            regenerate (false);
        showMode();
    }

    void adopt (std::shared_ptr<perc::GrooveSeq> playing)
    {
        current = playing;
        if (! genMode) return;
        genBpm = playing->bpm;
        genHostBpm = proc.hostBpm.load();
        if (std::abs (genBpm - tempo.getValue()) > 0.01 && ownTempo.getToggleState())
            tempo.setValue (genBpm, juce::dontSendNotification);
        writeGenFile (playingSong() ? beatgen::generateSong (song) : beatgen::generate (gen));
    }

    std::vector<juce::Component*> genControls()
    {
        return { &styleBox, &editSteps, &partBox, &wholeSong, &barsBox, &fillBox, &fillLenBox, &feelBox, &sameBox, &varyBox, &cymBox, &crashStart, &variation, &swing, &newButton, &surpriseButton, &stopsBox, &dynamicsButton, &liveButton, &crescBox, &timeFeelBox, &followButton, &perDrum, &polyBox, &polyVoiceBox,
                 &ownTempo, &tempo, &eachLoop, &songOn, &addSection, &removeSection, &moveLeft, &moveRight, &clearSong,
                 &undoButton, &redoButton, &favButton };
    }

    void layoutGenerator (juce::Rectangle<int> r)
    {
        if (genView != 2) { layoutCharacter (r); return; }
        editingRect = {};
        genLabels.clear();
        auto cell = [this] (juce::Rectangle<int>& row, int w, const juce::String& label, juce::Component& c)
        {
            auto a = row.removeFromLeft (w);
            row.removeFromLeft (10);
            genLabels.push_back ({ a.removeFromTop (14), label });
            c.setBounds (a.removeFromTop (28));
        };
        // flexible cells share what the fixed ones leave (the window can be narrow)
        auto rowCells = [&] (std::initializer_list<std::tuple<int, const char*, juce::Component*>> cells)
        {
            auto row = r.removeFromTop (44);
            int fixed = 0, flex = 0;
            for (const auto& [w, label, c] : cells) { if (w > 0) fixed += w; else ++flex; fixed += 10; }
            const int flexW = flex > 0 ? juce::jmax (60, (row.getWidth() - fixed) / flex) : 0;
            for (const auto& [w, label, c] : cells) cell (row, w > 0 ? w : flexW, label, *c);
        };
        rowCells ({ { 0, "STYLE", &styleBox }, { 112, "PART", &partBox }, { 90, "LENGTH", &barsBox }, { 140, "FILLS", &fillBox }, { 90, "FILL LENGTH", &fillLenBox },
                    { 92, "FILL FEEL", &feelBox }, { 110, " ", &crashStart } });
        r.removeFromTop (8);
        rowCells ({ { 120, "CYMBAL", &cymBox }, { 0, "VARIATION", &variation }, { 118, "SAME GROOVE", &sameBox },
                    { 124, "VARIATION BAR", &varyBox }, { 0, "SWING", &swing }, { 90, "TEMPO", &ownTempo }, { 0, " ", &tempo } });
        r.removeFromTop (10);
        auto row3 = r.removeFromTop (30);
        newButton.setBounds (row3.removeFromLeft (150).reduced (0, 1));
        row3.removeFromLeft (8);
        surpriseButton.setBounds (row3.removeFromLeft (120).reduced (0, 1));
        row3.removeFromLeft (12);
        eachLoop.setBounds (row3.removeFromLeft (220).reduced (0, 1));
        row3.removeFromLeft (12);
        editSteps.setBounds (row3.removeFromLeft (110).reduced (0, 1));
        row3.removeFromLeft (12);
        stopsBox.setBounds (row3.removeFromLeft (170).reduced (0, 1));
        r.removeFromTop (8);
        auto row35 = r.removeFromTop (28);
        timeFeelBox.setBounds (row35.removeFromLeft (180).reduced (0, 1));
        row35.removeFromLeft (10);
        crescBox.setBounds (row35.removeFromLeft (175).reduced (0, 1));
        row35.removeFromLeft (10);
        followButton.setBounds (row35.removeFromLeft (200).reduced (0, 1));
        perDrum.setBounds (row35.removeFromRight (205));
        followRect = row35.withTrimmedLeft (8);
        r.removeFromTop (8);
        auto row36 = r.removeFromTop (26);
        polyBox.setBounds (row36.removeFromLeft (260).reduced (0, 1));
        row36.removeFromLeft (10);
        polyVoiceBox.setBounds (row36.removeFromLeft (190).reduced (0, 1));
        row36.removeFromLeft (12);
        undoButton.setBounds (row36.removeFromLeft (56).reduced (0, 1));
        redoButton.setBounds (row36.removeFromLeft (56).reduced (0, 1));
        row36.removeFromLeft (6);
        favButton.setBounds (row36.removeFromLeft (100).reduced (0, 1));
        r.removeFromTop (8);
        layoutSongRows (r);
    }

    // the song's rows (under every view of the generator)
    void layoutSongRows (juce::Rectangle<int>& r)
    {
        auto row4 = r.removeFromTop (26);
        // everything in one row; on a narrow window the buttons shrink (the tick boxes keep room for their words)
        const std::pair<juce::Component*, int> cells[] { { &songOn, 118 }, { &addSection, 112 }, { &removeSection, 74 },
                                                          { &moveLeft, 32 }, { &moveRight, 32 }, { &clearSong, 64 },
                                                          { &wholeSong, 146 }, { &dynamicsButton, 124 }, { &liveButton, 112 } };
        int want = 0, squeezable = 0;
        for (const auto& [c, w] : cells) { want += w + 6; if (c != &songOn && c != &dynamicsButton && c != &liveButton) squeezable += w; }
        const float squeeze = want <= row4.getWidth() ? 1.0f
                            : juce::jmax (0.55f, 1.0f - (float) (want - row4.getWidth()) / (float) juce::jmax (1, squeezable));
        for (const auto& [c, w] : cells)
        {
            const bool tick = c == &songOn || c == &dynamicsButton || c == &liveButton;
            auto a = row4.removeFromLeft (tick ? w : juce::roundToInt ((float) w * squeeze));
            c->setBounds (tick ? a : a.reduced (0, 1));
            row4.removeFromLeft (6);
        }
        songHint = row4;
        r.removeFromTop (6);
        songRect = r.removeFromTop (34);
    }

    void updateTempoEnabled()
    {
        tempo.setEnabled (ownTempo.getToggleState());
        tempo.setAlpha (ownTempo.getToggleState() ? 1.0f : 0.45f);
    }

    // the Jam tab: the drummer listens and plays along; the preview stops (the jam uses the same player)
    void setJam()
    {
        dropQueued();
        proc.groovePlayer.stop();
        genMode = false;
        jamMode = true;
        current = proc.jam.current;
        savedMessage.clear();
        resized();
        repaint();
    }
    void leaveJam()
    {
        if (! jamMode) return;
        jamMode = false;
        proc.jam.setListening (false, proc.groovePlayer);
    }

    void setMode (bool generator)
    {
        leaveJam();
        genMode = generator;
        settings->setValue ("genMode", generator);
        settings->saveIfNeeded();
        savedMessage.clear();
        if (genMode) regenerate (false);
        else select (list.getSelectedRow());
        resized();
        repaint();
    }

    void showMode()
    {
        for (auto* c : genControls()) c->setVisible (genMode && inView (c));
        for (auto* c : charControls()) c->setVisible (genMode && inView (c));
        moreButton.setVisible (genMode);
        stepEditor.setVisible (genMode && editing);
        sayButton.setVisible (false);     // the 3D kit's Konnakol / Out loud buttons switch these
        speakButton.setVisible (false);
        bigButton.setVisible (! editing);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &list, &filter, &openButton, &revealButton, &autoPlay })
            c->setVisible (! genMode && ! jamMode);
        if (jamView != nullptr) jamView->setVisible (jamMode);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &playButton, &loopButton, &dragHandle, &saveButton })
            c->setVisible (! jamMode);
        dragHandle.repaint();
    }

    void showGenSettings()
    {
        styleBox.setSelectedId ((gen.style == beatgen::kEditStyle ? editOrigin : gen.style) + 1, juce::dontSendNotification);
        int bars = kBarChoices[0];
        for (int b : kBarChoices) if (b <= gen.bars) bars = b;
        barsBox.setSelectedId (bars, juce::dontSendNotification);
        const int fe[] { 0, 1, 2, 4, 8 };
        int fi = 0;
        for (int i = 0; i < 5; ++i) if (fe[i] == gen.fillEvery) fi = i;
        fillBox.setSelectedId (fi + 1, juce::dontSendNotification);
        fillLenBox.setSelectedId (juce::jlimit (0, 4, gen.fillLength) + 1, juce::dontSendNotification);
        stopsBox.setSelectedId (juce::jlimit (0, beatgen::kNumStops - 1, gen.stops) + 1, juce::dontSendNotification);
        dynamicsButton.setToggleState (gen.dynamics, juce::dontSendNotification);
        liveButton.setToggleState (gen.live, juce::dontSendNotification);
        timeFeelBox.setSelectedId (juce::jlimit (0, 3, gen.feel) + 1, juce::dontSendNotification);
        polyBox.setSelectedId (gen.poly + 1, juce::dontSendNotification);
        polyVoiceBox.setSelectedId (gen.polyVoice + 1, juce::dontSendNotification);
        polyVoiceBox.setEnabled (gen.poly > 0);
        {
            int best = 0;
            for (int i = 0; i < 5; ++i) if (std::abs (kCresc[i] - gen.crescendo) < std::abs (kCresc[best] - gen.crescendo)) best = i;
            crescBox.setSelectedId (best + 1, juce::dontSendNotification);
        }
        updateFollowButton();
        cymBox.setSelectedId (juce::jlimit (0, beatgen::kNumCymbals - 1, gen.cymbal) + 1, juce::dontSendNotification);
        crashStart.setToggleState (gen.crashStart, juce::dontSendNotification);
        variation.setValue (gen.variation * 100.0, juce::dontSendNotification);
        swing.setValue (juce::jmax (0.0f, gen.swing) * 100.0, juce::dontSendNotification);
        feelBox.setSelectedId (juce::jlimit (0, 2, gen.fillFeel) + 1, juce::dontSendNotification);
        partBox.setSelectedId (juce::jlimit (0, beatgen::kNumParts - 1, gen.part) + 1, juce::dontSendNotification);
        int di = 0;
        for (int i = 0; i < 5; ++i) if (kDice[i] == gen.diceEvery) di = i;
        sameBox.setSelectedId (di + 1, juce::dontSendNotification);
        int vi = 0;
        for (int i = 0; i < 4; ++i) if (kVary[i] == gen.varyEvery) vi = i;
        varyBox.setSelectedId (vi + 1, juce::dontSendNotification);
        showCharacter();
    }
    static constexpr int kDice[5] { 1, 2, 4, 8, 0 };   // "same groove" choices -> diceEvery
    static constexpr int kVary[4] { 0, 2, 4, 8 };      // "variation bar" choices -> varyEvery

    void readGenSettings()
    {
        const int fe[] { 0, 1, 2, 4, 8 };
        if (! editing) gen.style = juce::jmax (0, styleBox.getSelectedId() - 1);   // while editing it is the edited pattern
        gen.bars = juce::jmax (1, barsBox.getSelectedId());
        gen.fillEvery = fe[juce::jlimit (0, 4, fillBox.getSelectedId() - 1)];
        gen.fillLength = juce::jlimit (0, 4, fillLenBox.getSelectedId() - 1);
        gen.stops = juce::jlimit (0, beatgen::kNumStops - 1, stopsBox.getSelectedId() - 1);
        gen.dynamics = dynamicsButton.getToggleState();
        gen.live = liveButton.getToggleState();
        gen.feel = juce::jlimit (0, 3, timeFeelBox.getSelectedId() - 1);
        gen.poly = juce::jlimit (0, (int) beatgen::polyrhythms().size() - 1, polyBox.getSelectedId() - 1);
        gen.polyVoice = juce::jlimit (0, beatgen::kNumPolyVoices - 1, polyVoiceBox.getSelectedId() - 1);
        polyVoiceBox.setEnabled (gen.poly > 0);
        gen.crescendo = kCresc[juce::jlimit (0, 4, crescBox.getSelectedId() - 1)];
        gen.cymbal = juce::jmax (0, cymBox.getSelectedId() - 1);
        gen.crashStart = crashStart.getToggleState();
        gen.variation = (float) variation.getValue() / 100.0f;
        gen.swing = (float) swing.getValue() / 100.0f;
        gen.fillFeel = juce::jlimit (0, 2, feelBox.getSelectedId() - 1);
        gen.part = juce::jlimit (0, beatgen::kNumParts - 1, partBox.getSelectedId() - 1);
        gen.diceEvery = kDice[juce::jlimit (0, 4, sameBox.getSelectedId() - 1)];
        gen.varyEvery = kVary[juce::jlimit (0, 3, varyBox.getSelectedId() - 1)];
    }

    // "Surprise me": really something else. A style from anywhere (a third of the time from the same family), a song
    // part, the drummer's character (ghosts, cymbals, loud, push, loose, hats), fills, now and then stops or a
    // polyrhythm. keepLength for "every loop" (the length and dice stay, so the loop keeps its shape).
    static beatgen::Settings surprised (beatgen::Settings s, bool keepLength)
    {
        using namespace beatgen;
        auto& r = juce::Random::getSystemRandom();
        auto chance = [&r] (float p) { return r.nextFloat() < p; };
        auto between = [&r] (float lo, float hi) { return lo + (hi - lo) * r.nextFloat(); };
        const auto& st = styles();
        const auto fam = familyOf (st[(size_t) baseStyleOf (s.style)]);
        const bool sameFamily = chance (0.33f);
        juce::Array<int> pick;
        for (int i = 0; i < (int) st.size(); ++i)
            if (i != s.style && ! st[(size_t) i].konnakol && (! sameFamily || familyOf (st[(size_t) i]) == fam)) pick.add (i);
        if (! pick.isEmpty()) s.style = pick[r.nextInt (pick.size())];
        else if (! st.empty()) s.style = r.nextInt ((int) st.size());

        // the part: mostly a groove, verse or chorus, sometimes an intro, bridge (half-time) or breakdown
        const int parts[] { kGroove, kGroove, kVerse, kChorus, kChorus, kIntro, kBridge, kBreakdown };
        s.part = parts[r.nextInt (8)];
        if (! keepLength)
        {
            const int barsPick[] { 2, 4, 4, 8, 8, 16 };
            s.bars = barsPick[r.nextInt (6)];
            const int dicePick[] { 1, 2, 4, 4, 8, 0 };
            s.diceEvery = dicePick[r.nextInt (6)];
            const int varyPick[] { 0, 2, 4, 4 };
            s.varyEvery = varyPick[r.nextInt (4)];
        }
        const int fillPick[] { 0, 2, 4, 4, 8 };
        s.fillEvery = juce::jmin (s.bars, fillPick[r.nextInt (5)]);
        s.fillLength = r.nextInt (5);
        s.fillFeel = r.nextInt (3);
        s.variation = between (0.1f, 0.9f);
        s.swing = chance (0.75f) ? -1.0f : between (0.0f, 0.6f);   // mostly the style's own swing
        // the drummer: each trait either as the style has it or pushed somewhere new
        s.ghosts = chance (0.4f) ? -1.0f : between (0.0f, 1.0f);
        s.cymbals = chance (0.4f) ? -1.0f : between (0.0f, 1.0f);
        s.loud = chance (0.3f) ? 0.0f : between (-0.8f, 0.9f);
        s.push = chance (0.4f) ? 0.0f : between (-0.8f, 0.8f);
        s.loose = chance (0.4f) ? 0.0f : between (-0.8f, 0.8f);
        s.hats = chance (0.4f) ? 0.0f : between (-0.9f, 0.9f);
        s.crescendo = chance (0.7f) ? 0.0f : between (-0.7f, 0.9f);
        s.stops = chance (0.75f) ? 0 : 1 + r.nextInt (5);
        s.poly = chance (0.75f) ? 0 : 1 + r.nextInt (juce::jmax (1, (int) polyrhythms().size() - 1));
        s.polyVoice = r.nextInt (juce::jmax (1, kNumPolyVoices));
        s.edits.clear();   // grid changes belong to the groove they were made on
        s.seed = (uint32_t) r.nextInt (1000000) + 1;
        return s;
    }

    // "Surprise me" picks a tempo too: around the new style's usual one (this switches on "Own tempo")
    static double surprisedTempo (const beatgen::Settings& s)
    {
        const double usual = beatgen::styleOf (s.style).bpm;
        return std::round (juce::jlimit (40.0, 320.0, usual * (0.85 + 0.3 * juce::Random::getSystemRandom().nextDouble())));
    }

    void surprise()
    {
        gen = surprised (gen, false);
        if (! playingSong())
        {
            ownTempo.setToggleState (true, juce::dontSendNotification);
            tempo.setValue (surprisedTempo (gen), juce::dontSendNotification);
            updateTempoEnabled();
        }
        showGenSettings();
        regenerate (true);
    }

    // a whole song from the current settings: each part with its usual length, all in this style
    void makeWholeSong()
    {
        using namespace beatgen;
        const std::pair<int, int> plan[] { { kCountIn, 1 }, { kIntro, 4 }, { kVerse, 8 }, { kChorus, 8 }, { kVerse, 8 },
                                           { kChorus, 8 }, { kBridge, 8 }, { kChorus, 8 }, { kOutro, 4 } };
        song.clear();
        uint32_t seed = gen.seed;
        for (const auto& [part, bars] : plan)
        {
            Settings x = gen;
            x.part = part;
            x.bars = bars;
            x.fillEvery = part == kChorus || part == kBridge ? 4 : gen.fillEvery;
            x.crashStart = part != kCountIn && part != kVerse && part != kBridge;
            x.seed = seed++;
            song.push_back (x);
        }
        songSel = 0;
        gen = song[0];   // the settings above show (and edit) the selected section
        showGenSettings();
        songOn.setToggleState (true, juce::dontSendNotification);
        regenerate (false);
    }

    void moveSection (int by)
    {
        const int to = songSel + by;
        if (songSel < 0 || to < 0 || to >= (int) song.size()) return;
        std::swap (song[(size_t) songSel], song[(size_t) to]);
        songSel = to;
        regenerate (false);
    }

    bool playingSong() const { return songOn.getToggleState() && ! song.empty(); }

    juce::String genInfo() const
    {
        if (current == nullptr) return {};
        const double host = proc.hostBpm.load();
        juce::String t = juce::String (current->bars) + (current->bars == 1 ? " bar, " : " bars, ") + juce::String (genBpm, 0) + " BPM";
        if (ownTempo.getToggleState())
            t << (host > 0.0 && std::abs (host - genBpm) > 0.01 ? " (your own; the song is " + juce::String (host, 0) + ")" : " (your own)");
        else
            t << (host > 0.0 ? " (the song's tempo)" : " (the style's usual tempo)");
        if (playingSong())
            t = "Song: " + juce::String ((int) song.size()) + (song.size() == 1 ? " section, " : " sections, ") + t;
        return t + ".   Drag this onto a track, or roll the dice until you like it.";
    }

    void saveGenSettings()
    {
        settings->setValue ("genStyle", gen.style);
        settings->setValue ("genBars", gen.bars);
        settings->setValue ("genFillEvery", gen.fillEvery);
        settings->setValue ("genFillLength", gen.fillLength);
        settings->setValue ("genStops", gen.stops);
        settings->setValue ("genDynamics", gen.dynamics);
        settings->setValue ("genLive", gen.live);
        settings->setValue ("genCresc", gen.crescendo);
        settings->setValue ("genFeel", gen.feel);
        settings->setValue ("genFollowOn", gen.follow);
        settings->setValue ("genVariation", gen.variation);
        settings->setValue ("genSwing", gen.swing);
        settings->setValue ("genCymbal", gen.cymbal);
        settings->setValue ("genCrash", gen.crashStart);
        settings->setValue ("genSeed", (int) gen.seed);
        settings->setValue ("genDiceEvery", gen.diceEvery);
        settings->setValue ("genVaryEvery", gen.varyEvery);
        settings->setValue ("genFillFeel", gen.fillFeel);
        settings->setValue ("genPart", gen.part);
        settings->setValue ("genLoud", gen.loud);
        settings->setValue ("genGhosts", gen.ghosts);
        settings->setValue ("genCymbals", gen.cymbals);
        settings->setValue ("genPush", gen.push);
        settings->setValue ("genLoose", gen.loose);
        settings->setValue ("genHats", gen.hats);
        settings->setValue ("genOwnTempo", ownTempo.getToggleState());
        settings->setValue ("genTempo", tempo.getValue());
        settings->setValue ("genSong", juce::String (beatgen::songToText (song)));
        settings->setValue ("genSongSel", songSel);
        settings->setValue ("genSongOn", songOn.getToggleState());
        settings->saveIfNeeded();
    }

    // builds the groove (or the song), writes it as a .mid (for dragging / saving) and plays it when asked
    void regenerate (bool playIt)
    {
        // with the song on, the settings above are the selected section's
        if (playingSong() && juce::isPositiveAndBelow (songSel, (int) song.size()))
            song[(size_t) songSel] = gen;
        saveGenSettings();

        const auto& style = beatgen::styleOf (playingSong() ? song[0].style : gen.style);
        if (! beatgen::isUserStyle (gen.style)) proc.jam.generatorStyle = gen.style;   // the jam plays it when it fits
        genHostBpm = proc.hostBpm.load();
        genBpm = ownTempo.getToggleState() ? tempo.getValue() : genHostBpm > 0.0 ? genHostBpm : (double) style.bpm;
        const auto hits = playingSong() ? beatgen::generateSong (song) : beatgen::generate (gen);
        auto seq = makeSeq (hits, playingSong() ? song : std::vector<beatgen::Settings> { gen }, genBpm);
        writeGenFile (hits);

        const bool wasOn = proc.groovePlayer.nowPlaying() != nullptr;
        current = seq;
        if (cursorSec >= current->length) cursorSec = 0.0;
        dropQueued();
        savedMessage.clear();
        if (playIt || wasOn)
        {
            proc.groovePlayer.setLoop (loopButton.getToggleState());
            proc.playGroove (current, cursorSec);
        }
        remember (playIt);
        dragHandle.repaint();
        repaint();
    }

    // ---- undo / redo: each groove made is remembered (a drag of a slider = one step: changes within 0.7 s join)
    GenState stateNow() const
    {
        GenState st { gen, ownTempo.getToggleState(), tempo.getValue(), {} };
        st.key = beatgen::songToText ({ gen }) + (st.own ? "|" + std::to_string ((int) st.bpm) : std::string ("|host"));
        return st;
    }
    void remember (bool newStep)
    {
        if (playingSong()) return;
        auto st = stateNow();
        if (juce::isPositiveAndBelow (historyPos, (int) history.size()) && history[(size_t) historyPos].key == st.key) return;
        const double now = juce::Time::getMillisecondCounterHiRes();
        history.resize ((size_t) (historyPos + 1));
        if (! newStep && ! history.empty() && now - lastRemember < 700.0) history.back() = st;
        else history.push_back (st);
        while (history.size() > 50) history.erase (history.begin());
        historyPos = (int) history.size() - 1;
        lastRemember = now;
        updateUndo();
    }
    void applyState (const GenState& st)
    {
        gen = st.set;
        ownTempo.setToggleState (st.own, juce::dontSendNotification);
        if (st.own) tempo.setValue (st.bpm, juce::dontSendNotification);
        updateTempoEnabled();
        showGenSettings();
        regenerate (true);
    }
    void stepHistory (int by)
    {
        const int to = historyPos + by;
        if (! juce::isPositiveAndBelow (to, (int) history.size())) return;
        historyPos = to;
        applyState (history[(size_t) to]);   // (regenerate finds it already there: no new step)
        updateUndo();
    }
    void updateUndo()
    {
        undoButton.setEnabled (historyPos > 0 && ! playingSong());
        redoButton.setEnabled (historyPos + 1 < (int) history.size() && ! playingSong());
    }

    // ---- favourites: grooves you keep ("bpm or host|name|groove text" lines in the user setting genFavs)
    struct Fav { bool own; double bpm; juce::String name; beatgen::Settings set; };
    std::vector<Fav> loadFavs() const
    {
        std::vector<Fav> out;
        for (const auto& line : juce::StringArray::fromLines (settings->getValue ("genFavs")))
        {
            juce::StringArray f;
            f.addTokens (line, "|", "");
            if (f.size() < 3) continue;
            const auto secs = beatgen::songFromText (line.fromFirstOccurrenceOf ("|", false, false).fromFirstOccurrenceOf ("|", false, false).toStdString());
            if (secs.empty()) continue;
            out.push_back ({ f[0] != "host", f[0].getDoubleValue(), f[1], secs[0] });
        }
        return out;
    }
    void saveFavs (const std::vector<Fav>& favs)
    {
        juce::StringArray lines;
        for (const auto& f : favs)
            lines.add ((f.own ? juce::String (f.bpm, 1) : juce::String ("host")) + "|" + f.name.removeCharacters ("|\n") + "|"
                       + juce::String (beatgen::songToText ({ f.set })));
        settings->setValue ("genFavs", lines.joinIntoString ("\n"));
        settings->saveIfNeeded();
    }
    void favouritesMenu()
    {
        auto favs = loadFavs();
        juce::PopupMenu m, forget;
        m.addItem (1, "Keep this groove");
        if (! favs.empty()) m.addSeparator();
        for (int i = 0; i < (int) favs.size(); ++i)
        {
            m.addItem (100 + i, favs[(size_t) i].name);
            forget.addItem (1000 + i, favs[(size_t) i].name);
        }
        if (! favs.empty()) { m.addSeparator(); m.addSubMenu ("Forget", forget); }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&favButton), [this, favs] (int r) mutable
        {
            if (r == 1)
            {
                const auto st = stateNow();
                const auto& style = beatgen::styleOf (gen.style);
                juce::String name = juce::String (style.name) + ", " + beatgen::partName (gen.part)
                                  + (st.own ? ", " + juce::String (juce::roundToInt (st.bpm)) + " BPM" : juce::String())
                                  + "  (" + juce::Time::getCurrentTime().formatted ("%d %b %H:%M") + ")";
                favs.push_back ({ st.own, st.bpm, name, gen });
                saveFavs (favs);
                savedMessage = "Kept: " + name;
                repaint();
            }
            else if (r >= 1000 && r - 1000 < (int) favs.size())
            {
                favs.erase (favs.begin() + (r - 1000));
                saveFavs (favs);
            }
            else if (r >= 100 && r - 100 < (int) favs.size())
            {
                const auto& f = favs[(size_t) (r - 100)];
                GenState st { f.set, f.own, f.bpm, {} };
                if (playingSong()) songOn.setToggleState (false, juce::dontSendNotification);
                applyState (st);
                remember (true);
            }
        });
    }

    // ---- practice: your notes against the groove playing
    static int practiceFamily (int n)
    {
        switch (n)
        {
            case 35: case 36: return 36;                       // kick
            case 37: case 38: case 40: return 38;              // snare, cross-stick, rimshot
            case 23: case 42: case 44: case 46: return 42;     // hi-hat, however open
            case 49: case 57: case 52: case 55: return 49;     // crashes, china, splash
            case 51: case 53: case 59: return 51;              // ride, bell
            default: return n;
        }
    }
    void readPractice()
    {
        std::vector<PercForgeProcessor::PracticeHit> got;
        // the grooves your notes may belong to: the one shown and the last few (a new variation every loop)
        if (current != nullptr && (practiceSeqs.empty() || practiceSeqs.back() != current))
        {
            practiceSeqs.push_back (current);
            while (practiceSeqs.size() > 4) practiceSeqs.pop_front();
        }
        if (queuedSeq != nullptr && std::find (practiceSeqs.begin(), practiceSeqs.end(), queuedSeq) == practiceSeqs.end())
            practiceSeqs.push_back (queuedSeq);
        if (proc.readPractice (got) == 0 || current == nullptr || current->length <= 0.0) return;
        const double now = juce::Time::getMillisecondCounterHiRes();
        const double window = juce::jmin (0.15, 0.4 * 60.0 / juce::jmax (30.0, current->bpm));
        const double len = current->length;
        for (const auto& h : got)
        {
            const auto it = std::find_if (practiceSeqs.begin(), practiceSeqs.end(), [&h] (const auto& q) { return q.get() == h.seq; });
            if (it == practiceSeqs.end()) continue;
            const auto& sq = **it;
            const int fam = practiceFamily (h.note);
            double best = 1.0e9;
            int lane = -1;
            for (const auto& e : sq.events)
            {
                if (practiceFamily (e.note) != fam) continue;
                double d = h.t - e.time;
                if (d > 0.5 * sq.length) d -= sq.length;
                if (d < -0.5 * sq.length) d += sq.length;
                if (std::abs (d) < std::abs (best)) { best = d; lane = e.note; }
            }
            const bool matched = lane >= 0 && std::abs (best) <= window;
            const float ms = matched ? (float) (best * 1000.0) : 0.0f;
            marks.push_back ({ h.t, matched ? lane : h.note, ms, matched, now });
            if (matched)
            {
                auto& v = laneMs[lane];
                v.push_back (ms);
                while (v.size() > 32) v.pop_front();
            }
        }
        const double keep = len * 1000.0;   // the marks of the last pass
        marks.erase (std::remove_if (marks.begin(), marks.end(), [&] (const Mark& mk) { return now - mk.wall > keep; }), marks.end());
        repaint (rollRect);
    }
    // a lane's average (relative to your zero) and spread
    bool laneStats (int note, float& mean, float& spread) const
    {
        const auto it = laneMs.find (note);
        if (it == laneMs.end() || it->second.size() < 2) return false;
        double sum = 0.0;
        for (float x : it->second) sum += x;
        mean = (float) (sum / (double) it->second.size() - practiceZeroMs);
        double dev = 0.0;
        for (float x : it->second) dev += std::abs (x - practiceZeroMs - mean);
        spread = (float) (dev / (double) it->second.size());
        return true;
    }
    juce::String practiceSummary() const
    {
        int n = 0, good = 0;
        double sum = 0.0;
        for (const auto& [lane, v] : laneMs)
            for (float x : v) { ++n; sum += x - practiceZeroMs; good += std::abs (x - practiceZeroMs) < 20.0 ? 1 : 0; }
        if (n == 0) return "Practice: play along on your drums (e-drums / MIDI)";
        const double mean = sum / n;
        return "Practice: " + juce::String (juce::roundToInt (100.0 * good / n)) + " % on time (within 20 ms), overall "
             + (std::abs (mean) < 3.0 ? juce::String ("on the beat")
                                      : juce::String (juce::roundToInt (std::abs (mean))) + (mean > 0.0 ? " ms late" : " ms early"));
    }

    // the sections give the bars (their time signatures set each bar's length)
    std::shared_ptr<perc::GrooveSeq> makeSeq (const std::vector<beatgen::Hit>& hits, const std::vector<beatgen::Settings>& sections, double bpm) const
    {
        auto seq = std::make_shared<perc::GrooveSeq>();
        const double secPerBeat = 60.0 / bpm;
        for (const auto& h : hits)
            seq->events.push_back ({ h.beat * secPerBeat, h.note, h.vel, h.say });
        seq->bpm = bpm;
        for (double b : beatgen::barStarts (sections)) seq->barStarts.push_back (b * secPerBeat);
        seq->bars = (int) seq->barStarts.size() - 1;
        seq->length = seq->barStarts.back();
        return seq;
    }

    // the file for dragging / saving: what is shown (and heard), with a plain name so it drags into any DAW
    void writeGenFile (const std::vector<beatgen::Hit>& hits)
    {
        const bool isSong = playingSong();
        const juce::String title = isSong ? "PercForge song " + juce::String ((int) song.size()) + " sections "
                                                + juce::String (beatgen::songBars (song)) + " bars " + juce::String ((int) (song[0].seed % 1000))
                                          : juce::String ("PercForge " + beatgen::describe (gen));
        const auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("PercForge").getChildFile ("Generated grooves");
        dir.createDirectory();
        juce::String name;
        for (auto c : title)
            name << (juce::CharacterFunctions::isLetterOrDigit (c) || c == '-' ? juce::String::charToString (c) : "_");
        genFile = dir.getChildFile (name + ".mid");
        // DAWs place a dragged MIDI file's notes by beats in the song's tempo, so with an own tempo the beats are stretched:
        // at 240 over a 120 song, the groove's beat 2 lands on the song's beat 1
        const double fileBpm = genHostBpm > 0.0 ? genHostBpm : genBpm;
        auto fileHits = hits;
        for (auto& h : fileHits) h.beat *= fileBpm / genBpm;
        // a marker at each song section, so the DAW shows the song's parts
        std::vector<std::pair<double, juce::String>> markers;
        if (isSong)
        {
            double at = 0.0;
            for (size_t i = 0; i < song.size(); ++i)
            {
                markers.push_back ({ at * fileBpm / genBpm, juce::String ((int) i + 1) + ". "
                                       + (song[i].part != beatgen::kGroove ? juce::String (beatgen::partName (song[i].part)) + ": " : juce::String())
                                       + beatgen::styleOf (song[i].style).name });
                at += beatgen::lengthBeats (song[i]);
            }
        }
        auto sigs = beatgen::meters (isSong ? song : std::vector<beatgen::Settings> { gen });
        for (auto& m : sigs) m.beat *= fileBpm / genBpm;
        writeMidi (fileHits, fileBpm, genFile, isSong ? "PercForge song" : beatgen::styleOf (gen.style).name, markers, sigs);
        writeMidi (fileHits, fileBpm, perDrumFile (genFile), isSong ? "PercForge song" : beatgen::styleOf (gen.style).name, markers, sigs, true);
    }

    // "Each loop": the next pass waits in the player and starts exactly at the loop point
    static uint32_t nextSeed (uint32_t s) { return (s * 1103515245u + 12345u) % 1000000u + 1u; }

    void dropQueued()
    {
        if (queuedSeq != nullptr) proc.groovePlayer.queue (nullptr);
        queuedSeq.reset();
    }

    beatgen::Settings nextPass (const beatgen::Settings& s) const
    {
        if (eachLoop.getSelectedId() == 3) return surprised (s, true);
        auto n = s;
        n.seed = nextSeed (s.seed);
        return n;
    }

    void updateQueue()
    {
        if (! genMode || current == nullptr) { dropQueued(); return; }
        const auto* playing = proc.groovePlayer.nowPlaying();
        if (queuedSeq != nullptr && playing == queuedSeq.get())
        {
            // the next pass has started: it is now the groove shown, edited and dragged
            current = queuedSeq;
            queuedSeq.reset();
            if (playingSong())
            {
                song = queuedSong;
                if (juce::isPositiveAndBelow (songSel, (int) song.size())) gen = song[(size_t) songSel];
            }
            else
            {
                gen = queuedGen;
                if (std::abs (queuedBpm - genBpm) > 0.01)
                {
                    genBpm = queuedBpm;
                    ownTempo.setToggleState (true, juce::dontSendNotification);
                    tempo.setValue (genBpm, juce::dontSendNotification);
                    updateTempoEnabled();
                }
            }
            showGenSettings();
            writeGenFile (queuedHits);
            saveGenSettings();
            savedMessage.clear();
            dragHandle.repaint();
            repaint();
        }
        const bool want = eachLoop.getSelectedId() > 1 && loopButton.getToggleState() && playing == current.get();
        if (! want) { dropQueued(); return; }
        if (queuedSeq != nullptr) return;
        if (playingSong())
        {
            queuedSong = song;
            for (auto& sec : queuedSong) sec = nextPass (sec);
            queuedHits = beatgen::generateSong (queuedSong);
            queuedSeq = makeSeq (queuedHits, queuedSong, genBpm);
        }
        else
        {
            queuedGen = nextPass (gen);
            queuedBpm = eachLoop.getSelectedId() == 3 ? surprisedTempo (queuedGen) : genBpm;
            queuedHits = beatgen::generate (queuedGen);
            queuedSeq = makeSeq (queuedHits, { queuedGen }, queuedBpm);
        }
        proc.queueGroove (queuedSeq);
    }

    // the song: one block per section, as wide as its bars; click one to edit it
    juce::Rectangle<float> sectionRect (int i) const
    {
        const int total = juce::jmax (1, beatgen::songBars (song));
        int before = 0;
        for (int k = 0; k < i; ++k) before += song[(size_t) k].bars;
        const auto r = songRect.toFloat();
        const float x0 = r.getX() + r.getWidth() * (float) before / (float) total;
        const float w = r.getWidth() * (float) song[(size_t) i].bars / (float) total;
        return { x0, r.getY(), w, r.getHeight() };
    }

    void drawSong (juce::Graphics& g)
    {
        g.setFont (juce::FontOptions (11.0f));
        g.setColour (Colours::dimText);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (followInfo(), followRect, juce::Justification::centredLeft, true);
        if (song.empty())
        {
            g.setColour (Colours::outline);
            g.drawRoundedRectangle (songRect.toFloat().reduced (0.5f), 4.0f, 1.0f);
            g.setColour (Colours::dimText);
            g.drawText ("SONG: stack rhythms. Set a groove above, \"+ Add to song\", then change the settings for the next part and add again.",
                        songRect.reduced (8, 0), juce::Justification::centredLeft, true);
            return;
        }
        g.drawText (playingSong() ? "Click a section to edit it" : "Switch on \"Play the song\"", songHint, juce::Justification::centredLeft, true);
        // the section playing now
        int playingIdx = -1;
        if (playingSong() && current != nullptr && proc.groovePlayer.nowPlaying() != nullptr && current->length > 0.0)
        {
            const double pos = proc.groovePlayer.position();
            double bar = pos / current->length * current->bars;
            if (! current->barStarts.empty())   // bars of different lengths
                bar = (double) (std::upper_bound (current->barStarts.begin(), current->barStarts.end(), pos) - current->barStarts.begin() - 1);
            int acc = 0;
            for (int i = 0; i < (int) song.size(); ++i)
            {
                acc += song[(size_t) i].bars;
                if (bar < acc) { playingIdx = i; break; }
            }
        }
        for (int i = 0; i < (int) song.size(); ++i)
        {
            const auto r = sectionRect (i).reduced (1.5f, 0.0f);
            const auto& sec = song[(size_t) i];
            const bool sel = i == songSel && playingSong();
            auto c = (i % 2 == 0 ? Colours::accent2 : Colours::accent).withAlpha (playingSong() ? 0.35f : 0.15f);
            if (i == playingIdx) c = c.brighter (0.4f).withAlpha (0.7f);
            g.setColour (c);
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (sel ? Colours::text : Colours::outline);
            g.drawRoundedRectangle (r, 4.0f, sel ? 2.0f : 1.0f);
            g.setColour (Colours::text.withAlpha (playingSong() ? 1.0f : 0.6f));
            // narrow sections (a 1-bar count-in in a long song) get just their number, or their part
            const auto text = r.getWidth() < 34.0f ? juce::String (i + 1)
                            : r.getWidth() < 120.0f ? juce::String (i + 1) + ". " + (sec.part != beatgen::kGroove ? juce::String (beatgen::partName (sec.part))
                                                                                                  : juce::String (beatgen::styleOf (sec.style).name))
                                                      + "\n" + juce::String (sec.bars) + (sec.bars == 1 ? " bar" : " bars")
                            : juce::String (i + 1) + ". " + beatgen::styleOf (sec.style).name + "\n"
                                  + (sec.part != beatgen::kGroove ? juce::String (beatgen::partName (sec.part)) + ", " : juce::String())
                                  + juce::String (sec.bars) + (sec.bars == 1 ? " bar" : " bars");
            g.drawFittedText (text, r.reduced (r.getWidth() < 34.0f ? 1.0f : 4.0f, 1.0f).withTrimmedRight (r.getWidth() >= 70.0f ? 22.0f : 0.0f).toNearestInt(),
                              r.getWidth() < 34.0f ? juce::Justification::centred : juce::Justification::centredLeft, 2, 0.6f);
            if (r.getWidth() >= 70.0f && genView != 2)
            {
                // this section's drummer shape, small
                const auto m = juce::Rectangle<float> (r.getRight() - 22.0f, r.getCentreY() - 9.0f, 18.0f, 18.0f);
                g.setColour (Colours::lcd.withAlpha (0.7f));
                g.fillRoundedRectangle (m, 3.0f);
                const auto v = shapeOf (sec);
                juce::Path hex;
                for (int k = 0; k < groovechar::Radar::kAxes; ++k)
                {
                    const float a = -juce::MathConstants<float>::halfPi + juce::MathConstants<float>::twoPi * (float) k / (float) groovechar::Radar::kAxes;
                    const auto q = m.getCentre() + juce::Point<float> (std::cos (a), std::sin (a)) * (7.5f * juce::jmax (0.08f, v[(size_t) k]));
                    if (k == 0) hex.startNewSubPath (q); else hex.lineTo (q);
                }
                hex.closeSubPath();
                g.setColour ((sel ? Colours::accent : Colours::accent2).withAlpha (0.8f));
                g.fillPath (hex);
            }
        }
    }

    static void writeMidi (const std::vector<beatgen::Hit>& hits, double bpm, const juce::File& f, const char* trackName,
                           const std::vector<std::pair<double, juce::String>>& markers = {},
                           const std::vector<beatgen::Meter>& sigs = {}, bool perDrumTracks = false)
    {
        constexpr int ppq = 960;
        static const char* groupNames[] { "Kick", "Snare", "Hi-hat", "Toms", "Cymbals", "Ride", "Percussion" };
        // one track, or one per drum group (the first one that plays carries the tempo, time signatures and markers,
        // so no empty track lands in the DAW)
        std::vector<int> groups;
        if (perDrumTracks)
        {
            for (int g = 0; g < 7; ++g)
                if (std::any_of (hits.begin(), hits.end(), [g] (const beatgen::Hit& h) { return drumGroup (h.note) == g; })) groups.push_back (g);
        }
        if (groups.empty()) groups.push_back (-1);
        juce::MidiFile mf;
        mf.setTicksPerQuarterNote (ppq);
        for (size_t gi = 0; gi < groups.size(); ++gi)
        {
            const int g = groups[gi];
            juce::MidiMessageSequence seq;
            seq.addEvent (juce::MidiMessage::textMetaEvent (3, g < 0 ? juce::String (trackName) : juce::String (groupNames[g])), 0.0);
            if (gi == 0)
            {
                seq.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / bpm)), 0.0);
                if (sigs.empty())
                    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
                for (const auto& m : sigs)   // the DAW's bars follow the groove's time signatures
                    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (m.num, m.den), std::round (m.beat * ppq));
                for (const auto& [beat, name] : markers)
                    seq.addEvent (juce::MidiMessage::textMetaEvent (6, name), std::round (beat * ppq));   // 6 = marker
            }
            for (const auto& h : hits)
            {
                if (g >= 0 && drumGroup (h.note) != g) continue;
                const double t = std::round (h.beat * ppq);
                const auto vel = (juce::uint8) juce::jlimit (1, 127, (int) std::lround (h.vel * 127.0f));
                seq.addEvent (juce::MidiMessage::noteOn (10, h.note, vel), t);
                seq.addEvent (juce::MidiMessage::noteOff (10, h.note), t + ppq / 8);
            }
            seq.sort();
            seq.updateMatchedPairs();
            mf.addTrack (seq);
        }
        f.deleteFile();
        juce::FileOutputStream out (f);
        if (out.openedOk())
            mf.writeTo (out, 1);
    }

    void playCurrent()
    {
        if (current == nullptr) return;
        proc.groovePlayer.setLoop (loopButton.getToggleState());
        proc.playGroove (current, cursorSec < current->length ? cursorSec : 0.0);
    }

    void chooseFolder()
    {
        chooser = std::make_unique<juce::FileChooser> ("Folder with MIDI grooves", folder.isDirectory() ? folder : juce::File());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto f = fc.getResult();
                                  if (! f.isDirectory()) return;
                                  settings->setValue ("midiFolder", f.getFullPathName());
                                  settings->saveIfNeeded();
                                  setFolder (f);
                              });
    }

    void setFolder (const juce::File& f)
    {
        folder = f;
        files.clear();
        if (folder.isDirectory())
        {
            for (const auto& entry : juce::RangedDirectoryIterator (folder, true, "*.mid;*.midi;*.MID;*.MIDI"))
            {
                files.add (entry.getFile());
                if (files.size() >= 20000) break;   // a whole library is fine; a whole disk is not
            }
            files.sort();
        }
        applyFilter();
        repaint();
    }

    void applyFilter()
    {
        shown.clear();
        const auto words = juce::StringArray::fromTokens (filter.getText().toLowerCase(), " ", "");
        for (int i = 0; i < files.size(); ++i)
        {
            const auto name = files[i].getRelativePathFrom (folder).toLowerCase();
            bool ok = true;
            for (const auto& w : words) ok = ok && name.contains (w);
            if (ok) shown.add (i);
        }
        list.updateContent();
        list.repaint();
    }

    juce::File selectedFile() const
    {
        const int row = list.getSelectedRow();
        return juce::isPositiveAndBelow (row, shown.size()) ? files[shown[row]] : juce::File();
    }

    void play (int row)
    {
        if (! juce::isPositiveAndBelow (row, shown.size())) return;
        if (current == nullptr) select (row);
        if (current == nullptr) return;
        proc.groovePlayer.setLoop (loopButton.getToggleState());
        proc.playGroove (current);   // the processor keeps it alive while the audio thread plays it
    }

    void select (int row)
    {
        current = juce::isPositiveAndBelow (row, shown.size()) ? loadGroove (files[shown[row]]) : nullptr;
        repaint (rollRect);
    }

    // ListBoxModel
    int getNumRows() override { return shown.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, shown.size())) return;
        if (selected) g.fillAll (Colours::accent2.withAlpha (0.25f));
        const auto f = files[shown[row]];
        const auto dir = f.getParentDirectory().getRelativePathFrom (folder);
        g.setFont (juce::FontOptions (12.0f));
        g.setColour (Colours::dimText);
        int x = 8;
        if (dir != ".")
        {
            const auto d = dir + "/";
            const int dw = juce::jmin (w / 2, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), d) + 2);
            g.drawText (d, x, 0, dw, h, juce::Justification::centredLeft, true);
            x += dw;
        }
        g.setColour (selected ? Colours::text : Colours::text.withAlpha (0.85f));
        g.drawText (f.getFileNameWithoutExtension(), x, 0, w - x - 8, h, juce::Justification::centredLeft, true);
    }
    void selectedRowsChanged (int row) override
    {
        savedMessage.clear();
        dragHandle.repaint();
        const bool wasOn = proc.groovePlayer.nowPlaying() != nullptr;
        select (row);
        if (current != nullptr && (autoPlay.getToggleState() || wasOn))
        {
            proc.groovePlayer.setLoop (loopButton.getToggleState());
            proc.playGroove (current);
        }
    }
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { play (row); }
    juce::var getDragSourceDescription (const juce::SparseSet<int>&) override { return {}; }

    static constexpr int kLabelW = 110;
    std::vector<int> rollNotes() const
    {
        std::vector<int> notes;
        if (current == nullptr) return notes;
        for (const auto& e : current->events)
            if (std::find (notes.begin(), notes.end(), e.note) == notes.end()) notes.push_back (e.note);
        if (genMode)
            for (int n : extraLanes)
                if (std::find (notes.begin(), notes.end(), n) == notes.end()) notes.push_back (n);
        std::sort (notes.begin(), notes.end(), std::greater<int>());
        return notes;
    }
    // the notes area as drawn (without the konnakol lane under it)
    juce::Rectangle<int> rollNoteArea() const
    {
        auto r = rollLanes();
        if (current != nullptr && sayButton.getToggleState()
            && std::any_of (current->events.begin(), current->events.end(), [] (const perc::GrooveSeq::Event& e) { return e.say != nullptr; }))
            r.removeFromBottom (kSayH);
        return r;
    }

    // ---- the grid: click a lane to add a hit there, click a hit to take it out (the beat generator's grooves)
    struct GridSpot { int section = -1; double beat = 0.0, step = 0.25, secStart = 0.0; int note = 0; };
    std::vector<beatgen::Settings> shownSections() const { return playingSong() ? song : std::vector<beatgen::Settings> { gen }; }
    bool gridSpotAt (juce::Point<int> p, GridSpot& spot) const
    {
        if (! genMode || editing || current == nullptr || current->length <= 0.0) return false;
        const auto area = rollNoteArea();
        const auto notes = rollNotes();
        if (! area.contains (p) || notes.empty()) return false;
        const float laneH = (float) area.getHeight() / (float) notes.size();
        spot.note = notes[(size_t) juce::jlimit (0, (int) notes.size() - 1, (int) ((float) (p.y - area.getY()) / laneH))];
        const double beatAbs = secAt ((float) p.x, area) * current->bpm / 60.0;
        const auto secs = shownSections();
        double at = 0.0;
        for (int i = 0; i < (int) secs.size(); ++i)
        {
            const double len = beatgen::lengthBeats (secs[(size_t) i]);
            if (beatAbs < at + len || i + 1 == (int) secs.size())
            {
                const auto& st = beatgen::styleOf (secs[(size_t) i].style);
                spot.section = i;
                spot.secStart = at;
                spot.step = beatgen::barQuarters (st) / st.steps;
                spot.beat = juce::jlimit (0.0, len - spot.step, std::round ((beatAbs - at) / spot.step) * spot.step);
                return true;
            }
            at += len;
        }
        return false;
    }
    // add or take out: a hit there goes (or an added one is undone); an empty place gets one (or a taken-out one comes back)
    void editGrid (const GridSpot& spot, float velocity)
    {
        auto& set = playingSong() ? song[(size_t) spot.section] : gen;
        auto& ed = set.edits;
        const double near = 0.5 * spot.step;
        auto here = [&] (const beatgen::GridEdit& x) { return x.note == spot.note && std::abs (x.beat - spot.beat) < near; };
        const double secPerBeat = 60.0 / current->bpm;
        const bool sounding = std::any_of (current->events.begin(), current->events.end(), [&] (const perc::GrooveSeq::Event& e)
        {
            return e.note == spot.note && std::abs (e.time / secPerBeat - (spot.secStart + spot.beat)) < near;
        });
        const auto mine = std::find_if (ed.begin(), ed.end(), here);
        if (mine != ed.end()) ed.erase (mine);                         // undo your own change there
        else ed.push_back ({ spot.beat, spot.note, sounding ? 0.0f : velocity });
        if (playingSong() && spot.section == songSel) gen.edits = ed;
        if (playingSong() && juce::isPositiveAndBelow (songSel, (int) song.size()) && spot.section != songSel)
            song[(size_t) songSel] = gen;   // regenerate() writes gen into the selected section: keep it as it is
        regenerate (false);
    }
    void gridMenu (const GridSpot& spot)
    {
        juce::PopupMenu m, lanes;
        const int noteField = perc::fieldIndex ("note");
        const auto have = rollNotes();
        for (int pad = 0; pad < perc::kNumPads; ++pad)
        {
            const int note = (int) proc.apvts.getRawParameterValue (PercForgeProcessor::paramId (pad, noteField))->load();
            if (std::find (have.begin(), have.end(), note) == have.end())
                lanes.addItem (1000 + note, proc.getPadName (pad));
        }
        m.addSubMenu ("Add a lane for", lanes);
        const auto secs = shownSections();
        const bool any = std::any_of (secs.begin(), secs.end(), [] (const beatgen::Settings& x) { return ! x.edits.empty(); });
        m.addItem (1, playingSong() ? "Undo my grid changes in this section" : "Undo my grid changes", spot.section >= 0 && ! secs[(size_t) spot.section].edits.empty());
        if (playingSong()) m.addItem (2, "Undo my grid changes in the whole song", any);
        m.showMenuAsync (juce::PopupMenu::Options(), [this, spot] (int r)
        {
            if (r >= 1000) { extraLanes.push_back (r - 1000); repaint (rollRect); return; }
            if (r == 1 && spot.section >= 0)
            {
                (playingSong() ? song[(size_t) spot.section] : gen).edits.clear();
                if (playingSong() && spot.section == songSel) gen.edits.clear();
            }
            if (r == 2) { for (auto& x : song) x.edits.clear(); gen.edits.clear(); }
            if (r == 1 || r == 2) regenerate (false);
        });
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (current == nullptr || current->length <= 0.0 || editing || ! rollRect.contains (e.getPosition()))
        {
            juce::Component::mouseWheelMove (e, w);
            return;
        }
        const bool sideways = std::abs (w.deltaX) > std::abs (w.deltaY);
        if (sideways || e.mods.isShiftDown() || e.mods.isCtrlDown() || e.mods.isCommandDown())
        {
            const float d = sideways ? -w.deltaX : -w.deltaY;
            setView (viewFrom + (w.isReversed ? -d : d) * 0.5 * viewSpan(), viewSpan());
        }
        else
            zoomAround ((float) e.x, std::exp (-(w.isReversed ? -w.deltaY : w.deltaY) * 1.5));
        if (zoomed() && ! hasKeyboardFocus (false)) { setWantsKeyboardFocus (true); grabKeyboardFocus(); }   // for Home
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (scrollBarRect().expanded (0, 3).contains (e.getPosition())) setView (0.0, 1.0);
    }

    // the M (mute) and S (solo) boxes at the left of each lane in the notes picture
    juce::Rectangle<float> laneButton (int lane, int count, bool solo) const
    {
        const auto area = rollNoteArea();
        const float laneH = (float) area.getHeight() / (float) juce::jmax (1, count);
        const float sz = juce::jlimit (8.0f, 15.0f, laneH - 2.0f);
        const float x = (float) (rollRect.getX() + 8) + (solo ? sz + 3.0f : 0.0f);
        return { x, (float) area.getY() + laneH * (float) lane + 0.5f * (laneH - sz), sz, sz };
    }
    // 1 = mute, 2 = solo (note = the lane's), 0 = neither
    int laneButtonAt (juce::Point<int> p, int& note) const
    {
        if (current == nullptr) return 0;
        const auto notes = rollNotes();
        for (int i = 0; i < (int) notes.size(); ++i)
            for (int k = 1; k <= 2; ++k)
                if (laneButton (i, (int) notes.size(), k == 2).expanded (1.0f).contains (p.toFloat()))
                {
                    note = notes[(size_t) i];
                    return k;
                }
        return 0;
    }
    // the groove file as dragged out: only the lanes you hear (a copy without muted / not soloed notes)
    juce::File heardOnly (const juce::File& f) const
    {
        if ((proc.laneMute.empty() && proc.laneSolo.empty()) || ! f.existsAsFile()) return f;
        juce::MidiFile in;
        if (juce::FileInputStream st (f); ! st.openedOk() || ! in.readFrom (st)) return f;
        juce::MidiFile out;
        out.setTicksPerQuarterNote (in.getTimeFormat() > 0 ? in.getTimeFormat() : 480);
        for (int t = 0; t < in.getNumTracks(); ++t)
        {
            juce::MidiMessageSequence seq;
            for (const auto* ev : *in.getTrack (t))
                if (! (ev->message.isNoteOnOrOff() && ! proc.laneHeard (ev->message.getNoteNumber())))
                    seq.addEvent (ev->message);
            out.addTrack (seq);
        }
        auto dest = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("PercForge").getChildFile (f.getFileName());
        dest.getParentDirectory().createDirectory();
        dest.deleteFile();
        if (juce::FileOutputStream os (dest); os.openedOk()) { out.writeTo (os); os.flush(); return dest; }
        return f;
    }

    juce::Rectangle<int> rollLanes() const
    {
        auto r = rollRect.reduced (8);
        r.removeFromTop (16);
        r.removeFromBottom (kScrollH + 2);   // the time scroll bar
        r.removeFromLeft (kLabelW);
        return r;
    }
    juce::Rectangle<int> scrollBarRect() const
    {
        auto r = rollRect.reduced (8);
        return r.removeFromBottom (kScrollH).withLeft (r.getX() + kLabelW);
    }

    // ---- the time view (like Blender's timeline): wheel = zoom round the mouse, ctrl / shift wheel or a sideways
    // swipe = scroll, middle-drag (or alt-drag) = move, ctrl + middle-drag = zoom, Home / double-click the bar = all;
    // the bar under the lanes: drag it to scroll, drag its ends to zoom. viewFrom / viewTo = fractions of the groove.
    static constexpr int kScrollH = 10;
    static constexpr int kSayH = 39;   // three rows: Ta / the k sounds / the low ones
    double viewFrom = 0.0, viewTo = 1.0;
    enum class ViewDrag { none, pan, zoom, bar, barStart, barEnd };
    ViewDrag viewDrag = ViewDrag::none;
    double dragFrom = 0.0, dragTo = 1.0;
    double viewSpan() const { return juce::jmax (1.0e-4, viewTo - viewFrom); }
    bool zoomed() const { return viewFrom > 1.0e-6 || viewTo < 1.0 - 1.0e-6; }
    float xAt (double sec, juce::Rectangle<int> lanes) const
    {
        const double len = current != nullptr && current->length > 0.0 ? current->length : 1.0;
        return (float) lanes.getX() + (float) lanes.getWidth() * (float) ((sec / len - viewFrom) / viewSpan());
    }
    double secAt (float x, juce::Rectangle<int> lanes) const
    {
        const double len = current != nullptr && current->length > 0.0 ? current->length : 1.0;
        return (viewFrom + (double) (x - (float) lanes.getX()) / juce::jmax (1, lanes.getWidth()) * viewSpan()) * len;
    }
    // the smallest view: about one beat
    double minSpan() const
    {
        if (current == nullptr || current->length <= 0.0) return 1.0;
        return juce::jlimit (0.002, 1.0, (60.0 / juce::jmax (30.0, current->bpm)) / current->length);
    }
    void setView (double from, double span)
    {
        span = juce::jlimit (minSpan(), 1.0, span);
        from = juce::jlimit (0.0, 1.0 - span, from);
        viewFrom = from;
        viewTo = from + span;
        repaint (rollRect);
    }
    void zoomAround (float x, double factor)
    {
        const auto lanes = rollLanes();
        const double at = juce::jlimit (0.0, 1.0, (double) (x - (float) lanes.getX()) / juce::jmax (1, lanes.getWidth()));
        const double span = juce::jlimit (minSpan(), 1.0, viewSpan() * factor);
        setView (viewFrom + at * viewSpan() - at * span, span);
    }
    // while playing zoomed in: when the playhead runs off the right, the view turns the page
    void followPlayhead()
    {
        if (! zoomed() || current == nullptr || current->length <= 0.0 || proc.groovePlayer.nowPlaying() != current.get()) return;
        const double f = proc.groovePlayer.position() / current->length;
        if (f > viewTo || f < viewFrom) setView (f - 0.05 * viewSpan(), viewSpan());
    }

    static juce::Colour sayRowColour (int row)
    {
        return row == 0 ? juce::Colour (0xffffb347) : row == 1 ? juce::Colour (0xff5ad1c4) : juce::Colour (0xffb59cff);
    }
    void drawScrollBar (juce::Graphics& g, juce::Rectangle<int> bar) const
    {
        g.setColour (Colours::text.withAlpha (0.06f));
        g.fillRoundedRectangle (bar.toFloat(), 4.0f);
        const auto thumb = juce::Rectangle<float> ((float) bar.getX() + (float) bar.getWidth() * (float) viewFrom, (float) bar.getY(),
                                                   juce::jmax (8.0f, (float) bar.getWidth() * (float) viewSpan()), (float) bar.getHeight());
        g.setColour (zoomed() ? Colours::accent2.withAlpha (0.7f) : Colours::text.withAlpha (0.18f));
        g.fillRoundedRectangle (thumb, 4.0f);
        g.setColour (Colours::lcd.withAlpha (0.8f));   // the ends: drag to zoom
        g.fillRect (thumb.getX() + 2.0f, thumb.getY() + 2.0f, 2.0f, thumb.getHeight() - 4.0f);
        g.fillRect (thumb.getRight() - 4.0f, thumb.getY() + 2.0f, 2.0f, thumb.getHeight() - 4.0f);
        // where the playhead is, on the bar
        if (current != nullptr && current->length > 0.0 && proc.groovePlayer.nowPlaying() == current.get())
        {
            g.setColour (Colours::accent);
            g.drawVerticalLine (bar.getX() + (int) ((float) bar.getWidth() * (float) (proc.groovePlayer.position() / current->length)),
                                (float) bar.getY(), (float) bar.getBottom());
        }
    }

    // the selected groove's notes: one lane per drum, named after the pad that plays it
    void drawRoll (juce::Graphics& g, juce::Rectangle<int> area)
    {
        g.setColour (Colours::lcd.withAlpha (0.9f));
        g.fillRoundedRectangle (area.toFloat(), 6.0f);
        g.setColour (Colours::outline);
        g.drawRoundedRectangle (area.toFloat(), 6.0f, 1.0f);
        if (current == nullptr)
        {
            g.setColour (Colours::dimText);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText ("Click a groove to hear it on this kit. Then use \"Drag to track\" (or drag this picture) to put it in your song.", area, juce::Justification::centred);
            return;
        }
        auto r = area.reduced (8);
        auto head = r.removeFromTop (16);
        const auto scrollBar = r.removeFromBottom (kScrollH).withLeft (r.getX() + kLabelW);
        r.removeFromBottom (2);
        // the feet key (drawn with the kicks below) takes the right of the header, left of the Say toggle
        auto footKey = head.withTrimmedRight (bigButton.isVisible() ? 96 : 0);
        footKey = footKey.removeFromRight (250);
        head.setRight (footKey.getX() - 6);
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        if (practiceButton.getToggleState())
            g.drawText (practiceSummary(), head, juce::Justification::centredLeft, true);
        else
        g.drawText (jamMode ? "Jam: " + juce::String (proc.jam.styleName()) + ", " + juce::String (current->bpm, 0) + " BPM"
                    : genMode ? genInfo()
                            : currentFile().getFileNameWithoutExtension() + "   " + juce::String (current->bpm, 0) + " BPM, "
                                  + juce::String (current->bars) + (current->bars == 1 ? " bar" : " bars") + "     drag this onto a track",
                    head, juce::Justification::centredLeft, true);
        // lanes: the notes used (and lanes you added to put hits in), low (kick) at the bottom
        const std::vector<int> notes = rollNotes();
        const int labelW = kLabelW;
        // konnakol: a lane under the notes with what is said on each stroke (generated grooves only)
        const bool spoken = sayButton.getToggleState()
                            && std::any_of (current->events.begin(), current->events.end(), [] (const perc::GrooveSeq::Event& e) { return e.say != nullptr; });
        auto sayLane = spoken ? r.removeFromBottom (kSayH) : juce::Rectangle<int>();
        auto lanes = r;
        auto labels = lanes.removeFromLeft (labelW);
        const float laneH = (float) lanes.getHeight() / (float) juce::jmax (1, (int) notes.size());
        const int noteField = perc::fieldIndex ("note");
        g.setFont (juce::FontOptions (juce::jlimit (8.0f, 11.0f, laneH * 0.8f)));
        for (size_t i = 0; i < notes.size(); ++i)
        {
            const float y = (float) lanes.getY() + laneH * (float) i;
            if (i % 2 == 0)
            {
                g.setColour (Colours::text.withAlpha (0.04f));
                g.fillRect ((float) lanes.getX(), y, (float) lanes.getWidth(), laneH);
            }
            juce::String name = juce::MidiMessage::getMidiNoteName (notes[i], true, true, 3);
            for (int pad = 0; pad < perc::kNumPads; ++pad)
                if ((int) proc.apvts.getRawParameterValue (PercForgeProcessor::paramId (pad, noteField))->load() == notes[i])
                {
                    name = proc.getPadName (pad);
                    break;
                }
            const bool heard = proc.laneHeard (notes[i]);
            g.setColour (heard ? Colours::dimText : Colours::dimText.withAlpha (0.4f));
            const int boxes = (int) (2.0f * laneButton ((int) i, (int) notes.size(), false).getWidth()) + 8;
            g.drawText (name, labels.getX() + boxes, (int) y, labelW - 6 - boxes, (int) laneH, juce::Justification::centredRight, true);
            for (int k = 0; k < 2; ++k)
            {
                const auto b = laneButton ((int) i, (int) notes.size(), k == 1);
                const bool lit = k == 0 ? proc.laneMute.count (notes[i]) > 0 : proc.laneSolo.count (notes[i]) > 0;
                g.setColour (lit ? (k == 0 ? Colours::blood : Colours::accent2) : Colours::text.withAlpha (0.08f));
                g.fillRoundedRectangle (b, 2.0f);
                g.setColour (lit ? Colours::lcd : Colours::dimText);
                g.setFont (juce::FontOptions (juce::jmin (10.0f, b.getHeight() - 2.0f), juce::Font::bold));
                g.drawText (k == 0 ? "M" : "S", b, juce::Justification::centred, false);
            }
        }
        if (spoken)   // the Say lane's name and its three rows' names, outside the scrolling part
        {
            g.setColour (Colours::dimText);
            g.setFont (juce::FontOptions (10.0f));
            g.drawText ("Say", labels.getX(), sayLane.getY(), labelW - 34, sayLane.getHeight(), juce::Justification::centredRight, true);
            const char* rowName[3] { "Ta", "Ka", "Di" };
            for (int k = 0; k < 3; ++k)
            {
                g.setColour (sayRowColour (k).withAlpha (0.6f));
                g.drawText (rowName[k], labels.getRight() - 28, sayLane.getY() + k * sayLane.getHeight() / 3, 24, sayLane.getHeight() / 3,
                            juce::Justification::centredRight, false);
            }
        }
        drawScrollBar (g, scrollBar);
        juce::Graphics::ScopedSaveState clipToTime (g);
        g.reduceClipRegion (lanes.getX(), area.getY(), lanes.getWidth() + 1, area.getHeight());
        // bars and beats
        const double barSec = current->length / current->bars;
        for (int b = 0; b <= current->bars; ++b)
        {
            const double at = (size_t) b < current->barStarts.size() ? current->barStarts[(size_t) b] : b * barSec;
            const float x = xAt (at, lanes);
            g.setColour (Colours::outline);
            g.drawVerticalLine ((int) x, (float) lanes.getY(), (float) lanes.getBottom());
        }
        // the generator's grid: a faint line per step (click a lane to add a hit, a hit to take it out), and your
        // changes: a ring round a hit you added, a cross where you took one out
        if (genMode && ! editing)
        {
            const double toX = (double) lanes.getWidth() / (current->length * current->bpm / 60.0) / viewSpan();   // px per quarter
            const double secPerQ = 60.0 / current->bpm;
            double at = 0.0;
            for (const auto& sec : shownSections())
            {
                const auto& st = beatgen::styleOf (sec.style);
                const double step = beatgen::barQuarters (st) / st.steps, len = beatgen::lengthBeats (sec);
                if (step * toX >= 5.0)
                {
                    g.setColour (Colours::text.withAlpha (0.05f));
                    for (double b = at; b < at + len - 1e-9; b += step)
                        g.drawVerticalLine ((int) xAt (b * secPerQ, lanes), (float) lanes.getY(), (float) lanes.getBottom());
                }
                for (const auto& ed : sec.edits)
                {
                    const auto it = std::find (notes.begin(), notes.end(), ed.note);
                    if (it == notes.end()) continue;
                    const float x = xAt ((at + ed.beat) * secPerQ, lanes), y = (float) lanes.getY() + laneH * (float) (it - notes.begin()) + laneH * 0.5f;
                    const float rr = juce::jlimit (3.0f, 7.0f, laneH * 0.45f);
                    g.setColour (Colours::accent);
                    if (ed.vel > 0.0f) g.drawEllipse (x - rr + 1.0f, y - rr, rr * 2.0f, rr * 2.0f, 1.5f);
                    else { g.drawLine (x - rr, y - rr, x + rr, y + rr, 1.5f); g.drawLine (x - rr, y + rr, x + rr, y - rr, 1.5f); }
                }
                at += len;
            }
        }
        for (const auto& e : current->events)
        {
            const auto lane = (size_t) (std::find (notes.begin(), notes.end(), e.note) - notes.begin());
            const float x = xAt (e.time, lanes);
            const float y = (float) lanes.getY() + laneH * (float) lane;
            g.setColour (proc.laneHeard (e.note) ? Colours::accent2.withAlpha (0.35f + 0.65f * e.velocity) : Colours::dimText.withAlpha (0.25f));
            g.fillRect (x, y + laneH * 0.15f, juce::jmax (2.0f, (float) lanes.getWidth() / 400.0f / (float) viewSpan()), laneH * 0.7f);
        }
        // practice: your notes (green on time, yellow a bit off, red off; a grey ring = a note the groove hasn't there)
        if (practiceButton.getToggleState())
        {
            const float rr = juce::jlimit (3.0f, 6.0f, laneH * 0.32f);
            for (const auto& mk : marks)
            {
                const auto it = std::find (notes.begin(), notes.end(), mk.lane);
                if (it == notes.end()) continue;
                const float x = xAt (mk.t, lanes);
                const float y = (float) lanes.getY() + laneH * (float) (it - notes.begin()) + laneH * 0.5f;
                if (! mk.matched)
                {
                    g.setColour (Colours::dimText);
                    g.drawEllipse (x - rr, y - rr, 2.0f * rr, 2.0f * rr, 1.5f);
                    continue;
                }
                const float off = std::abs (mk.ms - (float) practiceZeroMs);
                g.setColour (off < 15.0f ? Colours::accent2 : off < 35.0f ? Colours::accent : Colours::blood);
                g.fillEllipse (x - rr, y - rr, 2.0f * rr, 2.0f * rr);
                g.setColour (Colours::lcd);
                g.drawEllipse (x - rr, y - rr, 2.0f * rr, 2.0f * rr, 1.0f);
            }
            g.setFont (juce::FontOptions (juce::jlimit (8.0f, 11.0f, laneH * 0.75f), juce::Font::bold));
            for (size_t i = 0; i < notes.size(); ++i)
            {
                float mean = 0.0f, spread = 0.0f;
                if (! laneStats (notes[i], mean, spread)) continue;
                const juce::String txt = (std::abs (mean) < 5.0f ? juce::String ("on time")
                                                                   : juce::String (juce::roundToInt (std::abs (mean))) + (mean > 0.0f ? " ms late" : " ms early"))
                                       + "  +-" + juce::String (juce::roundToInt (spread));
                const auto box = juce::Rectangle<float> ((float) lanes.getRight() - 120.0f, (float) lanes.getY() + laneH * (float) i, 116.0f, laneH);
                g.setColour (Colours::lcd.withAlpha (0.8f));
                g.fillRoundedRectangle (box.reduced (0.0f, 1.0f), 3.0f);
                g.setColour (std::abs (mean) < 15.0f ? Colours::accent2 : std::abs (mean) < 35.0f ? Colours::accent : Colours::blood);
                g.drawText (txt, box, juce::Justification::centred, false);
            }
        }
        // feet: how each kick is played (FootTech.h). A coloured line under swivel / heel-toe slide / heel down strokes,
        // the technique's mark where it starts, a dot under kicks the left foot plays
        {
            const int kickNote = (int) proc.apvts.getRawParameterValue (PercForgeProcessor::paramId (0, noteField))->load();
            const int kick2Note = (int) proc.apvts.getRawParameterValue (PercForgeProcessor::paramId (29, noteField))->load();
            std::vector<perc::FootStroke> ks;
            std::vector<int> kNotes;
            for (const auto& e : current->events)
                if (e.note == kickNote || e.note == kick2Note)
                {
                    ks.push_back ({ e.time, e.velocity, e.note == kick2Note });
                    kNotes.push_back (e.note);
                }
            perc::classifyKicks (ks);
            auto techColour = [] (perc::FootTech t)
            {
                return t == perc::FootTech::Swivel ? juce::Colour (0xffff8a3d) : t == perc::FootTech::Slide ? juce::Colour (0xff5ad1ff)
                                                                              : juce::Colour (0xffb0b0b0);
            };
            g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
            float lastMarkRight = -1e9f;
            perc::FootTech lastTech = perc::FootTech::HeelUp;
            double lastT = -1.0;
            for (size_t i = 0; i < ks.size(); ++i)
            {
                const auto lane = (size_t) (std::find (notes.begin(), notes.end(), kNotes[i]) - notes.begin());
                const float x = xAt (ks[i].t, lanes);
                const float y = (float) lanes.getY() + laneH * (float) lane;
                if (ks[i].left)
                {
                    g.setColour (Colours::text.withAlpha (0.8f));
                    g.fillEllipse (x - 1.5f, y + laneH * 0.86f, 3.0f, 3.0f);
                }
                const auto t = ks[i].tech;
                if (t != perc::FootTech::HeelUp)
                {
                    g.setColour (techColour (t));
                    g.fillRect (x - 1.5f, y + laneH * 0.8f, juce::jmax (4.0f, (float) lanes.getWidth() / 250.0f), 3.0f);
                    const bool starts = t != lastTech || ks[i].t - lastT > 0.3;
                    if (starts && x >= lastMarkRight)
                    {
                        g.drawText (perc::footTechMark (t), juce::Rectangle<float> (x + 2.0f, y - 1.0f, 18.0f, laneH * 0.5f),
                                    juce::Justification::topLeft, false);
                        lastMarkRight = x + 18.0f;
                    }
                }
                lastTech = t;
                lastT = ks[i].t;
            }
            if (! ks.empty())
            {
                // the key, at the right of the header
                g.setFont (juce::FontOptions (9.5f));
                auto key = footKey;
                g.setColour (techColour (perc::FootTech::Swivel));   g.drawText ("sw swivel", key.removeFromLeft (56), juce::Justification::centredLeft);
                g.setColour (techColour (perc::FootTech::Slide));    g.drawText ("sl heel-toe", key.removeFromLeft (62), juce::Justification::centredLeft);
                g.setColour (techColour (perc::FootTech::HeelDown)); g.drawText ("hd heel down", key.removeFromLeft (70), juce::Justification::centredLeft);
                g.setColour (Colours::text);                         g.drawText (juce::CharPointer_UTF8 ("\xe2\x80\xa2 left foot"), key, juce::Justification::centredLeft);
            }
        }
        if (cursorSec > 0.0 && cursorSec < current->length)
        {
            const float x = xAt (cursorSec, lanes);
            g.setColour (Colours::text.withAlpha (0.8f));
            g.drawVerticalLine ((int) x, (float) lanes.getY() - 4.0f, (float) lanes.getBottom());
            juce::Path tri;
            tri.addTriangle (x - 5.0f, (float) lanes.getY() - 8.0f, x + 5.0f, (float) lanes.getY() - 8.0f, x, (float) lanes.getY() - 2.0f);
            g.fillPath (tri);
        }
        // song sections: a line and a name at each start
        if (genMode && playingSong() && current->bars > 0)
        {
            int bar = 0;
            g.setFont (juce::FontOptions (10.0f));
            for (int i = 0; i < (int) song.size(); ++i)
            {
                const double at = (size_t) bar < current->barStarts.size() ? current->barStarts[(size_t) bar] / current->length
                                                                           : (double) bar / current->bars;
                const float x = xAt (at * current->length, lanes);
                g.setColour (Colours::accent.withAlpha (0.7f));
                g.drawVerticalLine ((int) x, (float) lanes.getY(), (float) lanes.getBottom());
                bar += song[(size_t) i].bars;
            }
        }
        const bool playingThis = proc.groovePlayer.nowPlaying() == current.get();
        if (spoken)
        {
            // each syllable once per time, in its row (Ta on top, the k sounds, the low ones); skipped where it would
            // overlap the one before in the same row; the one being said now lit up
            const double now = playingThis ? proc.groovePlayer.position() : -1.0;
            double lastTime = -1.0, nowTime = -1.0;
            for (const auto& e : current->events)
                if (e.say != nullptr && e.time <= now) nowTime = e.time;
            float lastRight[3] { -1e9f, -1e9f, -1e9f };
            const float rowH = (float) sayLane.getHeight() / 3.0f;
            for (int k = 1; k < 3; ++k)
            {
                g.setColour (Colours::text.withAlpha (0.05f));
                g.drawHorizontalLine (sayLane.getY() + (int) (rowH * (float) k), (float) lanes.getX(), (float) lanes.getRight());
            }
            for (const auto& e : current->events)
            {
                if (e.say == nullptr || std::abs (e.time - lastTime) < 1e-4) continue;
                lastTime = e.time;
                const float x = xAt (e.time, lanes);
                if (x < (float) lanes.getX() - 30.0f || x > (float) lanes.getRight()) continue;
                const int row = konnakol::rowOf (e.say);
                const bool lit = std::abs (e.time - nowTime) < 1e-4;
                const juce::String txt (e.say);
                const float w = (float) txt.length() * 6.5f + 2.0f;
                if (x < lastRight[row] && ! lit) continue;
                const auto box = juce::Rectangle<float> (x, (float) sayLane.getY() + rowH * (float) row, w + 8.0f, rowH);
                if (lit)
                {
                    g.setColour (sayRowColour (row));
                    g.fillRoundedRectangle (box.withWidth (w + 4.0f).translated (-2.0f, 0.0f).reduced (0.0f, 1.0f), 3.0f);
                }
                g.setColour (lit ? Colours::lcd : sayRowColour (row));
                g.setFont (juce::FontOptions (juce::jmin (11.0f, rowH - 1.0f), lit ? juce::Font::bold : juce::Font::plain));
                g.drawText (txt, box, juce::Justification::centredLeft, false);
                lastRight[row] = x + w;
            }
        }
        if (playingThis)
        {
            const float x = xAt (proc.groovePlayer.position(), lanes);
            g.setColour (Colours::accent);
            g.drawVerticalLine ((int) x, (float) lanes.getY(), (float) lanes.getBottom());
        }
    }

    PercForgeProcessor& proc;
    std::unique_ptr<juce::PropertiesFile> settings;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TextButton openButton { "Open MIDI folder..." }, revealButton { "Show folder" }, playButton { "Play" }, loopButton { "Loop" };
    juce::TextButton saveButton { "Save MIDI..." };
    // beat generator
    static constexpr int kBarChoices[] { 1, 2, 4, 8, 12, 16, 24, 32 };
    juce::TextButton filesTab { "My MIDI files" }, genTab { "Beat generator" }, jamTab { "Jam" };
    bool jamMode = false;
    std::unique_ptr<JamView> jamView;
    std::vector<int> extraLanes;   // empty lanes added to the notes picture (to click hits into)
    bool gridClick = false;
    static constexpr int kJamHeight = 258;
    juce::ComboBox styleBox, barsBox, fillBox, fillLenBox, cymBox, feelBox, sameBox, varyBox, partBox, stopsBox;
    juce::ToggleButton liveButton { "Live drummer" };
    juce::ToggleButton dynamicsButton { "Part dynamics" }, perDrum { "Drag: one track per drum" };
    juce::ToggleButton sayButton { "Say it (konnakol)" }, speakButton { "Out loud" };
    juce::ComboBox timeFeelBox, crescBox, polyBox, polyVoiceBox;
    static constexpr float kCresc[] { 0.0f, 0.5f, 1.0f, -0.5f, -1.0f };
    juce::TextButton followButton { "Kick follows the band..." };
    juce::Rectangle<int> followRect;
    std::unique_ptr<juce::FileChooser> followChooser;

    juce::String followInfo() const
    {
        const auto& f = beatgen::followPattern();
        if (proc.isListening()) return "Play your song: PercForge listens on its Trigger input";
        if (f.beats.empty()) return {};
        const int bars = (int) std::lround (f.length / 4.0);
        return juce::String (gen.follow ? "Kick follows: " : "Kick follow is off: ") + juce::String ((int) f.beats.size()) + " notes over "
               + juce::String (juce::jmax (1, bars)) + (bars == 1 ? " bar" : " bars");
    }

    void updateFollowButton()
    {
        followButton.setButtonText (proc.isListening() ? "Stop listening" : gen.follow ? "Kick follows the band: on" : "Kick follows the band...");
        const auto info = followInfo();
        followButton.setTooltip ((info.isNotEmpty() ? info + ". " : juce::String())
                                 + "The kick plays where the band plays: take the rhythm from a bass or guitar MIDI file, or "
                                   "listen to it on PercForge's Trigger input while your song plays");
        repaint (followRect);
    }

    void followMenu()
    {
        if (proc.isListening()) { stopListening(); return; }
        juce::PopupMenu m;
        const bool have = ! beatgen::followPattern().beats.empty();
        m.addItem (1, "Off (the style's own kick)", true, ! gen.follow);
        m.addItem (2, "On (the rhythm taken last time)", have, gen.follow && have);
        m.addSeparator();
        m.addItem (3, "Take the rhythm from a MIDI file (bass, guitar)...");
        m.addItem (4, "Listen: play your song into the Trigger input");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (followButton), [this] (int r)
        {
            if (r == 1 || r == 2) { gen.follow = r == 2; updateFollowButton(); regenerate (true); }
            if (r == 3) chooseFollowFile();
            if (r == 4) { proc.setListening (true); updateFollowButton(); repaint(); }
        });
    }

    void stopListening()
    {
        proc.setListening (false);
        double barStart = 0.0, barLen = 4.0;
        const auto hits = proc.heardHits (barStart, barLen);
        if (hits.size() >= 2)
        {
            setFollow (beatgen::makeFollow (hits, barLen, barStart < 0.0 ? -1.0 : barStart));
            gen.follow = true;
        }
        updateFollowButton();
        regenerate (true);
    }

    void chooseFollowFile()
    {
        followChooser = std::make_unique<juce::FileChooser> ("A MIDI file with the band's rhythm (bass or guitar)", folder, "*.mid;*.midi");
        followChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            auto pattern = followFromMidi (f);
            if (pattern.beats.empty()) return;
            setFollow (pattern);
            gen.follow = true;
            updateFollowButton();
            regenerate (true);
        });
    }

    // the note starts of a MIDI file in quarter notes: the melodic channels (not 10, the drums) if there are any
    static beatgen::FollowPattern followFromMidi (const juce::File& f)
    {
        juce::FileInputStream in (f);
        juce::MidiFile mf;
        if (! in.openedOk() || ! mf.readFrom (in) || mf.getTimeFormat() <= 0) return {};
        const double tpq = mf.getTimeFormat();
        std::vector<double> melodic, all;
        int num = 4, den = 4;
        bool sigFound = false;
        for (int t = 0; t < mf.getNumTracks(); ++t)
            for (const auto* ev : *mf.getTrack (t))
            {
                const auto& m = ev->message;
                if (m.isTimeSignatureMetaEvent() && ! sigFound) { m.getTimeSignatureInfo (num, den); sigFound = true; }
                if (! m.isNoteOn() || m.getVelocity() == 0) continue;
                all.push_back (m.getTimeStamp() / tpq);
                if (m.getChannel() != 10) melodic.push_back (m.getTimeStamp() / tpq);
            }
        return beatgen::makeFollow (melodic.empty() ? all : melodic, num * 4.0 / juce::jmax (1, den));
    }

    void setFollow (const beatgen::FollowPattern& p)
    {
        beatgen::followPattern() = p;
        juce::String t (p.length, 4);
        t << ";";
        for (double b : p.beats) t << juce::String (b, 4) << " ";
        settings->setValue ("genFollow", t);
        settings->saveIfNeeded();
    }

    void loadFollow()
    {
        const auto t = settings->getValue ("genFollow");
        beatgen::FollowPattern p;
        p.length = t.upToFirstOccurrenceOf (";", false, false).getDoubleValue();
        for (const auto& b : juce::StringArray::fromTokens (t.fromFirstOccurrenceOf (";", false, false), " ", ""))
            if (b.isNotEmpty()) p.beats.push_back (b.getDoubleValue());
        if (p.length > 0.0 && ! p.beats.empty()) beatgen::followPattern() = p;
    }

    // one track per drum: grouped the way a mix is (kick, snare, hats, toms, cymbals, ride, the rest)
    static int drumGroup (int note)
    {
        switch (note)
        {
            case 35: case 36: return 0;
            case 37: case 38: case 39: case 40: return 1;
            case 22: case 23: case 26: case 42: case 44: case 46: case 21: return 2;
            case 41: case 43: case 45: case 47: case 48: case 50: case 58: case 33: return 3;
            case 49: case 52: case 55: case 57: case 28: case 29: case 31: case 32: case 34: return 4;
            case 51: case 53: case 59: return 5;
            default: return 6;
        }
    }
    static juce::File perDrumFile (const juce::File& f) { return f.getSiblingFile (f.getFileNameWithoutExtension() + "_per_drum.mid"); }
    juce::TextButton wholeSong { "Make a whole song" }, editSteps { "Edit steps" };
    StepEditor stepEditor;
    bool editing = false;
    int editOrigin = 0;   // the style number the editor started from (back to it on Done without saving)

    // styles, grouped (styles added later sit under their group; the item id stays the style number + 1); yours last
    void fillStyleBox()
    {
        styleBox.clear (juce::dontSendNotification);
        const auto& st = beatgen::styles();
        juce::StringArray groups;
        for (const auto& x : st) groups.addIfNotAlreadyThere (x.group);
        for (const auto& group : groups)
        {
            styleBox.addSectionHeading (group);
            for (int i = 0; i < (int) st.size(); ++i)
                if (group == st[(size_t) i].group) styleBox.addItem (st[(size_t) i].name, i + 1);
        }
        const auto& u = beatgen::userStyles();
        if (std::any_of (u.begin(), u.end(), [] (const auto& x) { return x != nullptr; }))
        {
            styleBox.addSectionHeading ("Your styles");
            for (int i = 0; i < (int) u.size(); ++i)
                if (u[(size_t) i] != nullptr) styleBox.addItem (u[(size_t) i]->name, beatgen::kUserStyleBase + i + 1);
        }
    }

    void saveUserStyles()
    {
        settings->setValue ("userStyles", juce::String (beatgen::userStylesToText()));
        settings->saveIfNeeded();
        fillStyleBox();
    }

    void openEditor()
    {
        editOrigin = gen.style;
        stepEditor.edit (gen.style);
        editing = true;
        editSteps.setButtonText ("Close editor");
        showMode();
    }

    void hideEditor()
    {
        editing = false;
        editSteps.setButtonText ("Edit steps");
        beatgen::editedStyle().reset();
        showMode();
    }

    // saved: the generator plays the saved style (editOrigin); not saved: back to the style it started from
    void closeEditor (bool saved)
    {
        juce::ignoreUnused (saved);
        editing = false;
        editSteps.setButtonText ("Edit steps");
        if (gen.style == beatgen::kEditStyle || saved) gen.style = editOrigin;
        for (auto& sec : song) if (sec.style == beatgen::kEditStyle) sec.style = editOrigin;
        beatgen::editedStyle().reset();
        showGenSettings();
        showMode();
        regenerate (false);
    }
    juce::ToggleButton crashStart { "Crash at the start" };
    juce::Slider variation, swing;
    juce::TextButton newButton { "New variation (dice)" }, surpriseButton { "Surprise me" };
    juce::TextButton undoButton { "Undo" }, redoButton { "Redo" }, favButton { "Favourites" };
    juce::ToggleButton practiceButton { "Practice" };
    juce::TextButton zeroButton { "Zero it" };
    // undo / redo of the generator (each groove you made: Surprise me, dice, any change)
    std::vector<GenState> history;
    int historyPos = -1;
    double lastRemember = 0.0;
    // practice: your notes against the groove
    std::vector<Mark> marks;
    std::map<int, std::deque<float>> laneMs;   // lane note -> your last offsets (ms, + = late)
    double practiceZeroMs = 0.0;
    int voiceRetry = 0;
    std::deque<std::shared_ptr<perc::GrooveSeq>> practiceSeqs;

    // ---------------------------------------------------------------- the character view (drummer shape + sliders)
    int genView = 0;   // 0 = the drummer shape, 2 = More settings (every setting)
    juce::TextButton moreButton { "More settings" };
    juce::ComboBox drummerBox;
    juce::Rectangle<int> editingRect;
    // what the shape and sliders change: the selected section of the song, or the one groove
    juce::String editingText() const
    {
        if (playingSong() && juce::isPositiveAndBelow (songSel, (int) song.size()))
        {
            const auto& sec = song[(size_t) songSel];
            return "EDITING SECTION " + juce::String (songSel + 1) + ": " + (sec.part != beatgen::kGroove ? juce::String (beatgen::partName (sec.part)) + ", " : juce::String())
                 + juce::String (sec.bars) + (sec.bars == 1 ? " bar" : " bars") + "   (click another section to edit it)";
        }
        return "EDITING THIS GROOVE";
    }
    groovechar::Radar radar;
    groovechar::AxisSlider pushAxis { "Laid back", "Pushed", Colours::character, "The backbeat behind the beat (laid back) or on top of it (pushed)." },
        looseAxis { "Tight", "Loose", Colours::accent2, "A machine (every hit exactly on time) .. a loose player (hands wander in time and level)." },
        hatsAxis { "Closed hats", "Open, washy", Colours::body, "The hi-hat foot: clamped shut .. loose, hats sizzling and opening." };
    static constexpr int kFillsSteps[5] { 0, 8, 4, 2, 1 };   // fills choices -> fillEvery
    static constexpr int kFillSizes[5] { 4, 3, 0, 1, 2 };    // fill size choices -> fillLength
    groovechar::StepChoice fillSizeStep { "Fill size", { "one hit", "pickup", "1 beat", "2 beats", "bar" }, "How long each fill is" };
    double lastLiveRegen = 0.0;
    static constexpr int kCharHeight = 440;
    int genHeight() const { return genView == 2 ? kGenHeight : kCharHeight; }

    std::vector<juce::Component*> charControls()
    {
        return { &radar, &pushAxis, &looseAxis, &hatsAxis, &fillSizeStep, &drummerBox };
    }
    bool inView (juce::Component* c)
    {
        for (juce::Component* k : { (juce::Component*) &styleBox, (juce::Component*) &partBox, (juce::Component*) &barsBox, (juce::Component*) &ownTempo,
                                    (juce::Component*) &tempo, (juce::Component*) &newButton, (juce::Component*) &surpriseButton,
                                    (juce::Component*) &eachLoop, (juce::Component*) &editSteps, (juce::Component*) &songOn, (juce::Component*) &addSection,
                                    (juce::Component*) &removeSection, (juce::Component*) &moveLeft, (juce::Component*) &moveRight,
                                    (juce::Component*) &clearSong, (juce::Component*) &wholeSong, (juce::Component*) &dynamicsButton,
                                    (juce::Component*) &liveButton, (juce::Component*) &polyBox, (juce::Component*) &polyVoiceBox,
                                    (juce::Component*) &undoButton, (juce::Component*) &redoButton, (juce::Component*) &favButton })
            if (c == k) return true;   // in every view
        const bool mapOnly = c == &radar || c == &pushAxis || c == &looseAxis || c == &hatsAxis
                          || c == &fillSizeStep || c == &drummerBox;
        return genView == 2 ? ! mapOnly : mapOnly;
    }

    // the drummer's six corners (0..1) for a section: busy, ghost notes, fills, swing, cymbals, loud;
    // where a setting is "the style's own", the corner shows where the style sits
    static int fillsStepOf (int fillEvery)
    {
        int fs = 0;
        for (int i = 0; i < 5; ++i)
            if (std::abs (kFillsSteps[i] - fillEvery) < std::abs (kFillsSteps[fs] - fillEvery)) fs = i;
        return fs;
    }
    static float styleGhostsOf (const beatgen::Style& st) { return st.ghosts ? 0.35f : 0.05f; }
    static std::array<float, groovechar::Radar::kAxes> shapeOf (const beatgen::Settings& s)
    {
        const auto& st = beatgen::styleOf (s.style);
        return { s.variation, s.ghosts < 0.0f ? styleGhostsOf (st) : s.ghosts, (float) fillsStepOf (s.fillEvery) / 4.0f,
                 s.swing < 0.0f ? st.swing : s.swing, s.cymbals < 0.0f ? 0.35f : s.cymbals, (s.loud + 1.0f) * 0.5f };
    }

    struct DrummerShape { const char* name; const char* tip; float variation, ghosts; int fills; float swing, cymbals, push, loose, loud, hats; };
    // starting shapes (swing < 0 = the style's own); the style stays as chosen
    static constexpr DrummerShape kDrummers[6] {
        { "Session (tidy)", "Plays it as written, clean and steady",          0.2f, 0.1f, 2, -1.0f, 0.3f, 0.0f, -0.4f, 0.0f, -0.3f },
        { "Jazz (loose)", "Swung, ghosts and ride, behind the beat, loose", 0.55f, 0.5f, 2, 0.65f, 0.7f, -0.3f, 0.7f, -0.3f, 0.0f },
        { "Punk (busy)", "Straight, loud, on top of the beat, washy hats",  0.75f, 0.1f, 3, 0.0f, 0.6f, 0.7f, 0.3f, 0.8f, 0.6f },
        { "Funk (ghosts)", "Lots of ghost notes, a little swing, tight",    0.45f, 0.9f, 2, 0.2f, 0.35f, -0.2f, -0.2f, 0.0f, 0.2f },
        { "Metal (tight)", "Machine tight, loud, no ghosts, fills often",   0.3f, 0.0f, 3, 0.0f, 0.6f, 0.3f, -1.0f, 0.9f, -0.5f },
        { "Reggae (back)", "Way behind the beat, relaxed, few fills",       0.3f, 0.3f, 1, 0.3f, 0.3f, -1.0f, 0.2f, -0.2f, 0.0f },
    };

    void setupCharacter()
    {
        genView = settings->getIntValue ("genView", 0) == 2 ? 2 : 0;
        moreButton.setTooltip ("Every setting of the beat generator (cymbal, stops, follow the band, ...)");
        moreButton.setClickingTogglesState (true);
        moreButton.setColour (juce::TextButton::buttonOnColourId, Colours::accent2.withAlpha (0.45f));
        moreButton.setToggleState (genView == 2, juce::dontSendNotification);
        moreButton.onClick = [this]
        {
            genView = moreButton.getToggleState() ? 2 : 0;
            moreButton.setButtonText (genView == 2 ? "Back to the drummer" : "More settings");
            settings->setValue ("genView", genView);
            settings->saveIfNeeded();
            showGenSettings();
            showMode();
            resized();
            repaint();
        };
        moreButton.setButtonText (genView == 2 ? "Back to the drummer" : "More settings");
        addChildComponent (moreButton);
        drummerBox.setTextWhenNothingSelected ("Start from a drummer...");
        drummerBox.setTooltip ("Sets the shape and sliders like this kind of drummer; the style stays");
        for (int i = 0; i < 6; ++i) drummerBox.addItem (juce::String (kDrummers[i].name) + ": " + kDrummers[i].tip, i + 1);
        drummerBox.onChange = [this]
        {
            const int i = drummerBox.getSelectedId() - 1;
            if (i < 0) return;
            const auto& d = kDrummers[i];
            gen.variation = d.variation;
            gen.ghosts = d.ghosts;
            gen.fillEvery = kFillsSteps[d.fills];
            gen.swing = d.swing < 0.0f ? beatgen::styleOf (gen.style).swing : d.swing;
            gen.cymbals = d.cymbals;
            gen.push = d.push;
            gen.loose = d.loose;
            gen.loud = d.loud;
            gen.hats = d.hats;
            drummerBox.setSelectedId (0, juce::dontSendNotification);
            characterChanged (true);
        };
        for (auto* c : charControls()) addChildComponent (c);
        radar.names = { "Busy", "Ghost notes", "Fills", "Swing", "Cymbals", "Loud" };
        radar.onChange = [this] (int axis, bool done)
        {
            const float v = radar.values[(size_t) axis];
            switch (axis)
            {
                case 0: gen.variation = v; break;
                case 1: gen.ghosts = v; break;
                case 2: gen.fillEvery = kFillsSteps[juce::jlimit (0, 4, juce::roundToInt (v * 4.0f))]; break;
                case 3: gen.swing = v; break;
                case 4: gen.cymbals = v; break;
                default: gen.loud = 2.0f * v - 1.0f; break;
            }
            characterChanged (done);
        };
        pushAxis.onChange = [this] (bool done) { gen.push = pushAxis.value; characterChanged (done); };
        looseAxis.onChange = [this] (bool done) { gen.loose = looseAxis.value; characterChanged (done); };
        hatsAxis.onChange = [this] (bool done) { gen.hats = hatsAxis.value; characterChanged (done); };
        fillSizeStep.onChange = [this] { gen.fillLength = kFillSizes[fillSizeStep.selected]; characterChanged (true); };
    }

    // a character control moved: the other views follow, and the groove is rolled again (while dragging, a few
    // times a second; playing picks it up at the next loop)
    void characterChanged (bool done)
    {
        showGenSettings();
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (done || now - lastLiveRegen > 150.0)
        {
            lastLiveRegen = now;
            regenerate (false);
        }
    }

    void showCharacter()
    {
        const auto& st = beatgen::styleOf (gen.style);
        pushAxis.value = gen.push;
        looseAxis.value = gen.loose;
        hatsAxis.value = gen.hats;
        int fz = 0;
        for (int i = 0; i < 5; ++i)
            if (kFillSizes[i] == gen.fillLength) fz = i;
        fillSizeStep.selected = fz;
        radar.values = shapeOf (gen);
        radar.style = { 0.3f, styleGhostsOf (st), 0.5f, st.swing, 0.35f, 0.5f };
        auto pct = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; };
        static const char* fillWords[5] { "never", "every 8 bars", "every 4 bars", "every 2 bars", "every bar" };
        radar.valueText = { pct (radar.values[0]), gen.ghosts < 0.0f ? juce::String ("the style's own") : pct (gen.ghosts),
                            juce::String (fillWords[fillsStepOf (gen.fillEvery)]), pct (radar.values[3]),
                            gen.cymbals < 0.0f ? juce::String ("the style's own") : pct (gen.cymbals),
                            gen.loud < -0.05f ? "softer" : gen.loud > 0.05f ? "louder" : "as written" };
        for (auto* c : charControls()) c->repaint();
    }

    void layoutCharacter (juce::Rectangle<int> r)
    {
        genLabels.clear();
        {
            // style, part, length, a drummer to start from, tempo, more settings
            auto row = r.removeFromTop (44);
            auto cell = [this, &row] (int w, const juce::String& label, juce::Component& c)
            {
                auto a = row.removeFromLeft (w);
                row.removeFromLeft (10);
                genLabels.push_back ({ a.removeFromTop (14), label });
                c.setBounds (a.removeFromTop (28));
            };
            const int flex = juce::jmax (100, (row.getWidth() - (112 + 90 + 90 + 100 + 60)) / 2);
            cell (flex, "STYLE", styleBox);
            cell (112, "PART", partBox);
            cell (90, "LENGTH", barsBox);
            cell (flex, "DRUMMER", drummerBox);
            cell (90, "TEMPO", ownTempo);
            cell (100, " ", tempo);
        }
        r.removeFromTop (8);
        // the song first: click a section and the drummer below edits it
        layoutSongRows (r);
        r.removeFromTop (6);
        editingRect = r.removeFromTop (16);
        r.removeFromTop (4);
        auto body = r;
        auto actions = body.removeFromBottom (28);
        newButton.setBounds (actions.removeFromLeft (140).reduced (0, 1));
        actions.removeFromLeft (6);
        surpriseButton.setBounds (actions.removeFromLeft (105).reduced (0, 1));
        actions.removeFromLeft (6);
        undoButton.setBounds (actions.removeFromLeft (52).reduced (0, 1));
        redoButton.setBounds (actions.removeFromLeft (52).reduced (0, 1));
        actions.removeFromLeft (6);
        favButton.setBounds (actions.removeFromLeft (92).reduced (0, 1));
        actions.removeFromLeft (8);
        editSteps.setBounds (actions.removeFromRight (100).reduced (0, 1));
        actions.removeFromRight (8);
        eachLoop.setBounds (actions.reduced (0, 1));
        body.removeFromBottom (8);
        radar.setBounds (body.removeFromLeft (juce::jmin (440, body.getWidth() / 2)));
        body.removeFromLeft (14);
        const int rowH = juce::jlimit (18, 28, (body.getHeight() - 4 * 8) / 5);
        body = body.withSizeKeepingCentre (body.getWidth(), 5 * rowH + 4 * 8);
        {
            auto polyRow = body.removeFromBottom (rowH);
            body.removeFromBottom (8);
            polyBox.setBounds (polyRow.removeFromLeft (polyRow.getWidth() * 3 / 5).reduced (0, 1));
            polyRow.removeFromLeft (8);
            polyVoiceBox.setBounds (polyRow.reduced (0, 1));
        }
        for (juce::Component* c : { (juce::Component*) &pushAxis, (juce::Component*) &looseAxis,
                                    (juce::Component*) &hatsAxis, (juce::Component*) &fillSizeStep })
        {
            c->setBounds (body.removeFromTop (rowH));
            body.removeFromTop (8);
        }
    }

    beatgen::Settings gen;
    juce::File genFile;
    double genBpm = 120.0, genHostBpm = 0.0;
    juce::ToggleButton ownTempo { "Own tempo" };
    juce::ComboBox eachLoop;
    std::shared_ptr<perc::GrooveSeq> queuedSeq;
    std::vector<beatgen::Hit> queuedHits;
    beatgen::Settings queuedGen;
    double queuedBpm = 120.0;
    std::vector<beatgen::Settings> queuedSong;
    // the song
    static constexpr int kGenHeight = 306;
    std::vector<beatgen::Settings> song;
    int songSel = -1;
    juce::ToggleButton songOn { "Play the song" };
    juce::TextButton addSection { "+ Add to song" }, removeSection { "Remove" }, moveLeft { "<" }, moveRight { ">" }, clearSong { "Clear" };
    juce::Rectangle<int> songRect, songHint;
    juce::Slider tempo;
    bool genMode = false;
    juce::Rectangle<int> genRect;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> genLabels;
    juce::TextButton humButton { "HUMANIZE" }, humPresets { "Presets" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> humOnAttachment;
    struct HumKnob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };
    std::array<HumKnob, PercForgeProcessor::kHumanSpecs.size()> humKnobs;
    juce::Rectangle<int> humRect;
    TriggerStrip trigStrip;
    GrooveDragHandle dragHandle;
    juce::String savedMessage;
    juce::ToggleButton autoPlay { "Play on click" }, keepPlaying { "Keep playing when closed" };
    double cursorSec = 0.0;   // where Play starts; a click in the notes picture puts it there
    juce::TextEditor filter;
    juce::ListBox list { "grooves" };
    juce::File folder;
    juce::Array<juce::File> files;
    juce::Array<int> shown;
    std::shared_ptr<perc::GrooveSeq> current;
    juce::Rectangle<int> folderRect, rollRect;
    bool wasPlaying = false, dragging = false;
};
