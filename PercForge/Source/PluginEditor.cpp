#include "PluginEditor.h"
#if PERCFORGE_ART
 #include "PercArt.h"
#endif


static juce::Font font (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
}

// panels are smoked glass when there is artwork behind them
static bool hasArt = false;
static juce::Colour panelFill() { return hasArt ? Colours::panel.withAlpha (0.82f) : Colours::panel; }

// knob and title colour of each section, taken from the painting (like MasterForge's modules)
static juce::Colour groupColour (int group)
{
    switch (group)
    {
        case perc::gBody:   return Colours::body;
        case perc::gTone:   return Colours::tone;
        case perc::gNoise:  return Colours::noise;
        case perc::gMotion:
        case perc::gRes:    return Colours::motion;
        case perc::gChar:
        case perc::gStrip:  return Colours::character;
        case perc::gSample: return Colours::accent2;
        default:            return Colours::output;
    }
}

static void drawPanel (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title, juce::Colour titleColour = Colours::accent)
{
    g.setColour (panelFill());
    g.fillRoundedRectangle (r.toFloat(), 8.0f);
    g.setColour (Colours::outline);
    g.drawRoundedRectangle (r.toFloat(), 8.0f, 1.0f);
    // screws in the corners, like MasterForge's plates
    const auto rf = r.toFloat().reduced (7.0f);
    float angle = (float) (r.getX() * 7 + r.getY() * 3);
    for (auto pt : { rf.getTopRight(), rf.getBottomLeft(), rf.getBottomRight() })
        hw::drawScrew (g, pt, 3.2f, angle += 0.9f);
    g.setColour (titleColour);
    g.setFont (font (11.0f, true));
    g.drawText (title, r.getX() + 10, r.getY() + 4, r.getWidth() - 20, 14, juce::Justification::centredLeft);
}

// =====================================================================================  BucketBox

BucketBox::BucketBox (PercForgeProcessor& p, int bucketIndex) : proc (p), bucket (bucketIndex)
{
    addButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Add samples to " + juce::String (perc::bucketName (bucket)),
                                                       juce::File(), proc.getFormatManager().getWildcardForAllFormats());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::canSelectMultipleItems,
                              [this] (const juce::FileChooser& fc) { addFiles (fc.getResults()); });
    };
    clearButton.onClick = [this] { proc.clearBucket (pad, bucket); refresh(); };
    addButton.getProperties().set ("noLed", true);
    clearButton.getProperties().set ("noLed", true);
    addAndMakeVisible (addButton);
    addAndMakeVisible (clearButton);
}

void BucketBox::refresh()
{
    auto now = proc.getBucketFileNames (pad, bucket);
    if (now != names)
    {
        names = now;
        repaint();
    }
}

void BucketBox::addFiles (const juce::Array<juce::File>& files)
{
    if (files.isEmpty())
        return;
    const auto error = proc.addSamples (pad, bucket, files);
    if (onMessage)
        onMessage (error.isNotEmpty() ? error
                                      : juce::String (files.size()) + " file(s) added to " + perc::bucketName (bucket));
    refresh();
}

bool BucketBox::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (proc.getFormatManager().findFormatForFileExtension (juce::File (f).getFileExtension()) != nullptr)
            return true;
    return false;
}

void BucketBox::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    juce::Array<juce::File> list;
    for (const auto& f : files)
        list.add (juce::File (f));
    addFiles (list);
    repaint();
}

void BucketBox::paint (juce::Graphics& g)
{
    static const char* ranges[perc::kNumBuckets] { "vel 1-40", "vel 41-80", "vel 81-110", "vel 111-127" };
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (dragOver ? Colours::accent.withAlpha (0.25f) : Colours::bg.withAlpha (hasArt ? 0.7f : 1.0f));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (dragOver ? Colours::accent : Colours::outline);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);

    g.setColour (Colours::text);
    g.setFont (font (12.0f, true));
    g.drawText (juce::String (perc::bucketName (bucket)).toUpperCase(), 8, 4, getWidth() - 16, 16, juce::Justification::centredLeft);
    g.setColour (Colours::dimText);
    g.setFont (font (10.0f));
    g.drawText (ranges[bucket], 8, 4, getWidth() - 16, 16, juce::Justification::centredRight);

    g.setFont (font (11.0f));
    int y = 24;
    if (names.isEmpty())
    {
        g.setColour (Colours::dimText);
        g.drawFittedText ("Drop audio here", 8, y, getWidth() - 16, 30, juce::Justification::centredLeft, 2);
    }
    else
    {
        g.setColour (Colours::accent2);
        const int shown = juce::jmin (names.size(), juce::jmax (1, (getHeight() - 24 - 34) / 14 - 1));
        for (int i = 0; i < shown; ++i, y += 14)
            g.drawText (names[i], 8, y, getWidth() - 16, 14, juce::Justification::centredLeft, true);
        if (names.size() > shown)
        {
            g.setColour (Colours::dimText);
            g.drawText ("+" + juce::String (names.size() - shown) + " more", 8, y, getWidth() - 16, 14, juce::Justification::centredLeft);
        }
    }
}

void BucketBox::resized()
{
    auto r = getLocalBounds().reduced (6).removeFromBottom (22);
    addButton.setBounds (r.removeFromLeft (r.getWidth() / 2).reduced (1, 0));
    clearButton.setBounds (r.reduced (1, 0));
}

// =====================================================================================  Editor

PercForgeEditor::PercForgeEditor (PercForgeProcessor& p)
    : AudioProcessorEditor (&p), proc (p), builder (p), mixer (p), drumView (p), grooves (p)
{
#if PERCFORGE_ART
    {
        int size = 0;
        if (auto* data = PercArt::getNamedResource (PercArt::namedResourceList[0], size))
            painting = juce::ImageCache::getFromMemory (data, size);
    }
#endif
    hasArt = painting.isValid();
    setLookAndFeel (&lnf);

    // --- pads: a drum kit you can hit ---
    kitView.onHit = [this] (int pad, float velocity) { selectPad (pad); proc.auditionPad (pad, velocity); };
    addAndMakeVisible (kitView);
    kitView.setDrummerShown ((bool) proc.apvts.state.getProperty ("showDrummer", true));
    kitView.onDrummerShown = [this] (bool on) { proc.apvts.state.setProperty ("showDrummer", on, nullptr); };
    kitView.setMulticam ((bool) proc.apvts.state.getProperty ("kitMulticam", false));
    kitView.setCamera ((int) proc.apvts.state.getProperty ("kitCam", 0), (bool) proc.apvts.state.getProperty ("kitShake", true));
    kitView.setOverlays ((bool) proc.apvts.state.getProperty ("kitNames", true), (bool) proc.apvts.state.getProperty ("kitHits", true));
    kitView.set3dShown ((bool) proc.apvts.state.getProperty ("kit3d", true));
    kitView.on3dShown = [this] (bool on) { proc.apvts.state.setProperty ("kit3d", on, nullptr); };
    kitView.onPlay = [this] { grooves.togglePlay(); };
    grooves.onBigRoll = [this] (bool) { resized(); repaint(); };
    kitView.setKonnakol (grooves.konnakolShown(), grooves.konnakolAloud());
    kitView.onKonnakol = [this] (bool shown, bool aloud) { grooves.setKonnakol (shown, aloud); };
    kitView.onViewChanged = [this]
    {
        proc.apvts.state.setProperty ("kitMulticam", kitView.isMulticam(), nullptr);
        proc.apvts.state.setProperty ("kitCam", kitView.cameraMode(), nullptr);
        proc.apvts.state.setProperty ("kitShake", kitView.cameraShakes(), nullptr);
        proc.apvts.state.setProperty ("kitNames", kitView.namesShown(), nullptr);
        proc.apvts.state.setProperty ("kitHits", kitView.hitsShown(), nullptr);
    };
    for (int i = 0; i < perc::kNumPads; ++i)
        lastHits[(size_t) i] = proc.getHitCount (i);

    // --- per-pad controls ---
    for (int f = 0; f < perc::kNumSpecs; ++f)
    {
        const auto& spec = perc::kSpecs[f];
        auto& k = knobs[(size_t) f];
        k.isToggle = juce::String (spec.id) == "reverse";
        k.label.setText (spec.name, juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setFont (font (11.0f));
        k.label.setColour (juce::Label::textColourId, Colours::dimText);
        k.slider.setColour (juce::Slider::rotarySliderFillColourId, groupColour (spec.group));
        addAndMakeVisible (k.label);

        if (k.isToggle)
        {
            k.toggle.setButtonText ("On");
            addAndMakeVisible (k.toggle);
        }
        else if (spec.group == perc::gTrigger)
        {
            k.slider.setSliderStyle (juce::Slider::IncDecButtons);
            k.slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 80, 22);
            k.label.setJustificationType (juce::Justification::centredRight);
            addAndMakeVisible (k.slider);
            for (auto* c : k.slider.getChildren())   // the stepper's +/- are plain push buttons
                if (auto* b = dynamic_cast<juce::Button*> (c))
                    b->getProperties().set ("noLed", true);
        }
        else
        {
            k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 15);
            k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            if (juce::String (spec.unit).isNotEmpty())
                k.slider.setTextValueSuffix (" " + juce::String (spec.unit));
            addAndMakeVisible (k.slider);
        }
    }

    // --- global space + master ---
    const char* globalIds[8]   { "spaceSize", "spaceDark", "spaceLevel", "micClose", "micOH", "micRoom", "glue", "master" };
    const char* globalNames[8] { "Size", "Dark", "Level", "Close", "Overheads", "Room Mic", "Glue", "Master" };
    for (int i = 0; i < 8; ++i)
    {
        auto& gk = globals[(size_t) i];
        gk.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 15);
        gk.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        gk.label.setText (globalNames[i], juce::dontSendNotification);
        gk.label.setJustificationType (juce::Justification::centred);
        gk.label.setFont (font (11.0f));
        gk.label.setColour (juce::Label::textColourId, Colours::dimText);
        gk.slider.setColour (juce::Slider::rotarySliderFillColourId, i < 3 ? Colours::motion : i < 6 ? Colours::accent2 : i == 6 ? Colours::character : Colours::output);
        if (i >= 3 && i < 6)
            gk.slider.setTooltip ("The whole kit's mic level (Full packs: close mics, overheads, room kept apart)");
        addAndMakeVisible (gk.slider);
        addAndMakeVisible (gk.label);
        gk.attachment = std::make_unique<SliderAttachment> (proc.apvts, globalIds[i], gk.slider);
        proc.resetOnDoubleClick (gk.slider, globalIds[i]);
    }

    // --- kit selector ---
    {
        juce::String lastCat;
        for (int i = 0; i < proc.getNumPrograms(); ++i)
        {
            const juce::String cat (perc::kits()[(size_t) i].category);
            if (cat != lastCat) { kitBox.addSectionHeading (cat); lastCat = cat; }
            kitBox.addItem (proc.getProgramName (i), i + 1);
        }
    }
    kitBox.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
    kitBox.onChange = [this] { proc.setCurrentProgram (kitBox.getSelectedId() - 1); showMessage ("Loaded " + kitBox.getText()); };
    addAndMakeVisible (kitBox);
    auto stepKit = [this] (int d)
    {
        const int n = proc.getNumPrograms();
        proc.setCurrentProgram ((proc.getCurrentProgram() + d + n) % n);
        kitBox.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
        showMessage ("Loaded " + proc.getProgramName (proc.getCurrentProgram()));
    };
    mySounds.setTooltip ("Save the whole sound (kit, every pad, mixer, room) under a name, and load it again in any project");
    mySounds.onClick = [this] { showSoundsMenu(); };
    addAndMakeVisible (mySounds);
    kitPrev.onClick = [stepKit] { stepKit (-1); };
    kitNext.onClick = [stepKit] { stepKit (1); };
    soundPrev.onClick = [this] { stepSound (-1); };
    soundNext.onClick = [this] { stepSound (1); };
    kitPrev.setTooltip ("Previous kit");   kitNext.setTooltip ("Next kit");
    soundPrev.setTooltip ("Previous sound for this pad (plays it)");
    soundNext.setTooltip ("Next sound for this pad (plays it)");
    for (auto* b : { &kitPrev, &kitNext, &soundPrev, &soundNext })
    {
        b->getProperties().set ("noLed", true);
        addAndMakeVisible (b);
    }

    // --- sound templates, grouped by category ---
    {
        juce::String lastCat;
        const auto& t = perc::templates();
        for (size_t i = 0; i < t.size(); ++i)
        {
            if (lastCat != t[i].category)
            {
                lastCat = t[i].category;
                soundBox.addSectionHeading (lastCat);
            }
            soundBox.addItem (t[i].name, (int) i + 1);
        }
    }
    soundBox.setTextWhenNothingSelected ("Load sound into pad...");
    soundBox.onChange = [this]
    {
        const int id = soundBox.getSelectedId();
        if (id > 0)
        {
            proc.loadSoundIntoPad (selectedPad, id - 1);
            browseSound = id - 1;
            soundBox.setSelectedId (0, juce::dontSendNotification);
            proc.auditionPad (selectedPad);
        }
    };
    addAndMakeVisible (soundBox);

    playButton.onClick   = [this] { proc.auditionPad (selectedPad); };
    mutateButton.onClick = [this] { proc.mutatePad (selectedPad, 0.08f); proc.auditionPad (selectedPad); };
    randomButton.onClick = [this] { proc.randomizePad (selectedPad); proc.auditionPad (selectedPad); };
    copyButton.onClick   = [this] { proc.copyPad (selectedPad); showMessage ("Copied pad " + juce::String (selectedPad + 1)); };
    pasteButton.onClick  = [this]
    {
        if (! proc.hasClipboard()) { showMessage ("Copy a pad first"); return; }
        proc.pastePad (selectedPad);
        for (auto& b : buckets) b->refresh();
        proc.auditionPad (selectedPad);
    };
    learnButton.onClick  = [this] { proc.startLearn (selectedPad); showMessage ("Hit the e-drum zone or key that should play this drum (added to the MIDI map on the Build kit page)"); };
    importButton.onClick = [this]
    {
        takeChooser = std::make_unique<juce::FileChooser> ("One recording of many hits of one drum",
                                                           juce::File(), proc.getFormatManager().getWildcardForAllFormats());
        takeChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      const auto f = fc.getResult();
                                      if (! f.existsAsFile()) return;
                                      showMessage (proc.importTake (selectedPad, f));
                                      for (auto& b : buckets) b->refresh();
                                      proc.auditionPad (selectedPad);
                                  });
    };
    importButton.setTooltip ("Load one recording with many hits of one drum (soft to hard). PercForge finds every hit, "
                             "measures how hard it was struck and fills this pad's buckets, so every velocity has "
                             "its own real hits. Replaces this pad's samples.");
    mutateButton.setTooltip ("Nudge every sound knob a little at random");
    randomButton.setTooltip ("Random starting sound, heavily mutated");
    for (auto* b : { &playButton, &mutateButton, &randomButton, &copyButton, &pasteButton, &learnButton, &importButton })
    {
        if (b != &learnButton)
            b->getProperties().set ("noLed", true);   // plain push buttons; Learn has an LED that lights while learning
        addAndMakeVisible (b);
    }
    learnButton.setColour (juce::TextButton::buttonOnColourId, Colours::blood);

    padTitle.setFont (font (17.0f, true));
    padTitle.setColour (juce::Label::textColourId, Colours::text);
    addAndMakeVisible (padTitle);

    statusLabel.setFont (font (11.0f));
    statusLabel.setColour (juce::Label::textColourId, Colours::accent2);
    statusLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (statusLabel);

    for (int b = 0; b < perc::kNumBuckets; ++b)
    {
        buckets[(size_t) b] = std::make_unique<BucketBox> (proc, b);
        buckets[(size_t) b]->onMessage = [this] (const juce::String& m) { showMessage (m); };
        addAndMakeVisible (*buckets[(size_t) b]);
    }

    // --- pages ---
    const char* pageTips[kNumPages] { "The selected pad's sound in depth: synthesis, samples, every knob",
                                      "Build a kit from real recorded drums: jazz, rock, metal... then swap any piece",
                                      "Group busses: EQ, compressor, room, pan and level for kick, snare, toms, hats, cymbals, percussion",
                                      "The selected drum: tune, attack, hold, decay, punch, cuts, EQ, compressor, with a picture of what they do",
                                      "Your MIDI grooves: open a folder, click one to hear it on this kit, drag it into the DAW" };
    for (int i = 0; i < kNumPages; ++i)
    {
        auto& b = pageButtons[(size_t) i];
        b.setClickingTogglesState (false);
        b.setTooltip (pageTips[i]);
        b.onClick = [this, i] { setPage (i); };
        addAndMakeVisible (b);
    }
    addChildComponent (builder);
    addChildComponent (mixer);
    addChildComponent (drumView);
    addChildComponent (grooves);

    setResizable (true, true);
    setResizeLimits (1250, 900, 2000, 1400);
    setSize (1500, 1040);
    selectPad (0);
    setPage (proc.editorPage >= 0 ? proc.editorPage : (int) pageDrum);   // back where you were
    showMessage ("Click a pad to hear it. Drop your own sounds into the buckets, or import a multi-hit take.");
    addAndMakeVisible (zoom.button);
    zoom.start();
    startTimerHz (30);
}

PercForgeEditor::~PercForgeEditor()
{
    stopTimer();
    for (auto& k : knobs)
    {
        k.sliderAttachment.reset();
        k.buttonAttachment.reset();
    }
    for (auto& g : globals)
        g.attachment.reset();
    setLookAndFeel (nullptr);
}

void PercForgeEditor::stepSound (int delta)
{
    const int n = (int) perc::templates().size();
    if (browseSound < 0)
    {
        // start from the pad's current sound if it matches a template name
        browseSound = 0;
        const auto name = proc.getPadName (selectedPad).trimCharactersAtEnd ("*");
        for (int i = 0; i < n; ++i)
            if (name == perc::templates()[(size_t) i].name) { browseSound = i; break; }
    }
    browseSound = (browseSound + delta + n) % n;
    proc.loadSoundIntoPad (selectedPad, browseSound);
    proc.auditionPad (selectedPad);
    const auto& t = perc::templates()[(size_t) browseSound];
    showMessage (juce::String (t.category) + ": " + t.name);
}

// what the 3D kit is dressed as: the starting kit it was built from, else the pack its kick comes from, else the
// built-in kit's category
juce::String PercForgeEditor::kitLookKey() const
{
    const auto& choice = proc.getKitChoice();
    bool any = false;
    for (const auto& c : choice) any = any || c.isNotEmpty();
    if (any)
    {
        for (const auto& r : realkits::recipes())
        {
            bool same = true;
            for (size_t s = 0; s < choice.size() && same; ++s)
                same = choice[s] == juce::String (r.pieces[s]);
            if (same) return r.name;
        }
        for (const auto& c : choice)
            if (c.isNotEmpty()) return c.upToFirstOccurrenceOf ("/", false, false);
    }
    const auto& k = perc::kits()[(size_t) juce::jlimit (0, (int) perc::kits().size() - 1, proc.getCurrentProgram())];
    return juce::String (k.category) + " " + k.name;
}

juce::File PercForgeEditor::soundsFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("PercForge").getChildFile ("Sounds");
}

void PercForgeEditor::showSoundsMenu()
{
    auto files = soundsFolder().findChildFiles (juce::File::findFiles, false, "*.pfsound");
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0; });
    juce::PopupMenu menu, del;
    menu.addItem (1, "Save this sound...");
    if (! files.isEmpty())
    {
        menu.addSectionHeader ("Load");
        for (int i = 0; i < files.size(); ++i)
        {
            menu.addItem (100 + i, files[i].getFileNameWithoutExtension());
            del.addItem (1000 + i, files[i].getFileNameWithoutExtension());
        }
        menu.addSeparator();
        menu.addSubMenu ("Delete", del);
    }
    menu.addItem (2, "Show the folder");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&mySounds), [this, files] (int r)
    {
        if (r == 1)
        {
            nameWindow = std::make_unique<juce::AlertWindow> ("Save this sound", "A name for it (the kit, every pad, the mixer and the room):",
                                                              juce::MessageBoxIconType::NoIcon);
            nameWindow->addTextEditor ("name", proc.getProgramName (proc.getCurrentProgram()) + " (mine)");
            nameWindow->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
            nameWindow->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            nameWindow->enterModalState (true, juce::ModalCallbackFunction::create ([this] (int result)
            {
                if (result == 1 && nameWindow != nullptr)
                    saveSoundAs (nameWindow->getTextEditorContents ("name"));
                nameWindow.reset();
            }), false);
        }
        else if (r == 2)
        {
            soundsFolder().createDirectory();
            soundsFolder().startAsProcess();
        }
        else if (r >= 1000 && r - 1000 < files.size())
        {
            const auto f = files[r - 1000];
            if (f.deleteFile()) showMessage ("Deleted " + f.getFileNameWithoutExtension());
        }
        else if (r >= 100 && r - 100 < files.size())
            loadSound (files[r - 100]);
    });
}

void PercForgeEditor::saveSoundAs (const juce::String& name)
{
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty()) return;
    soundsFolder().createDirectory();
    const auto f = soundsFolder().getChildFile (clean + ".pfsound");
    juce::MemoryBlock data;
    proc.getStateInformation (data);
    if (f.replaceWithData (data.getData(), data.getSize()))
        showMessage ("Saved sound \"" + clean + "\" (My sounds)");
    else
        showMessage ("Could not save " + f.getFullPathName());
}

void PercForgeEditor::loadSound (const juce::File& f)
{
    juce::MemoryBlock data;
    if (! f.loadFileAsData (data) || data.getSize() == 0)
    {
        showMessage ("Could not read " + f.getFileName());
        return;
    }
    proc.setStateInformation (data.getData(), (int) data.getSize());
    selectPad (selectedPad);
    setPage (page);
    repaint();
    showMessage ("Loaded sound \"" + f.getFileNameWithoutExtension() + "\"");
}

void PercForgeEditor::showMessage (const juce::String& text)
{
    statusLabel.setText (text, juce::dontSendNotification);
    messageTicks = 30 * 6;
}

void PercForgeEditor::selectPad (int pad)
{
    if (pad != selectedPad) browseSound = -1;
    selectedPad = pad;
    for (int f = 0; f < perc::kNumSpecs; ++f)
    {
        auto& k = knobs[(size_t) f];
        const auto id = PercForgeProcessor::paramId (pad, f);
        k.sliderAttachment.reset();
        k.buttonAttachment.reset();
        if (k.isToggle)
            k.buttonAttachment = std::make_unique<ButtonAttachment> (proc.apvts, id, k.toggle);
        else
        {
            k.sliderAttachment = std::make_unique<SliderAttachment> (proc.apvts, id, k.slider);
            proc.resetOnDoubleClick (k.slider, id);
        }
    }
    for (auto& b : buckets)
        b->setPad (pad);
    drumView.setPad (pad);
    timerCallback();
}

void PercForgeEditor::timerCallback()
{
    const int learning = proc.getLearningPad();
    const int noteField = perc::fieldIndex ("note");

    for (int i = 0; i < perc::kNumPads; ++i)
    {
        const auto idx = (size_t) i;
        const int hits = proc.getHitCount (i);
        if (hits != lastHits[idx])
        {
            lastHits[idx] = hits;
            kitView.flash (i);
            kitView.strike (i, proc.getHitVelocity (i));
        }
        const int note = (int) proc.apvts.getRawParameterValue (PercForgeProcessor::paramId (i, noteField))->load();
        kitView.setPadInfo (i, proc.getPadName (i), juce::MidiMessage::getMidiNoteName (note, true, true, 3), proc.padHasSamples (i));
    }
    kitView.setSelected (selectedPad);
    kitView.setLook (kitLookKey());
    kitView.setPlaying (proc.groovePlayer.nowPlaying() != nullptr);
    kitView.setLearning (learning);
    kitView.setHatPedal (proc.getHatPedal());
    {
        // the kicks the Grooves preview plays next (pad 1 and the second kick's notes), so the drummer's left foot
        // gets to the second pedal before a fast run
        std::vector<double> ahead;
        if (const auto seq = proc.playingGroove(); seq != nullptr && seq->length > 0.0)
        {
            const int k1 = (int) proc.apvts.getRawParameterValue (PercForgeProcessor::paramId (0, noteField))->load();
            const int k2 = (int) proc.apvts.getRawParameterValue (PercForgeProcessor::paramId (29, noteField))->load();
            const double pos = proc.groovePlayer.position();
            for (const auto& e : seq->events)
            {
                if (e.note != k1 && e.note != k2) continue;
                double d = e.time - pos;
                if (d < -0.1) d += seq->length;   // the next pass of the loop
                if (d >= -0.1 && d < 0.8) ahead.push_back (d);
            }
            std::sort (ahead.begin(), ahead.end());
            // konnakol (with "Say it" on): the syllables just said and coming, for the flat strip over the kit
            std::vector<DrumKitView::SayItem> line;
            if (grooves.sayShown())
            {
                double last = -1.0e9;
                for (int pass = -1; pass <= 1; ++pass)
                    for (const auto& e : seq->events)
                    {
                        if (e.say == nullptr) continue;
                        const double d = e.time + pass * seq->length - pos;
                        if (d < -0.8 || d > 2.0 || std::abs (d - last) < 1.0e-4) continue;
                        last = d;
                        line.push_back ({ (float) d, e.say });
                    }
            }
            kitView.setSayLine (std::move (line));
        }
        kitView.expectKicks (ahead);
        // konnakol for the notes you send (a MIDI track, your e-drums) when no groove plays: the ones just said
        if (proc.playingGroove() == nullptr && grooves.sayShown())
        {
            std::vector<DrumKitView::SayItem> line;
            const double nowMs = juce::Time::getMillisecondCounterHiRes();
            const int w = proc.liveSayWrite.load (std::memory_order_acquire);
            for (int k = juce::jmax (0, w - PercForgeProcessor::kLiveSayRing + 1); k < w; ++k)
            {
                const auto& it = proc.liveSayRing[(size_t) (k % PercForgeProcessor::kLiveSayRing)];
                const double dt = (it.ms - nowMs) * 0.001;
                if (it.say != nullptr && dt > -0.8 && dt < 0.5) line.push_back ({ (float) dt, it.say });
            }
            kitView.setSayLine (std::move (line));
        }
    }
    kitView.tick();

    const auto title = "Pad " + juce::String (selectedPad + 1) + ": " + proc.getPadName (selectedPad);
    if (padTitle.getText() != title)
        padTitle.setText (title, juce::dontSendNotification);

    learnButton.setToggleState (learning >= 0, juce::dontSendNotification);
    if (learning < 0 && wasLearning)
        builder.showMidiMap();   // a learned zone shows up on the Build kit page
    wasLearning = learning >= 0;
    if (kitBox.getSelectedId() != proc.getCurrentProgram() + 1)
        kitBox.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);

    for (auto& b : buckets)
        b->refresh();

    if (messageTicks > 0 && --messageTicks == 0)
        statusLabel.setText ({}, juce::dontSendNotification);

    // real drums: download / loading progress on the Build kit tab and in the message line
    {
        const auto stage = proc.getKitStage();
        const bool busy = proc.isKitBusy();
        const int pct = (int) std::lround (proc.getKitProgress() * 100.0f);
        if (stage != shownKitStage || (busy && pct != shownKitPercent) || busy != wasBusy)
        {
            shownKitStage = stage;
            shownKitPercent = pct;
            const bool showPct = stage == realkits::Stage::downloading || stage == realkits::Stage::loading;
            pageButtons[pageBuilder].setButtonText (! busy ? juce::String ("Build kit")
                                                    : stage == realkits::Stage::downloading ? "Downloading " + juce::String (pct) + "%"
                                                    : stage == realkits::Stage::unpacking ? juce::String ("Unpacking...")
                                                    : "Loading " + juce::String (pct) + "%");
            if (stage != realkits::Stage::idle)
                showMessage (proc.getKitMessage() + (busy && showPct ? "  " + juce::String (pct) + "%" : juce::String()));
            if (busy != wasBusy)
            {
                wasBusy = busy;
                if (busy) builder.refresh();
                else      builder.packsChanged();   // installed packs, enabled boxes
            }
        }
    }
    if (page == pageMixer)
        mixer.tick();
    drumView.tick();
    grooves.tick();
    if (page == pageBuilder)
        builder.tick();

    // compressor meters
    const float padGr = proc.getPadReduction (selectedPad), glueGr = proc.getGlueReduction();
    if (std::abs (padGr - shownPadGr) > 0.05f) { shownPadGr = padGr; repaint (groupRects[(size_t) perc::gStrip]); }
    if (std::abs (glueGr - shownGlueGr) > 0.05f) { shownGlueGr = glueGr; repaint (spaceRect); }
}

void PercForgeEditor::setPage (int newPage)
{
    if (newPage != pageGrooves) grooves.setBigRoll (false);
    page = newPage;
    proc.editorPage = page;
    for (int i = 0; i < kNumPages; ++i)
        pageButtons[(size_t) i].setToggleState (i == page, juce::dontSendNotification);
    const bool sound = page == pageSound;
    for (auto& k : knobs)
    {
        k.slider.setVisible (sound && ! k.isToggle);
        k.toggle.setVisible (sound && k.isToggle);
        k.label.setVisible (sound);
    }
    for (juce::Component* c : { (juce::Component*) &padTitle, (juce::Component*) &soundBox, (juce::Component*) &soundPrev,
                                (juce::Component*) &soundNext, (juce::Component*) &playButton, (juce::Component*) &mutateButton,
                                (juce::Component*) &randomButton, (juce::Component*) &copyButton, (juce::Component*) &pasteButton,
                                (juce::Component*) &learnButton, (juce::Component*) &importButton })
        c->setVisible (sound);
    builder.setVisible (page == pageBuilder);
    mixer.setVisible (page == pageMixer);
    drumView.setVisible (page == pageDrum);
    grooves.setVisible (page == pageGrooves);
    if (page == pageBuilder) builder.refresh();
    resized();
    repaint();
}

void PercForgeEditor::drawMeter (juce::Graphics& g, juce::Rectangle<int> panel, float reductionDb)
{
    auto r = juce::Rectangle<int> (panel.getRight() - 150, panel.getY() + 6, 140, 10);
    g.setColour (Colours::dimText);
    g.setFont (font (10.0f));
    g.drawText ("GR " + juce::String (reductionDb, 1) + " dB", r.removeFromLeft (60), juce::Justification::centredRight);
    r.removeFromLeft (6);
    g.setColour (Colours::bg);
    g.fillRoundedRectangle (r.toFloat(), 3.0f);
    const float w = (float) r.getWidth() * juce::jlimit (0.0f, 1.0f, reductionDb / 20.0f);
    g.setColour (Colours::blood);
    g.fillRoundedRectangle (r.toFloat().removeFromRight (w), 3.0f);   // grows leftward, like a hardware GR meter
}

// The artwork, scaled to cover the window, darkened a little so the panels and text read; drawn once per size
void PercForgeEditor::renderBackdrop()
{
    backdrop = {};
    if (! painting.isValid() || getWidth() <= 0 || getHeight() <= 0)
        return;
    const int w = getWidth(), h = getHeight();
    backdrop = juce::Image (juce::Image::RGB, w, h, true);
    juce::Graphics g (backdrop);
    const float scale = juce::jmax ((float) w / (float) painting.getWidth(), (float) h / (float) painting.getHeight());
    const float pw = (float) painting.getWidth() * scale, ph = (float) painting.getHeight() * scale;
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImage (painting, juce::Rectangle<float> (((float) w - pw) * 0.5f, ((float) h - ph) * 0.35f, pw, ph));
    g.fillAll (juce::Colours::black.withAlpha (0.25f));
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.65f), 0.0f, 0.0f,
                                             juce::Colours::transparentBlack, 0.0f, 70.0f, false));
    g.fillRect (0, 0, w, 70);
}

void PercForgeEditor::paint (juce::Graphics& g)
{
    if (backdrop.isValid())
        g.drawImageAt (backdrop, 0, 0);
    else
        g.fillAll (Colours::bg);
    if (hasArt)
    {
        // smoked strips behind the toolbar and the messages, so text never sits right on the painting
        g.setColour (Colours::bg.withAlpha (0.72f));
        if (page == pageSound)
            g.fillRoundedRectangle (toolbarRect.toFloat().expanded (6.0f, 4.0f), 8.0f);
        g.fillRoundedRectangle (statusRect.toFloat().expanded (4.0f), 8.0f);
    }

    g.setColour (Colours::text);
    g.setFont (font (24.0f, true));
    g.drawText ("PERCFORGE", 18, 12, 200, 32, juce::Justification::centredLeft);
    g.setColour (Colours::dimText);
    g.setFont (font (12.0f));
    g.drawText ("generated + real recorded drums, your own takes",
                200, 16, juce::jmax (0, pageButtons[pageDrum].getX() - 210), 26, juce::Justification::centredLeft);

    drawPanel (g, padsRect, "KIT: 32 pads. Click to play, middle = harder, right-click a crash to choke");
    drawPanel (g, spaceRect, "SPACE (reverb), KIT MICS (Full packs), GLUE + MASTER");
    drawMeter (g, spaceRect, shownGlueGr);
    drawPanel (g, bucketsRect, "EXPRESSION BUCKETS: hit softer or harder to pick a bucket", Colours::accent2);
    if (page == pageBuilder)
        drawPanel (g, pageRect, "BUILD A KIT FROM REAL DRUMS", Colours::accent2);
    else if (page == pageGrooves)
        drawPanel (g, pageRect, "GROOVES: humanize, beat generator and your MIDI files, played on this kit", Colours::accent2);
    else if (page == pageDrum)
        drawPanel (g, pageRect, "DRUM: " + proc.getPadName (selectedPad) + "  (pad " + juce::String (selectedPad + 1) + ")", Colours::accent2);
    else if (page == pageMixer)
        drawPanel (g, pageRect, "MIXER: each pad goes to a group bus (the Bus knob on its strip), then Space, Glue and Master", Colours::accent);
    else
    {
        for (int gi = 0; gi < perc::kNumGroups; ++gi)
            if (gi != perc::gTrigger && ! groupRects[(size_t) gi].isEmpty())
                drawPanel (g, groupRects[(size_t) gi], perc::groupName (gi), groupColour (gi));
        if (! groupRects[(size_t) perc::gStrip].isEmpty())
            drawMeter (g, groupRects[(size_t) perc::gStrip], shownPadGr);
    }
}

void PercForgeEditor::resized()
{
    renderBackdrop();
    auto area = getLocalBounds().reduced (12);

    // header
    auto header = area.removeFromTop (40);
    kitNext.setBounds (header.removeFromRight (32).reduced (0, 6));
    header.removeFromRight (4);
    kitBox.setBounds (header.removeFromRight (240).reduced (0, 6));
    header.removeFromRight (4);
    kitPrev.setBounds (header.removeFromRight (32).reduced (0, 6));
    header.removeFromRight (6);
    mySounds.setBounds (header.removeFromRight (96).reduced (0, 6));
    header.removeFromRight (16);
    for (int i : { pageGrooves, pageMixer, pageBuilder, pageSound, pageDrum })   // right to left: Drum, Sound design, Build kit, Mixer, Grooves
    {
        pageButtons[(size_t) i].setBounds (header.removeFromRight (i == pageBuilder || i == pageSound ? 110 : 80).reduced (0, 6));
        header.removeFromRight (4);
    }
    header.removeFromRight (12);
    zoom.button.setBounds (header.removeFromRight (84).reduced (0, 6));
    area.removeFromTop (8);

    // ---- left column: pads, space, status ----
    // left column: the kit, sized to its drawing, then the room, messages and the buckets
    auto left = area.removeFromLeft (juce::jlimit (480, 760, (int) ((float) getWidth() * 0.4f)));
    area.removeFromLeft (14);

    padsRect = left.removeFromTop ((left.getWidth() - 12) * 650 / 1180 + 24);
    {
        auto kit = padsRect.reduced (6);
        kit.removeFromTop (16);
        kitView.setBounds (kit);
    }
    left.removeFromTop (8);

    spaceRect = left.removeFromTop (130);
    {
        auto inner = spaceRect.reduced (6);
        inner.removeFromTop (18);
        const int w = inner.getWidth() / (int) globals.size();
        for (auto& gk : globals)
        {
            auto cell = inner.removeFromLeft (w);
            gk.label.setBounds (cell.removeFromTop (14));
            gk.slider.setBounds (cell);
        }
    }
    left.removeFromTop (8);
    statusRect = left.removeFromTop (44);
    statusLabel.setBounds (statusRect);
    left.removeFromTop (8);
    bucketsRect = left;
    {
        auto inner = bucketsRect.reduced (6);
        inner.removeFromTop (16);
        const int bw = inner.getWidth() / perc::kNumBuckets;
        for (auto& b : buckets)
            b->setBounds (inner.removeFromLeft (bw).reduced (3, 0));
    }

    // ---- right: the page ----
    pageRect = area;
    {
        auto inner = pageRect.reduced (6);
        inner.removeFromTop (18);
        builder.setBounds (inner);
        mixer.setBounds (inner);
        drumView.setBounds (inner);
        grooves.setBounds (inner);
    }
    if (grooves.bigRoll)   // the notes picture over the whole window, under the header
    {
        grooves.setBounds (getLocalBounds().reduced (12).withTrimmedTop (48));
        grooves.toFront (false);
    }

    // ---- right, Pad sound page: toolbar ----
    toolbarRect = area.withHeight (64);
    auto row1 = area.removeFromTop (30);
    padTitle.setBounds (row1.removeFromLeft (140));
    {
        auto& choke = knobs[(size_t) perc::fieldIndex ("choke")];
        auto& note  = knobs[(size_t) perc::fieldIndex ("note")];
        // this drum's incoming MIDI velocity: scale % and offset (kit-wide ones: Build kit page, MIDI IN)
        for (const char* id : { "inVelOffset", "inVelScale" })
        {
            auto& k = knobs[(size_t) perc::fieldIndex (id)];
            k.slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 44, 22);
            k.slider.setBounds (row1.removeFromRight (96));
            k.label.setBounds (row1.removeFromRight (62));
            row1.removeFromRight (4);
        }
        choke.slider.setBounds (row1.removeFromRight (118));
        choke.label.setBounds (row1.removeFromRight (44));
        row1.removeFromRight (12);
        learnButton.setBounds (row1.removeFromRight (60).reduced (0, 2));
        row1.removeFromRight (4);
        note.slider.setBounds (row1.removeFromRight (130));
        note.label.setBounds (row1.removeFromRight (70));
    }
    area.removeFromTop (6);
    auto row2 = area.removeFromTop (28);
    soundPrev.setBounds (row2.removeFromLeft (30));
    row2.removeFromLeft (4);
    soundBox.setBounds (row2.removeFromLeft (230));
    row2.removeFromLeft (4);
    soundNext.setBounds (row2.removeFromLeft (30));
    row2.removeFromLeft (8);
    for (auto* b : { &playButton, &mutateButton, &randomButton, &copyButton, &pasteButton })
    {
        b->setBounds (row2.removeFromLeft (76));
        row2.removeFromLeft (6);
    }
    row2.removeFromLeft (6);
    importButton.setBounds (row2.removeFromLeft (juce::jmin (200, row2.getWidth())));
    area.removeFromTop (10);

    // ---- right: knob rows ----
    const std::vector<std::vector<int>> rows {
        { perc::gBody }, { perc::gTone }, { perc::gNoise }, { perc::gMotion, perc::gRes }, { perc::gChar, perc::gOut },
        { perc::gStrip }, { perc::gSample }, { perc::gShape } };
    const int knobW = juce::jlimit (54, 96, (area.getWidth() - 40) / 10);   // scales with window size
    const int rowH = (area.getHeight() - 8 * ((int) rows.size() - 1)) / (int) rows.size();

    for (auto& rg : groupRects) rg = {};
    for (size_t ri = 0; ri < rows.size(); ++ri)
    {
        auto row = area.removeFromTop (rowH);
        area.removeFromTop (8);
        for (int gi : rows[ri])
        {
            int count = 0;
            for (int f = 0; f < perc::kNumSpecs; ++f)
                if (perc::kSpecs[f].group == gi) ++count;

            auto box = row.removeFromLeft (count * knobW + 12);
            row.removeFromLeft (8);
            groupRects[(size_t) gi] = box;

            auto inner = box.reduced (6);
            inner.removeFromTop (16);
            for (int f = 0; f < perc::kNumSpecs; ++f)
            {
                if (perc::kSpecs[f].group != gi) continue;
                auto cell = inner.removeFromLeft (knobW);
                auto& k = knobs[(size_t) f];
                k.label.setBounds (cell.removeFromTop (14));
                if (k.isToggle)
                    k.toggle.setBounds (cell.withSizeKeepingCentre (56, 26));
                else
                    k.slider.setBounds (cell);
            }
        }
    }
}
