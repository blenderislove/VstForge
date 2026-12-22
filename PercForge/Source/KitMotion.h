#pragma once
#include "../../common/FloatCmp.h"
// Cartoon motion of the drum kit: what is hit moves. Cymbals rock and wobble on their stands (the edge nearest the
// drummer goes down, then they swing back and forth and circle a little before settling), the hi-hat rocks a
// little, cowbell and tambourine shake, drums squash flat and bounce back taller (a rubbery squash and stretch).
// Each part is a damped spring driven by the hits (a hit adds speed), so hits on a part that still moves add up
// smoothly instead of jumping. Plain C++ (no JUCE), used by KitView.h; tested in tests/drummertest.cpp ("motion").
//
// The kit is split in two: `still` (everything that never moves: stands, hardware) is drawn once into the cached
// kit picture, and `layer` (the moving parts, posed) is drawn with the drummer every frame something moves.

#include <cmath>
#include <vector>
#include <algorithm>
#include "Kit3D.h"

namespace perc3d
{
struct KitMotion
{
    // same order as kitview::Kind and Drummer::PieceKind
    enum Kind { Drum, Snare, Kick, Cymbal, Ride, Hat, Other };

    Mesh still, layer;   // the kit without the moving parts; the moving parts only (positions as posed)

    // which objects move and how; `player` = where the drummer sits (cymbals tip toward them)
    struct PartSpec { int obj; int kind; };
    void setup (const Mesh& kit, const std::vector<PartSpec>& specs, V3 player)
    {
        parts.clear();
        objPart.assign (kit.objs.size(), -1);
        for (const auto& s : specs)
            if (s.obj >= 0 && s.obj < (int) kit.objs.size() && objPart[(size_t) s.obj] < 0)
            {
                objPart[(size_t) s.obj] = (int) parts.size();
                parts.push_back (makePart (kit, s, player));
            }
        // split the triangles; the layer keeps its own compact copy of the vertices it uses
        still = kit;
        still.tris.clear();
        layer = {};
        layer.mats = kit.mats;
        layer.objs = kit.objs;
        std::vector<int> remap (kit.pos.size(), -1), nremap (kit.nrm.size(), -1);
        for (const auto& t : kit.tris)
        {
            const int p = objPart[(size_t) t.obj];
            if (p < 0) { still.tris.push_back (t); continue; }
            Tri n = t;
            for (int k = 0; k < 3; ++k)
            {
                auto& r = remap[(size_t) t.v[k]];
                if (r < 0)
                {
                    r = (int) layer.pos.size();
                    layer.pos.push_back (kit.pos[(size_t) t.v[k]]);
                    vertPart.push_back (p);
                }
                n.v[k] = r;
                if (t.n[k] >= 0)
                {
                    auto& rn = nremap[(size_t) t.n[k]];
                    if (rn < 0) { rn = (int) layer.nrm.size(); layer.nrm.push_back (kit.nrm[(size_t) t.n[k]]); nrmPart.push_back (p); }
                    n.n[k] = rn;
                }
            }
            layer.tris.push_back (n);
        }
        restPos = layer.pos;
        restNrm = layer.nrm;
        lo = layer.lo = kit.lo;
        hi = layer.hi = kit.hi;
        lastT = -1.0;
    }

    bool moves (int obj) const { return obj >= 0 && obj < (int) objPart.size() && objPart[(size_t) obj] >= 0; }

    // a hit on this object (velocity 0..1); seed varies the wobble so no two hits look alike
    void strike (int obj, float velocity, unsigned seed = 0)
    {
        if (! moves (obj)) return;
        auto& p = parts[(size_t) objPart[(size_t) obj]];
        const float v = std::clamp (velocity, 0.0f, 1.0f);
        // a little sideways too: the swing becomes an ellipse, the cartoon wobble
        const float side = ((float) (seed % 1000u) / 999.0f - 0.5f) * 0.9f;
        switch (p.kind)
        {
            case Drum: case Snare: case Kick:
                p.sv -= p.kick * (0.35f + 0.65f * v);   // squash first
                break;
            default:
                p.av += p.kick * (0.3f + 0.7f * v);
                p.bv += p.kick * (0.3f + 0.7f * v) * side;
                break;
        }
    }

    // runs the springs up to `now` (seconds); true while anything still moves
    bool update (double now)
    {
        if (lastT < 0.0) lastT = now;
        double dt = std::clamp (now - lastT, 0.0, 0.25);
        lastT = now;
        constexpr double step = 1.0 / 480.0;
        for (; dt > 1e-9; dt -= step)
        {
            const float h = (float) std::min (dt, step);
            for (auto& p : parts)
            {
                const float w = 6.2831853f * p.freq, d = 2.0f * p.damp * w;
                // semi-implicit Euler: stable for these stiffnesses at this step
                p.av += (-w * w * p.a - d * p.av) * h;  p.a += p.av * h;
                p.bv += (-w * w * p.b - d * p.bv) * h;  p.b += p.bv * h;
                p.sv += (-w * w * p.s - d * p.sv) * h;  p.s += p.sv * h;
            }
        }
        bool any = false;
        for (auto& p : parts)
        {
            if (std::abs (p.a) + std::abs (p.b) + std::abs (p.s) + 0.05f * (std::abs (p.av) + std::abs (p.bv) + std::abs (p.sv)) < 1e-3f)   // well under a pixel: snap to rest
                p.a = p.b = p.s = p.av = p.bv = p.sv = 0.0f;
            else
                any = true;
        }
        if (any || posedMoving) pose();
        posedMoving = any;
        return any;
    }
    bool moving() const { return posedMoving; }

    // largest tilt (radians) and squash (fraction) right now, for tests
    float maxTilt() const { float m = 0; for (const auto& p : parts) m = std::max (m, std::hypot (p.a, p.b)); return m; }
    float maxSquash() const { float m = 0; for (const auto& p : parts) m = std::max (m, std::abs (p.s)); return m; }
    // the posed object's bounds (in the layer), for redrawing only where it moves
    bool partMoving (int i) const { const auto& p = parts[(size_t) i]; return ! fcmp::isZero (p.a) || ! fcmp::isZero (p.b) || ! fcmp::isZero (p.s); }
    int numParts() const { return (int) parts.size(); }
    int partObject (int i) const { return parts[(size_t) i].obj; }
    void partBounds (int i, V3& outLo, V3& outHi) const
    {
        const auto& p = parts[(size_t) i];
        // the rest box grown by how far the part can reach while moving: cheap and never too small
        const float r = 0.5f * len (p.hi - p.lo);
        const float grow = r * std::min (1.0f, std::hypot (p.a, p.b) * 1.2f + std::abs (p.s) * 1.6f) + 0.002f;
        outLo = { p.lo.x - grow, p.lo.y - grow, p.lo.z - grow };
        outHi = { p.hi.x + grow, p.hi.y + grow, p.hi.z + grow };
    }

private:
    struct Part
    {
        int obj = -1, kind = Other;
        V3 pivot, up { 0, 1, 0 }, ax { 1, 0, 0 }, bx { 0, 0, 1 };   // tilt axes: a = toward the player, b = across
        V3 lo, hi;
        float freq = 2.0f, damp = 0.1f, kick = 1.0f;
        float a = 0, av = 0, b = 0, bv = 0, s = 0, sv = 0;          // tilts (radians), squash (fraction)
    };
    std::vector<Part> parts;
    std::vector<int> objPart, vertPart, nrmPart;
    std::vector<V3> restPos, restNrm;
    V3 lo, hi;
    double lastT = -1.0;
    bool posedMoving = false;

    static Part makePart (const Mesh& kit, const PartSpec& s, V3 player)
    {
        Part p;
        p.obj = s.obj;
        p.kind = s.kind;
        const auto& o = kit.objs[(size_t) s.obj];
        p.lo = o.lo;
        p.hi = o.hi;
        const Disk d = o.playDisk (s.kind == Kick);
        const float size = std::max ({ o.hi.x - o.lo.x, o.hi.y - o.lo.y, o.hi.z - o.lo.z, 1e-4f });
        p.up = d.normal.y < 0.0f && s.kind != Kick ? d.normal * -1.0f : d.normal;
        if (dot (p.up, p.up) < 1e-6f) p.up = { 0, 1, 0 };
        p.up = norm (p.up);
        // "toward the player" in the part's own plane
        V3 to = player - d.centre;
        to = to - p.up * dot (to, p.up);
        if (dot (to, to) < 1e-8f) to = { 0, 0, -1 };
        to = norm (to);
        // tipping the near edge down = turning about the axis across (up x to)
        p.ax = norm (cross (p.up, to));
        p.bx = to;
        switch (s.kind)
        {
            case Cymbal:
            {
                // big ones swing slower; up to ~18 degrees on a hard hit (cartoon)
                p.pivot = d.centre;
                p.freq = std::clamp (2.6f - 2.0f * (size - 0.3f), 1.6f, 3.2f);
                p.damp = 0.15f;
                p.kick = 0.45f * 6.2831853f * p.freq * 0.55f;
                break;
            }
            case Ride:   p.pivot = d.centre; p.freq = 2.4f; p.damp = 0.17f; p.kick = 0.13f * 6.2831853f * 2.4f * 0.55f; break;
            case Hat:    p.pivot = d.centre; p.freq = 4.5f; p.damp = 0.16f; p.kick = 0.10f * 6.2831853f * 4.5f * 0.55f; break;
            case Other:
                // cowbell / tambourine: hang from their top (the arm they sit on) and shake fast
                p.pivot = { (o.lo.x + o.hi.x) * 0.5f, o.hi.y, (o.lo.z + o.hi.z) * 0.5f };
                p.up = { 0, 1, 0 };
                to = player - p.pivot;
                to.y = 0.0f;
                to = dot (to, to) < 1e-8f ? V3 { 0, 0, -1 } : norm (to);
                p.ax = norm (cross (p.up, to));
                p.bx = to;
                p.freq = 5.0f; p.damp = 0.13f; p.kick = 0.30f * 6.2831853f * 5.0f * 0.55f;
                break;
            default:
            {
                // drums: squash along the head's axis about the shell's middle, bulge out around it
                p.pivot = (o.lo + o.hi) * 0.5f;
                p.freq = s.kind == Kick ? 5.0f : 6.5f;
                p.damp = 0.22f;
                const float peak = s.kind == Kick ? 0.09f : s.kind == Snare ? 0.11f : 0.12f;
                p.kick = peak * 6.2831853f * p.freq * 1.25f;
                break;
            }
        }
        return p;
    }

    static V3 rotate (V3 v, V3 axis, float ang)   // Rodrigues, axis unit length
    {
        const float c = std::cos (ang), s = std::sin (ang);
        return v * c + cross (axis, v) * s + axis * (dot (axis, v) * (1.0f - c));
    }

    // puts every vertex where its part is now
    void pose()
    {
        struct Frame { V3 pivot, ax; float ang; V3 up; float along, across; bool tilt, squash; };
        std::vector<Frame> f (parts.size());
        for (size_t i = 0; i < parts.size(); ++i)
        {
            const auto& p = parts[i];
            Frame& fr = f[i];
            fr.pivot = p.pivot;
            fr.up = p.up;
            // tilt as one rotation about the combined axis (a about ax, b about the other in-plane axis)
            const V3 axis = p.ax * p.a + p.bx * p.b;
            const float ang = std::sqrt (dot (axis, axis));
            fr.tilt = ang > 1e-6f;
            fr.ax = fr.tilt ? axis * (1.0f / ang) : V3 { 1, 0, 0 };
            fr.ang = ang;
            // squash s < 0 = flatter: along the axis by (1 + s), around it by (1 - s / 2) (keeps the volume)
            fr.squash = ! fcmp::isZero (p.s);
            fr.along = 1.0f + p.s;
            fr.across = 1.0f - 0.5f * p.s;
        }
        auto move = [&] (V3 v, const Frame& fr, bool normal)
        {
            if (fr.squash)
            {
                const V3 r = normal ? v : v - fr.pivot;
                const float h = dot (r, fr.up);
                const V3 flat = r - fr.up * h;
                // normals scale the other way round
                const V3 q = normal ? fr.up * (h / fr.along) + flat * (1.0f / fr.across) : fr.up * (h * fr.along) + flat * fr.across;
                v = normal ? norm (q) : fr.pivot + q;
            }
            if (fr.tilt)
                v = normal ? rotate (v, fr.ax, fr.ang) : fr.pivot + rotate (v - fr.pivot, fr.ax, fr.ang);
            return v;
        };
        for (size_t i = 0; i < restPos.size(); ++i)
            layer.pos[i] = move (restPos[i], f[(size_t) vertPart[i]], false);
        for (size_t i = 0; i < restNrm.size(); ++i)
            layer.nrm[i] = move (restNrm[i], f[(size_t) nrmPart[i]], true);
    }
};
} // namespace perc3d
