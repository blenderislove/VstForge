// Chord names (Chords.h): plucked strings (Karplus-Strong) strummed in common guitar shapes, fed through the
// tuner's input feed (decimated to ~8 kHz like in the plugin), must be named right: open chords, barre chords,
// power chords, sevenths, sus, add9, slash chords, a single note, and silence; then all of them again with other
// plucks and later in the ring (at least 90 % right).
#include "../Source/PedalEngine.h"
#include "../Source/Chords.h"
#include <cstdio>
#include <string>
#include <vector>

static int fails = 0;

struct Pluck
{
    std::vector<float> buf; size_t len = 0, pos = 0; float c = 0, apx = 0, apy = 0, damp = 0.9985f; uint32_t rng = 1;
    void pluck (double hz, double sr, uint32_t seed)
    {
        const double total = sr / hz + 0.5;
        len = (size_t) std::floor (total - 0.1); const double frac = total - (double) len;
        c = (float) ((1.0 - frac) / (1.0 + frac));
        buf.assign (len, 0.0f); pos = 0; rng = seed | 1u; apx = apy = 0;
        float lp = 0;
        for (auto& v : buf) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; lp += ((float) (int32_t) rng / 2147483648.0f - lp) * 0.6f; v = lp; }
    }
    float tick()
    {
        const float y = buf[pos], nxt = buf[(pos + 1) % len];
        const float avg = damp * 0.5f * (y + nxt);
        const float ap = c * avg + apx - c * apy; apx = avg; apy = ap;
        buf[pos] = ap;
        pos = (pos + 1) % len;
        return y;
    }
};

// frets low E to high E, -1 = not played; the strum goes down over 40 ms; the name is read 'after' s later
static const int kStandard[6] { 40, 45, 50, 55, 59, 64 }, kDropD[6] { 38, 45, 50, 55, 59, 64 };

// tuning / options / per-string gains are for the tuning and power-chord checks
static chords::Result strum (const int (&frets)[6], double level, double after = 1.2, uint32_t seed = 7,
                             const int* open = kStandard, chords::Detector::Options opt = {}, const float* gains = nullptr)
{
    const double sr = 48000;
    std::vector<Pluck> strings;
    std::vector<int> start;
    for (int s = 0; s < 6; ++s)
    {
        if (frets[s] < 0) continue;
        strings.emplace_back();
        strings.back().pluck (440.0 * std::pow (2.0, (open[s] + frets[s] - 69) / 12.0), sr, seed * 31u + (uint32_t) s);
        if (gains != nullptr) for (auto& v : strings.back().buf) v *= gains[s];
        start.push_back ((int) (s * 0.008 * sr));
    }
    pedal::TunerFeed feed;
    feed.prepare (sr);
    const int total = (int) (after * sr);
    std::vector<float> L (512), R (512);
    for (int done = 0; done < total; done += 512)
    {
        for (int i = 0; i < 512; ++i)
        {
            float v = 0;
            for (size_t k = 0; k < strings.size(); ++k)
                if (done + i >= start[k]) v += strings[k].tick();
            L[(size_t) i] = R[(size_t) i] = (float) (v * level);
        }
        feed.push (L.data(), R.data(), 512);
    }
    const int n = std::min (pedal::TunerFeed::kRing / 2, (int) (feed.rate * 1.0));
    std::vector<float> x ((size_t) n);
    feed.latest (x.data(), n);
    chords::Detector d;
    return d.analyse (x.data(), n, feed.rate, 440.0, opt);
}

static void expect (const char* shape, const int (&frets)[6], const char* want, double level = 0.25)
{
    const auto r = strum (frets, level);
    std::string notes;
    for (const auto& nt : r.notes) { notes += chords::kNoteNames[nt.midi % 12]; notes += std::to_string (nt.midi / 12 - 1) + " "; }
    const bool ok = r.name == want;
    std::printf ("%s  %-10s %-8s %s%s\n", ok ? "ok  " : "FAIL", shape, r.name.c_str(), notes.c_str(), ok ? "" : ("  (want " + std::string (want) + ")").c_str());
    if (! ok) ++fails;
}

int main()
{
    expect ("022100",  { 0, 2, 2, 1, 0, 0 },  "E");
    expect ("022000",  { 0, 2, 2, 0, 0, 0 },  "Em");
    expect ("x02220",  { -1, 0, 2, 2, 2, 0 }, "A");
    expect ("x02210",  { -1, 0, 2, 2, 1, 0 }, "Am");
    expect ("x32010",  { -1, 3, 2, 0, 1, 0 }, "C");
    expect ("320003",  { 3, 2, 0, 0, 0, 3 },  "G");
    expect ("xx0232",  { -1, -1, 0, 2, 3, 2 }, "D");
    expect ("xx0231",  { -1, -1, 0, 2, 3, 1 }, "Dm");
    expect ("133211",  { 1, 3, 3, 2, 1, 1 },  "F");
    expect ("x24432",  { -1, 2, 4, 4, 3, 2 }, "Bm");
    expect ("244222",  { 2, 4, 4, 2, 2, 2 },  "F#m");
    expect ("x21202",  { -1, 2, 1, 2, 0, 2 }, "B7");
    expect ("320001",  { 3, 2, 0, 0, 0, 1 },  "G7");
    expect ("x32000",  { -1, 3, 2, 0, 0, 0 }, "Cmaj7");
    expect ("x02010",  { -1, 0, 2, 0, 1, 0 }, "Am7");
    expect ("022030",  { 0, 2, 2, 0, 3, 0 },  "Em7");
    expect ("xx0233",  { -1, -1, 0, 2, 3, 3 }, "Dsus4");
    expect ("x02200",  { -1, 0, 2, 2, 0, 0 }, "Asus2");
    expect ("x32030",  { -1, 3, 2, 0, 3, 0 }, "Cadd9");
    expect ("022xxx",  { 0, 2, 2, -1, -1, -1 }, "E5");
    expect ("577xxx",  { 5, 7, 7, -1, -1, -1 }, "A5");
    expect ("x355xx",  { -1, 3, 5, 5, -1, -1 }, "C5");
    expect ("332010",  { 3, 3, 2, 0, 1, 0 },  "C/G");
    expect ("200232",  { 2, -1, 0, 2, 3, 2 }, "D/F#");
    expect ("x0xxxx",  { -1, 0, -1, -1, -1, -1 }, "A");
    expect ("quiet E", { 0, 2, 2, 1, 0, 0 },  "E", 0.03);
    // the same shapes with other plucks (each string's tone differs) and later in the ringing chord: at least
    // 90 % named right (a 3rd that hardly rings reads as a power chord, as it does to the ear)
    {
        struct Shape { const char* name; int frets[6]; const char* want; };
        const Shape all[] {
            { "022100", { 0, 2, 2, 1, 0, 0 }, "E" },
            { "022000", { 0, 2, 2, 0, 0, 0 }, "Em" },
            { "x02220", { -1, 0, 2, 2, 2, 0 }, "A" },
            { "x02210", { -1, 0, 2, 2, 1, 0 }, "Am" },
            { "x32010", { -1, 3, 2, 0, 1, 0 }, "C" },
            { "320003", { 3, 2, 0, 0, 0, 3 }, "G" },
            { "xx0232", { -1, -1, 0, 2, 3, 2 }, "D" },
            { "xx0231", { -1, -1, 0, 2, 3, 1 }, "Dm" },
            { "133211", { 1, 3, 3, 2, 1, 1 }, "F" },
            { "x24432", { -1, 2, 4, 4, 3, 2 }, "Bm" },
            { "244222", { 2, 4, 4, 2, 2, 2 }, "F#m" },
            { "x21202", { -1, 2, 1, 2, 0, 2 }, "B7" },
            { "320001", { 3, 2, 0, 0, 0, 1 }, "G7" },
            { "x32000", { -1, 3, 2, 0, 0, 0 }, "Cmaj7" },
            { "x02010", { -1, 0, 2, 0, 1, 0 }, "Am7" },
            { "022030", { 0, 2, 2, 0, 3, 0 }, "Em7" },
            { "xx0233", { -1, -1, 0, 2, 3, 3 }, "Dsus4" },
            { "x02200", { -1, 0, 2, 2, 0, 0 }, "Asus2" },
            { "x32030", { -1, 3, 2, 0, 3, 0 }, "Cadd9" },
            { "022xxx", { 0, 2, 2, -1, -1, -1 }, "E5" },
            { "577xxx", { 5, 7, 7, -1, -1, -1 }, "A5" },
            { "x355xx", { -1, 3, 5, 5, -1, -1 }, "C5" },
            { "332010", { 3, 3, 2, 0, 1, 0 }, "C/G" },
            { "200232", { 2, -1, 0, 2, 3, 2 }, "D/F#" },
            { "x0xxxx", { -1, 0, -1, -1, -1, -1 }, "A" },
        };
        int right = 0, total = 0;
        for (uint32_t seed = 1; seed <= 6; ++seed)
            for (double after : { 1.2, 2.0, 3.0 })
                for (const auto& sh : all)
                {
                    ++total;
                    if (strum (sh.frets, 0.25, after, seed).name == sh.want) ++right;
                }
        const bool ok = right >= total * 9 / 10;
        std::printf ("%s  other plucks, later: %d of %d named right\n", ok ? "ok  " : "FAIL", right, total);
        fails += ok ? 0 : 1;
    }
    // the tuning: Drop D's open low D (below a standard guitar) is read in Drop D
    {
        chords::Detector::Options o;
        o.lowNote = 38 - 1;
        const int frets[6] { 0, 0, 0, -1, -1, -1 };
        const auto r = strum (frets, 0.25, 1.2, 7, kDropD, o);
        const bool ok = r.name == "D5";
        std::printf ("%s  drop D power chord in Drop D: %s\n", ok ? "ok  " : "FAIL", r.name.c_str());
        fails += ok ? 0 : 1;
    }
    // C tunings: what is heard is drawn on the neck where it was played, even when the detector puts a note an
    // octave off (the shapes are matched by note name, the bass on the lowest string)
    {
        static const int cStd[6] { 36, 41, 46, 51, 55, 60 }, dropC[6] { 36, 43, 48, 53, 57, 62 };
        struct C { const char* what; const int* tuning; int frets[6]; bool power; const char* name; const char* neck; };
        const C cases[] { { "Drop C open power chord", dropC, { 0, 0, 0, -1, -1, -1 }, true, "C5", "00xxxx" },
                          { "Drop C 5th fret power chord", dropC, { 5, 5, 5, -1, -1, -1 }, true, "F5", "555xxx" },
                          { "C standard power chord", cStd, { 5, 7, 7, -1, -1, -1 }, true, "F5", "577xxx" },
                          { "C standard open C", cStd, { 0, 2, 2, 1, 0, 0 }, false, "C", "0221xx" } };
        for (const auto& c : cases)
        {
            chords::Detector::Options o;
            o.lowNote = 35;
            o.powerChords = c.power;
            const auto r = strum (c.frets, 0.25, 1.2, 7, c.tuning, o);
            std::vector<int> notes;
            for (const auto& n : r.notes) notes.push_back (n.midi);
            const auto neck = chords::placeOnNeck (notes, std::vector<int> (c.tuning, c.tuning + 6), c.power);
            std::string got;
            for (int f : neck) got += f < 0 ? std::string ("x") : std::to_string (f);
            const bool ok = r.name == c.name && got.rfind (c.neck, 0) == 0;
            std::printf ("%s  %s: %s on %s\n", ok ? "ok  " : "FAIL", c.what, r.name.c_str(), got.c_str());
            fails += ok ? 0 : 1;
        }
    }
    // power chords: E5 with the G string brushed faintly (G#) reads E5 with the option, E without
    {
        const int frets[6] { 0, 2, 2, 1, -1, -1 };
        const float gains[6] { 1, 1, 1, 0.5f, 1, 1 };
        chords::Detector::Options power;
        power.powerChords = true;
        const auto off = strum (frets, 0.25, 1.2, 7, kStandard, {}, gains), on = strum (frets, 0.25, 1.2, 7, kStandard, power, gains);
        const bool ok = on.name == "E5" && off.name == "E";
        std::printf ("%s  brushed 3rd: %s with \"prefer power chords\" (%s without)\n", ok ? "ok  " : "FAIL", on.name.c_str(), off.name.c_str());
        fails += ok ? 0 : 1;
        // a full chord with every string clear stays a full chord
        const int am[6] { -1, 0, 2, 2, 1, 0 };
        const auto full = strum (am, 0.25, 1.2, 7, kStandard, power);
        std::printf ("%s  Am with the option: %s\n", full.name == "Am" ? "ok  " : "FAIL", full.name.c_str());
        fails += full.name == "Am" ? 0 : 1;
    }
    // where the notes are on the neck
    {
        const std::vector<int> standard { 40, 45, 50, 55, 59, 64 }, dropD { 38, 45, 50, 55, 59, 64 };
        auto shape = [] (const std::vector<int>& f) { std::string t; for (int x : f) t += x < 0 ? "x" : std::to_string (x); return t; };
        struct Case { std::vector<int> notes; const std::vector<int>* tuning; const char* want; bool power = false; };
        const Case cases[] { { { 48, 52, 55, 60, 64 }, &standard, "x32010" }, { { 43, 47, 50, 55, 59, 67 }, &standard, "320003" },
                             { { 45, 52, 57 }, &standard, "x022xx" }, { { 45, 52, 57 }, &standard, "577xxx", true },
                             { { 50, 57, 62 }, &standard, "101212xxx", true }, { { 38, 45, 50 }, &dropD, "000xxx", true },
                             { { 40, 47, 52, 56, 59, 64 }, &standard, "022100" }, { { 47, 54, 59, 62, 66 }, &standard, "x24432" } };
        for (const auto& c : cases)
        {
            const auto got = shape (chords::placeOnNeck (c.notes, *c.tuning, c.power));
            const bool ok = got == c.want;
            std::printf ("%s  on the neck %-8s%s\n", ok ? "ok  " : "FAIL", got.c_str(), ok ? "" : ("  (want " + std::string (c.want) + ")").c_str());
            fails += ok ? 0 : 1;
        }
    }
    {
        const int none[6] { -1, -1, -1, -1, -1, -1 };
        const auto r = strum (none, 0.25);
        const bool ok = ! r.heard && r.name.empty();
        std::printf ("%s  silence    %s\n", ok ? "ok  " : "FAIL", r.name.c_str());
        fails += ok ? 0 : 1;
    }
    // naming alone: pitch-class sets
    auto named = [] (std::initializer_list<int> pcs, int bass)
    {
        chords::Result r;
        int m = 0;
        for (int p : pcs) m |= 1 << p;
        chords::nameChord (m, bass, r);
        return r.name;
    };
    struct Case { std::initializer_list<int> pcs; int bass; const char* want; };
    const Case cases[] { { { 0, 4, 7, 9 }, 9, "Am7" }, { { 0, 4, 7, 9 }, 0, "C6" }, { { 11, 2, 5, 9 }, 11, "Bm7b5" },
                         { { 0, 3, 6, 9 }, 0, "Cdim7" }, { { 0, 4, 8 }, 0, "Caug" }, { { 7, 11, 5 }, 7, "G7" },
                         { { 0, 4 }, 4, "C/E" }, { { 0, 1, 2 }, 0, "C C# D" } };
    for (const auto& c : cases)
    {
        const auto got = named (c.pcs, c.bass);
        const bool ok = got == c.want;
        std::printf ("%s  name       %-8s%s\n", ok ? "ok  " : "FAIL", got.c_str(), ok ? "" : ("  (want " + std::string (c.want) + ")").c_str());
        fails += ok ? 0 : 1;
    }
    std::printf ("chord names: %s\n", fails == 0 ? "ALL OK" : "FAILED");
    return fails == 0 ? 0 : 1;
}
