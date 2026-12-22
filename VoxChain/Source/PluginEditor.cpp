#include "PluginEditor.h"
#include "../../common/FloatCmp.h"
#if VOXCHAIN_ART
 #include "VoxArt.h"
#endif

// Colours taken from the painting: bone, sun, embers, sky, planets, the lamp's gold, the robes' green.
namespace Colours
{
    const juce::Colour bg       { 0xff07090c };
    const juce::Colour text     { 0xffe9e4d8 };
    const juce::Colour dimText  { 0xff9a968c };
    const juce::Colour lcd      { 0xff0a0c0b };

    const juce::Colour clean    { 0xffd8ccb4 };
    const juce::Colour comp     { 0xffff8a5c };
    const juce::Colour warmth   { 0xffff5d4a };
    const juce::Colour eq       { 0xff4fc3c9 };
    const juce::Colour deess    { 0xffa88bff };
    const juce::Colour harmony  { 0xffe8b84a };
    const juce::Colour tune     { 0xffff9fd0 };
    const juce::Colour dbl      { 0xff8ee6c9 };
    const juce::Colour delay    { 0xff5aa9ff };
    const juce::Colour reverb   { 0xff5fe06a };
    const juce::Colour out      { 0xffe8e2d4 };
}

namespace
{
    constexpr int kCellW = 64;      // one knob
    constexpr int kLadderW = 16;
    constexpr int kTitleH = 32;
    constexpr int kSideW = 112;     // column of labelled choices
    constexpr int kVuW = 118;
    constexpr int kNoteW = 116;
    const char* kBipolar = "bipolar";

    // a screw head, slot at a fixed angle per screw so they don't all line up
    void drawScrew (juce::Graphics& g, juce::Point<float> c, float r, float angle)
    {
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillEllipse (c.x - r, c.y - r + 1.0f, r * 2.0f, r * 2.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffe4e7ea), c.x - r * 0.6f, c.y - r * 0.7f,
                                                 juce::Colour (0xff5a5f66), c.x + r * 0.7f, c.y + r * 0.8f, true));
        g.fillEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f);
        g.setColour (juce::Colour (0xff2a2d31));
        g.drawEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f, 0.8f);
        const auto d = juce::Point<float> (std::cos (angle), std::sin (angle)) * (r * 0.75f);
        g.setColour (juce::Colour (0xff25282c));
        g.drawLine ({ c - d, c + d }, 1.6f);
    }

    // text that looks printed on the panel: a dark shadow under light ink
    void engraved (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, juce::Justification j, juce::Colour ink)
    {
        g.setColour (juce::Colours::black.withAlpha (0.85f));
        g.drawText (t, r.translated (0.0f, 1.2f), j, false);
        g.setColour (ink);
        g.drawText (t, r, j, false);
    }
}

// ---------------------------------------------------------------- look

VoxLook::VoxLook()
{
    setColour (juce::Slider::textBoxTextColourId, Colours::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, Colours::eq.withAlpha (0.4f));
    setColour (juce::Label::textColourId, Colours::text);
    setColour (juce::TextEditor::backgroundColourId, Colours::lcd);
    setColour (juce::TextEditor::textColourId, Colours::text);
    setColour (juce::TextButton::textColourOffId, Colours::dimText);
    setColour (juce::TextButton::textColourOnId, Colours::text);
    setColour (juce::ComboBox::textColourId, Colours::text);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff15171b));
    setColour (juce::PopupMenu::textColourId, Colours::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff2c3038));
    setColour (juce::PopupMenu::highlightedTextColourId, Colours::text);
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff15171b));
    setColour (juce::TooltipWindow::textColourId, Colours::text);
    setColour (juce::TooltipWindow::outlineColourId, juce::Colour (0xff3a3e46));
}

void VoxLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float R = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f - 1.0f;
    const auto c = bounds.getCentre();
    const float angle = start + pos * (end - start);
    const auto colour = s.findColour (juce::Slider::rotarySliderFillColourId);
    const float on = s.getAlpha() > 0.6f ? 1.0f : 0.35f;

    // printed scale: ticks around the knob, the ones up to the value lit like LEDs
    const float from = s.getProperties().contains (kBipolar)
                         ? start + (float) s.valueToProportionOfLength (0.0) * (end - start) : start;
    for (int i = 0; i <= 20; ++i)
    {
        const float a = start + (end - start) * (float) i / 20.0f;
        const bool lit = a >= juce::jmin (from, angle) - 0.01f && a <= juce::jmax (from, angle) + 0.01f;
        const bool major = i % 5 == 0;
        const auto p1 = c.getPointOnCircumference (R - (major ? 4.5f : 3.0f), a), p2 = c.getPointOnCircumference (R, a);
        g.setColour (lit ? colour.withAlpha (on) : juce::Colours::white.withAlpha (major ? 0.45f : 0.22f));
        g.drawLine ({ p1, p2 }, lit ? 2.0f : 1.2f);
    }

    const float rk = R - 7.0f;   // knob skirt
    // soft shadow under the knob
    for (int i = 4; i >= 1; --i)
    {
        g.setColour (juce::Colours::black.withAlpha (0.12f));
        g.fillEllipse (c.x - rk - (float) i, c.y - rk + 2.0f, (rk + (float) i) * 2.0f, (rk + (float) i) * 2.0f);
    }
    // knurled skirt
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3d42), c.x, c.y - rk, juce::Colour (0xff0b0c0e), c.x, c.y + rk, false));
    g.fillEllipse (c.x - rk, c.y - rk, rk * 2.0f, rk * 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    for (int i = 0; i < 48; ++i)
    {
        const float a = (float) i / 48.0f * juce::MathConstants<float>::twoPi + angle;
        g.drawLine ({ c.getPointOnCircumference (rk * 0.84f, a), c.getPointOnCircumference (rk - 0.5f, a) }, 1.0f);
    }
    // metal cap: brushed aluminium with a highlight
    const float rc = rk * 0.76f;
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xffeef0f2), c.x - rc * 0.7f, c.y - rc * 0.8f,
                                             juce::Colour (0xff5d626a), c.x + rc * 0.8f, c.y + rc * 0.9f, false));
    g.fillEllipse (c.x - rc, c.y - rc, rc * 2.0f, rc * 2.0f);
    for (float f = 0.2f; f < 1.0f; f += 0.16f)
    {
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawEllipse (c.x - rc * f, c.y - rc * f, rc * f * 2.0f, rc * f * 2.0f, 0.7f);
    }
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.drawEllipse (c.x - rc, c.y - rc, rc * 2.0f, rc * 2.0f, 0.8f);
    // pointer: engraved line on the cap + a coloured dot on the skirt
    g.setColour (juce::Colour (0xff15171a));
    g.drawLine ({ c.getPointOnCircumference (rc * 0.15f, angle), c.getPointOnCircumference (rc * 0.95f, angle) }, 2.2f);
    const auto dot = c.getPointOnCircumference (rk * 0.92f, angle);
    g.setColour (colour.withAlpha (on));
    g.fillEllipse (dot.x - 2.0f, dot.y - 2.0f, 4.0f, 4.0f);
}

void VoxLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRoundedRectangle (r.translated (0.0f, 1.5f), 3.0f);
    if (down) r = r.translated (0.0f, 1.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (over ? 0xff4a4f57 : 0xff3c4047), 0.0f, r.getY(),
                                             juce::Colour (0xff17191c), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (juce::Colours::white.withAlpha (0.18f));
    g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 3.0f, r.getRight() - 3.0f);
    g.setColour (juce::Colours::black);
    g.drawRoundedRectangle (r, 3.0f, 1.0f);

    // the LED
    const auto led = b.findColour (juce::TextButton::buttonOnColourId);
    const juce::Point<float> c (r.getX() + 9.0f, r.getCentreY());
    if (b.getToggleState())
    {
        g.setGradientFill (juce::ColourGradient (led.withAlpha (0.7f), c.x, c.y, led.withAlpha (0.0f), c.x + 11.0f, c.y, true));
        g.fillEllipse (c.x - 11.0f, c.y - 11.0f, 22.0f, 22.0f);
        g.setGradientFill (juce::ColourGradient (led.brighter (0.6f), c.x - 1.0f, c.y - 1.5f, led, c.x + 3.0f, c.y + 3.0f, true));
    }
    else
        g.setColour (led.withMultipliedBrightness (0.3f).withMultipliedSaturation (0.6f));
    g.fillEllipse (c.x - 3.5f, c.y - 3.5f, 7.0f, 7.0f);
    g.setColour (juce::Colours::black.withAlpha (0.8f));
    g.drawEllipse (c.x - 3.5f, c.y - 3.5f, 7.0f, 7.0f, 0.8f);
}

void VoxLook::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down)
{
    g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    auto r = b.getLocalBounds().toFloat().withTrimmedLeft (16.0f).withTrimmedRight (4.0f);
    if (down) r = r.translated (0.0f, 1.0f);
    engraved (g, b.getButtonText(), r, juce::Justification::centred, b.getToggleState() ? Colours::text : Colours::dimText);
}

void VoxLook::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    // an LCD window set into the panel
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h).reduced (0.5f);
    g.setColour (Colours::lcd);
    g.fillRoundedRectangle (r, 3.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.7f), 0.0f, r.getY(),
                                             juce::Colours::transparentBlack, 0.0f, r.getY() + 6.0f, false));
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.drawRoundedRectangle (r, 3.0f, 1.0f);
    juce::Path arrow;
    const float ax = (float) w - 11.0f, ay = (float) h * 0.5f;
    arrow.addTriangle (ax - 4.0f, ay - 2.0f, ax + 4.0f, ay - 2.0f, ax, ay + 3.0f);
    g.setColour (box.findColour (juce::ComboBox::textColourId).withAlpha (0.8f));
    g.fillPath (arrow);
}

void VoxLook::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (4, 1, box.getWidth() - 20, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

void VoxLook::drawLabel (juce::Graphics& g, juce::Label& l)
{
    if (l.isBeingEdited())
        return;
    auto* parent = l.getParentComponent();
    const auto r = l.getLocalBounds().toFloat();
    if (auto* box = dynamic_cast<juce::ComboBox*> (parent))   // LCD text with a slight glow
    {
        const auto ink = box->findColour (juce::ComboBox::textColourId);
        g.setFont (getComboBoxFont (*box));
        g.setColour (ink.withAlpha (0.25f));
        g.drawText (l.getText(), r.translated (0.0f, 0.5f).expanded (0.5f), juce::Justification::centredLeft, true);
        g.setColour (ink);
        g.drawText (l.getText(), r, juce::Justification::centredLeft, true);
        return;
    }
    if (auto* s = dynamic_cast<juce::Slider*> (parent))      // the knob's value, in a small LCD window
    {
        const auto ink = s->findColour (juce::Slider::rotarySliderFillColourId);
        const auto win = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), 56.0f), r.getHeight()).reduced (0.0f, 0.5f);
        g.setColour (Colours::lcd.withAlpha (0.92f));
        g.fillRoundedRectangle (win, 2.5f);
        g.setColour (juce::Colours::white.withAlpha (0.09f));
        g.drawRoundedRectangle (win, 2.5f, 0.8f);
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.setColour (ink.interpolatedWith (juce::Colours::white, 0.35f));
        g.drawText (l.getText(), win, juce::Justification::centred, false);
        return;
    }
    g.setFont (l.getFont());
    engraved (g, l.getText(), r, l.getJustificationType(), l.findColour (juce::Label::textColourId));
}

juce::Font VoxLook::getComboBoxFont (juce::ComboBox&) { return juce::Font (juce::FontOptions (12.0f, juce::Font::bold)); }
juce::Font VoxLook::getPopupMenuFont()                 { return juce::Font (juce::FontOptions (13.0f)); }

// ---------------------------------------------------------------- editor

VoxChainEditor::VoxChainEditor (VoxChainProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&look);
#if VOXCHAIN_ART
    {
        int size = 0;
        if (auto* data = VoxArt::getNamedResource (VoxArt::namedResourceList[0], size))
            painting = juce::ImageCache::getFromMemory (data, size);
    }
#endif

    // ---- row 1
    rowStarts.push_back (sections.size());
    {
        auto& s = section ("CLEAN", Colours::clean);
        s.knobs = { knob ("hpf", "Low Cut", "Removes rumble, handling noise and breath pops below this frequency. 80-120 Hz suits most voices.") };
    }
    {
        auto& s = section ("TUNE", Colours::tune);
        s.power = toggle ("tuneOn", "ON", "Pitch correction on/off");
        harmKey = choice ("harmKey", 52, "The key of the song (used by Tune and Harmony)");
        harmScale = choice ("harmScale", 150, "The scale of the song. Tune pulls the voice to the nearest note of this scale, and the "
                                              "harmony voices only sing its notes. Chromatic = every semitone, any key.");
        s.top = { harmKey, harmScale,
                  choice ("tuneFollow", 80, "What to tune to. Key: the notes of the Key and Scale. Melody / Chords: the notes another "
                                            "track plays, sent to VoxChain's second input (in REAPER: plugin pins 3/4, then a send "
                                            "from that track to channels 3/4). Melody follows one note (a guide vocal, a lead line), "
                                            "Chords follows the notes of a guitar or keys part. Until that track plays, Key and Scale count.") };
        s.noteDisplay = true;
        s.knobs = { knob ("tuneSpeed", "Speed", "How fast the voice is pulled onto the note. 0 = instant: the robotic \"hard tune\" effect. "
                                                "40-100 ms sounds natural and keeps slides and vibrato."),
                    knob ("tuneAmount", "Amount", "How much it corrects. 100% = right on the note, lower = just nudges it closer.") };
    }
    {
        auto& s = section ("COMPRESS", Colours::comp);
        s.power = toggle ("compOn", "ON", "Compressor on/off (the Leveler too)");
        s.top = { choice ("compStyle", 92, "Clean: neutral and precise. Smooth: gentle, slow to let go, very natural on vocals. "
                                           "Punchy: grabs fast and lets go fast, for an upfront, aggressive voice.") };
        s.knobs = { knob ("compThresh", "Threshold", "Above this level the voice gets turned down. Lower = more compression."),
                    knob ("compRatio", "Ratio", "How hard: 2:1 gentle, 4:1 typical vocal, 8:1 and up = very even, flat."),
                    knob ("compAttack", "Attack", "How fast it reacts. Fast tames peaks; slower lets the start of each word through (punchier)."),
                    knob ("compRelease", "Release", "How fast it lets go. Around 100 ms suits most vocals."),
                    knob ("compMakeup", "Makeup", "Brings the level back up after compression."),
                    knob ("compLevel", "Leveler", "A slow, smooth stage before the compressor: evens out quiet and loud phrases. "
                                                  "The level is kept, so just turn it up until it sounds even."),
                    knob ("compMix", "Mix", "Below 100% blends the uncompressed voice back in (parallel compression): "
                                            "keeps it lively while the compressed part adds body.") };
        s.meters = { mLevel, mComp };
    }
    {
        auto& s = section ("WARMTH", Colours::warmth);
        satStyle = choice ("satStyle", 70, "Tape: smooth, rounds off the top. Tube: thicker, richer (adds even harmonics).");
        s.top = { satStyle };
        s.knobs = { knob ("satDrive", "Warmth", "Saturation, like recording through tape or a tube preamp. Quiet parts keep their "
                                                "level, loud parts get rounded and thicker. 0 = off.") };
    }

    // ---- row 2
    rowStarts.push_back (sections.size());
    {
        auto& s = section ("EQ", Colours::eq);
        s.power = toggle ("eqOn", "ON", "EQ on/off");
        s.topButtons = { &toggle ("eqFirst", "BEFORE COMP", "Put the EQ before the compressor instead of after it. Before: the compressor "
                                                            "reacts less to boom and harsh peaks you cut. After (normal): your EQ moves stay exactly as set.")->button };
        s.knobs = { knob ("eqMud", "Mud", "Cut here if the voice sounds boxy or muddy, boost a little for warmth."),
                    knob ("eqMudFreq", "Mud Freq", "Where the mud is: usually 200-500 Hz."),
                    knob ("eqPresence", "Presence", "Brings the voice forward in the mix (clarity, words easier to understand)."),
                    knob ("eqPresFreq", "Pres Freq", "Where to add presence: 2-5 kHz is typical."),
                    knob ("eqAir", "Air", "Adds breathy sparkle on top (a shelf from 10 kHz). The de-esser after it keeps the S's in check.") };
        for (auto* k : s.knobs)
            if (k->slider.getMinimum() < 0.0)
                k->slider.getProperties().set (kBipolar, true);
    }
    {
        auto& s = section ("DE-ESS", Colours::deess);
        s.power = toggle ("deessOn", "ON", "De-esser on/off");
        deessListen = toggle ("deessListen", "LISTEN", "Hear only the band the de-esser is watching, to find the harsh S's. Turn off when done!");
        s.topButtons = { &deessListen->button,
                         &toggle ("deessFirst", "BEFORE COMP", "Put the de-esser before the compressor instead of after the EQ. Before is gentler, "
                                                               "and the compressor won't bring the S's back up.")->button };
        s.knobs = { knob ("deessThresh", "Threshold", "Lower until the S's are tamed but the voice doesn't lisp. Watch the meter: a few dB on each S is right."),
                    knob ("deessFreq", "Freq", "Where the harsh S's are: 5-8 kHz for most voices, higher for bright ones."),
                    knob ("deessRange", "Range", "The most it will ever turn the S's down.") };
        s.meters = { mDeess };
    }
    {
        auto& s = section ("HARMONY", Colours::harmony);
        harmOn = toggle ("harmOn", "ON", "Harmony on/off. Uses the Key and Scale set in TUNE.");
        s.power = harmOn;
        harmV2 = choice ("harmV2", 96, "Second harmony voice (sits on the right). Off = only one voice, in the middle.");
        s.side = { { "VOICE 1", choice ("harmV1", 96, "First harmony voice: how far above or below your note, in steps of the scale. With two voices it sits on the left.") },
                   { "VOICE 2", harmV2 } };
        harmV2Level = knob ("harmV2Level", "Voice 2", "Level of the second voice.");
        harmWidth = knob ("harmWidth", "Width", "How far apart the two voices sit, left and right (a single voice stays in the middle).");
        s.knobs = { knob ("harmV1Level", "Voice 1", "Level of the first voice."),
                    harmV2Level,
                    harmWidth,
                    knob ("harmGlide", "Glide", "How smoothly the harmony slides from note to note. Short = snappy, long = smooth.") };
    }
    {
        auto& s = section ("DOUBLE", Colours::dbl);
        dblWidth = knob ("dblWidth", "Width", "How far left and right the doubles sit.");
        s.knobs = { knob ("dblAmount", "Double", "Adds two slightly different copies of the voice, like a singer who recorded the part three times. 0 = off."),
                    dblWidth };
    }

    // ---- row 3
    rowStarts.push_back (sections.size());
    {
        auto& s = section ("DELAY", Colours::delay);
        s.power = toggle ("delayOn", "ON", "Delay on/off");
        delaySync = toggle ("delaySync", "SYNC", "Lock the echoes to the song tempo");
        delayDiv = choice ("delayDiv", 92, "Echo spacing in notes (when Sync is on)");
        s.topButtons = { &delaySync->button,
                         &toggle ("delayIntoReverb", "INTO REVERB", "On (normal): the echoes go through the reverb too. Off: delay and "
                                                                    "reverb side by side, both on the dry voice. Clearer echoes.")->button };
        s.top = { delayDiv };
        delayTime = knob ("delayTime", "Time", "Echo time in milliseconds (when Sync is off). About 100 ms = slapback.");
        s.knobs = { delayTime,
                    knob ("delayFeedback", "Feedback", "How many repeats."),
                    knob ("delayTone", "Tone", "How dark each repeat gets. Darker echoes stay behind the voice."),
                    knob ("delayMix", "Mix", "Echo level.") };
    }
    {
        auto& s = section ("REVERB", Colours::reverb);
        s.power = toggle ("reverbOn", "ON", "Reverb on/off");
        s.top = { choice ("reverbType", 92, "Plate: bright and smooth, the classic vocal reverb. Room: small and natural. "
                                            "Hall: big and long. Chamber: warm and dense.") };
        s.knobs = { knob ("reverbSize", "Size", "Size of the space; bigger also rings longer."),
                    knob ("reverbDamping", "Damping", "Higher = darker tail, sits further back."),
                    knob ("reverbWidth", "Width", "Stereo spread of the reverb."),
                    knob ("reverbMix", "Mix", "Reverb level."),
                    knob ("reverbPredelay", "Pre-delay", "A short gap before the reverb starts: keeps the words clear. 20-60 ms is typical.") };
    }
    {
        auto& s = section ("OUT", Colours::out);
        s.top = { choice ("input", 104, "Mono voice: the voice is put in the middle before anything else, so all effects reach "
                                        "both ears even if the mic arrives on one side only. Stereo: keep a stereo source as it is.") };
        s.knobs = { knob ("output", "Output", "Final level") };
        s.vu = true;
    }

    for (auto& s : sections)
    {
        for (auto* k : s.knobs)
            k->slider.setColour (juce::Slider::rotarySliderFillColourId, s.colour);
        if (s.power != nullptr)
            s.power->button.setColour (juce::TextButton::buttonOnColourId, s.colour);
        for (auto* c : s.topButtons)
            c->setColour (juce::TextButton::buttonOnColourId, s.colour);
        for (auto* c : s.top)
            c->box.setColour (juce::ComboBox::textColourId, s.colour.interpolatedWith (juce::Colours::white, 0.25f));
        for (auto& sc : s.side)
            sc.second->box.setColour (juce::ComboBox::textColourId, s.colour.interpolatedWith (juce::Colours::white, 0.25f));
    }
    deessListen->button.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffffd166));

    for (int i = 0; i < VoxChainProcessor::numPresets(); ++i)
        presetBox.addItem (VoxChainProcessor::presetName (i), i + 1);
    presetBox.setSelectedId (proc.currentPreset() + 1, juce::dontSendNotification);
    presetBox.onChange = [this] { proc.loadPreset (presetBox.getSelectedId() - 1); };
    presetBox.setTooltip ("Starting points. Every knob can be changed afterwards.");
    presetBox.setColour (juce::ComboBox::textColourId, Colours::harmony);
    addAndMakeVisible (presetBox);
    plugButton.setClickingTogglesState (false);
    plugButton.onClick = [this] { proc.plug.showMenu (plugButton, [this] { updatePlugButton(); }); };
    addAndMakeVisible (plugButton);
    updatePlugButton();

    setSize (1320, 660);
    addAndMakeVisible (zoom.button);
    zoom.start();
    startTimerHz (30);
}

VoxChainEditor::~VoxChainEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

VoxChainEditor::Knob* VoxChainEditor::knob (const juce::String& paramId, const juce::String& text, const juce::String& tip)
{
    auto k = std::make_unique<Knob>();
    k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, kCellW - 4, 16);
    k->slider.setTooltip (tip);
    k->label.setText (text.toUpperCase(), juce::dontSendNotification);
    k->label.setJustificationType (juce::Justification::centred);
    k->label.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    k->label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (k->slider);
    addAndMakeVisible (k->label);
    k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, paramId, k->slider);
    if (auto* param = proc.apvts.getParameter (paramId))   // double-click returns to the default
        k->slider.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
    knobs.push_back (std::move (k));
    return knobs.back().get();
}

VoxChainEditor::Toggle* VoxChainEditor::toggle (const juce::String& paramId, const juce::String& text, const juce::String& tip)
{
    auto t = std::make_unique<Toggle>();
    t->button.setButtonText (text);
    t->button.setClickingTogglesState (true);
    t->button.setTooltip (tip);
    addAndMakeVisible (t->button);
    t->attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, paramId, t->button);
    toggles.push_back (std::move (t));
    return toggles.back().get();
}

VoxChainEditor::Choice* VoxChainEditor::choice (const juce::String& paramId, int width, const juce::String& tip)
{
    auto c = std::make_unique<Choice>();
    c->width = width;
    if (auto* param = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (paramId)))
        c->box.addItemList (param->choices, 1);
    c->box.setTooltip (tip);
    addAndMakeVisible (c->box);
    c->attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, paramId, c->box);
    choices.push_back (std::move (c));
    return choices.back().get();
}

VoxChainEditor::Section& VoxChainEditor::section (const juce::String& title, juce::Colour colour)
{
    sections.push_back ({});
    sections.back().title = title;
    sections.back().colour = colour;
    return sections.back();
}

// LED buttons grow with their text (ON / SYNC are 64 wide, BEFORE COMP more)
static int buttonWidth (const juce::Component* c)
{
    if (auto* b = dynamic_cast<const juce::TextButton*> (c))
        return juce::jmax (64, b->getButtonText().length() * 8 + 16);
    return 64;
}

int VoxChainEditor::sectionWidth (const Section& s) const
{
    int top = 40 + (int) s.title.length() * 9 + 12;   // badge
    if (s.power != nullptr) top += 50;
    for (auto* b : s.topButtons) top += buttonWidth (b) + 6;
    for (auto* c : s.top) top += c->width + 6;
    int body = (int) s.knobs.size() * kCellW;
    if (! s.side.empty()) body += kSideW;
    if (! s.meters.empty()) body += 10 + (int) s.meters.size() * (kLadderW + 6);
    if (s.vu) body += 2 * kVuW + 10;
    if (s.noteDisplay) body += kNoteW + 10;
    return juce::jmax (top, body + 24);
}

juce::Rectangle<int> VoxChainEditor::meterArea (const Section& s) const
{
    auto r = s.area.reduced (12).withTrimmedTop (kTitleH + 4);
    return r.removeFromRight ((int) s.meters.size() * (kLadderW + 6));
}

juce::Rectangle<int> VoxChainEditor::noteArea (const Section& s) const
{
    auto r = s.area.reduced (12).withTrimmedTop (kTitleH + 10).withTrimmedBottom (10);
    return r.removeFromLeft (kNoteW);
}

juce::Rectangle<int> VoxChainEditor::vuArea (const Section& s) const
{
    auto r = s.area.reduced (12).withTrimmedTop (kTitleH + 6).withTrimmedBottom (6);
    return r.removeFromLeft (2 * kVuW + 6);
}

void VoxChainEditor::layoutSection (Section& s)
{
    // title line: badge on the left; on button, other buttons and choices on the right
    auto title = s.area.reduced (12, 0).withTrimmedTop (9).withHeight (22);
    for (auto it = s.top.rbegin(); it != s.top.rend(); ++it)
    {
        (*it)->box.setBounds (title.removeFromRight ((*it)->width));
        title.removeFromRight (6);
    }
    for (auto it = s.topButtons.rbegin(); it != s.topButtons.rend(); ++it)
    {
        (*it)->setBounds (title.removeFromRight (buttonWidth (*it)));
        title.removeFromRight (6);
    }
    if (s.power != nullptr)
        s.power->button.setBounds (title.removeFromRight (46));

    auto body = s.area.reduced (12).withTrimmedTop (kTitleH + 2);
    if (! s.meters.empty()) body.removeFromRight ((int) s.meters.size() * (kLadderW + 6) + 6);
    if (s.vu) body.removeFromLeft (2 * kVuW + 10);
    if (s.noteDisplay) body.removeFromLeft (kNoteW + 10);
    if (! s.side.empty())
    {
        auto col = body.removeFromLeft (kSideW).withTrimmedRight (12);
        const int each = col.getHeight() / (int) s.side.size();
        for (auto& sc : s.side)
        {
            auto cell = col.removeFromTop (each);
            sc.second->box.setBounds (cell.withSizeKeepingCentre (cell.getWidth(), 24).translated (0, 8));
        }
    }
    // knobs, centred in what is left
    const int kw = (int) s.knobs.size() * kCellW;
    body = body.withSizeKeepingCentre (juce::jmin (body.getWidth(), kw), body.getHeight());
    for (auto* k : s.knobs)
    {
        auto cell = body.removeFromLeft (kCellW);
        k->label.setBounds (cell.removeFromTop (16));
        k->slider.setBounds (cell.withTrimmedTop (2));
    }
}

void VoxChainEditor::resized()
{
    auto area = getLocalBounds().reduced (14);
    auto header = area.removeFromTop (46);
    presetBox.setBounds (header.removeFromRight (230).withSizeKeepingCentre (230, 28));
    header.removeFromRight (12);
    zoom.button.setBounds (header.removeFromRight (86).withSizeKeepingCentre (86, 26));
    header.removeFromRight (8);
    plugButton.setBounds (header.removeFromRight (180).withSizeKeepingCentre (180, 26));
    area.removeFromTop (4);

    const int gap = 10, rows = (int) rowStarts.size();
    const int rowH = (area.getHeight() - gap * (rows - 1)) / rows;
    for (int r = 0; r < rows; ++r)
    {
        const size_t from = rowStarts[(size_t) r], to = r + 1 < rows ? rowStarts[(size_t) r + 1] : sections.size();
        auto row = area.removeFromTop (rowH);
        area.removeFromTop (gap);
        int natural = 0;
        for (size_t i = from; i < to; ++i) natural += sectionWidth (sections[i]);
        const int spare = juce::jmax (0, row.getWidth() - natural - gap * (int) (to - from - 1));
        for (size_t i = from; i < to; ++i)
        {
            // leftover width goes to the bigger modules, so a one-knob module never becomes an empty field
            const int w = i + 1 == to ? row.getWidth() : sectionWidth (sections[i]) + spare * sectionWidth (sections[i]) / juce::jmax (1, natural);
            sections[i].area = row.removeFromLeft (w);
            row.removeFromLeft (gap);
            layoutSection (sections[i]);
        }
    }
    renderBackdrop();
}

// Everything that doesn't move, drawn once: the painting (or a night sky without it), the module plates
// with their screws and badges, the title.
void VoxChainEditor::renderBackdrop()
{
    const int w = getWidth(), h = getHeight();
    backdrop = juce::Image (juce::Image::RGB, juce::jmax (1, w), juce::jmax (1, h), true);
    juce::Graphics g (backdrop);

    if (painting.isValid())
    {
        // cover the window, keep the top (the skull and the sun) in view
        const float scale = juce::jmax ((float) w / (float) painting.getWidth(), (float) h / (float) painting.getHeight());
        const float pw = (float) painting.getWidth() * scale, ph = (float) painting.getHeight() * scale;
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (painting, juce::Rectangle<float> (((float) w - pw) * 0.5f, ((float) h - ph) * 0.25f, pw, ph));
    }
    else
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1d5d66), 0.0f, 0.0f, juce::Colour (0xff050608), 0.0f, (float) h * 0.55f, false));
        g.fillAll();
        juce::Random rnd (7);
        for (int i = 0; i < 260; ++i)
        {
            const float x = rnd.nextFloat() * (float) w, y = rnd.nextFloat() * (float) h, s = rnd.nextFloat() * 1.4f + 0.3f;
            g.setColour (juce::Colours::white.withAlpha (rnd.nextFloat() * 0.6f + 0.2f));
            g.fillEllipse (x, y, s, s);
        }
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffff8a5c).withAlpha (0.55f), (float) w * 0.5f, 30.0f,
                                                 juce::Colour (0x00ff8a5c), (float) w * 0.5f + 160.0f, 30.0f, true));
        g.fillEllipse ((float) w * 0.5f - 160.0f, -130.0f, 320.0f, 320.0f);
    }

    // title, painted straight on the artwork
    g.setFont (juce::Font (juce::FontOptions (30.0f, juce::Font::bold)));
    engraved (g, "VOXCHAIN", { 18.0f, 12.0f, 220.0f, 36.0f }, juce::Justification::centredLeft, Colours::text);
    g.setFont (juce::Font (juce::FontOptions (12.5f, juce::Font::bold)));
    engraved (g, "VOCAL CHANNEL STRIP", { 200.0f, 22.0f, 200.0f, 20.0f }, juce::Justification::centredLeft, Colours::clean);

    int screw = 0;
    for (auto& s : sections)
    {
        const auto r = s.area.toFloat();
        // shadow, then a smoked plate the painting shows through
        for (int i = 6; i >= 1; --i)
        {
            g.setColour (juce::Colours::black.withAlpha (0.07f));
            g.fillRoundedRectangle (r.expanded ((float) i * 0.6f).translated (0.0f, (float) i * 0.7f), 7.0f);
        }
        g.setGradientFill (juce::ColourGradient (juce::Colour (0x8a181b20), 0.0f, r.getY(), juce::Colour (0xa608090b), 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (juce::Colours::white.withAlpha (0.16f));   // bevel: light top edge, dark outline
        g.drawLine (r.getX() + 6.0f, r.getY() + 0.5f, r.getRight() - 6.0f, r.getY() + 0.5f, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.8f));
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        g.setColour (s.colour.withAlpha (0.65f));
        g.fillRect (r.getX() + 1.0f, r.getY() + 3.0f, 2.0f, r.getHeight() - 6.0f);   // colour edge on the left

        for (auto p : { r.getTopLeft() + juce::Point<float> (7.0f, 7.0f), r.getTopRight() + juce::Point<float> (-7.0f, 7.0f),
                        r.getBottomLeft() + juce::Point<float> (7.0f, -7.0f), r.getBottomRight() + juce::Point<float> (-7.0f, -7.0f) })
            drawScrew (g, p, 3.6f, (float) (screw++ * 37 % 180) * 0.0174533f);

        // enamel badge with the module's name
        g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        const float bw = (float) s.title.length() * 8.6f + 16.0f;
        const juce::Rectangle<float> badge (r.getX() + 18.0f, r.getY() + 9.0f, bw, 20.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillRoundedRectangle (badge.translated (0.0f, 1.5f), 3.0f);
        g.setGradientFill (juce::ColourGradient (s.colour.brighter (0.25f), 0.0f, badge.getY(), s.colour.darker (0.35f), 0.0f, badge.getBottom(), false));
        g.fillRoundedRectangle (badge, 3.0f);
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.drawHorizontalLine ((int) badge.getY() + 1, badge.getX() + 2.0f, badge.getRight() - 2.0f);
        g.setColour (juce::Colour (0xff121316));
        g.drawText (s.title, badge, juce::Justification::centred, false);

        g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
        for (auto& sc : s.side)
            engraved (g, sc.first, sc.second->box.getBounds().toFloat().translated (0.0f, -17.0f).withHeight (14.0f),
                      juce::Justification::centredLeft, Colours::text);
    }
}

void VoxChainEditor::updatePlugButton()
{
    const auto text = proc.plug.buttonText();
    if (plugButton.getButtonText() != text) plugButton.setButtonText (text);
    plugButton.setToggleState (proc.plug.isLoaded() && proc.plug.isOn(), juce::dontSendNotification);
    juce::String tip = proc.plug.isLoaded() ? "Click: open it, move it, turn it off, swap or remove it"
                                            : "Load a VST3 plugin before or after the vocal chain: tape, an outboard compressor, a TONE3000 capture ...";
    if (proc.plug.isLoaded() && proc.plug.latencySamples() > 0)
        tip << ". It delays the sound by " << proc.plug.latencySamples() << " samples (the host makes up for it)";
    if (plugButton.getTooltip() != tip) plugButton.setTooltip (tip);
}

void VoxChainEditor::timerCallback()
{
    updatePlugButton();
    auto& m = proc.meters();
    const float now[kNumMeters] {
        vox::gainToDb (vox::Meters::take (m.in)), vox::gainToDb (vox::Meters::take (m.out)),
        vox::Meters::take (m.levelGr), vox::Meters::take (m.compGr), vox::Meters::take (m.deessGr) };
    for (int i = 0; i < kNumMeters; ++i)
    {
        const float fall = i <= mOut ? 1.2f : 0.8f;   // dB per frame: jump up at once, fall back gently
        meterValues[i] = juce::jmax (now[i], meterValues[i] - fall);
    }
    tuneSung = m.tuneSung.load (std::memory_order_relaxed);
    tuneTarget = m.tuneTarget.load (std::memory_order_relaxed);
    for (int i = 0; i < 2; ++i)   // VU needles: a little mass, so they swing rather than jump
        needle[i] += (juce::jmax (-60.0f, meterValues[i]) - needle[i]) * 0.35f;

    // dim what is off or has no effect right now
    for (auto& s : sections)
    {
        const bool on = s.power == nullptr || s.power->button.getToggleState();
        for (auto* k : s.knobs) k->slider.setAlpha (on ? 1.0f : 0.4f);
        for (auto* c : s.top) c->box.setAlpha (on ? 1.0f : 0.4f);
        for (auto& sc : s.side) sc.second->box.setAlpha (on ? 1.0f : 0.4f);
        for (auto* c : s.topButtons) c->setAlpha (on ? 1.0f : 0.5f);
    }
    auto raw = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    if (delaySync->button.getToggleState()) delayTime->slider.setAlpha (0.4f); else delayDiv->box.setAlpha (0.4f);
    if (raw ("satDrive") < 0.001f) satStyle->box.setAlpha (0.4f);
    if (raw ("dblAmount") < 0.001f) dblWidth->slider.setAlpha (0.4f);
    if ((int) raw ("harmV2") == 0) harmV2Level->slider.setAlpha (0.4f);
    if ((int) raw ("harmV1") == 0 || (int) raw ("harmV2") == 0) harmWidth->slider.setAlpha (0.4f);   // one voice: centred
    // Key and Scale sit in TUNE but serve Harmony too
    const bool keyUsed = raw ("tuneOn") > 0.5f || harmOn->button.getToggleState();
    harmKey->box.setAlpha (keyUsed ? 1.0f : 0.4f);
    harmScale->box.setAlpha (keyUsed ? 1.0f : 0.4f);
    if ((int) raw ("harmScale") == 12) harmKey->box.setAlpha (0.4f);   // chromatic: any key

    if (presetBox.getSelectedId() != proc.currentPreset() + 1)
        presetBox.setSelectedId (proc.currentPreset() + 1, juce::dontSendNotification);

    for (auto& s : sections)
        if (! s.meters.empty() || s.vu || s.noteDisplay)
            repaint (s.area);
}

void VoxChainEditor::drawLadder (juce::Graphics& g, juce::Rectangle<int> r, int meter, juce::Colour colour)
{
    static const char* names[kNumMeters] { "IN", "OUT", "LVL", "COMP", "S" };
    auto label = r.removeFromBottom (14).toFloat();
    g.setFont (juce::Font (juce::FontOptions (9.0f, juce::Font::bold)));
    engraved (g, names[meter], label.expanded (8.0f, 0.0f), juce::Justification::centred, Colours::dimText);

    // a column of LEDs: gain reduction lights from the top down, 0..20 dB
    auto bar = r.toFloat().reduced (0.0f, 2.0f);
    g.setColour (Colours::lcd);
    g.fillRoundedRectangle (bar, 2.5f);
    g.setColour (juce::Colours::white.withAlpha (0.1f));
    g.drawRoundedRectangle (bar, 2.5f, 0.8f);
    const int n = 14;
    const float seg = (bar.getHeight() - 4.0f) / (float) n;
    const float v = meterValues[meter];
    for (int i = 0; i < n; ++i)
    {
        const bool lit = v > (float) i * 20.0f / (float) n + 0.25f;
        const juce::Rectangle<float> led (bar.getX() + 3.0f, bar.getY() + 2.0f + (float) i * seg + 1.0f, bar.getWidth() - 6.0f, seg - 2.0f);
        g.setColour (lit ? colour : colour.withAlpha (0.12f));
        g.fillRoundedRectangle (led, 1.0f);
    }
}

void VoxChainEditor::drawVu (juce::Graphics& g, juce::Rectangle<float> r, float db, const juce::String& name)
{
    // bezel
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.fillRoundedRectangle (r.translated (0.0f, 2.0f), 5.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4a4e55), 0.0f, r.getY(), juce::Colour (0xff15171a), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, 5.0f);
    // face, warm like an old meter lit from behind
    const auto face = r.reduced (5.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff6e6bc), face.getCentreX(), face.getY(), juce::Colour (0xffcdb47e), face.getCentreX(), face.getBottom(), false));
    g.fillRoundedRectangle (face, 3.0f);

    const juce::Point<float> pivot (face.getCentreX(), face.getBottom() + face.getHeight() * 0.18f);
    const float len = face.getHeight() * 0.98f;
    // like a real meter the scale is not linear in dB: the top end gets the room, the quiet end bunches up
    auto angleFor = [] (float d)
    {
        auto pos = [] (float x) { return std::pow (10.0f, x / 40.0f); };
        return juce::jmap (pos (juce::jlimit (-40.0f, 3.0f, d)), pos (-40.0f), pos (3.0f), -0.82f, 0.82f);
    };

    g.saveState();
    g.reduceClipRegion (face.toNearestInt());
    // red zone, scale and numbers
    juce::Path red;
    red.addCentredArc (pivot.x, pivot.y, len * 0.86f, len * 0.86f, 0.0f, angleFor (-6.0f), angleFor (3.0f), true);
    g.setColour (juce::Colour (0xffc4302b));
    g.strokePath (red, juce::PathStrokeType (3.0f));
    g.setFont (juce::Font (juce::FontOptions (8.5f, juce::Font::bold)));
    for (int d : { -40, -30, -20, -15, -10, -6, -3, 0, 3 })
    {
        const float a = angleFor ((float) d);
        const auto p1 = pivot.getPointOnCircumference (len * 0.8f, a), p2 = pivot.getPointOnCircumference (len * 0.9f, a);
        g.setColour (d > -6 ? juce::Colour (0xffb0201c) : juce::Colour (0xff2a2418));
        g.drawLine ({ p1, p2 }, 1.2f);
        if (d == -20 || d == -10 || d == -6 || d == -3 || d == 0 || d == 3)
        {
            const auto t = pivot.getPointOnCircumference (len * 0.7f, a);
            g.drawText (d > 0 ? "+" + juce::String (d) : juce::String (d), juce::Rectangle<float> (20.0f, 10.0f).withCentre (t), juce::Justification::centred, false);
        }
    }
    g.setColour (juce::Colour (0xff2a2418));
    g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    g.drawText (name, face.withTrimmedTop (face.getHeight() * 0.5f).withTrimmedBottom (4.0f), juce::Justification::centredBottom, false);
    // needle
    const float a = angleFor (db);
    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.drawLine ({ pivot.translated (2.0f, 1.0f), pivot.getPointOnCircumference (len * 0.92f, a).translated (2.0f, 1.0f) }, 1.4f);
    g.setColour (juce::Colour (0xff1a1410));
    g.drawLine ({ pivot, pivot.getPointOnCircumference (len * 0.92f, a) }, 1.4f);
    g.restoreState();

    // glass
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.28f), face.getX(), face.getY(),
                                             juce::Colours::white.withAlpha (0.0f), face.getX(), face.getCentreY(), false));
    g.fillRoundedRectangle (face.withHeight (face.getHeight() * 0.45f), 3.0f);
}

// LCD: the note the voice is tuned to, big, and a bar showing how far off it was sung (-50..+50 cents)
void VoxChainEditor::drawNoteDisplay (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
{
    g.setColour (Colours::lcd);
    g.fillRoundedRectangle (r, 4.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.7f), 0.0f, r.getY(), juce::Colours::transparentBlack, 0.0f, r.getY() + 8.0f, false));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.drawRoundedRectangle (r, 4.0f, 1.0f);

    const bool on = proc.apvts.getRawParameterValue ("tuneOn")->load() > 0.5f;
    const bool heard = on && tuneSung >= 0.0f && tuneTarget >= 0.0f;
    auto inner = r.reduced (8.0f, 6.0f);
    auto bar = inner.removeFromBottom (14.0f);
    const int follow = on ? (int) proc.apvts.getRawParameterValue ("tuneFollow")->load() : 0;
    if (follow > 0)
    {
        // the notes heard on the other track (or a hint when nothing arrives)
        static const char* pcs[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int mask = proc.meters().followMask.load (std::memory_order_relaxed);
        juce::String heardNotes;
        for (int pc = 0; pc < 12; ++pc)
            if (mask & (1 << pc)) heardNotes << (heardNotes.isEmpty() ? "" : " ") << pcs[pc];
        g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        g.setColour (colour.withAlpha (heardNotes.isEmpty() ? 0.5f : 0.9f));
        g.drawText (heardNotes.isEmpty() ? "NOTHING ON 3/4" : heardNotes, inner.removeFromTop (12.0f), juce::Justification::centred, false);
    }
    static const char* names[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int note = juce::roundToInt (tuneTarget);
    const juce::String text = ! on ? "OFF" : heard ? juce::String (names[(note % 12 + 12) % 12]) + juce::String (note / 12 - 1) : "--";
    g.setFont (juce::Font (juce::FontOptions (30.0f, juce::Font::bold)));
    g.setColour (colour.withAlpha (on ? 0.25f : 0.1f));
    g.drawText (text, inner.translated (0.0f, 1.0f), juce::Justification::centred, false);
    g.setColour (on ? colour : colour.withAlpha (0.35f));
    g.drawText (text, inner, juce::Justification::centred, false);

    // cents bar: centre = in tune; the marker shows how far off the voice was before correction
    g.setColour (juce::Colours::white.withAlpha (0.15f));
    g.fillRoundedRectangle (bar.withSizeKeepingCentre (bar.getWidth(), 3.0f), 1.5f);
    for (float c : { -50.0f, -25.0f, 0.0f, 25.0f, 50.0f })
    {
        const float x = bar.getX() + (c + 50.0f) / 100.0f * bar.getWidth();
        g.fillRect (x - 0.5f, bar.getCentreY() - (fcmp::isZero (c) ? 6.0f : 3.0f), 1.0f, fcmp::isZero (c) ? 12.0f : 6.0f);
    }
    if (heard)
    {
        const float cents = juce::jlimit (-50.0f, 50.0f, (tuneSung - tuneTarget) * 100.0f);
        const float x = bar.getX() + (cents + 50.0f) / 100.0f * bar.getWidth();
        g.setColour (std::abs (cents) < 10.0f ? Colours::reverb : colour);
        g.fillEllipse (x - 4.0f, bar.getCentreY() - 4.0f, 8.0f, 8.0f);
    }
}

void VoxChainEditor::paint (juce::Graphics& g)
{
    if (backdrop.isValid())
        g.drawImageAt (backdrop, 0, 0);
    else
        g.fillAll (Colours::bg);

    for (auto& s : sections)
    {
        if (! s.meters.empty())
        {
            auto meters = meterArea (s);
            for (int m : s.meters)
                drawLadder (g, meters.removeFromLeft (kLadderW + 6).withTrimmedRight (6).withTrimmedBottom (2), m, s.colour);
        }
        if (s.noteDisplay)
            drawNoteDisplay (g, noteArea (s).toFloat(), s.colour);
        if (s.vu)
        {
            auto r = vuArea (s).toFloat();
            const float vh = juce::jmin (r.getHeight(), 92.0f);
            r = r.withSizeKeepingCentre (r.getWidth(), vh);
            drawVu (g, r.removeFromLeft ((float) kVuW).reduced (2.0f, 0.0f), needle[0], "IN");
            r.removeFromLeft (6.0f);
            drawVu (g, r.removeFromLeft ((float) kVuW).reduced (2.0f, 0.0f), needle[1], "OUT");
        }
    }
}
