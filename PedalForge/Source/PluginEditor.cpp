#include "PluginEditor.h"

namespace Colours
{
    const juce::Colour bg      { 0xff141518 };
    const juce::Colour board   { 0xff1d1f24 };
    const juce::Colour panel   { 0xff22252c };
    const juce::Colour outline { 0xff30343d };
    const juce::Colour text    { 0xffe8e9ec };
    const juce::Colour dim     { 0xff8b919c };
    const juce::Colour led     { 0xffff3b30 };
    const juce::Colour accent  { 0xfff5a623 };
    const juce::Colour stereo  { 0xff3d8bfd };
    const juce::Colour good    { 0xff4cd964 };
}

static juce::Font font (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
}

// a note's name without its octave, e.g. F#
static juce::String pitchName (int midi)
{
    return chords::kNoteNames[((midi % 12) + 12) % 12];
}

static juce::String noteName (int midi)
{
    return midi < 0 ? juce::String ("-") : juce::MidiMessage::getMidiNoteName (midi, true, true, 4);
}

// =====================================================================  SnapshotBar

SnapshotBar::SnapshotBar (PedalForgeProcessor& p) : proc (p)
{
    setTooltip ("Snapshots: each footswitch remembers which pedals are on and how every knob is set. "
                "Click (or keys 1-8, or MIDI) to switch. Right-click to rename, save or assign a MIDI footswitch.");
}

juce::Rectangle<int> SnapshotBar::buttonArea (int i) const
{
    auto r = getLocalBounds().withTrimmedLeft (110);
    const int w = juce::jmin (150, r.getWidth() / snap::kCount);
    return juce::Rectangle<int> (r.getX() + i * w, r.getY(), w, r.getHeight()).reduced (4, 2);
}

int SnapshotBar::buttonAt (juce::Point<int> p) const
{
    for (int i = 0; i < snap::kCount; ++i)
        if (buttonArea (i).contains (p)) return i;
    return -1;
}

void SnapshotBar::paint (juce::Graphics& g)
{
    g.setColour (Colours::dim);
    g.setFont (font (12.0f, true));
    g.drawText ("SNAPSHOTS", getLocalBounds().withWidth (104).withTrimmedBottom (14), juce::Justification::centredLeft);
    g.setFont (font (10.0f));
    g.drawText (proc.remembersTweaks() ? "tweaks stick" : "tweaks reset", getLocalBounds().withWidth (104).withTrimmedTop (22),
                juce::Justification::centredLeft);

    const int active = proc.activeSnapshot(), learning = proc.snapshotMidiLearning();
    for (int i = 0; i < snap::kCount; ++i)
    {
        const auto r = buttonArea (i).toFloat();
        const bool on = i == active, stored = proc.snapshotStored (i);
        g.setColour (on ? Colours::accent.withAlpha (0.22f) : i == hover ? Colours::panel.brighter (0.08f) : Colours::panel);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (on ? Colours::accent : Colours::outline);
        g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, on ? 1.6f : 1.0f);

        // the LED
        const auto led = juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ r.getX() + 12.0f, r.getCentreY() - 6.0f });
        g.setColour (on ? Colours::led : Colours::led.withAlpha (0.18f));
        g.fillEllipse (led);
        if (on) { g.setColour (Colours::led.withAlpha (0.3f)); g.fillEllipse (led.expanded (3.0f)); }

        auto text = r.toNearestInt().withTrimmedLeft (22).withTrimmedRight (4);
        const auto name = proc.snapshotName (i);
        g.setColour (stored || on ? Colours::text : Colours::dim);
        g.setFont (font (13.0f, true));
        g.drawText (juce::String (i + 1) + (name.isNotEmpty() ? "  " + name : juce::String()),
                    text.withTrimmedBottom (text.getHeight() / 2 - 2), juce::Justification::bottomLeft, true);
        g.setFont (font (10.0f));
        g.setColour (learning == i ? Colours::accent : Colours::dim);
        const auto midi = proc.snapshotMidiText (i);
        const juce::String sub = learning == i ? juce::String ("press a MIDI switch...")
                               : midi.isNotEmpty() ? midi : stored ? juce::String() : juce::String ("empty");
        g.drawText (sub, text.withTrimmedTop (text.getHeight() / 2 + 2), juce::Justification::topLeft, true);
    }
}

void SnapshotBar::mouseMove (const juce::MouseEvent& e)
{
    const int h = buttonAt (e.getPosition());
    if (h != hover) { hover = h; repaint(); }
}

void SnapshotBar::mouseExit (const juce::MouseEvent&) { hover = -1; repaint(); }

void SnapshotBar::mouseDown (const juce::MouseEvent& e)
{
    const int i = buttonAt (e.getPosition());
    if (e.mods.isPopupMenu()) { menu (i); return; }
    if (i >= 0) { proc.selectSnapshot (i); repaint(); }
}

void SnapshotBar::menu (int i)
{
    juce::PopupMenu m;
    if (i >= 0)
    {
        const auto label = "snapshot " + juce::String (i + 1);
        m.addItem (1, "Rename " + label + "...");
        m.addItem (2, "Save the current sound into " + label);
        m.addSeparator();
        if (proc.snapshotMidiLearning() == i) m.addItem (4, "Stop waiting for MIDI");
        else m.addItem (3, "Assign a MIDI footswitch (press it next)");
        m.addItem (5, "Forget its MIDI footswitch", proc.snapshotMidiText (i).isNotEmpty());
        m.addSeparator();
    }
    m.addItem (6, "Remember tweaks in the active snapshot", true, proc.remembersTweaks());
    m.addItem (7, "MIDI Program Change 1-8 selects snapshots", true, proc.programChangeSelects());
    juce::Component::SafePointer<SnapshotBar> self (this);
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [self, i] (int id)
    {
        if (self == nullptr) return;
        auto& p = self->proc;
        if (id == 1) self->rename (i);
        if (id == 2) p.saveSnapshot (i);
        if (id == 3) p.learnSnapshotMidi (i);
        if (id == 4) p.learnSnapshotMidi (-1);
        if (id == 5) p.forgetSnapshotMidi (i);
        if (id == 6) p.setRemembersTweaks (! p.remembersTweaks());
        if (id == 7) p.setProgramChangeSelects (! p.programChangeSelects());
        self->repaint();
    });
}

void SnapshotBar::rename (int i)
{
    renameDialog = std::make_unique<juce::AlertWindow> ("Snapshot " + juce::String (i + 1), "A short name, e.g. Verse, Chorus, Solo.",
                                                        juce::MessageBoxIconType::NoIcon, this);
    renameDialog->addTextEditor ("name", proc.snapshotName (i), "Name:");
    renameDialog->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    renameDialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    renameDialog->enterModalState (true, juce::ModalCallbackFunction::create ([this, i] (int result)
    {
        if (result == 1 && renameDialog != nullptr) proc.setSnapshotName (i, renameDialog->getTextEditorContents ("name"));
        renameDialog.reset();
        repaint();
    }), false);
}

// =====================================================================  PedalTile

static juce::String choiceText (int param, const float* v)
{
    const auto list = juce::StringArray::fromTokens (pedal::kParams[param].choices, "|", "");
    return list[juce::jlimit (0, list.size() - 1, (int) std::lround (v[param]))];
}

// short text for the pedal's little display
static juce::String displayText (int m, const float* v)
{
    using namespace pedal;
    auto up = [] (const juce::String& t) { return t.toUpperCase(); };
    switch (m)
    {
        case mGate:    return juce::String ((int) std::lround (v[pGateThresh])) + " dB";
        case mSwell:   return juce::String ((int) std::lround (v[pSwellRise])) + " ms";
        case mWah:     return juce::String (v[pWahMode] > 0.5f ? "BAND" : "LOW") + (v[pWahDir] > 0.5f ? " DOWN" : " UP");
        case mVibe:    return up (choiceText (pVibeMode, v));
        case mPhaser:  return choiceText (pPhStages, v) + " STAGE";
        case mFlanger: return juce::String (v[pFlManual], 1) + " ms";
        case mChorus:  return choiceText (pChVoices, v) + " VOICE";
        case mTrem:    return up (choiceText (pTrShape, v)) + (v[pTrSync] > 0.5f ? " " + choiceText (pTrSync, v) : juce::String());
        case mRotary:  return up (choiceText (pRtSpeed, v));
        case mDelay:   return up (choiceText (pDlMode, v)) + " " + (v[pDlSync] > 0.5f ? choiceText (pDlSync, v)
                                                                                     : juce::String ((int) std::lround (v[pDlTime])) + "ms");
        case mReverb:  return up (choiceText (pRvMode, v));
        case mPedalWah:return (int) std::lround (v[pPwMode]) == 0 ? up (choiceText (pPwModel, v)) : up (choiceText (pPwMode, v));
        case mHarm:
        {
            static const char* abbr[13] { "maj", "dor", "phr", "lyd", "mix", "min", "loc", "hmin", "mmin", "majP", "minP", "blues", "fixed" };
            juce::String t = (int) std::lround (v[pHmMode]) == 12 ? juce::String() : choiceText (pHmKey, v) + " ";
            t << abbr[juce::jlimit (0, 12, (int) std::lround (v[pHmMode]))];
            // intervals as scale steps: "E min 3+5" = 3rds and 5ths in E minor
            static const char* steps[18] { "", "-8", "-6", "-5", "-4", "-3", "-2", "1", "2", "3", "4", "5", "6", "7", "8", "10", "12", "15" };
            juce::String ivs;
            for (int iv : { (int) std::lround (v[pHmV1]), (int) std::lround (v[pHmV2]) })
                if (iv > 0) ivs << (ivs.isEmpty() ? "" : "+") << steps[juce::jlimit (0, 17, iv)];
            if ((int) std::lround (v[pHmPlaying]) == 1) ivs << (ivs.isEmpty() ? "" : " ") << "CHORDS";
            return ivs.isEmpty() ? t : t + " " + ivs;
        }
        case mBass:    return choiceText (pBsOctave, v).toUpperCase() + ((int) std::lround (v[pBsPlaying]) == 1 ? " CHORDS" : "");
        case mSlicer:  return choiceText (pSlPattern, v).toUpperCase() + " " + choiceText (pSlRate, v);
        case mStepFilter: return choiceText (pSfPattern, v).toUpperCase() + " " + choiceText (pSfRate, v);
        case mArp:     return choiceText (pArChord, v).toUpperCase().replace ("IN KEY: ", choiceText (pArKey, v) + " ")
                              + " " + choiceText (pArPattern, v).toUpperCase() + " " + choiceText (pArRate, v);
        case mCrush:   return juce::String (v[pBcBits], 1) + " BIT " + juce::String ((int) std::lround (v[pBcRate] / 1000.0f)) + "k";
        case mRing:    return (int) std::lround (v[pRmCarrier]) == 1 ? up (choiceText (pRmInterval, v))
                                                                      : juce::String ((int) std::lround (v[pRmFreq])) + " HZ";
        case mFreeze:  return up (choiceText (pFzMode, v));
        case mSynth:   return up (choiceText (pGsWave, v)) + ((int) std::lround (v[pGsNotes]) == 1 ? " CHORDS" : "")
                              + ((int) std::lround (v[pGsOctave]) != 2 ? " " + choiceText (pGsOctave, v) : juce::String());
        default: return {};
    }
}

PedalTile::PedalTile (PedalForgeEditor& o, PedalForgeProcessor& p, int s, int t)
    : slot (s), type (t), owner (o), proc (p)
{
    footswitch.onStateChange = [this] { repaint(); };
    addAndMakeVisible (footswitch);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, PedalForgeProcessor::slotParamId (slot, -1), footswitch);
}

juce::RangedAudioParameter* PedalTile::paramOf (int param) const
{
    return proc.apvts.getParameter (proc.paramIdFor (slot, param));
}

face::Face PedalTile::currentFace() const
{
    const auto r = getLocalBounds().toFloat().reduced (4.0f);
    auto f = face::layout (type, r.getWidth(), r.getHeight(), (face::Switch) owner.skin().switchStyle (type));
    auto shift = [&r] (face::Box& b) { b.x += r.getX(); b.y += r.getY(); };
    for (auto& c : f.controls) { c.x += r.getX(); c.y += r.getY(); shift (c.area); }
    shift (f.display); shift (f.art); shift (f.name); shift (f.sw);
    f.ledX += r.getX(); f.ledY += r.getY();
    return f;
}

int PedalTile::controlAt (const face::Face& f, juce::Point<float> p) const
{
    for (int i = 0; i < (int) f.controls.size(); ++i)
    {
        const auto& c = f.controls[(size_t) i];
        if (c.kind == face::kTreadle)
        {
            if (juce::Rectangle<float> (c.area.x, c.area.y, c.area.w, c.area.h).contains (p)) return i;
        }
        else if (p.getDistanceFrom ({ c.x, c.y }) <= juce::jmax (c.r * 1.35f, 7.0f))
            return i;
    }
    return -1;
}

static juce::Rectangle<float> rectOf (const face::Box& b) { return { b.x, b.y, b.w, b.h }; }

// ---- the FX Loop screen: what the hosted plugin has loaded, as a signal path
// The processor reports the amp models and IRs found in the plugin's state, several joined by " / ".
// Two models = two chains (TONE3000's Left / Right), each followed by its IR (or the one shared IR).
static juce::String loopHead (const PedalForgeProcessor& proc, int slot)
{
    if (! proc.hasLoopPlugin (slot)) return "FX LOOP";
    auto head = proc.getLoopPluginName (slot);
    if (const auto preset = proc.getLoopPluginPreset (slot); preset.isNotEmpty())
        head << juce::String::fromUTF8 ("  \xc2\xb7  ") << preset;
    return head;
}

static std::vector<gfx::LoopChain> loopChains (const PedalForgeProcessor& proc, int slot)
{
    auto split = [] (const juce::String& joined)
    {
        juce::StringArray out;
        auto rest = joined;
        while (rest.isNotEmpty())
        {
            out.add (rest.upToFirstOccurrenceOf (" / ", false, false).trim());
            rest = rest.fromFirstOccurrenceOf (" / ", false, false);
        }
        out.removeEmptyStrings();
        return out;
    };
    const auto models = split (proc.getLoopModel (slot));
    const auto irs = split (proc.getLoopIr (slot));

    std::vector<gfx::LoopChain> chains;
    const int rows = juce::jlimit (1, 2, models.size());
    for (int i = 0; i < rows; ++i)
    {
        gfx::LoopChain c;
        if (i < models.size())
            c.push_back ({ models.size() > 1 ? (i == 0 ? "AMP L" : "AMP R") : "AMP", models[i] });
        if (irs.size() > 0)
            c.push_back ({ "IR", irs[juce::jmin (i, irs.size() - 1)] });
        if (c.empty())   // nothing recognised inside: just the plugin
            c.push_back ({ "PLUGIN", proc.getLoopPluginName (slot) });
        chains.push_back (std::move (c));
    }
    return chains;
}

void PedalTile::paint (juce::Graphics& g)
{
    float v[pedal::kNumParams];
    proc.slotValues (slot, v);
    const bool on = v[pedal::kOnParam[type]] > 0.5f;
    const auto& info = pedal::kModules[type];
    auto norm = [this] (int p)
    {
        auto* prm = paramOf (p);
        return prm != nullptr ? prm->getValue() : 0.0f;
    };

    const auto r = getLocalBounds().toFloat().reduced (4.0f);
    const auto f = currentFace();
    const float sy = f.sy;
    const juce::Colour colour (owner.skin().colour (type));

    juce::Graphics::ScopedSaveState state (g);
    if (dragging) g.setOpacity (0.55f);

    // the skin's picture behind the whole face (inside the painted rim), scaled once per size / skin change
    const auto& picture = owner.skin().face (type);
    const auto artArea = r.reduced (juce::jmax (5.0f, 6.0f * sy)).getSmallestIntegerContainer();
    if (! picture.isValid()) faceCache = {};
    else if (faceGen != owner.skin().generation || faceCache.getBounds() != artArea.withZeroOrigin())
    {
        faceCache = gfx::coverScaled (picture, artArea, juce::jmax (3.0f, 5.0f * sy));
        faceGen = owner.skin().generation;
    }
    const bool skinned = picture.isValid();
    if (skinned)
    {
        gfx::drawPaintedEnclosure (g, r, colour, on, selected);
        juce::Graphics::ScopedSaveState artState (g);
        juce::Path faceShape; faceShape.addRoundedRectangle (artArea.toFloat(), 6.0f);
        g.reduceClipRegion (faceShape);
        g.setOpacity (dragging ? 0.3f : (on ? 1.0f : 0.5f));
        g.drawImageAt (faceCache, artArea.getX(), artArea.getY());
        g.setOpacity (1.0f);
        // shade under the controls so their labels stay readable on any picture
        const float shadeEnd = f.art.h > 0 ? f.art.y : f.name.y;
        juce::ColourGradient shade (juce::Colours::black.withAlpha (0.5f), 0.0f, (float) artArea.getY(),
                                    juce::Colours::black.withAlpha (0.0f), 0.0f, shadeEnd + 10.0f * sy, false);
        g.setGradientFill (shade);
        g.fillRect (artArea.toFloat().withBottom (shadeEnd + 10.0f * sy));
        // and a little at the bottom, around the switch and the controls beside it
        juce::ColourGradient low (juce::Colours::black.withAlpha (0.0f), 0.0f, f.sw.y - 14.0f * sy,
                                  juce::Colours::black.withAlpha (0.4f), 0.0f, (float) artArea.getBottom(), false);
        g.setGradientFill (low);
        g.fillRect (artArea.toFloat().withTop (f.sw.y - 14.0f * sy));
    }
    else
    {
        auto body = colour;
        if (! on) body = body.withMultipliedSaturation (0.35f).withMultipliedBrightness (0.6f);
        gfx::drawEnclosure (g, r, body, selected);
    }

    if (! f.ledInSwitch) gfx::drawLed (g, f.ledX, f.ledY, on);
    const bool loopEmpty = type == pedal::mLoop && ! proc.hasLoopPlugin (slot);
    if (type == pedal::mLoop)
        gfx::drawLoopScreen (g, rectOf (f.display), loopHead (proc, slot), loopEmpty ? std::vector<gfx::LoopChain>() : loopChains (proc, slot),
                             "EMPTY\ndouble-click to load an amp", on, sy);
    else
        gfx::drawDisplay (g, rectOf (f.display), displayText (type, v), on);

    for (const auto& c : f.controls)
    {
        const bool active = pedal::inactiveReason (c.param, v) == nullptr && ! loopEmpty;
        const float n = norm (c.param);
        const int index = c.steps > 1 ? juce::jlimit (0, c.steps - 1, (int) std::lround (n * (float) (c.steps - 1))) : 0;
        switch (c.kind)
        {
            case face::kTreadle:
                gfx::drawTreadle (g, rectOf (c.area), n, on, active);
                continue;
            case face::kToggle:   gfx::drawToggle (g, c.x, c.y, c.r, index, c.steps, active); break;
            case face::kSelector: gfx::drawSelector (g, c.x, c.y, c.r, index, c.steps, active); break;
            case face::kKnob: case face::kMini: gfx::drawKnob (g, c.x, c.y, c.r, n, active); break;
        }
        const bool big = c.kind == face::kKnob;
        if (sy < (big ? 0.8f : 0.9f)) continue;   // small pedals: the labels would sit on the controls
        const auto text = juce::String (face::label (c.param));
        const float fs = big ? juce::jmax (6.5f, 7.5f * sy) : juce::jmax (5.8f, 6.2f * sy);
        const auto lab = juce::Rectangle<float> (c.x - 26.0f, c.y + c.r + (big ? 3.0f : 2.0f) * sy, 52.0f, fs + 2.0f).toNearestInt();
        g.setFont (gfx::font (fs, true));
        g.setColour (juce::Colours::black.withAlpha (skinned ? 0.85f : 0.5f));
        g.drawText (text, lab.translated (1, 1), juce::Justification::centred);
        g.setColour (juce::Colours::white.withAlpha (active ? 0.92f : 0.35f));
        g.drawText (text, lab, juce::Justification::centred);
    }

    // the name: big outlined letters on a skinned pedal, engraved on a plain one
    const auto nameArea = rectOf (f.name);
    if (skinned)
    {
        // a big title, centred where the layout puts the name
        const float th = juce::jmin (36.0f * sy, r.getWidth() * 0.3f);
        const auto titleArea = juce::Rectangle<float> (r.getWidth() * 0.92f, th).withCentre (nameArea.getCentre()).withY (juce::jmin (nameArea.getCentre().y - th * 0.5f, f.sw.y - th - 6.0f * sy));
        const auto& titlePic = owner.skin().titleImage (type);
        if (titlePic.isValid())
        {
            g.setOpacity (on ? 1.0f : 0.6f);
            g.drawImage (titlePic, titleArea, juce::RectanglePlacement::centred);
            g.setOpacity (1.0f);
        }
        else
        {
            auto tf = owner.skin().titleFont (type);
            const auto font = tf != nullptr ? juce::Font (juce::FontOptions (tf).withHeight (th * 0.95f)) : gfx::font (th * 0.8f, true);
            juce::GlyphArrangement ga;
            ga.addFittedText (font, owner.skin().title (type), titleArea.getX(), titleArea.getY(),
                              titleArea.getWidth(), titleArea.getHeight(), juce::Justification::centred, 1, 0.6f);
            juce::Path text; ga.createPath (text);
            // hand-lettered feel: each pedal's title sits at its own slight angle
            const float tilt = ((float) ((type * 7) % 5) - 2.0f) * 0.022f;
            text.applyTransform (juce::AffineTransform::rotation (tilt, titleArea.getCentreX(), titleArea.getCentreY()));
            const float ink = juce::jmax (2.0f, th * 0.13f);
            g.setColour (juce::Colours::black.withAlpha (0.55f));      // drop shadow
            g.fillPath (text, juce::AffineTransform::translation (ink * 0.5f, ink * 0.7f));
            g.strokePath (text, juce::PathStrokeType (ink, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                          juce::AffineTransform::translation (ink * 0.5f, ink * 0.7f));
            g.setColour (juce::Colours::black);                        // ink outline
            g.strokePath (text, juce::PathStrokeType (ink, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const auto fill = owner.skin().titleColour (type);
            g.setColour (on ? fill : fill.withMultipliedSaturation (0.3f).withMultipliedBrightness (0.6f));
            g.fillPath (text);
        }
    }
    else
    {
        g.setFont (gfx::font (juce::jmin (13.0f * sy, r.getWidth() * 0.16f), true));
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawText (info.shortName, nameArea.toNearestInt().translated (0, 1), juce::Justification::centred);
        g.setColour (on ? juce::Colours::white : juce::Colours::white.withAlpha (0.55f));
        g.drawText (info.shortName, nameArea.toNearestInt(), juce::Justification::centred);
    }

    // slot number (the automation names start with it: "P3 Delay Time")
    g.setFont (gfx::font (8.0f, true));
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillRoundedRectangle (r.getX() + 6.0f, r.getY() + 5.0f * sy, 19.0f, 11.0f, 5.5f);
    g.setColour (juce::Colours::white.withAlpha (0.7f));
    g.drawText ("P" + juce::String (slot + 1), juce::Rectangle<float> (r.getX() + 6.0f, r.getY() + 5.0f * sy, 19.0f, 11.0f).toNearestInt(),
                juce::Justification::centred);

    // what leaves this pedal right now: ST (stereo) or M (mono)
    const bool st = owner.isStereo (slot);
    const juce::Rectangle<float> pill (r.getRight() - 25.0f, r.getY() + 5.0f * sy, 19.0f, 11.0f);
    g.setColour (st ? Colours::stereo : juce::Colours::black.withAlpha (0.45f));
    g.fillRoundedRectangle (pill, 5.5f);
    g.setColour (st ? juce::Colours::white : juce::Colours::white.withAlpha (0.6f));
    g.drawText (st ? "ST" : "M", pill.toNearestInt(), juce::Justification::centred);

    if (owner.showCpu) paintCpu (g);
}

juce::Rectangle<int> PedalTile::cpuArea() const
{
    const auto r = getLocalBounds().toFloat().reduced (4.0f);
    return juce::Rectangle<float> (r.getRight() - 64.0f, r.getY() + 5.0f * currentFace().sy, 36.0f, 11.0f).toNearestInt();
}

// how much of the computer this pedal takes (an FX Loop: with its plugin), left of the ST/M sign
void PedalTile::paintCpu (juce::Graphics& g)
{
    const float pc = proc.cpuLoad (slot) * 100.0f;
    const auto area = cpuArea().toFloat();
    const auto col = pc >= 15.0f ? juce::Colour (0xffd23c2c) : pc >= 5.0f ? juce::Colour (0xffd9902a) : juce::Colours::black.withAlpha (0.55f);
    g.setColour (col);
    g.fillRoundedRectangle (area, 5.5f);
    g.setColour (juce::Colours::white.withAlpha (pc >= 5.0f ? 1.0f : 0.75f));
    g.setFont (gfx::font (8.0f, true));
    const auto text = pc < 0.1f ? juce::String ("<0.1%") : pc < 10.0f ? juce::String (pc, 1) + "%" : juce::String (juce::roundToInt (pc)) + "%";
    g.drawText (text, area.toNearestInt(), juce::Justification::centred);
}

void PedalTile::resized()
{
    const auto f = currentFace();
    footswitch.setStyle (owner.skin().switchStyle (type), juce::Colour (owner.skin().colour (type)));
    footswitch.setBounds (rectOf (f.sw).getSmallestIntegerContainer());
}

void PedalTile::mouseMove (const juce::MouseEvent& e)
{
    // full name and value of the control under the mouse (the printed labels are short)
    juce::String tip;
    const auto f = currentFace();
    if (const int i = controlAt (f, e.position); i >= 0)
        if (auto* prm = paramOf (f.controls[(size_t) i].param))
            tip = prm->getName (64) + ": " + prm->getCurrentValueAsText();
    if (tip.isEmpty() && type == pedal::mLoop)
    {
        if (! proc.hasLoopPlugin (slot))
            tip = "FX Loop: click the display to choose a plugin";
        else
        {
            tip = proc.getLoopPluginName (slot);
            if (proc.getLoopPluginPreset (slot).isNotEmpty()) tip << "\nPreset: " << proc.getLoopPluginPreset (slot);
            if (proc.getLoopModel (slot).isNotEmpty()) tip << "\nModel: " << proc.getLoopModel (slot);
            if (proc.getLoopIr (slot).isNotEmpty()) tip << "\nIR: " << proc.getLoopIr (slot);
            tip << "\nClick the display (or double-click the pedal) to open it";
        }
    }
    setTooltip (tip);
}

void PedalTile::mouseDown (const juce::MouseEvent& e)
{
    owner.selectSlot (slot);
    if (e.mods.isPopupMenu()) { owner.pedalMenu (slot); return; }
    // a control on the pedal: work it right here instead of moving the pedal
    const auto f = currentFace();
    if (const int i = controlAt (f, e.position); i >= 0)
    {
        const auto& c = f.controls[(size_t) i];
        auto* prm = paramOf (c.param);
        if (prm == nullptr) return;
        if (c.kind == face::kToggle)
        {
            // a click flips the switch to its next position
            const int idx = juce::jlimit (0, c.steps - 1, (int) std::lround (prm->getValue() * (float) (c.steps - 1)));
            prm->beginChangeGesture();
            prm->setValueNotifyingHost ((float) ((idx + 1) % c.steps) / (float) (c.steps - 1));
            prm->endChangeGesture();
            turning = -2;   // swallow the rest of this click
            repaint();
            return;
        }
        turning = c.param;
        turnStart = prm->getValue();
        prm->beginChangeGesture();
    }
}

void PedalTile::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || turning == -2) return;
    if (turning >= 0)
    {
        if (auto* prm = paramOf (turning))
        {
            // up (or right) = more; 150 px for the whole range, Shift for fine steps
            const float range = e.mods.isShiftDown() ? 600.0f : 150.0f;
            const float dist = (float) (e.getDistanceFromDragStartX() - e.getDistanceFromDragStartY());
            prm->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, turnStart + dist / range));
            repaint();
            setTooltip (prm->getName (64) + ": " + prm->getCurrentValueAsText());
        }
        return;
    }
    if (! dragging && e.getDistanceFromDragStart() > 10)
    {
        dragging = true;
        repaint();
    }
    if (dragging)
        owner.dragNode (slot, -1, e.getScreenPosition());
}

void PedalTile::mouseUp (const juce::MouseEvent& e)
{
    if (turning != -1)
    {
        if (turning >= 0)
            if (auto* prm = paramOf (turning)) prm->endChangeGesture();
        turning = -1;
        return;
    }
    if (dragging)
    {
        dragging = false;
        owner.dropNode();
        repaint();
    }
    else if (type == pedal::mLoop && ! e.mods.isPopupMenu() && rectOf (currentFace().display).expanded (2.0f).contains (e.position))
    {
        owner.openLoop (slot);   // the display names what's loaded: clicking it opens that
    }
}

// double-click a knob on the pedal: back to its default (an FX Loop elsewhere: open its plugin)
void PedalTile::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto f = currentFace();
    if (type == pedal::mLoop && controlAt (f, e.position) < 0)
    {
        owner.openLoop (slot);
        return;
    }
    if (const int i = controlAt (f, e.position); i >= 0 && f.controls[(size_t) i].kind != face::kToggle)
        if (auto* prm = paramOf (f.controls[(size_t) i].param))
        {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->getDefaultValue());
            prm->endChangeGesture();
            repaint();
        }
}

// =====================================================================  SplitBlock

SplitBlock::SplitBlock (PedalForgeEditor& o, PedalForgeProcessor& p, int splitId, bool merge)
    : split (splitId), isMerge (merge), owner (o), proc (p)
{
    setTooltip (merge ? "Merge: click to set each path's level, pan and polarity. Right-click to remove the split."
                      : "Split: click to choose Y, A/B route or crossover. Drag to move it with its paths. Right-click to remove it.");
}

void SplitBlock::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    if (dragging) g.setOpacity (0.5f);
    // the connection between the two paths
    g.setColour (juce::Colour (0xff0a0a0a));
    g.fillRoundedRectangle (b.getCentreX() - 3.0f, yA, 6.0f, yB - yA, 3.0f);
    // the junction box on path A's row
    auto box = juce::Rectangle<float> (b.getX() + 2.0f, yA - 30.0f, b.getWidth() - 4.0f, 60.0f);
    juce::ColourGradient grad (juce::Colour (0xff4a505c), 0.0f, box.getY(), juce::Colour (0xff272a31), 0.0f, box.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (box, 6.0f);
    g.setColour (selected ? Colours::accent : juce::Colours::white.withAlpha (0.25f));
    g.drawRoundedRectangle (box, 6.0f, selected ? 2.0f : 1.0f);
    // the junction on path B's row
    auto low = juce::Rectangle<float> (b.getCentreX() - 9.0f, yB - 9.0f, 18.0f, 18.0f);
    g.setGradientFill (grad);
    g.fillEllipse (low);
    g.setColour (juce::Colours::white.withAlpha (0.3f));
    g.drawEllipse (low, 1.0f);

    float v[pedal::kNumParams];
    proc.splitValues (split, v);
    g.setColour (juce::Colours::white);
    g.setFont (gfx::font (9.0f, true));
    g.drawText (isMerge ? "MERGE" : "SPLIT", box.removeFromTop (22.0f).toNearestInt(), juce::Justification::centred);
    juce::String sub;
    if (! isMerge)
    {
        const int type = (int) v[pedal::pSpType];
        sub = type == 0 ? "Y" : type == 1 ? "A/B" : juce::String ((int) v[pedal::pSpFreq]) + "Hz";
    }
    else
        sub = v[pedal::pMgBPhase] > 0.5f ? "A-B" : "A+B";
    g.setColour (Colours::accent);
    g.setFont (gfx::font (8.5f, true));
    g.drawText (sub, box.toNearestInt(), juce::Justification::centred);
    g.setColour (juce::Colours::white.withAlpha (0.45f));
    g.setFont (gfx::font (8.0f, true));
    g.drawText ("A", juce::Rectangle<float> (b.getX(), yA - 44.0f, b.getWidth(), 12.0f).toNearestInt(), juce::Justification::centred);
    g.drawText ("B", juce::Rectangle<float> (b.getX(), yB + 11.0f, b.getWidth(), 12.0f).toNearestInt(), juce::Justification::centred);
}

void SplitBlock::mouseDown (const juce::MouseEvent& e)
{
    owner.selectSplit (split);
    if (e.mods.isPopupMenu()) owner.splitMenu (split);
}

void SplitBlock::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    if (! dragging && e.getDistanceFromDragStart() > 10) dragging = true;
    if (dragging) owner.dragNode (-1, split, e.getScreenPosition());
}

void SplitBlock::mouseUp (const juce::MouseEvent&)
{
    if (dragging)
    {
        dragging = false;
        owner.dropNode();
    }
}

// =====================================================================  BoardView

void BoardView::paint (juce::Graphics& g)
{
    const auto& L = owner.boardLayout();
    auto& proc = owner.processor();
    const auto area = getLocalBounds().toFloat();
    juce::ColourGradient bg (juce::Colour (0xff24262c), 0.0f, 0.0f, juce::Colour (0xff17181c), 0.0f, area.getBottom(), false);
    g.setGradientFill (bg);
    g.fillRect (area);

    // the strip under the board: drop a pedal here for a parallel path
    {
        const juce::Rectangle<float> strip (L.strip.x, L.strip.y, L.strip.w, L.strip.h);
        const bool hot = owner.isDragging() && owner.currentDrop().newSplit;
        juce::Path outline; outline.addRoundedRectangle (strip.reduced (2.0f), 8.0f);
        juce::Path dashed;
        const float dashes[] { 6.0f, 5.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);
        g.setColour (hot ? Colours::accent : Colours::outline.brighter (0.3f));
        g.fillPath (dashed);
        g.setColour (hot ? Colours::accent : Colours::dim.withAlpha (0.8f));
        g.setFont (font (12.0f));
        g.drawText ("Drop a pedal here to run it on a parallel path (a new split: the signal goes through it and around it)",
                    strip.toNearestInt(), juce::Justification::centred);
    }

    // empty paths
    g.setColour (Colours::dim.withAlpha (0.6f));
    g.setFont (font (10.0f, true));
    for (const auto& s : L.splits)
    {
        const float w = s.innerX1 - s.innerX0;
        if (s.emptyA) g.drawText ("DRY", juce::Rectangle<float> (s.innerX0, s.yA - 22.0f, w, 14.0f).toNearestInt(), juce::Justification::centred);
        if (s.emptyB) g.drawText ("DRY", juce::Rectangle<float> (s.innerX0, s.yB - 22.0f, w, 14.0f).toNearestInt(), juce::Justification::centred);
    }

    const float cy = L.cableY0;
    g.setFont (font (11.0f, true));
    g.setColour (Colours::dim);
    g.drawText ("IN", 4, (int) cy - 34, 40, 14, juce::Justification::centred);
    g.drawText ("OUT", (int) area.getRight() - 44, (int) cy - 34, 40, 14, juce::Justification::centred);
    g.setFont (font (9.0f, true));
    const bool inSt = owner.isStereo (board::kSrcIn);
    g.setColour (inSt ? Colours::stereo : Colours::dim);
    g.drawText (inSt ? "STEREO" : "MONO", 2, (int) cy + 12, 44, 12, juce::Justification::centred);
    const bool outSt = proc.isStereoBus() && owner.isStereo (L.lastSource);
    g.setColour (outSt ? Colours::stereo : Colours::dim);
    g.drawText (proc.isStereoBus() ? (outSt ? "STEREO" : "MONO") : "MONO BUS", (int) area.getRight() - 50, (int) cy + 12, 48, 12,
                juce::Justification::centred);

    for (const auto& c : L.cables)
        gfx::drawCable (g, c.a.x, c.b.x, c.a.y, owner.isStereo (c.source));

    if (L.chain.empty())
    {
        g.setColour (Colours::dim);
        g.setFont (font (14.0f));
        g.drawText ("Empty board: click a pedal in the list on the left, or drag it here",
                    juce::Rectangle<float> (0.0f, L.rowY (0), area.getWidth(), L.rowH).toNearestInt(), juce::Justification::centred);
    }
}

void BoardView::paintOverChildren (juce::Graphics& g)
{
    const auto& d = owner.currentDrop();
    if (owner.isDragging() && d.valid())
    {
        g.setColour (Colours::accent.withAlpha (d.newSplit ? 0.35f : 1.0f));
        g.fillRoundedRectangle (d.marker.x, d.marker.y, d.marker.w, d.marker.h, 3.0f);
    }
}

void BoardView::mouseDown (const juce::MouseEvent&) { owner.selectNothing(); }

// =====================================================================  LibraryPanel

LibraryPanel::LibraryPanel (PedalForgeEditor& o) : owner (o)
{
    setTooltip ("Click a pedal to add it after the selected one, or drag it to any spot on the board. "
                "Add as many as you like (up to 24 pedals and 8 splits).");
}

std::vector<LibraryPanel::Row> LibraryPanel::rows() const
{
    std::vector<Row> out;
    // rows shrink to fit a short window (every pedal and Split must stay reachable: the list doesn't scroll)
    int heads = 1, items = 1;
    for (const auto& c : pedal::kCategories)
    {
        ++heads;
        for (int t : c.types) { if (t < 0) break; ++items; }
    }
    const int full = 30 + heads * 20 + items * 22 + (heads - 1) * 4 + 6;
    const float k = juce::jlimit (0.6f, 1.0f, (float) getHeight() / (float) full);
    int y = (int) (30 * k);
    const int head = juce::roundToInt (20 * k), item = juce::roundToInt (22 * k);
    for (const auto& c : pedal::kCategories)
    {
        out.push_back ({ -1, { 8, y, getWidth() - 16, head }, c.name }); y += head;
        for (int t : c.types)
        {
            if (t < 0) break;
            out.push_back ({ t, { 8, y, getWidth() - 16, item }, nullptr }); y += item;
        }
        y += juce::roundToInt (4 * k);
    }
    out.push_back ({ -1, { 8, y, getWidth() - 16, head }, "Routing" }); y += head;
    out.push_back ({ kSplitItem, { 8, y, getWidth() - 16, item }, nullptr });
    return out;
}

int LibraryPanel::itemAt (juce::Point<int> p) const
{
    for (const auto& r : rows())
        if (r.kind != -1 && r.area.contains (p)) return r.kind;
    return -100;
}

void LibraryPanel::paint (juce::Graphics& g)
{
    g.setColour (Colours::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.0f);
    g.setColour (Colours::text);
    g.setFont (font (13.0f, true));
    g.drawText ("PEDALS", 12, 6, getWidth() - 24, 20, juce::Justification::centredLeft);
    for (const auto& r : rows())
    {
        if (r.kind == -1)
        {
            g.setColour (Colours::dim);
            g.setFont (font (10.5f, true));
            g.drawText (juce::String (r.heading).toUpperCase(), r.area.withTrimmedTop (juce::jmax (0, r.area.getHeight() - 14)), juce::Justification::centredLeft);
            continue;
        }
        if (r.kind == hover)
        {
            g.setColour (Colours::accent.withAlpha (0.18f));
            g.fillRoundedRectangle (r.area.toFloat(), 4.0f);
        }
        const auto sw = juce::Rectangle<float> ((float) r.area.getX() + 4.0f, (float) r.area.getCentreY() - 6.0f, 12.0f, 12.0f);
        if (r.kind == kSplitItem)
        {
            g.setColour (Colours::dim);
            g.drawLine (sw.getX(), sw.getCentreY(), sw.getRight(), sw.getY(), 1.5f);
            g.drawLine (sw.getX(), sw.getCentreY(), sw.getRight(), sw.getBottom(), 1.5f);
        }
        else
        {
            g.setColour (juce::Colour (pedal::kModules[r.kind].colour));
            g.fillRoundedRectangle (sw, 3.0f);
            g.setColour (juce::Colours::white.withAlpha (0.25f));
            g.drawRoundedRectangle (sw, 3.0f, 1.0f);
        }
        g.setColour (Colours::text);
        g.setFont (font (12.5f));
        g.drawText (r.kind == kSplitItem ? juce::String ("Split (two paths)") : juce::String (pedal::kModules[r.kind].name),
                    r.area.withTrimmedLeft (24), juce::Justification::centredLeft);
    }
}

void LibraryPanel::mouseMove (const juce::MouseEvent& e)
{
    const int h = itemAt (e.getPosition());
    if (h != hover) { hover = h; repaint(); }
    setMouseCursor (h != -100 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void LibraryPanel::mouseExit (const juce::MouseEvent&) { hover = -100; repaint(); }

void LibraryPanel::mouseDown (const juce::MouseEvent& e)
{
    pressed = itemAt (e.getPosition());
    dragging = false;
}

void LibraryPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (pressed == -100) return;
    if (! dragging && e.getDistanceFromDragStart() > 6) dragging = true;
    if (dragging) owner.dragNew (pressed, e.getScreenPosition());
}

void LibraryPanel::mouseUp (const juce::MouseEvent& e)
{
    if (pressed != -100)
    {
        if (dragging) owner.dropNew (pressed);
        else if (itemAt (e.getPosition()) == pressed) owner.addFromLibrary (pressed);
    }
    pressed = -100;
    dragging = false;
}

// =====================================================================  ChordView

static const juce::Identifier kTuningId ("tunerTuning"), kCustomId ("tunerCustom"), kModeId ("tunerMode"),
                              kRefId ("tunerRef"), kMuteId ("tunerMute");

// the strings' open notes as set in the tuner (lowest string first): a listed tuning or your own
static std::vector<int> tunerTuningNotes (const PedalForgeProcessor& proc)
{
    const int t = (int) proc.getTunerSetting (kTuningId, 0);
    std::vector<int> notes;
    if (t < 0)
        for (const auto& s : juce::StringArray::fromTokens (proc.getTunerSetting (kCustomId, {}).toString(), ",", ""))
            if (notes.size() < 8) notes.push_back (juce::jlimit (21, 84, s.getIntValue()));
    if (notes.empty())
    {
        const auto& tu = tuner::kTunings[juce::jlimit (0, tuner::kNumTunings - 1, t)];
        notes.assign (tu.notes, tu.notes + tu.count);
    }
    return notes;
}

// a fretboard seen from above (lowest string at the bottom): the open strings' names on the left, frets numbered under
// it, a dot with the note's name on each pressed string, a ring on an open string, x on a string not played. Shared by
// the CHORD panel and the PLAYER screen's strip.
static void drawNeck (juce::Graphics& g, juce::Rectangle<float> area, const std::vector<int>& tuning, const std::vector<int>& frets,
                      juce::Colour ink, int count = 10)
{
    if (tuning.empty()) return;
    // the neck as you look down at it: lowest string at the bottom, open strings marked left of the nut
    int lo = 99, hi = 0;
    for (int f : frets) if (f > 0) { lo = std::min (lo, f); hi = std::max (hi, f); }
    const int first = hi <= count ? 0 : std::max (1, lo - 2) - 1;   // frets first+1 .. first+count are shown
    const int ns = (int) tuning.size();
    auto neck = area.withTrimmedLeft (34.0f).withTrimmedBottom (14.0f);
    const float openW = 26.0f;
    auto board = neck.withTrimmedLeft (openW);
    const float fw = board.getWidth() / (float) count, sh = neck.getHeight() / (float) std::max (1, ns);
    auto fretCentre = [&] (int f) { return f == 0 ? neck.getX() + openW * 0.5f : board.getX() + fw * ((float) (f - first) - 0.5f); };

    g.setColour (juce::Colour (0xff2a2016));
    g.fillRoundedRectangle (board, 3.0f);
    for (int f = first + 1; f <= first + count; ++f)   // inlays
        if (f == 3 || f == 5 || f == 7 || f == 9 || f == 15 || f == 17 || f == 12 || f == 24)
        {
            g.setColour (juce::Colour (0xff5a4a38));
            const float x = fretCentre (f);
            if (f % 12 == 0) { g.fillEllipse (x - 4, board.getY() + sh - 4, 8, 8); g.fillEllipse (x - 4, board.getBottom() - sh - 4, 8, 8); }
            else g.fillEllipse (x - 4, board.getCentreY() - 4, 8, 8);
        }
    for (int k = 0; k <= count; ++k)   // fret wires (the nut when the neck starts at fret 0)
    {
        const float x = board.getX() + fw * (float) k;
        const bool nut = first == 0 && k == 0;
        g.setColour (nut ? juce::Colour (0xffe8e2d0) : juce::Colour (0xffa0a4aa));
        g.fillRect (x - (nut ? 2.5f : 1.0f), board.getY(), nut ? 5.0f : 2.0f, board.getHeight());
        if (k > 0)
        {
            g.setColour (Colours::dim);
            g.setFont (font (10.0f));
            g.drawText (juce::String (first + k), juce::Rectangle<float> (x - fw, board.getBottom() + 1.0f, fw, 12.0f), juce::Justification::centred);
        }
    }
    const float d = std::min (sh * 0.82f, fw * 0.7f);
    for (int s = 0; s < ns; ++s)
    {
        const float y = neck.getBottom() - sh * ((float) s + 0.5f);
        const float thick = 0.8f + 1.6f * (float) (ns - 1 - s) / (float) std::max (1, ns - 1);   // low strings thicker
        g.setColour (juce::Colour (0xffc9c3b3).withAlpha (0.85f));
        g.fillRect (board.getX(), y - thick * 0.5f, board.getWidth(), thick);
        g.setColour (Colours::dim);
        g.setFont (font (11.0f, true));
        g.drawText (pitchName (tuning[(size_t) s]), juce::Rectangle<float> (neck.getX() - 34.0f, y - 8.0f, 26.0f, 16.0f), juce::Justification::centredRight);
        const int f = s < (int) frets.size() ? frets[(size_t) s] : -1;
        if (f < 0)   // not played
        {
            g.setColour (Colours::dim.withAlpha (0.7f));
            g.setFont (font (13.0f, true));
            g.drawText ("x", juce::Rectangle<float> (fretCentre (0) - 8.0f, y - 8.0f, 16.0f, 16.0f), juce::Justification::centred);
            continue;
        }
        if (f > 0 && (f <= first || f > first + count)) continue;
        const juce::Rectangle<float> dot (fretCentre (f) - d * 0.5f, y - d * 0.5f, d, d);
        g.setColour (ink);
        if (f == 0)
        {
            g.drawEllipse (dot.reduced (3.0f), 2.0f);   // an open string: a ring by the nut
            continue;
        }
        g.fillEllipse (dot);
        g.setColour (juce::Colours::black);
        g.setFont (font (juce::jmin (12.0f, d * 0.5f), true));
        g.drawText (pitchName (tuning[(size_t) s] + f), dot, juce::Justification::centred);
    }
}

namespace
{
// The panel under the CHORD box: the chord, its notes, where they are on the neck (in the tuner's tuning), and the
// chord options. Reads the box every frame, so it follows what you play.
class ChordPanel : public juce::Component, private juce::Timer
{
public:
    explicit ChordPanel (ChordView& v) : view (&v)
    {
        auto setup = [this] (juce::ToggleButton& b, const char* tip)
        {
            b.setTooltip (tip);
            addAndMakeVisible (b);
        };
        setup (onButton, "Listen to the guitar and name the chord in the top bar");
        setup (powerButton, "A root and its fifth with only faint other notes counts as a power chord, and the neck shows "
                            "power chords on the low strings (where they are usually played)");
        onButton.setToggleState (v.isOn(), juce::dontSendNotification);
        powerButton.setToggleState (v.prefersPowerChords(), juce::dontSendNotification);
        onButton.onClick = [this] { if (view != nullptr) view->setOn (onButton.getToggleState()); };
        powerButton.onClick = [this] { if (view != nullptr) view->setPowerChords (powerButton.getToggleState()); };
        setSize (660, 270);
        startTimerHz (15);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 10).removeFromBottom (24);
        onButton.setBounds (r.removeFromLeft (150));
        powerButton.setBounds (r.removeFromLeft (200));
    }

    void paint (juce::Graphics& g) override
    {
        if (view == nullptr) return;
        auto area = getLocalBounds().reduced (14, 10);
        area.removeFromBottom (30);
        const auto tuning = view->tuning();
        const bool fresh = view->isOn() && view->isFresh();

        // the chord and its notes
        auto top = area.removeFromTop (44);
        g.setFont (font (34.0f, true));
        g.setColour (fresh ? Colours::accent : Colours::dim);
        const auto name = view->isOn() ? (view->chordName().isEmpty() ? juce::String ("-") : view->chordName()) : juce::String ("off");
        g.drawText (name, top.removeFromLeft (190), juce::Justification::centredLeft);
        juce::String notes;
        for (int n : view->chordNotes()) notes << pitchName (n) << "  ";
        g.setFont (font (14.0f));
        g.setColour (Colours::text);
        g.drawText (notes.trim(), top.removeFromTop (22), juce::Justification::centredLeft);
        g.setColour (Colours::dim);
        g.setFont (font (12.0f));
        g.drawText ("Tuning: " + view->tuningName() + "  (set in the tuner)", top, juce::Justification::centredLeft);
        area.removeFromTop (8);

        drawNeck (g, area.toFloat(), tuning, chords::placeOnNeck (view->chordNotes(), tuning, view->prefersPowerChords()),
                  fresh ? Colours::accent : Colours::dim);
    }

private:
    juce::Component::SafePointer<ChordView> view;
    juce::ToggleButton onButton { "Show chords" }, powerButton { "Prefer power chords" };
    void timerCallback() override { repaint(); }
};
}

ChordView::ChordView (PedalForgeProcessor& p) : proc (p)
{
    on = skins::settings()->getBoolValue ("showChords", true);
    power = skins::settings()->getBoolValue ("chordPower", false);
    setTooltip ("The chord you play. Click: where it is on the neck, and the chord options");
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

std::vector<int> ChordView::tuning() const { return tunerTuningNotes (proc); }

juce::String ChordView::tuningName() const
{
    const int t = (int) proc.getTunerSetting (kTuningId, 0);
    if (t < 0)
    {
        juce::String s;
        for (int n : tuning()) s << noteName (n).dropLastCharacters (1).trim() << " ";
        return "your own (" + s.trim() + ")";
    }
    return tuner::kTunings[juce::jlimit (0, tuner::kNumTunings - 1, t)].name;
}

void ChordView::setOn (bool v)
{
    on = v;
    skins::settings()->setValue ("showChords", on);
    update();
}

void ChordView::setPowerChords (bool v)
{
    power = v;
    skins::settings()->setValue ("chordPower", power);
    shown = candidate = {};
    shownNotes.clear();
}

ChordView::~ChordView()
{
    stopTimer();
    proc.setChordListening (false);
}

void ChordView::update()
{
    const bool listen = on && isVisible();
    proc.setChordListening (listen);
    if (listen) startTimerHz (10); else stopTimer();
    if (! on) { shown = candidate = {}; }
    repaint();
}

void ChordView::mouseUp (const juce::MouseEvent& e)
{
    if (! getLocalBounds().contains (e.getPosition())) return;
    auto* top = getTopLevelComponent();
    juce::CallOutBox::launchAsynchronously (std::make_unique<ChordPanel> (*this), top->getLocalArea (this, getLocalBounds()), top);
}

void ChordView::timerCallback()
{
    const double rate = proc.tunerRate();
    const int n = (int) rate;   // the newest second
    if (! proc.tunerSamples (samples, n)) return;
    // the tuner's tuning sets the range: nothing below the lowest open string, up to about the 22nd fret
    const auto tun = tuning();
    chords::Detector::Options opt;
    opt.lowNote = *std::min_element (tun.begin(), tun.end()) - 1;
    opt.highNote = *std::max_element (tun.begin(), tun.end()) + 22;
    opt.powerChords = power;
    const auto r = detector.analyse (samples.data(), n, rate, (double) proc.getTunerSetting (kRefId, 440.0), opt);
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (! r.heard || r.name.empty()) return;   // quiet: the last chord stays, dimmed after a while
    lastHeard = now;
    const juce::String name (r.name);
    std::vector<int> notes;
    for (const auto& nt : r.notes) notes.push_back (nt.midi);
    // a name shows once it is read twice in a row, so a strum's first scratch doesn't flash a wrong one
    if (name == candidate) { shown = name; shownNotes = notes; }
    candidate = name;
    candidateNotes = notes;
    repaint();
}

void ChordView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (juce::Colour (0xff0d0e11));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (Colours::outline);
    g.drawRoundedRectangle (r, 5.0f, 1.0f);
    auto t = getLocalBounds().reduced (6, 3);
    g.setColour (Colours::dim);
    g.setFont (font (9.0f, true));
    g.drawText ("CHORD", t.removeFromTop (11), juce::Justification::centredLeft);
    if (! on)
    {
        g.drawText ("off", t, juce::Justification::centred);
        return;
    }
    const bool fresh = juce::Time::getMillisecondCounterHiRes() * 0.001 - lastHeard < 2.5;
    g.setColour (fresh ? Colours::accent : Colours::dim);
    g.setFont (font (19.0f, true));
    g.drawFittedText (shown.isEmpty() ? juce::String ("-") : shown, t, juce::Justification::centred, 1, 0.6f);
}

// =====================================================================  PlayerView

PlayerView::PlayerView (PedalForgeProcessor& p) : proc (p)
{
    setOpaque (true);   // it paints every pixel: nothing under it gets repainted each frame
    handCam = skins::settings()->getBoolValue ("playerHand", false);
    auto setup = [this] (juce::TextButton& b, const char* tip)
    {
        b.setTooltip (tip);
        addAndMakeVisible (b);
    };
    setup (wideButton, "See the whole player");
    setup (handButton, "Close up on the hand on the neck: the chord shapes and the notes of a solo");
    setup (closeButton, "Back to the pedalboard");
    for (auto* b : { &wideButton, &handButton })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (4711);
        b->setColour (juce::TextButton::buttonOnColourId, Colours::accent.darker (0.2f));
    }
    (handCam ? handButton : wideButton).setToggleState (true, juce::dontSendNotification);
    wideButton.onClick = [this] { handCam = handButton.getToggleState(); skins::settings()->setValue ("playerHand", handCam); dirty = true; };
    handButton.onClick = wideButton.onClick;
    closeButton.onClick = [this] { if (onClose) onClose(); };
}

PlayerView::~PlayerView()
{
    stopTimer();
    proc.setPlayerListening (false);
}

void PlayerView::visibilityChanged()
{
    proc.setPlayerListening (isVisible());
    if (isVisible())
    {
        readPos = proc.tunerWritten();   // only what comes from now on
        rate = 0.0;
        dirty = true;
        startTimerHz (60);
    }
    else stopTimer();
}

// a visible sibling above this one that hides all of it (the tuner screen)
bool PlayerView::coveredBySibling() const
{
    auto* parent = getParentComponent();
    if (parent == nullptr) return false;
    const int me = parent->getIndexOfChildComponent (this);
    for (int i = me + 1; i < parent->getNumChildComponents(); ++i)
        if (auto* c = parent->getChildComponent (i); c->isVisible() && c->getBounds().contains (getBounds()))
            return true;
    return false;
}

juce::Rectangle<int> PlayerView::viewArea() const
{
    return getLocalBounds().withTrimmedBottom (juce::jmin (130, getHeight() / 4));
}

void PlayerView::resized()
{
    auto top = getLocalBounds().reduced (12, 10).removeFromTop (28);
    closeButton.setBounds (top.removeFromRight (80));
    top.removeFromRight (16);
    handButton.setBounds (top.removeFromRight (80));
    top.removeFromRight (4);
    wideButton.setBounds (top.removeFromRight (80));
    dirty = true;
}

void PlayerView::heard (const guitar::Heard& h, double t)
{
    using guitar::Heard;
    auto playNote = [&] (int midi)
    {
        if (midi < tuning.open[0] || midi == lastNote) return;
        const auto f = fingering::forNote (midi, base, noteString, tuning);
        base = f.base;
        noteString = f.lowestString();
        lastNote = midi;
        pressed = f;
        pressedT = t;
        player.fret (f, t, true);
        chordName = chords::kNoteNames[midi % 12];
    };
    switch (h.type)
    {
        case Heard::Stroke:
        {
            // strums go down on the beat and up between (a quick one after another alternates)
            const bool down = t - lastStrokeT > 0.32 ? true : ! lastDown;
            lastDown = down;
            lastStrokeT = t;
            const bool chord = ! soloMode && t - lastChordT < 2.5;
            if (chord)
            {
                const float lo = (float) shape.lowestString(), hi = (float) shape.highestString();
                if (down) player.stroke (t, h.vel, lo, hi, true);
                else player.stroke (t, h.vel * 0.85f, hi, std::max (lo, hi - 3.0f), true);
            }
            else
            {
                const float s = (float) noteString;
                player.stroke (t, h.vel, s, down ? s : s - 0.001f, false);
            }
            break;
        }
        case Heard::Note:
            if (soloMode || t - lastChordT > 1.2) playNote (h.midi);
            break;
        case Heard::Chord:
            soloMode = false;
            lastChordT = t;
            lastNote = -1;
            shape = fingering::forChord (h.root, h.pcs, h.midi, tuning, preferPower);
            pressed = shape;
            pressedT = t;
            base = shape.base;
            player.fret (shape, t, false);
            chordName = juce::String (h.name);
            break;
        case Heard::NotChord:
            soloMode = true;
            playNote (h.midi);
            break;
        case Heard::Bend:
            player.bend (h.bend, t);
            if (h.bend > 0.0f)
            {
                // a wide one is a bend, a small one (that comes and goes) vibrato
                technique = h.bend >= 0.7f ? "bend +" + juce::String (h.bend, 1) : juce::String ("vibrato");
                techniqueT = t;
            }
            break;
        case Heard::Legato:
        {
            if (! soloMode && t - lastChordT < 1.2) break;   // inside a chord: not a solo note
            if (h.midi < tuning.open[0] || h.midi == lastNote) break;
            // the same string: up = hammer-on, down = pull-off; steps coming quickly one after another = a slide
            const bool quick = t - lastLegatoT < 0.16 && std::abs (h.midi - lastNote) <= 2;
            technique = quick ? "slide" : h.midi > lastNote ? "hammer-on" : "pull-off";
            techniqueT = t;
            lastLegatoT = t;
            const auto f = fingering::forNoteOnString (h.midi, noteString, base, tuning);
            base = f.base;
            noteString = f.lowestString();
            lastNote = h.midi;
            pressed = f;
            pressedT = t;
            player.fret (f, t, true, true);
            chordName = chords::kNoteNames[h.midi % 12];
            break;
        }
        case Heard::Muted:
            player.palmMute (t);
            technique = "palm mute";
            techniqueT = t;
            break;
    }
}

void PlayerView::timerCallback()
{
    const double t = now();
    if (rate <= 0.0)
    {
        rate = proc.tunerRate();
        ear.prepare (rate);
    }
    {   // the tuner's tuning (and the chord box's power chord option) can change at any time
        const auto notes = tunerTuningNotes (proc);
        tuning = fingering::Tuning::of (notes.data(), (int) notes.size());
        chords::Detector::Options o;
        o.lowNote = *std::min_element (notes.begin(), notes.end()) - 1;
        o.highNote = *std::max_element (notes.begin(), notes.end()) + 22;
        o.powerChords = skins::settings()->getBoolValue ("chordPower", false);
        preferPower = o.powerChords;
        ear.setOptions (o);
    }
    fresh.resize (4096);
    std::vector<guitar::Heard> got;
    for (int n; (n = proc.tunerReadNew (readPos, fresh.data(), (int) fresh.size())) > 0;)
    {
        ear.push (fresh.data(), n, t, got);
        if (n < (int) fresh.size()) break;
    }
    for (const auto& h : got) heard (h, h.t);
    player.setCloseUp (handCam);
    // nothing to see (the window minimised, or the tuner screen over it): keep listening, draw nothing
    if (! isShowing() || coveredBySibling())
    {
        dirty = true;   // a fresh frame when it is seen again
        return;
    }
    if (player.update (t) || dirty)
    {
        dirty = false;
        render();
        repaint();
    }
}

void PlayerView::render()
{
    const float scale = juce::jmin (juce::Component::getApproximateScaleFactorForComponent (this), 2.0f);
    const auto va = viewArea();
    int w = juce::jmax (8, (int) ((float) va.getWidth() * scale)), h = juce::jmax (8, (int) ((float) va.getHeight() * scale));
    // keep a frame under ~1.4 M pixels, so it stays quick on big screens
    const float shrink = juce::jmin (1.0f, std::sqrt (1.4e6f / (float) (w * h)));
    w = (int) ((float) w * shrink); h = (int) ((float) h * shrink);
    perc3d::Camera cam;
    perc3d::Mesh box;
    using perc3d::V3;
    if (handCam)
    {
        const auto& G = player.frame();
        const V3 c = player.handCentre();
        handTarget = len (handTarget) < 1e-6f ? c : handTarget + (c - handTarget) * 0.25f;   // the camera follows softly
        const V3 dir = perc3d::norm (G.f + G.a * 0.3f - G.n * 0.15f);
        cam.target = handTarget;
        cam.dist = 0.45f;
        cam.pitch = std::asin (dir.y);
        cam.yaw = std::atan2 (dir.x, -dir.z);
        for (int sx : { -1, 1 })
            for (int sy : { -1, 1 })
                box.pos.push_back (handTarget + G.n * (0.085f * (float) sx) + G.a * (0.066f * (float) sy));
    }
    else
    {
        cam.target = { 0.1f, 1.15f, 0.1f };
        cam.dist = 4.0f;
        cam.pitch = 0.12f;
        cam.yaw = std::atan2 (0.3f, -1.0f);
        for (V3 p : { V3 { -0.6f, 0.4f, 0 }, V3 { 0.8f, 0.4f, 0 }, V3 { -0.6f, 2.05f, 0 }, V3 { 0.8f, 2.05f, 0 } })   // from the knees up
            box.pos.push_back (p);
    }
    // the mouse: turn (yaw / pitch on top of the view's own), zoom about the middle, pan in screen pixels
    cam.yaw += viewYaw;
    cam.pitch = juce::jlimit (-0.6f, 1.45f, cam.pitch + viewPitch);
    cam.fit (box, (float) w, (float) h, 0.03f);
    const float toPx = (float) w / (float) juce::jmax (1, va.getWidth());
    cam.f *= viewZoom;
    cam.cx = (float) w * 0.5f + (cam.cx - (float) w * 0.5f) * viewZoom + viewPan.x * toPx;
    cam.cy = (float) h * 0.5f + (cam.cy - (float) h * 0.5f) * viewZoom + viewPan.y * toPx;
    perc3d::render (player.mesh(), cam, w, h, 1, pixels, nullptr, nullptr, true);
    // flat colours, no outlines: the same look as PercForge's drum kit. The background is baked into an opaque
    // image, so a frame is one plain image draw (and the board under this view is never repainted)
    if (! frame.isValid() || frame.getWidth() != w || frame.getHeight() != h)
        frame = juce::Image (juce::Image::RGB, w, h, false);
    juce::Image::BitmapData bd (frame, juce::Image::BitmapData::writeOnly);
    const juce::Colour top (0xff2b2e38), bottom (0xff16171c);
    for (int y = 0; y < h; ++y)
    {
        const auto bg = top.interpolatedWith (bottom, (float) y / (float) juce::jmax (1, h - 1));
        const juce::uint32 br = bg.getRed(), bgG = bg.getGreen(), bb = bg.getBlue();
        auto* line = bd.getLinePointer (y);
        const auto* src = pixels.data() + (size_t) y * (size_t) w;
        for (int x = 0; x < w; ++x)
        {
            const auto v = src[x];
            const juce::uint32 a = v >> 24, ia = 255u - a;
            auto* px = reinterpret_cast<juce::PixelRGB*> (line + x * bd.pixelStride);
            px->setARGB (255, (juce::uint8) ((((v >> 16) & 255) * a + br * ia) / 255), (juce::uint8) ((((v >> 8) & 255) * a + bgG * ia) / 255),
                         (juce::uint8) (((v & 255) * a + bb * ia) / 255));
        }
    }
}

// the mouse, like the drum kit: drag = turn, right / middle (or shift) drag = move, wheel = zoom, double-click = reset
void PlayerView::mouseDown (const juce::MouseEvent& e)
{
    dragLast = e.position;
    dragPan = e.mods.isPopupMenu() || e.mods.isMiddleButtonDown() || e.mods.isShiftDown();
}

void PlayerView::mouseDrag (const juce::MouseEvent& e)
{
    const auto d = e.position - dragLast;
    dragLast = e.position;
    if (dragPan) viewPan += d;
    else
    {
        viewYaw -= d.x * 0.008f;
        viewPitch = juce::jlimit (-1.0f, 1.2f, viewPitch + d.y * 0.006f);
    }
    dirty = true;
}

void PlayerView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wd)
{
    const float old = viewZoom;
    viewZoom = juce::jlimit (0.5f, 6.0f, viewZoom * std::exp (wd.deltaY * 0.6f));
    // keep the point under the mouse where it is
    const auto c = getLocalBounds().toFloat().getCentre() + viewPan;
    viewPan += (e.position - c) * (1.0f - viewZoom / old);
    dirty = true;
}

void PlayerView::mouseDoubleClick (const juce::MouseEvent&)
{
    viewYaw = viewPitch = 0.0f;
    viewZoom = 1.0f;
    viewPan = {};
    dirty = true;
}

void PlayerView::paint (juce::Graphics& g)
{
    const auto va = viewArea();
    if (frame.isValid())
    {
        g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
        g.drawImage (frame, va.toFloat(), juce::RectanglePlacement::stretchToFit);
    }
    else
    {
        g.setColour (juce::Colour (0xff1f2129));
        g.fillRect (va);
    }
    fps.tick (now());
    g.setFont (font (11.0f, true));
    g.setColour (juce::Colours::white.withAlpha (0.55f));
    if (const float f = fps.fps (now()); f >= 0.5f)   // nothing while it isn't moving
        g.drawText (juce::String (juce::roundToInt (f)) + " fps", va.reduced (10, 6).removeFromBottom (16).removeFromRight (64),
                    juce::Justification::bottomRight);
    // underneath: what is pressed, on a fretboard in the tuner's tuning (bright just after each stroke)
    {
        auto strip = getLocalBounds().withTop (va.getBottom());
        g.setColour (juce::Colour (0xff111216));
        g.fillRect (strip);
        std::vector<int> open (tuning.open, tuning.open + 6), frets (pressed.fret, pressed.fret + 6);
        const float lit = juce::jlimit (0.0f, 1.0f, 1.0f - (float) (now() - juce::jmax (pressedT, lastStrokeT)) / 1.5f);
        drawNeck (g, strip.reduced (14, 8).toFloat(), open, frets, Colours::dim.interpolatedWith (Colours::accent, 0.35f + 0.65f * lit), 15);
    }
    // what he plays: the chord (or note) and its shape on a chord box
    auto info = getLocalBounds().reduced (18, 12).removeFromLeft (150).removeFromTop (190);
    g.setColour (Colours::accent);
    g.setFont (font (30.0f, true));
    g.drawText (chordName.isEmpty() ? juce::String ("Play!") : chordName, info.removeFromTop (40), juce::Justification::centredLeft);
    // the technique heard last (bend, vibrato, hammer-on, ...), fading out over two seconds
    const float techAlpha = juce::jlimit (0.0f, 1.0f, 1.0f - (float) (now() - techniqueT - 0.5) / 1.5f);
    if (technique.isNotEmpty() && techAlpha > 0.0f)
    {
        g.setColour (Colours::accent.withAlpha (0.85f * techAlpha));
        g.setFont (font (15.0f, true));
        g.drawText (technique, info.removeFromTop (20), juce::Justification::centredLeft);
    }
    if (chordName.isEmpty()) return;
    const auto& f = shape;
    if (soloMode) return;
    int lo = 99, hi = 0;
    for (int s = 0; s < 6; ++s) if (f.fret[s] > 0) { lo = juce::jmin (lo, f.fret[s]); hi = juce::jmax (hi, f.fret[s]); }
    const int first = hi <= 4 ? 1 : lo;
    auto boxArea = info.withTrimmedTop (18).withWidth (110).withHeight (120).toFloat();
    const float dx = boxArea.getWidth() / 5.0f, dy = boxArea.getHeight() / 4.0f;
    g.setColour (juce::Colours::white.withAlpha (0.7f));
    for (int s = 0; s < 6; ++s) g.drawLine (boxArea.getX() + dx * (float) s, boxArea.getY(), boxArea.getX() + dx * (float) s, boxArea.getBottom(), 1.0f);
    for (int k = 0; k <= 4; ++k)
        g.drawLine (boxArea.getX(), boxArea.getY() + dy * (float) k, boxArea.getRight(), boxArea.getY() + dy * (float) k, k == 0 && first == 1 ? 4.0f : 1.0f);
    g.setFont (font (11.0f, true));
    if (first > 1) g.drawText (juce::String (first), juce::Rectangle<float> (boxArea.getRight() + 4.0f, boxArea.getY(), 24.0f, dy).toNearestInt(), juce::Justification::centredLeft);
    for (int s = 0; s < 6; ++s)
    {
        const float x = boxArea.getX() + dx * (float) s;
        if (f.fret[s] < 0) g.drawText ("x", juce::Rectangle<float> (x - 6.0f, boxArea.getY() - 16.0f, 12.0f, 12.0f).toNearestInt(), juce::Justification::centred);
        else if (f.fret[s] == 0) g.drawEllipse (x - 4.0f, boxArea.getY() - 13.0f, 8.0f, 8.0f, 1.5f);
        else
        {
            const float y = boxArea.getY() + dy * ((float) (f.fret[s] - first) + 0.5f);
            g.setColour (Colours::accent);
            g.fillEllipse (x - 8.0f, y - 8.0f, 16.0f, 16.0f);
            g.setColour (juce::Colours::black);
            g.drawText (juce::String (f.finger[s]), juce::Rectangle<float> (x - 8.0f, y - 8.0f, 16.0f, 16.0f).toNearestInt(), juce::Justification::centred);
            g.setColour (juce::Colours::white.withAlpha (0.7f));
        }
    }
}

// =====================================================================  TunerView


TunerView::TunerView (PedalForgeProcessor& p) : proc (p)
{
    for (int i = 0; i < tuner::kNumTunings; ++i) tuningBox.addItem (tuner::kTunings[i].name, i + 1);
    tuningBox.addSeparator();
    tuningBox.addItem ("Custom (click a string's note to change it)", 100);
    tuningBox.onChange = [this]
    {
        const int id = tuningBox.getSelectedId();
        proc.setTunerSetting (kTuningId, id == 100 ? -1 : id - 1);
        if (id == 100 && proc.getTunerSetting (kCustomId, {}).toString().isEmpty())
        {
            juce::StringArray s;   // start the custom tuning from the one shown before
            for (int n : currentNotes()) s.add (juce::String (n));
            proc.setTunerSetting (kCustomId, s.joinIntoString (","));
        }
        shown = {}; repaint();
    };
    modeBox.addItem ("Auto: strum, or play one string", 1);
    modeBox.addItem ("Strum: all strings", 2);
    modeBox.addItem ("Single string (chromatic)", 3);
    modeBox.onChange = [this] { proc.setTunerSetting (kModeId, modeBox.getSelectedId() - 1); shown = {}; repaint(); };
    refSlider.setRange (430.0, 450.0, 0.5);
    refSlider.setTextValueSuffix (" Hz");
    refSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 66, 20);
    refSlider.setDoubleClickReturnValue (true, 440.0);
    refSlider.onValueChange = [this] { proc.setTunerSetting (kRefId, refSlider.getValue()); };
    refLabel.setText ("A4 =", juce::dontSendNotification);
    refLabel.setJustificationType (juce::Justification::centredRight);
    muteButton.setTooltip ("Silence the output while the tuner is on (like a Polytune)");
    muteButton.onClick = [this] { proc.setTunerSetting (kMuteId, muteButton.getToggleState()); };
    closeButton.onClick = [this] { proc.setTunerOn (false); if (onClose) onClose(); };
    for (juce::Component* c : { (juce::Component*) &tuningBox, (juce::Component*) &modeBox, (juce::Component*) &refSlider,
                                (juce::Component*) &refLabel, (juce::Component*) &muteButton, (juce::Component*) &closeButton })
        addAndMakeVisible (c);
    refreshTuning();
}

TunerView::~TunerView()
{
    stopTimer();
    proc.setTunerListening (false);
}

void TunerView::refreshTuning()
{
    const int t = (int) proc.getTunerSetting (kTuningId, 0);
    tuningBox.setSelectedId (t < 0 ? 100 : juce::jlimit (0, tuner::kNumTunings - 1, t) + 1, juce::dontSendNotification);
    modeBox.setSelectedId ((int) proc.getTunerSetting (kModeId, 0) + 1, juce::dontSendNotification);
    refSlider.setValue ((double) proc.getTunerSetting (kRefId, 440.0), juce::dontSendNotification);
    muteButton.setToggleState ((bool) proc.getTunerSetting (kMuteId, true), juce::dontSendNotification);
}

std::vector<int> TunerView::currentNotes() const { return tunerTuningNotes (proc); }

void TunerView::visibilityChanged()
{
    proc.setTunerListening (isVisible());
    if (isVisible()) { refreshTuning(); shown = {}; startTimerHz (15); }
    else stopTimer();
}

void TunerView::timerCallback()
{
    const double rate = proc.tunerRate();
    const int n = tuner::Analyzer::strumLength (rate);
    if (! proc.tunerSamples (samples, n)) return;
    const auto notes = currentNotes();
    const double a4 = (double) proc.getTunerSetting (kRefId, 440.0);
    const auto mode = (tuner::Mode) juce::jlimit (0, 2, (int) proc.getTunerSetting (kModeId, 0));
    reading = analyzer.analyse (samples.data(), n, rate, notes.data(), (int) notes.size(), a4, mode);
    {
        const auto c = chordDetector.analyse (samples.data(), n, rate, a4);
        chordName = c.chord ? juce::String (c.name) : juce::String();
    }
    bool any = reading.noteHeard;
    for (int s = 0; s < reading.numStrings; ++s) any |= reading.strings[s].heard;
    if (any) { shown = reading; holdTicks = 22; }           // keep the last reading ~1.5 s after the strings fade
    else if (holdTicks > 0 && --holdTicks == 0) shown = {};
    repaint();
}

void TunerView::resized()
{
    auto r = getLocalBounds().reduced (18, 14);
    auto top = r.removeFromTop (30);
    closeButton.setBounds (top.removeFromRight (80));
    top.removeFromRight (12);
    muteButton.setBounds (top.removeFromRight (160));
    top.removeFromRight (8);
    refSlider.setBounds (top.removeFromRight (190));
    refLabel.setBounds (top.removeFromRight (44));
    top.removeFromLeft (90);   // the title
    tuningBox.setBounds (top.removeFromLeft (juce::jmin (260, top.getWidth() / 2)));
    top.removeFromLeft (8);
    modeBox.setBounds (top.removeFromLeft (juce::jmin (240, top.getWidth())));
}

void TunerView::mouseDown (const juce::MouseEvent& e)
{
    // custom tuning: click a string to pick its note, add or remove strings
    if ((int) proc.getTunerSetting (kTuningId, 0) >= 0) return;
    for (size_t s = 0; s < stringAreas.size(); ++s)
        if (stringAreas[s].contains (e.getPosition()))
        {
            juce::PopupMenu m, notes;
            auto cur = currentNotes();
            for (int n = 23; n <= 76; ++n) notes.addItem (n, noteName (n), true, n == cur[s]);
            m.addSubMenu ("Note", notes);
            m.addItem (1000, "Add a string above this one", cur.size() < 8);
            m.addItem (1001, "Remove this string", cur.size() > 1);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, s] (int id)
            {
                auto notesNow = currentNotes();
                if (id >= 23 && id <= 76) notesNow[s] = id;
                else if (id == 1000) notesNow.insert (notesNow.begin() + (long) s + 1, juce::jmin (84, notesNow[s] + 5));
                else if (id == 1001) notesNow.erase (notesNow.begin() + (long) s);
                else return;
                juce::StringArray out;
                for (int n : notesNow) out.add (juce::String (n));
                proc.setTunerSetting (kCustomId, out.joinIntoString (","));
                shown = {};
                repaint();
            });
            return;
        }
}

void TunerView::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff111216));
    g.setColour (Colours::outline);
    g.drawRect (getLocalBounds(), 1);
    g.setColour (Colours::text);
    g.setFont (font (20.0f, true));
    g.drawText ("TUNER", 18, 14, 90, 30, juce::Justification::centredLeft);

    const auto notes = currentNotes();
    const int count = (int) notes.size();
    auto area = getLocalBounds().reduced (24, 16).withTrimmedTop (44);
    const bool custom = (int) proc.getTunerSetting (kTuningId, 0) < 0;
    auto colourFor = [] (float c) { const float a = std::abs (c); return a < 2.0f ? Colours::good : a < 10.0f ? Colours::accent : Colours::led; };

    // single-note reading (one string played, or single mode)
    auto big = area.removeFromTop (juce::jmax (120, area.getHeight() / 3));
    if (shown.single || (int) proc.getTunerSetting (kModeId, 0) == tuner::kSingle)
    {
        if (shown.noteHeard)
        {
            const bool onString = shown.string >= 0;
            const float c = onString ? shown.stringCents : shown.noteCents;
            const int target = onString ? notes[(size_t) shown.string] : shown.note;
            g.setColour (colourFor (c));
            g.setFont (font (54.0f, true));
            g.drawText (noteName (target), big.removeFromTop (64), juce::Justification::centred);
            // the scale: -50..+50 cents
            auto sc = big.removeFromTop (34).reduced (big.getWidth() / 6, 6).toFloat();
            g.setColour (Colours::outline);
            g.fillRoundedRectangle (sc, 4.0f);
            g.setColour (Colours::good.withAlpha (0.35f));
            g.fillRect (sc.getCentreX() - sc.getWidth() * 0.02f, sc.getY(), sc.getWidth() * 0.04f, sc.getHeight());
            const float x = sc.getCentreX() + juce::jlimit (-50.0f, 50.0f, c) / 50.0f * sc.getWidth() * 0.5f;
            g.setColour (colourFor (c));
            g.fillRoundedRectangle (x - 3.0f, sc.getY() - 4.0f, 6.0f, sc.getHeight() + 8.0f, 3.0f);
            g.setColour (Colours::text);
            g.setFont (font (15.0f));
            juce::String t = (c >= 0 ? "+" : "") + juce::String (c, 1) + " cents   (" + juce::String (shown.hz, 2) + " Hz)";
            if (! onString) t << "   not a string of this tuning";
            g.drawText (t, big.removeFromTop (24), juce::Justification::centred);
        }
        else
        {
            g.setColour (Colours::dim);
            g.setFont (font (16.0f));
            g.drawText ("Play a single string", big, juce::Justification::centred);
        }
    }
    else
    {
        g.setColour (Colours::dim);
        g.setFont (font (16.0f));
        bool any = false;
        for (int s = 0; s < shown.numStrings; ++s) any |= shown.strings[s].heard;
        g.drawText (any ? "Strum all strings: each bar shows how far that string is off (green = in tune)"
                        : "Strum all strings, or play one string", big, juce::Justification::centred);
        if (any && chordName.isNotEmpty())
        {
            g.setColour (Colours::text);
            g.setFont (font (22.0f, true));
            g.drawText ("Chord: " + chordName, big.withTrimmedTop (big.getHeight() / 2 + 14), juce::Justification::centredTop);
        }
    }

    // one bar per string (lowest string on the left), like a Polytune
    stringAreas.clear();
    const int colW = juce::jmin (90, area.getWidth() / juce::jmax (1, count));
    auto row = area.withSizeKeepingCentre (colW * count, area.getHeight());
    for (int s = 0; s < count; ++s)
    {
        auto col = row.removeFromLeft (colW).reduced (8, 0);
        stringAreas.push_back (col);
        auto label = col.removeFromBottom (30);
        auto centsText = col.removeFromTop (22);
        const auto bar = col.reduced (juce::jmax (4, col.getWidth() / 2 - 14), 4).toFloat();
        g.setColour (Colours::board);
        g.fillRoundedRectangle (bar, 6.0f);
        g.setColour (Colours::outline.brighter (0.2f));
        g.drawHorizontalLine ((int) bar.getCentreY(), bar.getX() - 4.0f, bar.getRight() + 4.0f);

        const bool fromSingle = shown.single && shown.noteHeard;
        bool heard = false; float c = 0; bool farLow = false, farHigh = false;
        if (fromSingle) { heard = shown.string == s; c = shown.stringCents; }
        else if (s < shown.numStrings)
        {
            const auto& st = shown.strings[s];
            heard = st.heard; c = st.cents; farLow = st.farLow; farHigh = st.farHigh;
        }
        if (heard)
        {
            if (farLow || farHigh) c = farHigh ? 60.0f : -60.0f;
            const float y = bar.getCentreY() - juce::jlimit (-50.0f, 50.0f, c) / 50.0f * (bar.getHeight() * 0.5f - 6.0f);
            g.setColour (colourFor (c));
            g.fillRoundedRectangle (bar.getX() + 2.0f, y - 5.0f, bar.getWidth() - 4.0f, 10.0f, 4.0f);
            g.setFont (font (13.0f, true));
            g.drawText (farLow ? "LOW" : farHigh ? "HIGH" : (c >= 0 ? "+" : "") + juce::String ((int) std::lround (c)),
                        centsText, juce::Justification::centred);
        }
        g.setColour (heard ? Colours::text : Colours::dim);
        g.setFont (font (16.0f, true));
        g.drawText (noteName (notes[(size_t) s]), label, juce::Justification::centred);
        if (custom)
        {
            g.setColour (Colours::accent.withAlpha (0.6f));
            g.drawRoundedRectangle (label.toFloat().reduced (2.0f), 4.0f, 1.0f);
        }
    }
}

// =====================================================================  Editor

PedalForgeEditor::PedalForgeEditor (PedalForgeProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    lnf.setColour (juce::Slider::rotarySliderFillColourId, Colours::accent);
    lnf.setColour (juce::Slider::rotarySliderOutlineColourId, Colours::outline);
    lnf.setColour (juce::Slider::thumbColourId, Colours::text);
    lnf.setColour (juce::Slider::trackColourId, Colours::accent);
    lnf.setColour (juce::Slider::backgroundColourId, Colours::outline);
    lnf.setColour (juce::Slider::textBoxTextColourId, Colours::text);
    lnf.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    lnf.setColour (juce::Label::textColourId, Colours::dim);
    lnf.setColour (juce::TextButton::buttonColourId, Colours::panel);
    lnf.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
    lnf.setColour (juce::TextButton::textColourOffId, Colours::text);
    lnf.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    lnf.setColour (juce::ToggleButton::textColourId, Colours::text);
    lnf.setColour (juce::ToggleButton::tickColourId, Colours::accent);
    lnf.setColour (juce::ComboBox::backgroundColourId, Colours::panel);
    lnf.setColour (juce::ComboBox::outlineColourId, Colours::outline);
    lnf.setColour (juce::ComboBox::textColourId, Colours::text);
    lnf.setColour (juce::ComboBox::arrowColourId, Colours::accent);
    lnf.setColour (juce::PopupMenu::backgroundColourId, Colours::panel);
    lnf.setColour (juce::PopupMenu::textColourId, Colours::text);
    lnf.setColour (juce::PopupMenu::highlightedBackgroundColourId, Colours::accent.withAlpha (0.35f));
    lnf.setColour (juce::ScrollBar::thumbColourId, Colours::dim.withAlpha (0.6f));
    setLookAndFeel (&lnf);

    viewport.setViewedComponent (&boardView, false);
    viewport.setScrollBarsShown (true, true, true, true);
    addAndMakeVisible (viewport);
    addAndMakeVisible (library);
    addChildComponent (playerView);   // under the tuner screen
    addChildComponent (tunerView);
    addAndMakeVisible (chordView);
    playerButton.setClickingTogglesState (true);
    playerButton.setTooltip ("A guitarist who plays along with you: your strums, your chord shapes, your solos");
    playerButton.setColour (juce::TextButton::buttonOnColourId, Colours::accent.darker (0.2f));
    playerButton.onClick = [this]
    {
        playerView.setVisible (playerButton.getToggleState());
        skins::settings()->setValue ("playerShown", playerButton.getToggleState());
    };
    playerView.onClose = [this] { playerButton.setToggleState (false, juce::sendNotification); };
    addAndMakeVisible (playerButton);
    playerButton.setToggleState (skins::settings()->getBoolValue ("playerShown", false), juce::sendNotification);
    addAndMakeVisible (snapshotBar);

    // presets
    for (int i = 0; i < pedal::kNumPresets; ++i)
        presetBox.addItem (pedal::kPresets[i].name, i + 1);
    presetBox.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox.setTooltip ("A preset puts its own pedals on the board. Your FX Loop pedals (and the plugins in them) stay.");
    presetBox.onChange = [this]
    {
        const int id = presetBox.getSelectedId();
        if (id > 0 && id - 1 != proc.getCurrentProgram())
        {
            proc.setCurrentProgram (id - 1);
            presetHint.setText ("Put this instance: " + juce::String (pedal::kPresets[id - 1].hint), juce::dontSendNotification);
        }
    };
    auto stepPreset = [this] (int d)
    {
        const int n = pedal::kNumPresets;
        const int next = (proc.getCurrentProgram() + d + n) % n;
        proc.setCurrentProgram (next);
        presetBox.setSelectedId (next + 1, juce::dontSendNotification);
        presetHint.setText ("Put this instance: " + juce::String (pedal::kPresets[next].hint), juce::dontSendNotification);
    };
    presetPrev.onClick = [stepPreset] { stepPreset (-1); };
    presetNext.onClick = [stepPreset] { stepPreset (1); };
    presetHint.setFont (font (12.0f));
    presetHint.setColour (juce::Label::textColourId, Colours::accent);
    for (juce::Component* c : { (juce::Component*) &presetBox, (juce::Component*) &presetPrev,
                                (juce::Component*) &presetNext, (juce::Component*) &presetHint })
        addAndMakeVisible (c);

    // tuner
    tunerButton.setClickingTogglesState (true);
    tunerButton.setTooltip ("Strum tuner: strum all strings and see which ones are off (mutes the output). "
                            "It's also a parameter, so you can put it on a footswitch with MIDI learn.");
    tunerAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "tuner", tunerButton);
    addAndMakeVisible (tunerButton);

    // skins: pictures printed on the pedals (folders of PNG/JPG files)
    skinButton.setTooltip ("Pedal skins: your own pictures printed on the pedals");
    skinButton.onClick = [this] { skinMenu(); };
    addAndMakeVisible (skinButton);

    showCpu = zoom.settings().getBoolValue ("showCpu", false);
    cpuButton.setClickingTogglesState (true);
    cpuButton.setToggleState (showCpu, juce::dontSendNotification);
    cpuButton.setTooltip ("Show on each pedal how much of the computer it uses (an FX Loop: with its plugin). "
                          "Orange from 5 %, red from 15 % of one processor core.");
    cpuButton.onClick = [this]
    {
        showCpu = cpuButton.getToggleState();
        zoom.settings().setValue ("showCpu", showCpu);
        zoom.settings().saveIfNeeded();
        for (auto& [s, t] : tiles) t->repaint();
    };
    addAndMakeVisible (cpuButton);
    currentSkin.load (skins::settings()->getValue ("skin", skins::builtIn));   // first run: the built-in skin

    // global in / out / trails
    for (auto* s : { &inGain, &outGain })
    {
        s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 14);
        addAndMakeVisible (s);
    }
    inLabel.setText ("Input", juce::dontSendNotification);
    outLabel.setText ("Output", juce::dontSendNotification);
    widthLabel.setText ("Width", juce::dontSendNotification);
    balanceLabel.setText ("Balance", juce::dontSendNotification);
    for (auto* l : { &inLabel, &outLabel, &widthLabel, &balanceLabel })
    {
        l->setJustificationType (juce::Justification::centred);
        l->setFont (font (11.0f));
        addAndMakeVisible (l);
    }
    inAtt  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "inGain", inGain);
    outAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "outGain", outGain);
    widthK.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 14);
    balanceK.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 14);
    widthK.setTooltip ("Stereo width of the whole output: 0 = mono, 1 = as is, 2 = extra wide");
    addAndMakeVisible (widthK); addAndMakeVisible (balanceK);
    widthAtt   = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "width", widthK);
    balanceAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "balance", balanceK);
    trails.setTooltip ("Delay and reverb tails keep ringing after you switch them off");
    addAndMakeVisible (trails);
    trailsAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "trails", trails);

    // selected-pedal panel
    learnButton.onClick = [this]
    {
        if (proc.isLearning()) proc.stopLearn();
        else { proc.startLearn (selSlot); learnMessage = {}; }
    };
    loopPicker.setTextWhenNothingSelected ("Choose amp / plugin...");
    loopPicker.onChange = [this] { loopPicked(); };
    loopOpen.onClick = [this] { proc.showLoopWindow (selSlot); };
    loopOpen.setTooltip ("Open the loaded plugin's own window");
    loopStatus.setFont (font (13.0f));
    loopStatus.setColour (juce::Label::textColourId, Colours::accent);
    loopPresetBox.setTextWhenNothingSelected ("Amp preset...");
    loopPresetBox.setTextWhenNoChoicesAvailable ("Load a plugin first");
    loopPresetBox.setTooltip ("Presets for the plugin in the loop: its own programs, and snapshots you save here "
                              "(the whole plugin state: model, IR and knobs)");
    loopPresetBox.onChange = [this] { loopPresetPicked(); };
    for (juce::Component* c : { (juce::Component*) &loopPicker, (juce::Component*) &loopOpen, (juce::Component*) &loopStatus,
                                (juce::Component*) &loopPresetBox, (juce::Component*) &learnButton, (juce::Component*) &harmStatus })
        addChildComponent (c);
    harmStatus.setFont (font (13.0f));
    harmStatus.setColour (juce::Label::textColourId, Colours::accent);

    pedalTitle.setFont (font (20.0f, true));
    pedalTitle.setColour (juce::Label::textColourId, Colours::text);
    pedalHint.setFont (font (12.0f));
    auto step = [this] (int d)
    {
        if (selSlot < 0 && selSplit < 0) return;
        const auto c = proc.getBoard();
        board::ChainPath path; int idx = -1;
        if (! board::locate (c, selSlot, selSlot >= 0 ? -1 : selSplit, path, idx)) return;
        const int n = (int) board::chainAt (c, path)->size();
        if (idx + d < 0 || idx + d >= n) return;
        proc.moveNode (path, idx, path, d < 0 ? idx - 1 : idx + 2);
    };
    moveLeft.onClick  = [step] { step (-1); };
    moveRight.onClick = [step] { step (1); };
    moveLeft.setTooltip ("Move it one step earlier in its chain");
    moveRight.setTooltip ("Move it one step later in its chain");
    duplicateButton.setTooltip ("Add a copy of this pedal right after it, with the same settings");
    duplicateButton.onClick = [this] { if (selSlot >= 0) { const int s = proc.duplicatePedal (selSlot); if (s >= 0) selectSlot (s); } };
    removeButton.onClick = [this]
    {
        if (selSlot >= 0) { proc.removePedal (selSlot); selectNothing(); }
        else if (selSplit >= 0) { proc.removeSplit (selSplit); selectNothing(); }
    };
    for (juce::Component* c : { (juce::Component*) &pedalTitle, (juce::Component*) &pedalHint, (juce::Component*) &moveLeft,
                                (juce::Component*) &moveRight, (juce::Component*) &duplicateButton, (juce::Component*) &removeButton })
        addAndMakeVisible (c);

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (1150, 700, 2400, 1500);
    setSize (1400, 820);
    rebuildBoard();
    const auto slots = board::slotsIn (proc.getBoard());
    if (! slots.empty()) selectSlot (slots.back()); else selectNothing();
    addAndMakeVisible (zoom.button);
    zoom.start();
    startTimerHz (20);
}

PedalForgeEditor::~PedalForgeEditor()
{
    stopTimer();
    sliderAtt.clear(); comboAtt.clear(); buttonAtt.clear();
    inAtt.reset(); outAtt.reset(); trailsAtt.reset(); widthAtt.reset(); balanceAtt.reset(); tunerAtt.reset();
    tiles.clear(); splitBlocks.clear();
    setLookAndFeel (nullptr);
}

// ---------------------------------------------------------------- the board

void PedalForgeEditor::rebuildBoard()
{
    shownVersion = proc.boardVersion();
    const auto c = proc.getBoard();
    const auto slots = board::slotsIn (c);
    const auto splits = board::splitsIn (c);
    auto has = [] (const std::vector<int>& v, int x) { return std::find (v.begin(), v.end(), x) != v.end(); };

    bool selectionGone = false;
    for (auto it = tiles.begin(); it != tiles.end();)
        if (! has (slots, it->first) || proc.slotType (it->first) != it->second->type)
        {
            selectionGone |= it->first == selSlot;
            it = tiles.erase (it);
        }
        else ++it;
    for (int s : slots)
        if (tiles.count (s) == 0 && proc.slotType (s) >= 0)
        {
            auto t = std::make_unique<PedalTile> (*this, proc, s, proc.slotType (s));
            boardView.addAndMakeVisible (*t);
            tiles[s] = std::move (t);
        }
    for (auto it = splitBlocks.begin(); it != splitBlocks.end();)
        if (! has (splits, it->first)) { selectionGone |= it->first == selSplit; it = splitBlocks.erase (it); }
        else ++it;
    for (int j : splits)
        if (splitBlocks.count (j) == 0)
        {
            auto a = std::make_unique<SplitBlock> (*this, proc, j, false);
            auto b = std::make_unique<SplitBlock> (*this, proc, j, true);
            boardView.addAndMakeVisible (*a); boardView.addAndMakeVisible (*b);
            splitBlocks[j] = { std::move (a), std::move (b) };
        }
    if (selSlot >= 0 && ! has (slots, selSlot)) selectionGone = true;
    if (selSplit >= 0 && ! has (splits, selSplit)) selectionGone = true;
    layoutBoard();
    if (selectionGone) selectNothing();
    else if (selSlot >= 0) selectSlot (selSlot);   // the tile may be new (refresh its highlight and the panel)
}

void PedalForgeEditor::layoutBoard()
{
    const float vw = (float) viewport.getWidth(), vh = (float) viewport.getHeight() - 2.0f;
    for (int s = 0; s < pedal::kMaxSlots; ++s)
        layout.slotWidth[(size_t) s] = proc.slotType (s) >= 0 ? face::widthUnits (proc.slotType (s)) : 1.0f;
    layout.compute (proc.getBoard(), vw, vh, dragSlot, dragSplit);
    boardView.setSize ((int) layout.width, (int) layout.height);
    for (auto& [s, t] : tiles)
    {
        if (s == dragSlot) continue;
        t->setVisible (layout.visible[(size_t) s]);
        const auto& r = layout.tile[(size_t) s];
        t->setBounds (juce::Rectangle<float> (r.x, r.y, r.w, r.h).toNearestInt());
    }
    for (auto& [j, blocks] : splitBlocks)
    {
        const board::SplitGeom* g = nullptr;
        for (const auto& sg : layout.splits) if (sg.id == j) g = &sg;
        for (auto* b : { blocks.first.get(), blocks.second.get() })
        {
            b->setVisible (g != nullptr);
            if (g == nullptr) continue;
            const auto& r = b->isMerge ? g->merge : g->split;
            b->setBounds (juce::Rectangle<float> (r.x, r.y, r.w, r.h).toNearestInt());
            b->yA = g->yA - (float) b->getY();
            b->yB = g->yB - (float) b->getY();
            b->repaint();
        }
    }
    boardView.repaint();
}

void PedalForgeEditor::setDragPosition (juce::Point<int> screenPos)
{
    const auto vp = viewport.getLocalPoint (nullptr, screenPos);
    viewport.autoScroll (vp.x, vp.y, 40, 14);
    dragPos = boardView.getLocalPoint (nullptr, screenPos);
    drop = viewport.getLocalBounds().contains (vp) ? layout.dropAt ((float) dragPos.x, (float) dragPos.y) : board::Drop {};
}

void PedalForgeEditor::dragNode (int slot, int split, juce::Point<int> screenPos)
{
    if (dragSlot != slot || dragSplit != split)
    {
        dragSlot = slot; dragSplit = split;
        layoutBoard();                      // the others close the gap
        if (slot >= 0 && tiles.count (slot)) tiles[slot]->toFront (false);
    }
    setDragPosition (screenPos);
    if (slot >= 0 && tiles.count (slot))
    {
        auto& t = *tiles[slot];
        t.setBounds (t.getBounds().withCentre (dragPos));
    }
    boardView.repaint();
}

void PedalForgeEditor::dropNode()
{
    if (drop.valid())
    {
        auto c = proc.getBoard();
        const int newSplit = board::freeSplit (c);
        board::ChainPath p; int idx = -1; board::Node n;
        if (board::locate (c, dragSlot, dragSplit, p, idx) && board::takeNode (c, p, idx, n))
        {
            bool ok = true;
            if (drop.newSplit)
            {
                if (newSplit >= 0) { board::Node sp; sp.split = newSplit; sp.b.push_back (n); ok = board::insertNode (c, {}, drop.index, sp); }
                else ok = false;
            }
            else ok = board::insertNode (c, drop.path, drop.index, n);
            if (ok) proc.setChain (c);
        }
    }
    dragSlot = dragSplit = -1;
    drop = {};
    layoutBoard();
}

void PedalForgeEditor::dragNew (int kind, juce::Point<int> screenPos)
{
    dragKind = kind;
    setDragPosition (screenPos);
    boardView.repaint();
    repaint();
}

void PedalForgeEditor::dropNew (int kind)
{
    const auto d = drop;
    dragKind = kNoKind;
    drop = {};
    if (d.valid())
    {
        if (kind == LibraryPanel::kSplitItem)
        {
            const int j = proc.addSplit (d.newSplit ? board::ChainPath {} : d.path, d.index);
            if (j >= 0) selectSplit (j);
        }
        else
        {
            const int s = proc.addPedal (kind, d.newSplit ? board::ChainPath {} : d.path, d.index);
            if (s >= 0 && d.newSplit) proc.wrapInSplit (s, 1);
            if (s >= 0) selectSlot (s);
        }
    }
    boardView.repaint();
    repaint();
}

void PedalForgeEditor::addFromLibrary (int kind)
{
    auto c = proc.getBoard();
    board::ChainPath path; int idx = (int) c.size();
    int i = -1;
    if ((selSlot >= 0 || selSplit >= 0) && board::locate (c, selSlot, selSlot >= 0 ? -1 : selSplit, path, i)) idx = i + 1;
    if (kind == LibraryPanel::kSplitItem)
    {
        const int j = proc.addSplit (path, idx);
        if (j >= 0) selectSplit (j);
        else pedalHint.setText ("No room for another split (8 at most, 3 inside each other)", juce::dontSendNotification);
        return;
    }
    const int s = proc.addPedal (kind, path, idx);
    if (s >= 0) selectSlot (s);
    else pedalHint.setText ("The board is full (24 pedals): remove one first", juce::dontSendNotification);
}

void PedalForgeEditor::pedalMenu (int slot)
{
    juce::PopupMenu m;
    m.addItem (1, "Duplicate (same settings)");
    m.addItem (2, "Remove");
    m.addSeparator();
    m.addItem (3, "Run it on a parallel path A (new split)");
    m.addItem (4, "Run it on a parallel path B (new split)");
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, slot] (int id)
    {
        if (id == 1) { const int s = proc.duplicatePedal (slot); if (s >= 0) selectSlot (s); }
        if (id == 2) { proc.removePedal (slot); selectNothing(); }
        if (id == 3 || id == 4) proc.wrapInSplit (slot, id - 3);
    });
}

void PedalForgeEditor::splitMenu (int split)
{
    juce::PopupMenu m;
    m.addItem (1, "Remove the split (its pedals stay, in a row)");
    m.addItem (2, "Remove the split and its pedals");
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, split] (int id)
    {
        if (id == 1) proc.removeSplit (split);
        if (id == 2)
        {
            const auto c = proc.getBoard();
            board::ChainPath p; int idx = -1;
            if (board::locate (c, -1, split, p, idx))
            {
                const auto& n = (*board::chainAt (c, p))[(size_t) idx];
                std::vector<int> inside, js;
                board::collect (n.a, inside, js); board::collect (n.b, inside, js);
                for (int s : inside) proc.removePedal (s);
            }
            proc.removeSplit (split);
        }
        selectNothing();
    });
}

bool PedalForgeEditor::keyPressed (const juce::KeyPress& k)
{
    const auto ch = k.getTextCharacter();
    if (ch >= '1' && ch < '1' + snap::kCount && ! k.getModifiers().isAnyModifierKeyDown())
    {
        proc.selectSnapshot ((int) (ch - '1'));
        snapshotBar.repaint();
        return true;
    }
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey)
    {
        removeButton.triggerClick();
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- selection and the panel

void PedalForgeEditor::setSkin (const juce::String& name)
{
    currentSkin.load (name);
    auto s = skins::settings();
    s->setValue ("skin", name);
    s->saveIfNeeded();
    for (auto& t : tiles) { t.second->resized(); t.second->repaint(); }
}

void PedalForgeEditor::skinMenu()
{
    const auto names = skins::available();
    juce::PopupMenu m;
    m.addItem (1, "Plain pedals", true, currentSkin.name.isEmpty());
    for (int i = 0; i < names.size(); ++i)
        m.addItem (100 + i, names[i], true, names[i] == currentSkin.name);
    m.addSeparator();
    m.addItem (2, "Reload pictures");
    m.addItem (3, "Open skins folder");
    m.addItem (4, "How to make a skin...");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (skinButton), [this, names] (int id)
    {
        if (id == 1) setSkin ({});
        else if (id == 2) setSkin (currentSkin.name);
        else if (id == 3)
        {
            skins::root().createDirectory();
            skins::root().startAsProcess();
        }
        else if (id == 4)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Pedal skins",
                "Make a folder inside the skins folder (its name is the skin's name) and put one picture per pedal in it, "
                "named after the pedal: gate, swell, env, vibe, phase, flange, chorus, trem, rotary, delay, verb, wah, harm, loop "
                "(.png or .jpg). A picture called pedal.png is used for every pedal without its own.\n\n"
                "Portrait pictures fit best (about 1 wide : 2.2 high, e.g. 600 x 1320). The knobs, display, name and footswitch "
                "are drawn on top, so busy art in the middle third may hide the knob labels.\n\n"
                "Skins folder:\n" + skins::root().getFullPathName(), {}, this);
        }
        else if (id >= 100 && id - 100 < names.size()) setSkin (names[id - 100]);
    });
}

void PedalForgeEditor::selectSlot (int slot)
{
    selSlot = slot; selSplit = -1;
    for (auto& [s, t] : tiles) { t->selected = s == slot; t->repaint(); }
    for (auto& [j, b] : splitBlocks) { b.first->selected = b.second->selected = false; b.first->repaint(); b.second->repaint(); }
    buildControls();
}

void PedalForgeEditor::selectSplit (int split)
{
    selSlot = -1; selSplit = split;
    for (auto& [s, t] : tiles) { t->selected = false; t->repaint(); }
    for (auto& [j, b] : splitBlocks) { b.first->selected = b.second->selected = j == split; b.first->repaint(); b.second->repaint(); }
    buildControls();
}

void PedalForgeEditor::selectNothing()
{
    selSlot = selSplit = -1;
    for (auto& [s, t] : tiles) { t->selected = false; t->repaint(); }
    for (auto& [j, b] : splitBlocks) { b.first->selected = b.second->selected = false; b.first->repaint(); b.second->repaint(); }
    buildControls();
}

void PedalForgeEditor::buildControls()
{
    sliderAtt.clear(); comboAtt.clear(); buttonAtt.clear();
    controls.clear(); controlLabels.clear(); controlParam.clear();

    const int type = proc.slotType (selSlot);
    const bool isSplit = selSplit >= 0;
    const bool any = type >= 0 || isSplit;
    juce::String title, hint;
    if (type >= 0)
    {
        title = juce::String (pedal::kModules[type].name) + "   P" + juce::String (selSlot + 1);
        hint = "Usually: " + juce::String (pedal::kModules[type].placement)
             + ".  Drag pedals to reorder; drop one on the strip under the board for a parallel path; right-click for more.";
        if (type == pedal::mPedalWah)
            hint = "Rock it with your expression pedal: in REAPER click the Pedal knob, then the FX window's Param > Learn, and move your pedal.";
        if (type == pedal::mHarm)
            hint = "Single notes, or set Playing to Chords for strummed chords. Pick Key and Scale, or press Learn key and play the "
                   "root note (or a phrase) for a few seconds.";
        if (type == pedal::mLoop)
            hint = "Load your amp plugin (e.g. TONE3000) here. Pedals before it go into the amp, pedals after it come after. "
                   "Mix below 100% blends in the clean signal (kept in time with the amp).";
    }
    else if (isSplit)
    {
        title = "Split " + juce::String (selSplit + 1);
        hint = "Y: both paths get the full signal.  A/B Route: send it to A, B or both.  Crossover: lows to path A, highs to path B.  "
               "Merge: level and pan for each path, and B's polarity. Drop pedals into either path; paths can hold splits too.";
    }
    else
    {
        title = "Your pedalboard";
        hint = "Click a pedal on the board to edit it. Add pedals from the list on the left (click, or drag to a spot). "
               "Delete removes the selected one.";
    }
    pedalTitle.setText (title, juce::dontSendNotification);
    pedalHint.setText (hint, juce::dontSendNotification);
    for (auto* b : { &moveLeft, &moveRight, &removeButton }) b->setVisible (any);
    duplicateButton.setVisible (type >= 0);
    learnButton.setVisible (type == pedal::mHarm);
    harmStatus.setVisible (type == pedal::mHarm);
    for (juce::Component* c : { (juce::Component*) &loopPicker, (juce::Component*) &loopOpen, (juce::Component*) &loopStatus,
                                (juce::Component*) &loopPresetBox })
        c->setVisible (type == pedal::mLoop);
    if (type == pedal::mLoop) { loopMessage = {}; refreshLoopPicker(); refreshLoopPresets(); }
    const juce::Colour col (type >= 0 ? pedal::kModules[type].colour : 0xff8a93a3);

    std::vector<int> params;
    if (type >= 0)
    {
        const auto& tk = pedal::typeKnobs()[(size_t) type];
        params.assign (tk.param, tk.param + tk.count);
    }
    else if (isSplit)
        for (int k = 0; k < pedal::kSplitParams; ++k) params.push_back (pedal::kSplitFirst + k);

    for (int i : params)
    {
        const auto& s = pedal::kParams[i];
        const juce::String id = isSplit ? proc.paramIdForSplit (selSplit, i) : proc.paramIdFor (selSlot, i);
        auto label = std::make_unique<juce::Label> (juce::String(), s.name);
        label->setJustificationType (juce::Justification::centred);
        label->setFont (font (12.0f));
        addAndMakeVisible (*label);

        if (s.kind == pedal::kChoice)
        {
            auto box = std::make_unique<juce::ComboBox>();
            box->addItemList (juce::StringArray::fromTokens (s.choices, "|", ""), 1);
            addAndMakeVisible (*box);
            comboAtt.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, id, *box));
            controls.push_back (std::move (box));
        }
        else if (s.kind == pedal::kBool)
        {
            auto t = std::make_unique<juce::ToggleButton> ("On");
            addAndMakeVisible (*t);
            buttonAtt.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, id, *t));
            controls.push_back (std::move (t));
        }
        else
        {
            auto k = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
            k->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 84, 16);
            k->setColour (juce::Slider::rotarySliderFillColourId, col.brighter (0.4f));
            addAndMakeVisible (*k);
            sliderAtt.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, *k));
            controls.push_back (std::move (k));
        }
        controlLabels.push_back (std::move (label));
        controlParam.push_back (i);
    }
    updateActiveControls();
    resized();
    repaint();
}

// Dim and disable controls that have no effect in the current setting, with the reason as a tooltip
void PedalForgeEditor::updateActiveControls()
{
    float v[pedal::kNumParams];
    if (selSplit >= 0) proc.splitValues (selSplit, v);
    else proc.slotValues (selSlot, v);
    const int type = proc.slotType (selSlot);
    for (size_t k = 0; k < controls.size(); ++k)
    {
        const char* why = pedal::inactiveReason (controlParam[k], v);
        if (why == nullptr && type == pedal::mLoop && ! proc.hasLoopPlugin (selSlot))
            why = "No plugin loaded: pick one below";
        const bool active = why == nullptr;
        auto* c = controls[k].get();
        if (c->isEnabled() != active)
        {
            c->setEnabled (active);
            c->setAlpha (active ? 1.0f : 0.3f);
            controlLabels[k]->setAlpha (active ? 1.0f : 0.35f);
        }
        const juce::String tip = active ? juce::String() : juce::String (why);
        if (auto* tc = dynamic_cast<juce::SettableTooltipClient*> (c))
            if (tc->getTooltip() != tip) tc->setTooltip (tip);
        if (controlLabels[k]->getTooltip() != tip) controlLabels[k]->setTooltip (tip);
    }

    if (type == pedal::mHarm)   // Learn key only matters when the key does
    {
        const char* why = pedal::inactiveReason (pedal::pHmKey, v);
        const bool learnActive = why == nullptr || proc.isLearning();
        if (learnButton.isEnabled() != learnActive)
        {
            learnButton.setEnabled (learnActive);
            learnButton.setAlpha (learnActive ? 1.0f : 0.35f);
        }
        learnButton.setTooltip (learnActive ? juce::String ("Play the root note, or a phrase in your key, for a few seconds")
                                            : juce::String (why));
    }
}

bool PedalForgeEditor::isStereo (int source) const
{
    if (source >= 0) return source < pedal::kMaxSlots && stereo[(size_t) source];
    if (source == board::kSrcIn) return stereoInput;
    const int q = -100 - source;
    if (q < 0 || q / 3 >= pedal::kMaxSplits) return false;
    return stereoSplit[(size_t) (q / 3)][(size_t) (q % 3)];
}

void PedalForgeEditor::updateStereo()
{
    bool changed = false;
    auto upd = [&changed] (bool& state, float amount)
    {
        const bool next = state ? amount > 0.0015f : amount > 0.004f;   // hysteresis: no flicker on the edge
        changed |= next != state;
        state = next;
    };
    for (int s = 0; s < pedal::kMaxSlots; ++s) upd (stereo[(size_t) s], proc.stereoOut (s));
    upd (stereoInput, proc.stereoIn());
    for (int j = 0; j < pedal::kMaxSplits; ++j)
    {
        upd (stereoSplit[(size_t) j][0], proc.stereoPathA (j));
        upd (stereoSplit[(size_t) j][1], proc.stereoPathB (j));
        upd (stereoSplit[(size_t) j][2], proc.stereoMerge (j));
    }
    if (changed) boardView.repaint();
}

// ---------------------------------------------------------------- FX loop

void PedalForgeEditor::openLoop (int slot)
{
    if (proc.slotType (slot) != pedal::mLoop) return;
    if (proc.hasLoopPlugin (slot)) { proc.showLoopWindow (slot); return; }
    if (selSlot != slot) selectSlot (slot);
    juce::Component::SafePointer<juce::ComboBox> picker (&loopPicker);
    juce::MessageManager::callAsync ([picker] { if (picker != nullptr && picker->isShowing()) picker->showPopup(); });
}

void PedalForgeEditor::refreshLoopPicker()
{
    loopFiles = proc.findLoopPlugins();
    loopPicker.clear (juce::dontSendNotification);
    for (int i = 0; i < loopFiles.size(); ++i)
        loopPicker.addItem (loopFiles[i].getFileNameWithoutExtension(), i + 1);
    if (! loopFiles.isEmpty()) loopPicker.addSeparator();
    loopPicker.addItem ("Browse for a .vst3...", 1000);
    if (proc.hasLoopPlugin (selSlot)) loopPicker.addItem ("Unload " + proc.getLoopPluginName (selSlot), 1001);
    loopPicker.setText (proc.hasLoopPlugin (selSlot) ? proc.getLoopPluginName (selSlot) : juce::String(), juce::dontSendNotification);
}

void PedalForgeEditor::loopPicked()
{
    const int id = loopPicker.getSelectedId();
    const int slot = selSlot;
    auto finish = [this, slot] (const juce::String& error)
    {
        loopMessage = error;
        if (selSlot != slot) return;
        refreshLoopPicker();
        refreshLoopPresets();
        if (error.isEmpty() && proc.hasLoopPlugin (slot)) proc.showLoopWindow (slot);
    };
    if (id >= 1 && id <= loopFiles.size())
        finish (proc.loadLoopPlugin (slot, loopFiles[id - 1]));
    else if (id == 1001)
    {
        proc.unloadLoopPlugin (slot);
        finish ({});
    }
    else if (id == 1000)
    {
        loopChooser = std::make_unique<juce::FileChooser> ("Choose a VST3 plugin", juce::File::getSpecialLocation (juce::File::userHomeDirectory), "*.vst3");
        loopChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                    | juce::FileBrowserComponent::canSelectDirectories,
                                  [this, finish, slot] (const juce::FileChooser& fc)
                                  {
                                      const auto f = fc.getResult();
                                      if (f != juce::File() && proc.slotType (slot) == pedal::mLoop) finish (proc.loadLoopPlugin (slot, f));
                                      else refreshLoopPicker();
                                  });
    }
}

// ---- presets for the plugin in the loop
void PedalForgeEditor::refreshLoopPresets()
{
    loopPresetBox.clear (juce::dontSendNotification);
    loopPrograms = proc.getLoopPrograms (selSlot);
    loopSnapshots = proc.getLoopSnapshots (selSlot);
    if (! proc.hasLoopPlugin (selSlot)) return;
    if (! loopPrograms.isEmpty())
    {
        loopPresetBox.addSectionHeading (proc.getLoopPluginName (selSlot) + " programs");
        for (int i = 0; i < loopPrograms.size() && i < 190; ++i) loopPresetBox.addItem (loopPrograms[i], 1 + i);
    }
    loopPresetBox.addSectionHeading ("Saved in PedalForge");
    for (int i = 0; i < loopSnapshots.size() && i < 600; ++i) loopPresetBox.addItem (loopSnapshots[i], 200 + i);
    loopPresetBox.addSeparator();
    loopPresetBox.addItem ("Save current settings as preset...", 900);
    const auto cur = proc.getLoopPresetName (selSlot);
    if (loopSnapshots.contains (cur))
    {
        loopPresetBox.addItem ("Update '" + cur + "' with current settings", 903);
        loopPresetBox.addItem ("Delete '" + cur + "'", 901);
    }
    loopPresetBox.addItem ("Open presets folder", 902);
    loopPresetBox.setText (cur, juce::dontSendNotification);
}

void PedalForgeEditor::loopPresetPicked()
{
    const int id = loopPresetBox.getSelectedId();
    const int slot = selSlot;
    const auto cur = proc.getLoopPresetName (slot);
    if (id >= 1 && id < 200) proc.setLoopProgram (slot, id - 1);
    else if (id >= 200 && id < 900) loopMessage = proc.loadLoopSnapshot (slot, loopSnapshots[id - 200]);
    else if (id == 901) proc.deleteLoopSnapshot (slot, cur);
    else if (id == 903) loopMessage = proc.saveLoopSnapshot (slot, cur);
    else if (id == 902)
    {
        const auto dir = proc.loopPresetFolder (slot);
        dir.createDirectory();
        dir.startAsProcess();
    }
    else if (id == 900)
    {
        saveDialog = std::make_unique<juce::AlertWindow> ("Save amp preset",
                                                          "Saves everything the plugin in the loop is set to right now.",
                                                          juce::MessageBoxIconType::NoIcon, this);
        saveDialog->addTextEditor ("name", cur.isNotEmpty() ? cur : juce::String ("My tone"), "Name:");
        saveDialog->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
        saveDialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        saveDialog->enterModalState (true, juce::ModalCallbackFunction::create ([this, slot] (int result)
        {
            if (result == 1 && saveDialog != nullptr)
                loopMessage = proc.saveLoopSnapshot (slot, saveDialog->getTextEditorContents ("name"));
            saveDialog.reset();
            refreshLoopPresets();
        }), false);
        refreshLoopPresets();
        return;
    }
    refreshLoopPresets();
}

// ---------------------------------------------------------------- timer, paint, layout

void PedalForgeEditor::timerCallback()
{
    if (proc.boardVersion() != shownVersion && ! isDragging())
        rebuildBoard();
    if (tunerView.isVisible() != proc.tunerOn())
    {
        tunerView.setVisible (proc.tunerOn());
        if (tunerView.isVisible()) tunerView.toFront (false);
    }
    updateActiveControls();

    // meters: fast attack, slow fall
    meterL = std::max (proc.peakL(), meterL * 0.85f);
    meterR = std::max (proc.peakR(), meterR * 0.85f);
    repaint (meterArea);

    if (showCpu && ++cpuTicks >= 10)
    {
        cpuTicks = 0;
        for (auto& [s, t] : tiles) t->repaint (t->cpuArea());
    }

    // FX Loops: while a plugin's window is open you may pick another model in it; show it on the pedal.
    // Every second, and once more when its window has just closed.
    if (++loopPollTicks >= 20)
    {
        loopPollTicks = 0;
        for (auto& [s, t] : tiles)
            if (t->type == pedal::mLoop && proc.hasLoopPlugin (s))
            {
                const bool showing = proc.loopWindowShowing (s);
                const bool wasShowing = loopWindowsSeen.count (s) > 0;
                if (showing) loopWindowsSeen.insert (s); else loopWindowsSeen.erase (s);
                if (showing || wasShowing) proc.refreshLoopContents (s);
                // also after a snapshot or a preset changed it
                const auto shown = proc.getLoopModel (s) + "|" + proc.getLoopIr (s) + "|" + proc.getLoopPluginPreset (s);
                if (loopShown[s] != shown) { loopShown[s] = shown; t->repaint(); }
            }
    }

    const int type = proc.slotType (selSlot);
    if (type == pedal::mLoop)
    {
        juce::String loaded = "Loaded: " + proc.getLoopPluginName (selSlot);
        if (proc.getLoopPluginPreset (selSlot).isNotEmpty()) loaded << "   preset: " << proc.getLoopPluginPreset (selSlot);
        if (proc.getLoopModel (selSlot).isNotEmpty()) loaded << "   model: " << proc.getLoopModel (selSlot);
        if (proc.getLoopIr (selSlot).isNotEmpty()) loaded << "   IR: " << proc.getLoopIr (selSlot);
        juce::String txt = loopMessage.isNotEmpty() ? loopMessage
                         : proc.hasLoopPlugin (selSlot) ? loaded + "   latency "
                                                          + juce::String (proc.getLoopLatency (selSlot)) + " samples (REAPER compensates it)"
                                                        : juce::String ("No plugin loaded: the loop passes your signal straight through");
        if (loopStatus.getText() != txt) loopStatus.setText (txt, juce::dontSendNotification);
        loopOpen.setEnabled (proc.hasLoopPlugin (selSlot));
    }

    // harmonizer: learning + what it hears
    const auto learned = proc.pollLearn();
    if (learned.isNotEmpty()) { learnMessage = learned; learnMessageTicks = 20 * 6; }
    if (type == pedal::mHarm)
    {
        juce::String txt;
        if (proc.isLearning() && proc.learningSlot() == selSlot)
        {
            learnButton.setButtonText ("Stop");
            txt = "Listening... " + juce::String ((int) (proc.learnProgress() * 100.0f)) + "%   hearing: " + noteName (proc.learnHearing());
        }
        else
        {
            learnButton.setButtonText ("Learn key");
            const int n = proc.detectedNote (selSlot);
            txt = "Playing: " + noteName (n);
            for (int v = 0; v < 2; ++v)
            {
                const int st = proc.harmonySemis (selSlot, v);
                if (n >= 0 && st > -999) txt << "    Voice " << (v + 1) << ": " << noteName (n + st);
            }
            if (learnMessageTicks > 0) { --learnMessageTicks; txt = learnMessage + "      " + txt; }
        }
        harmStatus.setText (txt, juce::dontSendNotification);
    }

    snapshotBar.repaint();
    updateStereo();
    for (auto& [s, t] : tiles) t->repaint();
    for (auto& [j, b] : splitBlocks) { b.first->repaint(); b.second->repaint(); }
    if (presetBox.getSelectedId() != proc.getCurrentProgram() + 1)
        presetBox.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
}

void PedalForgeEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::bg);
    g.setColour (Colours::text);
    g.setFont (font (24.0f, true));
    g.drawText ("PEDALFORGE", 18, 10, 220, 34, juce::Justification::centredLeft);
    g.setColour (Colours::dim);
    g.setFont (font (12.0f));
    g.drawText ("build your own board: any pedals, any order, parallel paths", 18, 40, 420, 16, juce::Justification::centredLeft);

    // output meters
    if (! meterArea.isEmpty())
    {
        auto m = meterArea.toFloat();
        const float bw = (m.getWidth() - 4.0f) / 2.0f;
        for (int c = 0; c < 2; ++c)
        {
            auto bar = juce::Rectangle<float> (m.getX() + (float) c * (bw + 4.0f), m.getY(), bw, m.getHeight());
            g.setColour (Colours::board);
            g.fillRoundedRectangle (bar, 2.0f);
            const float v = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (c == 0 ? meterL : meterR, -60.0f) + 60.0f) / 60.0f);
            auto fill = bar.withTrimmedTop (bar.getHeight() * (1.0f - v));
            g.setColour (v > 0.95f ? Colours::led : v > 0.8f ? Colours::accent : Colours::good);
            g.fillRoundedRectangle (fill, 2.0f);
        }
        g.setColour (Colours::dim);
        g.setFont (font (9.0f));
        g.drawText ("L  R", meterArea.withY (meterArea.getBottom()).withHeight (12), juce::Justification::centred);
    }

    // board frame
    g.setColour (Colours::outline);
    g.drawRoundedRectangle (boardArea.toFloat().expanded (1.0f), 10.0f, 1.0f);

    // selected pedal panel
    g.setColour (Colours::panel);
    g.fillRoundedRectangle (panelArea.toFloat(), 10.0f);
    const int type = proc.slotType (selSlot);
    g.setColour (type >= 0 ? juce::Colour (pedal::kModules[type].colour) : juce::Colour (0xff8a93a3));
    g.fillRoundedRectangle (panelArea.toFloat().removeFromLeft (8.0f), 4.0f);
}

void PedalForgeEditor::paintOverChildren (juce::Graphics& g)
{
    // stereo / mono legend
    {
        auto lg = juce::Rectangle<int> (boardArea.getRight() - 300, boardArea.getBottom() + 2, 290, 12);
        g.setFont (font (9.5f));
        g.setColour (Colours::dim);
        g.drawText ("ST = stereo signal (double cable)    M = mono (single cable)", lg, juce::Justification::centredRight);
    }
    // a pedal or split being dragged in from the library
    if (dragKind != kNoKind)
    {
        const auto p = getLocalPoint (nullptr, juce::Desktop::getMousePosition());
        const bool isSplit = dragKind == LibraryPanel::kSplitItem;
        const auto r = juce::Rectangle<float> (70.0f, isSplit ? 50.0f : 110.0f).withCentre (p.toFloat());
        g.setColour ((isSplit ? juce::Colour (0xff4a505c) : juce::Colour (pedal::kModules[dragKind].colour)).withAlpha (0.8f));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (juce::Colours::white);
        g.setFont (font (10.0f, true));
        g.drawText (isSplit ? juce::String ("SPLIT") : juce::String (pedal::kModules[dragKind].shortName), r.toNearestInt(), juce::Justification::centred);
    }
}

void PedalForgeEditor::resized()
{
    auto area = getLocalBounds().reduced (12);
    auto header = area.removeFromTop (58);
    zoom.button.setBounds (196, 14, 76, 24);   // beside the title, so the header's other controls keep their room

    // right side of header: meters, trails, balance, width, output, input
    auto io = header.removeFromRight (390);
    meterArea = io.removeFromRight (26).withTrimmedBottom (12).reduced (0, 2);
    io.removeFromRight (6);
    trails.setBounds (io.removeFromRight (74).withSizeKeepingCentre (74, 26));
    auto balA = io.removeFromRight (64);
    balanceLabel.setBounds (balA.removeFromTop (14));
    balanceK.setBounds (balA);
    auto widA = io.removeFromRight (64);
    widthLabel.setBounds (widA.removeFromTop (14));
    widthK.setBounds (widA);
    auto outA = io.removeFromRight (70);
    outLabel.setBounds (outA.removeFromTop (14));
    outGain.setBounds (outA);
    auto inA = io.removeFromRight (70);
    inLabel.setBounds (inA.removeFromTop (14));
    inGain.setBounds (inA);
    header.removeFromRight (12);
    tunerButton.setBounds (header.removeFromRight (84).withSizeKeepingCentre (84, 34));
    header.removeFromRight (8);
    skinButton.setBounds (header.removeFromRight (64).withSizeKeepingCentre (64, 34));
    header.removeFromRight (8);
    playerButton.setBounds (header.removeFromRight (84).withSizeKeepingCentre (84, 34));
    header.removeFromRight (8);
    chordView.setBounds (header.removeFromRight (96).withSizeKeepingCentre (96, 40));
    header.removeFromRight (16);   // keep the preset arrows off the SKIN button in narrow windows

    // presets in the middle
    auto mid = header.withTrimmedLeft (320);   // just past the title
    auto pr = mid.removeFromTop (30).withSizeKeepingCentre (juce::jmin (380, mid.getWidth()), 28);
    presetPrev.setBounds (pr.removeFromLeft (30));
    presetNext.setBounds (pr.removeFromRight (30));
    presetBox.setBounds (pr.reduced (4, 0));
    presetHint.setBounds (mid);

    area.removeFromTop (8);
    libraryArea = area.removeFromLeft (184);
    area.removeFromLeft (10);
    const int snapH = 44;
    boardArea = area.removeFromTop (juce::jmax (330, (int) ((float) (area.getHeight() - snapH - 24) * 0.62f)));
    area.removeFromTop (16);
    snapshotArea = area.removeFromTop (snapH);
    area.removeFromTop (8);
    panelArea = area;
    cpuButton.setBounds (boardArea.getRight() - 300 - 120, boardArea.getBottom(), 110, 16);   // left of the ST/M legend
    snapshotBar.setBounds (snapshotArea);
    library.setBounds (libraryArea);
    viewport.setBounds (boardArea);
    tunerView.setBounds (libraryArea.getUnion (boardArea));
    // the library and board strip only: the selected pedal's knobs and the snapshots stay usable below
    playerView.setBounds (juce::Rectangle<int>::leftTopRightBottom (libraryArea.getX(), boardArea.getY(), boardArea.getRight(), boardArea.getBottom()));
    layoutBoard();

    auto pnl = panelArea.reduced (20, 10);
    auto top = pnl.removeFromTop (30);
    removeButton.setBounds (top.removeFromRight (80));
    top.removeFromRight (6);
    duplicateButton.setBounds (top.removeFromRight (90));
    top.removeFromRight (12);
    moveRight.setBounds (top.removeFromRight (34));
    top.removeFromRight (4);
    moveLeft.setBounds (top.removeFromRight (34));
    top.removeFromRight (10);
    pedalTitle.setBounds (top);
    pedalHint.setBounds (pnl.removeFromTop (20));
    pnl.removeFromTop (6);

    const int type = proc.slotType (selSlot);
    if (type == pedal::mLoop)
    {
        auto bottom = pnl.removeFromBottom (30);
        loopPicker.setBounds (bottom.removeFromLeft (240));
        bottom.removeFromLeft (8);
        loopOpen.setBounds (bottom.removeFromLeft (100));
        bottom.removeFromLeft (8);
        loopPresetBox.setBounds (bottom.removeFromLeft (240));
        bottom.removeFromLeft (12);
        loopStatus.setBounds (bottom);
        pnl.removeFromBottom (6);
    }
    if (type == pedal::mHarm)
    {
        auto bottom = pnl.removeFromBottom (30);
        learnButton.setBounds (bottom.removeFromLeft (110));
        bottom.removeFromLeft (12);
        harmStatus.setBounds (bottom);
        pnl.removeFromBottom (6);
    }
    const int cw = juce::jmin (120, pnl.getWidth() / juce::jmax (1, (int) controls.size()));
    for (size_t i = 0; i < controls.size(); ++i)
    {
        auto cell = pnl.removeFromLeft (cw).reduced (4, 0);
        controlLabels[i]->setBounds (cell.removeFromTop (18));
        if (dynamic_cast<juce::Slider*> (controls[i].get()) != nullptr)
            controls[i]->setBounds (cell.withHeight (juce::jmin (cell.getHeight(), 110)));
        else
            controls[i]->setBounds (cell.withHeight (28).translated (0, 20));
    }
}
