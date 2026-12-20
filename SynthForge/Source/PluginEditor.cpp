#include "PluginEditor.h"
#if SYNTHFORGE_ART
 #include "SynthArt.h"
#endif

namespace
{
    constexpr int kTitleH = 32;   // plate title line (badge)
    constexpr int kKnobLabelH = 18, kValueH = 17;

    juce::Font font (float size, bool bold = false)
    {
        return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
    }

    // an LCD window set into the panel (same as VoxChain's and MasterForge's)
    void lcdWindow (juce::Graphics& g, juce::Rectangle<float> r, float corner = 4.0f)
    {
        g.setColour (Colours::lcd);
        g.fillRoundedRectangle (r, corner);
        g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.7f), 0.0f, r.getY(),
                                                 juce::Colours::transparentBlack, 0.0f, r.getY() + 8.0f, false));
        g.fillRoundedRectangle (r, corner);
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.drawRoundedRectangle (r, corner, 1.0f);
    }

    // LCD text with a slight glow
    void lcdText (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, juce::Justification j, juce::Colour ink)
    {
        g.setColour (ink.withAlpha (0.25f));
        g.drawText (t, r.translated (0.0f, 0.5f).expanded (0.5f), j, false);
        g.setColour (ink);
        g.drawText (t, r, j, false);
    }

    // a smoked plate the artwork shows through, with screws and an enamel badge (as in MasterForge)
    void plate (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title, juce::Colour colour, int& screw)
    {
        for (int i = 6; i >= 1; --i)
        {
            g.setColour (juce::Colours::black.withAlpha (0.07f));
            g.fillRoundedRectangle (r.expanded ((float) i * 0.6f).translated (0.0f, (float) i * 0.7f), 7.0f);
        }
        g.setGradientFill (juce::ColourGradient (juce::Colour (0x8a181b20), 0.0f, r.getY(), juce::Colour (0xa608090b), 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (juce::Colours::white.withAlpha (0.16f));
        g.drawLine (r.getX() + 6.0f, r.getY() + 0.5f, r.getRight() - 6.0f, r.getY() + 0.5f, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.8f));
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        g.setColour (colour.withAlpha (0.65f));
        g.fillRect (r.getX() + 1.0f, r.getY() + 3.0f, 2.0f, r.getHeight() - 6.0f);

        for (auto p : { r.getTopLeft() + juce::Point<float> (7.0f, 7.0f), r.getTopRight() + juce::Point<float> (-7.0f, 7.0f),
                        r.getBottomLeft() + juce::Point<float> (7.0f, -7.0f), r.getBottomRight() + juce::Point<float> (-7.0f, -7.0f) })
            hw::drawScrew (g, p, 3.6f, (float) (screw++ * 37 % 180) * 0.0174533f);

        if (title.isEmpty())
            return;
        g.setFont (font (12.0f, true));
        const float bw = (float) title.length() * 8.6f + 16.0f;
        const juce::Rectangle<float> badge (r.getX() + 18.0f, r.getY() + 9.0f, bw, 20.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillRoundedRectangle (badge.translated (0.0f, 1.5f), 3.0f);
        g.setGradientFill (juce::ColourGradient (colour.brighter (0.25f), 0.0f, badge.getY(), colour.darker (0.35f), 0.0f, badge.getBottom(), false));
        g.fillRoundedRectangle (badge, 3.0f);
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.drawHorizontalLine ((int) badge.getY() + 1, badge.getX() + 2.0f, badge.getRight() - 2.0f);
        g.setColour (juce::Colour (0xff121316));
        g.drawText (title, badge, juce::Justification::centred, false);
    }

    juce::String modWheelText (int model)
    {
        if (model == synth::kOrgan) return "MOD WHEEL: FAST ROTOR";
        if (model == synth::kBass) return "MOD WHEEL: OPENS THE FILTER";
        if (model == synth::kPad) return "MOD WHEEL: MORE MOTION";
        if (model == synth::kPiano) return {};
        return "MOD WHEEL: VIBRATO";
    }
}

// =====================================================================================  SoundLibrary

SoundLibrary::SoundLibrary (SynthForgeProcessor& p) : proc (p)
{
    setOpaque (false);
    const auto& all = synth::allSounds();
    int y = 2, lastPack = -1, lastModel = -1;
    for (int i = 0; i < (int) all.size(); ++i)
    {
        const auto& ref = all[(size_t) i];
        const auto colour = Colours::forModel (ref.sound->model);
        if (ref.pack != lastPack)
        {
            headers.add ({ juce::String (synth::packs()[(size_t) ref.pack].name).toUpperCase(), true, y, Colours::shared });
            y += 24;
            lastPack = ref.pack;
            lastModel = -1;
        }
        if (ref.sound->model != lastModel)
        {
            headers.add ({ juce::String (synth::kModels[ref.sound->model].name).toUpperCase(), false, y, colour });
            y += 20;
            lastModel = ref.sound->model;
        }
        auto* b = buttons.add (new juce::TextButton (ref.sound->name));
        b->setColour (juce::TextButton::buttonOnColourId, colour);   // the LED
        b->setComponentID (juce::String (y));
        b->onClick = [this, i] { proc.setCurrentProgram (i); refresh(); };
        addAndMakeVisible (b);
        buttonSound.add (i);
        y += 27;
    }
    height = y + 4;
}

void SoundLibrary::refresh()
{
    const int current = proc.getCurrentProgram();
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setToggleState (buttonSound[i] == current, juce::dontSendNotification);
}

void SoundLibrary::paint (juce::Graphics& g)
{
    for (const auto& h : headers)
    {
        g.setFont (font (h.pack ? 12.0f : 10.5f, true));
        const juce::Rectangle<float> r (2.0f, (float) h.y, (float) getWidth() - 4.0f, h.pack ? 20.0f : 16.0f);
        hw::engraved (g, h.text, r, juce::Justification::centredLeft, h.pack ? h.colour : h.colour.withAlpha (0.85f));
        if (! h.pack)   // a thin printed rule after the instrument name
        {
            juce::GlyphArrangement ga;
            ga.addLineOfText (font (10.5f, true), h.text, 0.0f, 0.0f);
            const float x = 2.0f + ga.getBoundingBox (0, -1, true).getWidth() + 8.0f;
            g.setColour (h.colour.withAlpha (0.25f));
            g.drawHorizontalLine ((int) r.getCentreY(), x, r.getRight());
        }
    }
}

void SoundLibrary::resized()
{
    for (auto* b : buttons)
        b->setBounds (2, b->getComponentID().getIntValue(), getWidth() - 4, 24);
}

// =====================================================================================  Editor

SynthForgeEditor::SynthForgeEditor (SynthForgeProcessor& p)
    : AudioProcessorEditor (&p), proc (p), library (p),
      keyboard (p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setLookAndFeel (&look);
#if SYNTHFORGE_ART
    {
        int size = 0;
        if (auto* data = SynthArt::getNamedResource (SynthArt::namedResourceList[0], size))
            painting = juce::ImageCache::getFromMemory (data, size);
    }
#endif

    libraryView.setViewedComponent (&library, false);
    libraryView.setScrollBarsShown (true, false);
    libraryView.setScrollBarThickness (6);
    libraryView.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, juce::Colours::white.withAlpha (0.25f));
    addAndMakeVisible (libraryView);

    for (auto* b : { &prevButton, &nextButton })
    {
        b->getProperties().set ("noLed", true);
        b->setColour (juce::TextButton::textColourOffId, Colours::text);
        addAndMakeVisible (b);
    }
    chordsButton.setClickingTogglesState (true);
    chordsButton.setColour (juce::TextButton::buttonOnColourId, Colours::shared);
    chordsButton.setTooltip ("Common chord progressions: hear them on this sound, drag them into your song as MIDI");
    chordsButton.onClick = [this]
    {
        const bool on = chordsButton.getToggleState();
        if (! on) chordsPanel.stopPlaying();
        chordsPanel.setVisible (on);
        if (on) chordsPanel.toFront (false);
    };
    addAndMakeVisible (chordsButton);
    addChildComponent (chordsPanel);
    prevButton.onClick = [this] { step (-1); };
    nextButton.onClick = [this] { step (1); };

    auto setupKnob = [this] (Knob& k, const juce::String& id, const juce::String& name)
    {
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, kValueH);
        k.label.setText (name, juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setFont (font (11.5f, true));
        k.label.setColour (juce::Label::textColourId, Colours::text);
        k.attachment = std::make_unique<SliderAttachment> (proc.apvts, id, k.slider);
        addAndMakeVisible (k.slider);
        addAndMakeVisible (k.label);
    };
    for (int i = 0; i < synth::kNumKnobs; ++i)
        setupKnob (modelKnobs[(size_t) i], SynthForgeProcessor::knobId (i), {});
    const char* shared[5][2] { { "attack", "ATTACK" }, { "release", "RELEASE" }, { "space", "SPACE" }, { "volume", "VOLUME" },
                               { "duck", "DUCK" } };
    for (int i = 0; i < 5; ++i)
    {
        setupKnob (sharedKnobs[(size_t) i], shared[i][0], shared[i][1]);
        sharedKnobs[(size_t) i].slider.setColour (juce::Slider::rotarySliderFillColourId, Colours::shared);
    }

    keyboard.setKeyWidth (20.0f);
    keyboard.setAvailableRange (21, 108);
    keyboard.setLowestVisibleKey (36);
    keyboard.setOctaveForMiddleC (4);   // middle C = C4, as most keyboards and DAWs label it
    keyboard.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffe9e4d8));
    keyboard.setColour (juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour (0xff15171a));
    keyboard.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour (0xff6d6a63));
    keyboard.setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::black.withAlpha (0.45f));
    keyboard.setColour (juce::MidiKeyboardComponent::upDownButtonBackgroundColourId, juce::Colour (0xff1c1f24));
    keyboard.setColour (juce::MidiKeyboardComponent::upDownButtonArrowColourId, Colours::dimText);
    keyboard.setColour (juce::MidiKeyboardComponent::textLabelColourId, juce::Colour (0xff4a4740));
    addAndMakeVisible (keyboard);

    samplesButton.setTooltip ("Pick a folder of your own recordings (or one file). A note name in each file name says "
                              "which key it was recorded at (\"Aah_C4.wav\"); files at the same note are soft and loud "
                              "layers. The files stay where they are: the project remembers the folder");
    samplesButton.onClick = [this] { showSamplesMenu(); };
    addChildComponent (samplesButton);

    setResizable (true, true);
    setResizeLimits (860, 560, 1600, 1000);
    setSize (960, 620);
    addAndMakeVisible (zoom.button);
    zoom.start();
    timerCallback();
    startTimerHz (15);
}

SynthForgeEditor::~SynthForgeEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void SynthForgeEditor::step (int delta)
{
    const int n = proc.getNumPrograms();
    proc.setCurrentProgram ((proc.getCurrentProgram() + delta + n) % n);
}

// knob scales, the keyboard's pressed keys and the instrument badge take the instrument's colour
void SynthForgeEditor::applyModelColour (int model)
{
    const auto c = Colours::forModel (model);
    for (int i = 0; i < synth::kNumKnobs; ++i)
    {
        auto& k = modelKnobs[(size_t) i];
        k.label.setText (juce::String (synth::kModels[model].knobs[i]).toUpperCase(), juce::dontSendNotification);
        k.slider.setColour (juce::Slider::rotarySliderFillColourId, c);
    }
    keyboard.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, c.withAlpha (0.85f));
    keyboard.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, c.withAlpha (0.3f));
    keyboard.repaint();
}

void SynthForgeEditor::showSamplesMenu()
{
    auto choose = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose a folder of samples (or one audio file)", juce::File(),
                                                       "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::canSelectDirectories,
                              [this] (const juce::FileChooser& fc)
                              {
                                  if (fc.getResult() != juce::File()) proc.loadSamples (fc.getResult());
                              });
    };
    if (! proc.hasSamples()) { choose(); return; }
    juce::PopupMenu m;
    m.addItem (1, "Load other samples...");
    m.addItem (2, "Remove the samples");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&samplesButton), [this, choose] (int id)
    {
        if (id == 1) choose();
        else if (id == 2) proc.clearSamples();
    });
}

void SynthForgeEditor::timerCallback()
{
    const int model = proc.getModel();
    samplesButton.setVisible (model == synth::kSampler);
    if (model == synth::kSampler)
    {
        const auto t = proc.getSamplesText();
        if (t != shownSamples)
        {
            shownSamples = t;
            samplesButton.setButtonText (proc.hasSamples() ? "Samples..." : "Load samples...");
            repaint (samplesTextArea);
        }
    }
    if (model != shownModel)
    {
        shownModel = model;
        applyModelColour (model);
        renderBackdrop();   // the instrument plate's badge and edge change colour
        repaint();
    }
    const int sound = proc.getCurrentProgram();
    const bool editedNow = proc.isEdited();
    if (sound != shownSound || editedNow != shownEdited)
    {
        shownSound = sound;
        shownEdited = editedNow;
        library.refresh();
        repaint (displayPlate);
    }
}

// Everything that doesn't move, drawn once: the artwork (or a night sky), the title, the plates.
void SynthForgeEditor::renderBackdrop()
{
    const int w = getWidth(), h = getHeight();
    if (w <= 0 || h <= 0)
        return;
    backdrop = juce::Image (juce::Image::RGB, w, h, true);
    juce::Graphics g (backdrop);

    if (painting.isValid())
    {
        const float scale = juce::jmax ((float) w / (float) painting.getWidth(), (float) h / (float) painting.getHeight());
        const float pw = (float) painting.getWidth() * scale, ph = (float) painting.getHeight() * scale;
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (painting, juce::Rectangle<float> (((float) w - pw) * 0.5f, ((float) h - ph) * 0.25f, pw, ph));
    }
    else
    {
        // VoxChain's night sky
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1d5d66), 0.0f, 0.0f, juce::Colour (0xff050608), 0.0f, (float) h * 0.55f, false));
        g.fillAll();
        juce::Random rnd (11);
        for (int i = 0; i < 280; ++i)
        {
            const float x = rnd.nextFloat() * (float) w, y = rnd.nextFloat() * (float) h, s = rnd.nextFloat() * 1.4f + 0.3f;
            g.setColour (juce::Colours::white.withAlpha (rnd.nextFloat() * 0.6f + 0.2f));
            g.fillEllipse (x, y, s, s);
        }
        g.setGradientFill (juce::ColourGradient (Colours::shared.withAlpha (0.5f), (float) w * 0.5f, 30.0f,
                                                 Colours::shared.withAlpha (0.0f), (float) w * 0.5f + 160.0f, 30.0f, true));
        g.fillEllipse ((float) w * 0.5f - 160.0f, -130.0f, 320.0f, 320.0f);
    }

    // darken the top so the title reads on a busy painting
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.6f), 0.0f, 0.0f, juce::Colours::transparentBlack, 0.0f, 80.0f, false));
    g.fillRect (0, 0, w, 80);
    g.setFont (font (30.0f, true));
    hw::engraved (g, "SYNTHFORGE", { 18.0f, 12.0f, 260.0f, 36.0f }, juce::Justification::centredLeft, Colours::text);
    g.setFont (font (12.5f, true));
    hw::engraved (g, "INSTRUMENTS", { 226.0f, 22.0f, 200.0f, 20.0f }, juce::Justification::centredLeft, Colours::shared);

    const int model = juce::jmax (0, shownModel);
    int screw = 0;
    plate (g, libraryPlate.toFloat(), "LIBRARY", Colours::shared, screw);
    plate (g, displayPlate.toFloat(), "NOW PLAYING", Colours::forModel (model), screw);
    plate (g, modelPlate.toFloat(), juce::String (synth::kModels[model].name).toUpperCase(), Colours::forModel (model), screw);
    plate (g, sharedPlate.toFloat(), "SOUND", Colours::shared, screw);
    plate (g, keysPlate.toFloat(), {}, Colours::forModel (model), screw);
}

void SynthForgeEditor::paint (juce::Graphics& g)
{
    if (backdrop.isValid())
        g.drawImageAt (backdrop, 0, 0);
    else
        g.fillAll (Colours::bg);

    // NOW PLAYING: the sound in an LCD window
    const int model = juce::jmax (0, shownModel);
    const auto c = Colours::forModel (model);
    const auto lcd = lcdArea.toFloat();
    lcdWindow (g, lcd);
    auto inner = lcd.reduced (14.0f, 4.0f);
    g.setFont (font (22.0f, true));
    lcdText (g, proc.getSoundName() + (shownEdited ? " *" : ""), inner.removeFromTop (inner.getHeight() * 0.6f),
             juce::Justification::centredLeft, c.interpolatedWith (juce::Colours::white, 0.25f));
    g.setFont (font (10.5f, true));
    const auto& ref = synth::allSounds()[(size_t) juce::jlimit (0, proc.getNumPrograms() - 1, shownSound)];
    const auto where = juce::String (synth::kModels[model].name).toUpperCase() + "  /  "
                     + juce::String (synth::packs()[(size_t) ref.pack].name).toUpperCase() + " PACK";
    lcdText (g, where, inner, juce::Justification::centredLeft, Colours::dimText);
    lcdText (g, modWheelText (model), inner, juce::Justification::centredRight, Colours::dimText);

    if (model == synth::kSampler)   // which samples play, on the instrument plate's title row
    {
        g.setFont (font (11.5f, true));
        hw::engraved (g, shownSamples, samplesTextArea.toFloat(), juce::Justification::centredRight,
                      proc.hasSamples() ? Colours::text : Colours::dimText);
    }
}

void SynthForgeEditor::resized()
{
    auto r = getLocalBounds().reduced (12);
    zoom.button.setBounds (r.removeFromTop (48).removeFromRight (88).withSizeKeepingCentre (88, 26));   // title row

    keysPlate = r.removeFromBottom (112);
    keyboard.setBounds (keysPlate.reduced (18, 14));
    r.removeFromBottom (10);

    libraryPlate = r.removeFromLeft (250);
    libraryView.setBounds (libraryPlate.reduced (14, 10).withTrimmedTop (kTitleH));
    library.setSize (libraryView.getMaximumVisibleWidth(), library.preferredHeight());
    r.removeFromLeft (10);

    displayPlate = r.removeFromTop (100);
    {
        auto d = displayPlate.reduced (16, 12).withTrimmedTop (kTitleH - 6);
        auto buttons = d.removeFromRight (84 + 104);
        nextButton.setBounds (buttons.removeFromRight (38).withSizeKeepingCentre (38, 30));
        buttons.removeFromRight (8);
        prevButton.setBounds (buttons.removeFromRight (38).withSizeKeepingCentre (38, 30));
        buttons.removeFromRight (12);
        chordsButton.setBounds (buttons.removeFromRight (92).withSizeKeepingCentre (92, 30));
        d.removeFromRight (10);
        lcdArea = d;
    }
    r.removeFromTop (10);

    modelPlate = r.removeFromTop ((r.getHeight() - 10) * 11 / 20);
    {
        auto title = modelPlate.reduced (16, 8).removeFromTop (kTitleH - 4);
        samplesButton.setBounds (title.removeFromRight (130).withSizeKeepingCentre (130, 22));
        title.removeFromRight (10);
        samplesTextArea = title.withTrimmedLeft (170);
    }
    r.removeFromTop (10);
    sharedPlate = r;

    auto layoutKnobs = [] (auto& knobs, juce::Rectangle<int> area, int perRow)
    {
        area = area.reduced (14, 8).withTrimmedTop (kTitleH - 4);
        const int rows = ((int) knobs.size() + perRow - 1) / perRow;
        const int rowH = area.getHeight() / rows;
        for (int row = 0; row < rows; ++row)
        {
            auto line = area.removeFromTop (rowH);
            const int w = line.getWidth() / perRow;
            for (int c = 0; c < perRow; ++c)
            {
                const int i = row * perRow + c;
                if (i >= (int) knobs.size()) break;
                auto cell = line.removeFromLeft (w).reduced (4, 0);
                knobs[(size_t) i].label.setBounds (cell.removeFromTop (kKnobLabelH));
                const int size = juce::jmin (cell.getWidth(), cell.getHeight() - kValueH, 96) + kValueH;
                knobs[(size_t) i].slider.setBounds (cell.withHeight (size));
            }
        }
    };
    chordsPanel.setBounds (modelPlate.getUnion (sharedPlate));
    layoutKnobs (modelKnobs, modelPlate, modelPlate.getWidth() >= 540 ? 6 : 3);
    layoutKnobs (sharedKnobs, sharedPlate, 5);
    sharedKnobs[4].slider.setTooltip ("Send your kick track to SynthForge's \"Kick (duck)\" input (REAPER: a send to channels 3/4) "
                                      "and turn this up: every kick pushes the sound down for a moment, so kick and bass don't fight");

    renderBackdrop();
}
