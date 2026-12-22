#pragma once
// The guitarist on PedalForge's PLAYER screen: the PercForge drummer's look (big white eyes, moustache, waist-long
// hair) on a standing player with a double-cut guitar, who plays what the input plays (GuitarEar.h): the pick
// crosses the strings on every stroke (whole strums for chords, one string for a solo note), the fretting hand moves
// between the shapes from Fingering.h (three-jointed fingers just behind the frets, the index flat for a barre, the
// thumb behind the neck), and he feels it like the drummer: a nod when it's quiet, a headbang when it drives, the
// head spinning round on fast chugging, the neck raised for solos, an arm windmill after a big ringing chord.
// Plain C++, no JUCE, UI thread only; drawn by Kit3D.h (common/). Tested by tests/guitartest.cpp.
// The head and hair follow PercForge/Source/Drummer.h: keep the two looks in step.
#include "Kit3D.h"
#include "Fingering.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace perc3d
{
class Guitarist
{
public:
    static constexpr float kPi = 3.14159265f;
    static constexpr float L = 0.648f;   // scale length (m)

    Guitarist()
    {
        mats();
        fingering::Fingering rest;
        rest.base = 3;
        handTo = handFrom = solveHand (rest, frameAt (0.0f, 0.0f, 0.0f));
        pose (0.0, 1.0f);
        build();
    }

    // ------------------------------------------------------------------ what he plays
    // a pick stroke across strings fromString .. toString (fractional; 0 = low E .. 5 = high e)
    void stroke (double now, float vel, float fromString, float toString, bool chord)
    {
        vel = std::clamp (vel, 0.05f, 1.0f);
        const double gap = now - lastStroke;
        strokeFrom = fromString;
        strokeTo = toString;
        strokeT = now;
        strokeChord = chord;
        strokeGap = gap;
        lastStroke = now;
        lastEvent = now;
        energyLevel = std::min (1.3f, energy (now) + 0.16f * vel);
        energyT = now;
        // a bang on the beat (not on every chug), harder the more it drives
        if (now - lastBang >= 0.27)
        {
            if (now - lastBang < 1.2) beatGap += (std::clamp (now - lastBang, 0.27, 1.0) - beatGap) * 0.3;
            lastBang = now;
            const float e = energy (now);
            pendingBang += (1.0f + 18.0f * e * e) * vel;
        }
        // a big chord left ringing: the arm goes round
        if (windT > now - kWindTime) windT = -100.0;   // playing again ends a windmill
        // only a chord that stands out (harder than the playing around it) and only if nothing follows it soon
        const bool accent = vel > 0.8f && vel > avgVel + 0.08f;
        windArmed = chord && accent && energy (now) > 0.5f && now - windT > 5.0 ? now : -100.0;
        avgVel += (vel - avgVel) * 0.3f;
    }
    // the fretting hand: a chord shape or one note (solo = single notes: the neck comes up a little)
    // legato = no pick (a hammer-on, pull-off or slide step): the finger moves quicker
    void fret (const fingering::Fingering& f, double now, bool solo, bool legato = false)
    {
        soloing = solo;
        lastEvent = now;
        if (f.sameAs (shape) && shapeSet) return;
        shape = f;
        shapeSet = true;
        handFrom = handNow;
        handTo = solveHand (f, frameAt (0.0f, 0.0f, 0.0f));
        handT = now;
        handBlend = legato ? 0.045 : 0.085;
        bendTarget = 0.0f;
    }
    // the fretting finger pushes its string across the board: semitones above the fretted note (vibrato = a
    // wobbling bend); 0 lets go
    void bend (float semitones, double now)
    {
        bendTarget = std::clamp (semitones, 0.0f, 3.0f);
        lastEvent = now;
    }
    // the picking hand's palm rests on the strings by the bridge for a while (palm-muted notes)
    void palmMute (double now) { muteUntil = now + 0.6; lastEvent = now; }
    float bendAmount() const { return bendNow; }
    float muteAmount() const { return muteNow; }
    // the string the bending finger presses and how far across it went (m), for tests
    int bendString() const { return leadString; }

    // poses him at `now` and rebuilds the mesh; false once nothing moves (nothing to redraw)
    bool update (double now)
    {
        const double since = now - lastEvent;
        if (posed && since > 4.0 && ! (hairMoving && since < 8.0)) return false;
        const float dt = posed ? (float) std::clamp (now - lastUpdate, 0.0, 0.1) : 1.0f;
        lastUpdate = now;
        pose (now, dt);
        build();
        posed = true;
        return true;
    }

    const Mesh& mesh() const { return m; }
    // the hand close-up leaves the long hair out (it hangs between the camera and the neck when he looks down)
    void setCloseUp (bool on) { if (on != closeUp) { closeUp = on; build(); } }

    // the guitar's frame: n = along the neck to the headstock, f = out of the fretboard, a = across to the low E
    struct Frame { V3 nut, n, f, a; };
    const Frame& frame() const { return G; }
    V3 world (V3 l) const { return G.nut - G.n * l.x + G.a * l.y + G.f * l.z; }
    // the fretting hand, for the close-up camera: the middle of its fingertips
    V3 handCentre() const
    {
        V3 c {};
        for (int i = 0; i < 4; ++i) c = c + world (handNow.j[i][3]);
        return c * 0.25f;
    }

    // for tests
    V3 fingertip (int i) const { return world (handNow.j[i][3]); }
    // where finger i (0 = index) should press for the current shape (its string, just behind its fret); false if free
    bool fingerTarget (int i, V3& p) const
    {
        for (int s = 0; s < 6; ++s)
            if (shape.finger[s] == i + 1 && shape.fret[s] > 0 && ! (i == 0 && shape.barre > 0))
            {
                p = world (tipOn ((float) s, shape.fret[s]));
                return true;
            }
        return false;
    }
    V3 pickTip() const { return world (pickL); }
    V3 pickingHand() const { return P.fist; }
    V3 stringPoint (float s, float d) const { return world ({ d, acrossOf (s, d), 0.0035f }); }
    float energy (double now) const { return std::min (1.0f, energyLevel * (float) std::exp (-(now - energyT) / 2.5)); }
    float headBang() const { return bangA; }
    float headSpin() const { return spinAmt; }
    int windmills() const { return windCount; }
    float neckRaise() const { return raise; }

private:
    // ------------------------------------------------------------------ state
    enum Mat { Skin, Shirt, Hair, Eye, Body, Guard, Board, Fret, Str, Maple, Pickup, Chrome, Pick, Jeans, Dark, Shoe, Sole, Nail, Knuckle, NumMats };
    Mesh m;
    Frame G;
    struct HandPose { V3 j[4][4]; V3 th[3]; V3 wrist; };   // guitar-local: x = from the nut toward the bridge, y = across, z = up off the board
    HandPose handFrom, handTo, handNow;
    double handT = -100.0, handBlend = 0.085, muteUntil = -100.0;
    float bendTarget = 0.0f, bendNow = 0.0f, muteNow = 0.0f;
    int leadString = -1;   // the string the bending finger is on (-1: none)
    float leadD = 0.0f;    // and where along the neck it presses
    fingering::Fingering shape;
    bool shapeSet = false, soloing = false, closeUp = false;

    double strokeT = -100.0, lastStroke = -100.0, strokeGap = 10.0, lastEvent = -100.0, lastUpdate = 0.0;
    float strokeFrom = 0.0f, strokeTo = 5.0f;
    bool strokeChord = true, posed = false;
    V3 pickL { L - 0.16f, 0.0f, 0.03f };

    float energyLevel = 0.0f, bangA = 0.0f, bangV = 0.0f, spinAmt = 0.0f, spinPhase = 0.0f, pendingBang = 0.0f, raise = 0.0f;
    double energyT = -100.0, lastBang = -100.0, beatGap = 0.5;
    static constexpr double kWindTime = 0.85;
    float avgVel = 0.5f;
    double windArmed = -100.0, windT = -100.0;
    int windCount = 0;

    struct Pose
    {
        V3 pelvis, chest, neck, head, headFwd, headUp { 0, 1, 0 }, spine { 0, 1, 0 };
        V3 shoulder[2], elbow[2], wristP[2], hip[2], knee[2], ankle[2];
        V3 fist, fistX, fistY;   // the picking hand: centre and its axes
        float mouth = 0.0f;
    } P;

    static constexpr int kLocks = 36, kLockPts = 10;
    static constexpr float kLockSeg = 0.09f;
    struct Lock { V3 p[kLockPts], prev[kLockPts]; float ang = 0, height = 0; };
    std::array<Lock, kLocks> locks;
    bool hairInit = false, hairMoving = false;

    static V3 up() { return { 0, 1, 0 }; }
    static V3 fwd() { return { 0, 0, 1 }; }
    static V3 left() { return { 1, 0, 0 }; }   // facing +z, their left is +x
    static V3 rot (V3 v, V3 k, float ang)
    {
        const float c = std::cos (ang), s = std::sin (ang);
        return v * c + cross (k, v) * s + k * (dot (k, v) * (1.0f - c));
    }
    static float ease (double t, float tau) { return t <= 0 ? 0.0f : 1.0f - std::exp (-(float) t / tau); }
    static float smoothstep (float u) { u = std::clamp (u, 0.0f, 1.0f); return u * u * (3.0f - 2.0f * u); }
    static float fretDist (int k) { return L * (1.0f - std::pow (2.0f, -(float) k / 12.0f)); }
    static float stringSpan (float d) { return 0.035f + 0.017f * d / L; }
    static float acrossOf (float s, float d) { return stringSpan (d) * (2.5f - s) / 5.0f; }
    static V3 tipOn (float s, int k)
    {
        const float d0 = fretDist (k - 1), d1 = fretDist (k), d = d1 - 0.3f * (d1 - d0);
        return { d, acrossOf (s, d), 0.0085f };
    }

    // the guitar hangs on the strap: it leans with the body (lean, radians forward), the neck comes up (raise) and
    // swings a little toward the audience (turn)
    Frame frameAt (float lean, float raiseBy, float turn) const
    {
        V3 n = norm ({ 0.86f, 0.42f, 0.22f });
        const V3 f0 = norm (V3 { 0, 0, 1 } - n * n.z);
        V3 f = norm (f0 + up() * 0.12f - n * dot (f0 + up() * 0.12f, n));
        V3 bridge { -0.13f, 1.0f, 0.24f };
        const V3 pelvis { 0, 0.98f, 0 };
        // the neck up around the body's middle, then the whole guitar leans with the player
        const V3 bodyC = bridge + n * 0.1f;
        n = rot (n, f, raiseBy);
        n = rot (n, up(), turn);
        f = rot (f, up(), turn);
        bridge = bodyC - n * 0.1f;
        const V3 ax = left();
        n = rot (n, ax, lean);
        f = rot (f, ax, lean);
        bridge = pelvis + rot (bridge - pelvis, ax, lean);
        Frame fr;
        fr.n = norm (n);
        fr.f = norm (f - fr.n * dot (f, fr.n));
        fr.a = cross (fr.f, fr.n);
        fr.nut = bridge + fr.n * L;
        return fr;
    }

    // ------------------------------------------------------------------ the fretting hand (solved once per shape)
    struct FingerDims { float l[3]; float r0, r1; };
    // an adult hand, knuckle (MCP) to tip: proximal, middle, distal (about 1 : 0.6 : 0.5), radius at knuckle / tip
    static constexpr FingerDims kFingers[4] {
        { { 0.040f, 0.024f, 0.020f }, 0.0090f, 0.0072f },   // index
        { { 0.045f, 0.028f, 0.021f }, 0.0092f, 0.0074f },   // middle
        { { 0.042f, 0.026f, 0.021f }, 0.0088f, 0.0071f },   // ring
        { { 0.033f, 0.020f, 0.018f }, 0.0078f, 0.0063f },   // little
    };
    // the knuckles across the back of the hand: about 2 cm apart, the middle one furthest out, the little one set back
    static constexpr float kKnuckleGap = 0.02f;
    static constexpr float kKnuckleBack[4] { 0.004f, 0.0f, 0.003f, 0.011f };

    // three bones from knuckle K to tip T (guitar-local), in the plane of K, T and "up": the knuckle rises and the
    // tip comes down onto the string; flat = a barre (as straight as it goes). A small grid search.
    static void finger (V3 K, V3 T, const FingerDims& fd, bool flat, V3 out[4])
    {
        const V3 h { 0, 0, 1 };
        const V3 d = T - K;
        V3 e1 { d.x, d.y, 0.0f };
        e1 = len (e1) < 1e-5f ? V3 { -1, 0, 0 } : norm (e1);
        const float tx = dot (d, e1), ty = d.z;
        float best = 1e9f, bA = 0.0f, bB = 0.0f;
        const float bMax = flat ? 0.6f : 1.9f;
        for (int i = 0; i <= 100; ++i)
            for (int j = 0; j <= 80; ++j)
            {
                const float A = -0.6f + 2.0f * (float) i / 100.0f, B = bMax * (float) j / 80.0f, C = 0.7f * B;
                const float endA = A - B - C;
                const float x = fd.l[0] * std::cos (A) + fd.l[1] * std::cos (A - B) + fd.l[2] * std::cos (endA);
                const float y = fd.l[0] * std::sin (A) + fd.l[1] * std::sin (A - B) + fd.l[2] * std::sin (endA);
                const float miss = (x - tx) * (x - tx) + (y - ty) * (y - ty);
                const float poseCost = flat ? 0.0004f * B * B : 0.00012f * (endA + 1.35f) * (endA + 1.35f);
                if (miss + poseCost < best) { best = miss + poseCost; bA = A; bB = B; }
            }
        const float angs[3] { bA, bA - bB, bA - bB - 0.7f * bB };
        out[0] = K;
        for (int k = 0; k < 3; ++k)
            out[k + 1] = out[k] + (e1 * std::cos (angs[k]) + h * std::sin (angs[k])) * fd.l[k];
    }

    static HandPose solveHand (const fingering::Fingering& ch, const Frame&)
    {
        const int base = std::max (1, ch.barre > 0 ? ch.barre : ch.base);
        V3 targets[4];
        bool used[4] {};
        for (int s = 0; s < 6; ++s)
        {
            const int fi = ch.finger[s];
            if (fi < 1 || ch.fret[s] < 1 || (fi == 1 && ch.barre > 0)) continue;
            targets[fi - 1] = tipOn ((float) s, ch.fret[s]);
            used[fi - 1] = true;
        }
        // the hand sits where its fingers have to go; the knuckles keep a real hand's spacing (index toward the nut)
        // and the fingers fan out from them to their frets
        float centre = 0.0f;
        for (int i = 0; i < 4; ++i)
        {
            const int lane = base + i;
            const float x = used[i] ? targets[i].x : 0.5f * (fretDist (lane) + fretDist (lane - 1));
            centre += (x - ((float) i - 1.5f) * kKnuckleGap) * 0.25f;
        }
        V3 K[4];
        for (int i = 0; i < 4; ++i)
        {
            const float d = centre + ((float) i - 1.5f) * kKnuckleGap;
            // the knuckle sits a comfortable reach back from its string (further under the neck for the high strings)
            float y = used[i] ? std::min (-(0.5f * stringSpan (d) + 0.012f), targets[i].y - 0.052f) : -(0.5f * stringSpan (d) + 0.017f);
            y -= kKnuckleBack[i];
            K[i] = { d, y, 0.022f };
        }
        if (ch.barre > 0)
        {
            const float d0 = fretDist (ch.barre - 1), d1 = fretDist (ch.barre), d = d1 - 0.25f * (d1 - d0);
            targets[0] = { d, acrossOf ((float) ch.barreFrom - 0.75f, d), 0.0085f };
            const float reach = kFingers[0].l[0] + kFingers[0].l[1] + kFingers[0].l[2];
            K[0] = targets[0] - V3 { 0, 0.97f * reach, 0 } + V3 { 0, 0, -0.002f };
            used[0] = true;
        }
        for (int i = 0; i < 4; ++i)
            if (! used[i])
            {
                const int lane = base + i;
                const float dl = 0.5f * (fretDist (lane) + fretDist (lane - 1));
                targets[i] = { dl, acrossOf (3.6f + 0.25f * (float) i, dl), 0.026f };
            }
        HandPose hp;
        for (int i = 0; i < 4; ++i) finger (K[i], targets[i], kFingers[i], ch.barre > 0 && i == 0, hp.j[i]);
        const V3 kc = (K[0] + K[1] + K[2] + K[3]) * 0.25f;
        hp.wrist = kc + V3 { -0.012f, -0.075f, -0.03f };
        const float dm = K[1].x;
        hp.th[2] = { dm + 0.006f, 0.004f, -0.03f };                   // behind the neck, opposite the middle finger
        hp.th[0] = hp.wrist + V3 { -0.022f, 0.012f, -0.012f };
        hp.th[1] = (hp.th[0] + hp.th[2]) * 0.5f + V3 { 0.0f, -0.012f, -0.008f };
        return hp;
    }

    // ------------------------------------------------------------------ pose
    void pose (double now, float dt)
    {
        auto smooth = [&] (float tau) { return 1.0f - std::exp (-dt / tau); };
        const float e = energy (now);

        // feel: the head spring (a bang on the beat), a spin on fast chugging at full energy
        {
            const bool chugging = strokeGap < 0.18 && now - lastStroke < 0.3 && e > 0.75f;
            spinAmt += ((chugging ? 1.0f : 0.0f) - spinAmt) * smooth (chugging ? 0.5f : 0.8f);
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
            const float raiseTo = (soloing && now - lastEvent < 2.0 ? 0.12f : 0.0f) + 0.08f * e;
            raise += (raiseTo - raise) * smooth (0.4f);
        }

        // body: standing, knees giving with the bang
        const float bob = std::max (0.0f, bangA) * 0.035f;
        P.pelvis = V3 { 0, 0.98f - bob, 0 };
        const V3 spinDir = fwd() * std::cos (spinPhase) + left() * std::sin (spinPhase);
        P.spine = norm (up() * 0.38f + fwd() * (0.012f + bangA * 0.09f) + spinDir * (spinAmt * 0.03f));
        P.chest = P.pelvis + P.spine * 0.38f;
        for (int i = 0; i < 2; ++i)
            P.shoulder[i] = P.chest + left() * (i == 0 ? -0.19f : 0.19f) + P.spine * 0.08f;
        P.neck = P.chest + P.spine * 0.09f;
        const float lean = std::atan2 (dot (P.spine, fwd()), dot (P.spine, up()));
        G = frameAt (lean, raise, 0.05f * std::sin (spinPhase) * spinAmt);
        for (int i = 0; i < 2; ++i)
        {
            const float sd = i == 0 ? -1.0f : 1.0f;
            P.hip[i] = P.pelvis + left() * (sd * 0.1f) - up() * 0.04f;
            P.ankle[i] = V3 { sd * 0.17f, 0.09f, -0.02f };
            P.knee[i] = (P.hip[i] + P.ankle[i]) * 0.5f + fwd() * (0.03f + bob * 1.4f) + left() * (sd * 0.02f);
        }

        // the head: looks down at the fretboard (more at the hand in a solo); bangs around the neck, spins round
        const float turn = soloing ? 0.6f : 0.45f, nodBase = soloing ? 0.5f : 0.4f;
        auto headRot = [&] (V3 v)
        {
            v = rot (v, left(), nodBase + bangA);
            v = rot (v, up(), turn * (1.0f - spinAmt));
            if (spinAmt > 0.001f) v = rot (v, norm (cross (up(), spinDir)), 0.45f * spinAmt);
            return v;
        };
        P.headFwd = norm (headRot (fwd()));
        P.headUp = norm (headRot (up()));
        P.head = P.neck + headRot (up() * 0.11f + up() * 0.055f + fwd() * 0.04f);
        P.mouth += (std::clamp ((e - 0.55f) / 0.45f, 0.0f, 1.0f) * 0.6f + spinAmt * 0.4f - P.mouth) * smooth (0.12f);
        hair (dt);

        // the fretting hand glides to its new shape, the fingers lifting off the strings on the way
        {
            const float u = smoothstep ((float) ((now - handT) / handBlend));
            const float lift = 0.012f * std::sin (kPi * u);
            for (int i = 0; i < 4; ++i)
                for (int k = 0; k < 4; ++k)
                    handNow.j[i][k] = handFrom.j[i][k] + (handTo.j[i][k] - handFrom.j[i][k]) * u + V3 { 0, 0, k > 0 ? lift * (float) k / 3.0f : 0.0f };
            for (int k = 0; k < 3; ++k) handNow.th[k] = handFrom.th[k] + (handTo.th[k] - handFrom.th[k]) * u;
            handNow.wrist = handFrom.wrist + (handTo.wrist - handFrom.wrist) * u;
            // a bend: the finger on the highest fretted string pushes it across (the high strings toward the low E,
            // the low ones the other way, as guitarists do), the fingers behind it help, the wrist turns a little
            bendNow += (bendTarget - bendNow) * smooth (0.02f);
            leadString = -1;
            int leadFinger = -1;
            for (int s = 5; s >= 0 && leadString < 0; --s)
                if (shape.fret[s] > 0 && shape.finger[s] > 0) { leadString = s; leadFinger = shape.finger[s] - 1; }
            if (! soloing) leadString = -1;   // chords: no bends shown (a strum is rarely one clear pitch)
            if (leadString >= 0 && bendNow > 0.005f)
            {
                const float push = 0.0038f * bendNow * (leadString >= 3 ? 1.0f : -1.0f);
                for (int i = 0; i < 4; ++i)
                {
                    const float w = i == leadFinger ? 1.0f : i < leadFinger ? 0.75f : 0.35f;
                    for (int k = 1; k < 4; ++k) handNow.j[i][k].y += push * w * (0.4f + 0.2f * (float) k);
                    handNow.j[i][0].y += push * w * 0.3f;
                }
                handNow.wrist.y += push * 0.3f;
                leadD = handNow.j[leadFinger][3].x;
            }
            if (bendNow <= 0.005f) leadString = -1;
        }

        // palm mute: the hand slides back to the bridge and rests on the strings
        muteNow += ((now < muteUntil ? 1.0f : 0.0f) - muteNow) * smooth (0.06f);
        // the pick: across the strings on a stroke, then off them, then waiting over the middle
        {
            const double t = now - strokeT;
            const float dur = strokeChord ? 0.045f : 0.025f;
            const float d = L - 0.16f + 0.1f * muteNow;
            const float dir = strokeTo >= strokeFrom ? 1.0f : -1.0f;
            const float c0 = acrossOf (strokeFrom - 0.5f * dir, d), c1 = acrossOf (strokeTo + 0.5f * dir, d);
            V3 target;
            if (t < dur)
            {
                const float u = smoothstep ((float) (t / dur));
                target = { d, c0 + (c1 - c0) * u, 0.006f - 0.005f * std::sin (kPi * u) };
                pickL = target;
            }
            else
            {
                const float rest = t > 1.5 ? 0.03f : 0.006f + 0.012f * ease (t - dur, 0.06f);
                const float restC = t > 1.5 ? acrossOf (2.5f, d) : c1;
                target = { d, restC, rest };
                pickL = pickL + (target - pickL) * smooth (0.04f);
            }
        }

        // the picking hand: a loose fist holding the pick, or the arm going round (a windmill)
        V3 fist = world (pickL) + G.f * (0.05f - 0.018f * muteNow) - G.a * 0.01f;
        P.fistX = G.a;
        P.fistY = G.f;
        if (windArmed > 0.0 && now - lastStroke > 0.7 && now - windArmed < 3.0 && windT < now - kWindTime)
        {
            windT = now;
            windArmed = -100.0;
            ++windCount;
        }
        if (now - windArmed >= 3.0) windArmed = -100.0;
        if (now - windT < kWindTime)
        {
            // one turn of the arm, over the top from behind and down onto the strings
            const float u = (float) ((now - windT) / kWindTime);
            const float th = 0.7f - 2.0f * kPi * smoothstep (u);
            const V3 c = P.shoulder[0] - left() * 0.08f;
            const V3 Fw = norm (fwd() - left() * 0.25f);
            const V3 onCircle = c + (Fw * std::sin (th) - up() * std::cos (th)) * 0.56f;
            const float blend = std::min (smoothstep (u / 0.15f), smoothstep ((1.0f - u) / 0.15f));
            fist = fist + (onCircle - fist) * blend;
            P.fistX = norm (cross (Fw, up())) * -1.0f;
            P.fistY = norm (onCircle - c);
        }
        P.fist = fist;
        // the wrist sits back toward the elbow: over the body while playing, inside the circle while it goes round
        V3 wristAt = fist + G.n * 0.05f + G.f * 0.03f + G.a * 0.03f;
        if (now - windT < kWindTime) wristAt = fist - P.fistY * 0.06f;
        arm (0, wristAt);
        arm (1, world (handNow.wrist));
    }

    // shoulder -> elbow -> wrist (upper arm 0.29, forearm 0.27): the elbow hangs down and out
    void arm (int i, V3 w)
    {
        const float A = 0.29f, B = 0.27f;
        const V3 s = P.shoulder[i];
        V3 d = w - s;
        const float dl = std::clamp (len (d), 0.05f, 0.995f * (A + B));
        const V3 ax = norm (d);
        const float along = (A * A - B * B + dl * dl) / (2.0f * dl);
        const float hgt = std::sqrt (std::max (0.0f, A * A - along * along));
        const V3 pole0 = norm (V3 { i == 0 ? -0.6f : 0.6f, -1.0f, -0.3f });
        const V3 pole = norm (pole0 - ax * dot (pole0, ax));
        P.elbow[i] = s + ax * along + pole * hgt;
        P.wristP[i] = s + ax * std::min (len (d), 0.995f * (A + B));
    }

    // ------------------------------------------------------------------ hair (as the drummer's)
    void headFrame (V3& f, V3& l, V3& u) const
    {
        f = P.headFwd;
        l = norm (cross (P.headUp, f)) * -1.0f;
        u = norm (cross (f, l)) * -1.0f;
        if (u.y < 0) u = u * -1.0f;
    }
    V3 capCentre() const { return P.head + P.headUp * 0.042f - P.headFwd * 0.032f; }
    static float lockRadius (int i) { return 0.03f * (1.0f - 0.65f * (float) i / (float) (kLockPts - 1)); }
    void keepOffHead (V3& p, int i) const
    {
        const float r = lockRadius (i);
        auto out = [&] (V3 c, float rr) { const V3 e = p - c; const float el = len (e); if (el < rr && el > 1e-6f) p = c + e * (rr / el); };
        out (capCentre(), 0.1f + r);
        out (P.head - P.headUp * 0.03f - P.headFwd * 0.005f, 0.097f + r);
        V3 f, l, u;
        headFrame (f, l, u);
        const V3 e = p - P.head;
        const float side = dot (e, l), halfFace = 0.07f + r;
        if (dot (e, f) > -0.01f && std::abs (side) < halfFace && dot (e, u) < 0.06f)
            p = p + l * ((side >= 0.0f ? halfFace : -halfFace) - side);
    }
    void lockRest (const Lock& k, V3 rest[kLockPts]) const
    {
        V3 f, l, u;
        headFrame (f, l, u);
        const V3 around = l * std::sin (k.ang) - f * std::cos (k.ang);
        const V3 radial = norm (around * std::cos (k.height) + u * std::sin (k.height));
        rest[0] = capCentre() + radial * (0.1f + 0.6f * lockRadius (0));
        V3 h = around - f * (std::max (0.0f, dot (around, f)) * 1.8f);
        if (len (h) < 1e-3f) h = f * -1.0f;
        for (int i = 1; i < kLockPts; ++i)
        {
            const V3 dir = norm (norm (h) * (0.55f * std::max (0.0f, 1.0f - (float) (i - 1) / 3.0f)) - up());
            rest[i] = rest[i - 1] + dir * kLockSeg;
            keepOffHead (rest[i], i);
        }
    }
    void hair (float dt)
    {
        if (! hairInit || dt >= 0.5f)
        {
            for (int k = 0; k < kLocks; ++k)
            {
                auto& lk = locks[(size_t) k];
                if (k < 8)       { lk.height = 1.2f; lk.ang = -2.5f + 5.0f * (float) k / 7.0f; }
                else if (k < 23) { lk.height = 0.6f; lk.ang = -2.35f + 4.7f * (float) (k - 8) / 14.0f; }
                else             { lk.height = 0.0f; lk.ang = -1.95f + 3.9f * (float) (k - 23) / 12.0f; }
                V3 rest[kLockPts];
                lockRest (lk, rest);
                for (int i = 0; i < kLockPts; ++i) lk.p[i] = lk.prev[i] = rest[i];
            }
            hairInit = true;
            hairMoving = false;
            return;
        }
        const int steps = dt > 1.0f / 45.0f ? 2 : 1;
        const float h = dt / (float) steps;
        const V3 g = up() * (-9.8f * h * h);
        float moved = 0.0f;
        const V3 chestBall = P.chest + P.spine * 0.03f - fwd() * 0.02f;
        for (int st = 0; st < steps; ++st)
            for (auto& lk : locks)
            {
                V3 rest[kLockPts];
                lockRest (lk, rest);
                lk.p[0] = lk.prev[0] = rest[0];
                for (int i = 1; i < kLockPts; ++i)
                {
                    const V3 v = (lk.p[i] - lk.prev[i]) * 0.9f;
                    lk.prev[i] = lk.p[i];
                    lk.p[i] = lk.p[i] + v + g + (rest[i] - lk.p[i]) * (0.06f - 0.04f * (float) i / (float) (kLockPts - 1));
                }
                for (int it = 0; it < 2; ++it)
                    for (int i = 1; i < kLockPts; ++i)
                    {
                        const V3 d = lk.p[i] - lk.p[i - 1];
                        const float l = len (d);
                        if (l > 1e-6f) lk.p[i] = lk.p[i - 1] + d * (kLockSeg / l);
                        keepOffHead (lk.p[i], i);
                        auto keepOut = [&] (V3 c, float r) { const V3 e = lk.p[i] - c; const float el = len (e); if (el < r && el > 1e-6f) lk.p[i] = c + e * (r / el); };
                        keepOut (chestBall, 0.2f);
                        const V3 a = P.pelvis + up() * 0.1f, b = P.chest;
                        const V3 ab = b - a;
                        const float tq = std::clamp (dot (lk.p[i] - a, ab) / std::max (1e-6f, dot (ab, ab)), 0.0f, 1.0f);
                        keepOut (a + ab * tq, 0.175f + lockRadius (i));
                        for (int s = 0; s < 2; ++s) keepOut (P.shoulder[s], 0.09f + lockRadius (i));
                    }
                for (int i = 1; i < kLockPts; ++i) moved = std::max (moved, len (lk.p[i] - lk.prev[i]));
            }
        hairMoving = moved > 0.0004f;
    }

    // ------------------------------------------------------------------ mesh
    void build()
    {
        m.pos.clear(); m.nrm.clear(); m.tris.clear();
        guitar();
        player();
        fretHand();
        pickHand();
        m.lo = { 1e9f, 1e9f, 1e9f }; m.hi = { -1e9f, -1e9f, -1e9f };
        for (const auto& p : m.pos)
        {
            m.lo = { std::min (m.lo.x, p.x), std::min (m.lo.y, p.y), std::min (m.lo.z, p.z) };
            m.hi = { std::max (m.hi.x, p.x), std::max (m.hi.y, p.y), std::max (m.hi.z, p.z) };
        }
    }

    void guitar()
    {
        const V3 n = G.n, a = G.a, f = G.f;
        const V3 bridge = G.nut - n * L;
        const float top = -0.012f, back = -0.058f;
        // a double-cutaway solid body: the outline (toward the neck, across; from the bridge) smoothed and cut out
        static const std::vector<std::array<float, 2>> kBody = smooth ({
            { -0.225f, 0.0f }, { -0.205f, 0.095f }, { -0.15f, 0.155f }, { -0.06f, 0.175f }, { 0.03f, 0.162f }, { 0.095f, 0.132f },
            { 0.15f, 0.126f }, { 0.225f, 0.132f }, { 0.3f, 0.118f }, { 0.348f, 0.088f }, { 0.344f, 0.058f }, { 0.3f, 0.044f },
            { 0.245f, 0.036f }, { 0.215f, 0.03f }, { 0.215f, -0.03f }, { 0.25f, -0.044f }, { 0.296f, -0.068f }, { 0.314f, -0.094f },
            { 0.29f, -0.12f }, { 0.22f, -0.134f }, { 0.14f, -0.128f }, { 0.08f, -0.136f }, { 0.0f, -0.165f }, { -0.085f, -0.176f },
            { -0.16f, -0.155f }, { -0.208f, -0.092f } });
        extrude (bridge, n, a, f, kBody, top, back, Body);
        cyl (bridge - n * 0.225f + f * (0.5f * (top + back)), n * -1.0f, 0.005f, 0.008f, Chrome);   // strap buttons
        cyl (bridge + n * 0.345f + a * 0.085f + f * (0.5f * (top + back)), norm (n + a * 0.5f), 0.005f, 0.008f, Chrome);
        cyl (bridge - n * 0.12f - a * 0.172f + f * (0.5f * (top + back)), a * -1.0f, 0.009f, 0.006f, Chrome);   // the jack
        static const std::vector<std::array<float, 2>> kGuard = smooth ({
            { 0.212f, -0.034f }, { 0.212f, 0.034f }, { 0.17f, 0.07f }, { 0.1f, 0.085f }, { 0.02f, 0.075f }, { -0.03f, 0.035f },
            { -0.06f, -0.04f }, { -0.1f, -0.1f }, { -0.06f, -0.135f }, { 0.03f, -0.128f }, { 0.1f, -0.114f }, { 0.17f, -0.1f },
            { 0.205f, -0.07f } });
        extrude (bridge, n, a, f, kGuard, top + 0.0015f, top, Guard);
        for (float d : { 0.045f, 0.13f, 0.21f })
            box (bridge + n * d + f * (top + 0.004f), n * 0.009f, a * 0.036f, f * 0.004f, Pickup);
        box (bridge + n * 0.005f + f * (top + 0.006f), n * 0.012f, a * 0.04f, f * 0.006f, Chrome);
        for (int k = 0; k < 3; ++k)
            cyl (bridge - n * (0.03f + 0.035f * (float) k) - a * (0.1f - 0.01f * (float) k) + f * top, f, 0.011f, 0.014f, Dark);
        const float dEnd = 0.43f;
        for (int k = 0; k < 8; ++k)
        {
            const float d0 = dEnd * (float) k / 8.0f, d1 = dEnd * (float) (k + 1) / 8.0f, dm = 0.5f * (d0 + d1);
            const V3 c = G.nut - n * dm;
            // the back of the neck: half an ellipse under the fingerboard (a neck you can hold, not a plank)
            const float hw = 0.5f * stringSpan (dm) + 0.006f;
            std::vector<std::array<float, 2>> prof;
            for (int i = 0; i <= 10; ++i)
            {
                const float t = kPi * (float) i / 10.0f;
                prof.push_back ({ hw * std::cos (t), -0.006f - (0.014f + 0.003f * dm / dEnd) * std::sin (t) });
            }
            extrude (c, a, f, n, prof, -(0.5f * (d1 - d0) + 0.0005f), 0.5f * (d1 - d0) + 0.0005f, Maple);
            box (c - f * 0.003f, n * (0.5f * (d1 - d0) + 0.0005f), a * (0.5f * stringSpan (dm) + 0.006f), f * 0.003f, Board);
        }
        for (int k = 1; k <= 22; ++k)
        {
            const float d = fretDist (k);
            box (G.nut - n * d + f * 0.0006f, n * 0.0011f, a * (0.5f * stringSpan (d) + 0.0055f), f * 0.0012f, Fret);
        }
        for (int k : { 3, 5, 7, 9, 12, 15, 17 })
        {
            const float d = 0.5f * (fretDist (k) + fretDist (k - 1));
            if (k == 12) { for (float s : { 1.0f, 4.0f }) cyl (world ({ d, acrossOf (s, d), 0.0f }), f, 0.0035f, 0.0004f, Guard); }
            else cyl (world ({ d, 0.0f, 0.0f }), f, 0.0035f, 0.0004f, Guard);
        }
        box (G.nut + n * 0.002f + f * 0.002f, n * 0.002f, a * (0.5f * stringSpan (0) + 0.006f), f * 0.005f, Guard);
        // the headstock: six tuners in a line on one side
        static const std::vector<std::array<float, 2>> kHead = smooth ({
            { 0.0f, -0.024f }, { 0.0f, 0.026f }, { 0.03f, 0.045f }, { 0.09f, 0.058f }, { 0.16f, 0.065f }, { 0.195f, 0.056f },
            { 0.202f, 0.032f }, { 0.186f, 0.012f }, { 0.15f, 0.0f }, { 0.1f, -0.012f }, { 0.05f, -0.024f } });
        extrude (G.nut, n, a, f, kHead, -0.006f, -0.021f, Maple);
        for (int s = 0; s < 6; ++s)   // saddles on the bridge, one per string
            box (world ({ L + 0.006f + 0.0015f * (float) s, acrossOf ((float) s, L), 0.0f }) + f * 0.004f, n * 0.004f, a * 0.0032f, f * 0.0035f, Chrome);
        for (int s = 0; s < 6; ++s)
        {
            const V3 p = G.nut + n * (0.035f + 0.024f * (float) s) + a * 0.048f - f * 0.006f;
            cyl (p, f, 0.006f, 0.012f, Chrome);
            capsule (p + f * 0.008f, p + a * 0.02f + f * 0.008f, 0.004f, 0.006f, Chrome, 6);
        }
        // the strings: pressed ones run down to the fret under the finger (so a fretted chord reads)
        for (int s = 0; s < 6; ++s)
        {
            const float r = 0.0006f - 0.00007f * (float) s;
            const V3 a0 = world ({ -0.03f, acrossOf ((float) s, 0.0f), 0.004f }), a1 = world ({ L, acrossOf ((float) s, L), 0.004f });
            if (s == leadString && bendNow > 0.005f)
            {
                // a bent string runs from the nut and the bridge to the finger pushing it across
                const float push = 0.0038f * bendNow * (s >= 3 ? 1.0f : -1.0f);
                const V3 kink = world ({ leadD, acrossOf ((float) s, leadD) + push, 0.0015f });
                capsule (a0, kink, r, r, Str, 5);
                capsule (kink, a1, r, r, Str, 5);
            }
            else capsule (a0, a1, r, r, Str, 5);
        }
        // the strap, from the end of the body over the left shoulder (behind the player)
        capsule (bridge - n * 0.21f - f * 0.03f, P.shoulder[1] + up() * 0.05f - fwd() * 0.02f, 0.012f, 0.012f, Dark, 6);
    }

    void player()
    {
        // legs, belt, torso, shoulders
        for (int i = 0; i < 2; ++i)
        {
            capsule (P.hip[i], P.knee[i], 0.085f, 0.068f, Jeans, 12);
            capsule (P.knee[i], P.ankle[i], 0.066f, 0.052f, Jeans, 12);
            capsule (P.ankle[i] + fwd() * 0.02f - up() * 0.04f, P.ankle[i] + fwd() * 0.15f - up() * 0.05f, 0.045f, 0.042f, Shoe, 10);
            box (P.ankle[i] + fwd() * 0.085f - up() * 0.088f, left() * 0.048f, up() * 0.008f, fwd() * 0.11f, Sole);
        }
        const V3 sp = P.spine;
        capsule (P.pelvis - up() * 0.08f, P.pelvis + sp * 0.05f, 0.14f, 0.14f, Jeans, 14);
        capsule (P.pelvis + sp * 0.05f, P.chest - sp * 0.05f, 0.145f, 0.155f, Shirt, 14);
        capsule (P.shoulder[0], P.shoulder[1], 0.07f, 0.07f, Shirt, 12);
        for (int i = 0; i < 2; ++i)
            capsule (P.chest - sp * 0.08f + left() * (i == 0 ? -0.06f : 0.06f), P.shoulder[i], 0.09f, 0.075f, Shirt, 12);
        // arms
        for (int i = 0; i < 2; ++i)
        {
            const V3 ua = P.elbow[i] - P.shoulder[i];
            capsule (P.shoulder[i], P.shoulder[i] + ua * 0.45f, 0.068f, 0.058f, Shirt, 12);
            capsule (P.shoulder[i] + ua * 0.4f, P.elbow[i], 0.05f, 0.042f, Skin, 10);
            capsule (P.elbow[i], P.wristP[i], 0.042f, 0.03f, Skin, 10);
        }
        // neck and head (as the drummer's)
        const V3 hf = P.headFwd, hu = P.headUp, hs = norm (cross (hu, hf)) * -1.0f;
        capsule (P.chest + sp * 0.02f, P.head - hu * 0.05f, 0.052f, 0.046f, Skin, 10);
        capsule (P.head - hu * 0.03f - hf * 0.005f, P.head + hu * 0.035f - hf * 0.012f, 0.095f, 0.09f, Skin, 14);
        const float drop = P.mouth * 0.025f;
        capsule (P.head - hu * (0.055f + drop) + hf * 0.045f, P.head - hu * (0.07f + drop) + hf * 0.055f, 0.05f, 0.035f, Skin, 10);
        if (P.mouth > 0.08f)
            capsule (P.head - hu * 0.07f + hf * 0.09f, P.head - hu * (0.07f + drop) + hf * 0.088f, 0.02f, 0.016f, Shoe, 8);
        capsule (P.head - hu * 0.005f + hf * 0.088f, P.head - hu * 0.03f + hf * 0.103f, 0.016f, 0.012f, Skin, 6);
        for (int i = 0; i < 2; ++i)
        {
            const float sd = i == 0 ? -1.0f : 1.0f;
            capsule (P.head + hs * (sd * 0.094f) - hf * 0.01f, P.head + hs * (sd * 0.094f) - hf * 0.01f - hu * 0.02f, 0.022f, 0.018f, Skin, 6);
            capsule (P.head + hs * (sd * 0.04f) + hf * 0.07f + hu * 0.016f, P.head + hs * (sd * 0.04f) + hf * 0.07f + hu * 0.017f, 0.024f, 0.024f, Eye, 10);
            const V3 mid = P.head - hu * 0.047f + hf * 0.104f;
            const V3 side = P.head - hu * 0.055f + hf * 0.094f + hs * (sd * 0.032f);
            const V3 tip = P.head - hu * 0.088f + hf * 0.078f + hs * (sd * 0.046f);
            capsule (mid, side, 0.016f, 0.015f, Hair, 8);
            capsule (side, tip, 0.015f, 0.009f, Hair, 8);
            const V3 b0 = P.head + hu * 0.046f + hf * 0.083f + hs * (sd * 0.014f);
            const V3 b1 = P.head + hu * 0.056f + hf * 0.08f + hs * (sd * 0.04f);
            const V3 b2 = P.head + hu * 0.05f + hf * 0.066f + hs * (sd * 0.066f);
            capsule (b0, b1, 0.011f, 0.012f, Hair, 6);
            capsule (b1, b2, 0.012f, 0.008f, Hair, 6);
        }
        capsule (P.head - hu * (0.083f + drop) + hf * 0.096f, P.head - hu * (0.1f + drop) + hf * 0.09f, 0.011f, 0.007f, Hair, 6);
        capsule (P.head + hu * 0.04f - hf * 0.03f, P.head + hu * 0.045f - hf * 0.035f, 0.1f, 0.1f, Hair, 14);
        if (! closeUp)
            for (const auto& lk : locks)
                strand (lk.p, kLockPts, lockRadius (0), lockRadius (kLockPts - 1), Hair, 5);
    }

    void fretHand()
    {
        V3 w[4][4];
        for (int i = 0; i < 4; ++i)
            for (int k = 0; k < 4; ++k) w[i][k] = world (handNow.j[i][k]);
        const V3 wrist = world (handNow.wrist);
        V3 kc {};
        for (int i = 0; i < 4; ++i)
        {
            const auto& fd = kFingers[i];
            // each bone narrows in the middle and swells at its joints, the way a finger does
            const float r[4] { fd.r0, fd.r0 * 0.94f, fd.r1 * 1.02f, fd.r1 };
            for (int k = 0; k < 3; ++k)
            {
                const V3 a = w[i][k], b = w[i][k + 1], mid = (a + b) * 0.5f;
                capsule (a, mid, r[k], 0.5f * (r[k] + r[k + 1]) * 0.93f, Skin, 10);
                capsule (mid, b, 0.5f * (r[k] + r[k + 1]) * 0.93f, r[k + 1], Skin, 10);
            }
            // the joints: a small dome for the big knuckle, crease lines across the back of the finger joints
            // (a shade darker than skin, so they read in flat colour)
            const V3 meta = norm (w[i][0] - wrist);
            for (int k = 0; k <= 2; ++k)
            {
                const V3 dirA = k == 0 ? meta : norm (w[i][k] - w[i][k - 1]), dirB = norm (w[i][k + 1] - w[i][k]);
                V3 back = dirA - dirB;   // the outside of the bend
                if (len (back) < 1e-3f) back = cross (dirB, G.a);
                back = norm (back - dirB * dot (back, dirB));
                const V3 side = norm (cross (dirB, back));
                const float rj = k == 0 ? fd.r0 * 1.05f : r[k];
                const V3 c = w[i][k] + back * (rj * 0.93f);
                if (k == 0) capsule (c - side * (rj * 0.35f), c + side * (rj * 0.35f), rj * 0.22f, rj * 0.22f, Knuckle, 6);
                else
                    for (float off : { -0.16f, 0.16f })   // two creases either side of the joint
                    {
                        const V3 cc = w[i][k] + back * (rj * 0.97f) + (dirA + dirB) * (rj * off);
                        capsule (cc - side * (rj * 0.5f), cc + side * (rj * 0.5f), rj * 0.06f, rj * 0.06f, Knuckle, 5);
                    }
            }
            {   // the nail: a thin oval flush on the back of the last bone, near its tip
                const V3 dist = norm (w[i][3] - w[i][2]);
                const V3 dirA = norm (w[i][2] - w[i][1]);
                V3 back = dirA - dist;
                if (len (back) < 1e-3f) back = cross (dist, G.a);
                back = norm (back - dist * dot (back, dist));
                const V3 side = norm (cross (dist, back));
                const V3 c = w[i][3] - dist * (fd.l[2] * 0.3f) + back * (fd.r1 * 0.86f);
                slab (c, dist, side, back, fd.l[2] * 0.3f, fd.r1 * 0.62f, fd.r1 * 0.12f, 0.0f, Nail, 14);
            }
            // the bone in the back of the hand, from the wrist to this knuckle
            capsule (wrist + (w[i][0] - wrist) * 0.15f, w[i][0] - (w[i][0] - wrist) * 0.05f, 0.016f, fd.r0 * 1.15f, Skin, 10);
            kc = kc + w[i][0] * 0.25f;
        }
        capsule (wrist, (w[1][0] + w[2][0]) * 0.5f - (kc - wrist) * 0.35f, 0.03f, 0.026f, Skin, 12);
        const V3 t0 = world (handNow.th[0]), t1 = world (handNow.th[1]), t2 = world (handNow.th[2]);
        capsule (t0, t1, 0.013f, 0.011f, Skin, 10);
        capsule (t1, t2, 0.011f, 0.0095f, Skin, 10);
    }

    void pickHand()
    {
        const V3 x = P.fistX, y = P.fistY, z = norm (cross (x, y));
        const V3 c = P.fist;
        capsule (c - x * 0.018f, c + x * 0.022f, 0.03f, 0.028f, Skin, 12);
        for (int i = 0; i < 4; ++i)
        {
            const V3 b0 = c + x * (0.018f - 0.013f * (float) i) - y * 0.012f;
            capsule (b0, b0 - y * 0.016f + z * 0.012f, 0.009f, 0.008f, Skin, 8);
        }
        // the thumb and the pick, its tip toward the strings
        const V3 grip = c - y * 0.028f + x * 0.01f;
        capsule (c + x * 0.02f + z * 0.01f, grip, 0.011f, 0.009f, Skin, 8);
        box (grip - y * 0.012f, z * 0.008f, x * 0.006f, y * 0.0105f, Pick);
        capsule (P.wristP[0], c + y * 0.01f, 0.03f, 0.03f, Skin, 10);
    }

    // ------------------------------------------------------------------ mesh helpers
    void mats()
    {
        auto add = [&] (const char* nm, V3 kd) { Material mt; mt.name = nm; mt.kd = kd; m.mats.push_back (mt); };
        add ("skin", { 0.62f, 0.36f, 0.24f });
        add ("shirt", { 0.035f, 0.035f, 0.04f });
        add ("hair", { 0.035f, 0.022f, 0.014f });
        add ("eye", { 1, 1, 1 });
        add ("body", { 0.62f, 0.08f, 0.07f });
        add ("guard", { 0.93f, 0.92f, 0.86f });
        add ("board", { 0.13f, 0.07f, 0.04f });
        add ("fret", { 0.9f, 0.9f, 0.88f });
        add ("string", { 0.66f, 0.58f, 0.42f });
        add ("maple", { 0.82f, 0.62f, 0.34f });
        add ("pickup", { 0.05f, 0.05f, 0.05f });
        add ("chrome", { 0.72f, 0.72f, 0.74f });
        add ("pick", { 0.95f, 0.55f, 0.1f });
        add ("jeans", { 0.05f, 0.075f, 0.13f });
        add ("dark", { 0.06f, 0.05f, 0.05f });
        add ("shoe", { 0.02f, 0.02f, 0.02f });
        add ("sole", { 0.75f, 0.73f, 0.68f });
        add ("nail", { 0.86f, 0.62f, 0.55f });
        add ("knuckle", { 0.55f, 0.31f, 0.2f });   // a shade darker than skin: the joints read without outlines
    }
    void addVertex (V3 p, V3 nn) { m.pos.push_back (p); m.nrm.push_back (norm (nn)); }
    void addTri (int i0, int i1, int i2, int mat)
    {
        Tri t;
        t.v[0] = t.n[0] = i0; t.v[1] = t.n[1] = i1; t.v[2] = t.n[2] = i2; t.mat = mat; t.obj = 0;
        m.tris.push_back (t);
    }
    // an elliptic slab in the plane of u and v (radii ru, rv), between offsets top and bottom along w
    void slab (V3 c, V3 u, V3 v, V3 w, float ru, float rv, float top, float bottom, int mat, int seg = 36)
    {
        const int base = (int) m.pos.size();
        for (float off : { top, bottom })
        {
            addVertex (c + w * off, w);
            for (int i = 0; i < seg; ++i)
            {
                const float t = 2.0f * kPi * (float) i / (float) seg;
                addVertex (c + u * (ru * std::cos (t)) + v * (rv * std::sin (t)) + w * off, w);
            }
        }
        const int b2 = base + seg + 1;
        for (int i = 0; i < seg; ++i)
        {
            const int i0 = 1 + i, i1 = 1 + (i + 1) % seg;
            addTri (base, base + i0, base + i1, mat);
            addTri (b2, b2 + i1, b2 + i0, mat);
            addTri (base + i0, b2 + i0, b2 + i1, mat);
            addTri (base + i0, b2 + i1, base + i1, mat);
        }
    }
    // a flat shape cut out of a plank: outline (u, v) around o (any shape the middle of its points can see all of),
    // between offsets top and bottom along w
    void extrude (V3 o, V3 u, V3 v, V3 w, const std::vector<std::array<float, 2>>& pts, float top, float bottom, int mat)
    {
        const int n = (int) pts.size();
        if (n < 3) return;
        float cu = 0.0f, cv = 0.0f;
        for (const auto& p : pts) { cu += p[0] / (float) n; cv += p[1] / (float) n; }
        const int base = (int) m.pos.size();
        for (float off : { top, bottom })
        {
            addVertex (o + u * cu + v * cv + w * off, w);
            for (const auto& p : pts) addVertex (o + u * p[0] + v * p[1] + w * off, w);
        }
        const int b2 = base + n + 1;
        for (int i = 0; i < n; ++i)
        {
            const int i0 = 1 + i, i1 = 1 + (i + 1) % n;
            addTri (base, base + i0, base + i1, mat);
            addTri (b2, b2 + i1, b2 + i0, mat);
            addTri (base + i0, b2 + i0, b2 + i1, mat);
            addTri (base + i0, b2 + i1, base + i1, mat);
        }
    }
    // a closed outline through its points, rounded (Catmull-Rom, 4 steps a side)
    static std::vector<std::array<float, 2>> smooth (const std::vector<std::array<float, 2>>& c)
    {
        std::vector<std::array<float, 2>> out;
        const int n = (int) c.size();
        for (int i = 0; i < n; ++i)
        {
            const auto& p0 = c[(size_t) ((i + n - 1) % n)]; const auto& p1 = c[(size_t) i];
            const auto& p2 = c[(size_t) ((i + 1) % n)]; const auto& p3 = c[(size_t) ((i + 2) % n)];
            for (int k = 0; k < 4; ++k)
            {
                const float t = (float) k / 4.0f, t2 = t * t, t3 = t2 * t;
                std::array<float, 2> q {};
                for (int d = 0; d < 2; ++d)
                    q[(size_t) d] = 0.5f * (2.0f * p1[(size_t) d] + (p2[(size_t) d] - p0[(size_t) d]) * t
                                           + (2.0f * p0[(size_t) d] - 5.0f * p1[(size_t) d] + 4.0f * p2[(size_t) d] - p3[(size_t) d]) * t2
                                           + (3.0f * p1[(size_t) d] - p0[(size_t) d] - 3.0f * p2[(size_t) d] + p3[(size_t) d]) * t3);
                out.push_back (q);
            }
        }
        return out;
    }
    void cyl (V3 c, V3 ax, float r, float h, int mat)
    {
        const V3 u = norm (std::abs (ax.y) < 0.9f ? cross (ax, up()) : cross (ax, fwd()));
        slab (c, u, cross (ax, u), ax, r, r, h, 0.0f, mat, 14);
    }
    void box (V3 c, V3 x, V3 y, V3 z, int mat)
    {
        const int b = (int) m.pos.size();
        for (int i = 0; i < 8; ++i)
            addVertex (c + x * ((i & 1) ? 1.0f : -1.0f) + y * ((i & 2) ? 1.0f : -1.0f) + z * ((i & 4) ? 1.0f : -1.0f), z);
        const int q[6][4] { { 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 6, 7, 3 }, { 0, 4, 6, 2 }, { 1, 3, 7, 5 } };
        for (const auto& s : q) { addTri (b + s[0], b + s[1], b + s[2], mat); addTri (b + s[0], b + s[2], b + s[3], mat); }
    }
    void capsule (V3 p0, V3 p1, float ra, float rb, int mat, int sides = 10)
    {
        V3 ax = p1 - p0;
        const float l = len (ax);
        ax = l > 1e-6f ? ax * (1.0f / l) : up();
        const V3 u = norm (std::abs (ax.y) < 0.9f ? cross (ax, up()) : cross (ax, fwd()));
        const V3 w = cross (ax, u);
        constexpr int capRings = 3;
        const int first = (int) m.pos.size();
        addVertex (p0 - ax * ra, ax * -1.0f);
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
        for (int k = capRings - 1; k >= 0; --k) { const float ph = -0.5f * kPi * (float) k / capRings; ring (p0 + ax * (ra * std::sin (ph)), ra * std::cos (ph), ph); }
        for (int k = 0; k < capRings; ++k) { const float ph = 0.5f * kPi * (float) k / capRings; ring (p1 + ax * (rb * std::sin (ph)), rb * std::cos (ph), ph); }
        addVertex (p1 + ax * rb, ax);
        const int last = (int) m.pos.size() - 1;
        auto at = [&] (int r, int s) { return first + 1 + r * sides + (s % sides); };
        for (int s = 0; s < sides; ++s) { addTri (first, at (0, s), at (0, s + 1), mat); addTri (last, at (rings - 1, s + 1), at (rings - 1, s), mat); }
        for (int r = 0; r + 1 < rings; ++r)
            for (int s = 0; s < sides; ++s) { addTri (at (r, s), at (r + 1, s), at (r + 1, s + 1), mat); addTri (at (r, s), at (r + 1, s + 1), at (r, s + 1), mat); }
    }
    // a tapered tube through points (a lock of hair), one ring per point
    void strand (const V3* pts, int n, float r0, float r1, int mat, int sides)
    {
        const int first = (int) m.pos.size();
        V3 prevU = norm (std::abs ((pts[1] - pts[0]).y) < 0.9f * len (pts[1] - pts[0]) ? cross (pts[1] - pts[0], up()) : cross (pts[1] - pts[0], fwd()));
        for (int i = 0; i < n; ++i)
        {
            const V3 t = norm (pts[std::min (i + 1, n - 1)] - pts[std::max (i - 1, 0)]);
            V3 u = prevU - t * dot (prevU, t);
            u = len (u) > 1e-5f ? norm (u) : norm (cross (t, up()));
            prevU = u;
            const V3 w = cross (t, u);
            const float r = r0 + (r1 - r0) * (float) i / (float) (n - 1);
            for (int sd = 0; sd < sides; ++sd)
            {
                const float ang = 2.0f * kPi * (float) sd / (float) sides;
                const V3 radial = u * std::cos (ang) + w * std::sin (ang);
                addVertex (pts[i] + radial * r, radial);
            }
        }
        const int tip = (int) m.pos.size();
        addVertex (pts[n - 1] + norm (pts[n - 1] - pts[n - 2]) * r1, norm (pts[n - 1] - pts[n - 2]));
        auto at = [&] (int i, int sd) { return first + i * sides + (sd % sides); };
        for (int i = 0; i + 1 < n; ++i)
            for (int sd = 0; sd < sides; ++sd)
            {
                addTri (at (i, sd), at (i + 1, sd), at (i + 1, sd + 1), mat);
                addTri (at (i, sd), at (i + 1, sd + 1), at (i, sd + 1), mat);
            }
        for (int sd = 0; sd < sides; ++sd) addTri (at (n - 1, sd), tip, at (n - 1, sd + 1), mat);
    }
};
} // namespace perc3d
