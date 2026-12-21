// The on-screen guitarist: chord and solo fingerings (Fingering.h), what the ear hears from strummed and picked
// plucked strings through the tuner feed (GuitarEar.h), and the player himself (Guitarist.h): fingertips on the
// strings that sound, the pick crossing the strings, the feel (headbang, windmill), cost per frame.
#include "../Source/GuitarEar.h"
#include "../Source/Fingering.h"
#ifndef EAR_ONLY
#include "../Source/Guitarist.h"
#endif
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

static int fails = 0;
static void check (bool ok, const char* what, const std::string& detail = {})
{
    std::printf ("%s  %s %s\n", ok ? "ok  " : "FAIL", what, detail.c_str());
    if (! ok) ++fails;
}
static std::string frets (const fingering::Fingering& f)
{
    std::string s;
    for (int i = 0; i < 6; ++i) s += f.fret[i] < 0 ? std::string ("x") : std::to_string (f.fret[i]), s += i < 5 ? " " : "";
    return s;
}
static int pcsOf (std::initializer_list<int> pcs) { int b = 0; for (int p : pcs) b |= 1 << p; return b; }

struct Pluck
{
    std::vector<float> buf; size_t len = 0, pos = 0; float c = 0, apx = 0, apy = 0, damp = 0.9985f; uint32_t rng = 1;
    void pluck (double hz, double sr, uint32_t seed)
    {
        const double total = sr / hz + 0.5;
        len = (size_t) std::floor (total - 0.1); const double frac = total - (double) len;
        c = (float) ((1.0 - frac) / (1.0 + frac));
        buf.assign (len, 0.0f); pos = 0; rng = seed | 1u; apx = apy = 0; damp = 0.9985f;
        float lp = 0;
        for (auto& v : buf) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; lp += ((float) (int32_t) rng / 2147483648.0f - lp) * 0.6f; v = lp; }
    }
    float tick()
    {
        if (len == 0) return 0.0f;
        const float y = buf[pos], nxt = buf[(pos + 1) % len];
        const float avg = damp * 0.5f * (y + nxt);
        const float ap = c * avg + apx - c * apy; apx = avg; apy = ap;
        buf[pos] = ap;
        pos = (pos + 1) % len;
        return y;
    }
};

int main()
{
    using namespace fingering;
    // ---- fingerings
    check (frets (forChord (0, pcsOf ({ 0, 4, 7 }), 48)) == "x 3 2 0 1 0", "C (bass C3) = open C", frets (forChord (0, pcsOf ({ 0, 4, 7 }), 48)));
    check (frets (forChord (7, pcsOf ({ 7, 11, 2 }), 43)) == "3 2 0 0 0 3", "G (bass G2) = open G", frets (forChord (7, pcsOf ({ 7, 11, 2 }), 43)));
    check (frets (forChord (9, pcsOf ({ 9, 0, 4 }), 45)) == "x 0 2 2 1 0", "Am = open Am", frets (forChord (9, pcsOf ({ 9, 0, 4 }), 45)));
    check (frets (forChord (4, pcsOf ({ 4, 7, 11 }), 40)) == "0 2 2 0 0 0", "Em = open Em", frets (forChord (4, pcsOf ({ 4, 7, 11 }), 40)));
    {
        const auto f = forChord (5, pcsOf ({ 5, 9, 0 }), 41);
        check (frets (f) == "1 3 3 2 1 1" && f.barre == 1 && f.barreFrom == 0, "F (bass F2) = barre at 1", frets (f));
    }
    {
        const auto f = forChord (11, pcsOf ({ 11, 2, 6 }), 47);
        check (frets (f) == "x 2 4 4 3 2" && f.barre == 2 && f.barreFrom == 1, "Bm = A-shape barre at 2", frets (f));
    }
    check (frets (forChord (9, pcsOf ({ 9, 4 }), 45)) == "x 0 2 2 x x", "A5 = open power chord", frets (forChord (9, pcsOf ({ 9, 4 }), 45)));
    check (frets (forChord (7, pcsOf ({ 7, 2 }), 43)) == "3 5 5 x x x", "G5 (bass G2) = power chord at 3", frets (forChord (7, pcsOf ({ 7, 2 }), 43)));
    check (frets (forChord (2, pcsOf ({ 2, 6, 9, 0 }), 50)) == "x x 0 2 1 2", "D7 = open D7", frets (forChord (2, pcsOf ({ 2, 6, 9, 0 }), 50)));
    {
        // in the tuner's tuning: C standard (all strings 4 down) plays a C you hear as an E shape, drop tunings play
        // power chords with one finger across the low strings
        const int cStd[6] { 36, 41, 46, 51, 55, 60 }, dropC[6] { 36, 43, 48, 53, 57, 62 }, dropD[6] { 38, 45, 50, 55, 59, 64 },
                  sevenB[7] { 35, 40, 45, 50, 55, 59, 64 };
        const auto C = Tuning::of (cStd, 6), DC = Tuning::of (dropC, 6), DD = Tuning::of (dropD, 6), S7 = Tuning::of (sevenB, 7);
        auto is = [] (const Fingering& f, const char* want, const char* what) { check (frets (f) == want, what, frets (f)); };
        is (forChord (0, pcsOf ({ 0, 4, 7 }), 36, C), "0 2 2 1 0 0", "C standard: C (bass C2) = E shape open");
        is (forChord (9, pcsOf ({ 9, 0, 4 }), 45, C), "x 4 6 6 5 4", "C standard: Am (bass A2) = A-shape barre at 4");
        is (forChord (0, pcsOf ({ 0, 7 }), 36, C), "0 2 2 x x x", "C standard: C5 (bass C2) = open power chord");
        is (forChord (0, pcsOf ({ 0, 7 }), 36, DC), "0 0 0 x x x", "Drop C: C5 (bass C2) = open strings");
        is (forChord (5, pcsOf ({ 5, 0 }), 41, DC), "5 5 5 x x x", "Drop C: F5 (bass F2) = one finger at 5");
        is (forChord (2, pcsOf ({ 2, 9 }), 38, DD), "0 0 0 x x x", "Drop D: D5 (bass D2) = open strings");
        is (forChord (2, pcsOf ({ 2, 6, 9 }), 50, DD), "x x 0 2 3 2", "Drop D: D = open D");
        is (forChord (0, pcsOf ({ 0, 4, 7 }), 48), "x 3 2 0 1 0", "standard unchanged: open C");
        is (forChord (0, pcsOf ({ 0, 4, 7 }), 48, S7), "x 3 2 0 1 0", "7-string: its top six play like standard");
        is (forNote (36, 1, 0, C), "0 x x x x x", "C standard: low C = the open low string");
        // preferring power chords: the grip on the very bass heard, low on the neck (5th string fret 7, not 6th fret 12)
        is (forChord (0, pcsOf ({ 0, 4, 7 }), 48, C, true), "x 7 9 9 x x", "C standard, power preferred: C (bass C3) = 5th string fret 7");
        is (forChord (0, pcsOf ({ 0, 4, 7 }), 36, C, true), "0 2 2 x x x", "C standard, power preferred: C (bass C2) = open power chord");
        is (forChord (7, pcsOf ({ 7, 11, 2 }), 43, Tuning(), true), "3 5 5 x x x", "standard, power preferred: G (bass G2) = power chord at 3");
        is (forChord (2, pcsOf ({ 2, 9 }), 50, Tuning()), "x 5 7 7 x x", "standard: D5 (bass D3) = 5th string fret 5");
        is (forChord (0, pcsOf ({ 0, 4, 7, 10 }), 48, C, true), frets (forChord (0, pcsOf ({ 0, 4, 7, 10 }), 48, C)).c_str(), "power preferred: a 7th chord keeps its shape");
    }
    {
        // A minor pentatonic up from the 5th fret: the hand stays in position
        int base = 5, prev = 0, worst = 0;
        std::string line;
        for (int m : { 45, 48, 50, 52, 55, 57, 60, 62, 64, 67, 69, 72 })
        {
            const auto f = forNote (m, base, prev);
            const int s = f.lowestString();
            line += std::to_string (s) + ":" + std::to_string (f.fret[s]) + " ";
            worst = std::max (worst, std::abs (f.fret[s] - 6));
            base = f.base; prev = s;
        }
        check (worst <= 2, "A minor pentatonic stays in 5th position", line);
    }

    // ---- the ear: strums of G, then Am, then a solo, all plucked strings through the tuner feed
    {
        const double sr = 48000;
        struct Ev { double t; int frets[6]; };   // a strum (frets) or one note (only one fret set)
        std::vector<Ev> evs;
        const int G[6] { 3, 2, 0, 0, 0, 3 }, Am[6] { -1, 0, 2, 2, 1, 0 };
        for (int k = 0; k < 2; ++k) { Ev e { 0.2 + 0.7 * k, {} }; std::copy (G, G + 6, e.frets); evs.push_back (e); }
        for (int k = 0; k < 2; ++k) { Ev e { 1.6 + 0.7 * k, {} }; std::copy (Am, Am + 6, e.frets); evs.push_back (e); }
        const int solo[] { 57, 60, 62, 64, 67, 64, 62, 60 };
        for (int k = 0; k < 8; ++k)
        {
            Ev e { 3.2 + 0.3 * k, { -1, -1, -1, -1, -1, -1 } };
            const auto f = forNote (solo[k], 5, 2);
            for (int s = 0; s < 6; ++s) e.frets[s] = f.fret[s];
            evs.push_back (e);
        }
        const int open[6] { 40, 45, 50, 55, 59, 64 };
        std::vector<Pluck> strings (6);
        std::vector<int> startAt (6, 1 << 30);
        pedal::TunerFeed feed;
        feed.prepare (sr);
        guitar::Ear ear;
        ear.prepare (feed.rate);
        uint32_t readPos = 0;
        std::vector<float> L (480), R (480), got (4096);
        std::vector<guitar::Heard> heard;
        size_t next = 0;
        const int total = (int) (6.0 * sr);
        for (int done = 0; done < total; done += 480)
        {
            for (int i = 0; i < 480; ++i)
            {
                const int at = done + i;
                while (next < evs.size() && at >= (int) (evs[next].t * sr))
                {
                    int k = 0;
                    for (int s = 0; s < 6; ++s)
                        if (evs[next].frets[s] >= 0)
                        {
                            for (auto& st : strings) st.damp = 0.97f;   // the hand mutes what rang before
                            strings[(size_t) s].pluck (440.0 * std::pow (2.0, (open[s] + evs[next].frets[s] - 69) / 12.0), sr, 7u * (uint32_t) next + (uint32_t) s);
                            startAt[(size_t) s] = at + (int) (k++ * 0.008 * sr);
                        }
                    ++next;
                }
                float v = 0;
                for (int s = 0; s < 6; ++s) if (at >= startAt[(size_t) s]) v += strings[(size_t) s].tick();
                L[(size_t) i] = R[(size_t) i] = 0.3f * v;
            }
            feed.push (L.data(), R.data(), 480);
            const int n = feed.readNew (readPos, got.data(), (int) got.size());
            ear.push (got.data(), n, (done + 480) / sr, heard);
        }
        int strokes = 0, notesRight = 0;
        std::string chordsSeen, notesSeen;
        for (const auto& h : heard)
        {
            if (h.type == guitar::Heard::Stroke) ++strokes;
            if (h.type == guitar::Heard::Chord) chordsSeen += h.name + "@" + std::to_string ((int) (h.t * 10)) + " ";
            if (h.type == guitar::Heard::Note && h.t > 3.1)
            {
                notesSeen += std::to_string (h.midi) + "@" + std::to_string ((int) (h.t * 100)) + " ";
                const int k = (int) std::floor ((h.t - 3.2) / 0.3);
                if (k >= 0 && k < 8 && solo[k] == h.midi) ++notesRight;
            }
        }
        check (strokes == 12, "every strum and picked note is one stroke", std::to_string (strokes) + " strokes");
        check (chordsSeen.find ("G@") != std::string::npos && chordsSeen.find ("Am@") != std::string::npos, "G then Am heard", chordsSeen);
        check (notesRight >= 7, "solo notes heard", notesSeen);
    }
#ifndef EAR_ONLY
#include "guitartest_player.inc"
#endif
    std::printf ("guitar: %s\n", fails == 0 ? "ALL OK" : "FAILED");
    return fails == 0 ? 0 : 1;
}
