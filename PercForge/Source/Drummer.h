#pragma once
// A drummer who plays what PercForge plays, drawn into the 3D kit (Kit3D.h). Plain C++, no JUCE; UI thread only.
// The kit view tells it where each pad is hit (setTarget) and when a pad sounds (strike); update() poses the figure
// for a moment in time and rebuilds its mesh (a few thousand triangles of capsules and boxes).
// Hits are only known when they sound, so every stroke lands at the hit itself: the stick is down on the head at
// the strike and rebounds up to a height set by the velocity, where it waits for the next one.
// Hands: the snare and the pieces on the drummer's left take the left hand, the hi-hat (crossed), the ride and the
// pieces on the right the right hand, the toms the hand that is free; a hand that has just played gives the next
// hit to the other one. Feet: the kick pedal (right), the hi-hat pedal (left: down for closed, up for open), and a
// second kick pedal the left foot moves over to while the left kick (pad 29) plays, or for fast kicks (kick(); with
// the kicks known in advance, expectKicks, the foot gets there before the run).
// Sizes are in metres times U, the kit's units per metre, found from the bass drum (22", radius 0.28 m) and the
// snare's height.

#include <array>
#include <cmath>
#include "Kit3D.h"
#include "FootTech.h"

namespace perc3d
{
class Drummer
{
public:
    enum Limb { None, RightHand, LeftHand, EitherHand, RightFoot, HatFoot, LeftKick };
    static constexpr int kPads = 32;

    // finds the seat, the pedals and the scale from the kit's snare, kick and hi-hat
    void place (const Mesh& kit)
    {
        const int snare = find (kit, "snare"), kick = find (kit, "kick");
        const int hat = find (kit, "hihat") >= 0 ? find (kit, "hihat") : find (kit, "hihatstand");
        floorY = kit.lo.y;
        const V3 mid = (kit.lo + kit.hi) * 0.5f;
        V3 snareTop = snare >= 0 ? kit.objs[(size_t) snare].playDisk (false).centre : V3 { mid.x, floorY + 1.2f, kit.lo.z };
        if (kick >= 0)
        {
            const auto& k = kit.objs[(size_t) kick];
            U = 0.5f * std::max (k.hi.x - k.lo.x, k.hi.y - k.lo.y) / 0.28f;
            kickCentre = (k.lo + k.hi) * 0.5f;
            batterZ = k.lo.z;
        }
        else
        {
            U = snare >= 0 ? 0.5f * (kit.objs[(size_t) snare].hi.x - kit.objs[(size_t) snare].lo.x) / 0.18f
                           : len (kit.hi - kit.lo) / 2.6f;
            kickCentre = { snareTop.x, floorY + 0.28f * U, snareTop.z + 0.5f * U };
            batterZ = kickCentre.z - 0.2f * U;
        }
        if (snare < 0) snareTop = { kickCentre.x, floorY + 0.62f * U, batterZ - 0.35f * U };
        // a snare head sits about 0.62 m up: when the model's kit is lower than its bass drum suggests, the drummer
        // takes the smaller size, so they fit the stools and the stands rather than towering over them
        if (snare >= 0) U = std::min (U, (snareTop.y - floorY) / 0.62f);
        const float seatY = std::clamp (snareTop.y - 0.17f * U, floorY + 0.40f * U, floorY + 0.56f * U);
        seat = { kickCentre.x, seatY, std::min (snareTop.z - 0.36f * U, batterZ - 0.62f * U) };
        // pedals: heel points (the foot runs toward +z)
        kickHeel = { kickCentre.x - 0.06f * U, floorY + 0.03f * U, batterZ - 0.33f * U };
        kick2Heel = { kickCentre.x + 0.13f * U, floorY + 0.03f * U, batterZ - 0.33f * U };
        if (hat >= 0)
        {
            const auto& h = kit.objs[(size_t) hat];
            const V3 c = (h.lo + h.hi) * 0.5f;
            hatHeel = { c.x - 0.04f * U, floorY + 0.03f * U, std::min (c.z - 0.30f * U, seat.z + 0.42f * U) };
        }
        else
            hatHeel = { seat.x + 0.30f * U, floorY + 0.03f * U, seat.z + 0.45f * U };
        homeR = snareTop + V3 { 0.10f * U, 0.0f, 0.0f } * -1.0f;
        homeL = snareTop + V3 { 0.03f * U, 0.0f, -0.02f * U };
        for (auto& h : hands) { h.from = h.contact = &h == &hands[0] ? homeR : homeL; }
        legObstacles.clear();
        for (const auto& o : kit.objs)
        {
            std::string n;
            for (char c : o.name) { if (c == '.' || c == '_') break; n += (char) std::tolower ((unsigned char) c); }
            if (n.rfind ("snare", 0) != 0 && n.rfind ("tom", 0) != 0 && n.rfind ("floortom", 0) != 0) continue;
            // the shell only (the head's circle, down by the drum's depth), not the stand or legs under it
            const Disk d = o.playDisk (false);
            const float depth = (n.rfind ("snare", 0) == 0 ? 0.16f : n.rfind ("floortom", 0) == 0 ? 0.45f : 0.3f) * U;
            legObstacles.push_back ({ d.centre.x, d.centre.z, d.radius * 1.04f, std::max (o.lo.y, d.centre.y - depth), d.centre.y + 0.01f * U });
        }
        torsoLean = { 0, 0, 0 };
        placed = true;
        buildMaterials();
    }

    float units() const { return U; }
    // for the tests (metres): how deep the legs reach into the snare / toms, and how deep any hair is inside the body
    float legOverlap() const
    {
        float worst = 0.0f;
        for (int i = 0; i < 2; ++i)
            for (int seg = 0; seg < 2; ++seg)
            {
                const V3 a = seg == 0 ? P.hip[i] : P.knee[i], b = seg == 0 ? P.knee[i] : P.ankle[i];
                const float lr = (seg == 0 ? 0.075f : 0.055f) * U;
                for (int st = 0; st <= 10; ++st)
                {
                    const V3 q = a + (b - a) * ((float) st / 10.0f);
                    for (const auto& o : legObstacles)
                        if (q.y >= o.y0 - lr && q.y <= o.y1 + lr)
                            worst = std::max (worst, o.r + lr - std::sqrt ((q.x - o.cx) * (q.x - o.cx) + (q.z - o.cz) * (q.z - o.cz)));
                }
            }
        return worst / U;
    }
    float hairInBody() const
    {
        float worst = 0.0f;
        auto depth = [&] (V3 p, V3 a, V3 b, float r)
        {
            const V3 ab = b - a;
            const float tq = std::clamp (dot (p - a, ab) / std::max (1e-9f, dot (ab, ab)), 0.0f, 1.0f);
            return r - len (p - (a + ab * tq));
        };
        for (const auto& lk : locks)
            for (int i = 2; i < kLockPts; ++i)
            {
                const V3 p = lk.p[i];
                worst = std::max (worst, depth (p, P.pelvis + up() * (0.1f * U), P.chest, 0.15f * U));
                for (int s2 = 0; s2 < 2; ++s2)
                {
                    worst = std::max (worst, depth (p, P.shoulder[s2], P.elbow[s2], 0.055f * U));
                    worst = std::max (worst, depth (p, P.elbow[s2], P.hand[s2], 0.035f * U));
                }
            }
        return worst / U;
    }
    V3 seatPoint() const { return seat; }
    void setHome (Limb hand, V3 p) { (hand == LeftHand ? homeL : homeR) = p; hands[hand == LeftHand ? 1 : 0].contact = p; hands[hand == LeftHand ? 1 : 0].from = p; }

    // the side of the drummer a point is on: which hand plays it
    Limb handFor (V3 p) const
    {
        const float r = dot (p - seat, right());
        return r > 0.22f * U ? RightHand : r < -0.30f * U ? LeftHand : EitherHand;
    }

    // Where the sticks land on one piece of the kit, for its pads (the kinds and pads of KitView.h's kPieces).
    enum PieceKind { Drum, Snare, Kick, Cymbal, Ride, Hat, Other };
    void aim (const Object& o, PieceKind kind, int pad, int pad2 = -1, int pad3 = -1)
    {
        const Disk d = o.playDisk (kind == Kick);
        if (kind == Kick) { setTarget (pad, d.centre, RightFoot); return; }
        V3 n = d.normal.y < 0 ? d.normal * -1.0f : d.normal;
        if (len (n) < 0.5f) n = up();
        V3 toward = seat - d.centre;
        toward = toward - n * dot (toward, n);
        toward = len (toward) < 1e-4f ? n * 0.0f + V3 { 0, 0, -1 } : norm (toward);
        const bool metal = kind == Cymbal || kind == Ride || kind == Hat;
        const float r = metal ? 0.5f * std::max (o.hi.x - o.lo.x, o.hi.z - o.lo.z) : d.radius;
        auto at = [&] (float f) { return d.centre + toward * (f * r) + n * (0.012f * U); };
        switch (kind)
        {
            case Snare:
                setTarget (pad, at (0.15f), LeftHand);
                setTarget (pad2, at (0.92f), LeftHand);
                setTarget (pad3, at (0.55f), LeftHand);
                setHome (LeftHand, at (0.2f));
                break;
            case Drum:
                setTarget (pad, at (0.2f), handFor (d.centre));
                setTarget (pad2, at (0.92f), handFor (d.centre));
                break;
            case Hat:
                setTarget (pad, at (0.55f), RightHand, true, 1.0f);
                setTarget (pad2, at (0.6f), RightHand, true, 0.5f);
                setTarget (pad3, at (0.85f), RightHand, true, 0.0f);
                setHome (RightHand, at (0.55f));
                break;
            case Ride:
                setTarget (pad, at (0.55f), handFor (d.centre));
                setTarget (pad2, at (0.12f), handFor (d.centre));
                setTarget (pad3, at (0.92f), handFor (d.centre));
                break;
            case Cymbal:
                setTarget (pad, at (0.85f), handFor (d.centre));
                setTarget (pad2, at (0.85f), handFor (d.centre));
                setTarget (pad3, at (0.85f), handFor (d.centre));
                break;
            case Kick:
            case Other:
                setTarget (pad, at (0.0f), handFor (d.centre));
                break;
        }
    }

    // the pedal pads, which have no part of their own in the model
    void aimFeet (int hatPedal, int footSplash, int leftKickPad)
    {
        setTarget (hatPedal, {}, HatFoot);
        setTarget (footSplash, {}, HatFoot);
        setTarget (leftKickPad, {}, LeftKick);
    }

    void setTarget (int pad, V3 point, Limb limb, bool hatClosure = false, float closure = 0.0f)
    {
        if (pad < 0 || pad >= kPads) return;
        targets[(size_t) pad] = { point, limb, hatClosure, closure };
    }
    void clearTargets() { targets = {}; }

    void strike (int pad, float velocity, double now)
    {
        if (pad < 0 || pad >= kPads || ! placed) return;
        const auto& t = targets[(size_t) pad];
        const float v = std::clamp (velocity, 0.05f, 1.0f);
        lastEvent = now;
        if (t.setsHat) hatClosed = t.closure;
        switch (t.limb)
        {
            case None: return;
            case RightFoot: kick (now, v); return;
            case LeftKick:  footStroke (1, now, v); leftKick = { now, v }; usedLeftKick = true; lastKickT = now; lastKickLeft = true; return;
            case HatFoot:
                hatClosed = 1.0f;
                // a hat stroke calls the left foot straight back from the second kick pedal (unless it kicked just now)
                if (now - leftKick.t >= 0.1) { hatCalled = now; hatChick = { now, v }; }
                return;
            case RightHand: case LeftHand: case EitherHand: break;
        }
        auto busy = [&] (const Hand& h) { return now - h.lastHit < (h.lastPad == pad ? 0.045 : 0.07); };
        int which = t.limb == LeftHand ? 1 : 0;
        if (t.limb == EitherHand)
            which = hands[0].lastHit <= hands[1].lastHit ? 0 : 1;
        if (busy (hands[(size_t) which]) && ! busy (hands[(size_t) (1 - which)]))
            which = 1 - which;
        auto& h = hands[(size_t) which];
        h.contact = t.point;
        h.from = t.point;
        h.gap = now - h.lastHit;   // when this hand will likely play again
        h.lastHit = now;
        h.lastPad = pad;
        h.vel = v;
        if (v > 0.75f) nod = { now, 0.35f * v };
        feel (now, v, v > 0.6f);
    }

    // Double kick: kicks faster than one foot plays alternate between the feet. A run starts at the third kick in a
    // row less than 170 ms apart (16ths above ~90 BPM; a single quick pair, like a gallop, stays on the right foot),
    // its first kicks are on the right foot, and it lasts while the kicks stay under 200 ms apart.
    // With kicks known in advance (expectKicks) a run starts at its first kick instead.
    void kick (double now, float v)
    {
        const double gap = now - lastKickT;
        if (doubleRun && gap > 0.2) doubleRun = false;
        quickKicks = gap < 0.17 ? quickKicks + 1 : 0;
        // the next two kicks after this one, if they are known
        double n1 = -1.0, n2 = -1.0;
        for (int i = 0; i < nAhead; ++i)
            if (ahead[(size_t) i] > now + 0.04) { if (n1 < 0) n1 = ahead[(size_t) i]; else { n2 = ahead[(size_t) i]; break; } }
        const bool runAhead = n1 > 0 && n1 - now < 0.17 && (quickKicks >= 1 || (n2 > 0 && n2 - n1 < 0.17));
        bool left = doubleRun && ! lastKickLeft;
        if (! doubleRun && (quickKicks >= 2 || runAhead))
        {
            doubleRun = true;
            // seen coming: this is the run's first kick, on the right foot; found late: the next foot takes it
            left = runAhead && quickKicks == 0 ? false : ! lastKickLeft;
        }
        lastKickT = now;
        lastKickLeft = left;
        footStroke (left ? 1 : 0, now, v);
        if (left) { leftKick = { now, v }; usedLeftKick = true; }
        else { rightFoot = { now, v }; nod = { now, 0.5f * v }; }
        feel (now, v, true);
    }

    // how hard the music drives them (0 calm .. 1 flat out), the head's bang (radians forward), the head spin (0..1)
    float energy (double now) const { return std::min (1.0f, energyLevel * (float) std::exp (-(now - energyT) / kEnergyTau)); }
    float headBang() const { return bangA; }
    float headSpin() const { return spinAmt; }
    bool twirling (int hand, double now) const
    {
        const double t = now - twirlStart[(size_t) hand];
        return twirlStart[(size_t) hand] > hands[(size_t) hand].lastHit && t >= 0.0 && t < kTwirlTime;
    }
    int twirls() const { return twirlCount; }
    bool lastKickWasLeft() const { return lastKickLeft; }   // for tests
    perc::FootTech footTechnique (int foot) const { return tech[(size_t) foot]; }   // 0 = right (kick), 1 = left on kick 2
    float footYaw (int foot) const { return yaw[(size_t) foot]; }                  // for tests: the swivel
    float leftFootOnKick() const { return leftOnKick; }       // 0 on the hi-hat pedal .. 1 on the second kick pedal

    // the kicks coming up, in seconds from now (sorted), from what the Grooves preview plays: a run's first kick goes
    // on the right foot and the left foot is on the second pedal before the run starts. Call again with none when
    // nothing is known.
    void expectKicks (double now, const double* fromNow, int n)
    {
        nAhead = std::min (n, (int) ahead.size());
        for (int i = 0; i < nAhead; ++i) ahead[(size_t) i] = now + fromNow[i];
        if (nAhead > 0 && runComing (now)) lastEvent = now;   // wake up to move the foot over
    }

    // the hi-hat pedal from MIDI CC4 (0 up/open .. 1 down/closed); only a change moves the foot
    void setHatPedal (float v)
    {
        if (std::abs (v - lastCc) > 0.01f) { hatClosed = v; lastCc = v; }
    }

    // poses the figure at time `now` (seconds) and rebuilds the mesh; false once it has settled (nothing to redraw)
    bool update (double now)
    {
        if (! placed) return false;
        const double since = now - lastEvent;
        const bool moving = since < 3.5 || ! posed || std::abs (hatFootAngle - hatTargetAngle()) > 0.003f;
        if (! moving && ! (hairMoving && since < 6.0)) return false;   // the hair swings out a little longer
        const float dt = posed ? (float) std::clamp (now - lastUpdate, 0.0, 0.1) : 1.0f;
        lastUpdate = now;
        pose (now, dt);
        build();
        posed = true;
        return true;
    }

    const Mesh& mesh() const { return m; }

    // Fixed close-up cameras (the kit view's "Multicam"): the feet, the toms, the snare, the hi-hat. The camera
    // orbits `target` like the free one (yaw 0 = from behind the drummer, + = from their left); radius = how much
    // around the target fills the view.
    struct Shot { const char* name; V3 target; float yaw, pitch, radius; };
    std::array<Shot, 4> closeUps (const Mesh& kit) const
    {
        auto centre = [&] (const char* name, V3 fallback)
        {
            const int o = find (kit, name);
            return o < 0 ? fallback : kit.objs[(size_t) o].playDisk (false).centre;
        };
        const V3 snare = centre ("snare", homeL);
        const int t1 = find (kit, "tom1"), t2 = find (kit, "tom2");
        const V3 tomA = centre ("tom1", snare + V3 { 0.1f * U, 0.25f * U, 0.25f * U });
        const V3 toms = t1 >= 0 && t2 >= 0 ? (tomA + centre ("tom2", tomA)) * 0.5f : tomA;
        const float tomSpread = t1 >= 0 && t2 >= 0 ? 0.5f * len (centre ("tom2", tomA) - tomA) : 0.0f;
        const int hh = find (kit, "hihat");
        const V3 hat = hh >= 0 ? (kit.objs[(size_t) hh].lo + kit.objs[(size_t) hh].hi) * 0.5f : homeR;
        const V3 feet = (kickHeel + hatHeel) * 0.5f + up() * (0.16f * U) + fwd() * (0.06f * U);
        return { Shot { "Feet", feet - up() * (0.05f * U), 2.0f, 0.22f, 0.50f * U },
                 Shot { "Toms", toms + up() * (0.05f * U), 0.15f, 0.95f, tomSpread + 0.26f * U },
                 Shot { "Snare", snare, 1.3f, 0.75f, 0.30f * U },
                 Shot { "Hi-hat", hat + up() * (0.04f * U), 1.75f, 0.45f, 0.30f * U } };
    }
    // a camera for a shot in a w x h view
    static Camera shotCamera (const Shot& s, float w, float h)
    {
        Camera c;
        c.target = s.target;
        c.yaw = s.yaw;
        c.pitch = s.pitch;
        c.f = 1.5f * std::max (w, h);   // a long lens: close-ups without the distortion of a wide one
        c.dist = c.f * s.radius / (0.45f * std::max (1.0f, std::min (w, h)));
        c.update();
        c.cx = w * 0.5f;
        c.cy = h * 0.5f;
        return c;
    }

    // the tip of a hand's stick and the foot angle of the kick pedal, for tests
    V3 stickTip (int hand) const { return tips[(size_t) hand]; }
    float stickReach (int hand) const { return len (P.tip[(size_t) hand] - P.hand[(size_t) hand]) / U; }   // metres
    V3 targetOf (int pad) const { return targets[(size_t) pad].point; }
    float kickPedalAngle() const { return kickAngle; }
    float leftKickPedalAngle() const { return kick2Angle; }
    float hatPedalAngle() const { return hatFootAngle; }

private:
    struct Target { V3 point; Limb limb = None; bool setsHat = false; float closure = 0.0f; };
    struct Hand { V3 contact, from; double lastHit = -100.0, gap = 10.0; int lastPad = -1; float vel = 0.6f; };
    struct Event { double t = -100.0; float vel = 0.0f; };

    std::array<Target, kPads> targets {};
    std::array<Hand, 2> hands {};   // 0 right, 1 left
    Event rightFoot, leftKick, hatChick, nod;

    // hair: locks hanging from the back and sides of the head, each a short chain of points (Verlet: gravity,
    // swing, keeping its shape, kept out of the head and shoulders). A few dozen points: cheap next to the drawing.
    static constexpr int kLocks = 36, kLockPts = 10;   // a full head of hair down to the waist
    struct Lock { V3 p[kLockPts], prev[kLockPts]; float ang = 0, height = 0; };
    std::array<Lock, kLocks> locks;
    bool hairInit = false, hairMoving = false;
    bool usedLeftKick = false, placed = false, posed = false;
    static constexpr double kLeftFootStays = 0.45;   // seconds the left foot stays on the second pedal after its last kick
    double hatCalled = -100.0;                       // the last hi-hat pedal stroke: the left foot goes back for it
    // foot technique per kick foot (FootTech.h), read from this foot's last strokes as they come
    std::array<perc::FootTech, 2> tech { perc::FootTech::HeelUp, perc::FootTech::HeelUp };
    std::array<double, 2> footLast { -100.0, -100.0 }, footPrev { -100.0, -100.0 }, techT { -100.0, -100.0 };
    std::array<float, 2> yaw {}, heelLift {}, slideFwd {};
    std::array<float, 2> kneeTurn {};   // how far each knee is turned out of the drums' way (radians, kept between frames)
    // the snare and toms as upright cylinders the legs stay out of (from place())
    struct LegObstacle { float cx, cz, r, y0, y1; };
    std::vector<LegObstacle> legObstacles;
    std::array<int, 2> swivelSide { 1, 1 };
    void footStroke (int f, double now, float v)
    {
        const double g1 = now - footLast[(size_t) f], g2 = footLast[(size_t) f] - footPrev[(size_t) f];
        auto& t = tech[(size_t) f];
        if (g1 <= perc::kSwivelGap && g2 <= perc::kSwivelGap) t = perc::FootTech::Swivel;
        else if (g1 <= perc::kSlideGap)                          t = perc::FootTech::Slide;
        else if (v < perc::kHeelDownVel && g1 >= perc::kHeelDownGap) t = perc::FootTech::HeelDown;
        else                                                      t = perc::FootTech::HeelUp;
        if (t == perc::FootTech::Swivel) swivelSide[(size_t) f] = -swivelSide[(size_t) f];   // the heel swings the other way
        footPrev[(size_t) f] = footLast[(size_t) f];
        footLast[(size_t) f] = now;
        techT[(size_t) f] = now;
    }
    // Feeling it: every hit adds to a running energy (lots of loud hits = high). Kicks and loud backbeats push the
    // head down (a damped spring, so it bangs and bounces back, and the hair whips): a nod when it's calm, a full
    // headbang when it's driving. A double-kick run at full energy spins the head round (once every two beats).
    // A hand with a moment free after an accent twirls its stick.
    static constexpr float kEnergyTau = 2.5f;
    static constexpr double kTwirlTime = 0.42;
    float energyLevel = 0.0f, bangA = 0.0f, bangV = 0.0f, spinAmt = 0.0f, spinPhase = 0.0f, pendingBang = 0.0f;
    double energyT = -100.0, lastBang = -100.0, beatGap = 0.5, lastTwirl = -100.0;
    std::array<double, 2> twirlStart { -100.0, -100.0 };
    int lastTwirlHand = 1, twirlCount = 0;
    void feel (double now, float v, bool beat)
    {
        energyLevel = energy (now) + 0.06f * v;
        energyLevel = std::min (energyLevel, 1.3f);
        energyT = now;
        const double gap = now - lastBang;
        if (! beat || gap < 0.27) return;
        if (gap < 1.2) beatGap += (std::clamp (gap, 0.27, 1.0) - beatGap) * 0.3;
        lastBang = now;
        const float e = energy (now);
        pendingBang += (1.0f + 18.0f * e * e) * v;   // radians a second, given to the spring at the next pose
    }
    double lastKickT = -100.0;
    std::array<double, 24> ahead {};   // expected kick times
    int nAhead = 0;
    bool lastKickLeft = false, doubleRun = false;
    int quickKicks = 0;
    float hatClosed = 1.0f, lastCc = -1.0f;
    double lastEvent = -100.0, lastUpdate = 0.0;

    float U = 3.0f, floorY = -1.0f, batterZ = 0.0f;
    V3 seat, kickCentre, kickHeel, kick2Heel, hatHeel, homeR, homeL;
    V3 torsoLean;
    float kickAngle = 0.4f, kick2Angle = 0.4f, hatFootAngle = 0.1f, leftOnKick = 0.0f;
    std::array<V3, 2> tips {};
    Mesh m;
    enum Mat { Skin, Shirt, Jeans, Shoe, Hair, Stick, Metal, Chrome, Felt, Seat, Eye, Belt, Sole, NumMats };

    static V3 up() { return { 0, 1, 0 }; }
    static V3 fwd() { return { 0, 0, 1 }; }
    static V3 right() { return { -1, 0, 0 }; }   // the drummer faces +z, so their right hand is at -x
    static constexpr float kPi = 3.14159265f;
    static constexpr float kStickFront = 0.31f;   // metres of stick in front of the hand
    static float deg (float d) { return d * kPi / 180.0f; }

    static int find (const Mesh& kit, const char* name)
    {
        for (size_t i = 0; i < kit.objs.size(); ++i)
        {
            std::string n;
            for (char c : kit.objs[i].name)
            {
                if (c == '.' || c == '_') break;
                n += (char) std::tolower ((unsigned char) c);
            }
            if (n == name) return (int) i;
        }
        return -1;
    }

    // rotates v toward `towards` (any vector not along v) by angle a
    static V3 tilt (V3 v, V3 towards, float a)
    {
        const V3 p = norm (towards - v * dot (towards, v));
        return v * std::cos (a) + p * std::sin (a);
    }
    // v turned around the unit axis k by angle a (right-handed)
    static V3 rot (V3 v, V3 k, float a)
    {
        const float c = std::cos (a), s1 = std::sin (a);
        return v * c + cross (k, v) * s1 + k * (dot (k, v) * (1.0f - c));
    }
    static float ease (double t, float tau) { return t <= 0 ? 0.0f : 1.0f - std::exp (-(float) t / tau); }

    // ------------------------------------------------------------------ pose
    struct Pose
    {
        V3 pelvis, chest, neck, head, shoulder[2], elbow[2], hand[2], tip[2];
        V3 hip[2], knee[2], ankle[2], toe[2];
        V3 headFwd, headUp { 0, 1, 0 }, spine { 0, 1, 0 };
        float mouth = 0.0f;   // 0 shut .. 1 wide open (shouting along)
    } P;

    // a run of three or more quick kicks starts within the next half second
    bool runComing (double now) const
    {
        for (int i = 0; i + 2 < nAhead; ++i)
        {
            const double t = ahead[(size_t) i];
            if (t < now - 0.02) continue;
            if (t - now > 0.5) break;
            if (ahead[(size_t) i + 1] - t < 0.17 && ahead[(size_t) i + 2] - ahead[(size_t) i + 1] < 0.17) return true;
        }
        return false;
    }

public:
    // just over the head (where the konnakol syllables are said)
    V3 overHead() const { return P.head + P.headUp * 0.2f; }
    V3 headAt() const { return P.head; }
    float unit() const { return U; }   // model units per metre
private:
    float hatTargetAngle() const { return deg (3.0f + 20.0f * (1.0f - hatClosed)); }

    void pose (double now, float dt)
    {
        // a 41 cm stick is held about a quarter of the way up: 31 cm in front of the hand, the butt behind it
        const float a = 0.29f * U, b = 0.27f * U, stick = kStickFront * U;
        auto smooth = [&] (float tau) { return 1.0f - std::exp (-dt / tau); };
        const float e = energy (now);

        // the head spring (about 2.6 Hz, bouncy) and the spin
        {
            const bool spinning = doubleRun && now - lastKickT < 0.3 && e > 0.7f;
            spinAmt += ((spinning ? 1.0f : 0.0f) - spinAmt) * smooth (spinning ? 0.5f : 0.8f);
            spinPhase = std::fmod (spinPhase + dt * kPi / (float) beatGap, 2.0f * kPi);
            bangV += pendingBang * (1.0f - 0.75f * spinAmt);
            pendingBang = 0.0f;
            const float w0 = 2.0f * kPi * 2.6f, zeta = 0.45f;
            const int n = std::max (1, (int) std::ceil (dt * 240.0f));
            const float h = dt / (float) n;
            for (int k = 0; k < n; ++k)
            {
                bangV += (-w0 * w0 * bangA - 2.0f * zeta * w0 * bangV) * h;
                bangA = std::clamp (bangA + bangV * h, -0.25f, 0.7f);
            }
        }

        // the feet: pedal angle up from the floor (heel down), 3 degrees = pressed
        auto pedal = [&] (const Event& k, float restDeg)
        {
            const double t = now - k.t;
            const float up = deg (3.0f) + (deg (restDeg + 8.0f * k.vel) - deg (3.0f)) * ease (t - 0.01, 0.07f);
            return t < 0.6 ? up : deg (restDeg);
        };
        kickAngle = pedal (rightFoot, 22.0f);
        kick2Angle = pedal (leftKick, 22.0f);
        const bool calledBack = hatCalled > leftKick.t && ! runComing (now);
        const float lk = ! calledBack && (now - leftKick.t < kLeftFootStays || runComing (now)) ? 1.0f : 0.0f;
        // a quick hop between the pedals (a drummer's foot gets there in well under a tenth of a second)
        leftOnKick += (lk - leftOnKick) * smooth (lk > leftOnKick ? 0.022f : 0.035f);
        {
            float target = hatTargetAngle();
            const double t = now - hatChick.t;
            if (t < 0.4) target = deg (3.0f) + (target - deg (3.0f)) * ease (t - 0.01, 0.06f);
            hatFootAngle += (target - hatFootAngle) * smooth (0.03f);
        }

        // where each hand's stick is: down on the target at a hit, then up and waiting
        V3 handAt[2], tipAt[2];
        for (int i = 0; i < 2; ++i)
        {
            auto& h = hands[(size_t) i];
            const double t = now - h.lastHit;
            const V3 home = i == 0 ? homeR : homeL;
            if (t > 1.6) h.contact = h.from + (home - h.from) * ease (t - 1.6, 0.45f);
            const float ready = deg (18.0f + 42.0f * h.vel), rest = deg (22.0f);
            float lift = ready * ease (t, 0.045f);
            if (t > 0.35) lift = rest + (ready - rest) * std::exp (-(float) (t - 0.35) / 0.3f);
            const V3 sh = seat + V3 { (i == 0 ? -1.0f : 1.0f) * 0.19f * U, 0.50f * U, 0.0f };
            V3 flat = h.contact - sh;
            flat.y = 0;
            flat = len (flat) < 1e-4f ? fwd() : norm (flat);
            // at the hit the stick points away from the drummer and a little down
            const V3 dc = tilt (flat, up() * -1.0f, deg (12.0f));
            const V3 handC = h.contact - dc * stick;
            const V3 dir = tilt (dc, up(), lift);
            handAt[i] = handC + up() * (0.10f * U * lift) - flat * (0.03f * U * lift);
            // a stick twirl: with a moment free after an accent (and the music going), one turn over the knuckles; only
            // when it is done before this hand's next stroke is due (going by its last gap), so it never gets cut off
            const bool fits = t + kTwirlTime + 0.05 < h.gap * 0.95;
            if (twirlStart[(size_t) i] < h.lastHit && t > 0.25 && t < 1.5 && fits && h.vel > 0.55f && e > 0.35f
                && now - lastTwirl > 2.2 && (lastTwirlHand != i || now - lastTwirl > 5.0))
            {
                twirlStart[(size_t) i] = now;
                lastTwirl = now;
                lastTwirlHand = i;
                ++twirlCount;
            }
            V3 sdir = dir;
            if (twirling (i, now))
            {
                const float u = (float) ((now - twirlStart[(size_t) i]) / kTwirlTime);
                const float turn = 2.0f * kPi * u * u * (3.0f - 2.0f * u);
                const V3 ax = norm (cross (dir, up()));
                sdir = rot (dir, ax, turn);
                handAt[i] = handAt[i] + up() * (0.04f * U * std::sin (kPi * u));   // the hand comes up a little to spin it
            }
            tipAt[i] = handAt[i] + sdir * stick;
        }

        // the torso leans and turns toward far targets (smoothed, so it sways rather than jumps)
        V3 lean { 0, 0, 0 };
        for (int i = 0; i < 2; ++i)
        {
            const V3 sh = seat + V3 { (i == 0 ? -1.0f : 1.0f) * 0.19f * U, 0.50f * U, 0.0f };
            const V3 d = handAt[i] - sh;
            const float over = len (d) - 0.86f * (a + b);
            if (over > 0) lean = lean + norm ({ d.x, 0.0f, d.z }) * over;
        }
        // a drummer sits up straight: upright at rest, at most about 8 degrees toward a far cymbal (the shoulder
        // and the stick sliding in the hand make up the rest of the reach)
        const float lmax = 0.07f * U;
        if (len (lean) > lmax) lean = norm (lean) * lmax;
        torsoLean = torsoLean + (lean - torsoLean) * smooth (len (lean) > len (torsoLean) ? 0.03f : 0.2f);

        // body
        const float nodNow = nod.vel * std::exp (-(float) std::max (0.0, now - nod.t) / 0.09f);
        // sitting on the sit bones, a little back of upright (about 13 degrees), relaxed rather than stiff
        P.pelvis = seat + up() * (0.11f * U) - fwd() * (0.01f * U);
        const V3 spinDir = fwd() * std::cos (spinPhase) + right() * -std::sin (spinPhase);   // forward, then to their left
        const V3 spine = norm (up() * (0.50f * U) - fwd() * (0.115f * U) + torsoLean + fwd() * (nodNow * 0.03f * U)
                               + fwd() * (bangA * 0.12f * U) + spinDir * (spinAmt * 0.04f * U));
        P.spine = spine;
        P.chest = P.pelvis + spine * (0.44f * U);
        const V3 across = norm (cross (spine, fwd()) * -1.0f);   // toward the drummer's left
        const V3 sideL = norm (right() * -1.0f - spine * dot (right() * -1.0f, spine));
        (void) across;
        for (int i = 0; i < 2; ++i)
            P.shoulder[i] = P.chest + sideL * ((i == 0 ? -1.0f : 1.0f) * 0.20f * U) - spine * (0.035f * U) - fwd() * (0.005f * U);
        P.neck = P.chest + spine * (0.09f * U);
        // the head comes forward of the leaning-back body and looks down at the kit; it bangs forward around the neck
        // and, spinning, circles round it (the face follows the circle)
        auto headRot = [&] (V3 v)
        {
            v = rot (v, { 1.0f, 0.0f, 0.0f }, bangA + nodNow * 0.3f);   // + = forward and down
            if (spinAmt > 0.001f)
                v = rot (v, norm (cross (up(), spinDir)), 0.45f * spinAmt);
            return v;
        };
        P.headFwd = norm (headRot (tilt (fwd(), up() * -1.0f, deg (14.0f))));
        P.headUp = norm (headRot (up()));
        P.head = P.neck + headRot (up() * (0.165f * U) + fwd() * (0.04f * U));
        // the mouth opens when it's loud: shouting along in a spin
        P.mouth += (std::clamp ((e - 0.55f) / 0.45f, 0.0f, 1.0f) * 0.6f + spinAmt * 0.4f - P.mouth) * smooth (0.12f);

        // arms: two bones, elbows out and down
        for (int i = 0; i < 2; ++i)
        {
            V3 hnd = handAt[i];
            V3 d = hnd - P.shoulder[i];
            // a shoulder reaches out a little toward a far target
            P.shoulder[i] = P.shoulder[i] + norm (d) * std::clamp (len (d) - 0.9f * (a + b), 0.0f, 0.07f * U);
            const V3 s = P.shoulder[i];
            d = hnd - s;
            float dl = len (d);
            const float reach = 0.995f * (a + b);
            if (dl > reach) { hnd = s + d * (reach / dl); dl = reach; d = hnd - s; }
            dl = std::max (dl, std::abs (a - b) + 0.01f * U);
            const V3 ax = norm (d);
            const float along = (a * a - b * b + dl * dl) / (2.0f * dl);
            const float hgt = std::sqrt (std::max (0.0f, a * a - along * along));
            // the elbow hangs down beside the body, a little out (not winged out at hand height, nor behind the back)
            // the elbow hangs down beside the body, a little out; if that would put it inside the chest (a hand crossing
            // to the far side), it swings further out until the upper arm clears the body
            const float side = i == 0 ? -1.0f : 1.0f;
            V3 elbow {};
            for (float out = 0.45f; out <= 2.01f; out += 0.25f)
            {
                const V3 pole0 = norm (sideL * (side * out) + up() * -1.0f + fwd() * -0.1f);
                const V3 pole = norm (pole0 - ax * dot (pole0, ax));
                elbow = s + ax * along + pole * hgt;
                // distance from the spine line (pelvis -> chest)
                const V3 rel = elbow - P.pelvis;
                const V3 offAxis = rel - spine * dot (rel, spine);
                if (len (offAxis) > 0.215f * U && dot (offAxis, sideL) * side > 0.0f) break;
            }
            P.elbow[i] = elbow;
            P.hand[i] = hnd;
            // an arm that falls a little short still lands the stick (it slides in the hand, up to 15 %)
            const V3 st = tipAt[i] - hnd;
            P.tip[i] = len (st) <= 1.15f * stick ? tipAt[i] : hnd + norm (st) * (1.15f * stick);
            tips[(size_t) i] = P.tip[i];
        }

        // legs: hips to the pedals, knees up and a little out
        // the foot lifts on its way over
        const V3 leftHeel = hatHeel + (kick2Heel - hatHeel) * leftOnKick + up() * (0.07f * U * std::sin (kPi * std::clamp (leftOnKick, 0.0f, 1.0f)));
        const float leftAngle = hatFootAngle + (kick2Angle - hatFootAngle) * leftOnKick;
        const V3 heels[2] { kickHeel, leftHeel };
        const float angles[2] { kickAngle, leftAngle };
        const float th = 0.43f * U, sn = 0.42f * U, foot = 0.25f * U;
        // foot technique (FootTech.h): heel up lifts the heel off the board (the leg drives), heel down keeps it on
        // (ankle only), a heel-toe slide moves the foot up the board for its second stroke, a swivel turns the heel
        // left and right around the ball of the foot, one stroke each way
        for (int i = 0; i < 2; ++i)
        {
            const double since = now - techT[(size_t) i];
            const bool recent = since < 0.5;
            const auto t = tech[(size_t) i];
            const float liftTarget = ! recent ? 0.03f * U
                                   : t == perc::FootTech::HeelDown ? 0.0f
                                   : t == perc::FootTech::HeelUp ? 0.075f * U : 0.05f * U;
            heelLift[(size_t) i] += (liftTarget - heelLift[(size_t) i]) * smooth (0.04f);
            const float yawTarget = recent && t == perc::FootTech::Swivel ? 0.32f * (float) swivelSide[(size_t) i] : 0.0f;
            yaw[(size_t) i] += (yawTarget - yaw[(size_t) i]) * smooth (0.018f);
            slideFwd[(size_t) i] = t == perc::FootTech::Slide && recent ? 0.05f * U * (float) std::exp (-since / 0.15) : 0.0f;
        }
        const float onKick[2] { 1.0f, std::clamp (leftOnKick, 0.0f, 1.0f) };   // the left foot only on the second pedal
        for (int i = 0; i < 2; ++i)
        {
            P.hip[i] = P.pelvis + V3 { (i == 0 ? -1.0f : 1.0f) * 0.10f * U, -0.04f * U, 0.02f * U };
            const V3 fdir = tilt (fwd(), up(), angles[i]);
            const float lift = heelLift[(size_t) i] * onKick[i], slide = slideFwd[(size_t) i] * onKick[i];
            const float turn = yaw[(size_t) i] * onKick[i];
            P.toe[i] = heels[i] + fdir * foot + up() * (0.03f * U) + fwd() * slide;
            // the heel swings around the ball of the foot: sideways by the swivel, up by the lift
            P.ankle[i] = heels[i] + up() * (0.07f * U + lift) + fwd() * (0.03f * U + slide + lift * 0.3f)
                         + right() * (std::sin (turn) * 0.2f * U);
            V3 d = P.ankle[i] - P.hip[i];
            float dl = std::min (len (d), 0.995f * (th + sn));
            const V3 ax = norm (d);
            const float along = (th * th - sn * sn + dl * dl) / (2.0f * dl);
            const float hgt = std::sqrt (std::max (0.0f, th * th - along * along));
            const V3 pole0 = norm (up() + fwd() * 0.6f + right() * (i == 0 ? 0.25f : -0.25f));
            const V3 pole = norm (pole0 - ax * dot (pole0, ax));
            // the knee turns around the hip-ankle line (the leg's only free way) until thigh and shin clear the snare
            // and the toms: the smallest turn that works, starting from last frame's so it doesn't flicker
            auto kneeAt = [&] (float ang)
            {
                const V3 q = pole * std::cos (ang) + cross (ax, pole) * std::sin (ang);   // the pole turned by `ang` about ax
                return P.hip[i] + ax * along + q * hgt;
            };
            auto inside = [&] (V3 k)
            {
                float worst = 0.0f;
                for (int seg = 0; seg < 2; ++seg)
                {
                    const V3 p0 = seg == 0 ? P.hip[i] : k, p1 = seg == 0 ? k : P.ankle[i];
                    const float lr = (seg == 0 ? 0.075f : 0.055f) * U;
                    for (int st = 0; st <= 6; ++st)
                    {
                        const V3 q = p0 + (p1 - p0) * ((float) st / 6.0f);
                        for (const auto& o : legObstacles)
                        {
                            if (q.y < o.y0 - lr || q.y > o.y1 + lr) continue;
                            const float dx = q.x - o.cx, dz = q.z - o.cz;
                            worst = std::max (worst, o.r + lr - std::sqrt (dx * dx + dz * dz));
                        }
                    }
                }
                return worst;
            };
            float& kt = kneeTurn[(size_t) i];
            if (inside (kneeAt (kt)) > 0.0f || std::abs (kt) > 0.0f)
            {
                float best = kt, bestIn = inside (kneeAt (kt)) + std::abs (kt) * 0.01f * U;
                for (int k = 0; k <= 28; ++k)
                    for (float sgn : { 1.0f, -1.0f })
                    {
                        const float ang = sgn * 0.05f * (float) k;
                        const float pen = inside (kneeAt (ang));
                        const float cost = pen + std::abs (ang) * 0.01f * U;   // clear first, then the least turned
                        if (cost < bestIn - 1e-6f) { bestIn = cost; best = ang; }
                    }
                // out of a drum at once; back toward the natural bend smoothly
                if (inside (kneeAt (kt)) > 0.0f) kt = best;
                else kt += (best - kt) * smooth (0.03f);
            }
            P.knee[i] = kneeAt (kt);
        }
        hair (dt);   // last: it is kept out of where the arms and body are now, not where they were
    }

    // the head's frame: forward (where it looks), its left, and up through the crown
    void headFrame (V3& f, V3& l, V3& u) const
    {
        f = P.headFwd;
        l = norm (cross (P.headUp, f)) * -1.0f;
        u = norm (cross (f, l)) * -1.0f;
        if (u.y < 0) u = u * -1.0f;
    }
    // where a lock starts on the scalp (ang around the head, 0 = the back; height = elevation, pi/2 = the crown) and
    // how it hangs at rest: over the hair cap and down, parted away from the face. Every point keeps its own thickness
    // off the cap and the skull, so no strand sinks into the head.
    V3 capCentre() const { return P.head + P.headUp * (0.042f * U) - P.headFwd * (0.032f * U); }
    static float lockRadius (int i) { return 0.03f * (1.0f - 0.65f * (float) i / (float) (kLockPts - 1)); }
    void keepOffHead (V3& p, int i) const
    {
        const float r = lockRadius (i) * U;
        auto out = [&] (V3 c, float rr)
        {
            const V3 e = p - c;
            const float el = len (e);
            if (el < rr && el > 1e-6f) p = c + e * (rr / el);
        };
        out (capCentre(), 0.1f * U + r);
        out (P.head - P.headUp * (0.03f * U) - P.headFwd * (0.005f * U), 0.097f * U + r);
        // the face: nothing hangs in front of it; a strand there is moved to the side
        V3 f, l, u;
        headFrame (f, l, u);
        const V3 e = p - P.head;
        const float side = dot (e, l), halfFace = 0.07f * U + r;
        if (dot (e, f) > -0.01f * U && std::abs (side) < halfFace && dot (e, u) < 0.06f * U)
            p = p + l * ((side >= 0.0f ? halfFace : -halfFace) - side);
    }
    void lockRest (const Lock& k, V3 rest[kLockPts]) const
    {
        V3 f, l, u;
        headFrame (f, l, u);
        const V3 around = l * std::sin (k.ang) - f * std::cos (k.ang);
        const V3 radial = norm (around * std::cos (k.height) + u * std::sin (k.height));
        rest[0] = capCentre() + radial * (0.1f * U + 0.6f * lockRadius (0) * U);
        // the way it falls: outward (never forward over the face) and down
        V3 h = around - f * (std::max (0.0f, dot (around, f)) * 1.8f);
        if (len (h) < 1e-3f) h = f * -1.0f;
        for (int i = 1; i < kLockPts; ++i)
        {
            // out from the scalp first, then straight down the back
            const V3 dir = norm (norm (h) * (0.55f * std::max (0.0f, 1.0f - (float) (i - 1) / 3.0f)) - up() * 1.0f);
            rest[i] = rest[i - 1] + dir * (kLockSeg * U);
            keepOffHead (rest[i], i);   // lying on the head
        }
    }
    static constexpr float kLockSeg = 0.09f;

    void hair (float dt)
    {
        if (! hairInit || dt >= 0.5f)
        {
            // the whole scalp: 8 around the crown, 15 on the upper ring (the front ones part to the sides), 13 low on
            // the back and sides
            for (int k = 0; k < kLocks; ++k)
            {
                auto& lk = locks[(size_t) k];
                if (k < 8)       { lk.height = 1.2f;  lk.ang = -2.5f + 5.0f * (float) k / 7.0f; }
                else if (k < 23) { lk.height = 0.6f;  lk.ang = -2.35f + 4.7f * (float) (k - 8) / 14.0f; }
                else             { lk.height = 0.0f;  lk.ang = -1.95f + 3.9f * (float) (k - 23) / 12.0f; }
                V3 rest[kLockPts];
                lockRest (lk, rest);
                for (int i = 0; i < kLockPts; ++i) lk.p[i] = lk.prev[i] = rest[i];
            }
            hairInit = true;
            hairMoving = false;
            dt = 1.0f / 60.0f;   // then one ordinary step from rest, so it starts outside the body too
        }
        const int steps = dt > 1.0f / 45.0f ? 2 : 1;
        const float h = dt / (float) steps;
        const V3 g = up() * (-9.8f * U * h * h);
        float moved = 0.0f;
        const V3 chestBall = P.chest + P.spine * (0.03f * U) - fwd() * (0.02f * U);
        for (int st = 0; st < steps; ++st)
            for (auto& lk : locks)
            {
                V3 rest[kLockPts];
                lockRest (lk, rest);
                lk.p[0] = lk.prev[0] = rest[0];
                for (int i = 1; i < kLockPts; ++i)
                {
                    const V3 v = (lk.p[i] - lk.prev[i]) * 0.9f;   // a little air drag
                    lk.prev[i] = lk.p[i];
                    // gravity, and its own shape (weaker toward the ends, which just hang)
                    lk.p[i] = lk.p[i] + v + g + (rest[i] - lk.p[i]) * (0.06f - 0.04f * (float) i / (float) (kLockPts - 1));
                }
                // off the head and face, outside the chest, the back, the shoulders, both arms and the hips (the body
                // as the capsules it is drawn with, plus the lock's own thickness)
                auto collide = [&] (int i)
                {
                    keepOffHead (lk.p[i], i);
                    const float lr = lockRadius (i) * U;
                    auto keepOut = [&] (V3 c, float r)
                    {
                        const V3 e = lk.p[i] - c;
                        const float el = len (e);
                        if (el < r && el > 1e-6f) lk.p[i] = c + e * (r / el);
                    };
                    auto keepOutSeg = [&] (V3 a, V3 b, float r)
                    {
                        const V3 ab = b - a;
                        const float tq = std::clamp (dot (lk.p[i] - a, ab) / std::max (1e-9f, dot (ab, ab)), 0.0f, 1.0f);
                        keepOut (a + ab * tq, r);
                    };
                    keepOut (chestBall, 0.2f * U);
                    keepOutSeg (P.pelvis + up() * (0.1f * U), P.chest, 0.175f * U + lr);
                    keepOutSeg (P.shoulder[0], P.shoulder[1], 0.075f * U + lr);
                    keepOutSeg (P.pelvis - up() * (0.05f * U), P.pelvis + up() * (0.1f * U), 0.15f * U + lr);
                    for (int s2 = 0; s2 < 2; ++s2)   // the arms last: they move most, and they're in front
                    {
                        keepOutSeg (P.shoulder[s2], P.elbow[s2], 0.065f * U + lr);
                        keepOutSeg (P.elbow[s2], P.hand[s2], 0.045f * U + lr);
                    }
                };
                for (int it = 0; it < 2; ++it)
                    for (int i = 1; i < kLockPts; ++i)
                    {
                        V3 d = lk.p[i] - lk.p[i - 1];
                        const float l = len (d);
                        if (l > 1e-6f) lk.p[i] = lk.p[i - 1] + d * (kLockSeg * U / l);
                        collide (i);
                    }
                for (int pass = 0; pass < 3; ++pass)   // last word to the body: nothing ends up inside it
                    for (int i = 1; i < kLockPts; ++i) collide (i);
                for (int i = 1; i < kLockPts; ++i) moved = std::max (moved, len (lk.p[i] - lk.prev[i]));
            }
        hairMoving = moved > 0.0004f * U;
    }

    // ------------------------------------------------------------------ mesh
    void buildMaterials()
    {
        m.mats.clear();
        auto add = [&] (const char* n, V3 kd, Material::Look look, float ks = 0.0f)
        {
            Material mt;
            mt.name = n; mt.kd = kd; mt.ks = { ks, ks, ks }; mt.ns = 50; mt.look = look;
            m.mats.push_back (mt);
        };
        add ("skin", { 0.62f, 0.36f, 0.24f }, Material::Head);
        add ("shirt", { 0.035f, 0.035f, 0.04f }, Material::Head);
        add ("jeans", { 0.05f, 0.075f, 0.13f }, Material::Head);
        add ("shoe", { 0.02f, 0.02f, 0.02f }, Material::Hardware);
        add ("hair", { 0.035f, 0.022f, 0.014f }, Material::Head);
        add ("stick", { 0.72f, 0.50f, 0.26f }, Material::Painted, 0.25f);
        add ("pedal", { 0.18f, 0.18f, 0.2f }, Material::Hardware);
        add ("chrome", { 0.8f, 0.8f, 0.8f }, Material::Chrome);
        add ("felt", { 0.85f, 0.85f, 0.82f }, Material::Head);
        add ("seat", { 0.03f, 0.03f, 0.03f }, Material::Hardware);
        add ("eye", { 1.0f, 1.0f, 1.0f }, Material::Painted, 0.6f);
        add ("belt", { 0.09f, 0.05f, 0.025f }, Material::Painted, 0.3f);
        add ("sole", { 0.75f, 0.73f, 0.68f }, Material::Head);
    }

    void addVertex (V3 p, V3 n) { m.pos.push_back (p); m.nrm.push_back (norm (n)); }
    void addTri (int a, int b, int c, int mat)
    {
        Tri t;
        t.v[0] = t.n[0] = a; t.v[1] = t.n[1] = b; t.v[2] = t.n[2] = c;
        t.mat = mat; t.obj = 0;
        m.tris.push_back (t);
    }

    // a capsule from a (radius ra) to b (radius rb): a tapered tube with round ends; a == b makes a sphere
    // a tapered tube through points (a lock of hair): one ring per point, closed at both ends; far fewer triangles
    // than a capsule per segment
    void strand (const V3* pts, int n, float r0, float r1, int mat, int sides = 4)
    {
        const int first = (int) m.pos.size();
        V3 prevU = norm (std::abs ((pts[1] - pts[0]).y) < 0.9f * len (pts[1] - pts[0]) ? cross (pts[1] - pts[0], up()) : cross (pts[1] - pts[0], fwd()));
        for (int i = 0; i < n; ++i)
        {
            const V3 t = norm (pts[std::min (i + 1, n - 1)] - pts[std::max (i - 1, 0)]);
            V3 u = prevU - t * dot (prevU, t);   // carried along so the tube does not twist
            u = len (u) > 1e-5f ? norm (u) : norm (cross (t, up()));
            prevU = u;
            const V3 w = cross (t, u);
            const float r = (r0 + (r1 - r0) * (float) i / (float) (n - 1)) * U;
            for (int sd = 0; sd < sides; ++sd)
            {
                const float ang = 2.0f * kPi * (float) sd / (float) sides;
                const V3 radial = u * std::cos (ang) + w * std::sin (ang);
                addVertex (pts[i] + radial * r, radial);
            }
        }
        const int tip = (int) m.pos.size();
        addVertex (pts[n - 1] + norm (pts[n - 1] - pts[n - 2]) * (r1 * U), norm (pts[n - 1] - pts[n - 2]));
        auto at = [&] (int i, int sd) { return first + i * sides + (sd % sides); };
        for (int i = 0; i + 1 < n; ++i)
            for (int sd = 0; sd < sides; ++sd)
            {
                addTri (at (i, sd), at (i + 1, sd), at (i + 1, sd + 1), mat);
                addTri (at (i, sd), at (i + 1, sd + 1), at (i, sd + 1), mat);
            }
        for (int sd = 0; sd < sides; ++sd) addTri (at (n - 1, sd), tip, at (n - 1, sd + 1), mat);
    }

    void capsule (V3 a, V3 b, float ra, float rb, int mat, int sides = 10)
    {
        V3 ax = b - a;
        const float l = len (ax);
        ax = l > 1e-6f ? ax * (1.0f / l) : up();
        const V3 u = norm (std::abs (ax.y) < 0.9f ? cross (ax, up()) : cross (ax, fwd()));
        const V3 w = cross (ax, u);
        constexpr int capRings = 3;
        const int first = (int) m.pos.size();
        addVertex (a - ax * ra, ax * -1.0f);
        int rings = 0;
        auto ring = [&] (V3 c, float r, float slope)
        {
            for (int s = 0; s < sides; ++s)
            {
                const float ang = 2.0f * kPi * (float) s / (float) sides;
                const V3 radial = u * std::cos (ang) + w * std::sin (ang);
                addVertex (c + radial * r, radial * std::cos (slope) + ax * std::sin (slope));
            }
            ++rings;
        };
        for (int k = capRings - 1; k >= 0; --k)   // the cap at a, from near the pole to the equator
        {
            const float ph = -0.5f * kPi * (float) k / (float) capRings;
            ring (a + ax * (ra * std::sin (ph)), ra * std::cos (ph), ph);
        }
        for (int k = 0; k < capRings; ++k)        // the cap at b
        {
            const float ph = 0.5f * kPi * (float) k / (float) capRings;
            ring (b + ax * (rb * std::sin (ph)), rb * std::cos (ph), ph);
        }
        addVertex (b + ax * rb, ax);
        const int last = (int) m.pos.size() - 1;
        auto at = [&] (int r, int s) { return first + 1 + r * sides + (s % sides); };
        for (int s = 0; s < sides; ++s)
        {
            addTri (first, at (0, s), at (0, s + 1), mat);
            addTri (last, at (rings - 1, s + 1), at (rings - 1, s), mat);
        }
        for (int r = 0; r + 1 < rings; ++r)
            for (int s = 0; s < sides; ++s)
            {
                addTri (at (r, s), at (r + 1, s), at (r + 1, s + 1), mat);
                addTri (at (r, s), at (r + 1, s + 1), at (r, s + 1), mat);
            }
    }

    // a box around c with half-axes x, y, z
    void box (V3 c, V3 x, V3 y, V3 z, int mat)
    {
        const V3 ax[3] { x, y, z };
        for (int f = 0; f < 3; ++f)
            for (float sgn : { -1.0f, 1.0f })
            {
                const V3 n = ax[f] * sgn, e1 = ax[(f + 1) % 3], e2 = ax[(f + 2) % 3];
                const int base = (int) m.pos.size();
                const V3 o = c + n;
                addVertex (o - e1 - e2, n); addVertex (o + e1 - e2, n); addVertex (o + e1 + e2, n); addVertex (o - e1 + e2, n);
                addTri (base, base + 1, base + 2, mat);
                addTri (base, base + 2, base + 3, mat);
            }
    }

    // a pedal: footboard from the heel at angle `ang`, and a beater swinging into the bass drum head
    void kickPedal (V3 heel, float ang, bool beater)
    {
        const V3 d = tilt (fwd(), up(), ang);
        const float L = 0.27f * U;
        const V3 side = right() * (0.045f * U);
        box (heel + up() * (0.008f * U) + fwd() * (L * 0.5f), side, up() * (0.008f * U), fwd() * (L * 0.5f), Metal);   // base plate
        box (heel + d * (L * 0.5f) + up() * (0.022f * U), side * 0.9f, up() * (0.008f * U), d * (L * 0.48f), Metal);    // footboard
        if (! beater) return;
        // the beater pivots above the front of the pedal; it is upright (on the head) when the pedal is down
        const V3 pivot { heel.x, floorY + 0.15f * U, batterZ - 0.07f * U };
        const float rod = std::clamp (kickCentre.y - pivot.y, 0.10f * U, 0.30f * U);
        const float touch = std::asin (std::clamp (0.07f * U / rod, 0.0f, 0.9f));
        const float swing = touch - (ang - deg (3.0f)) * 2.2f;
        const V3 head = pivot + tilt (up(), fwd(), swing) * rod;
        box ({ pivot.x, (pivot.y + floorY) * 0.5f, pivot.z }, right() * (0.07f * U), up() * ((pivot.y - floorY) * 0.5f), fwd() * (0.012f * U), Metal);
        capsule (pivot, head, 0.006f * U, 0.006f * U, Chrome, 6);
        capsule (head + right() * (0.025f * U), head - right() * (0.025f * U), 0.025f * U, 0.025f * U, Felt, 8);
    }

    // a short cylinder from a to b (flat ends with a small rounded edge): the throne's cushion
    void cylinder (V3 a, V3 b, float r, int mat, int sides = 20)
    {
        const V3 ax = norm (b - a);
        const V3 u = norm (std::abs (ax.y) < 0.9f ? cross (ax, up()) : cross (ax, fwd()));
        const V3 w = cross (ax, u);
        const float bev = std::min (r * 0.15f, len (b - a) * 0.3f);
        const int c0 = (int) m.pos.size();
        addVertex (a, ax * -1.0f);
        addVertex (b, ax);
        auto ring = [&] (V3 c, float rr, V3 n0)
        {
            const int base = (int) m.pos.size();
            for (int k = 0; k < sides; ++k)
            {
                const float t = 2.0f * kPi * (float) k / (float) sides;
                const V3 rad = u * std::cos (t) + w * std::sin (t);
                addVertex (c + rad * rr, norm (rad + n0));
            }
            return base;
        };
        const int r0 = ring (a, r - bev, ax * -1.5f), r1 = ring (a + ax * bev, r, { 0, 0, 0 });
        const int r2 = ring (b - ax * bev, r, { 0, 0, 0 }), r3 = ring (b, r - bev, ax * 1.5f);
        const int rings[4] { r0, r1, r2, r3 };
        for (int k = 0; k < sides; ++k)
        {
            const int k1 = (k + 1) % sides;
            addTri (c0, r0 + k1, r0 + k, mat);
            addTri (c0 + 1, r3 + k, r3 + k1, mat);
            for (int q = 0; q < 3; ++q)
            {
                addTri (rings[q] + k, rings[q] + k1, rings[q + 1] + k1, mat);
                addTri (rings[q] + k, rings[q + 1] + k1, rings[q + 1] + k, mat);
            }
        }
    }

    void build()
    {
        m.pos.clear(); m.nrm.clear(); m.tris.clear();
        // throne: a round padded cushion on a post and three legs
        const V3 seatTop = seat + up() * (0.02f * U);
        cylinder (seatTop - up() * (0.075f * U), seatTop, 0.165f * U, Seat);
        capsule ({ seat.x, floorY + 0.02f * U, seat.z }, seatTop - up() * (0.07f * U), 0.02f * U, 0.02f * U, Chrome, 8);
        for (int i = 0; i < 3; ++i)
        {
            const float ang = 2.0f * kPi * (float) i / 3.0f + 0.5f;
            capsule ({ seat.x, floorY + 0.12f * U, seat.z },
                     { seat.x + std::cos (ang) * 0.24f * U, floorY + 0.01f * U, seat.z + std::sin (ang) * 0.24f * U },
                     0.012f * U, 0.012f * U, Chrome, 6);
        }
        // pedals
        kickPedal (kickHeel, kickAngle, true);
        if (usedLeftKick) kickPedal (kick2Heel, kick2Angle, true);
        {
            const V3 d = tilt (fwd(), up(), hatFootAngle);
            box (hatHeel + d * (0.14f * U) + up() * (0.02f * U), right() * (0.04f * U), up() * (0.008f * U), d * (0.14f * U), Metal);
        }

        const V3 sp = P.spine, sideL = norm (cross (sp, fwd()) * -1.0f);   // toward the drummer's left
        const V3 back = norm (cross (sideL, sp));                             // out of the drummer's back
        // legs: thighs from the hips, knees, calves tapering to the ankles, sneakers with a white sole
        for (int i = 0; i < 2; ++i)
        {
            capsule (P.hip[i], P.knee[i], 0.088f * U, 0.062f * U, Jeans, 12);
            capsule (P.knee[i], P.ankle[i], 0.06f * U, 0.042f * U, Jeans, 12);
            const V3 fd = norm (P.toe[i] - P.ankle[i]);
            const V3 heel = P.ankle[i] - fwd() * (0.045f * U) - up() * (0.02f * U);
            capsule (heel, P.toe[i] - fd * (0.02f * U), 0.045f * U, 0.04f * U, Shoe, 10);
            const V3 sideF = norm (cross (fd, up()));
            box ((heel + P.toe[i]) * 0.5f - up() * (0.035f * U), sideF * (0.046f * U), up() * (0.012f * U),
                 (P.toe[i] - heel) * 0.55f, Sole);
        }
        // seat: the hips and two glutes resting on the cushion (not sunk into it)
        const V3 hipMid = (P.hip[0] + P.hip[1]) * 0.5f;
        capsule (P.hip[0], P.hip[1], 0.095f * U, 0.095f * U, Jeans, 12);
        for (int i = 0; i < 2; ++i)
        {
            const V3 g = hipMid + sideL * ((i == 0 ? -1.0f : 1.0f) * 0.07f * U) + back * (0.06f * U);
            const V3 gc { g.x, seatTop.y + 0.072f * U, g.z };
            capsule (gc - sideL * (0.012f * U), gc + sideL * (0.012f * U), 0.07f * U, 0.07f * U, Jeans, 12);
        }
        // torso: waist, belt, a ribcage wider than the waist (the back muscles as two tubes out to the shoulders)
        const V3 waist = P.pelvis + sp * (0.06f * U), mid = P.pelvis + sp * (0.25f * U);
        cylinder (P.pelvis + sp * (0.045f * U), P.pelvis + sp * (0.075f * U), 0.137f * U, Belt, 16);
        capsule (waist, mid, 0.13f * U, 0.145f * U, Shirt, 14);
        capsule (mid, P.chest - sp * (0.05f * U), 0.15f * U, 0.155f * U, Shirt, 14);   // its top stays under the neck
        for (int i = 0; i < 2; ++i)
            capsule (mid + sideL * ((i == 0 ? -1.0f : 1.0f) * 0.05f * U) + back * (0.02f * U), P.shoulder[i] - sp * (0.02f * U),
                     0.085f * U, 0.07f * U, Shirt, 12);
        capsule (P.shoulder[0], P.shoulder[1], 0.07f * U, 0.07f * U, Shirt, 12);
        // neck and head: an egg of a skull, jaw, nose, ears, eyes, hair swept back
        const V3 hf = P.headFwd, hu = P.headUp, hs = norm (cross (hu, hf)) * -1.0f;   // head forward, head's left
        capsule (P.chest + sp * (0.02f * U), P.head - hu * (0.05f * U), 0.052f * U, 0.046f * U, Skin, 10);   // the neck
        capsule (P.head - hu * (0.03f * U) - hf * (0.005f * U), P.head + hu * (0.035f * U) - hf * (0.012f * U), 0.095f * U, 0.09f * U, Skin, 14);
        const float drop = P.mouth * 0.025f * U;   // the jaw drops as the mouth opens
        capsule (P.head - hu * (0.055f * U) - hu * drop + hf * (0.045f * U), P.head - hu * (0.07f * U) - hu * drop + hf * (0.055f * U), 0.05f * U, 0.035f * U, Skin, 10);
        if (P.mouth > 0.08f)
            capsule (P.head - hu * (0.07f * U) + hf * (0.09f * U), P.head - hu * (0.07f * U + drop) + hf * (0.088f * U),
                     0.02f * U, 0.016f * U, Shoe, 8);
        capsule (P.head - hu * (0.005f * U) + hf * (0.088f * U), P.head - hu * (0.03f * U) + hf * (0.103f * U), 0.016f * U, 0.012f * U, Skin, 6);
        for (int i = 0; i < 2; ++i)
        {
            const float sd = i == 0 ? -1.0f : 1.0f;
            capsule (P.head + hs * (sd * 0.094f * U) - hf * (0.01f * U), P.head + hs * (sd * 0.094f * U) - hf * (0.01f * U) - hu * (0.02f * U),
                     0.022f * U, 0.018f * U, Skin, 6);   // ears
            // big plain white eyeballs
            capsule (P.head + hs * (sd * 0.04f * U) + hf * (0.07f * U) + hu * (0.016f * U),
                     P.head + hs * (sd * 0.04f * U) + hf * (0.07f * U) + hu * (0.017f * U), 0.024f * U, 0.024f * U, Eye, 10);
        }
        // a big droopy moustache down past the corners of the mouth, a tuft under the lip, thick eyebrows
        for (int i = 0; i < 2; ++i)
        {
            const float sd = i == 0 ? -1.0f : 1.0f;
            const V3 tuft = P.head - hu * (0.047f * U) + hf * (0.104f * U);
            const V3 side = P.head - hu * (0.055f * U) + hf * (0.094f * U) + hs * (sd * 0.032f * U);
            const V3 tip = P.head - hu * (0.088f * U) + hf * (0.078f * U) + hs * (sd * 0.046f * U);
            capsule (tuft, side, 0.016f * U, 0.015f * U, Hair, 8);
            capsule (side, tip, 0.015f * U, 0.009f * U, Hair, 8);
            const V3 b0 = P.head + hu * (0.046f * U) + hf * (0.083f * U) + hs * (sd * 0.014f * U);
            const V3 b1 = P.head + hu * (0.056f * U) + hf * (0.08f * U) + hs * (sd * 0.04f * U);
            const V3 b2 = P.head + hu * (0.05f * U) + hf * (0.066f * U) + hs * (sd * 0.066f * U);
            capsule (b0, b1, 0.011f * U, 0.012f * U, Hair, 6);
            capsule (b1, b2, 0.012f * U, 0.008f * U, Hair, 6);
        }
        capsule (P.head - hu * (0.083f * U + drop) + hf * (0.096f * U), P.head - hu * (0.1f * U + drop) + hf * (0.09f * U),
                 0.011f * U, 0.007f * U, Hair, 6);   // the tuft under the lip
        // hair: a cap over the top and back, a fringe falling forward
        capsule (P.head + hu * (0.04f * U) - hf * (0.03f * U), P.head + hu * (0.045f * U) - hf * (0.035f * U), 0.1f * U, 0.1f * U, Hair, 14);
        // the locks: tapering strands from the scalp
        for (const auto& lk : locks)
            strand (lk.p, kLockPts, lockRadius (0), lockRadius (kLockPts - 1), Hair, 5);
        // arms: deltoids, short sleeves, forearms, fists around the sticks
        for (int i = 0; i < 2; ++i)
        {
            const V3 ua = P.elbow[i] - P.shoulder[i];
            capsule (P.shoulder[i], P.shoulder[i] + ua * 0.45f, 0.068f * U, 0.058f * U, Shirt, 12);
            capsule (P.shoulder[i] + ua * 0.4f, P.elbow[i], 0.05f * U, 0.042f * U, Skin, 10);
            capsule (P.elbow[i], P.hand[i] - norm (P.hand[i] - P.elbow[i]) * (0.035f * U), 0.042f * U, 0.03f * U, Skin, 10);
            const V3 dir = norm (P.tip[i] - P.hand[i]);
            capsule (P.hand[i] - dir * (0.02f * U), P.hand[i] + dir * (0.025f * U), 0.036f * U, 0.034f * U, Skin, 8);
            capsule (P.hand[i] - dir * ((0.41f - kStickFront) * U), P.tip[i], 0.0085f * U, 0.006f * U, Stick, 6);
        }
    }
};
} // namespace perc3d
