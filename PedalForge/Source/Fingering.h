#pragma once
// Where the fretting hand goes: a chord heard (root + its notes, from Chords.h) becomes a real guitar shape (an
// open chord, or an E- or A-shape barre at the right fret, whichever matches the bass that was heard), and a single
// note (a solo) becomes a string and fret near where the hand already is. In the tuner's tuning (`Tuning`: shapes
// are found as in standard tuning shifted to the high string's pitch, then each string re-fretted to sound the
// same note; drop tunings play power chords with one finger across). Plain C++, no JUCE;
// tested by tests/guitartest.cpp.
#include <algorithm>
#include <cstdlib>

namespace fingering
{
inline constexpr int kOpen[6] { 40, 45, 50, 55, 59, 64 };   // E2 A2 D3 G3 B3 E4, low string first

// the drawn guitar's six open strings (MIDI, low first)
struct Tuning
{
    int open[6] { 40, 45, 50, 55, 59, 64 };
    // from any list of open strings (the tuner's): a 7- or 8-string keeps its top six; fewer than six = standard
    static Tuning of (const int* notes, int count)
    {
        Tuning t;
        if (count >= 6)
            for (int s = 0; s < 6; ++s) t.open[s] = notes[count - 6 + s];
        return t;
    }
    int shift() const { return open[5] - kOpen[5]; }   // the whole guitar tuned up (+) or down (-)
};

// per string (0 = low E .. 5 = high e): fret (-1 = not played, 0 = open), finger (1 index .. 4 pinky, 0 = none);
// barre > 0: the index lies across from string barreFrom up at that fret
struct Fingering
{
    int fret[6] { -1, -1, -1, -1, -1, -1 };
    int finger[6] {};
    int barre = 0, barreFrom = 0;
    int base = 1;   // the fret the index finger sits over (the hand's position)

    int lowestNote() const
    {
        for (int s = 0; s < 6; ++s) if (fret[s] >= 0) return kOpen[s] + fret[s];
        return -1;
    }
    int lowestString() const { for (int s = 0; s < 6; ++s) if (fret[s] >= 0) return s; return 0; }
    int highestString() const { for (int s = 5; s >= 0; --s) if (fret[s] >= 0) return s; return 5; }
    bool sameAs (const Fingering& o) const
    {
        for (int s = 0; s < 6; ++s) if (fret[s] != o.fret[s] || finger[s] != o.finger[s]) return false;
        return barre == o.barre && barreFrom == o.barreFrom;
    }
};

enum Kind { Major, Minor, Dom7, Min7, Maj7, Sus4, Sus2, Power, NumKinds };

// what kind of chord a set of pitch classes (bit per class, C = bit 0) makes over a root
inline Kind kindOf (int pcs, int root)
{
    auto has = [&] (int iv) { return (pcs >> ((root + iv) % 12)) & 1; };
    const bool min3 = has (3), maj3 = has (4), b7 = has (10), maj7 = has (11);
    if (maj3) return b7 ? Dom7 : maj7 ? Maj7 : Major;
    if (min3) return b7 ? Min7 : Minor;
    if (has (5)) return Sus4;
    if (has (2)) return Sus2;
    return Power;
}

namespace detail
{
    struct Movable { int off[6]; int fing[6]; };
    // root on the low E string (E shape) and on the A string (A shape); off -1 = not played; Sus2 has no E shape
    inline constexpr Movable kEShape[NumKinds] {
        { { 0, 2, 2, 1, 0, 0 },  { 1, 3, 4, 2, 1, 1 } },
        { { 0, 2, 2, 0, 0, 0 },  { 1, 3, 4, 1, 1, 1 } },
        { { 0, 2, 0, 1, 0, 0 },  { 1, 3, 1, 2, 1, 1 } },
        { { 0, 2, 0, 0, 0, 0 },  { 1, 3, 1, 1, 1, 1 } },
        { { 0, 2, 1, 1, 0, 0 },  { 1, 4, 2, 3, 1, 1 } },
        { { 0, 2, 2, 2, 0, 0 },  { 1, 2, 3, 4, 1, 1 } },
        { { -9, -9, -9, -9, -9, -9 }, {} },
        { { 0, 2, 2, -1, -1, -1 }, { 1, 3, 4, 0, 0, 0 } },
    };
    inline constexpr Movable kAShape[NumKinds] {
        { { -1, 0, 2, 2, 2, 0 }, { 0, 1, 2, 3, 4, 1 } },
        { { -1, 0, 2, 2, 1, 0 }, { 0, 1, 3, 4, 2, 1 } },
        { { -1, 0, 2, 0, 2, 0 }, { 0, 1, 3, 1, 4, 1 } },
        { { -1, 0, 2, 0, 1, 0 }, { 0, 1, 3, 1, 2, 1 } },
        { { -1, 0, 2, 1, 2, 0 }, { 0, 1, 3, 2, 4, 1 } },
        { { -1, 0, 2, 2, 3, 0 }, { 0, 1, 2, 3, 4, 1 } },
        { { -1, 0, 2, 2, 0, 0 }, { 0, 1, 3, 4, 1, 1 } },
        { { -1, 0, 2, 2, -1, -1 }, { 0, 1, 3, 4, 0, 0 } },
    };
    // the open chords that aren't an E or A shape at fret 0
    struct Open { int root; Kind kind; int fret[6]; int fing[6]; int barre, barreFrom; };
    inline constexpr Open kOpenChords[] {
        { 0, Major, { -1, 3, 2, 0, 1, 0 }, { 0, 3, 2, 0, 1, 0 }, 0, 0 },    // C
        { 7, Major, { 3, 2, 0, 0, 0, 3 },  { 2, 1, 0, 0, 0, 3 }, 0, 0 },    // G
        { 2, Major, { -1, -1, 0, 2, 3, 2 }, { 0, 0, 0, 1, 3, 2 }, 0, 0 },   // D
        { 2, Minor, { -1, -1, 0, 2, 3, 1 }, { 0, 0, 0, 2, 3, 1 }, 0, 0 },   // Dm
        { 2, Dom7,  { -1, -1, 0, 2, 1, 2 }, { 0, 0, 0, 2, 1, 3 }, 0, 0 },   // D7
        { 2, Min7,  { -1, -1, 0, 2, 1, 1 }, { 0, 0, 0, 2, 1, 1 }, 1, 4 },   // Dm7
        { 2, Maj7,  { -1, -1, 0, 2, 2, 2 }, { 0, 0, 0, 1, 2, 3 }, 0, 0 },   // Dmaj7
        { 2, Sus4,  { -1, -1, 0, 2, 3, 3 }, { 0, 0, 0, 1, 3, 4 }, 0, 0 },   // Dsus4
        { 2, Sus2,  { -1, -1, 0, 2, 3, 0 }, { 0, 0, 0, 1, 3, 0 }, 0, 0 },   // Dsus2
        { 7, Dom7,  { 3, 2, 0, 0, 0, 1 },  { 3, 2, 0, 0, 0, 1 }, 0, 0 },    // G7
        { 0, Dom7,  { -1, 3, 2, 3, 1, 0 }, { 0, 3, 2, 4, 1, 0 }, 0, 0 },    // C7
        { 0, Maj7,  { -1, 3, 2, 0, 0, 0 }, { 0, 3, 2, 0, 0, 0 }, 0, 0 },    // Cmaj7
        { 5, Maj7,  { -1, -1, 3, 2, 1, 0 }, { 0, 0, 3, 2, 1, 0 }, 0, 0 },   // Fmaj7
        { 11, Dom7, { -1, 2, 1, 2, 0, 2 }, { 0, 2, 1, 3, 0, 4 }, 0, 0 },    // B7
    };

    inline Fingering movable (const Movable& m, int r)
    {
        Fingering f;
        if (m.off[0] == -9) { f.base = -1; return f; }
        int ones = 0, first1 = -1;
        for (int s = 0; s < 6; ++s)
        {
            if (m.off[s] < 0) continue;
            f.fret[s] = r + m.off[s];
            f.finger[s] = r == 0 ? (m.off[s] == 0 ? 0 : std::max (1, m.fing[s] - 1)) : m.fing[s];
            if (r > 0 && m.fing[s] == 1) { ++ones; if (first1 < 0) first1 = s; }
        }
        if (ones >= 2) { f.barre = r; f.barreFrom = first1; }
        f.base = std::max (1, r);
        return f;
    }
    inline int lowestFretted (const Fingering& f)
    {
        int lo = 99;
        for (int s = 0; s < 6; ++s) if (f.fret[s] > 0) lo = std::min (lo, f.fret[s]);
        return lo == 99 ? 1 : lo;
    }
}

inline Fingering forChord (int root, int pcs, int bassNote = -1);

// re-fret a standard-tuning shape (sounding `shift` semitones away) for tuning t: every string keeps its note;
// a string that would leave the hand's reach is left out
inline Fingering retune (const Fingering& in, const Tuning& t)
{
    const int shift = t.shift();
    Fingering f = in;
    bool changed = false;
    for (int s = 0; s < 6; ++s)
    {
        const int d = kOpen[s] + shift - t.open[s];   // 0 unless this string is tuned off the pattern (drop D: +2)
        if (d == 0 || in.fret[s] < 0) continue;
        changed = true;
        const int fr = in.fret[s] + d;
        int lo = 99, hi = 0;
        for (int o = 0; o < 6; ++o)
            if (o != s && in.fret[o] > 0) { lo = std::min (lo, in.fret[o]); hi = std::max (hi, in.fret[o]); }
        const bool reach = fr == 0 || hi == 0 || (std::max (hi, fr) - std::min (lo, fr) <= 4);
        if (fr < 0 || fr > 21 || ! reach) { f.fret[s] = -1; f.finger[s] = 0; continue; }
        f.fret[s] = fr;
        f.finger[s] = fr == 0 ? 0 : std::clamp (fr - f.base + 1, 1, 4);
    }
    if (changed && f.barre > 0)   // the barre only stays where the index still lies at that fret
    {
        int n = 0;
        for (int s = f.barreFrom; s < 6; ++s) n += f.fret[s] == f.barre ? 1 : 0;
        if (n < 2) f.barre = 0;
    }
    return f;
}

// a power chord grip: the root (on the very note heard in the bass when it can be), its fifth and its octave on
// the next two strings up; index on the root, ring and little finger on the others (in a drop tuning the index
// lies across all three). Played low on the neck: the 5th string at fret 7 rather than the 6th at fret 12.
inline Fingering forPower (int root, int bassNote, const Tuning& t)
{
    Fingering best;
    float bestCost = 1e9f;
    for (int s = 0; s <= 2; ++s)
        for (int r = 0; r <= 15; ++r)
        {
            const int note = t.open[s] + r;
            if (note % 12 != ((root % 12) + 12) % 12) continue;
            const int f5 = note + 7 - t.open[s + 1], f8 = note + 12 - t.open[s + 2];
            if (f5 < 0 || f8 < 0) continue;
            const int lo = std::min ({ r, f5, f8 }), hi = std::max ({ r, f5, f8 });
            if (hi - lo > 4 || (r == 0 && (f5 > 4 || f8 > 4))) continue;
            // the 6th or 5th string (the 4th only when nothing else works), low frets, open strings welcome
            const float stringCost[3] { 0.0f, 4.0f, 9.0f };
            float cost = stringCost[s] + 0.5f * (float) r + 1.5f * (float) std::max (0, r - 7) + (r == 0 ? -2.0f : 0.0f);
            if (bassNote >= 0) cost += note == bassNote ? 0.0f : 10.0f + 0.1f * (float) std::abs (note - bassNote);   // the bass heard is where the root is
            if (cost >= bestCost) continue;
            bestCost = cost;
            Fingering f;
            f.fret[s] = r; f.fret[s + 1] = f5; f.fret[s + 2] = f8;
            if (f5 == r && f8 == r)   // a drop tuning: one finger across
            {
                for (int k = 0; k < 3; ++k) f.finger[s + k] = r == 0 ? 0 : 1;
                if (r > 0) { f.barre = r; f.barreFrom = s; }
            }
            else
            {
                // index on the root, ring and little finger on the others; from an open root: index and middle
                f.finger[s] = r == 0 ? 0 : 1;
                f.finger[s + 1] = f5 == 0 ? 0 : (r == 0 ? 1 : 3);
                f.finger[s + 2] = f8 == 0 ? 0 : (r == 0 ? 2 : 4);
            }
            f.base = std::max (1, r);
            best = f;
        }
    return best;
}

// a shape for a chord: root (pitch class), its pitch classes, and the lowest note heard (MIDI, -1 = unknown)
inline Fingering forChord (int root, int pcs, int bassNote, const Tuning& t, bool preferPower = false)
{
    const int shift = t.shift();
    // power chords (and, when power chords are preferred, any chord with a fifth that isn't a 7th / sus): the grip
    const Kind kind = kindOf (pcs, root);
    const bool hasFifth = (pcs >> ((root + 7) % 12)) & 1;
    if (kind == Power || (preferPower && hasFifth && (kind == Major || kind == Minor)))
        return forPower (root, bassNote, t);
    if (shift == 0 && t.open[0] == kOpen[0]) return forChord (root, pcs, bassNote);
    // the shape that sounds this chord in standard tuning `shift` semitones away
    const auto std6 = forChord (((root - shift) % 12 + 12) % 12, ((pcs << (12 - ((shift % 12 + 12) % 12))) | (pcs >> ((shift % 12 + 12) % 12))) & 0xfff,
                                bassNote < 0 ? -1 : bassNote - shift);
    return retune (std6, t);
}

inline Fingering forChord (int root, int pcs, int bassNote)
{
    const Kind kind = kindOf (pcs, root);
    Fingering cands[2 + 16];
    int nc = 0;
    cands[nc++] = detail::movable (detail::kEShape[kind], (root - 4 + 12) % 12);
    cands[nc++] = detail::movable (detail::kAShape[kind], (root - 9 + 12) % 12);
    for (const auto& o : detail::kOpenChords)
        if (o.root == root && o.kind == kind)
        {
            Fingering f;
            for (int s = 0; s < 6; ++s) { f.fret[s] = o.fret[s]; f.finger[s] = o.fing[s]; }
            f.barre = o.barre; f.barreFrom = o.barreFrom;
            f.base = detail::lowestFretted (f);
            cands[nc++] = f;
        }
    // the bass that was heard decides (same note best, same pitch class next); then open chords, then low on the neck
    float best = 1e9f;
    Fingering pick = cands[0];
    for (int i = 0; i < nc; ++i)
    {
        const auto& f = cands[i];
        if (f.base < 0) continue;
        const int low = f.lowestNote();
        int frets = 0;
        bool open = false;
        for (int s = 0; s < 6; ++s) { frets = std::max (frets, f.fret[s]); open |= f.fret[s] == 0; }
        float score = 0.25f * (float) frets + (open ? -0.6f : 0.0f);
        if (bassNote >= 0)
        {
            if (low % 12 != bassNote % 12) score += 8.0f;
            score += 0.5f * (float) std::abs (low - bassNote);
        }
        if (score < best) { best = score; pick = f; }
    }
    return pick;
}

// a single note: the string and fret nearest the hand (base = the fret under the index finger), or a shift there;
// `prevString` keeps a run on neighbouring strings
inline Fingering forNote (int midi, int base, int prevString = 2, const Tuning& t = {})
{
    // Stay in position: the hand covers four frets (one more with a stretch) and reaches across the strings for the
    // next note rather than sliding up and down the neck. It moves only when no string has the note in reach.
    Fingering f;
    float best = 1e9f;
    int bs = -1, bf = 0;
    for (int s = 0; s < 6; ++s)
    {
        const int fr = midi - t.open[s];
        if (fr < 0 || fr > 21) continue;
        float cost = 0.0f;
        if (fr > 0)
        {
            if (fr == base - 1 || fr == base + 4) cost += 0.7f;                       // a stretch
            else if (fr < base - 1) cost += 3.0f + 0.5f * (float) (base - fr);        // the hand would move
            else if (fr > base + 4) cost += 3.0f + 0.5f * (float) (fr - base - 3);
        }
        else cost += base > 4 ? 3.0f : 0.4f;   // open strings: fine low down, odd high up
        cost += 0.05f * (float) std::abs (s - prevString);
        if (cost < best) { best = cost; bs = s; bf = fr; }
    }
    if (bs < 0) { f.base = base; return f; }
    if (bf > 0)
    {
        if (bf < base - 1) base = bf;
        else if (bf > base + 4) base = bf - 3;
    }
    f.fret[bs] = bf;
    f.finger[bs] = bf == 0 ? 0 : std::clamp (bf - base + 1, 1, 4);
    f.base = std::max (1, base);
    return f;
}

// a note on a given string (a hammer-on, pull-off or slide stays on its string); falls back to forNote
inline Fingering forNoteOnString (int midi, int string, int base, const Tuning& t = {})
{
    const int fr = midi - t.open[std::clamp (string, 0, 5)];
    if (fr < 0 || fr > 21) return forNote (midi, base, string, t);
    Fingering f;
    if (fr > 0)
    {
        if (fr < base - 1) base = fr;                 // a slide down takes the hand with it
        else if (fr > base + 4) base = fr - 3;
    }
    f.fret[string] = fr;
    f.finger[string] = fr == 0 ? 0 : std::clamp (fr - base + 1, 1, 4);
    f.base = std::max (1, base);
    return f;
}
} // namespace fingering
