// The drummer (Drummer.h): plays a groove and a fill on the built-in kit. At every hit the stick tip must be on the
// piece it plays and the kick pedal down; the pose must stay finite and quick to build and draw.
// Optional: drummertest --frames <dir> [yaw pitch] writes 30 fps PPM frames of the kit with the drummer playing.
#include "Drummer.h"
#include "KitMotion.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

using namespace perc3d;

static std::string slurp (const char* path)
{
    std::ifstream f (path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// the pieces as in KitView.h's kPieces (object name, kind, pads)
struct Piece { const char* name; Drummer::PieceKind kind; int pad, pad2, pad3; };
static const Piece kPieces[] {
    { "Kick", Drummer::Kick, 0, -1, -1 }, { "Snare", Drummer::Snare, 1, 2, 3 }, { "Tom1", Drummer::Drum, 7, 16, -1 },
    { "Tom2", Drummer::Drum, 8, 17, -1 }, { "Tom3", Drummer::Drum, 9, 18, -1 }, { "HiHat", Drummer::Hat, 4, 19, 6 },
    { "Ride", Drummer::Ride, 12, 13, 23 }, { "Crash1", Drummer::Cymbal, 10, 21, -1 }, { "Crash2", Drummer::Cymbal, 11, 22, -1 },
    { "FloorTom2", Drummer::Drum, 30, 31, -1 }, { "Crash3", Drummer::Cymbal, 24, -1, -1 }, { "China", Drummer::Cymbal, 14, -1, -1 },
    { "Splash", Drummer::Cymbal, 15, -1, -1 }, { "Splash2", Drummer::Cymbal, 25, -1, -1 }, { "Stack", Drummer::Cymbal, 26, -1, -1 },
    { "Cowbell", Drummer::Other, 27, -1, -1 }, { "Tambourine", Drummer::Other, 28, -1, -1 },
};

struct Ev { double t; int pad; float vel; };

// two bars of groove (hats, kick, snare), a bar on the ride with double kicks, then a tom fill into a crash, then
// one hit on each of the extra pieces
static std::vector<Ev> groove()
{
    std::vector<Ev> e;
    const double beat = 60.0 / 110.0, s16 = beat / 4;
    double t = 0.3;
    for (int bar = 0; bar < 2; ++bar, t += 4 * beat)
        for (int i = 0; i < 16; ++i)
        {
            const double at = t + i * s16;
            if (i % 2 == 0) e.push_back ({ at, 4, i % 4 == 0 ? 0.9f : 0.6f });
            if (i == 0 || i == 8 || i == 10 || (bar == 1 && i == 7)) e.push_back ({ at, 0, 0.9f });
            if (i == 4 || i == 12) e.push_back ({ at, 1, 0.95f });
            if (bar == 1 && i == 14) e.push_back ({ at, 6, 0.8f });
        }
    for (int i = 0; i < 16; ++i)
    {
        const double at = t + i * s16;
        if (i % 2 == 0) e.push_back ({ at, i == 0 ? 13 : 12, 0.75f });
        if (i % 4 != 1) e.push_back ({ at, i < 8 ? 0 : 29, 0.85f });
        if (i == 4 || i == 12) e.push_back ({ at, 1, 0.95f });
    }
    t += 4 * beat;
    const int fill[] { 1, 1, 7, 7, 8, 8, 9, 9, 1, 7, 8, 9, 9, 9, 1, 1 };
    for (int i = 0; i < 16; ++i)
        e.push_back ({ t + i * s16, fill[i], 0.7f + 0.02f * (float) i });
    t += 4 * beat;
    e.push_back ({ t, 10, 1.0f });
    e.push_back ({ t, 0, 1.0f });
    e.push_back ({ t + 2 * beat, 11, 0.9f });
    e.push_back ({ t + 2 * beat, 1, 0.9f });
    e.push_back ({ t + 2 * beat, 0, 0.9f });
    // then every extra piece once: second floor tom, third crash, china, splashes, stack, cowbell, tambourine
    t += 4 * beat;
    const int extra[] { 30, 24, 14, 15, 25, 26, 27, 28 };
    for (int i = 0; i < 8; ++i)
        e.push_back ({ t + i * beat * 0.75, extra[i], 0.85f });
    std::stable_sort (e.begin(), e.end(), [] (const Ev& a, const Ev& b) { return a.t < b.t; });
    return e;
}

static bool finite (const Mesh& m)
{
    for (const auto& p : m.pos)
        if (! std::isfinite (p.x) || ! std::isfinite (p.y) || ! std::isfinite (p.z)) return false;
    return true;
}

int main (int argc, char** argv)
{
    const auto obj = slurp ("../model/drumkit.obj"), mtl = slurp ("../model/drumkit.mtl");
    if (obj.empty()) { std::printf ("drummer: no model/drumkit.obj\n"); return 1; }
    Mesh kit;
    kit.load (obj, mtl);

    Drummer dr;
    dr.place (kit);
    for (const auto& p : kPieces)
    {
        const int o = kit.findObject (p.name);
        if (o < 0) { std::printf ("drummer: the model has no %s\n", p.name); return 1; }
        dr.aim (kit.objs[(size_t) o], p.kind, p.pad, p.pad2, p.pad3);
    }
    dr.aimFeet (5, 20, 29);
    const float U = dr.units();
    std::printf ("drummer: %.2f kit units per metre, seat at (%.2f %.2f %.2f)\n", U, dr.seatPoint().x, dr.seatPoint().y, dr.seatPoint().z);

    // feet: which foot plays each kick of a pattern (R/L), checked against what a drummer would do
    {
        int footBad = 0;
        auto feet = [&] (const char* name, std::vector<double> times, const char* want)
        {
            Drummer d;
            d.place (kit);
            d.aim (kit.objs[(size_t) kit.findObject ("Kick")], Drummer::Kick, 0);
            std::string got;
            for (double t : times) { d.strike (0, 0.8f, t); got += d.lastKickWasLeft() ? 'L' : 'R'; }
            const bool ok = got == want;
            footBad += ok ? 0 : 1;
            std::printf ("  feet %-28s %s%s\n", name, got.c_str(), ok ? "" : ("   (want " + std::string (want) + ")").c_str());
        };
        auto grid = [] (double start, double step, int n) { std::vector<double> v; for (int i = 0; i < n; ++i) v.push_back (start + i * step); return v; };
        feet ("rock 8ths at 120", grid (0, 0.25, 8), "RRRRRRRR");
        feet ("16ths at 120 (125 ms)", grid (0, 0.125, 8), "RRLRLRLR");
        feet ("16ths at 180 (83 ms)", grid (0, 60.0 / 180 / 4, 8), "RRLRLRLR");
        feet ("gallop at 170: both feet", { 0, 0.176, 0.264, 0.353, 0.529, 0.617, 0.706, 0.882 }, "RRRLRLRL");
        feet ("one quick pair (x.x. then xx)", { 0, 0.25, 0.5, 0.6, 1.0, 1.25 }, "RRRRRR");
        auto run = grid (0, 0.083, 6);
        for (double t : grid (1.0, 0.25, 3)) run.push_back (t);
        for (double t : grid (2.0, 0.083, 4)) run.push_back (t);
        feet ("run, 8ths, run", run, "RRLRLRRRRRRLR");
        // foot technique: a gallop pair slides, a very fast run swivels (the heel turning side to side)
        {
            Drummer d;
            d.place (kit);
            d.aim (kit.objs[(size_t) kit.findObject ("Kick")], Drummer::Kick, 0);
            d.strike (0, 0.9f, 0.0); d.strike (0, 0.9f, 0.1);
            const bool slide = d.footTechnique (0) == perc::FootTech::Slide;
            float maxYaw = 0.0f;
            for (int i = 0; i < 16; ++i)
            {
                d.strike (0, 0.9f, 1.0 + i * 0.047);
                d.update (1.0 + i * 0.047 + 0.02);
                maxYaw = std::max (maxYaw, std::abs (d.footYaw (0)));
            }
            const bool swivel = d.footTechnique (0) == perc::FootTech::Swivel && maxYaw > 0.1f;
            footBad += slide && swivel ? 0 : 1;
            std::printf ("  feet technique: gallop pair %s, fast run %s (heel turns %.2f rad)\n",
                         perc::footTechName (d.footTechnique (0) == perc::FootTech::Swivel && slide ? perc::FootTech::Slide : perc::FootTech::HeelUp),
                         perc::footTechName (d.footTechnique (0)), maxYaw);
        }

        // with the kicks known in advance (the Grooves preview): a run starts at its first kick, and the left foot is
        // on the second pedal before it
        auto feetAhead = [&] (const char* name, std::vector<double> times, const char* want)
        {
            Drummer d;
            d.place (kit);
            d.aim (kit.objs[(size_t) kit.findObject ("Kick")], Drummer::Kick, 0);
            std::string got;
            auto expect = [&] (double now)
            {
                std::vector<double> ahead;
                for (double t : times)
                    if (t > now - 0.1 && t < now + 0.8) ahead.push_back (t - now);
                d.expectKicks (now, ahead.data(), (int) ahead.size());
            };
            for (double t : times) { expect (t); d.strike (0, 0.8f, t); got += d.lastKickWasLeft() ? 'L' : 'R'; }
            const bool ok = got == want;
            footBad += ok ? 0 : 1;
            std::printf ("  feet ahead %-22s %s%s\n", name, got.c_str(), ok ? "" : ("   (want " + std::string (want) + ")").c_str());
        };
        feetAhead ("rock 8ths at 120", grid (0, 0.25, 8), "RRRRRRRR");
        feetAhead ("16ths at 120", grid (0, 0.125, 8), "RLRLRLRL");
        feetAhead ("one quick pair", { 0, 0.25, 0.5, 0.6, 1.0, 1.25 }, "RRRRRR");
        feetAhead ("run, 8ths, run", run, "RLRLRLRRRRLRL");
        {
            Drummer d;
            d.place (kit);
            d.aim (kit.objs[(size_t) kit.findObject ("Kick")], Drummer::Kick, 0);
            d.update (0.0);
            const auto run16 = grid (1.0, 0.1, 6);
            for (double now = 0.5; now < 0.999; now += 1.0 / 30)
            {
                std::vector<double> ahead;
                for (double t : run16) if (t < now + 0.8) ahead.push_back (t - now);
                d.expectKicks (now, ahead.data(), (int) ahead.size());
                d.update (now);
            }
            const bool ok = d.leftFootOnKick() > 0.8f;
            footBad += ok ? 0 : 1;
            std::printf ("  left foot on the second pedal before a run: %.2f%s\n", d.leftFootOnKick(), ok ? "" : "   (want > 0.8)");
        }
        if (footBad){ std::printf ("drummer: FAILED (feet)\n"); return 1; }
    }

    // feeling it: soft jazz on the ride only nods; a loud rock beat bangs the head and twirls a stick after a crash;
    // a double-kick run flat out spins the head round
    {
        auto play = [&] (std::vector<Ev> ev, double until, float& maxBang, float& maxSpin, int& twirls, bool& ok)
        {
            Drummer d;
            d.place (kit);
            for (const auto& p : kPieces) d.aim (kit.objs[(size_t) kit.findObject (p.name)], p.kind, p.pad, p.pad2, p.pad3);
            size_t k = 0;
            maxBang = maxSpin = 0.0f;
            for (double t = 0.0; t < until; t += 1.0 / 60.0)
            {
                while (k < ev.size() && ev[k].t <= t) { d.strike (ev[k].pad, ev[k].vel, ev[k].t); ++k; }
                d.update (t);
                maxBang = std::max (maxBang, d.headBang());
                maxSpin = std::max (maxSpin, d.headSpin());
                ok = ok && finite (d.mesh());
            }
            twirls = d.twirls();
        };
        std::vector<Ev> jazz, rock, metal;
        for (int i = 0; i < 24; ++i) jazz.push_back ({ 0.2 + i * 0.4, 12, 0.4f });
        for (int i = 0; i < 48; ++i)   // 8ths at 120, kick on 1 and 3, snare on 2 and 4, a crash and a gap after bar 4
        {
            const double t = 0.2 + i * 0.25;
            if (i >= 32 && i < 36) continue;
            rock.push_back ({ t, i % 16 == 0 ? 10 : 4, 0.85f });
            if (i % 4 == 0) rock.push_back ({ t, 0, 0.95f });
            if (i % 4 == 2) rock.push_back ({ t, 1, 0.95f });
        }
        for (int i = 0; i < 96; ++i)   // 16th double kicks at 180, crashes on the beat, snare on 2 and 4
        {
            const double t = 0.2 + i * 60.0 / 180.0 / 4.0;
            metal.push_back ({ t, 0, 0.95f });
            if (i % 4 == 0) metal.push_back ({ t, i % 8 == 4 ? 1 : 11, 0.95f });
        }
        std::stable_sort (rock.begin(), rock.end(), [] (const Ev& a, const Ev& b) { return a.t < b.t; });
        float jb, js, rb, rs, mb, ms;
        int jt, rt, mt;
        bool ok = true;
        play (jazz, 10.0, jb, js, jt, ok);
        play (rock, 13.0, rb, rs, rt, ok);
        play (metal, 9.0, mb, ms, mt, ok);
        std::printf ("  feel: jazz bang %.0f deg spin %.2f twirls %d | rock bang %.0f deg spin %.2f twirls %d | metal spin %.2f\n",
                     jb * 57.3f, js, jt, rb * 57.3f, rs, rt, ms);
        if (! ok || jb > 0.12f || jt != 0 || rb < 0.25f || rt < 1 || rs > 0.2f || ms < 0.7f)
        {
            std::printf ("drummer: FAILED (feel)\n");
            return 1;
        }
    }

    // the views: the free camera (yaw pitch), or --multicam: the four close-ups in a 2 x 2 grid
    const int w = 960, h = 600;
    bool multicam = false;
    std::vector<const char*> pos;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp (argv[i], "--multicam") == 0) multicam = true;
        else pos.push_back (argv[i]);
    }
    struct View { Camera cam; int x, y, w, h; std::vector<std::uint32_t> kitPx; std::vector<float> depth; };
    std::vector<View> views;
    if (multicam)
    {
        const auto shots = dr.closeUps (kit);
        for (int i = 0; i < 4; ++i)
            views.push_back ({ Drummer::shotCamera (shots[(size_t) i], (float) (w / 2), (float) (h / 2)), (i % 2) * (w / 2), (i / 2) * (h / 2), w / 2, h / 2, {}, {} });
    }
    else
    {
        Camera cam;
        cam.target = (kit.lo + kit.hi) * 0.5f;
        cam.dist = 1.9f * len (kit.hi - kit.lo);
        cam.yaw = pos.size() > 2 ? (float) std::atof (pos[2]) : 0.3f;
        cam.pitch = pos.size() > 3 ? (float) std::atof (pos[3]) : 0.45f;
        cam.fit (kit, (float) w, (float) h);
        views.push_back ({ cam, 0, 0, w, h, {}, {} });
    }
    for (auto& v : views)
        render (kit, v.cam, v.w, v.h, 2, v.kitPx, &v.depth, nullptr);
    std::vector<std::uint32_t> drPx;

    const char* frames = pos.size() > 1 && std::strcmp (pos[0], "--frames") == 0 ? pos[1] : nullptr;
    const auto ev = groove();
    const double fps = 30.0, end = ev.back().t + 1.5;
    size_t next = 0;
    int bad = 0, nframes = 0;
    float worst = 0.0f, legWorst = 0.0f, hairWorst = 0.0f;
    double buildMs = 0, drawMs = 0;
    for (int f = 0; f / fps < end; ++f)
    {
        const double now = f / fps;
        // hits are seen on the frame after they sound, like the editor's timer
        bool hitNow = false;
        while (next < ev.size() && ev[next].t <= now)
        {
            dr.strike (ev[next].pad, ev[next].vel, now);
            ++next;
            hitNow = true;
        }
        auto t0 = std::chrono::steady_clock::now();
        const bool moved = dr.update (now);
        buildMs += std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
        if (! finite (dr.mesh())) { std::printf ("  not finite at %.2f s\n", now); return 1; }
        for (int hnd = 0; hnd < 2; ++hnd)
            if (dr.stickReach (hnd) > 0.31f * 1.25f) { ++bad; std::printf ("  hand %d: the stick slides %.0f cm out of the hand (%.2f s)\n", hnd, (dr.stickReach (hnd) - 0.31f) * 100, now); }
        if (hitNow)
        {
            // every hand hit of this frame: one of the tips is on it
            for (size_t k = next; k-- > 0 && ev[k].t > now - 1.0 / fps;)
            {
                const int pad = ev[k].pad;
                if (pad == 0) { if ((dr.lastKickWasLeft() ? dr.leftKickPedalAngle() : dr.kickPedalAngle()) > 0.1f) { ++bad; std::printf ("  kick pedal up at a hit (%.2f s)\n", now); } continue; }
                if (pad == 29 || pad == 5) continue;
                float best = 1e9f;
                for (int hnd = 0; hnd < 2; ++hnd)
                    best = std::min (best, len (dr.stickTip (hnd) - dr.targetOf (pad)) / U);
                worst = std::max (worst, best);
                if (best > 0.04f) { ++bad; std::printf ("  pad %d: stick %.0f cm away at %.2f s\n", pad, best * 100, now); }
            }
        }
        if (frames != nullptr || f == 40)
        {
            std::vector<float> rgb ((size_t) w * h * 3);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    float* c = &rgb[((size_t) y * w + x) * 3];
                    c[0] = 0.07f + 0.05f * (float) y / (float) h; c[1] = 0.06f; c[2] = 0.09f;
                }
            auto over = [&] (int x, int y, std::uint32_t v)   // premultiplied "over"
            {
                float* c = &rgb[((size_t) y * w + x) * 3];
                const float a = (float) (v >> 24) / 255.0f;
                c[0] = c[0] * (1 - a) + (float) ((v >> 16) & 255) / 255.0f;
                c[1] = c[1] * (1 - a) + (float) ((v >> 8) & 255) / 255.0f;
                c[2] = c[2] * (1 - a) + (float) (v & 255) / 255.0f;
            };
            drawMs = 0;
            for (const auto& v : views)
            {
                for (int y = 0; y < v.h; ++y)
                    for (int x = 0; x < v.w; ++x) over (v.x + x, v.y + y, v.kitPx[(size_t) y * v.w + x]);
                // only the drummer's box is drawn each frame, behind the kit where the kit is nearer
                float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
                for (const auto& p : dr.mesh().pos)
                {
                    float sx, sy;
                    if (! v.cam.project (p, sx, sy)) continue;
                    x0 = std::min (x0, sx); y0 = std::min (y0, sy); x1 = std::max (x1, sx); y1 = std::max (y1, sy);
                }
                const int bx = std::max (0, (int) x0 - 2), by = std::max (0, (int) y0 - 2);
                const int bw = std::min (v.w, (int) x1 + 3) - bx, bh = std::min (v.h, (int) y1 + 3) - by;
                if (bw <= 0 || bh <= 0) continue;
                Camera c2 = v.cam;
                c2.cx -= (float) bx; c2.cy -= (float) by;
                const DepthMap dm { v.depth.data(), v.w, v.h, bx, by };
                t0 = std::chrono::steady_clock::now();
                render (dr.mesh(), c2, bw, bh, 2, drPx, nullptr, &dm);
                drawMs += std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
                for (int y = 0; y < bh; ++y)
                    for (int x = 0; x < bw; ++x) over (v.x + bx + x, v.y + by + y, drPx[(size_t) y * bw + x]);
            }
            if (frames != nullptr)
            {
                char name[512];
                std::snprintf (name, sizeof name, "%s/f%04d.ppm", frames, nframes++);
                std::ofstream o (name, std::ios::binary);
                o << "P6\n" << w << " " << h << "\n255\n";
                for (float c : rgb)
                {
                    const unsigned char u = (unsigned char) std::min (255.0f, c * 255);
                    o.write ((const char*) &u, 1);
                }
            }
        }
        (void) moved;
        legWorst = std::max (legWorst, dr.legOverlap());
        hairWorst = std::max (hairWorst, dr.hairInBody());
    }
    std::printf ("  legs into the drums at most %.1f cm, hair inside the body at most %.1f cm\n", legWorst * 100, hairWorst * 100);
    if (legWorst > 0.01f) { std::printf ("  the legs go through the snare / toms\n"); ++bad; }
    if (hairWorst > 0.01f) { std::printf ("  the hair goes through the body\n"); ++bad; }
    const int nf = (int) (end * fps);
    std::printf ("  %zu hits, worst stick miss %.1f cm; %zu triangles; pose+mesh %.2f ms, drawn %.1f ms a frame\n",
                 ev.size(), worst * 100, dr.mesh().tris.size(), buildMs / nf, drawMs);
    // settles: nothing to redraw a few seconds after the last hit
    if (dr.update (end + 5.0)) { std::printf ("  still moving after the hits stopped\n"); ++bad; }

    // motion: the hit parts move like a cartoon (KitMotion.h) and come back to rest
    {
        KitMotion km;
        std::vector<KitMotion::PartSpec> parts;
        for (const auto& p : kPieces) parts.push_back ({ kit.findObject (p.name), (int) p.kind });
        km.setup (kit, parts, dr.seatPoint());
        if (km.still.tris.size() + km.layer.tris.size() != kit.tris.size()) { std::printf ("  motion: triangles lost in the split\n"); ++bad; }
        const int crash = kit.findObject ("Crash1"), snare = kit.findObject ("Snare");
        // the crash's vertex nearest the drummer, before and a little after the hit
        const auto& co = kit.objs[(size_t) crash];
        const V3 seat = dr.seatPoint();
        int nearV = -1; float nearD = 1e9f;
        for (size_t i = 0; i < km.layer.pos.size(); ++i)
        {
            const V3 p = km.layer.pos[i];
            if (p.x < co.lo.x || p.x > co.hi.x || p.y < co.lo.y || p.y > co.hi.y || p.z < co.lo.z || p.z > co.hi.z) continue;
            const float d = len (V3 { p.x - seat.x, 0, p.z - seat.z });
            if (d < nearD) { nearD = d; nearV = (int) i; }
        }
        const float y0 = km.layer.pos[(size_t) nearV].y;
        const float snareH0 = kit.objs[(size_t) snare].hi.y - kit.objs[(size_t) snare].lo.y;
        double t = 0;
        km.update (t);
        km.strike (crash, 1.0f, 7);
        km.strike (snare, 1.0f, 3);
        float tiltMax = 0, squashMax = 0, nearDrop = 0, snareMin = 1e9f;
        const auto t0 = std::chrono::steady_clock::now();
        int steps = 0;
        for (; t < 0.6; t += 1.0 / 60.0, ++steps)
        {
            km.update (t);
            tiltMax = std::max (tiltMax, km.maxTilt());
            squashMax = std::max (squashMax, km.maxSquash());
            if (t < 0.2) nearDrop = std::max (nearDrop, y0 - km.layer.pos[(size_t) nearV].y);
            float lo = 1e9f, hi = -1e9f;
            for (const auto& tr : km.layer.tris)
                if (tr.obj == snare)
                    for (int k = 0; k < 3; ++k) { lo = std::min (lo, km.layer.pos[(size_t) tr.v[k]].y); hi = std::max (hi, km.layer.pos[(size_t) tr.v[k]].y); }
            snareMin = std::min (snareMin, hi - lo);
            if (! finite (km.layer)) { std::printf ("  motion: not finite\n"); ++bad; break; }
        }
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / steps;
        const float deg = tiltMax * 57.3f;
        std::printf ("  motion: crash tips %.0f deg (near edge down %.1f cm), snare squashes to %.0f %%; %.3f ms a frame\n",
                     deg, nearDrop / U * 100, 100 * snareMin / snareH0, ms);
        if (deg < 8 || deg > 25) { std::printf ("  motion: the crash should rock 8..25 degrees\n"); ++bad; }
        if (nearDrop <= 0.005f * U) { std::printf ("  motion: the crash's near edge should go down first\n"); ++bad; }
        if (squashMax < 0.05f || squashMax > 0.2f || snareMin > 0.96f * snareH0) { std::printf ("  motion: the snare should squash 5..20 %%\n"); ++bad; }
        // a second hit while it still swings: no jump
        km.update (0.61);
        const auto before = km.layer.pos;
        km.strike (crash, 1.0f, 9);
        km.update (0.61 + 1.0 / 60.0);
        float jump = 0;
        for (size_t i = 0; i < before.size(); ++i) jump = std::max (jump, len (km.layer.pos[i] - before[i]));
        if (jump > 0.06f * U) { std::printf ("  motion: a second hit jumps %.1f cm\n", jump / U * 100); ++bad; }
        for (t = 0.7; t < 8.0 && km.update (t); t += 1.0 / 60.0) {}
        if (km.update (8.0)) { std::printf ("  motion: still moving 7 s after the hits\n"); ++bad; }
        else
        {
            KitMotion rest;
            rest.setup (kit, parts, dr.seatPoint());
            float off = 0;
            for (size_t i = 0; i < rest.layer.pos.size(); ++i) off = std::max (off, len (rest.layer.pos[i] - km.layer.pos[i]));
            if (off > 1e-4f * U) { std::printf ("  motion: not back at rest (%.2f cm)\n", off / U * 100); ++bad; }
            std::printf ("  motion: at rest after %.1f s\n", t);
        }
    }
    std::printf ("drummer: %s\n", bad == 0 ? "ALL OK" : "FAILED");
    return bad == 0 ? 0 : 1;
}
