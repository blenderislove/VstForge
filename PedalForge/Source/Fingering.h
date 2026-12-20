#pragma once
// Where the fretting hand goes: a chord heard (root + its notes, from Chords.h) becomes a real guitar shape (an
// open chord, or an E- or A-shape barre at the right fret, whichever matches the bass that was heard), and a single
// note (a solo) becomes a string and fret near where the hand already is. Standard tuning. Plain C++, no JUCE;
// tested by tests/guitartest.cpp.
#include <algorithm>
#include <cstdlib>

namespace fingering
{
inline constexpr int kOpen[6] { 40, 45, 50, 55, 59, 64 };   // E2 A2 D3 G3 B3 E4, low string first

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

// a shape for a chord: root (pitch class), its pitch classes, and the lowest note heard (MIDI, -1 = unknown)
inline Fingering forChord (int root, int pcs, int bassNote = -1)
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
inline Fingering forNote (int midi, int base, int prevString = 2)
{
    Fingering f;
    float best = 1e9f;
    int bs = -1, bf = 0;
    for (int s = 0; s < 6; ++s)
    {
        const int fr = midi - kOpen[s];
        if (fr < 0 || fr > 21) continue;
        float cost = 0.0f;
        if (fr > 0)
        {
            if (fr < base) cost += 1.0f * (float) (base - fr);
            else if (fr > base + 3) cost += 1.0f * (float) (fr - base - 3);
        }
        else cost += base > 5 ? 2.5f : 0.3f;   // open strings: fine low down, odd high up
        cost += 0.18f * (float) std::abs (s - prevString);
        if (cost < best) { best = cost; bs = s; bf = fr; }
    }
    if (bs < 0) { f.base = base; return f; }
    if (bf > 0)
    {
        if (bf < base) base = bf;
        else if (bf > base + 3) base = bf - 3;
    }
    f.fret[bs] = bf;
    f.finger[bs] = bf == 0 ? 0 : std::clamp (bf - base + 1, 1, 4);
    f.base = std::max (1, base);
    return f;
}
} // namespace fingering
