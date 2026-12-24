#pragma once
#include "../../common/FloatCmp.h"
// The 32 pads as a 3D drum kit you can play with the mouse. The model is PercForge/model/drumkit.obj (+ .mtl),
// built into the plugin and rendered by Kit3D.h. Its objects are matched to pads by name (kPieces below):
//   Kick 0, Snare 1 (+ 2 rimshot = near rim, 3 cross-stick = far rim), Tom1 7 (+16 rim), Tom2 8 (+17), Tom3 /
//   FloorTom 9 (+18), FloorTom2 / Tom4 30 (+31), HiHat 4 closed (middle), 19 half-open (ring), 6 open (edge),
//   Crash1 10 / Crash2 11 (right-click: chokes 21 / 22), Crash3 24, Ride 12 bow, 13 bell, 23 edge, China 14,
//   Splash 15, Splash2 25, Stack 26 (+ StackBottom), Cowbell 27, Tambourine 28. Stands and other parts play nothing.
// The model came from Blender with the core kit; tools/add_kit_parts.py adds the rest (copies of its own crash and
// floor tom, a built cowbell and tambourine), so every pad has a part.
// Pads with no part in the model (and the pedals: 5 hi-hat pedal, 20 foot splash, 29 kick 2) are small buttons
// along the bottom; adding a part with one of those names to the model replaces its button.
// Hitting nearer the middle of a drum or cymbal plays harder, like a real head.
// Left-click plays. Drag on empty space turns the kit, right / middle / shift drag moves it, the wheel comes closer;
// double-click on empty space goes back to the starting view. A right-click without dragging plays the right-click
// sound (the crash chokes).
// The kit is rendered into an image (again when the size or the view changes); hits, selection, hover and names
// are drawn over it every frame, as outlines projected from the heads.
// A drummer (Drummer.h, the "Drummer" button) plays every hit the plugin makes: only the box around them is drawn
// again while they move (60 times a second, until they settle), into the kit using the kit image's depth.
// What is hit moves like a cartoon (KitMotion.h): those parts are drawn with the drummer, the rest once.
// "Multicam" splits the view into four fixed close-ups (Drummer::closeUps: feet, toms, snare, hi-hat), each with its
// own kit image. A state property (kitMulticam).

#include <optional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "DrumEngine.h"
#include "Kit3D.h"
#include "Drummer.h"
#include "KitMotion.h"
#include "Konnakol.h"
#include "PercModel.h"

namespace kitview
{
    enum Kind { Drum, Snare, Kick, Cymbal, Ride, Hat, Other };
    struct Spec { const char* object; Kind kind; int pad, pad2 = -1, pad3 = -1; };
    inline constexpr Spec kPieces[] {
        { "Kick", Kick, 0 },              { "Snare", Snare, 1, 2, 3 },
        { "Tom1", Drum, 7, 16 },          { "Tom2", Drum, 8, 17 },
        { "Tom3", Drum, 9, 18 },          { "FloorTom", Drum, 9, 18 },
        { "Tom4", Drum, 30, 31 },         { "FloorTom2", Drum, 30, 31 },
        { "HiHat", Hat, 4, 19, 6 },       { "HiHatBottom", Hat, 4, 19, 6 },
        { "Ride", Ride, 12, 13, 23 },
        { "Crash1", Cymbal, 10, 21 },     { "Crash2", Cymbal, 11, 22 },     { "Crash3", Cymbal, 24 },
        { "Splash", Cymbal, 15 },         { "Splash2", Cymbal, 25 },
        { "China", Cymbal, 14 },          { "Stack", Cymbal, 26 },          { "StackBottom", Cymbal, 26 },
        { "Cowbell", Other, 27 },         { "Tambourine", Other, 28 },
    };
}

class DrumKitView : public juce::Component, private juce::Timer
{
public:
    std::function<void (int pad, float velocity01)> onHit;
    std::function<void (bool shown)> onDrummerShown;
    std::function<void()> onViewChanged;   // Multicam was switched
    std::function<void()> onPlay;          // the Play button: start or stop the groove
    std::function<void (bool shown)> on3dShown;   // the 3D button: the kit drawn in 3D, or flat pads (nothing rendered)
    void setPlaying (bool on) { playButton.setButtonText (on ? "Stop" : "Play groove"); }

    // konnakol: the syllables around now (dt = seconds from now, < 0 = just said), drawn flat over the bottom of the
    // kit in three rows (Ta / the k sounds / the low ones), the one being said now lit
    struct SayItem { float dt; const char* text; };
    void setSayLine (std::vector<SayItem> items)
    {
        if (items.empty() && sayLine.empty()) return;
        sayLine = std::move (items);
        sayLineAt = now();
        repaint (sayStrip().expanded (2));
    }

    DrumKitView()
    {
        model = baseMesh();
        const auto& m = mesh();
        for (const auto& spec : kPieces)
        {
            for (size_t o = 0; o < m.objs.size(); ++o)
                if (nameMatches (m.objs[o].name, spec.object))
                {
                    Piece p { spec, (int) o, m.objs[o].playDisk (spec.kind == Kick) };
                    p.zones = ! juce::String (spec.object).containsIgnoreCase ("bottom");
                    pieces.push_back (p);
                }
        }
        objectPiece.assign (m.objs.size(), -1);
        for (size_t i = 0; i < pieces.size(); ++i)
            if (objectPiece[(size_t) pieces[i].obj] < 0) objectPiece[(size_t) pieces[i].obj] = (int) i;
        playable.assign (m.objs.size(), false);
        for (size_t o = 0; o < m.objs.size(); ++o) playable[o] = objectPiece[o] >= 0;
        for (int pad : kButtonPads)
            if (! inModel (pad)) buttons.push_back ({ pad, {} });

        static_assert ((int) kitview::Hat == (int) perc3d::Drummer::Hat && (int) kitview::Other == (int) perc3d::Drummer::Other);
        static_assert ((int) kitview::Cymbal == (int) perc3d::KitMotion::Cymbal && (int) kitview::Other == (int) perc3d::KitMotion::Other);
        aimDrummer();
        drummer.update (now());
        drummerButton.setClickingTogglesState (true);
        drummerButton.setColour (juce::TextButton::buttonOnColourId, teal);
        drummerButton.setToggleState (true, juce::dontSendNotification);
        drummerButton.setTooltip ("Show a drummer who plays along with everything the kit plays");
        drummerButton.onClick = [this]
        {
            setDrummerShown (drummerButton.getToggleState());
            if (onDrummerShown) onDrummerShown (showDrummer);
        };
        addAndMakeVisible (drummerButton);
        shots = drummer.closeUps (m);
        auto toggle = [this] (juce::TextButton& b, const char* tip, std::function<void()> click)
        {
            b.setClickingTogglesState (true);
            b.setColour (juce::TextButton::buttonOnColourId, teal);
            b.setTooltip (tip);
            b.onClick = std::move (click);
            addAndMakeVisible (b);
        };
        // play / stop the groove (the Grooves page's current one) from here, to watch the drummer
        playButton.setColour (juce::TextButton::buttonColourId, accent.darker (0.3f));
        playButton.setTooltip ("Play the groove from the Grooves page on this kit (click again to stop)");
        playButton.onClick = [this] { if (onPlay) onPlay(); };
        addAndMakeVisible (playButton);
        toggle (multicamButton, "Four cameras: the feet, the toms, the snare and the hi-hat (off: one camera you can turn)", [this]
        {
            setMulticam (multicamButton.getToggleState());
            if (onViewChanged) onViewChanged();
        });
        // the camera: yours (drag / pan / zoom), or one that moves by itself
        camButton.setColour (juce::TextButton::buttonOnColourId, teal);
        camButton.setTooltip ("The camera: yours (drag = turn, right-drag or shift-drag = move, wheel = closer / further, "
                              "double-click = back), or one that moves by itself: round the kit, on the face, far away, or a director "
                              "who cuts to the action");
        camButton.onClick = [this] { cameraMenu(); };
        addAndMakeVisible (camButton);
        // what is drawn over the kit: the names, and the highlights (hits light up, the chosen drum is outlined)
        toggle (namesButton, "Write the name of each drum and cymbal on the kit", [this]
        {
            setOverlays (namesButton.getToggleState(), hitsButton.getToggleState());
            if (onViewChanged) onViewChanged();
        });
        toggle (hitsButton, "Light up each drum as it is hit, and outline the one you picked", [this]
        {
            setOverlays (namesButton.getToggleState(), hitsButton.getToggleState());
            if (onViewChanged) onViewChanged();
        });
        namesButton.setToggleState (true, juce::dontSendNotification);
        hitsButton.setToggleState (true, juce::dontSendNotification);
        // konnakol: the syllables in a strip over the kit (and the Say lane), and a voice saying them
        toggle (konnakolButton, "Konnakol: the South Indian rhythm syllables (Ta Ka Di Mi ...) of the groove, in a strip over the kit "
                                "and a Say lane under the notes", [this]
        {
            speakButton.setVisible (konnakolButton.getToggleState());
            if (onKonnakol) onKonnakol (konnakolButton.getToggleState(), speakButton.getToggleState());
        });
        toggle (speakButton, "A voice says the syllables with the groove", [this]
        {
            if (onKonnakol) onKonnakol (konnakolButton.getToggleState(), speakButton.getToggleState());
        });
        toggle (view3dButton, "Draw the kit in 3D with the drummer (off: flat pads, nothing is drawn or animated, saves the computer's work)", [this]
        {
            set3dShown (view3dButton.getToggleState());
            if (on3dShown) on3dShown (show3d);
        });
        view3dButton.setToggleState (true, juce::dontSendNotification);
        views.resize (1);
    }

    // konnakol shown / said (from the saved settings); the buttons tell the editor through onKonnakol
    std::function<void (bool shown, bool aloud)> onKonnakol;
    void setKonnakol (bool shown, bool aloud)
    {
        konnakolButton.setToggleState (shown, juce::dontSendNotification);
        speakButton.setToggleState (aloud, juce::dontSendNotification);
        speakButton.setVisible (shown);
    }
    bool is3dShown() const { return show3d; }
    // 3D off: the rendered images are let go, the animation timer stops and hits only flash the flat pads
    void set3dShown (bool on)
    {
        view3dButton.setToggleState (on, juce::dontSendNotification);
        if (on == show3d) return;
        show3d = on;
        for (auto* b : { &drummerButton, &multicamButton, &namesButton, &hitsButton, &camButton }) b->setVisible (on);
        speakButton.setVisible (konnakolButton.getToggleState());
        stopTimer();
        for (auto& v : views)
        {
            v.cache = {}; v.layer = {}; v.layerAll = true;
            v.depth.clear(); v.depth.shrink_to_fit();
            v.boxes.clear(); v.dirty = {}; v.dirtyBoxes.clear();
        }
        scene = {};
        hover = -1;
        if (on && showDrummer) drummer.update (now());
        if (on && (showDrummer || (camMode != CamMode::free && ! multicam))) startTimerHz (60);
        resized();
        repaint();
    }
    ~DrumKitView() override { stopTimer(); }

    // a pad sounded (from the editor's timer): the drummer plays it
    void strike (int pad, float velocity)
    {
        if (! show3d) return;   // flat pads: the flash is all
        bool hit = false;
        for (const auto& p : pieces)
            if (p.zones && (p.spec.pad == pad || p.spec.pad2 == pad || p.spec.pad3 == pad) && motion.moves (p.obj))
            {
                if (! motion.moving()) motion.update (now());   // no jump: the springs start from now
                motion.strike (p.obj, velocity, ++hitCount * 2654435761u);
                hit = true;
            }
        if (showDrummer) drummer.strike (pad, velocity, now());
        if (camMode != CamMode::free) heardStrike (pad, velocity);
        if ((hit || showDrummer) && ! isTimerRunning()) startTimerHz (60);
    }
    void setHatPedal (float v) { drummer.setHatPedal (v); }
    // the kicks coming up (seconds from now, sorted), from the Grooves preview
    void expectKicks (const std::vector<double>& fromNow)
    {
        if (! show3d || (fromNow.empty() && ! expecting)) return;
        expecting = ! fromNow.empty();
        drummer.expectKicks (now(), fromNow.data(), (int) fromNow.size());
        if (expecting && showDrummer && ! isTimerRunning()) startTimerHz (60);
    }
    void setDrummerShown (bool on)
    {
        drummerButton.setToggleState (on, juce::dontSendNotification);
        if (on == showDrummer) return;
        showDrummer = on;
        for (auto& v : views) v.layerAll = true;
        if (on && show3d) { drummer.update (now()); startTimerHz (60); }
        repaint();
    }
    bool namesShown() const { return showNames; }
    bool hitsShown() const { return showHits; }
    void setOverlays (bool names, bool hits)
    {
        namesButton.setToggleState (names, juce::dontSendNotification);
        hitsButton.setToggleState (hits, juce::dontSendNotification);
        if (names == showNames && hits == showHits) return;
        showNames = names;
        showHits = hits;
        repaint();
    }
    // the camera: 0 = yours, 1 = round the kit, 2 = the face, 3 = far, 4 = the director (cuts to the action)
    int cameraMode() const { return (int) camMode; }
    bool cameraShakes() const { return shakeOn; }
    void setCamera (int mode, bool shakeOnHits)
    {
        shakeOn = shakeOnHits;
        camMode = (CamMode) juce::jlimit (0, 4, mode);
        camButton.setToggleState (camMode != CamMode::free, juce::dontSendNotification);
        camT = now();
        shotStart = -10.0;
        if (! show3d) return;
        if (camMode != CamMode::free && ! multicam) startTimerHz (60);
        else { views[0].cache = {}; repaint(); }   // a sharp picture again
    }
    bool isMulticam() const { return multicam; }
    void setMulticam (bool on)
    {
        multicamButton.setToggleState (on, juce::dontSendNotification);
        if (on == multicam) return;
        multicam = on;
        views.clear();
        views.resize (on ? shots.size() : 1);
        resized();
        if (! on && camMode != CamMode::free) startTimerHz (60);   // the moving camera goes on
        repaint();
    }

    void setPadInfo (int pad, const juce::String& name, const juce::String& note, bool samples)
    {
        auto& p = info[(size_t) pad];
        if (p.name == name && p.note == note && p.samples == samples)
            return;
        p = { name, note, samples };
        repaint();
    }
    void setSelected (int pad)  { if (pad != selected) { selected = pad; repaint(); } }
    void setLearning (int pad)  { if (pad != learning) { learning = pad; repaint(); } }
    void flash (int pad)        { flashLevel[(size_t) pad] = 1.0f; repaint(); }

    // called by the editor's timer (30 Hz): lets flashes fade, and renders the sharp image once a drag has stopped
    void tick()
    {
        bool any = false;
        for (auto& f : flashLevel)
            if (f > 0.0f) { f = juce::jmax (0.0f, f - 0.12f); any = true; }
        for (auto& v : views)
            if (! drafting() && v.cacheDraft) { v.cache = {}; any = true; }
        if (! sayLine.empty() && now() - sayLineAt > 0.3) { sayLine.clear(); repaint (sayStrip().expanded (2)); }   // the groove stopped
        if (any) repaint();
    }

    void paint (juce::Graphics& g) override
    {
        if (! show3d) { drawFlat (g); drawSayStrip (g); return; }
        const float px = g.getInternalContext().getPhysicalPixelScaleFactor();
        for (auto& v : views)
        {
            if (! g.clipRegionIntersects (v.area)) continue;
            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (v.area);
            if (! v.cache.isValid() || std::abs (px - v.cacheScale) > 0.01f)
                renderCache (v, px);
            if (! multicam) drawFloorShadow (g, v.cam);
            g.drawImage (v.cache, v.area.toFloat());
            if (v.layerAll || ! v.dirty.isEmpty())
            {
                const bool animating = isTimerRunning();
                renderLayer (v);
                if (&v == &views.front() && animating && fps.tick (now())) repaint (fpsArea());
            }
            if (v.layer.isValid()) g.drawImage (v.layer, v.area.toFloat());
            if (showHits) drawOverlays (g, v.cam);
            else if (hover >= 0) outline (g, v.cam, hover, juce::Colours::white.withAlpha (0.65f), 2.0f);   // still shows what a click plays
            if (multicam)
            {
                g.setColour (juce::Colours::black.withAlpha (0.55f));
                g.drawRect (v.area, 1);
                g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
                g.setColour (juce::Colours::white.withAlpha (0.8f));
                g.drawText (v.title, v.area.reduced (8, 5), juce::Justification::topLeft);
            }
        }
        drawButtons (g);
        if (! multicam && showNames) drawLabels (g, views[0].cam);
        drawSayStrip (g);
        drawHoverName (g);
        if (const float f = fps.fps (now()); f >= 0.5f && g.clipRegionIntersects (fpsArea()))   // while the drummer moves
        {
            g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
            g.setColour (juce::Colours::white.withAlpha (0.55f));
            g.drawText (juce::String (juce::roundToInt (f)) + " fps", fpsArea(), juce::Justification::bottomLeft);
        }
    }
    juce::Rectangle<int> fpsArea() const { return { kitArea.getX() + 6, kitArea.getBottom() - 20, 64, 16 }; }
    perc3d::FpsMeter fps;   // frames the drummer / the moving kit are drawn at

    void resized() override
    {
        auto r = getLocalBounds();
        buttonArea = buttons.empty() || ! show3d ? juce::Rectangle<int>() : r.removeFromBottom (kButtonH);
        kitArea = r;
        layoutFlat();
        drummerButton.setBounds (kitArea.getRight() - 86, kitArea.getY() + 4, 82, 22);
        multicamButton.setBounds (drummerButton.getBounds().translated (0, 26));
        namesButton.setBounds (multicamButton.getBounds().translated (0, 26));
        hitsButton.setBounds (namesButton.getBounds().translated (0, 26));
        camButton.setBounds (hitsButton.getBounds().translated (0, 26));
        // konnakol stays with 3D off too (the strip is drawn over the flat pads): under the camera, or at the top
        konnakolButton.setBounds (show3d ? camButton.getBounds().translated (0, 26) : drummerButton.getBounds());
        speakButton.setBounds (konnakolButton.getBounds().translated (0, 26));
        playButton.setBounds (kitArea.getX() + 4, kitArea.getY() + 4, 96, 26);
        view3dButton.setBounds (kitArea.getX() + 104, kitArea.getY() + 4, 40, 26);
        // the starting view framed in the kit area; turning and zooming keep this scale and centre
        const bool wasHome = ! camInit || sameState (mine, home);
        home = homeState();
        if (wasHome) mine = home;
        if (! camInit) { camNow = home; camInit = true; }
        if (camMode == CamMode::free) camNow = mine;
        if (multicam)
        {
            // 2 x 2 close-ups, their cameras in this component's pixels
            const int hw = kitArea.getWidth() / 2, hh = kitArea.getHeight() / 2;
            for (size_t i = 0; i < views.size(); ++i)
            {
                auto& v = views[i];
                v.area = { kitArea.getX() + (int) (i % 2) * hw, kitArea.getY() + (int) (i / 2) * hh,
                           i % 2 == 0 ? hw : kitArea.getWidth() - hw, i / 2 == 0 ? hh : kitArea.getHeight() - hh };
                v.title = shots[i].name;
                v.cam = perc3d::Drummer::shotCamera (shots[i], (float) v.area.getWidth(), (float) v.area.getHeight());
                v.cam.cx += (float) v.area.getX();
                v.cam.cy += (float) v.area.getY();
                v.cache = {};
            }
        }
        else
        {
            views[0].area = kitArea;
            views[0].cache = {};
        }
        updateCamera();
        layoutButtons();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        downPos = e.position;
        moved = false;
        dragOrbit = false;
        if (e.mods.isLeftButtonDown() && ! e.mods.isPopupMenu())
        {
            const auto h = pickAt (e.position, false);
            if (h.pad >= 0) { if (onHit) onHit (h.pad, h.velocity); return; }
            dragOrbit = kitArea.contains (e.position.toInt());   // empty space: turn the kit
            return;
        }
        dragOrbit = true;   // right / middle: move on drag, play on release (the close-ups don't move)
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragOrbit || ! show3d) return;
        if (! moved && e.position.getDistanceFrom (downPos) < 4.0f) return;
        moved = true;
        if (multicam) return;
        dragging = true;
        takeCamera();
        const auto d = e.position - lastDrag (e);
        if (e.mods.isRightButtonDown() || e.mods.isMiddleButtonDown() || e.mods.isShiftDown())
        {
            // move: the point under the mouse follows it
            const float k = mine.dist / juce::jmax (1.0f, mine.f);
            mine.target = mine.target - cam.right * (d.x * k) + cam.up * (d.y * k);
        }
        else
        {
            mine.yaw -= d.x * 0.008f;
            mine.pitch = juce::jlimit (-0.25f, 1.5f, mine.pitch + d.y * 0.006f);
        }
        camNow = mine;
        updateCamera();
        views[0].cache = {};
        repaint();
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (dragging) { dragging = false; views[0].cache = {}; repaint(); }
        else if (dragOrbit && ! moved && (e.mods.isPopupMenu() || e.mods.isRightButtonDown()))
            if (const auto h = pickAt (e.position, true); h.pad >= 0 && onHit)   // a right-click: the chokes
                onHit (h.pad, h.velocity);
        dragOrbit = false;
        lastPos.reset();
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (multicam || ! show3d || pickAt (e.position, false).pad >= 0) return;
        takeCamera();
        mine = home;
        camNow = mine;
        updateCamera();
        views[0].cache = {};
        repaint();
    }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        if (multicam || ! show3d) return;
        takeCamera();
        // closer / further (the camera moves, so the face can fill the view)
        mine.dist = juce::jlimit (home.dist * 0.06f, home.dist * 3.0f, mine.dist * std::exp (-w.deltaY * 0.6f));
        camNow = mine;
        updateCamera();
        views[0].cache = {};
        repaint();
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        const int pad = pickAt (e.position, e.mods.isPopupMenu()).pad;
        if (pad != hover) { hover = pad; repaint(); }
    }
    void mouseExit (const juce::MouseEvent&) override { if (hover >= 0) { hover = -1; repaint(); } }

private:
    using Kind = kitview::Kind;
    using Spec = kitview::Spec;
    static constexpr auto Drum = kitview::Drum, Snare = kitview::Snare, Kick = kitview::Kick, Cymbal = kitview::Cymbal,
                          Ride = kitview::Ride, Hat = kitview::Hat, Other = kitview::Other;
    static constexpr const auto& kPieces = kitview::kPieces;
    // pads that get a button when the model has no part for them (left to right)
    static constexpr int kButtonPads[] { 25, 15, 24, 14, 26, 27, 28, 30, 31, 5, 20, 29 };
    static constexpr int kButtonH = 24;
    static constexpr float kYaw = 0.3f, kPitch = 0.45f;   // a little from the drummer's left, so the ride clears the floor tom

    struct Piece { Spec spec; int obj; perc3d::Disk disk; bool zones = true; };
    struct Button { int pad; juce::Rectangle<float> r; };

    struct Info { juce::String name, note; bool samples = false; };
    std::array<Info, perc::kNumPads> info;
    std::array<float, perc::kNumPads> flashLevel {};
    std::vector<Piece> pieces;
    std::vector<int> objectPiece;   // model object -> pieces index, -1 = plays nothing
    std::vector<bool> playable;     // objects that take clicks (stands let them through to what is behind)
    std::vector<Button> buttons;
    int selected = 0, learning = -1, hover = -1;

    // one view (the free camera) or four close-ups; each has its own kit image and drummer image
    struct View
    {
        juce::Rectangle<int> area;
        perc3d::Camera cam;               // in this component's pixels
        const char* title = "";
        juce::Image cache;
        float cacheScale = 0.0f;
        bool cacheDraft = false;
        std::vector<float> depth;         // the kit image's depth, so the drummer is hidden where the kit is nearer
        perc3d::Camera cacheCam;          // the camera of the kit image, in its pixels
        int cacheW = 0, cacheH = 0;
        float cacheDrawScale = 1.0f;
        // what moves (the drummer, and the parts of the kit that were hit), over the kit image, same pixels
        juce::Image layer;
        bool layerAll = true;                    // draw all of it (new kit image, drummer shown / hidden)
        std::vector<juce::Rectangle<int>> boxes; // where things moved last frame (kit image pixels)
        juce::Rectangle<int> dirty;              // to draw again (kit image pixels), union of the boxes
        std::vector<juce::Rectangle<int>> dirtyBoxes;
    };
    std::vector<View> views;
    std::array<perc3d::Drummer::Shot, 4> shots {};
    bool multicam = false;
    juce::TextButton multicamButton { "Multicam" }, playButton { "Play groove" }, namesButton { "Names" }, hitsButton { "Highlights" };
    bool showNames = true, showHits = true;

    // ---- the camera: where it looks from (target, distance, angles, lens); yours, or one that moves by itself
    struct CamState { perc3d::V3 target; float dist = 5.0f, yaw = kYaw, pitch = kPitch, f = 500.0f; };
    enum class CamMode { free, orbit, face, far, director };
    CamMode camMode = CamMode::free;
    CamState home, mine, camNow, shotState;
    bool camInit = false, shakeOn = true;
    double camT = 0.0, shotStart = -10.0, shotHold = 3.0, lastCrashCut = -10.0;
    int shotKind = -1;
    float orbitYaw = 0.0f, shake = 0.0f;
    uint32_t shakeRng = 12345u;
    mutable CamState faceAim { {}, 0.0f };
    mutable double faceFound = -10.0;
    struct Heard { int pad; float vel; double t; };
    std::vector<Heard> heard;   // the director's ears: the last couple of seconds of hits
    juce::TextButton camButton { "Camera" };
    juce::TextButton konnakolButton { "Konnakol" }, speakButton { "Out loud" };
    juce::Rectangle<int> kitArea, buttonArea;
    bool dragging = false, dragOrbit = false, moved = false;
    juce::Point<float> downPos;
    std::optional<juce::Point<float>> lastPos;

    perc3d::Camera cam;   // the camera of the single view
    perc3d::Drummer drummer;
    perc3d::KitMotion motion;   // the hit parts rocking / bouncing (cartoon)
    perc3d::Mesh scene;         // what is drawn each frame: the moving parts + the drummer
    unsigned hitCount = 0;
    juce::TextButton drummerButton { "Drummer" };
    bool showDrummer = true, expecting = false;
    juce::TextButton view3dButton { "3D" };
    bool show3d = true;
    struct FlatCell { int pad; juce::Rectangle<float> r; };
    std::vector<FlatCell> flatCells;
    std::vector<SayItem> sayLine;
    double sayLineAt = -10.0;

    static double now() { return juce::Time::getMillisecondCounterHiRes() * 0.001; }

    void timerCallback() override
    {
        if (! isShowing()) { stopTimer(); return; }   // minimised / page hidden: the next hit starts it again
        const double t = now();
        const bool dr = showDrummer && drummer.update (t);
        const bool wasMoving = motion.moving();
        const bool kit = motion.update (t);
        if (camMode != CamMode::free && ! multicam && ! dragging)
        {
            // a moving camera: the whole picture again, every frame (a quick one, sharp again when it stops)
            stepCamera (t);
            views[0].cache = {};
            repaint (kitArea);
            if (fps.tick (t)) repaint (fpsArea());
            return;
        }
        if (! dr && ! kit && ! wasMoving) { stopTimer(); repaint (fpsArea()); return; }   // still: the fps goes
        // only where things were and where they are now needs drawing again, in each view
        for (auto& v : views)
        {
            std::vector<juce::Rectangle<int>> cur;
            if (showDrummer)
                if (auto b = drummerPixels (v); ! b.isEmpty()) cur.push_back (b);
            for (int i = 0; i < motion.numParts(); ++i)
                if (motion.partMoving (i))
                    if (auto b = partPixels (v, i); ! b.isEmpty()) cur.push_back (b);
            auto all = cur;
            all.insert (all.end(), v.boxes.begin(), v.boxes.end());
            v.boxes = std::move (cur);
            for (auto& b : mergeBoxes (std::move (all)))
            {
                v.dirtyBoxes.push_back (b);
                v.dirty = v.dirty.isEmpty() ? b : v.dirty.getUnion (b);
                repaint (toComponent (v, b).expanded (2).getIntersection (v.area));
            }
        }
    }
    // boxes that overlap a lot become one (fewer passes over the scene), the rest stay apart
    static std::vector<juce::Rectangle<int>> mergeBoxes (std::vector<juce::Rectangle<int>> b)
    {
        for (bool merged = true; merged; )
        {
            merged = false;
            for (size_t i = 0; i < b.size() && ! merged; ++i)
                for (size_t j = i + 1; j < b.size() && ! merged; ++j)
                {
                    const auto u = b[i].getUnion (b[j]);
                    const double area = (double) u.getWidth() * u.getHeight();
                    const double sum = (double) b[i].getWidth() * b[i].getHeight() + (double) b[j].getWidth() * b[j].getHeight();
                    if (area <= sum * 1.25 || b[i].intersects (b[j]))
                    {
                        b[i] = u;
                        b.erase (b.begin() + (std::ptrdiff_t) j);
                        merged = true;
                    }
                }
        }
        return b;
    }
    juce::Rectangle<int> toComponent (const View& v, juce::Rectangle<int> b) const
    {
        return juce::Rectangle<float> ((float) v.area.getX() + (float) b.getX() / v.cacheDrawScale,
                                       (float) v.area.getY() + (float) b.getY() / v.cacheDrawScale,
                                       (float) b.getWidth() / v.cacheDrawScale, (float) b.getHeight() / v.cacheDrawScale)
                   .getSmallestIntegerContainer();
    }
    // a moving part's outline on screen (generous: its box grown by how far it swings), kit image pixels
    juce::Rectangle<int> partPixels (const View& v, int part) const
    {
        perc3d::V3 lo, hi;
        motion.partBounds (part, lo, hi);
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (int k = 0; k < 8; ++k)
        {
            const perc3d::V3 p { (k & 1) ? hi.x : lo.x, (k & 2) ? hi.y : lo.y, (k & 4) ? hi.z : lo.z };
            float sx, sy;
            if (! v.cacheCam.project (p, sx, sy)) return { 0, 0, v.cacheW, v.cacheH };   // behind the camera: all of it
            x0 = juce::jmin (x0, sx); y0 = juce::jmin (y0, sy); x1 = juce::jmax (x1, sx); y1 = juce::jmax (y1, sy);
        }
        return juce::Rectangle<int>::leftTopRightBottom ((int) x0 - 2, (int) y0 - 2, (int) x1 + 3, (int) y1 + 3)
                   .getIntersection ({ 0, 0, v.cacheW, v.cacheH });
    }

    // the drummer's outline on screen, in the view's kit image pixels (empty if off screen)
    juce::Rectangle<int> drummerPixels (const View& v) const
    {
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (const auto& p : drummer.mesh().pos)
        {
            float sx, sy;
            if (! v.cacheCam.project (p, sx, sy)) continue;
            x0 = juce::jmin (x0, sx); y0 = juce::jmin (y0, sy); x1 = juce::jmax (x1, sx); y1 = juce::jmax (y1, sy);
        }
        if (x1 < x0) return {};
        x0 = juce::jmax (x0, -1.0f); y0 = juce::jmax (y0, -1.0f);   // a close-up camera can be very near a part of them
        x1 = juce::jmin (x1, (float) v.cacheW + 1.0f); y1 = juce::jmin (y1, (float) v.cacheH + 1.0f);
        return juce::Rectangle<int>::leftTopRightBottom ((int) x0 - 2, (int) y0 - 2, (int) x1 + 3, (int) y1 + 3)
                   .getIntersection ({ 0, 0, v.cacheW, v.cacheH });
    }
    // draws the moving layer again where it changed (or all of it), into the view's layer image
    void renderLayer (View& v)
    {
        if (v.cacheW <= 0 || v.depth.empty()) return;
        if (! v.layer.isValid() || v.layer.getWidth() != v.cacheW || v.layer.getHeight() != v.cacheH)
        {
            v.layer = juce::Image (juce::Image::ARGB, v.cacheW, v.cacheH, true);
            v.layerAll = true;
        }
        // the scene: the kit's moving parts as posed, plus the drummer
        scene = motion.layer;
        if (showDrummer)
        {
            const auto& d = drummer.mesh();
            const int p0 = (int) scene.pos.size(), n0 = (int) scene.nrm.size(), m0 = (int) scene.mats.size();
            scene.pos.insert (scene.pos.end(), d.pos.begin(), d.pos.end());
            scene.nrm.insert (scene.nrm.end(), d.nrm.begin(), d.nrm.end());
            scene.mats.insert (scene.mats.end(), d.mats.begin(), d.mats.end());
            scene.tris.reserve (scene.tris.size() + d.tris.size());
            for (auto t : d.tris)
            {
                for (int k = 0; k < 3; ++k) { t.v[k] += p0; if (t.n[k] >= 0) t.n[k] += n0; }
                t.mat += m0;
                t.obj = 0;
                scene.tris.push_back (t);
            }
        }
        std::vector<juce::Rectangle<int>> boxes;
        if (v.layerAll) boxes.push_back ({ 0, 0, v.cacheW, v.cacheH });
        else boxes = v.dirtyBoxes;
        v.layerAll = false;
        v.dirty = {};
        v.dirtyBoxes.clear();
        std::vector<std::uint32_t> pixels;
        for (auto b : boxes)
        {
            b = b.getIntersection ({ 0, 0, v.cacheW, v.cacheH });
            if (b.isEmpty()) continue;
            auto c = v.cacheCam;
            c.cx -= (float) b.getX();
            c.cy -= (float) b.getY();
            const perc3d::DepthMap behind { v.depth.data(), v.cacheW, v.cacheH, b.getX(), b.getY() };
            // four views are drawn every frame: one sample per pixel there
            const int ss = multicam || drafting() || (double) b.getWidth() * b.getHeight() * 4.0 > 1.5e6 ? 1 : 2;
            perc3d::render (scene, c, b.getWidth(), b.getHeight(), ss, pixels, nullptr, &behind, true);   // flat colours: no light, no shading
            juce::Image::BitmapData bd (v.layer, b.getX(), b.getY(), b.getWidth(), b.getHeight(), juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < b.getHeight(); ++y)
            {
                auto* line = bd.getLinePointer (y);
                for (int x = 0; x < b.getWidth(); ++x)
                {
                    const auto px = pixels[(size_t) y * (size_t) b.getWidth() + (size_t) x];
                    reinterpret_cast<juce::PixelARGB*> (line + x * bd.pixelStride)
                        ->setARGB ((juce::uint8) (px >> 24), (juce::uint8) (px >> 16), (juce::uint8) (px >> 8), (juce::uint8) px);
                }
            }
        }
    }

    static juce::Image toImage (const std::vector<std::uint32_t>& pixels, int w, int h)
    {
        juce::Image img (juce::Image::ARGB, w, h, true);
        // both are premultiplied 0xAARRGGBB words
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y)
        {
            auto* line = bd.getLinePointer (y);
            for (int x = 0; x < w; ++x)
                if (const auto v = pixels[(size_t) y * (size_t) w + (size_t) x]; v != 0)
                    reinterpret_cast<juce::PixelARGB*> (line + x * bd.pixelStride)
                    ->setARGB ((juce::uint8) (v >> 24), (juce::uint8) (v >> 16), (juce::uint8) (v >> 8), (juce::uint8) v);
        }
        return img;
    }

    const juce::Colour accent { 0xffff8a3d }, blood { 0xffd6455d }, teal { 0xff4fd1c5 };

    // the drummer's seat and targets from the model as it is now (after a kit look moved the cymbals)
    void aimDrummer()
    {
        const auto& m = mesh();
        drummer.place (m);
        for (auto& p : pieces)
        {
            p.disk = m.objs[(size_t) p.obj].playDisk (p.spec.kind == Kick);
            if (p.zones)
                drummer.aim (m.objs[(size_t) p.obj], (perc3d::Drummer::PieceKind) p.spec.kind, p.spec.pad, p.spec.pad2, p.spec.pad3);
        }
        drummer.aimFeet (5, 20, 29);
        // the parts that move when hit: every piece you play (not the second skin of a hi-hat / stack)
        std::vector<perc3d::KitMotion::PartSpec> parts;
        for (const auto& p : pieces)
            if (p.zones) parts.push_back ({ p.obj, (int) p.spec.kind });
        motion.setup (m, parts, drummer.seatPoint());
        for (auto& v : views) v.layerAll = true;
    }

public:
    // Each kit gets its own finish and a slightly different setup: shell colour, heads, cymbal bronze, hardware,
    // and how high the cymbals sit (metal drummers set them higher). key = the starting kit's name, a pack, or a
    // built-in kit's category; anything unknown gets a finish of its own from its name.
    struct Look { const char* name; perc3d::V3 shell, heads, cymbals, hardware; float cymbalLift; };
    static Look lookFor (const juce::String& key)
    {
        static const Look looks[] {
            { "rock",       { 0.80f, 0.14f, 0.17f }, { 0.80f, 0.80f, 0.80f }, { 0.80f, 0.50f, 0.17f }, { 0.32f, 0.32f, 0.32f },  0.05f },
            { "metal",      { 0.035f, 0.035f, 0.04f }, { 0.78f, 0.78f, 0.74f }, { 0.95f, 0.70f, 0.28f }, { 0.07f, 0.07f, 0.08f }, 0.16f },
            { "jazz",       { 0.55f, 0.30f, 0.12f }, { 0.88f, 0.84f, 0.72f }, { 0.52f, 0.34f, 0.13f }, { 0.34f, 0.34f, 0.34f },  -0.04f },
            { "brushes",    { 0.72f, 0.48f, 0.24f }, { 0.90f, 0.86f, 0.74f }, { 0.55f, 0.36f, 0.14f }, { 0.34f, 0.34f, 0.34f },  -0.04f },
            { "funk",       { 0.90f, 0.42f, 0.06f }, { 0.85f, 0.85f, 0.85f }, { 0.82f, 0.55f, 0.20f }, { 0.32f, 0.32f, 0.32f },  0.0f },
            { "indie",      { 0.12f, 0.36f, 0.24f }, { 0.86f, 0.83f, 0.74f }, { 0.60f, 0.40f, 0.16f }, { 0.30f, 0.30f, 0.30f },  0.0f },
            { "punk",       { 0.86f, 0.85f, 0.82f }, { 0.80f, 0.80f, 0.80f }, { 0.78f, 0.50f, 0.18f }, { 0.08f, 0.08f, 0.09f },  0.03f },
            { "garage",     { 0.10f, 0.22f, 0.60f }, { 0.84f, 0.80f, 0.70f }, { 0.50f, 0.33f, 0.14f }, { 0.30f, 0.30f, 0.30f },  0.0f },
            { "hand",       { 0.62f, 0.38f, 0.17f }, { 0.90f, 0.85f, 0.70f }, { 0.70f, 0.46f, 0.17f }, { 0.34f, 0.34f, 0.34f },  -0.04f },
            { "electronic", { 0.08f, 0.20f, 0.72f }, { 0.12f, 0.12f, 0.13f }, { 0.75f, 0.75f, 0.78f }, { 0.08f, 0.08f, 0.09f },  0.0f },
            { "purple",     { 0.40f, 0.10f, 0.55f }, { 0.82f, 0.82f, 0.82f }, { 0.82f, 0.55f, 0.20f }, { 0.32f, 0.32f, 0.32f },  0.05f },
            { "silver",     { 0.55f, 0.56f, 0.60f }, { 0.82f, 0.82f, 0.82f }, { 0.85f, 0.60f, 0.22f }, { 0.08f, 0.08f, 0.09f },  0.05f },
        };
        const auto k = key.toLowerCase();
        auto named = [&] (const char* n) { for (const auto& l : looks) if (juce::String (l.name) == n) return l; return looks[0]; };
        if (k.contains ("metal"))                                    return named ("metal");
        if (k.contains ("brush"))                                    return named ("brushes");
        if (k.contains ("jazz") || k.contains ("virtuosity"))        return named ("jazz");
        if (k.contains ("funk"))                                     return named ("funk");
        if (k.contains ("indie") || k.contains ("frankensnare"))     return named ("indie");
        if (k.contains ("punk") || k.contains ("swirly"))            return named ("punk");
        if (k.contains ("garage") || k.contains ("gogodze"))         return named ("garage");
        if (k.contains ("hand") || k.contains ("latin") || k.contains ("world") || k.contains ("percussion")) return named ("hand");
        if (k.contains ("electr") || k.contains ("808") || k.contains ("909") || k.contains ("synth") || k.contains ("hip")
            || k.contains ("trap") || k.contains ("techno") || k.contains ("house"))   return named ("electronic");
        if (k.contains ("rock") || k.contains ("bigrusty") || k.isEmpty()) return named ("rock");
        return looks[(size_t) (std::abs (k.hashCode()) % (int) std::size (looks))];
    }
    // the kit to dress the drums as (see Look); no change, no work
    void setLook (const juce::String& key)
    {
        if (key == lookKey) return;
        lookKey = key;
        const auto look = lookFor (key);
        model = baseMesh();
        for (auto& mat : model.mats)
        {
            if (mat.name == "Base")               mat.kd = look.shell;
            else if (mat.name == "Skin.-tama")    mat.kd = look.heads;
            else if (mat.name == "cymbal (by name)" || mat.name == "Cymbal") mat.kd = look.cymbals;
            else if (mat.name == "Material")      mat.kd = look.hardware;
        }
        // no two cymbals quite the same colour: each gets its own shade of the kit's bronze (lighter, darker, redder,
        // more golden), chosen from its name so it stays the same every time
        {
            const int cymbalMat = [&] { for (size_t i = 0; i < model.mats.size(); ++i) if (model.mats[i].name == "cymbal (by name)") return (int) i; return -1; }();
            if (cymbalMat >= 0)
                for (size_t o = 0; o < model.objs.size(); ++o)
                {
                    const auto n = juce::String (model.objs[o].name);
                    const auto h = (juce::uint32) n.hashCode();
                    auto shade = model.mats[(size_t) cymbalMat];
                    const float light = 0.82f + 0.3f * (float) (h & 255u) / 255.0f;
                    const float warm = -0.08f + 0.16f * (float) ((h >> 8) & 255u) / 255.0f;
                    shade.kd = { shade.kd.x * light * (1.0f + warm), shade.kd.y * light, shade.kd.z * light * (1.0f - 2.0f * warm) };
                    shade.name = "cymbal " + n.toStdString();
                    bool used = false;
                    for (auto& t : model.tris)
                        if (t.obj == (int) o && t.mat == cymbalMat)
                        {
                            if (! used) { model.mats.push_back (shade); used = true; }
                            t.mat = (int) model.mats.size() - 1;
                        }
                }
        }
        if (std::abs (look.cymbalLift) > 1e-4f)
        {
            // the cymbals (not the hi-hat) up or down, their stands stretched to follow from the floor
            const float floorY = model.lo.y, lift = look.cymbalLift;
            for (size_t o = 0; o < model.objs.size(); ++o)
            {
                const auto n = juce::String (model.objs[o].name).toLowerCase();
                if (n.contains ("hihat") || n.contains ("hi-hat")) continue;
                const bool stand = n.contains ("stand") || n == "splasharm";
                const bool cymbal = ! stand && (n.contains ("crash") || n.contains ("ride") || n.contains ("china")
                                                || n.contains ("splash") || n.contains ("stack"));
                if (cymbal)
                    model.transformObject ((int) o, [lift] (perc3d::V3 p) { return perc3d::V3 { p.x, p.y + lift, p.z }; });
                else if (stand)
                {
                    const float top = model.objs[o].hi.y;
                    model.transformObject ((int) o, [=] (perc3d::V3 p)
                    {
                        return perc3d::V3 { p.x, p.y + lift * std::clamp ((p.y - floorY) / std::max (0.01f, top - floorY), 0.0f, 1.0f), p.z };
                    });
                }
            }
            model.updateBounds();
        }
        aimDrummer();
        for (auto& v : views) v.cache = {};
        repaint();
    }
    juce::String getLook() const { return lookKey; }

private:
    perc3d::Mesh model;    // this view's copy of the model, dressed for the kit (setLook)
    juce::String lookKey { "\x01" };
    const perc3d::Mesh& mesh() const { return model; }

    // the model, parsed once for all instances
    static const perc3d::Mesh& baseMesh()
    {
        static const perc3d::Mesh m = []
        {
            perc3d::Mesh r;
            r.load ({ PercModel::drumkit_obj, (size_t) PercModel::drumkit_objSize },
                    { PercModel::drumkit_mtl, (size_t) PercModel::drumkit_mtlSize });
            return r;
        }();
        return m;
    }

    // "Tom1", "Tom1.001", "tom1_Cylinder" all match "Tom1"; "HiHatBottom" does not match "HiHat"
    static bool nameMatches (const std::string& objectName, const char* specName)
    {
        const auto n = juce::String (objectName).upToFirstOccurrenceOf (".", false, false)
                                                .upToFirstOccurrenceOf ("_", false, false).trim();
        return n.equalsIgnoreCase (specName);
    }
    bool inModel (int pad) const
    {
        for (const auto& p : pieces)
            if (p.spec.pad == pad || p.spec.pad2 == pad || p.spec.pad3 == pad) return true;
        return false;
    }

    perc3d::Camera defaultCamera() const
    {
        perc3d::Camera c;
        const auto& m = mesh();
        c.target = (m.lo + m.hi) * 0.5f;
        c.dist = 1.9f * perc3d::len (m.hi - m.lo);
        c.yaw = kYaw;
        c.pitch = kPitch;
        return c;
    }
    void updateCamera()
    {
        cam = perc3d::Camera();
        cam.target = camNow.target;
        if (shake > 0.001f)   // a jolt on big hits
        {
            auto rnd = [this] { shakeRng = shakeRng * 1664525u + 1013904223u; return (float) (shakeRng >> 8) / 8388608.0f - 1.0f; };
            const float a = shake * 0.012f * drummer.unit();
            cam.target = cam.target + perc3d::V3 { rnd() * a, rnd() * a, rnd() * a };
        }
        cam.dist = camNow.dist;
        cam.yaw = camNow.yaw;
        cam.pitch = camNow.pitch;
        cam.update();
        cam.f = camNow.f;
        cam.cx = (float) kitArea.getCentreX();
        cam.cy = (float) kitArea.getCentreY();
        if (! multicam && ! views.empty()) views[0].cam = cam;
    }
    bool drafting() const { return dragging || (camMode != CamMode::free && ! multicam); }

    // the starting view (the whole kit framed) as a camera that looks at the middle of the kit area
    CamState homeState() const
    {
        perc3d::Camera c = defaultCamera();
        const float w = (float) juce::jmax (1, kitArea.getWidth()), h = (float) juce::jmax (1, kitArea.getHeight());
        c.fit (mesh(), w, h);
        perc3d::V3 o, d;
        c.ray (w * 0.5f, h * 0.5f, o, d);
        CamState st;
        st.target = o + d * c.dist;
        const perc3d::V3 back = (o - st.target) * (1.0f / c.dist);
        st.dist = c.dist;
        st.pitch = std::asin (juce::jlimit (-1.0f, 1.0f, back.y));
        st.yaw = std::atan2 (back.x, -back.z);
        st.f = c.f;
        return st;
    }
    static bool sameState (const CamState& a, const CamState& b)
    {
        return perc3d::len (a.target - b.target) < 1.0e-4f && std::abs (a.dist - b.dist) < 1.0e-4f
            && std::abs (a.yaw - b.yaw) < 1.0e-5f && std::abs (a.pitch - b.pitch) < 1.0e-5f && std::abs (a.f - b.f) < 1.0e-3f;
    }
    // the mouse takes the camera back from a moving one, where it is
    void takeCamera()
    {
        if (camMode == CamMode::free) return;
        mine = camNow;
        shake = 0.0f;
        setCamera (0, shakeOn);
        if (onViewChanged) onViewChanged();
    }
    // a close-up of the drummer's shots (feet, toms, snare, hi-hat) or anything, as a camera state
    CamState shot (perc3d::V3 target, float yaw, float pitch, float radius, float lens = 1.5f) const
    {
        const float w = (float) juce::jmax (1, kitArea.getWidth()), h = (float) juce::jmax (1, kitArea.getHeight());
        CamState st;
        st.target = target;
        st.yaw = yaw;
        st.pitch = pitch;
        st.f = lens * juce::jmax (w, h);   // 1.5 = a long lens: close without bending the picture
        st.dist = st.f * radius / (0.45f * juce::jmin (w, h));
        return st;
    }
    // a shot that sees its target: tries angles round the asked one until nothing of the kit is in between (a cymbal in
    // front of the face), else moves in front of what blocks it with a wider lens. skipObj = the target's own part.
    CamState clearShot (perc3d::V3 target, float yaw, float pitch, float radius, int skipObj = -1, float lens = 1.5f) const
    {
        const auto& m = mesh();
        std::vector<bool> solid (m.objs.size(), true);
        if (juce::isPositiveAndBelow (skipObj, (int) solid.size())) solid[(size_t) skipObj] = false;
        auto eyeDir = [] (float y, float p) { const float cp = std::cos (p); return perc3d::V3 { std::sin (y) * cp, std::sin (p), -std::cos (y) * cp }; };
        CamState first;
        float firstHit = 0.0f;
        bool firstTry = true;
        for (float dp : { 0.0f, 0.3f, 0.6f })
            for (float dy : { 0.0f, 0.35f, -0.35f, 0.7f, -0.7f, 1.05f, -1.05f, 1.4f, -1.4f })
            {
                auto st = shot (target, yaw + dy, juce::jmin (1.4f, pitch + dp), radius, lens);
                // clear along the middle and a little round it (the camera sways, the target moves)
                float hitAt = 1.0e9f;
                for (const auto& w : { std::pair<float, float> { 0.0f, 0.0f }, { 0.12f, 0.06f }, { -0.12f, 0.06f }, { 0.12f, -0.06f }, { -0.12f, -0.06f } })
                {
                    const auto d = eyeDir (st.yaw + w.first, st.pitch + w.second);
                    const auto h = m.pick (target + d * (0.02f * st.dist), d, &solid);
                    if (h.obj >= 0 && h.t < st.dist) hitAt = juce::jmin (hitAt, h.t);
                }
                if (hitAt > st.dist) return st;
                if (firstTry) { first = st; firstHit = hitAt; firstTry = false; }
            }
        // nowhere clear: in front of what blocks the first one, the lens widened to keep the framing
        const float near = juce::jmax (0.15f * first.dist, 0.85f * firstHit);
        first.f *= near / first.dist;
        first.dist = near;
        return first;
    }
    CamState faceShot (double t) const
    {
        // the angle that sees the face is found again now and then (the head moves; a cymbal may come in between)
        if (t - faceFound > 1.5 || faceAim.dist <= 0.0f)
        {
            // a wide lens up close (half a metre): in front of the cymbals that hang round the face
            faceAim = clearShot (drummer.headAt(), juce::MathConstants<float>::pi + 0.3f, 0.1f, 0.24f * drummer.unit(), -1, 0.55f);
            faceFound = t;
        }
        auto st = faceAim;
        st.target = drummer.headAt();   // follow the head (a headbang stays in the picture)
        st.yaw += 0.08f * (float) std::sin (t * 0.21);
        st.pitch += 0.03f * (float) std::sin (t * 0.27);
        return st;
    }
    static float angleTowards (float from, float to)
    {
        float d = std::fmod (to - from, juce::MathConstants<float>::twoPi);
        if (d > juce::MathConstants<float>::pi) d -= juce::MathConstants<float>::twoPi;
        if (d < -juce::MathConstants<float>::pi) d += juce::MathConstants<float>::twoPi;
        return from + d;
    }
    void glide (const CamState& goal, float k, float dt)
    {
        const float a = 1.0f - std::exp (-k * dt);
        camNow.target = camNow.target + (goal.target - camNow.target) * a;
        camNow.dist += (goal.dist - camNow.dist) * a;
        camNow.yaw += (angleTowards (camNow.yaw, goal.yaw) - camNow.yaw) * a;
        camNow.pitch += (goal.pitch - camNow.pitch) * a;
        camNow.f += (goal.f - camNow.f) * a;
    }

    void stepCamera (double t)
    {
        const float dt = (float) juce::jlimit (0.0, 0.1, t - camT);
        camT = t;
        shake *= std::exp (-7.0f * dt);
        switch (camMode)
        {
            case CamMode::orbit:
            {
                orbitYaw += 0.22f * dt;
                auto g = home;
                g.yaw = home.yaw + orbitYaw;
                g.pitch = home.pitch + 0.12f * (float) std::sin (t * 0.31);
                g.dist = home.dist * (0.85f + 0.2f * (float) std::sin (t * 0.17));
                glide (g, 2.0f, dt);
                break;
            }
            case CamMode::face:
                glide (faceShot (t), 6.0f, dt);   // close behind the head, so a headbang stays in the picture
                break;
            case CamMode::far:
            {
                auto g = home;
                g.dist = home.dist * 1.8f;
                g.pitch = home.pitch + 0.3f;
                g.yaw = home.yaw + 0.7f * (float) std::sin (t * 0.07);
                glide (g, 1.2f, dt);
                break;
            }
            case CamMode::director:
                direct (t, dt);
                break;
            case CamMode::free:
                break;
        }
        updateCamera();
    }

    // ---- the director: cuts to where the action is (a crash, a kick run, a tom fill, the face when it gets wild)
    int kindOfPad (int pad) const
    {
        for (const auto& p : pieces)
            if (p.spec.pad == pad || p.spec.pad2 == pad || p.spec.pad3 == pad) return (int) p.spec.kind;
        return -1;
    }
    const Piece* pieceOf (int pad) const
    {
        for (const auto& p : pieces)
            if (p.spec.pad == pad || p.spec.pad2 == pad || p.spec.pad3 == pad) return &p;
        return nullptr;
    }
    void heardStrike (int pad, float vel)
    {
        const double t = now();
        heard.push_back ({ pad, vel, t });
        heard.erase (std::remove_if (heard.begin(), heard.end(), [t] (const Heard& h) { return t - h.t > 2.0; }), heard.end());
        const int kind = kindOfPad (pad);
        if (shakeOn && camMode == CamMode::director && vel > 0.6f && (kind == (int) Kick || kind == (int) Cymbal))
            shake = juce::jmin (1.5f, shake + (kind == (int) Cymbal ? 1.0f : 0.45f) * vel);
        // a loud crash: cut to it now (not more than about once a second)
        // (not every crash: a song that crashes every bar would only show cymbals)
        if (camMode == CamMode::director && kind == (int) Cymbal && vel > 0.65f && t - shotStart > 1.0 && t - lastCrashCut > 6.0)
            if (const auto* p = pieceOf (pad))
            {
                lastCrashCut = t;
                cutTo (7, clearShot (p->disk.centre, home.yaw + 0.4f, 0.85f, p->disk.radius * 4.5f, p->obj), t, 1.6);
            }
    }
    void cutTo (int kind, const CamState& st, double t, double hold)
    {
        shotKind = kind;
        shotState = st;
        camNow = st;
        shotStart = t;
        shotHold = hold;
    }
    void direct (double t, float dt)
    {
        if (t - shotStart > shotHold)
        {
            int kicks = 0, toms = 0, hats = 0, snares = 0, cymbals = 0;
            for (const auto& h : heard)
            {
                if (t - h.t > 1.5) continue;
                const int k = kindOfPad (h.pad);
                kicks += k == (int) Kick;
                toms += k == (int) Drum;
                hats += k == (int) Hat;
                snares += k == (int) Snare;
                cymbals += k == (int) Cymbal || k == (int) Ride;
            }
            const float energy = drummer.energy (t);
            const bool quiet = heard.empty() || t - heard.back().t > 2.0;
            auto& r = juce::Random::getSystemRandom();
            // what is happening, most telling first; never the same shot twice in a row
            std::vector<int> want;
            if (quiet) want = { 5, 8 };
            else
            {
                if (kicks >= 6) want.push_back (0);
                if (toms >= 2) want.push_back (1);
                if (energy > 0.7f) want.push_back (4);
                if (snares >= 3) want.push_back (2);
                if (hats >= 4) want.push_back (3);
                want.push_back (r.nextBool() ? 8 : 4);
                want.push_back (5);
            }
            int pick = want.front();
            for (int w : want) if (w != shotKind) { pick = w; break; }
            const auto shots4 = drummer.closeUps (mesh());
            CamState st;
            if (pick <= 3) st = shot (shots4[(size_t) pick].target, shots4[(size_t) pick].yaw, shots4[(size_t) pick].pitch, shots4[(size_t) pick].radius);
            else if (pick == 4) st = faceShot (t);
            else if (pick == 5) { st = home; st.dist *= 1.5f; st.pitch += 0.25f; st.yaw += r.nextFloat() - 0.5f; }
            else { st = home; st.yaw += (r.nextBool() ? 1.0f : -1.0f) * (0.6f + 0.6f * r.nextFloat()); st.dist *= 0.8f; }
            cutTo (pick, st, t, 2.2 + 2.0 * r.nextDouble());
            return;
        }
        // during a shot: a slow push in and drift (the face keeps following the head)
        if (shotKind == 4) glide (faceShot (t), 6.0f, dt);
        else
        {
            camNow.dist *= std::exp (-0.05f * dt);
            camNow.yaw += 0.04f * dt;
        }
    }

    void cameraMenu()
    {
        camButton.setToggleState (camMode != CamMode::free, juce::dontSendNotification);
        juce::PopupMenu m;
        const char* names[] { "Mine (drag, right-drag, wheel)", "Round the kit", "On the face", "Far away", "Director: cut to the action" };
        for (int i = 0; i < 5; ++i) m.addItem (i + 1, names[i], ! multicam, (int) camMode == i);
        m.addSeparator();
        m.addItem (10, "Shake on big hits (director)", true, shakeOn);
        m.addItem (11, "Back to the start view");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&camButton), [this] (int r)
        {
            if (r >= 1 && r <= 5)
            {
                if (r == 1) mine = camNow;   // keep the view where the moving camera left it
                setCamera (r - 1, shakeOn);
            }
            else if (r == 10) shakeOn = ! shakeOn;
            else if (r == 11) { setCamera (0, shakeOn); mine = home; camNow = mine; updateCamera(); views[0].cache = {}; repaint(); }
            else return;
            if (onViewChanged) onViewChanged();
        });
    }
    juce::Point<float> lastDrag (const juce::MouseEvent& e)
    {
        const auto prev = lastPos.value_or (downPos);
        lastPos = e.position;
        return prev;
    }

    // flat pads (3D off): every pad in a grid under the top buttons
    void layoutFlat()
    {
        flatCells.clear();
        auto r = kitArea.toFloat().withTrimmedTop (34.0f).reduced (6.0f, 4.0f);
        const int cols = r.getWidth() > 520.0f ? 8 : 4, rows = (perc::kNumPads + cols - 1) / cols;
        const float cw = r.getWidth() / (float) cols, ch = r.getHeight() / (float) rows;
        for (int pad = 0; pad < perc::kNumPads; ++pad)
            flatCells.push_back ({ pad, { r.getX() + cw * (float) (pad % cols), r.getY() + ch * (float) (pad / cols), cw, ch } });
        for (auto& c : flatCells) c.r = c.r.reduced (3.0f);
    }
    void drawFlat (juce::Graphics& g) const
    {
        g.setColour (juce::Colour (0xff141216).withAlpha (0.6f));
        g.fillRoundedRectangle (kitArea.toFloat(), 6.0f);
        const float fs = juce::jlimit (10.0f, 13.0f, flatCells.empty() ? 12.0f : flatCells[0].r.getHeight() / 4.0f);
        for (const auto& c : flatCells)
        {
            const auto& i = info[(size_t) c.pad];
            g.setColour (juce::Colour (0xff1d1a1f).withAlpha (0.9f));
            g.fillRoundedRectangle (c.r, 5.0f);
            if (const float f = flashLevel[(size_t) c.pad]; f > 0.0f)
            {
                g.setColour (accent.withAlpha (0.75f * f));
                g.fillRoundedRectangle (c.r, 5.0f);
            }
            const bool sel = c.pad == selected, learn = c.pad == learning, hov = c.pad == hover;
            g.setColour (learn ? blood : sel ? teal : juce::Colours::white.withAlpha (hov ? 0.6f : 0.18f));
            g.drawRoundedRectangle (c.r, 5.0f, sel || learn ? 2.0f : 1.0f);
            auto t = c.r.reduced (4.0f, 2.0f);
            g.setColour (juce::Colours::white.withAlpha (0.9f));
            g.setFont (juce::Font (juce::FontOptions (fs, juce::Font::bold)));
            g.drawFittedText (i.name, t.removeFromTop (t.getHeight() * 0.62f).toNearestInt(), juce::Justification::centredBottom, 2, 0.6f);
            g.setColour (juce::Colours::white.withAlpha (0.5f));
            g.setFont (juce::Font (juce::FontOptions (fs - 1.5f)));
            g.drawFittedText (i.note, t.toNearestInt(), juce::Justification::centredTop, 1, 0.7f);
            if (i.samples)
            {
                g.setColour (teal);
                g.fillEllipse (c.r.getRight() - 8.0f, c.r.getY() + 4.0f, 4.0f, 4.0f);
            }
        }
    }

    void layoutButtons()
    {
        if (buttons.empty()) return;
        auto r = buttonArea.toFloat().reduced (2.0f, 2.0f);
        const float w = r.getWidth() / (float) buttons.size();
        for (auto& b : buttons)
            b.r = r.removeFromLeft (w).reduced (2.0f, 0.0f);
    }

    // ================================================================== hit testing
    struct Hit { int pad = -1; float velocity = 0.0f; };

    static float cymbalVel (float r) { return 0.7f + 0.25f * juce::jlimit (0.0f, 1.0f, r); }   // 0.7 at the middle .. 0.95 at the edge
    static float radial (float d) { return (1.0f + 126.0f * std::pow (1.0f - juce::jlimit (0.0f, 1.0f, d), 0.7f)) / 127.0f; }

    // where p lies on a piece's head: distance from the middle and height above the head, in head radii,
    // and whether it is on the drummer's side
    struct OnHead { float r, h; bool near; };
    static OnHead locate (const Piece& p, perc3d::V3 point)
    {
        const auto& d = p.disk;
        const auto v = point - d.centre;
        const float h = perc3d::dot (v, d.normal);
        const auto flat = v - d.normal * h;
        const auto toward = perc3d::norm (perc3d::V3 { 0, 0, -1 } - d.normal * -d.normal.z);
        const float rad = juce::jmax (1e-4f, d.radius);
        return { perc3d::len (flat) / rad, h / rad, perc3d::dot (flat, toward) > 0.0f };
    }

    Hit pickAt (juce::Point<float> screen, bool alt) const
    {
        if (! show3d)
        {
            // flat pads: higher up the pad = harder
            for (const auto& c : flatCells)
                if (c.r.contains (screen))
                    return { c.pad, juce::jlimit (0.3f, 1.0f, 1.0f - 0.7f * (screen.y - c.r.getY()) / juce::jmax (1.0f, c.r.getHeight())) };
            return {};
        }
        for (const auto& b : buttons)
            if (b.r.contains (screen)) return { b.pad, 0.85f };
        if (! kitArea.contains (screen.toInt()) || mesh().empty())
            return {};
        const View* view = nullptr;
        for (const auto& v : views)
            if (v.area.contains (screen.toInt())) view = &v;
        if (view == nullptr) return {};
        perc3d::V3 o, d;
        view->cam.ray (screen.x, screen.y, o, d);
        const auto h = mesh().pick (o, d, &playable);
        if (h.obj < 0 || objectPiece[(size_t) h.obj] < 0)
            return {};
        const auto& p = pieces[(size_t) objectPiece[(size_t) h.obj]];
        const auto& s = p.spec;
        const auto at = locate (p, h.point);
        const bool onTop = at.h > -0.15f, nearTop = at.h > -0.25f;
        switch (s.kind)
        {
            case Kick:   return { s.pad, at.r <= 1.0f && std::abs (at.h) < 0.1f ? radial (at.r) : 0.8f };
            case Snare:
                if (at.r < 0.82f && onTop)    return { s.pad, radial (at.r / 0.82f) };
                if (at.r <= 1.15f && nearTop) return at.near ? Hit { s.pad2, 0.95f } : Hit { s.pad3, 0.75f };
                return { s.pad, 0.55f };
            case Drum:
                if (at.r < 0.86f && onTop)    return { s.pad, radial (at.r / 0.86f) };
                if (at.r <= 1.15f && nearTop) return { s.pad2, 0.9f };
                return { s.pad, 0.55f };
            // cymbals are played out toward the edge, and louder there (the drum heads' "softer away from the middle"
            // made most of a cymbal near silent)
            case Hat:    return { at.r < 0.4f ? s.pad : at.r < 0.72f ? s.pad2 : s.pad3, cymbalVel (at.r) };
            case Ride:
                if (at.r <= 0.22f) return { s.pad2, 0.85f };
                if (at.r <= 0.8f)  return { s.pad, cymbalVel (at.r) };
                return { s.pad3, 0.9f };
            case Cymbal: return alt && s.pad2 >= 0 ? Hit { s.pad2, 0.6f } : Hit { s.pad, cymbalVel (at.r) };
            case Other:  return { s.pad, 0.85f };
        }
        return {};
    }

    // ================================================================== the rendered kit
    void renderCache (View& v, float px)
    {
        v.cacheScale = px;
        const auto area = v.area;
        const int w = juce::jmax (1, juce::roundToInt ((float) area.getWidth() * px));
        const int h = juce::jmax (1, juce::roundToInt ((float) area.getHeight() * px));
        // while turning: one sample per pixel at up to 1x, so it keeps up; at rest: supersampled
        const float drawScale = drafting() ? juce::jmin (px, 1.0f) : px;
        const int rw = juce::jmax (1, juce::roundToInt ((float) area.getWidth() * drawScale));
        const int rh = juce::jmax (1, juce::roundToInt ((float) area.getHeight() * drawScale));
        const double samples = (double) rw * rh;
        const int ss = drafting() ? 1 : samples * 9 <= 2.5e6 ? 3 : samples * 4 <= 4.0e6 ? 2 : 1;
        v.cacheDraft = drafting();

        auto c = v.cam;
        c.f *= drawScale;
        c.cx = (c.cx - (float) area.getX()) * drawScale;
        c.cy = (c.cy - (float) area.getY()) * drawScale;
        std::vector<std::uint32_t> pixels;
        perc3d::render (motion.still, c, rw, rh, ss, pixels, &v.depth, nullptr, true);   // the moving parts: renderLayer
        v.cacheCam = c;
        v.cacheW = rw;
        v.cacheH = rh;
        v.cacheDrawScale = drawScale;
        v.layerAll = true;
        v.boxes.clear();

        const auto img = toImage (pixels, rw, rh);
        v.cache = (rw == w && rh == h) ? img : img.rescaled (w, h, juce::Graphics::mediumResamplingQuality);
    }

    void drawFloorShadow (juce::Graphics& g, const perc3d::Camera& view) const
    {
        const auto& m = mesh();
        if (m.empty()) return;
        juce::Path floor;
        const float y = m.lo.y, gx = (m.hi.x - m.lo.x) * 0.08f, gz = (m.hi.z - m.lo.z) * 0.08f;
        const perc3d::V3 corners[] { { m.lo.x - gx, y, m.lo.z - gz }, { m.hi.x + gx, y, m.lo.z - gz },
                                     { m.hi.x + gx, y, m.hi.z + gz }, { m.lo.x - gx, y, m.hi.z + gz } };
        juce::Rectangle<float> b;
        for (const auto& c : corners)
        {
            float sx, sy;
            if (! view.project (c, sx, sy)) return;
            b = b.isEmpty() ? juce::Rectangle<float> (sx, sy, 0.0f, 0.0f) : b.getUnion ({ sx, sy, 0.0f, 0.0f });
        }
        juce::ColourGradient grad (juce::Colours::black.withAlpha (0.5f), b.getCentre(),
                                   juce::Colours::transparentBlack, { b.getX(), b.getCentreY() }, true);
        g.setGradientFill (grad);
        g.fillEllipse (b);
    }

    // ================================================================== zones (screen paths, projected from the heads)
    // the part of a head between radii r0 and r1 (in head radii); half = 0 all round, 1 the drummer's side, -1 the far side
    juce::Path ring (const perc3d::Camera& view, const Piece& p, float r0, float r1, int half = 0) const
    {
        const auto& d = p.disk;
        const auto toward = perc3d::norm (perc3d::V3 { 0, 0, -1 } - d.normal * -d.normal.z);
        const auto side = perc3d::cross (d.normal, toward);
        const float tau = juce::MathConstants<float>::twoPi;
        const float a0 = half == 0 ? 0.0f : half > 0 ? -tau * 0.25f : tau * 0.25f;
        const float span = half == 0 ? tau : tau * 0.5f;
        constexpr int n = 48;
        auto at = [&] (float r, float a)
        {
            const auto w = d.centre + (toward * std::cos (a) + side * std::sin (a)) * (r * d.radius);
            float sx = 0, sy = 0;
            view.project (w, sx, sy);
            return juce::Point<float> (sx, sy);
        };
        juce::Path path;
        for (int i = 0; i <= n; ++i)
        {
            const auto q = at (r1, a0 + span * (float) i / n);
            if (i == 0) path.startNewSubPath (q); else path.lineTo (q);
        }
        if (half == 0)
        {
            path.closeSubPath();
            if (r0 > 0.0f)
                for (int i = 0; i <= n; ++i)
                {
                    const auto q = at (r0, a0 - span * (float) i / n);   // the other way round: a hole
                    if (i == 0) path.startNewSubPath (q); else path.lineTo (q);
                }
        }
        else
            for (int i = n; i >= 0; --i)
                path.lineTo (at (r0, a0 + span * (float) i / n));
        path.closeSubPath();
        return path;
    }

    juce::Path zone (const perc3d::Camera& view, int pad) const
    {
        for (const auto& b : buttons)
            if (b.pad == pad) { juce::Path z; z.addRoundedRectangle (b.r, 4.0f); return z; }
        for (const auto& p : pieces)
        {
            if (! p.zones) continue;
            const auto& s = p.spec;
            switch (s.kind)
            {
                case Snare:
                    if (pad == s.pad)  return ring (view, p, 0.0f, 0.82f);
                    if (pad == s.pad2) return ring (view, p, 0.82f, 1.1f, 1);
                    if (pad == s.pad3) return ring (view, p, 0.82f, 1.1f, -1);
                    break;
                case Drum:
                    if (pad == s.pad)  return ring (view, p, 0.0f, 0.86f);
                    if (pad == s.pad2) return ring (view, p, 0.86f, 1.1f);
                    break;
                case Hat:
                    if (pad == s.pad)  return ring (view, p, 0.0f, 0.4f);
                    if (pad == s.pad2) return ring (view, p, 0.4f, 0.72f);
                    if (pad == s.pad3) return ring (view, p, 0.72f, 1.04f);
                    break;
                case Ride:
                    if (pad == s.pad2) return ring (view, p, 0.0f, 0.22f);
                    if (pad == s.pad)  return ring (view, p, 0.22f, 0.8f);
                    if (pad == s.pad3) return ring (view, p, 0.8f, 1.04f);
                    break;
                case Kick:
                case Cymbal:
                case Other:
                    if (pad == s.pad || pad == s.pad2) return ring (view, p, 0.0f, 1.02f);
                    break;
            }
        }
        return {};
    }

    void outline (juce::Graphics& g, const perc3d::Camera& view, int pad, juce::Colour c, float width) const
    {
        auto z = zone (view, pad);
        if (z.isEmpty()) return;
        juce::Path dashed;
        const float dashes[] { 8.0f, 5.0f };
        juce::PathStrokeType (width).createDashedStroke (dashed, z, dashes, 2);
        g.setColour (c);
        g.fillPath (dashed);
    }

    void drawOverlays (juce::Graphics& g, const perc3d::Camera& view) const
    {
        for (int pad = 0; pad < perc::kNumPads; ++pad)
            if (const float fl = flashLevel[(size_t) pad]; fl > 0.0f)
            {
                const auto z = zone (view, pad);
                g.setColour (juce::Colours::white.withAlpha (0.45f * fl));
                g.fillPath (z);
                g.setColour (teal.withAlpha (0.8f * fl));
                g.strokePath (z, juce::PathStrokeType (2.0f));
            }
        if (hover >= 0) outline (g, view, hover, juce::Colours::white.withAlpha (0.65f), 2.0f);
        if (learning >= 0) outline (g, view, learning, blood, 3.0f);
        else if (selected >= 0) outline (g, view, selected, accent, 2.5f);
    }

    void drawButtons (juce::Graphics& g) const
    {
        const float fs = 11.5f;
        for (const auto& b : buttons)
        {
            g.setColour (juce::Colour (0xff1d1a1f).withAlpha (0.85f));
            g.fillRoundedRectangle (b.r, 4.0f);
            g.setColour (juce::Colours::white.withAlpha (0.18f));
            g.drawRoundedRectangle (b.r, 4.0f, 1.0f);
            const auto& i = info[(size_t) b.pad];
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.setFont (juce::Font (juce::FontOptions (fs)));
            g.drawFittedText (i.name, b.r.reduced (3.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1, 0.6f);
            if (i.samples)
            {
                g.setColour (teal);
                g.fillEllipse (b.r.getRight() - 6.0f, b.r.getY() + 2.0f, 4.0f, 4.0f);
            }
        }
    }

    // ================================================================== labels (screen pixels, so they stay readable)
    void drawLabels (juce::Graphics& g, const perc3d::Camera& view) const
    {
        const float fs = juce::jlimit (10.0f, 14.0f, (float) kitArea.getHeight() / 26.0f);
        for (const auto& p : pieces)
        {
            if (! p.zones) continue;
            const bool onHead = p.spec.kind == Drum || p.spec.kind == Snare;
            auto c = p.disk.centre;
            if (p.spec.kind == Kick) c = c + perc3d::V3 { 0, p.disk.radius * 0.9f, 0 };   // its head is behind the snare: on top of the shell
            else if (! onHead) c = c + perc3d::V3 { 0, p.disk.radius * 0.25f, 0 };
            float sx, sy;
            if (! view.project (c, sx, sy)) continue;
            if (! onHead && p.spec.kind != Kick) sy -= fs * 1.2f;
            const float w = juce::jmax (60.0f, juce::jmin (140.0f, p.disk.radius * view.f / perc3d::len (c - view.eye) * 2.2f));
            label (g, info[(size_t) p.spec.pad], { sx - w * 0.5f, sy - fs, w, fs * 2.0f }, fs);
        }
    }

    juce::Rectangle<int> sayStrip() const
    {
        const auto a = kitArea.isEmpty() ? getLocalBounds() : kitArea;
        const int h = juce::jlimit (54, 96, a.getHeight() / 5);
        return a.withTop (a.getBottom() - h).reduced (6, 4);
    }
    // the konnakol strip: time runs right to left past the "now" line, each syllable in its row, a thin line joining
    // them like a melody; the one just said big and lit, the coming ones dim
    void drawSayStrip (juce::Graphics& g) const
    {
        if (sayLine.empty() || now() - sayLineAt > 0.3) return;
        const auto r = sayStrip().toFloat();
        if (! g.clipRegionIntersects (r.toNearestInt())) return;
        g.setColour (juce::Colours::black.withAlpha (0.62f));
        g.fillRoundedRectangle (r, 6.0f);
        const float nowX = r.getX() + r.getWidth() * 0.28f, pxPerSec = r.getWidth() * 0.7f / 2.0f;
        const float rowH = r.getHeight() / 3.0f;
        const juce::Colour rowColour[3] { juce::Colour (0xffffb347), juce::Colour (0xff5ad1c4), juce::Colour (0xffb59cff) };
        // the rows' names at the left, faint
        g.setFont (juce::FontOptions (juce::jmin (11.0f, rowH * 0.5f)));
        const char* rowName[3] { "Ta", "Ka", "Di" };
        for (int k = 0; k < 3; ++k)
        {
            g.setColour (rowColour[k].withAlpha (0.25f));
            g.drawText (rowName[k], juce::Rectangle<float> (r.getX() + 4.0f, r.getY() + rowH * (float) k, 22.0f, rowH), juce::Justification::centredLeft, false);
        }
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.drawVerticalLine ((int) nowX, r.getY() + 3.0f, r.getBottom() - 3.0f);
        // the one being said: the last at or before now (and not long ago)
        int lit = -1;
        for (int i = 0; i < (int) sayLine.size(); ++i)
            if (sayLine[(size_t) i].dt <= 0.02f && sayLine[(size_t) i].dt > -0.35f) lit = i;
        juce::Path melody;
        bool started = false;
        for (const auto& it : sayLine)
        {
            const float x = nowX + it.dt * pxPerSec, y = r.getY() + rowH * ((float) konnakol::rowOf (it.text) + 0.5f);
            if (x < r.getX() + 26.0f || x > r.getRight() - 8.0f) { started = false; continue; }
            if (! started) { melody.startNewSubPath (x, y); started = true; } else melody.lineTo (x, y);
        }
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.strokePath (melody, juce::PathStrokeType (1.5f));
        for (int i = 0; i < (int) sayLine.size(); ++i)
        {
            const auto& it = sayLine[(size_t) i];
            const float x = nowX + it.dt * pxPerSec;
            if (x < r.getX() + 26.0f || x > r.getRight() - 8.0f) continue;
            const int row = konnakol::rowOf (it.text);
            const float y = r.getY() + rowH * ((float) row + 0.5f);
            const bool isLit = i == lit;
            const float fs = isLit ? juce::jmin (rowH * 1.25f, 26.0f) : juce::jmin (rowH * 0.78f, 15.0f);
            const juce::Font font (juce::FontOptions (fs, juce::Font::bold));
            const juce::String txt (it.text);
            const float w = juce::GlyphArrangement::getStringWidth (font, txt) + 8.0f;
            const auto box = juce::Rectangle<float> (x - w * 0.5f, y - fs * 0.62f, w, fs * 1.24f);
            const float alpha = it.dt < 0.0f ? juce::jmax (0.15f, 1.0f + it.dt * 1.3f) : 0.55f + 0.45f * juce::jmax (0.0f, 1.0f - it.dt);
            if (isLit)
            {
                g.setColour (rowColour[row].withAlpha (0.9f));
                g.fillRoundedRectangle (box, fs * 0.3f);
                g.setColour (juce::Colours::black);
            }
            else g.setColour (rowColour[row].withAlpha (alpha));
            g.setFont (font);
            g.drawText (txt, box, juce::Justification::centred, false);
        }
    }

    // the pad under the mouse, spelled out (also the rims, chokes, bell and hi-hat zones)
    void drawHoverName (juce::Graphics& g) const
    {
        if (hover < 0)
            return;
        const float fs = juce::jlimit (10.0f, 14.0f, (float) kitArea.getHeight() / 26.0f);
        auto r = getLocalBounds().toFloat().removeFromTop (fs + 8.0f).reduced (4.0f, 0.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        r = r.withWidth (juce::jmin (r.getWidth(), 300.0f));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (juce::FontOptions (fs)));
        const auto& i = info[(size_t) hover];
        const auto text = i.name + "  " + i.note + (i.samples ? "  (your samples)" : "");
        g.drawFittedText (text, r.reduced (6.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
    }

    void label (juce::Graphics& g, const Info& i, juce::Rectangle<float> r, float fs) const
    {
        g.setFont (juce::Font (juce::FontOptions (fs, juce::Font::bold)));
        g.setColour (juce::Colours::black.withAlpha (0.85f));
        g.drawFittedText (i.name, r.translated (1.0f, 1.0f).toNearestInt(), juce::Justification::centred, 1, 0.7f);
        g.setColour (juce::Colours::white);
        g.drawFittedText (i.name, r.toNearestInt(), juce::Justification::centred, 1, 0.7f);
        if (i.samples)
        {
            g.setColour (teal);
            g.fillEllipse (r.getRight() - 6.0f, r.getY() + 2.0f, 6.0f, 6.0f);
        }
    }
};
