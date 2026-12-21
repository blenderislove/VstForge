#pragma once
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
    explicit GroovesView (PercForgeProcessor& p) : proc (p), trigStrip (p)
    {
        addAndMakeVisible (trigStrip);
        juce::PropertiesFile::Options o;
        o.applicationName = "PercForge";
        o.filenameSuffix = ".settings";
        o.folderName = "PercForge";
        o.osxLibrarySubFolder = "Application Support";
        settings = std::make_unique<juce::PropertiesFile> (o);

        dragHandle.fileToDrag = [this] { return genMode && perDrum.getToggleState() ? perDrumFile (genFile) : currentFile(); };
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
        if (keepPlaying.getToggleState()) dropQueued();
        else proc.groovePlayer.stop();
    }

    // Play / Stop: the generated groove, or the MIDI file picked in the list (also from the 3D kit's Play button)
    void togglePlay()
    {
        if (proc.groovePlayer.nowPlaying() != nullptr) proc.groovePlayer.stop();
        else if (genMode) playCurrent();
        else play (list.getSelectedRow());
    }

    void tick()
    {
        trigStrip.tick();
        const bool playing = proc.groovePlayer.nowPlaying() != nullptr;
        playButton.setButtonText (playing ? "Stop" : "Play");
        if (playing || wasPlaying)
            repaint (rollRect);
        wasPlaying = playing;
        if (genMode && proc.hostBpm.load() > 0.0 && std::abs (proc.hostBpm.load() - genHostBpm) > 0.01)
            regenerate (false);   // the song's tempo changed (the file is written in it, also with an own tempo)
        updateQueue();
        if (proc.isListening())
            followButton.setButtonText ("Stop listening (" + juce::String (proc.heardCount()) + " hits)");
    }

    void paint (juce::Graphics& g) override
    {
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
            drawSong (g);
        }
        g.drawText (savedMessage.isNotEmpty() ? savedMessage
                    : genMode ? juce::String()
                    : folder.isDirectory() ? folder.getFullPathName() + "   (" + juce::String (files.size()) + " MIDI files)"
                                           : juce::String ("Choose a folder with MIDI drum grooves (.mid). Subfolders are included."),
                    folderRect, juce::Justification::centredLeft, true);
        drawRoll (g, rollRect);
    }

    void resized() override
    {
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
        top.removeFromLeft (14);
        openButton.setBounds (top.removeFromLeft (150).reduced (0, 2));
        top.removeFromLeft (6);
        revealButton.setBounds (top.removeFromLeft (100).reduced (0, 2));
        top.removeFromLeft (10);
        if (genMode)
        {
            // the generator's views: the groove map, the drummer's shape, or every setting
            auto tabs = top.removeFromRight (330);
            for (auto* b : { &mapTab, &drummerTab, &moreTab }) b->setBounds (tabs.removeFromLeft (110).reduced (2, 2));
        }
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
        filter.setBounds (bar.removeFromRight (260).reduced (0, 2));
        r.removeFromTop (6);
        // the generator's settings need a fixed strip; the notes picture gets the rest
        rollRect = genMode ? r.withTrimmedTop (genHeight() + 8) : r.removeFromBottom (juce::jmax (180, r.getHeight() * 2 / 5));
        if (! genMode) r.removeFromBottom (6);
        list.setBounds (r);
        genRect = r.withHeight (genHeight());
        layoutGenerator (genRect.reduced (8));
        stepEditor.setBounds (rollRect);
        sayButton.setBounds (rollRect.reduced (8).removeFromTop (18).removeFromRight (150));
        showMode();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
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
        // a click (not a drag) in the notes picture: the cursor goes there, and playing jumps there
        if (dragging || e.getDistanceFromDragStart() > 6 || current == nullptr || current->length <= 0.0) return;
        const auto lanes = rollLanes();
        if (! lanes.contains (e.getMouseDownPosition())) return;
        cursorSec = juce::jlimit (0.0, current->length, (double) (e.getMouseDownX() - lanes.getX()) / lanes.getWidth() * current->length);
        if (proc.groovePlayer.nowPlaying() == current.get()) proc.groovePlayer.seek (cursorSec);
        repaint (rollRect);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        // drag the selected groove out of the picture, into the DAW
        if (rollRect.contains (e.getMouseDownPosition()) && e.getDistanceFromDragStart() > 6 && ! dragging)
            if (auto f = currentFile(); f.existsAsFile())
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
        for (auto* b : { &filesTab, &genTab })
        {
            b->setRadioGroupId (77);
            b->setClickingTogglesState (true);
            addAndMakeVisible (b);
        }
        filesTab.onClick = [this] { if (filesTab.getToggleState()) setMode (false); };
        genTab.onClick   = [this] { if (genTab.getToggleState()) setMode (true); };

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
        surpriseButton.setTooltip ("Roll everything: a style from the same family, length, fills, variation");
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
        for (auto* b : { &barsBox, &fillBox, &fillLenBox, &cymBox, &feelBox, &sameBox, &varyBox, &partBox, &stopsBox, &timeFeelBox, &crescBox }) b->onChange = changed;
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
        return { &styleBox, &editSteps, &partBox, &wholeSong, &barsBox, &fillBox, &fillLenBox, &feelBox, &sameBox, &varyBox, &cymBox, &crashStart, &variation, &swing, &newButton, &surpriseButton, &stopsBox, &dynamicsButton, &liveButton, &crescBox, &timeFeelBox, &followButton, &perDrum,
                 &ownTempo, &tempo, &eachLoop, &songOn, &addSection, &removeSection, &moveLeft, &moveRight, &clearSong };
    }

    void layoutGenerator (juce::Rectangle<int> r)
    {
        if (genView != 2) { layoutCharacter (r); return; }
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
        layoutSongRows (r);
    }

    // the song's rows (under every view of the generator)
    void layoutSongRows (juce::Rectangle<int>& r)
    {
        auto row4 = r.removeFromTop (26);
        songOn.setBounds (row4.removeFromLeft (120));
        for (auto* b : { &addSection, &removeSection, &moveLeft, &moveRight, &clearSong, &wholeSong })
        {
            b->setBounds (row4.removeFromLeft (b == &addSection ? 120 : b == &wholeSong ? 150 : b == &moveLeft || b == &moveRight ? 36 : 80).reduced (0, 1));
            row4.removeFromLeft (6);
        }
        row4.removeFromLeft (6);
        dynamicsButton.setBounds (row4.removeFromLeft (130));
        liveButton.setBounds (row4.removeFromLeft (120));
        songHint = row4.withTrimmedLeft (6);
        r.removeFromTop (6);
        songRect = r.removeFromTop (34);
    }

    void updateTempoEnabled()
    {
        tempo.setEnabled (ownTempo.getToggleState());
        tempo.setAlpha (ownTempo.getToggleState() ? 1.0f : 0.45f);
    }

    void setMode (bool generator)
    {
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
        for (auto* b : { &mapTab, &drummerTab, &moreTab }) b->setVisible (genMode);
        stepEditor.setVisible (genMode && editing);
        sayButton.setVisible (genMode && ! editing);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &list, &filter, &openButton, &revealButton, &autoPlay })
            c->setVisible (! genMode);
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

    // a random style from the same family (metal stays metal), fills and variation; keepLength for "every loop"
    static beatgen::Settings surprised (beatgen::Settings s, bool keepLength)
    {
        auto& r = juce::Random::getSystemRandom();
        const auto& st = beatgen::styles();
        juce::Array<int> family;
        const auto fam = beatgen::familyOf (st[(size_t) beatgen::baseStyleOf (s.style)]);   // your own style: its base's family
        for (int i = 0; i < (int) st.size(); ++i)
            if (beatgen::familyOf (st[(size_t) i]) == fam && (i != s.style || ! keepLength)) family.add (i);
        if (! family.isEmpty()) s.style = family[r.nextInt (family.size())];
        if (! keepLength)
        {
            const int barsPick[] { 2, 4, 4, 8, 8, 16 };
            s.bars = barsPick[r.nextInt (6)];
            const int fillPick[] { 0, 2, 4, 4, 8 };
            s.fillEvery = juce::jmin (s.bars, fillPick[r.nextInt (5)]);
            s.fillLength = r.nextInt (5);
        }
        s.variation = 0.1f + 0.7f * r.nextFloat();
        s.swing = beatgen::styleOf (s.style).swing;
        if (! keepLength)
        {
            const int dicePick[] { 2, 4, 4, 8, 0 };
            s.diceEvery = dicePick[r.nextInt (5)];
            const int varyPick[] { 0, 2, 4, 4 };
            s.varyEvery = varyPick[r.nextInt (4)];
        }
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
        dragHandle.repaint();
        repaint();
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
            g.drawFittedText (text, r.reduced (r.getWidth() < 34.0f ? 1.0f : 4.0f, 1.0f).toNearestInt(),
                              r.getWidth() < 34.0f ? juce::Justification::centred : juce::Justification::centredLeft, 2, 0.6f);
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
    juce::Rectangle<int> rollLanes() const
    {
        auto r = rollRect.reduced (8);
        r.removeFromTop (16);
        r.removeFromLeft (kLabelW);
        return r;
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
        // the feet key (drawn with the kicks below) takes the right of the header, left of the Say toggle
        auto footKey = head.withTrimmedRight (sayButton.isVisible() ? 160 : 0);
        footKey = footKey.removeFromRight (250);
        head.setRight (footKey.getX() - 6);
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (genMode ? genInfo()
                            : currentFile().getFileNameWithoutExtension() + "   " + juce::String (current->bpm, 0) + " BPM, "
                                  + juce::String (current->bars) + (current->bars == 1 ? " bar" : " bars") + "     drag this onto a track",
                    head, juce::Justification::centredLeft, true);
        // lanes: the notes used, low (kick) at the bottom
        std::vector<int> notes;
        for (const auto& e : current->events)
            if (std::find (notes.begin(), notes.end(), e.note) == notes.end()) notes.push_back (e.note);
        std::sort (notes.begin(), notes.end(), std::greater<int>());
        const int labelW = kLabelW;
        // konnakol: a lane under the notes with what is said on each stroke (generated grooves only)
        const bool spoken = sayButton.getToggleState()
                            && std::any_of (current->events.begin(), current->events.end(), [] (const perc::GrooveSeq::Event& e) { return e.say != nullptr; });
        auto sayLane = spoken ? r.removeFromBottom (18) : juce::Rectangle<int>();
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
            g.setColour (Colours::dimText);
            g.drawText (name, labels.getX(), (int) y, labelW - 6, (int) laneH, juce::Justification::centredRight, true);
        }
        // bars and beats
        const double barSec = current->length / current->bars;
        for (int b = 0; b <= current->bars; ++b)
        {
            const double at = (size_t) b < current->barStarts.size() ? current->barStarts[(size_t) b] : b * barSec;
            const float x = (float) lanes.getX() + (float) lanes.getWidth() * (float) (at / current->length);
            g.setColour (Colours::outline);
            g.drawVerticalLine ((int) x, (float) lanes.getY(), (float) lanes.getBottom());
        }
        for (const auto& e : current->events)
        {
            const auto lane = (size_t) (std::find (notes.begin(), notes.end(), e.note) - notes.begin());
            const float x = (float) lanes.getX() + (float) lanes.getWidth() * (float) (e.time / current->length);
            const float y = (float) lanes.getY() + laneH * (float) lane;
            g.setColour (Colours::accent2.withAlpha (0.35f + 0.65f * e.velocity));
            g.fillRect (x, y + laneH * 0.15f, juce::jmax (2.0f, (float) lanes.getWidth() / 400.0f), laneH * 0.7f);
        }
        // feet: how each kick is played (FootTech.h). A coloured line under swivel / heel-toe slide / heel down strokes,
        // the technique's mark where it starts, a dot under kicks the left foot plays
        {
            const int noteField = perc::fieldIndex ("note");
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
                const float x = (float) lanes.getX() + (float) lanes.getWidth() * (float) (ks[i].t / current->length);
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
            const float x = (float) lanes.getX() + (float) lanes.getWidth() * (float) (cursorSec / current->length);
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
                const float x = (float) lanes.getX() + (float) lanes.getWidth() * (float) at;
                g.setColour (Colours::accent.withAlpha (0.7f));
                g.drawVerticalLine ((int) x, (float) lanes.getY(), (float) lanes.getBottom());
                bar += song[(size_t) i].bars;
            }
        }
        const bool playingThis = proc.groovePlayer.nowPlaying() == current.get();
        if (spoken)
        {
            // each syllable once per time; skipped where they would overlap; the one being played now lit up
            const int sayX = lanes.getX();
            g.setColour (Colours::dimText);
            g.setFont (juce::FontOptions (10.0f));
            g.drawText ("Say", labels.getX(), sayLane.getY(), labelW - 6, sayLane.getHeight(), juce::Justification::centredRight, true);
            const double now = playingThis ? proc.groovePlayer.position() : -1.0;
            double lastTime = -1.0, nowTime = -1.0;
            for (const auto& e : current->events)
                if (e.say != nullptr && e.time <= now) nowTime = e.time;
            float lastRight = -1e9f;
            for (const auto& e : current->events)
            {
                if (e.say == nullptr || std::abs (e.time - lastTime) < 1e-4) continue;
                lastTime = e.time;
                const float x = (float) sayX + (float) lanes.getWidth() * (float) (e.time / current->length);
                const bool lit = std::abs (e.time - nowTime) < 1e-4;
                const juce::String txt (e.say);
                const float w = (float) txt.length() * 6.5f + 2.0f;
                if (x < lastRight && ! lit) continue;
                g.setColour (lit ? Colours::accent : txt == "Ta" ? Colours::text : Colours::dimText);
                g.setFont (juce::FontOptions (lit ? 12.0f : 10.0f, lit ? juce::Font::bold : juce::Font::plain));
                g.drawText (txt, juce::Rectangle<float> (x, (float) sayLane.getY(), w + 8.0f, (float) sayLane.getHeight()), juce::Justification::centredLeft, false);
                lastRight = x + w;
            }
        }
        if (playingThis)
        {
            const float x = (float) lanes.getX() + (float) lanes.getWidth() * (float) (proc.groovePlayer.position() / current->length);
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
    juce::TextButton filesTab { "My MIDI files" }, genTab { "Beat generator" };
    juce::ComboBox styleBox, barsBox, fillBox, fillLenBox, cymBox, feelBox, sameBox, varyBox, partBox, stopsBox;
    juce::ToggleButton liveButton { "Live drummer" };
    juce::ToggleButton dynamicsButton { "Part dynamics" }, perDrum { "Drag: one track per drum" };
    juce::ToggleButton sayButton { "Say it (konnakol)" };
    juce::ComboBox timeFeelBox, crescBox;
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

    // ---------------------------------------------------------------- the character views (Groove map, Drummer)
    int genView = 0;   // 0 = the groove map, 1 = the drummer's shape, 2 = More (every setting)
    juce::TextButton mapTab { "Groove map" }, drummerTab { "Drummer" }, moreTab { "More" };
    groovechar::MapPad mapPad;
    groovechar::AxisSlider swingAxis { "Straight", "Swung", Colours::motion, "Straight eighths .. a shuffle." },
        pushAxis { "Laid back", "Pushed", Colours::character, "The backbeat behind the beat (laid back) or on top of it (pushed)." },
        looseAxis { "Tight", "Loose", Colours::accent2, "A machine (every hit exactly on time) .. a loose player (hands wander in time and level)." },
        hatsAxis { "Closed hats", "Open, washy", Colours::body, "The hi-hat foot: clamped shut .. loose, hats sizzling and opening." };
    static constexpr int kFillsSteps[5] { 0, 8, 4, 2, 1 };   // fills choices -> fillEvery
    static constexpr int kFillSizes[5] { 4, 3, 0, 1, 2 };    // fill size choices -> fillLength
    groovechar::StepChoice fillsStep { "Fills", { "never", "8 bars", "4 bars", "2 bars", "every bar" }, "How often a fill comes" },
        fillSizeStep { "Fill size", { "one hit", "pickup", "1 beat", "2 beats", "bar" }, "How long each fill is" };
    groovechar::Radar radar;
    juce::OwnedArray<juce::TextButton> drummerButtons;
    double lastLiveRegen = 0.0;
    bool mapDragging = false;
    groovechar::MapPad::Mark dragFrom {};
    static constexpr int kCharHeight = 390;
    int genHeight() const { return genView == 2 ? kGenHeight : kCharHeight; }

    std::vector<juce::Component*> charControls()
    {
        std::vector<juce::Component*> v { &mapPad, &swingAxis, &pushAxis, &looseAxis, &hatsAxis, &fillsStep, &fillSizeStep, &radar };
        for (auto* b : drummerButtons) v.push_back (b);
        return v;
    }
    bool inView (juce::Component* c)
    {
        for (juce::Component* k : { (juce::Component*) &styleBox, (juce::Component*) &partBox, (juce::Component*) &barsBox, (juce::Component*) &ownTempo,
                                    (juce::Component*) &tempo, (juce::Component*) &newButton, (juce::Component*) &surpriseButton,
                                    (juce::Component*) &eachLoop, (juce::Component*) &editSteps, (juce::Component*) &songOn, (juce::Component*) &addSection,
                                    (juce::Component*) &removeSection, (juce::Component*) &moveLeft, (juce::Component*) &moveRight,
                                    (juce::Component*) &clearSong, (juce::Component*) &wholeSong, (juce::Component*) &dynamicsButton,
                                    (juce::Component*) &liveButton })
            if (c == k) return true;   // in every view
        const bool mapOnly = c == &mapPad || c == &swingAxis || c == &pushAxis || c == &looseAxis || c == &hatsAxis;
        const bool both = c == &fillsStep || c == &fillSizeStep;
        bool drummerOnly = c == &radar;
        for (auto* b : drummerButtons) drummerOnly = drummerOnly || b == c;
        if (genView == 0) return mapOnly || both;
        if (genView == 1) return drummerOnly || both;
        return ! (mapOnly || both || drummerOnly);
    }

    // swing as a two-way axis around the style's own: left = straighter, right = more swung
    static float axisFromSwing (float sw, float own)
    {
        if (sw < 0.0f) return 0.0f;
        if (sw > own + 1e-3f) return own < 0.999f ? (sw - own) / (1.0f - own) : 0.0f;
        if (sw < own - 1e-3f) return own > 1e-3f ? -(own - sw) / own : 0.0f;
        return 0.0f;
    }
    static float swingFromAxis (float v, float own) { return v == 0.0f ? own : v > 0.0f ? own + v * (1.0f - own) : own * (1.0f + v); }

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
        genView = juce::jlimit (0, 2, settings->getIntValue ("genView", 0));
        mapTab.setTooltip ("Drag one dot: simple .. busy, soft .. loud; sliders for the rest");
        drummerTab.setTooltip ("The drummer's character as a shape you pull into place");
        moreTab.setTooltip ("Every setting of the beat generator");
        for (auto* b : { &mapTab, &drummerTab, &moreTab })
        {
            b->setRadioGroupId (78);
            b->setClickingTogglesState (true);
            b->setColour (juce::TextButton::buttonOnColourId, Colours::accent2.withAlpha (0.45f));
            addChildComponent (b);
        }
        (genView == 0 ? mapTab : genView == 1 ? drummerTab : moreTab).setToggleState (true, juce::dontSendNotification);
        auto pick = [this] (int v)
        {
            genView = v;
            settings->setValue ("genView", v);
            settings->saveIfNeeded();
            showGenSettings();
            resized();
            repaint();
        };
        mapTab.onClick = [this, pick] { if (mapTab.getToggleState()) pick (0); };
        drummerTab.onClick = [this, pick] { if (drummerTab.getToggleState()) pick (1); };
        moreTab.onClick = [this, pick] { if (moreTab.getToggleState()) pick (2); };
        for (const auto& d : kDrummers)
        {
            auto* b = drummerButtons.add (new juce::TextButton (d.name));
            b->setTooltip (d.tip);
            b->onClick = [this, &d]
            {
                gen.variation = d.variation;
                gen.ghosts = d.ghosts;
                gen.fillEvery = kFillsSteps[d.fills];
                gen.swing = d.swing < 0.0f ? beatgen::styleOf (gen.style).swing : d.swing;
                gen.cymbals = d.cymbals;
                gen.push = d.push;
                gen.loose = d.loose;
                gen.loud = d.loud;
                gen.hats = d.hats;
                characterChanged (true);
            };
        }
        for (auto* c : charControls()) addChildComponent (c);
        mapPad.onMove = [this] (bool done)
        {
            if (! mapDragging) { mapDragging = true; dragFrom = { gen.variation, gen.loud, gen.seed }; }
            gen.variation = mapPad.x;
            gen.loud = mapPad.y;
            if (done)
            {
                mapDragging = false;
                // where it was becomes a dot to go back to
                if (std::abs (dragFrom.x - gen.variation) + std::abs (dragFrom.y - gen.loud) > 0.04f)
                {
                    mapPad.trail.push_back (dragFrom);
                    if (mapPad.trail.size() > 6) mapPad.trail.erase (mapPad.trail.begin());
                }
            }
            characterChanged (done);
        };
        mapPad.onPickMark = [this] (int i)
        {
            const auto m = mapPad.trail[(size_t) i];
            mapPad.trail[(size_t) i] = { gen.variation, gen.loud, gen.seed };   // swap: where you were is a dot now
            gen.variation = m.x;
            gen.loud = m.y;
            gen.seed = m.seed;
            characterChanged (true);
        };
        swingAxis.onChange = [this] (bool done) { gen.swing = swingFromAxis (swingAxis.value, beatgen::styleOf (gen.style).swing); characterChanged (done); };
        pushAxis.onChange = [this] (bool done) { gen.push = pushAxis.value; characterChanged (done); };
        looseAxis.onChange = [this] (bool done) { gen.loose = looseAxis.value; characterChanged (done); };
        hatsAxis.onChange = [this] (bool done) { gen.hats = hatsAxis.value; characterChanged (done); };
        fillsStep.onChange = [this] { gen.fillEvery = kFillsSteps[fillsStep.selected]; characterChanged (true); };
        fillSizeStep.onChange = [this] { gen.fillLength = kFillSizes[fillSizeStep.selected]; characterChanged (true); };
        radar.names = { "Busy", "Ghost notes", "Fills", "Swing", "Cymbals", "Pushed" };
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
                default: gen.push = 2.0f * v - 1.0f; break;
            }
            characterChanged (done);
        };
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
        mapPad.x = gen.variation;
        mapPad.y = gen.loud;
        swingAxis.value = axisFromSwing (gen.swing, st.swing);
        pushAxis.value = gen.push;
        looseAxis.value = gen.loose;
        hatsAxis.value = gen.hats;
        int fs = 0, fz = 0;
        for (int i = 0; i < 5; ++i)
        {
            if (std::abs (kFillsSteps[i] - gen.fillEvery) < std::abs (kFillsSteps[fs] - gen.fillEvery)) fs = i;
            if (kFillSizes[i] == gen.fillLength) fz = i;
        }
        fillsStep.selected = fs;
        fillSizeStep.selected = fz;
        const float styleGhosts = st.ghosts ? 0.35f : 0.05f;
        radar.values = { gen.variation, gen.ghosts < 0.0f ? styleGhosts : gen.ghosts, (float) fs / 4.0f, gen.swing < 0.0f ? st.swing : gen.swing,
                         gen.cymbals < 0.0f ? 0.35f : gen.cymbals, (gen.push + 1.0f) * 0.5f };
        radar.style = { 0.3f, styleGhosts, 0.5f, st.swing, 0.35f, 0.5f };
        auto pct = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; };
        static const char* fillWords[5] { "never", "every 8 bars", "every 4 bars", "every 2 bars", "every bar" };
        radar.valueText = { pct (radar.values[0]), gen.ghosts < 0.0f ? juce::String ("the style's own") : pct (gen.ghosts), juce::String (fillWords[fs]),
                            pct (radar.values[3]), gen.cymbals < 0.0f ? juce::String ("the style's own") : pct (gen.cymbals),
                            gen.push < -0.05f ? "laid back" : gen.push > 0.05f ? "pushed" : "as written" };
        for (auto* c : charControls()) c->repaint();
    }

    void layoutCharacter (juce::Rectangle<int> r)
    {
        genLabels.clear();
        {
            // style, part, length, tempo: in every view
            auto row = r.removeFromTop (44);
            auto cell = [this, &row] (int w, const juce::String& label, juce::Component& c)
            {
                auto a = row.removeFromLeft (w);
                row.removeFromLeft (10);
                genLabels.push_back ({ a.removeFromTop (14), label });
                c.setBounds (a.removeFromTop (28));
            };
            const int flex = juce::jmax (120, row.getWidth() - (112 + 90 + 90 + 110 + 50));
            cell (flex, "STYLE", styleBox);
            cell (112, "PART", partBox);
            cell (90, "LENGTH", barsBox);
            cell (90, "TEMPO", ownTempo);
            cell (110, " ", tempo);
        }
        r.removeFromTop (8);
        auto body = r.removeFromTop (juce::jmax (120, r.getHeight() - 26 - 6 - 34 - 8));
        r.removeFromTop (8);
        auto actions = body.removeFromBottom (28);
        newButton.setBounds (actions.removeFromLeft (150).reduced (0, 1));
        actions.removeFromLeft (8);
        surpriseButton.setBounds (actions.removeFromLeft (120).reduced (0, 1));
        actions.removeFromLeft (12);
        eachLoop.setBounds (actions.removeFromLeft (220).reduced (0, 1));
        actions.removeFromLeft (12);
        editSteps.setBounds (actions.removeFromLeft (110).reduced (0, 1));
        body.removeFromBottom (8);
        if (genView == 0)
        {
            mapPad.setBounds (body.removeFromLeft (juce::jmin (360, body.getWidth() * 2 / 5)));
            body.removeFromLeft (14);
            const int rowH = juce::jlimit (18, 26, (body.getHeight() - 5 * 4) / 6);
            for (juce::Component* c : { (juce::Component*) &swingAxis, (juce::Component*) &pushAxis, (juce::Component*) &looseAxis,
                                        (juce::Component*) &hatsAxis, (juce::Component*) &fillsStep, (juce::Component*) &fillSizeStep })
            {
                c->setBounds (body.removeFromTop (rowH));
                body.removeFromTop (c == &hatsAxis ? 8 : 4);
            }
        }
        else
        {
            radar.setBounds (body.removeFromLeft (juce::jmin (420, body.getWidth() / 2)));
            body.removeFromLeft (14);
            for (int row = 0; row < 2; ++row)
            {
                auto line = body.removeFromTop (28);
                const int w = line.getWidth() / 3;
                for (int i = 0; i < 3; ++i) drummerButtons[row * 3 + i]->setBounds (line.removeFromLeft (w).reduced (3, 1));
                body.removeFromTop (6);
            }
            body.removeFromTop (6);
            fillsStep.setBounds (body.removeFromTop (24));
            body.removeFromTop (6);
            fillSizeStep.setBounds (body.removeFromTop (24));
        }
        layoutSongRows (r);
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
    static constexpr int kGenHeight = 272;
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
