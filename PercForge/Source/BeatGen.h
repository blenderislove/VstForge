#pragma once
#include "../../common/FloatCmp.h"
// Parts (Settings::part) play any style for a part of a song: Intro (the drums come in: cymbal and kick first, the snare
// halfway, a fill into the song), Verse (closed hats, less variation, a fill only at the end), Chorus (open hats, more
// kick, a crash every two bars), Bridge (half-time feel on the ride), Breakdown (half-time, crashes / china on the
// beats), Outro (a fill, then one last hit), Count-in (sticks on every beat).
// Beat generator (Grooves page): common drum patterns per style, turned into a groove of any length with fills every N
// bars, variation (extra kicks, ghost notes, open hats, hat rolls, jazz comping), swing and a choice of cymbal.
// Variation is rolled once per "dice" period (diceEvery bars play the same groove), and every varyEvery-th bar adds a
// little extra on top, like a drummer who keeps a beat and decorates the end of each phrase. Fills come in straight
// (16ths, 8ths, accents, linear, build-ups) and triplet (8th triplets, sextuplets, hand-hand-foot, quarter triplets)
// kinds: a straight beat can end in a triplet fill.
// Deterministic: the same settings and seed always give the same hits, so the preview is exactly what is dragged.
// Plain C++ (no JUCE); times are in quarter notes (beats), 4/4, notes are General MIDI drums (PercForge's pad notes).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <array>
#include <vector>

namespace beatgen
{
// General MIDI drum notes
enum Note { kHalfOpen = 23, kChoke = 28, kChoke2 = 29,   // PercForge's articulation pads: hi-hat half-open, crash chokes
            kKick = 36, kSide = 37, kSnare = 38, kRim = 40, kFloorLow = 41, kHat = 42, kFloor = 43, kPedal = 44, kTomMid = 45,
            kOpenHat = 46, kTomHi = 48, kCrash = 49, kRide = 51, kChina = 52, kBell = 53, kCowbell = 56, kCrash2 = 57,
            kTomHiRim = 50, kTomMidRim = 47, kFloorRim = 58 };   // PercForge's tom rim pads
constexpr int kCym = -1;   // a line played on "the cymbal": the style's own, or the one chosen in the settings

// one char per step: X accent, x normal, o soft, g ghost, . rest. A line shorter than a bar repeats ("x." = every other step).
struct Line { int note; const char* steps; };
struct Style
{
    const char* name;
    const char* group;
    int steps;          // per bar: 16 = sixteenths, 12 = eighth-note triplets, 32 = 32nds (double time), 24 = 16th triplets
    int bpm;            // a typical tempo (used when the song has none)
    int cymbal;         // the style's own cymbal note for kCym lines
    std::vector<Line> lines;   // a line may hold several bars (its length / steps)
    float swing = 0.0f;        // default swing
    bool ghosts = false;       // variation adds snare ghost notes
    bool rolls = false;        // variation adds hi-hat rolls (trap)
    bool comp = false;         // variation adds jazz comping (snare / kick on triplet partials)
    bool fixedKick = false;    // variation leaves the kick alone (blasts, double kick)
    bool metal = false;        // fills keep a double kick under them
    int num = 4, den = 4;      // time signature; the bar is num * 4 / den quarter notes long (7/8 = 3.5)
    const char* groups = nullptr;   // odd meters: the pulse groups in eighths ("223" = 2+2+3); none = every beat
    float feel = 0.0f;         // where the style sits: > 0 laid back (snare late), < 0 pushed (on top); 0 = from its group
    bool konnakol = false;     // fills are konnakol phrases: tihais (a phrase three times, landing on 1) or odd groupings
    int konnakolVoice = 0;     // konnakol fills: 0 = around the kit, 1 = on the snare (accents, ghosts between, Thom = kick)
    int sayGroup = 0;          // > 0: the syllables count in groups of this many steps running across the bars (5s over 4)
};

// where a style sits against the beat (beats the snare moves; + = late): its own, or its group's habit
inline float styleFeel (const Style& st)
{
    if (! fcmp::isZero (st.feel)) return st.feel;
    const std::string g (st.group), n (st.name);
    if (g == "Hip hop" && n != "Drum and bass") return 0.035f;   // behind the beat
    if (n.find ("Neo-soul") != std::string::npos || n.find ("Gospel") != std::string::npos || n.find ("Reggae") != std::string::npos
        || n.find ("dembow") != std::string::npos || n.find ("Purdie") != std::string::npos)
        return 0.03f;
    if (g == "Punk" || n.find ("Thrash") != std::string::npos || n == "Drum and bass" || n.find ("Train") != std::string::npos)
        return -0.02f;   // on top of the beat
    return 0.0f;
}

// a style's bar in quarter notes, and where its pulses fall (steps): every quarter, or the eighth-note groups
inline double barQuarters (const Style& st) { return st.num * 4.0 / st.den; }
inline std::vector<int> pulseSteps (const Style& st)
{
    std::vector<int> p;
    const double perEighth = st.steps / (barQuarters (st) * 2.0);
    if (st.groups != nullptr)
    {
        int at = 0;
        for (const char* g = st.groups; *g != 0; ++g) { p.push_back ((int) std::lround (at * perEighth)); at += *g - '0'; }
    }
    else if (st.den == 8)   // 6/8, 9/8, 12/8: dotted quarters
        for (int e = 0; e < st.num; e += 3) p.push_back ((int) std::lround (e * perEighth));
    else
        for (int b = 0; b < st.num; ++b) p.push_back ((int) std::lround (b * perEighth * 2.0));
    return p;
}
// Konnakol (South Indian spoken rhythm): the syllables for a group of n strokes (Ta Ki Ta = 3, Ta Ka Di Mi = 4 ...)
inline const char* konnakolWord (int n, int i)
{
    static const char* const w[10][9] {
        {}, { "Ta" }, { "Ta", "Ka" }, { "Ta", "Ki", "Ta" }, { "Ta", "Ka", "Di", "Mi" }, { "Ta", "Di", "Gi", "Na", "Thom" },
        { "Ta", "Ka", "Ta", "Ka", "Di", "Mi" }, { "Ta", "Ki", "Ta", "Ta", "Ka", "Di", "Mi" },
        { "Ta", "Ka", "Di", "Mi", "Ta", "Ka", "Jo", "Nu" }, { "Ta", "Ka", "Di", "Mi", "Ta", "Ka", "Ta", "Ki", "Ta" } };
    if (n < 1 || n > 9 || i < 0) return nullptr;
    return w[n][i % n];
}
// Konnakol for notes as they come (a MIDI track, an e-drum): each stroke counted inside its beat like a file's, but
// without knowing the rest of the beat, so the grid (16ths, triplets, 32nds, sextuplets) is the simplest one this
// stroke sits on, the beat's earlier grid first. Real-time safe.
struct LiveCounter
{
    // beat = where the stroke falls in quarter notes; gap = the shortest time between two strokes, in quarters
    // (closer ones are one stroke: a kick under a hat). nullptr = the same stroke as the last.
    const char* at (double beat, double gap)
    {
        if (beat - lastBeat < gap && beat >= lastBeat) return nullptr;
        lastBeat = beat;
        int b = (int) std::floor (beat + 1.0e-3);
        const double f = std::clamp (beat - b, 0.0, 0.9999);
        int grid = 0;
        double best = 1.0e9;
        const int tryFirst = b == lastBeatIdx ? lastGrid : 0;
        for (int g : { tryFirst, 4, 3, 8, 6 })
        {
            if (g == 0) continue;
            const double err = std::abs (f * g - std::round (f * g)) / g;
            if (err < 0.035) { grid = g; break; }   // the first (simplest) grid it sits on
            if (err < best) { best = err; grid = g; }
        }
        int i = (int) std::lround (f * grid);
        if (i >= grid) { i = 0; ++b; }   // just before the next beat: its Ta
        lastBeatIdx = b;
        lastGrid = grid;
        return konnakolWord (grid, i);
    }
    void reset() { lastBeat = -1.0e9; lastBeatIdx = -1000000; lastGrid = 0; }

private:
    double lastBeat = -1.0e9;
    int lastBeatIdx = -1000000, lastGrid = 0;
};
// the syllable for a step of a bar: counted inside its beat (or its odd-meter group), as a drummer would say it
inline const char* konnakolAt (const std::vector<int>& pulses, int steps, int step)
{
    if (pulses.empty() || step < 0 || step >= steps) return nullptr;
    size_t g = 0;
    while (g + 1 < pulses.size() && pulses[g + 1] <= step) ++g;
    const int start = pulses[g], end = g + 1 < pulses.size() ? pulses[g + 1] : steps;
    int n = end - start, i = step - start;
    if (n > 9 && n % 2 == 0) { n /= 2; if (i % 2 != 0) return nullptr; i /= 2; }   // long groups: count in eighths
    return konnakolWord (n, i);
}
inline std::string meterName (const Style& st) { return std::to_string (st.num) + "/" + std::to_string (st.den); }

inline const std::vector<Style>& styles()
{
    static const std::vector<Style> s {
        // ---- Rock
        { "Rock 8ths", "Rock", 16, 110, kHat,
          { { kKick, "x.......x.x....." }, { kSnare, "....X.......X..." }, { kCym, "x.o.x.o.x.o.x.o." } } },
        { "Rock: driving 16ths", "Rock", 16, 120, kHat,
          { { kKick, "x.x.....x.x....." }, { kSnare, "....X.......X..." }, { kCym, "xoxoxoxoxoxoxoxo" } } },
        { "Rock: half-time", "Rock", 16, 140, kHat,
          { { kKick, "x.........x....." }, { kSnare, "........X......." }, { kCym, "x.o.x.o.x.o.x.o." } } },
        { "Rock: ballad on the ride", "Rock", 16, 72, kRide,
          { { kKick, "x.......x.x....." }, { kSnare, "....X.......X..." }, { kCym, "x...x...x...x..." } } },
        { "Rock: tom groove", "Rock", 16, 105, kFloor,
          { { kKick, "x.......x......." }, { kSnare, "....X.......X..." }, { kCym, "x.o.x.o.x.o.x.o." } } },
        // ---- Pop / Dance
        { "Four on the floor", "Pop / Dance", 16, 124, kHat,
          { { kKick, "x...x...x...x..." }, { kSnare, "....X.......X..." }, { kCym, "x.o.x.o.x.o.x.o." } } },
        { "Disco", "Pop / Dance", 16, 118, kHat,
          { { kKick, "x...x...x...x..." }, { kSnare, "....X.......X..." }, { kCym, "o...o...o...o..." },
            { kOpenHat, "..x...x...x...x." } } },
        { "Pop: syncopated", "Pop / Dance", 16, 100, kHat,
          { { kKick, "x......x..x....." }, { kSnare, "....X.......X..." }, { kCym, "x.o.x.o.x.o.x.o." } } },
        // ---- Funk / Soul
        { "Funk 16ths", "Funk / Soul", 16, 98, kHat,
          { { kKick, "x.....x...x..x.." }, { kSnare, "....X..g.g..X..g" }, { kCym, "xoxoxoxoxoxoxoxo" } }, 0.0f, true },
        { "Funk: two-bar", "Funk / Soul", 16, 95, kHat,
          { { kKick, "x.x....x..x.....x.....x..x.x...." }, { kSnare, "....X..g.g..X...g...X..g....X.g." },
            { kCym, "xoxoxoxoxoxoxoxo" } }, 0.0f, true },
        { "Neo-soul (swung 16ths)", "Funk / Soul", 16, 82, kHat,
          { { kKick, "x......x..x....." }, { kSnare, "....X..g....X..g" }, { kCym, "x.oox.oox.oox.oo" } }, 0.55f, true },
        // ---- Shuffle / Jazz (eighth-note triplets)
        { "Shuffle", "Shuffle / Jazz", 12, 120, kHat,
          { { kKick, "x.....x....." }, { kSnare, "...X.....X.." }, { kCym, "x.ox.ox.ox.o" } } },
        { "Half-time shuffle", "Shuffle / Jazz", 12, 85, kHat,
          { { kKick, "x.......x.x." }, { kSnare, ".g.g.gX.g.g." }, { kCym, "x.ox.ox.ox.o" } }, 0.0f, true },
        { "Jazz swing", "Shuffle / Jazz", 12, 140, kRide,
          { { kKick, "g..g..g..g.." }, { kPedal, "...x.....x.." }, { kCym, "x..x.ox..x.o" } }, 0.0f, false, false, true },
        { "Blues: slow 12/8", "Shuffle / Jazz", 12, 60, kRide,
          { { kKick, "x.....x....." }, { kSnare, "...X.....X.." }, { kCym, "xooxooxooxoo" } } },
        // ---- Latin / Reggae
        { "Bossa nova", "Latin / Reggae", 16, 130, kHat,
          { { kKick, "x..xx..xx..xx..x" }, { kSide, "x..x..x...x..x....x..x...x..x..." }, { kCym, "o.o.o.o.o.o.o.o." } } },
        { "Reggae one drop", "Latin / Reggae", 12, 75, kHat,
          { { kKick, "......x....." }, { kSide, "......x....." }, { kCym, "x.ox.ox.ox.o" } } },
        { "Samba", "Latin / Reggae", 16, 100, kHat,
          { { kKick, "x..xx..xx..xx..x" }, { kSnare, "g.gxg.gxg.gxg.gx" }, { kCym, "o.o.o.o.o.o.o.o." } } },
        // ---- Hip hop
        { "Boom bap", "Hip hop", 16, 90, kHat,
          { { kKick, "x......x..x....." }, { kSnare, "....X.......X..." }, { kCym, "x.o.x.o.x.o.x.o." } }, 0.4f, true },
        { "Trap", "Hip hop", 16, 140, kHat,
          { { kKick, "x......x..x....x" }, { kSnare, "........X......." }, { kCym, "x.o.x.o.x.o.x.o." } }, 0.0f, false, true },
        // ---- Punk
        { "Punk 8ths", "Punk", 16, 180, kRide,
          { { kKick, "x.x...x.x.x...x." }, { kSnare, "....X.......X..." }, { kCym, "x.x.x.x.x.x.x.x." } } },
        { "D-beat", "Punk", 16, 170, kCrash,
          { { kKick, "x.x..x..x.x..x.." }, { kSnare, "....X.......X..." }, { kCym, "x.x.x.x.x.x.x.x." } } },
        { "Skank / polka", "Punk", 16, 200, kRide,
          { { kKick, "x...x...x...x..." }, { kSnare, "..X...X...X...X." }, { kCym, "x...x...x...x..." } } },
        // ---- Metal
        { "Metal: double kick", "Metal: grooves", 16, 160, kCrash,
          { { kKick, "xoxoxoxoxoxoxoxo" }, { kSnare, "....X.......X..." }, { kCym, "x...x...x...x..." } },
          0.0f, false, false, false, true, true },
        { "Metal: gallop", "Metal: grooves", 16, 170, kRide,
          { { kKick, "x.xxx.xxx.xxx.xx" }, { kSnare, "....X.......X..." }, { kCym, "x.x.x.x.x.x.x.x." } },
          0.0f, false, false, false, true, true },
        { "Thrash", "Metal: grooves", 16, 200, kCrash,
          { { kKick, "x.x.x.x.x.x.x.x." }, { kSnare, "....X.......X..." }, { kCym, "x...x...x...x..." } },
          0.0f, false, false, false, true, true },
        { "Blast beat: traditional", "Metal: blasts", 16, 190, kRide,
          { { kKick, "x.x.x.x.x.x.x.x." }, { kSnare, ".x.x.x.x.x.x.x.x" }, { kCym, "x.x.x.x.x.x.x.x." } },
          0.0f, false, false, false, true, true },
        { "Blast beat: hammer", "Metal: blasts", 16, 190, kRide,
          { { kKick, "x.x.x.x.x.x.x.x." }, { kSnare, "x.x.x.x.x.x.x.x." }, { kCym, "x.x.x.x.x.x.x.x." } },
          0.0f, false, false, false, true, true },
        { "Blast beat: bomb", "Metal: blasts", 16, 180, kCrash,
          { { kKick, "xxxxxxxxxxxxxxxx" }, { kSnare, "x.x.x.x.x.x.x.x." }, { kCym, "x.x.x.x.x.x.x.x." } },
          0.0f, false, false, false, true, true },
        { "Blast beat: euro (cymbal with snare)", "Metal: blasts", 16, 190, kRide,
          { { kKick, "x.x.x.x.x.x.x.x." }, { kSnare, ".x.x.x.x.x.x.x.x" }, { kCym, ".x.x.x.x.x.x.x.x" } },
          0.0f, false, false, false, true, true },
        { "Metal: breakdown", "Metal: grooves", 16, 130, kChina,
          { { kKick, "x..x..x...x.x..." }, { kSnare, "........X......." }, { kCym, "x...x...x...x..." } },
          0.0f, false, false, false, true, true },
        { "Djent: syncopated", "Metal: grooves", 16, 120, kChina,
          { { kKick, "x..x..x..x...x.." }, { kSnare, "........X......." }, { kCym, "x...x...x...x..." } },
          0.0f, false, false, false, true, true },
        // ---- Metal, added later (appended: the style number is remembered)
        { "Blast: kick + hi-hat, then snare", "Metal: blasts", 16, 200, kHat,
          { { kKick, "x." }, { kSnare, ".x" }, { kCym, "x." } },
          0.0f, false, false, false, true, true },
        { "Blast: snare + ride, then kick", "Metal: blasts", 16, 200, kRide,
          { { kSnare, "x." }, { kCym, "x." }, { kKick, ".x" } },
          0.0f, false, false, false, true, true },
        { "Blast: snare + hi-hat, then kick", "Metal: blasts", 16, 200, kHat,
          { { kSnare, "x." }, { kCym, "x." }, { kKick, ".x" } },
          0.0f, false, false, false, true, true },
        { "Blast: double time, kick leads", "Metal: blasts", 32, 120, kRide,
          { { kKick, "x." }, { kSnare, ".x" }, { kCym, "x." } },
          0.0f, false, false, false, true, true },
        { "Blast: double time, snare leads", "Metal: blasts", 32, 120, kRide,
          { { kSnare, "x." }, { kCym, "x." }, { kKick, ".x" } },
          0.0f, false, false, false, true, true },
        { "Blast: double time hammer", "Metal: blasts", 32, 120, kRide,
          { { kKick, "x." }, { kSnare, "x." }, { kCym, "x." } },
          0.0f, false, false, false, true, true },
        { "Blast: double time, crash on the beat", "Metal: blasts", 32, 120, kCrash,
          { { kKick, "x." }, { kSnare, ".x" }, { kCym, "x......." } },
          0.0f, false, false, false, true, true },
        { "Blast: one bar blast, one bar double kick", "Metal: blasts", 16, 190, kRide,
          { { kKick, "x.x.x.x.x.x.x.x.xxxxxxxxxxxxxxxx" }, { kSnare, ".x.x.x.x.x.x.x.x....X.......X..." }, { kCym, "x.x.x.x.x.x.x.x.x...x...x...x..." } },
          0.0f, false, false, false, true, true },
        { "Snare, kick kick kick", "Metal: kick and snare cells", 16, 160, kRide,
          { { kSnare, "X..." }, { kKick, ".xxx" }, { kCym, "x..." } },
          0.0f, false, false, false, true, true },
        { "Snare, kick kick kick (double time)", "Metal: kick and snare cells", 32, 110, kRide,
          { { kSnare, "X..." }, { kKick, ".xxx" }, { kCym, "x..." } },
          0.0f, false, false, false, true, true },
        { "Kick kick kick, snare", "Metal: kick and snare cells", 16, 160, kRide,
          { { kKick, "xxx." }, { kSnare, "...X" }, { kCym, "x..." } },
          0.0f, false, false, false, true, true },
        { "Kick, snare, kick kick", "Metal: kick and snare cells", 16, 160, kRide,
          { { kKick, "x.xx" }, { kSnare, ".X.." }, { kCym, "x..." } },
          0.0f, false, false, false, true, true },
        { "Snare kick kick (triplets)", "Metal: kick and snare cells", 12, 170, kRide,
          { { kSnare, "X.." }, { kKick, ".xx" }, { kCym, "x.." } },
          0.0f, false, false, false, true, true },
        { "Snare kick kick (16th triplets)", "Metal: kick and snare cells", 24, 130, kRide,
          { { kSnare, "X.." }, { kKick, ".xx" }, { kCym, "x....." } },
          0.0f, false, false, false, true, true },
        { "Kick kick snare (triplets)", "Metal: kick and snare cells", 12, 170, kRide,
          { { kKick, "xx." }, { kSnare, "..X" }, { kCym, "x.." } },
          0.0f, false, false, false, true, true },
        { "Triplet blast: kick snare kick", "Metal: triplets", 12, 180, kRide,
          { { kKick, "x.x" }, { kSnare, ".X." }, { kCym, "x.." } },
          0.0f, false, false, false, true, true },
        { "Triplet double kick", "Metal: triplets", 12, 140, kCrash,
          { { kKick, "x" }, { kSnare, "...X.....X.." }, { kCym, "x.." } },
          0.0f, false, false, false, true, true },
        { "Triplet double kick (16th triplets)", "Metal: triplets", 24, 120, kRide,
          { { kKick, "x" }, { kSnare, "......X...........X....." }, { kCym, "x.." } },
          0.0f, false, false, false, true, true },
        { "Triplet gallop", "Metal: triplets", 12, 150, kRide,
          { { kKick, "xx." }, { kSnare, "...X.....X.." }, { kCym, "x.." } },
          0.0f, false, false, false, true, true },
        { "Triplet crawl, snare on 3", "Metal: triplets", 12, 80, kChina,
          { { kKick, "x.x" }, { kSnare, "......X....." }, { kCym, "x.." } },
          0.0f, false, false, false, true, true },
        { "Double kick 32nds", "Metal: double kick", 32, 110, kCrash,
          { { kKick, "x" }, { kSnare, "........X...............X......." }, { kCym, "x......." } },
          0.0f, false, false, false, true, true },
        { "Double kick, half-time snare", "Metal: double kick", 16, 150, kChina,
          { { kKick, "x" }, { kSnare, "........X......." }, { kCym, "x..." } },
          0.0f, false, false, false, true, true },
        { "Double kick with ride bell", "Metal: double kick", 16, 160, kBell,
          { { kKick, "x" }, { kSnare, "....X.......X..." }, { kCym, "x.x." } },
          0.0f, false, false, false, true, true },
        { "Thrash beat (skank)", "Metal: grooves", 16, 220, kCrash,
          { { kKick, "x..." }, { kSnare, "..X." }, { kCym, "x..." } },
          0.0f, false, false, false, true, true },
        { "Thrash beat, double time", "Metal: grooves", 32, 150, kCrash,
          { { kKick, "x..." }, { kSnare, "..X." }, { kCym, "x..." } },
          0.0f, false, false, false, true, true },
        // ---- added later (append only: the user setting genStyle stores the index)
        { "Motown (snare on every beat)", "Pop / Dance", 16, 120, kHat,
          { { kKick, "x.......x.x....." }, { kSnare, "x...X...x...X..." }, { kCym, "x.o.x.o.x.o.x.o." } } },
        { "Train beat", "Rock", 16, 130, kHat,
          { { kKick, "x.......x......." }, { kSnare, "ggggXgggggggXggg" }, { kCym, "x..............." } } },
        { "Rock: chorus on open hats", "Rock", 16, 120, kOpenHat,
          { { kKick, "x.....x.x.x....." }, { kSnare, "....X.......X..." }, { kCym, "x.x.x.x.x.x.x.x." } } },
        { "Indie: floor-tom eighths", "Rock", 16, 115, kFloor,
          { { kKick, "x.......x.x....." }, { kSnare, "....X.......X..." }, { kCym, "x.x.x.x.x.x.x.x." } } },
        { "Afrobeat", "Latin / Reggae", 16, 105, kHat,
          { { kKick, "x......x..x....." }, { kSnare, "..g.X..g.g..X.g." }, { kCym, "x.xxx.xxx.xxx.xx" } }, 0.0f, true },
        { "Reggaeton (dembow)", "Latin / Reggae", 16, 95, kHat,
          { { kKick, "x...x...x...x..." }, { kSnare, "...x..x....x..x." }, { kCym, "x.x.x.x.x.x.x.x." } } },
        { "Drum and bass", "Hip hop", 16, 172, kHat,
          { { kKick, "x.........x....." }, { kSnare, "....X.......X..." }, { kCym, "x.x.x.x.x.x.x.x." } }, 0.0f, true },
        { "Country two-beat", "Rock", 16, 150, kHat,
          { { kKick, "x.......x......." }, { kSnare, "....X.......X..." }, { kCym, "..x...x...x...x." } } },
        // ---- odd and other time signatures (steps = sixteenths of the bar, triplets where it says)
        { "Waltz (3/4)", "Odd time", 12, 150, kHat,
          { { kKick, "x..........." }, { kSnare, "....x...x..." }, { kCym, "x...x...x..." } },
          0.0f, false, false, false, false, false, 3, 4 },
        { "Rock in 3/4", "Odd time", 12, 120, kHat,
          { { kKick, "x.......x..." }, { kSnare, "....X......." }, { kCym, "x.o.x.o.x.o." } },
          0.0f, false, false, false, false, false, 3, 4 },
        { "Jazz waltz (3/4)", "Odd time", 9, 150, kRide,
          { { kKick, "x........" }, { kPedal, "...x..x.." }, { kCym, "x..x.xx.." } },
          0.0f, false, false, true, false, false, 3, 4 },
        { "Metal waltz (3/4, double kick)", "Odd time", 12, 160, kCrash,
          { { kKick, "x" }, { kSnare, "....X......." }, { kCym, "x...x...x..." } },
          0.0f, false, false, false, true, true, 3, 4 },
        { "6/8 ballad", "Odd time", 12, 75, kHat,
          { { kKick, "x..........." }, { kSnare, "......X....." }, { kCym, "x.x.x.x.x.x." } },
          0.0f, false, false, false, false, false, 6, 8 },
        { "6/8 rock", "Odd time", 12, 90, kHat,
          { { kKick, "x...x.x....." }, { kSnare, "......X....." }, { kCym, "x.x.x.x.x.x." } },
          0.0f, false, false, false, false, false, 6, 8 },
        { "5/4 rock (3 + 2)", "Odd time", 20, 120, kHat,
          { { kKick, "x.......x.....x....." }, { kSnare, "....X.......X.....X." }, { kCym, "x.o.x.o.x.o.x.o.x.o." } },
          0.0f, false, false, false, false, false, 5, 4 },
        { "7/8 (2 + 2 + 3)", "Odd time", 14, 130, kHat,
          { { kKick, "x.......x.x..." }, { kSnare, "....X.......X." }, { kCym, "x.x.x.x.x.x.x." } },
          0.0f, false, false, false, false, false, 7, 8, "223" },
        { "7/8 prog on the ride (3 + 2 + 2)", "Odd time", 14, 125, kRide,
          { { kKick, "x.....x...x..." }, { kSnare, "......X.....X." }, { kCym, "x.x.x.x.x.x.x." } },
          0.0f, true, false, false, false, false, 7, 8, "322" },
        { "7/8 djent (3 + 2 + 2)", "Odd time", 14, 140, kChina,
          { { kKick, "x..x.x.x..x.xx" }, { kSnare, "......X......." }, { kCym, "x.....x...x..." } },
          0.0f, false, false, false, true, true, 7, 8, "322" },
        { "9/8 (2 + 2 + 2 + 3)", "Odd time", 18, 140, kHat,
          { { kKick, "x.......x.......x." }, { kSnare, "....X.......X....." }, { kCym, "x.x.x.x.x.x.x.x.x." } },
          0.0f, false, false, false, false, false, 9, 8, "2223" },
        { "Afro 12/8 (bell)", "Latin / Reggae", 12, 100, kCowbell,
          { { kKick, "x.....x....." }, { kRim, "...x.....x.." }, { kCym, "x.x.xx.x.x.x" } } },
        // ---- more Latin, funk and gospel
        { "Son clave (3-2) on the side stick", "Latin / Reggae", 16, 100, kHat,
          { { kKick, "......x.....x..." }, { kSide, "x..x..x.............x...x......." }, { kCym, "x.x.x.x.x.x.x.x." } } },
        { "Cascara (2-3) on the ride", "Latin / Reggae", 16, 105, kRide,
          { { kKick, "......x.....x..." }, { kSide, "....x...x.......x..x..x........." }, { kCym, "x.xx.x.xx.x.x.x." } } },
        { "Songo", "Latin / Reggae", 16, 110, kCowbell,
          { { kKick, "...x..x....x..x." }, { kSnare, "g.gXg.g.gXg.gx.g" }, { kCym, "x.x.x.x.x.x.x.x." } }, 0.0f, true },
        { "Mozambique", "Latin / Reggae", 16, 115, kCowbell,
          { { kKick, "x...x...x...x..." }, { kSnare, "..x..x.x..x..x.x" }, { kCym, "x.x.x.xx.xx.x.xx" } } },
        { "Purdie shuffle (half-time)", "Shuffle / Jazz", 12, 90, kHat,
          { { kKick, "x.......x.x.x.....x.x..." }, { kSnare, ".g..g.X..g...g..g.X..g.g" }, { kCym, "x.xx.xx.xx.x" } }, 0.0f, true },
        { "Gospel chops (16th triplets)", "Funk / Soul", 24, 100, kHat,
          { { kKick, "x.....x..x..x.....x..x.." }, { kSnare, "...X.....g.g..g...X...gg" }, { kCym, "..x.x...x.x...x.x...x.x." } }, 0.0f, true },
        // death metal: the ride's bow and bell as two voices of one pattern
        { "Death metal: skank, bell with the snare", "Metal: death", 16, 200, kRide,
          { { kKick, "x...x...x...x..." }, { kSnare, "..X...X...X...X." }, { kRide, "x...x...x...x..." }, { kBell, "..x...x...x...x." } },
          0.0f, false, false, false, true, true },
        { "Death metal: double kick, bow and bell", "Metal: death", 16, 170, kRide,
          { { kKick, "x" }, { kSnare, "....X.......X..." }, { kRide, "..x.x...x...x.x." }, { kBell, "X.....X...X....." } },
          0.0f, false, false, false, true, true },
        { "Death metal: blast, bell on the beat", "Metal: death", 16, 190, kRide,
          { { kKick, "x." }, { kSnare, ".x" }, { kRide, "..x." }, { kBell, "x..." } },
          0.0f, false, false, false, true, true },
        { "Death metal: slow crush (half-time, china)", "Metal: death", 16, 90, kChina,
          { { kKick, "x" }, { kSnare, "........X......." }, { kCym, "x...x...x...x..." }, { kBell, "..x...x...x...x." } },
          0.0f, false, false, false, true, true },
        { "Death metal: gallop on the bell", "Metal: death", 16, 180, kBell,
          { { kKick, "x.xxx.xxx.xxx.xx" }, { kSnare, "....X.......X..." }, { kCym, "x.x.x.x.x.x.x.x." } },
          0.0f, false, false, false, true, true },
        // konnakol: grooves counted in South Indian syllables, fills that are konnakol phrases (tihais, odd groupings)
        { "Konnakol: Ta Ka Di Mi groove", "Konnakol", 16, 100, kHat,
          { { kKick, "x.....x...x....." }, { kSnare, "....X.......X..." }, { kCym, "x.x.x.x.x.x.x.x." } },
          0.0f, true, false, false, false, false, 4, 4, nullptr, 0.0f, true },
        { "Konnakol: Ta Ki Ta (threes over four)", "Konnakol", 16, 110, kRide,
          { { kKick, "x..x..x..x..x.x." }, { kSnare, "....X.......X..." }, { kCym, "X..x..X..x..X.x." } },
          0.0f, false, false, false, false, false, 4, 4, nullptr, 0.0f, true },
        { "Konnakol: fives over two bars (Ta Di Gi Na Thom)", "Konnakol", 16, 115, kRide,
          { { kKick, "x....x....x....x....x....x....x." }, { kSnare, "....X.......X.......X.......X..." }, { kCym, "x.x." } },
          0.0f, false, false, false, false, false, 4, 4, nullptr, 0.0f, true },
        { "Konnakol: misra chapu (7/8, Ta Ki Ta Ta Ka Di Mi)", "Konnakol", 14, 120, kRide,
          { { kKick, "x.....x...x..." }, { kSnare, "......X.....x." }, { kCym, "x.x.x.x.x.x.x." } },
          0.0f, false, false, false, false, false, 7, 8, "322", 0.0f, true },
        { "Konnakol: khanda chapu (5/8, Ta Ka Ta Ki Ta)", "Konnakol", 10, 130, kHat,
          { { kKick, "x...x....." }, { kSnare, "....X...x." }, { kCym, "x.x.x.x.x." } },
          0.0f, false, false, false, false, false, 5, 8, "23", 0.0f, true },
        { "Konnakol metal: fives on the double kick", "Konnakol", 16, 150, kChina,
          { { kKick, "x" }, { kSnare, "X....X....X....X....X....X....X." }, { kCym, "x...x...x...x...x...x...x...x..." } },
          0.0f, false, false, false, true, true, 4, 4, nullptr, 0.0f, true },
        // konnakol on the snare: the phrase is the snare part (accents on each group's Ta, ghosts between), the fills
        // are snare phrases too
        { "Konnakol snare: Ta Ka Di Mi ghosts", "Konnakol", 16, 92, kHat,
          { { kKick, "x.....x...x....." }, { kSnare, "gogoXgoggogoXgog" }, { kCym, "x.x.x.x.x.x.x.x." } },
          0.0f, false, false, false, false, false, 4, 4, nullptr, 0.0f, true, 1 },
        { "Konnakol snare: Ta Ki Ta (threes over four)", "Konnakol", 16, 96, kHat,
          { { kKick, "x...............x...........x..................x................" },
            { kSnare, "XgoXgoXgoXgoXgoXgoXgoXgoXgoXgoXgoXgoXgoXgoXgoXgo" }, { kCym, "x...x...x...x..." } },
          0.0f, false, false, false, false, false, 4, 4, nullptr, 0.0f, true, 1, 3 },
        { "Konnakol snare: Ta Di Gi Na Thom (fives over four)", "Konnakol", 16, 100, kHat,
          { { kKick, "....x" }, { kSnare, "Xgog." }, { kCym, "x.x." } },
          0.0f, false, false, false, false, false, 4, 4, nullptr, 0.0f, true, 1, 5 },
        { "Konnakol snare: sevens (Ta Ki Ta Ta Ka Di Mi)", "Konnakol", 16, 100, kRide,
          { { kKick, "x......" }, { kSnare, "XgoXgog" }, { kCym, "x...x...x...x..." } },
          0.0f, false, false, false, false, false, 4, 4, nullptr, 0.0f, true, 1, 7 },
        { "Konnakol snare: misra chapu (7/8)", "Konnakol", 14, 112, kHat,
          { { kKick, "x.....x...x..." }, { kSnare, "XgoXgogXgoXgog" }, { kCym, "x.x.x.x.x.x.x." } },
          0.0f, false, false, false, false, false, 7, 8, "322", 0.0f, true, 1 },
        { "Konnakol snare metal: fives over the double kick", "Konnakol", 16, 140, kChina,
          { { kKick, "x" }, { kSnare, "Xgogg" }, { kCym, "x...x...x...x..." } },
          0.0f, false, false, false, true, true, 4, 4, nullptr, 0.0f, true, 1, 5 },
    };
    return s;
}

// a style's family: the group up to ':' ("Metal: blasts" -> "Metal"), so "Surprise me" keeps metal metal
inline std::string familyOf (const Style& st)
{
    const std::string g (st.group);
    return g.substr (0, g.find (':'));
}

// ---- your own styles (the step editor): kept beside the built-in ones under numbers from kUserStyleBase, so
// appending built-in styles never moves them. Each is based on a built-in style (its steps, time signature, feel) with
// its own lines. UI thread only (the audio thread only plays rendered sequences).
constexpr int kUserStyleBase = 1000;
constexpr int kEditStyle = kUserStyleBase - 1;   // the style being edited, before it is saved
struct UserStyle
{
    std::string name;
    int base = 0;                                     // the built-in style it started from
    std::vector<std::pair<int, std::string>> lines;   // note (kCym = the cymbal) -> steps
    Style style {};                                   // points into the strings above: never copy a UserStyle
    UserStyle() = default;
    UserStyle (const UserStyle&) = delete;
};
// a deleted style leaves an empty place, so the numbers of the others (in saved songs) stay
inline std::vector<std::unique_ptr<UserStyle>>& userStyles() { static std::vector<std::unique_ptr<UserStyle>> u; return u; }
inline std::unique_ptr<UserStyle>& editedStyle() { static std::unique_ptr<UserStyle> e; return e; }

inline std::unique_ptr<UserStyle> makeUserStyle (std::string name, int base, std::vector<std::pair<int, std::string>> lines)
{
    auto u = std::make_unique<UserStyle>();
    u->name = std::move (name);
    u->base = std::clamp (base, 0, (int) styles().size() - 1);
    const Style& b = styles()[(size_t) u->base];
    for (auto& [note, steps] : lines)
    {
        // whole bars only: pad with rests (a line shorter than a bar would repeat, which the editor does not show)
        const size_t bars = std::max<size_t> (1, (steps.size() + (size_t) b.steps - 1) / (size_t) b.steps);
        steps.resize (bars * (size_t) b.steps, '.');
        for (auto& c : steps) if (c != 'X' && c != 'x' && c != 'o' && c != 'g') c = '.';
    }
    u->lines = std::move (lines);
    u->style = b;
    u->style.name = u->name.c_str();
    u->style.group = "Your styles";
    u->style.lines.clear();
    for (const auto& [note, steps] : u->lines) u->style.lines.push_back ({ note, steps.c_str() });
    return u;
}

inline bool isUserStyle (int id) { return id == kEditStyle || id >= kUserStyleBase; }
// a style by its number: built-in, your own, or the one being edited (a missing one falls back to the first)
inline const Style& styleOf (int id)
{
    if (id == kEditStyle && editedStyle() != nullptr) return editedStyle()->style;
    if (id >= kUserStyleBase && id - kUserStyleBase < (int) userStyles().size() && userStyles()[(size_t) (id - kUserStyleBase)] != nullptr)
        return userStyles()[(size_t) (id - kUserStyleBase)]->style;
    if (isUserStyle (id)) return styles()[0];
    return styles()[(size_t) std::clamp (id, 0, (int) styles().size() - 1)];
}
// the built-in style a style number stands on (for tempo, family...)
inline int baseStyleOf (int id)
{
    if (id == kEditStyle && editedStyle() != nullptr) return editedStyle()->base;
    if (id >= kUserStyleBase && id - kUserStyleBase < (int) userStyles().size() && userStyles()[(size_t) (id - kUserStyleBase)] != nullptr)
        return userStyles()[(size_t) (id - kUserStyleBase)]->base;
    if (isUserStyle (id)) return 0;
    return std::clamp (id, 0, (int) styles().size() - 1);
}

// the editable lines of any style: one per drum, each as long as the style's longest line (whole bars)
inline std::vector<std::pair<int, std::string>> linesOf (int id)
{
    const Style& st = styleOf (id);
    size_t len = (size_t) st.steps;
    for (const auto& ln : st.lines) len = std::max (len, std::strlen (ln.steps));
    len = (len + (size_t) st.steps - 1) / (size_t) st.steps * (size_t) st.steps;
    std::vector<std::pair<int, std::string>> out;
    for (const auto& ln : st.lines)
    {
        const std::string src (ln.steps);
        if (src.empty()) continue;
        std::string full (len, '.');
        for (size_t i = 0; i < len; ++i) full[i] = src.size() < (size_t) st.steps ? src[i % src.size()] : (i < src.size() ? src[i] : src[i % src.size()]);
        auto same = std::find_if (out.begin(), out.end(), [&] (const auto& o) { return o.first == ln.note; });
        if (same == out.end()) out.push_back ({ ln.note, full });
        else for (size_t i = 0; i < len; ++i) if (full[i] != '.') same->second[i] = full[i];   // two lines on one drum: merged
    }
    return out;
}

// saved as text (a user setting): one style per line, "name<TAB>base<TAB>note=steps note=steps ..."
inline std::string userStylesToText()
{
    std::string t;
    for (const auto& u : userStyles())
    {
        if (u == nullptr) { t += "\n"; continue; }
        std::string name = u->name;
        for (auto& c : name) if (c == '\t' || c == '\n' || c == '\r') c = ' ';
        t += name + "\t" + std::to_string (u->base) + "\t";
        for (const auto& [note, steps] : u->lines) t += std::to_string (note) + "=" + steps + " ";
        t += "\n";
    }
    return t;
}
inline void userStylesFromText (const std::string& t)
{
    userStyles().clear();
    size_t pos = 0;
    while (pos < t.size())
    {
        size_t end = t.find ('\n', pos);
        if (end == std::string::npos) end = t.size();
        const std::string line = t.substr (pos, end - pos);
        pos = end + 1;
        const size_t a = line.find ('\t'), b = a == std::string::npos ? a : line.find ('\t', a + 1);
        if (b == std::string::npos) { userStyles().push_back (nullptr); continue; }
        std::vector<std::pair<int, std::string>> lines;
        size_t p = b + 1;
        while (p < line.size())
        {
            size_t q = line.find (' ', p);
            if (q == std::string::npos) q = line.size();
            const std::string item = line.substr (p, q - p);
            const size_t eq = item.find ('=');
            if (eq != std::string::npos && eq > 0) lines.push_back ({ std::atoi (item.substr (0, eq).c_str()), item.substr (eq + 1) });
            p = q + 1;
        }
        userStyles().push_back (makeUserStyle (line.substr (0, a), std::atoi (line.substr (a + 1, b - a - 1).c_str()), lines));
    }
    while (! userStyles().empty() && userStyles().back() == nullptr) userStyles().pop_back();
}

// the cymbal choice in the settings (0 = the style's own)
inline const char* cymbalName (int c)
{
    static const char* n[] { "Style's own", "Closed hi-hat", "Open hi-hat", "Ride", "Ride bell", "Crash", "China" };
    return n[std::clamp (c, 0, 6)];
}
constexpr int kNumCymbals = 7;
inline int cymbalNote (int c, int styleCymbal)
{
    static const int n[] { 0, kHat, kOpenHat, kRide, kBell, kCrash, kChina };
    return c <= 0 || c >= kNumCymbals ? styleCymbal : n[c];
}

// a hit added (vel > 0) or taken out (vel 0) by hand on the groove's grid: quarters from the section's start
struct GridEdit { double beat; int note; float vel; };

// Polyrhythms: one drum plays a cross-rhythm against the style (the rest of the kit keeps the style's time).
//  tuplets:   n hits spread evenly over m beats, again every m beats (3 over 2, 5 over 4, ...): exact, off the grid
//  groupings: an accent every n sixteenths / eighths, running on across the bar lines until it comes round
//  polymeter: the drum's own line from the style, but its bar is n steps long, so it slides against the others
struct Polyrhythm { const char* name; int kind; int n; double m; };   // kind 0 tuplet, 1 grouping, 2 polymeter
enum PolyKind { kTuplet = 0, kGrouping = 1, kPolymeter = 2 };
inline const std::vector<Polyrhythm>& polyrhythms()
{
    // index 0 = none; append only (the index is saved in songs)
    static const std::vector<Polyrhythm> p {
        { "None", kTuplet, 0, 0.0 },
        { "3 over 2 (hemiola)", kTuplet, 3, 2.0 },
        { "3 over 4", kTuplet, 3, 4.0 },
        { "4 over 3", kTuplet, 4, 3.0 },
        { "5 over 4", kTuplet, 5, 4.0 },
        { "7 over 4", kTuplet, 7, 4.0 },
        { "2 over 3", kTuplet, 2, 3.0 },
        { "5 over 3", kTuplet, 5, 3.0 },
        { "Dotted eighths (3s in 16ths)", kGrouping, 3, 0.25 },
        { "5s in 16ths", kGrouping, 5, 0.25 },
        { "7s in 16ths", kGrouping, 7, 0.25 },
        { "Dotted quarters (3s in 8ths)", kGrouping, 3, 0.5 },
        { "5s in 8ths", kGrouping, 5, 0.5 },
        { "Polymeter: a bar of 3 beats", kPolymeter, 3, 1.0 },
        { "Polymeter: a bar of 5 beats", kPolymeter, 5, 1.0 },
        { "Polymeter: a bar of 7 eighths", kPolymeter, 7, 0.5 },
    };
    return p;
}
// which drum plays it
inline const char* polyVoiceName (int v)
{
    static const char* n[] { "Ride bell", "Cowbell", "Hi-hat", "Ride", "Kick", "Snare (cross-stick)", "Toms", "China" };
    return n[std::clamp (v, 0, 7)];
}
constexpr int kNumPolyVoices = 8;

struct Settings
{
    int style = 0;
    int bars = 4;
    int fillEvery = 4;      // 0 = no fills
    int fillLength = 1;     // 0 = one beat, 1 = two beats, 2 = whole bar, 3 = pickup (the last eighth), 4 = one hit
    float variation = 0.3f; // 0 = the plain pattern every bar
    float swing = -1.0f;    // < 0 = the style's own
    int cymbal = 0;
    bool crashStart = true;
    uint32_t seed = 1;
    int diceEvery = 1;      // bars that share one roll of the variation: 1 = every bar new, 0 = the whole groove the same
    int varyEvery = 0;      // 0 = off; N = every Nth bar adds a little extra variation on top
    int fillFeel = 0;       // 0 = auto (now and then triplets in straight styles), 1 = straight, 2 = triplets
    int part = 0;           // the song part the groove is for (Part): changes how any style is played
    int stops = 0;          // Stops: none, build-up, stop at the end, stop-time, band hits, pushes
    bool dynamics = true;   // parts play at their own level (verse softer, chorus full)
    bool buildUp = false;   // build up into the next section (set by generateSong before a chorus; not saved)
    bool follow = false;    // the kick follows the band (followPattern(): from a MIDI file or heard on the Trigger input)
    int feel = 0;           // 0 = the style's own, 1 = on the grid, 2 = laid back, 3 = pushed
    bool live = true;       // a live drummer: rushes fills a touch, pushes choruses, sits back in verses, breathes over a song
    float crescendo = 0.0f; // -1 .. 1: the section gets harder (+: starts softer, ends full) or softer (-: starts full)
    // the drummer's character (the Grooves page's map and shape); the defaults play the style as written (older songs)
    float loud = 0.0f;      // -1 soft .. 1 loud: levels; soft backbeats turn cross-stick, loud ones rimshots
    float ghosts = -1.0f;   // < 0 = the style's own; 0 .. 1 = snare ghost notes (and drags) in any style
    float cymbals = -1.0f;  // < 0 = the style's own; 0 .. 1 = cymbal touches (ride bell, half-open hats) and extra crashes
    float push = 0.0f;      // -1 laid back .. 1 pushed (0 = `feel`)
    float loose = 0.0f;     // -1 machine tight .. 1 loose: how far the hands wander in time and level
    float hats = 0.0f;      // -1 closed tight .. 1 open and washy
    // the kick this section follows (with `follow`): note starts in quarters, repeating every kickLen; empty = the
    // shared followPattern() (from a MIDI file or heard). Jam grooves keep the accents they heard here.
    std::vector<double> kickBeats;
    double kickLen = 0.0;
    std::vector<GridEdit> edits;   // hits added / taken out by hand, applied after everything else
    int poly = 0;                  // polyrhythms() index, 0 = none
    int polyVoice = 0;             // polyVoiceName(): the drum that plays it
};

inline const char* crescendoName (float c)
{
    return c > 0.75f ? "Getting harder (a lot)" : c > 0.0f ? "Getting harder" : c < -0.75f ? "Getting softer (a lot)" : c < 0.0f ? "Getting softer" : "Same level";
}

// the band's rhythm the kick follows: note starts in quarter notes, looping every `length` quarters. UI thread only.
struct FollowPattern { std::vector<double> beats; double length = 0.0; };
inline FollowPattern& followPattern() { static FollowPattern f; return f; }
// note starts (quarter notes) -> a pattern: chords and flams merged, looping over whole bars of barLen
inline FollowPattern makeFollow (std::vector<double> starts, double barLen, double from = -1.0)
{
    FollowPattern f;
    if (starts.empty() || barLen <= 0.0) return f;
    std::sort (starts.begin(), starts.end());
    if (from < 0.0) from = std::floor (starts.front() / barLen + 1e-9) * barLen;
    for (double b : starts)
        if (b >= from - 1e-9 && (f.beats.empty() || b - from - f.beats.back() > 0.12)) f.beats.push_back (std::max (0.0, b - from));
    const int bars = std::clamp ((int) std::ceil ((f.beats.empty() ? 0.0 : f.beats.back() + 1e-6) / barLen), 1, 64);
    f.length = bars * barLen;
    return f;
}
inline const char* feelName (int f)
{
    static const char* n[] { "Feel: the style's own", "Feel: on the grid", "Feel: laid back", "Feel: pushed" };
    return n[std::clamp (f, 0, 3)];
}

// stops and hits: how the band (and the drums with it) breaks the groove
enum Stops { kNoStops, kBuildUp, kStopAtEnd, kStopTime, kBandHits, kPushes, kNumStops };
inline const char* stopsName (int s)
{
    static const char* n[kNumStops] { "No stops or hits", "Build-up at the end", "Stop at the end", "Stop-time", "Band hits (every 4th bar)",
                                      "Pushes (into every 4th bar)" };
    return n[std::clamp (s, 0, kNumStops - 1)];
}

// Parts: the same style played for a part of a song
enum Part { kGroove, kIntro, kVerse, kChorus, kBridge, kBreakdown, kOutro, kCountIn, kNumParts };
inline const char* partName (int p)
{
    static const char* n[kNumParts] { "Groove", "Intro", "Verse", "Chorus", "Bridge", "Breakdown", "Outro (ending)", "Count-in" };
    return n[std::clamp (p, 0, kNumParts - 1)];
}

struct Hit { double beat; int note; float vel; const char* say = nullptr; };   // say: its konnakol syllable (or none)

class Rng
{
public:
    explicit Rng (uint32_t s) : state (s * 2654435761u + 0x9e3779b9u) { if (state == 0) state = 1; next(); }
    uint32_t next() { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; }
    float uniform() { return (float) (next() & 0xffffff) / (float) 0x1000000; }
    bool chance (float p) { return uniform() < p; }
    int below (int n) { return n <= 0 ? 0 : (int) (next() % (uint32_t) n); }
private:
    uint32_t state;
};

inline float velocityOf (char c)
{
    switch (c)
    {
        case 'X': return 118.0f / 127.0f;
        case 'x': return 96.0f / 127.0f;
        case 'o': return 70.0f / 127.0f;
        case 'g': return 38.0f / 127.0f;
        default:  return 0.0f;
    }
}

// a fill kind 0..n-1, never the same twice in a row
// tests and demos: every fill of one kind (-1 = the dice decide); kinds 0.. straight, 100.. triplets
inline int& forcedFill() { static int f = -1; return f; }

inline int pickFill (Rng& r, int n, int& last)
{
    int k = r.below (n);
    if (forcedFill() >= 0 && forcedFill() % 100 < n) return last = forcedFill() % 100;
    if (n > 1 && k == last % 100) k = (k + 1 + r.below (n - 1)) % n;
    last = k;
    return k;
}

// A drummer has two hands and two feet: what a live drummer does to the notes
// - fast runs on one part of the kit (16th hats, fills, double kick) go hand to hand / foot to foot: every other stroke
//   is the weaker one, a touch softer and later
// - the faster the strokes, the lower the sticks: 32nds and quicker can't be hit as hard as single strokes
// - hits that "land together" never quite do: the hands land a few ms around the kick
inline void playWithLimbs (std::vector<Hit>& hits, double totalBeats, uint32_t seed)
{
    auto limbGroup = [] (int n)
    {
        if (n == kKick) return 0;                                                              // the feet (double kick)
        if (n == kSnare || n == kTomHi || n == kTomMid || n == kFloor || n == kFloorLow || n == kSide || n == kRim) return 1;
        if (n == kHat || n == kOpenHat || n == kHalfOpen || n == kRide || n == kBell || n == kCowbell) return 2;
        return -1;                                                                             // crashes, pedal...
    };
    Rng r (seed * 0x9e3779b9u + 77u);
    std::array<double, 3> last { -1e9, -1e9, -1e9 };
    std::array<int, 3> run {};
    std::vector<double> shift (hits.size(), 0.0);
    for (size_t i = 0; i < hits.size(); ++i)
    {
        auto& h = hits[i];
        const int g = limbGroup (h.note);
        if (g >= 0)
        {
            const double gap = h.beat - last[(size_t) g];
            if (gap > 1e-3)   // two notes at once on one part (snare + tom) are one stroke for this
            {
                run[(size_t) g] = gap <= 0.26 ? run[(size_t) g] + 1 : 0;
                last[(size_t) g] = h.beat;
            }
            if (run[(size_t) g] % 2 == 1)
            {
                h.vel *= g == 0 ? 0.9f : 0.92f;      // the weaker hand / foot
                shift[i] += 0.003;
            }
            const double speed = std::min (1.0, (g == 0 ? 0.8 : 0.78) + (g == 0 ? 0.8 : 0.9) * std::max (0.0, gap));
            h.vel *= (float) speed;
        }
        // the hands around the kick: crashes and hats land a little after it, sometimes before
        if (h.note != kKick && limbGroup (h.note) != 0)
            for (size_t j = (i > 4 ? i - 4 : 0); j < std::min (hits.size(), i + 5); ++j)
                if (j != i && hits[j].note == kKick && std::abs (hits[j].beat - h.beat) < 0.015)
                {
                    shift[i] += (h.note == kSnare ? 0.0 : 0.002) + 0.005 * (r.uniform() - 0.3);
                    break;
                }
    }
    for (size_t i = 0; i < hits.size(); ++i)
    {
        hits[i].beat = std::clamp (hits[i].beat + shift[i], 0.0, totalBeats - 1e-6);
        hits[i].vel = std::clamp (hits[i].vel, 1.0f / 127.0f, 1.0f);
    }
    std::stable_sort (hits.begin(), hits.end(), [] (const Hit& a, const Hit& b) { return a.beat < b.beat; });
}

// a groove's length in quarter notes
inline double lengthBeats (const Settings& s)
{
    return barQuarters (styleOf (s.style)) * std::clamp (s.bars, 1, 256);
}

// hand edits on the grid: a removal takes out that drum within half a step of the place (however the drummer
// shifted it), an addition puts a hit there unless that drum already plays it
inline void applyEdits (std::vector<Hit>& out, const std::vector<GridEdit>& edits, double stepBeats, double totalBeats)
{
    if (edits.empty()) return;
    const double near = 0.5 * stepBeats;
    for (const auto& e : edits)
    {
        if (e.beat < -1e-9 || e.beat >= totalBeats) continue;
        auto same = [&] (const Hit& h) { return h.note == e.note && std::abs (h.beat - e.beat) < near; };
        if (e.vel <= 0.0f)
            out.erase (std::remove_if (out.begin(), out.end(), same), out.end());
        else if (std::none_of (out.begin(), out.end(), same))
            out.push_back ({ e.beat, e.note, std::clamp (e.vel, 1.0f / 127.0f, 1.0f) });
    }
    std::stable_sort (out.begin(), out.end(), [] (const Hit& a, const Hit& b) { return a.beat < b.beat; });
}

// the cross-rhythm: the chosen drum's own hits make way, then it plays the polyrhythm (not over a fill, not in a
// count-in); the first stroke of each cycle is accented, so you hear where it comes round
inline void addPolyrhythm (std::vector<Hit>& out, const Settings& set, const Style& st, double totalBeats, double stepBeats)
{
    const auto& all = polyrhythms();
    if (set.poly <= 0 || set.poly >= (int) all.size() || set.part == kCountIn) return;
    const auto& pr = all[(size_t) set.poly];
    const int voice = std::clamp (set.polyVoice, 0, kNumPolyVoices - 1);
    static const int notes[] { kBell, kCowbell, kHat, kRide, kKick, kSide, kTomHi, kChina };
    const int note = notes[voice];
    const double barLen = barQuarters (st);
    const int bars = std::clamp (set.bars, 1, 256);
    // where fills play (the end of a fill bar): the cross-rhythm leaves them alone
    const double fillLen[] { 1.0, 2.0, barLen, 0.5, 0.25 };
    std::vector<std::pair<double, double>> fills;
    for (int bar = 0; bar < bars; ++bar)
    {
        bool fill = set.fillEvery > 0 && (bar + 1) % set.fillEvery == 0;
        if (set.part == kVerse || set.part == kIntro) fill = bar == bars - 1 && (set.fillEvery > 0 || set.part == kIntro);
        if (fill) fills.push_back ({ (bar + 1) * barLen - std::min (barLen, fillLen[std::clamp (set.fillLength, 0, 4)]), (bar + 1) * barLen });
    }
    auto inFill = [&fills] (double b) { for (const auto& f : fills) if (b >= f.first - 1e-9 && b < f.second) return true; return false; };
    // the drum's own part makes way (outside fills): a cross-stick replaces the backbeat snare too
    auto mine = [&] (const Hit& h)
    {
        if (inFill (h.beat)) return false;
        if (voice == 6) return h.note == kTomHi || h.note == kTomMid || h.note == kFloor;
        if (voice == 5) return h.note == kSide;
        if (voice == 2) return h.note == kHat || h.note == kOpenHat || h.note == kHalfOpen || h.note == kPedal;
        if (voice == 3 || voice == 0) return h.note == kRide || h.note == kBell;
        return h.note == note;
    };
    // the polymeter keeps the drum's own line, so read it before it goes
    std::vector<std::pair<double, float>> own;
    if (pr.kind == kPolymeter)
        for (const auto& h : out) if (mine (h) && h.beat < pr.n * pr.m - 1e-9) own.push_back ({ h.beat, h.vel });
    out.erase (std::remove_if (out.begin(), out.end(), mine), out.end());

    std::vector<Hit> add;
    static const int toms[] { kTomHi, kTomMid, kFloor };
    auto put = [&] (double b, float vel, int i)
    {
        if (b < -1e-9 || b >= totalBeats - 1e-9 || inFill (b)) return;
        add.push_back ({ b, voice == 6 ? toms[i % 3] : note, vel });
    };
    if (pr.kind == kTuplet)
    {
        // n even strokes over m beats, cycle after cycle from the section's start
        for (double c = 0.0; c < totalBeats - 1e-9; c += pr.m)
            for (int i = 0; i < pr.n; ++i)
                put (c + pr.m * i / pr.n, i == 0 ? 0.9f : 0.68f, i);
    }
    else if (pr.kind == kGrouping)
    {
        // an accent every n steps; the step between gets a soft stroke on hats / ride / bell (the grid shows through)
        const double step = pr.m;
        int i = 0;
        for (double b = 0.0; b < totalBeats - 1e-9; b += step, ++i)
        {
            const bool accent = i % pr.n == 0;
            const bool timeKeeper = voice == 0 || voice == 2 || voice == 3;
            if (accent) put (b, std::fmod (b, barLen) < 1e-9 ? 0.92f : 0.84f, i / pr.n);
            else if (timeKeeper) put (b, 0.42f, i);
        }
    }
    else
    {
        // the drum's first n steps of the style, looped every n steps (no line there: a stroke on each beat of it)
        const double len = pr.n * pr.m;
        if (own.empty())
            for (int i = 0; i < pr.n; ++i) own.push_back ({ i * pr.m, i == 0 ? 0.88f : 0.66f });
        int k = 0;
        for (double c = 0.0; c < totalBeats - 1e-9; c += len, ++k)
            for (size_t i = 0; i < own.size(); ++i)
                put (c + own[i].first, i == 0 ? std::max (own[i].second, 0.85f) : own[i].second, k);
    }
    (void) stepBeats;
    out.insert (out.end(), add.begin(), add.end());
    std::stable_sort (out.begin(), out.end(), [] (const Hit& a, const Hit& b) { return a.beat < b.beat; });
}

// The groove: hits sorted by time, all inside 0 .. lengthBeats
inline std::vector<Hit> generate (const Settings& set)
{
    const Style& st = styleOf (set.style);
    const int steps = st.steps;
    const double barLen = barQuarters (st);             // quarter notes in a bar
    const double stepBeats = barLen / steps;
    const std::vector<int> pulses = pulseSteps (st);    // where the beats fall, in steps
    const int spq = std::max (1, (int) std::lround (steps / barLen));   // steps per quarter note
    const bool straightSixteenths = spq == 4;
    auto onPulse = [&pulses] (int s) { return std::find (pulses.begin(), pulses.end(), s) != pulses.end(); };
    const int bars = std::clamp (set.bars, 1, 256);
    const float var = std::clamp (set.variation, 0.0f, 1.0f);
    const float swing = std::clamp (set.swing < 0.0f ? st.swing : set.swing, 0.0f, 1.0f);
    const int part = std::clamp (set.part, 0, kNumParts - 1);
    const bool halfTime = part == kBridge || part == kBreakdown;
    int cym = cymbalNote (set.cymbal, st.cymbal);
    bool looseHats = false;   // a chorus opening the verse's closed hats: open on the beats, half-open between
    if (set.cymbal == 0)   // the part's own cymbal when the settings leave it to the style
    {
        if (part == kVerse && (cym == kCrash || cym == kOpenHat)) cym = kHat;
        if (part == kChorus && cym == kHat) { cym = kOpenHat; looseHats = true; }
        if (part == kBridge && (cym == kHat || cym == kOpenHat)) cym = kRide;
    }
    const bool cymIsHat = cym == kHat;

    struct StepHit { int step; int note; float vel; double sub; float fillPos = -1.0f; const char* say = nullptr; };   // sub: fraction of a step (rolls); fillPos 0..1 inside a fill
    std::vector<Hit> out;
    // feel: the snare (and a little the cymbals) late = laid back, early = pushed
    const float feelBase = set.feel == 1 ? 0.0f : set.feel == 2 ? 0.035f : set.feel == 3 ? -0.02f : styleFeel (st);
    const float pushAmt = std::clamp (set.push, -1.0f, 1.0f);
    const float feelBeats = pushAmt > 0.0f ? feelBase + (-0.03f - feelBase) * pushAmt : feelBase + (0.045f - feelBase) * -pushAmt;
    auto feelOf = [feelBeats] (int note)
    {
        if (note == kSnare || note == kSide || note == kRim) return feelBeats;
        if (note == kHat || note == kOpenHat || note == kHalfOpen || note == kRide || note == kBell || note == kPedal || note == kCowbell)
            return feelBeats * (feelBeats > 0.0f ? 0.4f : 1.0f);
        return 0.0f;
    };
    const double totalBeats = bars * barLen;
    // dynamics: the verse sits back, intro and bridge a little, the chorus is full
    const float partGain = ! set.dynamics ? 1.0f : part == kVerse ? 0.84f : part == kIntro || part == kBridge ? 0.9f : 1.0f;
    const bool buildUp = set.stops == kBuildUp || set.buildUp;
    const int buildBars = bars >= 4 ? 2 : 1;
    const int eighth = std::max (1, spq / 2);
    auto chokeOf = [] (int crash) { return crash == kCrash2 ? kChoke2 : kChoke; };
    bool pushed = false;   // the last bar pushed this bar's downbeat onto its last "and"
    bool crashNext = set.crashStart;
    bool prevBarFill = false;   // the crash after a fill comes harder
    // the hi-hat pedal is never held exactly the same: its opening wanders slowly from bar to bar
    Rng pedalRng (set.seed * 2654435769u + 991u);
    float hatOpen = 0.3f;
    int crashAlt = 0;
    int lastFill = -1;   // a different fill each time

    for (int bar = 0; bar < bars; ++bar)
    {
        // the variation's dice: the same roll for every bar of a period, so the groove repeats
        const int roll = set.diceEvery <= 0 ? 0 : bar / set.diceEvery;
        Rng rng (set.seed * 7919u + (uint32_t) roll * 104729u + (uint32_t) set.style * 31u);
        Rng barRng (set.seed * 15485863u + (uint32_t) bar * 32452843u + (uint32_t) set.style * 97u);   // fills, extra variation
        std::vector<StepHit> h;
        auto has = [&h] (int step, int note) { for (auto& x : h) if (x.step == step && x.note == note && fcmp::isZero (x.sub)) return true; return false; };
        auto remove = [&h] (int step, int note) { h.erase (std::remove_if (h.begin(), h.end(), [&] (const StepHit& x) { return x.step == step && x.note == note; }), h.end()); };

        // 1. the pattern (lines longer than a bar cycle through their bars)
        for (const auto& ln : st.lines)
        {
            const int len = (int) std::strlen (ln.steps);
            if (len == 0) continue;
            const int lineBars = std::max (1, len / steps);
            const int b = bar % lineBars;
            for (int s = 0; s < steps; ++s)
            {
                // a style that counts in groups across the bars (5s over 4) keeps its short lines running across them too
                const int i = len < steps ? (st.sayGroup > 0 ? (bar * steps + s) % len : s % len) : b * steps + s;
                const float v = i < len ? velocityOf (ln.steps[i]) : 0.0f;
                if (v > 0.0f) h.push_back ({ s, ln.note == kCym ? cym : ln.note, v, 0.0 });
            }
        }
        // the kick follows the band: its note starts on this style's grid (the pattern loops)
        const FollowPattern own { set.kickBeats, set.kickLen };
        const FollowPattern& fp = set.kickBeats.empty() ? followPattern() : own;
        if (set.follow && ! fp.beats.empty() && fp.length > 0.0)
        {
            h.erase (std::remove_if (h.begin(), h.end(), [] (const StepHit& x) { return x.note == kKick; }), h.end());
            const double barStart = bar * barLen;
            for (double rep = std::floor ((barStart - stepBeats) / fp.length) * fp.length; rep < barStart + barLen; rep += fp.length)
                for (double b : fp.beats)
                {
                    const int s0 = (int) std::lround ((rep + b - barStart) / stepBeats);
                    if (s0 >= 0 && s0 < steps && ! has (s0, kKick))
                        h.push_back ({ s0, kKick, (onPulse (s0) ? 104.0f : 92.0f) / 127.0f, 0.0 });
                }
        }
        // the part: count-in = sticks on every beat and nothing else
        if (part == kCountIn)
        {
            for (size_t b = 0; b < pulses.size(); ++b)
                out.push_back ({ bar * barLen + pulses[b] * stepBeats, kSide, (b == 0 ? 110.0f : 90.0f) / 127.0f });
            crashNext = true;
            continue;
        }
        if (halfTime)
        {
            // half-time feel: the first half of the bar stretched over the whole bar (snare on 3)
            std::vector<StepHit> stretched;
            for (const auto& x : h)
                if (x.step * 2 < steps) stretched.push_back ({ x.step * 2, x.note, x.vel, x.sub });
            h = stretched;
            if (part == kBreakdown)
            {
                h.erase (std::remove_if (h.begin(), h.end(), [&] (const StepHit& x) { return x.note == cym; }), h.end());
                for (size_t b = 0; b < pulses.size(); ++b)
                    h.push_back ({ pulses[b], st.metal ? kChina : kCrash, (b == 0 ? 112.0f : 96.0f) / 127.0f, 0.0 });
            }
        }

        // 2. variation: the period's roll, and every varyEvery-th bar a little more on top (its own dice)
        auto vary = [&] (float amount, Rng& dice)
        {
            const int beat = spq;
            if (! st.fixedKick)
            {
                for (int s = 1; s < steps; ++s)
                    if (! has (s, kKick) && ! has (s, kSnare) && dice.chance (amount * 0.07f))
                        h.push_back ({ s, kKick, (onPulse (s) ? 90.0f : 76.0f) / 127.0f, 0.0 });
                for (int s = 1; s < steps; ++s)
                    if (has (s, kKick) && ! onPulse (s) && dice.chance (amount * 0.08f))
                        remove (s, kKick);
            }
            // ghost notes: as the style has them (more with more variation), or as many as the drummer's shape asks
            const bool ownGhosts = set.ghosts >= 0.0f;
            const float ghostChance = ownGhosts ? 0.3f * std::min (1.0f, set.ghosts) : amount * (st.ghosts ? 0.22f : 0.05f);
            if (ownGhosts ? set.ghosts > 0.01f : (st.ghosts || (amount > 0.6f && ! st.metal && ! st.comp)))
                for (int s = 1; s < steps; ++s)
                    if (! has (s, kSnare) && ! has (s - 1, kSnare) && dice.chance (ghostChance))
                        h.push_back ({ s, kSnare, (30.0f + 14.0f * dice.uniform()) / 127.0f, 0.0 });
            // drags: two soft grace notes just before a backbeat (a ruff), in styles with ghost notes or played
            // loosely; their own random stream, so the rest of the pattern stays as it was
            if ((ownGhosts ? set.ghosts > 0.3f : (st.ghosts || (amount > 0.5f && ! st.metal && ! st.comp))) && steps % 16 == 0)
            {
                Rng grace (set.seed * 2654435761u + (uint32_t) roll * 40503u + (uint32_t) set.style * 17u + 5u);
                std::vector<int> backbeats;
                for (const auto& x : h)
                    if (x.note == kSnare && x.vel > 0.7f && fcmp::isZero (x.sub) && onPulse (x.step) && x.step > 0) backbeats.push_back (x.step);
                for (int s : backbeats)
                    if (! has (s - 1, kSnare) && grace.chance (ownGhosts ? 0.18f * set.ghosts : amount * (st.ghosts ? 0.14f : 0.05f)))
                    {
                        const float v = (26.0f + 10.0f * grace.uniform()) / 127.0f;
                        h.push_back ({ s - 1, kSnare, v, 0.5 });
                        h.push_back ({ s - 1, kSnare, v * 1.1f, 0.75 });
                    }
            }
            if (cymIsHat && dice.chance (amount * 0.45f))
            {
                const int at = spq % 3 == 0 ? steps - spq / 3 : steps - std::max (1, spq / 2);   // the bar's last offbeat opens
                if (has (at, kHat)) { remove (at, kHat); h.push_back ({ at, kOpenHat, 90.0f / 127.0f, 0.0 }); }
            }
            if (st.rolls)
                for (int b = 0; b < (int) (steps / beat); ++b)
                    if (dice.chance (amount * 0.45f))
                    {
                        // a 32nd or triplet roll on one sixteenth of this beat
                        const int s = std::min (steps - 1, b * beat + dice.below (beat));
                        const int n = dice.chance (0.5f) ? 2 : 3;
                        remove (s, cym);
                        for (int k = 0; k < n; ++k)
                            h.push_back ({ s, cym, (60.0f + 30.0f * (float) k / (float) n) / 127.0f, (double) k / n });
                    }
            if (st.comp)
                for (int s = 0; s < steps; ++s)
                    if (s % 3 != 0 && dice.chance (amount * 0.12f))
                        h.push_back ({ s, dice.chance (0.75f) ? kSnare : kKick, (40.0f + 40.0f * dice.uniform()) / 127.0f, 0.0 });
            if (st.metal && cym != kChina && dice.chance (amount * 0.25f))
                for (auto& x : h) if (x.note == cym && (x.step == 0 || x.step == pulses[pulses.size() / 2])) x.note = kChina;   // a china on the halves
        };
        const float partVar = part == kVerse ? var * 0.6f : part == kChorus ? std::min (1.0f, var * 1.25f) : var;
        if (partVar > 0.0f) vary (partVar, rng);
        // cymbal touches (their own dice, so the rest of the groove stays as it was): a half-open hat on one offbeat,
        // ride bell on the beats
        const float touchAmt = set.cymbals >= 0.0f ? 1.2f * std::min (1.0f, set.cymbals) : partVar;
        if (touchAmt > 0.0f)
        {
            Rng touch (set.seed * 40503u + (uint32_t) roll * 2246822519u + (uint32_t) set.style * 13u);
            if (cym == kHat && touch.chance (touchAmt * 0.4f))
            {
                std::vector<int> offbeats;
                for (const auto& x : h) if (x.note == kHat && fcmp::isZero (x.sub) && ! onPulse (x.step) && x.step % eighth == 0) offbeats.push_back (x.step);
                if (! offbeats.empty())
                {
                    const int at = offbeats[(size_t) touch.below ((int) offbeats.size())];
                    remove (at, kHat);
                    h.push_back ({ at, kHalfOpen, 88.0f / 127.0f, 0.0 });
                }
            }
            if (cym == kRide && touch.chance (touchAmt * 0.5f))
                for (auto& x : h) if (x.note == kRide && fcmp::isZero (x.sub) && onPulse (x.step)) { x.note = kBell; x.vel = std::min (1.0f, x.vel + 0.08f); }
        }
        if (part == kChorus && ! st.fixedKick && ! has (steps / 2 + steps / 8, kKick) && ! has (steps / 2 + steps / 8, kSnare))
            h.push_back ({ steps / 2 + steps / 8, kKick, 88.0f / 127.0f, 0.0 });   // a push into the second half
        if (part == kIntro && bars > 1 && bar < bars / 2)
        {
            // the drums come in: cymbal on the beats and a kick on 1 (and 3), the snare joins halfway
            h.erase (std::remove_if (h.begin(), h.end(), [&] (const StepHit& x)
            {
                if (x.note == kSnare || x.note == kSide || x.note == kRim) return true;
                if (x.note == kKick) return ! (x.step == 0 || (bar > 0 && x.step == pulses[pulses.size() / 2])) || ! fcmp::isZero (x.sub);
                return ! onPulse (x.step) || ! fcmp::isZero (x.sub);
            }), h.end());
            if (! has (0, kKick)) h.push_back ({ 0, kKick, 100.0f / 127.0f, 0.0 });
        }
        if (set.varyEvery > 0 && (bar + 1) % set.varyEvery == 0)
            vary (std::max (0.35f, std::min (1.0f, var * 1.6f)), barRng);
        // 3. fill at the end of every fillEvery-th bar
        bool fill = set.fillEvery > 0 && (bar + 1) % set.fillEvery == 0;
        if (part == kVerse || part == kIntro) fill = bar == bars - 1 && (set.fillEvery > 0 || part == kIntro);   // into the next part
        if (part == kOutro) fill = bars > 1 && bar == bars - 2;   // then the last hit
        if (part == kOutro && bar == bars - 1)
        {
            // the ending: one big hit on 1, nothing after it
            h.clear();
            h.push_back ({ 0, kKick, 118.0f / 127.0f, 0.0 });
            h.push_back ({ 0, crashAlt % 2 == 0 ? kCrash : kCrash2, 120.0f / 127.0f, 0.0 });
            h.push_back ({ 0, st.metal ? kChina : kCrash2, 112.0f / 127.0f, 0.0 });
            if (! st.metal) h.push_back ({ 0, kFloor, 105.0f / 127.0f, 0.0 });
            for (const auto& x : h)
                out.push_back ({ bar * barLen, x.note, std::clamp (x.vel, 1.0f / 127.0f, 1.0f) });
            crashNext = false;
            continue;
        }
        // stops and band hits replace the bar (and its fill); worked out before the fill
        int stopKind = kNoStops;
        if (part != kCountIn)
        {
            if (set.stops == kStopAtEnd && bar == bars - 1) stopKind = kStopAtEnd;
            else if (set.stops == kStopTime && ! fill) stopKind = kStopTime;
            else if (set.stops == kBandHits && (bar + 1) % 4 == 0) stopKind = kBandHits;
        }
        if (stopKind == kStopAtEnd || stopKind == kBandHits) fill = false;
        const bool push = set.stops == kPushes && (bar + 1) % 4 == 0 && bar != bars - 1;
        if (fill && set.fillLength == 4)
        {
            // one-hit fill: the last beat goes quiet but for one big snare (with the kick), the crash answers on 1
            const int from = steps - spq;
            h.erase (std::remove_if (h.begin(), h.end(), [&] (const StepHit& x) { return x.step >= from; }), h.end());
            const int at = barRng.chance (0.5f) ? from : from + eighth;
            h.push_back ({ at, kSnare, 122.0f / 127.0f, 0.0 });
            h.push_back ({ at, kKick, 110.0f / 127.0f, 0.0 });
            if (cymIsHat) h.push_back ({ at, kOpenHat, 96.0f / 127.0f, 0.0 });
        }
        else if (fill)
        {
            const int beat = spq;
            // 1 beat, 2 beats, the whole bar, or a pickup: just the last eighth (the "and of 4")
            const int len = std::min (steps, set.fillLength <= 0 ? beat : set.fillLength == 1 ? 2 * beat : set.fillLength == 3 ? eighth : steps);
            const int from = steps - len;
            h.erase (std::remove_if (h.begin(), h.end(), [&] (const StepHit& x) { return x.step >= from && (x.note != kKick || ! st.metal); }), h.end());
            // straight or triplets: the style's grid, or (Auto) a triplet fill now and then over a straight beat
            const bool tripletGrid = spq % 3 == 0;
            const bool triplets = ! tripletGrid && (set.fillFeel == 2 || (set.fillFeel == 0 && barRng.chance (0.3f)));
            const int toms[] { kSnare, kTomHi, kTomMid, kFloor };
            // hits of a fill in beats from the bar start (converted to steps + fractions below)
            struct F { double t; int note; float vel; const char* say = nullptr; };
            std::vector<F> fh;
            bool rudimentFill = false;   // a paradiddle fill keeps its own sticking and accents (no extra colour)
            const double t0 = from * stepBeats, lenBeats = len * stepBeats;
            // paradiddles and friends: a sticking (R / L), accents on each group's first note, played on the snare
            // alone, with the accents moving round the toms, or the right hand on the toms and the left on the snare
            struct Rudiment { const char* sticking; int group; };
            auto playRudiment = [&] (const Rudiment& r, int n, double stepLen, int orch)
            {
                rudimentFill = true;
                const int stickLen = (int) std::strlen (r.sticking);
                for (int i = 0; i < n; ++i)
                {
                    const double t = t0 + i * stepLen;
                    const float ramp = (float) i / (float) std::max (1, n - 1);
                    const bool right = r.sticking[i % stickLen] == 'R', accent = i % r.group == 0;
                    const int tom = toms[1 + std::min (2, i * 3 / n)];   // high, mid, floor over the fill
                    const float acc = (92.0f + 30.0f * ramp) / 127.0f, tap = (40.0f + 22.0f * ramp) / 127.0f;
                    if (orch == 0)
                        fh.push_back ({ t, i == n - 1 ? kFloor : kSnare, accent ? acc : tap });
                    else if (orch == 1)
                    {
                        fh.push_back ({ t, accent ? tom : kSnare, accent ? acc : tap });
                        if (accent && ! st.metal) fh.push_back ({ t, kKick, 0.75f });
                    }
                    else if (orch == 2)
                        fh.push_back ({ t, right ? tom : kSnare, accent ? acc : right ? tap + 0.12f : tap });
                }
                if (orch == 3)
                {
                    // the diddles (RR, LL) stay together on one drum, each pair on a drum of its own (mostly going down
                    // the kit); the single strokes go back to the snare
                    int drumIdx = 0;
                    for (int i = 0; i < n; )
                    {
                        const bool pair = i + 1 < n && r.sticking[i % stickLen] == r.sticking[(i + 1) % stickLen];
                        const int count = pair ? 2 : 1;
                        if (pair) drumIdx = std::clamp (drumIdx + (barRng.chance (0.75f) ? 1 : -1), 0, 3);
                        const int drum = pair ? toms[drumIdx] : kSnare;
                        for (int k = 0; k < count; ++k, ++i)
                        {
                            const float ramp = (float) i / (float) std::max (1, n - 1);
                            const bool accent = i % r.group == 0;
                            fh.push_back ({ t0 + i * stepLen, drum, (accent ? 96.0f + 26.0f * ramp : (k == 0 ? 62.0f : 54.0f) + 20.0f * ramp) / 127.0f });
                        }
                    }
                }
            };
            // doubles: a quick second stroke on the same drum, on the same spot of every beat, so it sounds meant
            auto addDoubles = [&] (double unit)
            {
                const int per = (int) std::lround (1.0 / unit);
                if (fh.empty() || per < 2 || per > 4 || ! barRng.chance (0.45f)) return;
                const int spot = barRng.below (per);
                std::vector<F> add;
                for (const auto& x : fh)
                {
                    if (x.note != kSnare && x.note != kTomHi && x.note != kTomMid && x.note != kFloor) continue;
                    const long idx = std::lround ((x.t - t0) / unit);
                    if (idx % per == spot && barRng.chance (0.8f)) add.push_back ({ x.t + unit * 0.5, x.note, x.vel * 0.72f });
                }
                fh.insert (fh.end(), add.begin(), add.end());
            };
            // konnakol fills: phrases spoken and played (each syllable on its own drum, every group starting with
            // an accent and the kick): a tihai (one phrase three times with equal gaps, the last stroke on the next 1,
            // where the band lands) or odd groupings (5s, 7s, 3s) running across the beat
            auto syllableDrum = [] (const char* say)
            {
                const std::string sy (say);
                if (sy == "Ta") return (int) kSnare;
                if (sy == "Ka" || sy == "Ki") return (int) kTomHi;
                if (sy == "Di" || sy == "Gi" || sy == "Jo") return (int) kTomMid;
                if (sy == "Thom") return (int) kKick;
                return (int) kFloor;   // Mi, Na, Nu
            };
            auto konnakolPhrase = [&] (int size, int count, double at, double unit, float accent)
            {
                for (int i = 0; i < count; ++i)
                {
                    const char* say = konnakolWord (size, i);
                    if (st.konnakolVoice == 1)
                    {
                        // on the snare: the phrase's first stroke an accent (a rimshot when it is the loudest), the
                        // rest ghosts shaded by syllable (Ka/Ki lightest), Thom on the kick
                        const std::string sy (say);
                        if (sy == "Thom") { fh.push_back ({ at + i * unit, kKick, 0.9f, say }); continue; }
                        const float v = i == 0 ? accent : sy == "Ka" || sy == "Ki" ? 0.26f : sy == "Ta" ? 0.5f : 0.36f;
                        fh.push_back ({ at + i * unit, i == 0 && accent > 0.85f ? (int) kRim : (int) kSnare, v, say });
                        if (i == 0) fh.push_back ({ at, kKick, 0.75f });
                        continue;
                    }
                    const float v = i == 0 ? accent : (64.0f + 30.0f * (float) i / (float) size) / 127.0f;
                    fh.push_back ({ at + i * unit, syllableDrum (say), v, say });
                    if (i == 0 && ! st.metal) fh.push_back ({ at, kKick, 0.8f });
                }
            };
            auto playKonnakol = [&] (int n, double unit)
            {
                // a tihai: 3 P + 2 G = n + 1 (the third phrase's last stroke is the band's hit on the next 1)
                int bestP = 0, bestG = 0;
                for (int p : { 5, 7, 3, 4, 9 })
                {
                    const int rest = n + 1 - 3 * p;
                    if (rest >= 0 && rest % 2 == 0 && rest / 2 <= 4) { bestP = p; bestG = rest / 2; break; }
                }
                if (bestP > 0 && barRng.chance (0.65f))
                {
                    for (int k = 0; k < 3; ++k)
                        konnakolPhrase (bestP, k == 2 ? bestP - 1 : bestP, t0 + k * (bestP + bestG) * unit, unit, (96.0f + 14.0f * (float) k) / 127.0f);
                    return;
                }
                // odd groupings across the beat: 5s and 7s, filled up with 3s and 4s
                int at = 0;
                while (at < n)
                {
                    const int left = n - at;
                    int g = left;
                    if (left > 4)
                    {
                        const int options[] { 5, 7, 3 };
                        g = 0;
                        for (int tries = 0; tries < 6 && g == 0; ++tries)
                        {
                            const int c = options[barRng.below (3)];
                            if (c <= left && (left - c == 0 || left - c >= 3)) g = c;
                        }
                        if (g == 0) g = left >= 7 ? 4 : left;
                    }
                    konnakolPhrase (std::min (g, 9), g, t0 + at * unit, unit, (92.0f + 30.0f * (float) at / (float) n) / 127.0f);
                    at += g;
                }
            };
            if (st.konnakol)
            {
                const int stride = steps >= 32 ? 2 : 1;
                playKonnakol (len / stride, stride * stepBeats);
            }
            else if (! triplets)
            {
                const int kind = pickFill (barRng, st.metal ? 5 : 10, lastFill);
                const int stride = steps >= 32 ? 2 : 1;   // double-time styles fill in 16ths, not 32nds
                const int n = len / stride, fbeat = std::max (1, beat / stride);
                if (kind >= 8)
                {
                    // a paradiddle family fill in sixteenths (the paradiddle-diddle's 6 runs across the beat)
                    static const Rudiment straight[] { { "RLRRLRLL", 4 }, { "RLLRLRRL", 4 }, { "RRLRLLRL", 4 },
                                                       { "RLRLRLRRLRLRLRLL", 8 }, { "RLRRLL", 6 }, { "RLRLRRLRLRLL", 6 } };
                    playRudiment (straight[barRng.below (6)], n, stride * stepBeats, barRng.below (4));
                }
                for (int i = 0; i < (kind >= 8 ? 0 : n); ++i)
                {
                    const double t = (from + i * stride) * stepBeats;
                    const float ramp = (float) i / (float) std::max (1, n - 1);
                    const float v = (78.0f + 40.0f * ramp) / 127.0f;
                    const bool onBeat = i % fbeat == 0;
                    switch (kind)
                    {
                        case 0:   // down the toms
                            fh.push_back ({ t, toms[std::min (3, i * 4 / n)], v });
                            break;
                        case 1:   // snare roll, a tom at the end
                            fh.push_back ({ t, i >= n - 2 ? kFloor : kSnare, (52.0f + 66.0f * ramp) / 127.0f });
                            break;
                        case 2:   // eighths, toms high to low (triplets in triplet styles)
                            if (tripletGrid || i % 2 == 0) fh.push_back ({ t, toms[1 + std::min (2, i * 3 / n)], v });
                            break;
                        case 3:   // accents: kick + crash / snare hits on dotted eighths (snare in between)
                            if (i % 3 == 0) { fh.push_back ({ t, kKick, v }); fh.push_back ({ t, i == 0 ? kSnare : kCrash, v }); }
                            else if (i % 3 == 2 && ! st.metal) fh.push_back ({ t, kSnare, 0.45f });
                            break;
                        case 4:   // doubles: snare snare tom tom...
                            fh.push_back ({ t, (i / 2) % 2 == 0 ? kSnare : toms[1 + (i / 4) % 3], v });
                            break;
                        case 5:   // 3 + 3 + 2 groups: an accent on a new drum at each group, soft snare in between
                        {
                            const int g = i % 8, grp = g < 3 ? 0 : g < 6 ? 1 : 2, first = g == 0 || g == 3 || g == 6;
                            const int drum = toms[1 + (grp + i / 8) % 3];
                            fh.push_back ({ t, first ? drum : kSnare, first ? v : 0.42f });
                            if (first) fh.push_back ({ t, kKick, 0.75f });
                            break;
                        }
                        case 6:   // build-up: eighths, then sixteenths, getting louder, toms at the very end
                            if (i >= n / 2 || i % 2 == 0)
                                fh.push_back ({ t, i >= n - 2 ? (i == n - 1 ? kFloor : kTomMid) : kSnare, (48.0f + 74.0f * ramp) / 127.0f });
                            break;
                        default:  // linear: hand, hand, foot around the toms
                            fh.push_back ({ t, i % 3 == 2 ? kKick : toms[(i / 3 + (i % 3)) % 4], i % 3 == 2 ? 0.7f : v });
                            break;
                    }
                    if (! st.metal && kind != 3 && kind != 5 && kind < 7 && onBeat && barRng.chance (0.6f)) fh.push_back ({ t, kKick, 0.7f });
                }
                if (! st.metal) addDoubles (stride * stepBeats);
            }
            else
            {
                // triplets over the straight beat
                const int kind = pickFill (barRng, 6, lastFill) + 100;
                const bool sextuplets = kind == 101 || (kind == 102 && lenBeats <= 1.01);
                const int perBeat = sextuplets ? 6 : 3;
                const int n = (int) std::lround (lenBeats * perBeat);
                const double step = 1.0 / perBeat;
                if (kind >= 104)
                {
                    // rudiments in triplets: the double paradiddle and paradiddle-diddle fit six to a beat; the single
                    // paradiddle in triplets turns the accent around the beat
                    static const Rudiment trip[] { { "RLRLRRLRLRLL", 6 }, { "RLRRLL", 6 }, { "RLRRLRLL", 4 }, { "RLLRLRRL", 4 } };
                    const int rn = (int) std::lround (lenBeats * 6), rk = barRng.below (4);
                    playRudiment (trip[rk], kind == 104 ? rn : n, kind == 104 ? 1.0 / 6.0 : step, barRng.below (4));
                }
                for (int i = 0; i < (kind >= 104 ? 0 : n); ++i)
                {
                    const double t = t0 + i * step;
                    const float ramp = (float) i / (float) std::max (1, n - 1);
                    const float v = (76.0f + 42.0f * ramp) / 127.0f;
                    const bool onBeat = i % perBeat == 0;
                    switch (kind)
                    {
                        case 100:   // 8th-note triplets, three on each drum, down the kit
                            fh.push_back ({ t, toms[std::min (3, (i / 3) * 4 / std::max (1, n / 3))], onBeat ? v : v * 0.85f });
                            break;
                        case 101:   // sextuplets (16th triplets): snare, then around the toms, accent on each beat
                            fh.push_back ({ t, toms[std::min (3, i * 4 / n)], onBeat ? std::min (1.0f, v + 0.1f) : v * 0.8f });
                            break;
                        case 102:   // hand, hand, foot: snare / tom / kick triplets
                            fh.push_back ({ t, i % 3 == 2 ? kKick : (i % 3 == 0 ? kSnare : toms[1 + (i / 3) % 3]), i % 3 == 2 ? 0.72f : v });
                            break;
                        default:    // quarter-note triplets: big hits with the kick, soft snare triplets between
                            if (i % 2 == 0) { fh.push_back ({ t, i >= n - 2 ? kFloor : toms[1 + (i / 2) % 2], v }); fh.push_back ({ t, kKick, 0.8f }); }
                            else fh.push_back ({ t, kSnare, 0.38f });
                            break;
                    }
                    if (kind == 100 && onBeat && ! st.metal && barRng.chance (0.7f)) fh.push_back ({ t, kKick, 0.72f });
                }
                if (! st.metal) addDoubles (kind == 104 ? 1.0 / 6.0 : step);
            }
            {
                // colour on the fill, from its own random stream (the fill's notes and timing stay as they were):
                // a snare run sometimes becomes a press roll (each stroke buzzes: two softer bounces after it), and some
                // accents on the toms are played as rimshots on the tom (the stick across head and rim: a crack)
                Rng colour (set.seed * 1103515245u + (uint32_t) bar * 2654435761u + (uint32_t) set.style * 97u + 3u);
                std::sort (fh.begin(), fh.end(), [] (const F& a, const F& b) { return a.t < b.t; });
                int run = 0, longest = 0;
                double gap = 1.0;
                for (size_t i = 1; i < fh.size(); ++i)
                    if (fh[i].note == kSnare && fh[i - 1].note == kSnare && fh[i].t - fh[i - 1].t <= 0.26)
                    {
                        longest = std::max (longest, ++run);
                        gap = std::min (gap, fh[i].t - fh[i - 1].t);
                    }
                    else run = 0;
                if (! rudimentFill && longest >= 3 && colour.chance (st.metal ? 0.15f : 0.4f))
                {
                    std::vector<F> buzz;
                    for (const auto& x : fh)
                        if (x.note == kSnare && x.vel < 0.9f)
                        {
                            buzz.push_back ({ x.t + gap / 3.0, kSnare, x.vel * 0.5f });
                            buzz.push_back ({ x.t + gap * 2.0 / 3.0, kSnare, x.vel * 0.34f });
                        }
                    fh.insert (fh.end(), buzz.begin(), buzz.end());
                }
                for (auto& x : fh)
                    if (! rudimentFill && x.vel >= 0.85f && (x.note == kTomHi || x.note == kTomMid || x.note == kFloor) && colour.chance (0.3f))
                        x.note = x.note == kTomHi ? kTomHiRim : x.note == kTomMid ? kTomMidRim : kFloorRim;
            }
            for (const auto& x : fh)
            {
                const double sp = x.t / stepBeats + 1e-9;
                const int s0 = std::min (steps - 1, (int) sp);
                h.push_back ({ s0, x.note, x.vel, std::max (0.0, sp - s0 - 1e-9) < 1e-6 ? 0.0 : sp - s0,
                               (float) std::clamp ((x.t - t0) / std::max (1e-6, lenBeats), 0.0, 1.0), x.say });
            }
            if (st.metal)   // a double kick under the fill (16ths: every other step in double-time styles)
                for (int s0 = from; s0 < steps; s0 += steps >= 32 ? 2 : 1)
                    if (! has (s0, kKick)) h.push_back ({ s0, kKick, 0.7f, 0.0 });
        }
        // stops, band hits, pushes, build-ups
        const int crashSide = crashAlt % 2 == 0 ? kCrash : kCrash2;
        if (stopKind == kStopAtEnd)
        {
            // the band stops: one hit on 1, the crash grabbed, silence, then a pickup on the last "and" into what comes next
            h.clear();
            h.push_back ({ 0, kKick, 1.0f, 0.0 });
            h.push_back ({ 0, kSnare, 0.95f, 0.0 });
            h.push_back ({ 0, crashSide, 1.0f, 0.0 });
            h.push_back ({ eighth, chokeOf (crashSide), 0.7f, 0.0 });
            h.push_back ({ steps - eighth, kSnare, 0.8f, 0.0 });
            if (eighth > 1) h.push_back ({ steps - eighth / 2, kSnare, 0.9f, 0.0 });
            ++crashAlt;
        }
        else if (stopKind == kStopTime)
        {
            // stop-time: the band hits on 1 and lets it ring short; the hi-hat foot keeps the time
            h.erase (std::remove_if (h.begin(), h.end(), [] (const StepHit& x) { return x.step != 0 || ! fcmp::isZero (x.sub); }), h.end());
            for (int n : { kHat, kOpenHat, kRide, kBell, kHalfOpen }) remove (0, n);
            if (! has (0, kKick)) h.push_back ({ 0, kKick, 1.0f, 0.0 });
            if (! has (0, kCrash) && ! has (0, kCrash2) && ! has (0, kChina)) h.push_back ({ 0, crashSide, 0.95f, 0.0 });
            h.push_back ({ eighth, chokeOf (crashSide), 0.6f, 0.0 });
            for (size_t b = 1; b < pulses.size(); ++b) h.push_back ({ pulses[b], kPedal, 0.55f, 0.0 });
            ++crashAlt;
        }
        else if (stopKind == kBandHits)
        {
            // band hits: three accents with the whole band (1, the "and" of the 2nd beat, the last beat), silence between
            h.clear();
            const int hits[] { 0, std::min (steps - 1, (pulses.size() > 1 ? pulses[1] : spq) + eighth), pulses.back() };
            for (int k = 0; k < 3; ++k)
            {
                const int c = (crashAlt + k) % 2 == 0 ? kCrash : kCrash2;
                h.push_back ({ hits[k], kKick, 1.0f, 0.0 });
                h.push_back ({ hits[k], kSnare, 0.95f, 0.0 });
                h.push_back ({ hits[k], c, k == 2 ? 1.0f : 0.92f, 0.0 });
                if (k == 1) h.push_back ({ std::min (steps - 1, hits[k] + eighth), chokeOf (c), 0.6f, 0.0 });
            }
            ++crashAlt;
        }
        const bool wasPushed = pushed;
        if (wasPushed)
        {
            // last bar pushed this downbeat early: nothing on 1 but the snare / toms
            for (int n : { kKick, kHat, kOpenHat, kRide, kBell, kCrash, kCrash2, kChina, kHalfOpen }) remove (0, n);
            crashNext = false;
        }
        pushed = false;
        if (push && stopKind == kNoStops)
        {
            // a push: the next bar's crash comes on this bar's last "and"
            const int at = steps - eighth;
            h.erase (std::remove_if (h.begin(), h.end(), [&] (const StepHit& x) { return x.step >= at && x.note != kSnare && x.note != kTomHi && x.note != kTomMid && x.note != kFloor; }), h.end());
            h.push_back ({ at, kKick, 1.0f, 0.0 });
            h.push_back ({ at, crashSide, 1.0f, 0.0 });
            ++crashAlt;
            pushed = true;
        }
        if (buildUp && stopKind == kNoStops && part != kOutro && bar >= bars - buildBars)
        {
            // build-up: louder and louder, a snare build in the last bar (eighths, then sixteenths) and a cymbal swell
            for (auto& x : h)
            {
                const double progress = ((bar - (bars - buildBars)) + (x.step + x.sub) / steps) / buildBars;
                x.vel *= (float) (0.62 + 0.38 * progress);
            }
            if (bar == bars - 1)
            {
                const int limit = fill ? steps - std::min (steps, set.fillLength <= 0 ? spq : set.fillLength == 1 ? 2 * spq : set.fillLength == 3 ? eighth : steps)
                                       : steps;
                const int fine = spq % 3 == 0 ? std::max (1, spq / 3) : std::max (1, spq / 4);
                for (int s0 = 0; s0 < limit; ++s0)
                    if ((s0 < steps / 2 ? s0 % eighth == 0 : s0 % fine == 0) && ! has (s0, kSnare))
                        h.push_back ({ s0, kSnare, (40.0f + 76.0f * (float) s0 / (float) steps) / 127.0f, 0.0 });
                // the swell: soft crash strokes getting louder over the second half (a mallet roll)
                for (int n : { kHat, kOpenHat, kRide, kBell, kHalfOpen })
                    h.erase (std::remove_if (h.begin(), h.end(), [&] (const StepHit& x) { return x.note == n && x.step >= steps / 2; }), h.end());
                for (int s0 = steps / 2; s0 < steps; ++s0)
                    for (double sub : { 0.0, 0.5 })
                        h.push_back ({ s0, kCrash, (14.0f + 80.0f * (float) ((s0 + sub - steps / 2) / (steps / 2))) / 127.0f, sub });
            }
        }

        hatOpen = std::clamp (hatOpen + (pedalRng.uniform() - 0.5f) * 0.35f, 0.0f, 1.0f);
        // the hats setting moves where the foot sits: closed keeps it shut, open lets the hats wash
        const float hatsAmt = std::clamp (set.hats, -1.0f, 1.0f);
        const float footOpen = std::clamp (hatOpen + 0.55f * hatsAmt, 0.0f, 1.0f);
        if ((set.live || hatsAmt > 0.0f) && cym == kHat && footOpen > 0.6f)
        {
            // a looser foot this bar: some offbeat hats sizzle half-open
            for (auto& x : h)
                if (x.note == kHat && fcmp::isZero (x.sub) && ! onPulse (x.step)
                    && pedalRng.chance ((footOpen - 0.6f) * 1.5f * (set.cymbals >= 0.0f ? std::min (1.0f, 1.5f * set.cymbals) : 1.0f)))
                { x.note = kHalfOpen; x.vel *= 0.8f; }
        }
        if (hatsAmt > 0.4f && cym == kHat && ! fill && pedalRng.chance (hatsAmt))
        {
            // washy: the bar's last offbeat opens up
            const int at = steps - std::max (1, spq / 2);
            if (has (at, kHat) || has (at, kHalfOpen)) { remove (at, kHat); remove (at, kHalfOpen); h.push_back ({ at, kOpenHat, 92.0f / 127.0f, 0.0 }); }
        }
        if (hatsAmt < -0.3f && (cym == kHat || cym == kOpenHat))
            for (auto& x : h)   // closed: the foot stays down (fills keep their crashes)
                if ((x.note == kHalfOpen || x.note == kOpenHat) && x.fillPos < 0.0f && x.step != 0 && pedalRng.chance (-hatsAmt))
                    x.note = kHat;
        // the hi-hat: loose chorus hats are half-open between the beats; an open hat with nothing after it is closed by
        // the foot on the next beat (the "chick" a drummer plays without thinking)
        if (looseHats)
            for (auto& x : h)
                if (x.note == kOpenHat && fcmp::isZero (x.sub) && ! onPulse (x.step)) { x.note = kHalfOpen; x.vel *= 0.92f; }
        if (cym == kHat || cym == kOpenHat)
        {
            std::vector<StepHit> pedals;
            for (const auto& x : h)
            {
                if (x.note != kOpenHat || ! fcmp::isZero (x.sub)) continue;
                int next = -1;
                for (int pl : pulses) if (pl > x.step) { next = pl; break; }
                if (next < 0) continue;
                bool taken = false;
                for (const auto& y : h)
                    taken = taken || (y.step > x.step && y.step <= next && (y.note == kHat || y.note == kOpenHat || y.note == kHalfOpen || y.note == kPedal));
                if (! taken) pedals.push_back ({ next, kPedal, 0.5f, 0.0 });
            }
            h.insert (h.end(), pedals.begin(), pedals.end());
        }

        // 4. a crash on the first beat (song start, after a fill; every two bars in a chorus; now and then when the
        // drummer's shape asks for a lot of cymbals)
        if (part == kChorus && bar % 2 == 0 && ! wasPushed) crashNext = true;
        if (set.cymbals > 0.7f && bar > 0 && ! wasPushed)
        {
            Rng crashRng (set.seed * 69069u + (uint32_t) bar * 1664525u + (uint32_t) set.style * 3u);
            if (crashRng.chance ((set.cymbals - 0.7f) * 2.0f)) crashNext = true;
        }
        if (crashNext && stopKind == kNoStops)
        {
            for (int n : { kHat, kOpenHat, kRide, kBell }) remove (0, n);
            if (! has (0, kCrash) && ! has (0, kCrash2) && ! has (0, kChina))
                h.push_back ({ 0, crashAlt++ % 2 == 0 ? kCrash : kCrash2, (prevBarFill ? 124.0f : 108.0f) / 127.0f, 0.0 });
            if (! has (0, kKick)) h.push_back ({ 0, kKick, 100.0f / 127.0f, 0.0 });
        }
        crashNext = fill && ! pushed;
        prevBarFill = fill;

        // 5. to beats, with swing on the off sixteenths
        // the hands that keep time never play two strokes alike: louder on the beats, a little loose in time and level,
        // drifting over the bars. A live drummer also rushes fills a touch, pushes the chorus, sits back in the verse
        // and breathes in intensity over a song (its own dice, so the groove itself stays as rolled)
        Rng human (set.seed * 2246822519u + (uint32_t) bar * 3266489917u + (uint32_t) set.style * 7u);
        // loose: -1 = machine tight (no wobble at all), 0 = as before, 1 = 2.5x the wobble, and the kick and snare too
        const float looseAmt = std::clamp (set.loose, -1.0f, 1.0f);
        const float wobble = looseAmt < 0.0f ? 1.0f + looseAmt : 1.0f + 1.5f * looseAmt;
        const float loudAmt = std::clamp (set.loud, -1.0f, 1.0f);
        const float loudGain = 1.0f + 0.3f * loudAmt;
        const float drift = 1.0f + 0.04f * wobble * std::sin ((float) bar * 0.9f + (float) (set.seed % 7u));
        const float breathe = set.live ? 1.0f + 0.035f * std::sin ((float) bar * 6.2831853f / 8.0f + (float) (set.seed % 5u)) : 1.0f;
        // what is said on a step: a konnakol fill's own syllable where it plays, else the count of the beat
        auto sayAt = [&] (int step) -> const char*
        {
            for (const auto& y : h) if (y.step == step && fcmp::isZero (y.sub) && y.say != nullptr) return y.say;
            if (st.sayGroup > 0) return konnakolWord (st.sayGroup, (bar * steps + step) % st.sayGroup);
            return konnakolAt (pulses, steps, step);
        };
        for (const auto& x : h)
        {
            double t = (x.step + x.sub) * stepBeats;
            if (straightSixteenths && x.step % 2 == 1 && fcmp::isZero (x.sub)) t += swing * stepBeats / 3.0;
            float accent = part == kChorus && set.dynamics && (x.note == kKick || x.note == kSnare) ? 1.05f : 1.0f;
            bool rim = false;
            const bool timeKeeping = x.note == kHat || x.note == kOpenHat || x.note == kHalfOpen || x.note == kRide || x.note == kBell
                                  || x.note == kPedal || x.note == kCowbell;
            if (timeKeeping && x.fillPos < 0.0f)
            {
                accent *= (onPulse (x.step) && fcmp::isZero (x.sub) ? 1.04f : 0.92f) * (1.0f + 0.07f * wobble * (human.uniform() * 2.0f - 1.0f)) * drift;
                t += 0.005 * wobble * (human.uniform() * 2.0 - 1.0);
            }
            else if (looseAmt > 0.0f && x.fillPos < 0.0f)
            {
                accent *= 1.0f + 0.06f * looseAmt * (human.uniform() * 2.0f - 1.0f);
                t += 0.006 * looseAmt * (human.uniform() * 2.0 - 1.0);
            }
            // the backbeat by how hard they play: soft = cross-stick, loud = rimshots (their own dice)
            bool side = false;
            if (x.note == kSnare && x.vel >= 0.8f && x.fillPos < 0.0f && onPulse (x.step) && fcmp::isZero (x.sub) && ! fcmp::isZero (loudAmt))
            {
                Rng stroke (set.seed * 1103515245u + (uint32_t) bar * 12345u + (uint32_t) x.step * 2654435761u);
                if (loudAmt > 0.4f && stroke.chance ((loudAmt - 0.4f) * 1.2f)) rim = true;
                if (loudAmt < -0.4f && stroke.chance ((-loudAmt - 0.4f) * 1.5f)) side = true;
            }
            if (set.live)
            {
                accent *= breathe;
                const bool hands = x.note == kSnare || timeKeeping;
                if (hands && part == kChorus) { t -= 0.008; accent *= 1.03f; }
                // a big backbeat in a chorus is often a rimshot (stick on the head and the rim at once)
                if (part == kChorus && x.note == kSnare && x.vel >= 0.85f && x.fillPos < 0.0f && onPulse (x.step) && human.chance (0.45f))
                    rim = true;
                if (hands && part == kVerse) t += 0.006;
                if (x.fillPos >= 0.0f) t -= 0.014 * x.fillPos;   // rushing into the next bar
            }
            t = std::clamp (bar * barLen + t + feelOf (x.note), 0.0, totalBeats - 1e-6) - bar * barLen;
            if (! fcmp::isZero (set.crescendo))
            {
                // over the whole section: up to 60 % softer at the quiet end
                const float progress = (float) ((bar * barLen + t) / totalBeats), c = std::clamp (set.crescendo, -1.0f, 1.0f);
                accent *= c > 0.0f ? 1.0f - 0.6f * c * (1.0f - progress) : 1.0f + 0.6f * c * progress;
            }
            out.push_back ({ bar * barLen + t, side ? kSide : rim ? kRim : x.note, std::clamp (x.vel * partGain * accent * loudGain, 1.0f / 127.0f, 1.0f),
                             x.say != nullptr ? x.say : fcmp::isZero (x.sub) ? sayAt (x.step) : nullptr });
        }
    }
    std::stable_sort (out.begin(), out.end(), [] (const Hit& a, const Hit& b) { return a.beat < b.beat; });
    if (set.live) playWithLimbs (out, totalBeats, set.seed);
    addPolyrhythm (out, set, st, totalBeats, stepBeats);
    applyEdits (out, set.edits, stepBeats, totalBeats);
    return out;
}

// A song: sections (each its own style, length, fills...) one after the other
inline std::vector<Hit> generateSong (const std::vector<Settings>& sections)
{
    std::vector<Hit> out;
    double at = 0.0;
    for (size_t i = 0; i < sections.size(); ++i)
    {
        auto sec = sections[i];
        // a section going into a chorus builds up to it (unless it is a chorus itself or brings its own stops)
        if (i + 1 < sections.size() && sections[i + 1].part == kChorus && sec.part != kChorus && sec.part != kCountIn && sec.stops == kNoStops)
            sec.buildUp = true;
        for (auto h : generate (sec))
        {
            h.beat += at;
            out.push_back (h);
        }
        at += lengthBeats (sec);
    }
    return out;
}

// how long a song is, in quarter notes (sections may be in different time signatures)
inline double songBeats (const std::vector<Settings>& sections)
{
    double n = 0.0;
    for (const auto& sec : sections) n += lengthBeats (sec);
    return n;
}

// where each bar starts, in quarter notes (+ the end), and the time signature changes (beat, num, den)
struct Meter { double beat; int num, den; };
inline std::vector<double> barStarts (const std::vector<Settings>& sections)
{
    std::vector<double> b { 0.0 };
    for (const auto& sec : sections)
    {
        const double len = barQuarters (styleOf (sec.style));
        for (int i = 0; i < std::clamp (sec.bars, 1, 256); ++i) b.push_back (b.back() + len);
    }
    return b;
}
inline std::vector<Meter> meters (const std::vector<Settings>& sections)
{
    std::vector<Meter> m;
    double at = 0.0;
    for (const auto& sec : sections)
    {
        const auto& st = styleOf (sec.style);
        if (m.empty() || m.back().num != st.num || m.back().den != st.den) m.push_back ({ at, st.num, st.den });
        at += lengthBeats (sec);
    }
    return m;
}

inline int songBars (const std::vector<Settings>& sections)
{
    int n = 0;
    for (const auto& sec : sections) n += std::clamp (sec.bars, 1, 256);
    return n;
}

// text form of a song, for saving: one section per ';',
// "style bars fillEvery fillLength variation swing cymbal crash seed diceEvery varyEvery fillFeel part"
inline std::string songToText (const std::vector<Settings>& sections)
{
    std::string t;
    char buf[240];
    for (const auto& x : sections)
    {
        std::snprintf (buf, sizeof (buf), "%d %d %d %d %.3f %.3f %d %d %u %d %d %d %d %d %d %d %d %d %.2f %.2f %.2f %.2f %.2f %.2f %.2f;", x.style, x.bars, x.fillEvery, x.fillLength,
                       (double) x.variation, (double) x.swing, x.cymbal, x.crashStart ? 1 : 0, (unsigned) x.seed,
                       x.diceEvery, x.varyEvery, x.fillFeel, x.part, x.stops, x.dynamics ? 1 : 0, x.follow ? 1 : 0, x.feel, x.live ? 1 : 0,
                       (double) x.crescendo, (double) x.loud, (double) x.ghosts, (double) x.cymbals, (double) x.push, (double) x.loose,
                       (double) x.hats);
        t += buf;
        t.pop_back();   // the ';' comes after the kick and the edits
        // 26: the section's own kick ("k<len>:<beat>,<beat>" or "-"), 27: hand edits ("e<beat>:<note>:<vel>,..." or "-")
        std::string k = "-", e = "-";
        if (! x.kickBeats.empty())
        {
            std::snprintf (buf, sizeof (buf), "k%.4f:", x.kickLen);
            k = buf;
            for (size_t i = 0; i < x.kickBeats.size(); ++i) { std::snprintf (buf, sizeof (buf), i ? ",%.4f" : "%.4f", x.kickBeats[i]); k += buf; }
        }
        if (! x.edits.empty())
        {
            e = "e";
            for (size_t i = 0; i < x.edits.size(); ++i)
            {
                std::snprintf (buf, sizeof (buf), "%s%.4f:%d:%.3f", i ? "," : "", x.edits[i].beat, x.edits[i].note, (double) x.edits[i].vel);
                e += buf;
            }
        }
        // 28: the polyrhythm ("p<index>:<voice>" or "-")
        std::string pz = "-";
        if (x.poly > 0) { std::snprintf (buf, sizeof (buf), "p%d:%d", x.poly, x.polyVoice); pz = buf; }
        t += " " + k + " " + e + " " + pz + ";";
    }
    return t;
}

inline std::vector<Settings> songFromText (const std::string& t)
{
    std::vector<Settings> out;
    size_t pos = 0;
    while (pos < t.size() && out.size() < 64)
    {
        const size_t end = std::min (t.find (';', pos), t.size());
        Settings x;
        int crash = 1, dyn = 0, follow = 0, live = 0;   // older songs play without a live drummer, as they did   // older songs (13 fields) play without the parts' dynamics, as they did
        unsigned seed = 1;
        // older songs have the first 9 fields: their bars each roll their own variation, as they did
        if (std::sscanf (t.substr (pos, end - pos).c_str(), "%d %d %d %d %f %f %d %d %u %d %d %d %d %d %d %d %d %d %f %f %f %f %f %f %f", &x.style, &x.bars, &x.fillEvery,
                         &x.fillLength, &x.variation, &x.swing, &x.cymbal, &crash, &seed, &x.diceEvery, &x.varyEvery, &x.fillFeel,
                         &x.part, &x.stops, &dyn, &follow, &x.feel, &live, &x.crescendo, &x.loud, &x.ghosts, &x.cymbals, &x.push,
                         &x.loose, &x.hats) >= 9)   // older songs (19 fields) keep the character defaults: played as written
        {
            if (! isUserStyle (x.style)) x.style = std::clamp (x.style, 0, (int) styles().size() - 1);
            x.bars = std::clamp (x.bars, 1, 256);
            x.crashStart = crash != 0;
            x.seed = seed;
            x.part = std::clamp (x.part, 0, kNumParts - 1);
            x.stops = std::clamp (x.stops, 0, kNumStops - 1);
            x.fillLength = std::clamp (x.fillLength, 0, 4);
            x.dynamics = dyn != 0;
            x.follow = follow != 0;
            x.live = live != 0;
            x.crescendo = std::clamp (x.crescendo, -1.0f, 1.0f);
            x.feel = std::clamp (x.feel, 0, 3);
            x.loud = std::clamp (x.loud, -1.0f, 1.0f);
            x.ghosts = std::clamp (x.ghosts, -1.0f, 1.0f);
            x.cymbals = std::clamp (x.cymbals, -1.0f, 1.0f);
            x.push = std::clamp (x.push, -1.0f, 1.0f);
            x.loose = std::clamp (x.loose, -1.0f, 1.0f);
            x.hats = std::clamp (x.hats, -1.0f, 1.0f);
            // fields 26 and 27 (older songs have none): the section's own kick and the hand edits
            std::vector<std::string> tok;
            {
                const std::string sec = t.substr (pos, end - pos);
                size_t a = 0;
                while (a < sec.size())
                {
                    while (a < sec.size() && sec[a] == ' ') ++a;
                    size_t b = a;
                    while (b < sec.size() && sec[b] != ' ') ++b;
                    if (b > a) tok.push_back (sec.substr (a, b - a));
                    a = b;
                }
            }
            for (size_t i = 25; i < tok.size(); ++i)
            {
                const std::string& w = tok[i];
                if (w.size() > 1 && w[0] == 'k')
                {
                    const size_t c = w.find (':');
                    x.kickLen = std::atof (w.substr (1, c - 1).c_str());
                    for (size_t a = c + 1; c != std::string::npos && a < w.size();)
                    {
                        size_t b = w.find (',', a);
                        if (b == std::string::npos) b = w.size();
                        x.kickBeats.push_back (std::atof (w.substr (a, b - a).c_str()));
                        a = b + 1;
                    }
                    if (x.kickLen <= 0.0) x.kickBeats.clear();
                }
                else if (w.size() > 1 && w[0] == 'p')
                {
                    int pi = 0, pv = 0;
                    if (std::sscanf (w.c_str() + 1, "%d:%d", &pi, &pv) == 2)
                    {
                        x.poly = std::clamp (pi, 0, (int) polyrhythms().size() - 1);
                        x.polyVoice = std::clamp (pv, 0, kNumPolyVoices - 1);
                    }
                }
                else if (w.size() > 1 && w[0] == 'e')
                {
                    for (size_t a = 1; a < w.size();)
                    {
                        size_t b = w.find (',', a);
                        if (b == std::string::npos) b = w.size();
                        GridEdit g { 0.0, 0, 0.0f };
                        double beat = 0.0, vel = 0.0;
                        if (std::sscanf (w.substr (a, b - a).c_str(), "%lf:%d:%lf", &beat, &g.note, &vel) == 3)
                        {
                            g.beat = beat;
                            g.vel = (float) std::clamp (vel, 0.0, 1.0);
                            if (x.edits.size() < 4096) x.edits.push_back (g);
                        }
                        a = b + 1;
                    }
                }
            }
            out.push_back (x);
        }
        pos = end + 1;
    }
    return out;
}

// a file name for the groove: "PercForge Rock 8ths 4 bars 17"
inline std::string describe (const Settings& s)
{
    const auto& st = styleOf (s.style);
    const bool meterInName = std::string (st.name).find ('/') != std::string::npos;
    return std::string (st.name) + (st.num != 4 || st.den != 4 ? (meterInName ? "" : " " + meterName (st)) : std::string())
         + (s.part != kGroove ? std::string (" ") + (s.part == kOutro ? "Outro" : partName (s.part)) : std::string()) + " " + std::to_string (s.bars) + (s.bars == 1 ? " bar " : " bars ") + std::to_string (s.seed);
}
} // namespace beatgen
