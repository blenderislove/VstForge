#pragma once
#include "../../common/FloatCmp.h"
// The kit builder page: a starting kit in one click (Jazz, Rock, Metal...), then any piece can be swapped:
// every slot (kick, snare, hi-hat, toms, cymbals...) lists the recorded pieces of all packs that fit it.
// Packs not on this computer yet are downloaded when a piece of theirs is picked (the size is shown). The PACKS list
// at the bottom shows each pack's state (installed, progress with speed, why a download failed) and installs from a zip.

#include "PluginProcessor.h"
#include "HardwareLook.h"

class KitBuilderView : public juce::Component
{
public:
    explicit KitBuilderView (PercForgeProcessor& p) : proc (p)
    {
        for (size_t i = 0; i < realkits::recipes().size(); ++i)
        {
            auto b = std::make_unique<juce::TextButton> (realkits::recipes()[i].name);
            b->getProperties().set ("noLed", true);
            b->setTooltip (realkits::recipes()[i].about);
            b->onClick = [this, i] { loadRecipe ((int) i); };
            addAndMakeVisible (*b);
            recipeButtons.push_back (std::move (b));
        }
        for (int s = 0; s < realkits::kNumSlots; ++s)
        {
            auto& row = rows[(size_t) s];
            row.label.setText (realkits::slots()[(size_t) s].name, juce::dontSendNotification);
            row.label.setJustificationType (juce::Justification::centredRight);
            row.label.setColour (juce::Label::textColourId, Colours::dimText);
            addAndMakeVisible (row.label);
            fillBox (s);
            row.box.onChange = [this, s] { pieceChosen (s); };
            addAndMakeVisible (row.box);
            row.play.getProperties().set ("noLed", true);
            row.play.setTooltip ("Play this piece");
            row.play.onClick = [this, s]
            {
                const auto& z = realkits::slots()[(size_t) s].zones;
                if (! z.empty()) proc.auditionPad (z.front().pad, 0.8f);
            };
            addAndMakeVisible (row.play);
            row.note.setColour (juce::Label::textColourId, juce::Colour (0xffff7a5c));
            row.note.setFont (juce::FontOptions (11.0f));
            row.note.setInterceptsMouseClicks (false, false);
            addAndMakeVisible (row.note);
        }
        for (auto* b : { &liteButton, &fullButton })
        {
            b->setRadioGroupId (91);
            b->setClickingTogglesState (true);
            addAndMakeVisible (b);
        }
        liteButton.setTooltip ("Small downloads: every hit already mixed to stereo (close mics, overheads and room blended)");
        fullButton.setTooltip ("Bigger downloads: close mics, overheads and room kept apart, more velocity layers. Mix them per drum "
                               "on the Drum page and for the whole kit next to Space. Packs without separate mics stay Lite.");
        liteButton.onClick = [this] { if (liteButton.getToggleState()) proc.setFullKit (false); refresh(); };
        fullButton.onClick = [this] { if (fullButton.getToggleState()) proc.setFullKit (true); refresh(); };
        clearButton.getProperties().set ("noLed", true);
        clearButton.setTooltip ("Back to PercForge's generated kit on every slot");
        clearButton.onClick = [this]
        {
            realkits::KitChoice none;
            proc.buildKit (none, allSlots);
            refresh();
        };
        addAndMakeVisible (clearButton);

        for (int i = 0; i < realkits::kNumPacks; ++i)
        {
            auto& b = packButtons[(size_t) i];
            b.getProperties().set ("noLed", true);
            b.onClick = [this, i] { packButtonClicked (i); };
            addAndMakeVisible (b);
        }
        for (auto* b : { &zipButton, &folderButton, &cancelButton })
        {
            b->getProperties().set ("noLed", true);
            addAndMakeVisible (b);
        }
        zipButton.setTooltip ("Install a pack from a PercForge-<name>.zip you already have (no internet needed)");
        zipButton.onClick = [this] { chooseZip(); };
        folderButton.setTooltip (realkits::kitsFolder().getFullPathName());
        folderButton.onClick = [this]
        {
            realkits::kitsFolder().createDirectory();
            realkits::kitsFolder().startAsProcess();
        };
        cancelButton.onClick = [this] { proc.cancelKitJob(); };

        // e-drums: which kit's notes come in
        const auto& maps = presets::midiMaps();
        for (size_t i = 0; i < maps.size(); ++i) mapBox.addItem (maps[i].name, (int) i + 1);
        mapBox.addItem ("Custom (learned)", 100);
        mapBox.setTooltip ("Your e-drum kit's notes: rims, edges and bells go to the right drums. To change one zone, select "
                           "its pad on the Sound design page, press Learn and hit that zone.");
        mapBox.onChange = [this]
        {
            const int id = mapBox.getSelectedId();
            if (id >= 1 && id <= (int) presets::midiMaps().size())
            {
                const auto& m = presets::midiMaps()[(size_t) id - 1];
                proc.setMidiMap (m.pairs, m.name);
            }
            repaint();
        };
        addAndMakeVisible (mapBox);
        // MIDI In: what you play in (e-drums, MIDI items) moved / scaled; the Grooves page's grooves stay as they are
        {
            struct In { juce::Slider* s; const char* id; const char* tip; };
            const In ins[] {
                { &inShift, "inNoteShift", "Moves every incoming note up or down (e.g. a kit or a MIDI file that is an octave off). "
                                           "The MIDI map and Learn see the moved note" },
                { &inScale, "inVelScale", "Incoming velocities times this (a soft e-drum kit: above 100 %; a hot one: below)" },
                { &inOffset, "inVelOffset", "Added to every incoming velocity (after the scale). Per drum: on the Sound design page, next to MIDI Note" } };
            for (const auto& in : ins)
            {
                in.s->setSliderStyle (juce::Slider::LinearHorizontal);
                in.s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
                in.s->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
                in.s->setTooltip (in.tip);
                addAndMakeVisible (*in.s);
                inAttach.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, in.id, *in.s));
                proc.resetOnDoubleClick (*in.s, in.id);
            }
            inScale.setTextValueSuffix (" %");
        }
        refresh();
    }

    // live download progress (editor timer)
    void tick()
    {
        const auto d = proc.getDownloadInfo();
        const auto key = d.packId + ":" + juce::String (d.got >> 18) + ":" + juce::String ((int) proc.getKitStage())
                         + juce::String ((int) proc.isKitBusy());
        if (key != shownDownload)
        {
            shownDownload = key;
            updatePackButtons();
            repaint (packsRow);
        }
    }

    // shows the processor's choices (after a session loads, or a build)
    void refresh()
    {
        const auto& c = proc.getKitChoice();
        for (int s = 0; s < realkits::kNumSlots; ++s)
        {
            int id = 1;
            for (size_t i = 0; i < rows[(size_t) s].refs.size(); ++i)
                if (rows[(size_t) s].refs[i] == c[(size_t) s]) id = (int) i + 1;
            rows[(size_t) s].box.setSelectedId (id, juce::dontSendNotification);
        }
        const bool busy = proc.isKitBusy();
        liteButton.setToggleState (! proc.isFullKit(), juce::dontSendNotification);
        fullButton.setToggleState (proc.isFullKit(), juce::dontSendNotification);
        liteButton.setEnabled (! busy);
        fullButton.setEnabled (! busy);
        if (shownFull != proc.isFullKit()) { shownFull = proc.isFullKit(); for (int s = 0; s < realkits::kNumSlots; ++s) fillBox (s); }
        for (auto& b : recipeButtons) b->setEnabled (! busy);
        for (auto& r : rows) r.box.setEnabled (! busy);
        clearButton.setEnabled (! busy);
        for (int s = 0; s < realkits::kNumSlots; ++s)
        {
            const auto& ref = c[(size_t) s];
            const auto pack = ref.upToFirstOccurrenceOf ("/", false, false);
            const auto* info = realkits::findPack (pack);
            const bool missing = ref.isNotEmpty() && info != nullptr && ! realkits::isInstalled (*info, proc.isFullKit());
            rows[(size_t) s].note.setText (missing ? (busy ? "waiting for download" : "not downloaded: plays generated")
                                                   : juce::String(), juce::dontSendNotification);
        }
        updatePackButtons();
        showMidiMap();
        repaint (packsRow);
    }

    void showMidiMap()
    {
        const auto name = proc.getMidiMapName();
        int id = 100;
        for (size_t i = 0; i < presets::midiMaps().size(); ++i)
            if (name == presets::midiMaps()[i].name) id = (int) i + 1;
        mapBox.setSelectedId (id, juce::dontSendNotification);
        repaint (mapRow);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText ("START FROM", recipeRow.withWidth (100), juce::Justification::centredLeft);
        g.drawText ("SOUND", editionRow, juce::Justification::centredLeft);
        g.drawText ("E-DRUMS", mapRow.withWidth (100), juce::Justification::centredLeft);
        g.drawText ("MIDI IN", midiInRow.withWidth (100), juce::Justification::centredLeft);
        {
            g.setColour (Colours::dimText);
            g.setFont (juce::FontOptions (11.0f));
            for (auto [lab, s] : { std::pair<const char*, juce::Slider*> { "Notes", &inShift }, { "Velocity", &inScale }, { "Velocity +", &inOffset } })
                g.drawText (lab, s->getBounds().withX (s->getX() - 66).withWidth (62), juce::Justification::centredRight);
            g.setColour (Colours::text);
            g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        }
        {
            g.setColour (Colours::dimText);
            g.setFont (juce::FontOptions (11.0f));
            const int id = mapBox.getSelectedId();
            const juce::String about = id >= 1 && id <= (int) presets::midiMaps().size() ? juce::String (presets::midiMaps()[(size_t) id - 1].about)
                                     : "Learned zones: " + proc.getMidiMapPairs().replace (">", " -> ");
            g.drawFittedText (about, mapRow.withTrimmedLeft (100 + 260 + 10), juce::Justification::centredLeft, 2);
            g.setColour (Colours::text);
            g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        }
        g.setColour (Colours::dimText);
        g.setFont (juce::FontOptions (11.5f));
        g.drawFittedText ("Then swap any piece. Real recorded drums, free to use (CC0 / public domain). A pack is downloaded "
                          "the first time one of its pieces is picked, then it works offline. Shape each drum on the Drum page; "
                          "the group busses are on the Mixer page.",
                          helpRow, juce::Justification::topLeft, 3);
        paintPacks (g);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        recipeRow = r.removeFromTop (30);
        {
            auto row = recipeRow;
            row.removeFromLeft (100);
            const int w = juce::jmin (110, row.getWidth() / juce::jmax (1, (int) recipeButtons.size() + 1));
            for (auto& b : recipeButtons)
                b->setBounds (row.removeFromLeft (w).reduced (2, 2));
            clearButton.setBounds (row.removeFromRight (w + 10).reduced (2, 2));
        }
        r.removeFromTop (6);
        {
            auto row = r.removeFromTop (28);
            editionRow = row.removeFromLeft (100);
            liteButton.setBounds (row.removeFromLeft (200).reduced (2, 2));
            fullButton.setBounds (row.removeFromLeft (250).reduced (2, 2));
        }
        r.removeFromTop (4);
        mapRow = r.removeFromTop (28);
        mapBox.setBounds (mapRow.withTrimmedLeft (100).withWidth (260).reduced (2, 2));
        r.removeFromTop (4);
        midiInRow = r.removeFromTop (26);
        {
            auto row = midiInRow.withTrimmedLeft (100);
            for (auto* s : { &inShift, &inScale, &inOffset })
            {
                row.removeFromLeft (66);
                s->setBounds (row.removeFromLeft (juce::jmin (190, row.getWidth() / 3 - 20)).reduced (0, 2));
                row.removeFromLeft (8);
            }
        }
        r.removeFromTop (4);
        helpRow = r.removeFromTop (46);
        packsRow = r.removeFromBottom (26 + 20 * realkits::kNumPacks + 20);
        {
            auto head = packsRow.withHeight (24);
            head.removeFromLeft (110);
            zipButton.setBounds (head.removeFromLeft (130).reduced (2, 1));
            folderButton.setBounds (head.removeFromLeft (130).reduced (2, 1));
            cancelButton.setBounds (head.removeFromLeft (90).reduced (2, 1));
            for (int i = 0; i < realkits::kNumPacks; ++i)
                packButtons[(size_t) i].setBounds (packLine (i).removeFromRight (90).reduced (2, 1));
        }
        r.removeFromBottom (6);
        const int rowH = juce::jlimit (22, 34, r.getHeight() / realkits::kNumSlots);
        for (auto& row : rows)
        {
            auto line = r.removeFromTop (rowH);
            row.label.setBounds (line.removeFromLeft (100));
            line.removeFromLeft (8);
            row.play.setBounds (line.removeFromRight (52).reduced (2, 2));
            line.removeFromRight (6);
            row.note.setBounds (line.removeFromRight (200));
            line.removeFromRight (4);
            row.box.setBounds (line.reduced (0, 2));
        }
    }

private:
    static constexpr juce::uint32 allSlots = (1u << realkits::kNumSlots) - 1u;

    struct Row
    {
        juce::Label label;
        juce::ComboBox box;
        juce::TextButton play { "Play" };
        juce::Label note;   // "not downloaded" when the chosen piece's pack is missing
        std::vector<juce::String> refs;   // item id - 1 -> "pack/piece" ("" = generated)
    };

    void fillBox (int s)
    {
        auto& row = rows[(size_t) s];
        row.box.clear (juce::dontSendNotification);
        row.refs.clear();
        row.box.addItem ("PercForge's own sound (generated)", 1);
        row.refs.push_back ({});
        for (const auto& pack : realkits::kPacks)
        {
            bool heading = false;
            for (const auto& c : realkits::kCatalog)
            {
                if (juce::String (c.pack) != pack.id || ! realkits::slotAccepts (s, c.kind))
                    continue;
                if (! heading)
                {
                    const bool full = proc.isFullKit() && pack.fullSizeMB > 0;
                    const int mb = full ? pack.fullSizeMB : pack.sizeMB;
                    row.box.addSectionHeading (juce::String (pack.name) + (full ? " FULL" : "")
                                               + (realkits::isInstalled (pack, proc.isFullKit()) ? "" : "   (download " + juce::String (mb) + " MB)"));
                    heading = true;
                }
                row.refs.push_back (juce::String (c.pack) + "/" + c.id);
                row.box.addItem (c.name, (int) row.refs.size());
            }
        }
    }

    void pieceChosen (int s)
    {
        const int id = rows[(size_t) s].box.getSelectedId();
        if (id <= 0) return;
        auto choice = proc.getKitChoice();
        choice[(size_t) s] = rows[(size_t) s].refs[(size_t) id - 1];
        proc.buildKit (choice, 1u << s);
        refresh();
    }

    void loadRecipe (int i)
    {
        const auto& rc = realkits::recipes()[(size_t) i];
        realkits::KitChoice choice;
        for (int s = 0; s < realkits::kNumSlots; ++s)
            choice[(size_t) s] = rc.pieces[(size_t) s];
        proc.buildKit (choice, allSlots);
        // a real kit: the snare wires answer the kick and toms (only if the snare buzz was never set)
        if (auto* buzz = proc.apvts.getParameter ("snareBuzz"); buzz != nullptr && fcmp::isZero (buzz->getValue()))
            buzz->setValueNotifyingHost (0.35f);
        // and the cymbals are struck a little differently every time (only if it was never set)
        if (auto* spots = proc.apvts.getParameter ("cymbalSpots"); spots != nullptr && fcmp::isZero (spots->getValue()))
            spots->setValueNotifyingHost (0.5f);
        refresh();
    }

    // the pack folder for the edition in use (Full where the pack has it)
    juce::String folderId (int i) const
    {
        const auto& p = realkits::kPacks[i];
        return juce::String (p.id) + (proc.isFullKit() && p.fullSizeMB > 0 ? "-full" : "");
    }
    int packMB (int i) const
    {
        const auto& p = realkits::kPacks[i];
        return proc.isFullKit() && p.fullSizeMB > 0 ? p.fullSizeMB : p.sizeMB;
    }
    juce::Rectangle<int> packLine (int i) const
    {
        return { packsRow.getX(), packsRow.getY() + 26 + 20 * i, packsRow.getWidth(), 20 };
    }

    void updatePackButtons()
    {
        const bool busy = proc.isKitBusy();
        for (int i = 0; i < realkits::kNumPacks; ++i)
        {
            auto& b = packButtons[(size_t) i];
            const auto id = folderId (i);
            const bool installed = realkits::isInstalled (id);
            b.setButtonText (installed ? "Remove" : proc.getPackError (id).isNotEmpty() ? "Retry" : "Download");
            b.setTooltip (installed ? "Delete " + realkits::folderFor (id).getFullPathName() + " (download again any time)"
                                    : "Download " + juce::String (packMB (i)) + " MB from GitHub");
            b.setEnabled (! busy);
        }
        zipButton.setEnabled (! busy);
        cancelButton.setEnabled (busy);
    }

    void packButtonClicked (int i)
    {
        const auto id = folderId (i);
        if (realkits::isInstalled (id))
        {
            const auto* p = &realkits::kPacks[i];
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Remove pack",
                                                "Delete " + juce::String (p->name) + " from this computer ("
                                                    + juce::String (packMB (i)) + " MB)? It can be downloaded again.",
                                                "Remove", "Keep", this,
                                                juce::ModalCallbackFunction::create ([this, id] (int r)
                                                {
                                                    if (r == 1) { proc.removePack (id); packsChanged(); }
                                                }));
            return;
        }
        proc.downloadPack (id);
        refresh();
    }

    void chooseZip()
    {
        zipChooser = std::make_unique<juce::FileChooser> ("PercForge packs (PercForge-<name>.zip; pick several at once)", juce::File(), "*.zip");
        zipChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                     | juce::FileBrowserComponent::canSelectMultipleItems,
                                 [this] (const juce::FileChooser& fc)
                                 {
                                     juce::Array<juce::File> zips;
                                     for (const auto& f : fc.getResults())
                                         if (f.existsAsFile()) zips.add (f);
                                     if (! zips.isEmpty()) { proc.installPacksFromZips (zips); refresh(); }
                                 });
    }

    static juce::String mb (juce::int64 bytes) { return juce::String ((double) bytes / 1.0e6, bytes < 10000000 ? 1 : 0); }

    void paintPacks (juce::Graphics& g)
    {
        g.setColour (Colours::text);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText ("PACKS", packsRow.withHeight (24).withWidth (100), juce::Justification::centredLeft);
        const auto d = proc.getDownloadInfo();
        const bool busy = proc.isKitBusy();
        for (int i = 0; i < realkits::kNumPacks; ++i)
        {
            const auto& p = realkits::kPacks[i];
            const auto id = folderId (i);
            auto line = packLine (i);
            line.removeFromRight (96);
            auto nameArea = line.removeFromLeft (juce::jmin (300, line.getWidth() / 3));
            g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
            g.setColour (Colours::text);
            g.drawText (juce::String (p.name) + (id.endsWith ("-full") ? "  FULL" : ""), nameArea.withTrimmedLeft (4),
                        juce::Justification::centredLeft, true);
            g.setFont (juce::FontOptions (11.0f));
            juce::String text;
            juce::Colour colour = Colours::dimText;
            const auto err = proc.getPackError (id);
            if (busy && d.packId == id)
            {
                // progress bar behind the text
                const float frac = d.total > 0 ? (float) d.got / (float) d.total : 0.0f;
                auto bar = line.reduced (0, 3).toFloat();
                g.setColour (Colours::outline);
                g.drawRoundedRectangle (bar, 3.0f, 1.0f);
                g.setColour (Colours::accent2.withAlpha (0.45f));
                g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * frac), 3.0f);
                if (proc.getKitStage() == realkits::Stage::unpacking)
                    text = "Unpacking...";
                else if (d.got == 0)
                    text = "Connecting...";
                else
                {
                    text = "Downloading " + mb (d.got) + (d.total > 0 ? " of " + mb (d.total) : juce::String()) + " MB";
                    if (d.bytesPerSec > 0.0)
                    {
                        text << "   " << juce::String (d.bytesPerSec / 1.0e6, 1) << " MB/s";
                        if (d.total > d.got)
                        {
                            const int secs = (int) ((double) (d.total - d.got) / d.bytesPerSec);
                            text << "   about " << (secs >= 60 ? juce::String (secs / 60) + " min " : juce::String())
                                 << juce::String (secs % 60) << " s left";
                        }
                    }
                }
                colour = Colours::text;
            }
            else if (realkits::isInstalled (id))
            {
                text = "Installed (" + juce::String (packMB (i)) + " MB)";
                colour = juce::Colour (0xff8fd18f);
            }
            else if (err.isNotEmpty())
            {
                text = err;
                colour = juce::Colour (0xffff7a5c);
            }
            else
                text = "Not downloaded  (" + juce::String (packMB (i)) + " MB)   " + juce::String (p.about);
            g.setColour (colour);
            g.drawText (text, line.withTrimmedLeft (6), juce::Justification::centredLeft, true);
        }
        // the last message, kept until the next one (failures included)
        const auto stage = proc.getKitStage();
        if (stage != realkits::Stage::idle)
        {
            auto last = packsRow.withTop (packLine (realkits::kNumPacks - 1).getBottom()).withHeight (20);
            g.setColour (stage == realkits::Stage::failed ? juce::Colour (0xffff7a5c) : Colours::dimText);
            g.drawText (proc.getKitMessage(), last.withTrimmedLeft (4), juce::Justification::centredLeft, true);
        }
    }

    juce::Slider inShift, inScale, inOffset;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> inAttach;
    juce::Rectangle<int> midiInRow;
    PercForgeProcessor& proc;
    std::vector<std::unique_ptr<juce::TextButton>> recipeButtons;
    juce::TextButton clearButton { "All generated" };
    std::array<Row, realkits::kNumSlots> rows;
    juce::Rectangle<int> recipeRow, helpRow, packsRow, editionRow, mapRow;
    juce::ComboBox mapBox;
    juce::TextButton liteButton { "Lite: premixed, small" }, fullButton { "Full: separate mics (close / OH / room)" };
    bool shownFull = false;
    std::array<juce::TextButton, (size_t) realkits::kNumPacks> packButtons;
    juce::TextButton zipButton { "Install from zip..." }, folderButton { "Open kits folder" }, cancelButton { "Cancel" };
    std::unique_ptr<juce::FileChooser> zipChooser;
    juce::String shownDownload;

public:
    // after a download finishes, the "(download N MB)" headings are out of date
    void packsChanged()
    {
        for (int s = 0; s < realkits::kNumSlots; ++s) fillBox (s);
        refresh();
        repaint();
    }
};
