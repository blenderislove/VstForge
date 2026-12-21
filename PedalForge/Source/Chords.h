#pragma once
// Chord recognition: which notes ring in the guitar input, and the chord they make ("Am7", "C/G", "E5").
// Runs on the UI thread on the same ~8 kHz copy of the input as the tuner (TunerFeed). Plain C++ (no JUCE), tested
// by tests/chordtest.cpp.
//
// 1. Spectrum of the newest ~0.8 s (Hann, zero-padded FFT), its peaks.
// 2. Notes, strongest first: each candidate note (E1..E6) scores the peaks at its partials; the best one is taken
//    (it needs its fundamental, or for very low notes its octave) and its partials are taken out of the peaks,
//    so the B in a low E's 3rd harmonic doesn't come back as a note. Up to 7 notes, down to 1/8 of the first one.
// 3. The pitch classes that are clearly there are matched to chord shapes (every root, every shape): a shape matches
//    when it has all of them and they have all of its notes (a fifth may be left out). Among matches the root in the
//    bass wins, then the simplest shape. A bass note that isn't the root makes a slash chord.
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <string>
#include <vector>

namespace chords
{
inline const char* kNoteNames[12] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

struct Shape { const char* suffix; std::vector<int> intervals; bool fifthOptional; };
inline const std::vector<Shape>& shapes()
{
    // the order is the preference among equally simple matches
    static const std::vector<Shape> s {
        { "",       { 0, 4, 7 },         true },
        { "m",      { 0, 3, 7 },         true },
        { "5",      { 0, 7 },            false },
        { "7",      { 0, 4, 7, 10 },     true },
        { "m7",     { 0, 3, 7, 10 },     true },
        { "maj7",   { 0, 4, 7, 11 },     true },
        { "sus4",   { 0, 5, 7 },         false },
        { "sus2",   { 0, 2, 7 },         false },
        { "6",      { 0, 4, 7, 9 },      true },
        { "m6",     { 0, 3, 7, 9 },      true },
        { "add9",   { 0, 2, 4, 7 },      true },
        { "madd9",  { 0, 2, 3, 7 },      true },
        { "7sus4",  { 0, 5, 7, 10 },     false },
        { "dim",    { 0, 3, 6 },         false },
        { "aug",    { 0, 4, 8 },         false },
        { "m7b5",   { 0, 3, 6, 10 },     false },
        { "dim7",   { 0, 3, 6, 9 },      false },
        { "9",      { 0, 2, 4, 7, 10 },  true },
        { "m9",     { 0, 2, 3, 7, 10 },  true },
        { "maj9",   { 0, 2, 4, 7, 11 },  true },
        { "6/9",    { 0, 2, 4, 7, 9 },   true },
        { "7#9",    { 0, 3, 4, 7, 10 },  true },
        { "mMaj7",  { 0, 3, 7, 11 },     true },
        { "7b9",    { 0, 1, 4, 7, 10 },  true },
        { "add11",  { 0, 4, 5, 7 },      true },
        { "11",     { 0, 2, 5, 7, 10 },  true },
        { "13",     { 0, 4, 7, 9, 10 },  true },
    };
    return s;
}

// how many bits are set (portable: MSVC has no __builtin_popcount)
inline int countBits (unsigned v) { int n = 0; for (; v != 0; v &= v - 1) ++n; return n; }

struct Note { int midi; float strength; };

struct Result
{
    bool heard = false;        // something is playing
    std::vector<Note> notes;   // the notes found, lowest first
    int pitchClasses = 0;      // bit per pitch class that counts (C = bit 0)
    int root = -1, bass = -1;  // pitch classes (-1 = none)
    std::string name;          // "Am7", "C/G", "E5", a single note "A", or the notes ("C E F#") when no chord fits
    bool chord = false;        // name is a chord (not one note, not a list of notes)
};

// names a set of pitch classes with this bass (pitch class); root and chord are set in r
inline void nameChord (int pcs, int bass, Result& r)
{
    r.pitchClasses = pcs;
    r.bass = bass;
    r.root = -1;
    r.chord = false;
    const int count = countBits ((unsigned) pcs);
    if (count == 0) { r.name.clear(); return; }
    if (count == 1) { r.root = bass; r.name = kNoteNames[bass]; return; }
    int bestRoot = -1, bestShape = -1, bestScore = -1000000;
    const auto& sh = shapes();
    for (int root = 0; root < 12; ++root)
    {
        if (! (pcs & (1 << root))) continue;
        for (size_t s = 0; s < sh.size(); ++s)
        {
            int mask = 0;
            for (int iv : sh[s].intervals) mask |= 1 << ((root + iv) % 12);
            const int fifth = 1 << ((root + 7) % 12);
            const bool covers = (pcs & ~mask) == 0;
            const bool complete = (mask & ~pcs) == 0 || (sh[s].fifthOptional && (mask & ~pcs) == fifth);
            if (! covers || ! complete) continue;
            // the root in the bass first, then fewer notes, then the list's order
            const int score = (root == bass ? 1000 : 0) - 50 * (int) sh[s].intervals.size() - (int) s;
            if (score > bestScore) { bestScore = score; bestRoot = root; bestShape = (int) s; }
        }
    }
    if (bestShape < 0)
    {
        // no shape: the notes, from the bass up
        r.name.clear();
        for (int i = 0; i < 12; ++i)
        {
            const int pc = (bass + i) % 12;
            if (pcs & (1 << pc)) { if (! r.name.empty()) r.name += ' '; r.name += kNoteNames[pc]; }
        }
        return;
    }
    r.root = bestRoot;
    r.chord = true;
    r.name = std::string (kNoteNames[bestRoot]) + sh[(size_t) bestShape].suffix;
    if (bass != bestRoot) r.name += std::string ("/") + kNoteNames[bass];
}

// Where the notes are on the neck: each note on its own string (lower notes on lower strings), frets 0..17, the
// hand as compact as it can be (the span of the fretted notes, then how high up), open strings when they fit.
// powerPosition: the root low on the neck on the 6th or 5th string (5th string fret 7 before 6th string fret 12), the rest on the strings right above it (how power
// chords are played), even if open strings would also fit.
// tuning: the open strings' MIDI notes, lowest string first. Returns the fret per string (-1 = not played).
inline std::vector<int> placeOnNeck (std::vector<int> notes, const std::vector<int>& tuning, bool powerPosition = false)
{
    const int ns = (int) tuning.size();
    std::vector<int> best (tuning.size(), -1);
    std::sort (notes.begin(), notes.end());
    notes.erase (std::unique (notes.begin(), notes.end()), notes.end());
    if (ns == 0 || notes.empty()) return best;
    // Matched by note name, not exact octave: the detector can put a note an octave off (a strong 2nd harmonic),
    // and the shape should still be the one played. The heard octaves only break ties (offOctave below).
    const int bass = notes.front();
    int pcs = 0;
    for (int n : notes) pcs |= 1 << (n % 12);
    auto heard = [&] (int midi) { return std::find (notes.begin(), notes.end(), midi) != notes.end(); };
    const int want = std::min ((int) notes.size(), ns);
    double bestCost = 1e9;
    std::vector<int> cur (tuning.size(), -1);
    // string by string, low to high: muted, or a fret whose note belongs to the chord; the lowest played string
    // plays the bass
    auto search = [&] (auto&& self, int s, int first, int lo, int hi, int covered) -> void
    {
        if (s == ns)
        {
            if (first < 0 || covered != pcs) return;
            int last = first, gaps = 0, played = 0, sum = 0, offOctave = 0, twice = 0;
            for (int i = first; i < ns; ++i)
                if (cur[(size_t) i] >= 0) last = i;
            for (int i = first; i <= last; ++i)
            {
                const int f = cur[(size_t) i];
                if (f < 0) { ++gaps; continue; }
                ++played;
                sum += f;
                offOctave += heard (tuning[(size_t) i] + f) ? 0 : 1;
                for (int j = first; j < i; ++j)   // the same note on two strings: rare unless asked
                    twice += cur[(size_t) j] >= 0 && tuning[(size_t) j] + cur[(size_t) j] == tuning[(size_t) i] + f ? 1 : 0;
            }
            const int span = hi < 0 ? 0 : hi - lo;
            const double fit = std::abs (played - want) * 1.5 + offOctave * 2.0 + twice * 1.5;
            const double cost = powerPosition ? (first == 0 ? 0.0 : first == 1 ? 4.0 : 9.0 + first) + gaps * 3.0 + span * 1.0
                                                    + (hi < 0 ? -2.0 : lo * 0.5 + 1.5 * std::max (0, lo - 7)) + fit
                                              : span * 2.0 + sum * 0.15 + gaps * 3.0 + (hi < 0 ? 0 : lo * 0.3) + fit;
            if (cost < bestCost) { bestCost = cost; best = cur; }
            return;
        }
        self (self, s + 1, first, lo, hi, covered);   // this string not played
        for (int f = 0; f <= 17; ++f)
        {
            const int midi = tuning[(size_t) s] + f;
            if (first < 0 ? midi % 12 != bass % 12 : ((pcs >> (midi % 12)) & 1) == 0) continue;
            if (first >= 0 && midi < tuning[(size_t) first] + cur[(size_t) first]) continue;   // nothing under the bass
            const int nlo = f > 0 ? std::min (lo, f) : lo, nhi = f > 0 ? std::max (hi, f) : hi;
            if (nhi >= 0 && nhi - nlo > 4) continue;   // a hand reaches about four frets
            cur[(size_t) s] = f;
            self (self, s + 1, first < 0 ? s : first, nlo, nhi, covered | 1 << (midi % 12));
            cur[(size_t) s] = -1;
        }
    };
    search (search, 0, -1, 99, -1, 0);
    return best;
}

class Detector
{
public:
    struct Options
    {
        int lowNote = 28, highNote = 88;   // the instrument's range (from the tuning: lowest open string .. ~22nd fret)
        bool powerChords = false;          // a root and its fifth with only faint other notes is a power chord
    };

    // x: the newest samples of the decimated input (n of them), rate in Hz
    Result analyse (const float* x, int n, double rate, double a4 = 440.0) { return analyse (x, n, rate, a4, Options()); }
    Result analyse (const float* x, int n, double rate, double a4, const Options& opt)
    {
        lowNote = std::max (12, opt.lowNote);
        highNote = std::max (lowNote + 12, opt.highNote);
        Result r;
        if (n < 1024 || rate <= 0) return r;
        const int len = std::min (n, (int) (rate * 0.8));
        const float* src = x + (n - len);
        // is anything playing? (the newest 0.15 s)
        {
            const int m = std::min (len, (int) (rate * 0.15));
            double e = 0;
            for (int i = len - m; i < len; ++i) e += (double) src[i] * src[i];
            if (std::sqrt (e / m) < 0.0015) return r;   // about -56 dBFS
        }
        r.heard = true;
        spectrum (src, len, rate);
        findPeaks (rate);
        findNotes (a4);
        if (r.notes.empty() && found.empty()) return r;

        // pitch classes that count: at least 1/10 of the strongest class (a chord's 3rd is often one quiet string)
        std::array<float, 12> chroma {};
        for (const auto& nt : found) chroma[(size_t) (nt.midi % 12)] += nt.strength;
        const float top = *std::max_element (chroma.begin(), chroma.end());
        int pcs = 0;
        for (int pc = 0; pc < 12; ++pc)
            if (chroma[(size_t) pc] >= top * 0.10f && top > 0) pcs |= 1 << pc;
        // the bass: the lowest note whose pitch class counts and that is not much weaker than the rest
        int bass = -1;
        std::sort (found.begin(), found.end(), [] (const Note& a, const Note& b) { return a.midi < b.midi; });
        float strongest = 0;
        for (const auto& nt : found) strongest = std::max (strongest, nt.strength);
        for (const auto& nt : found)
            if ((pcs & (1 << (nt.midi % 12))) && nt.strength >= strongest * 0.12f) { bass = nt.midi % 12; break; }
        r.notes = found;
        if (bass < 0) return r;
        // power chords: with a strong root and fifth, notes much weaker than them are distortion, overtones or a
        // string brushed by accident, not part of the chord
        if (opt.powerChords)
        {
            const int fifth = (bass + 7) % 12;
            if ((pcs & (1 << fifth)) && chroma[(size_t) fifth] >= top * 0.25f)
                for (int pc = 0; pc < 12; ++pc)
                    if (pc != bass && pc != fifth && chroma[(size_t) pc] < top * 0.45f) pcs &= ~(1 << pc);
            r.notes.erase (std::remove_if (r.notes.begin(), r.notes.end(), [pcs] (const Note& nt) { return ! (pcs & (1 << (nt.midi % 12))); }),
                           r.notes.end());
        }
        nameChord (pcs, bass, r);
        return r;
    }

private:
    static constexpr int kFft = 16384;
    std::vector<std::complex<float>> buf;
    std::vector<float> mag, win;
    double binHz = 1.0;
    struct Peak { double hz; float amp; };
    std::vector<Peak> peaks;
    std::vector<Note> found;
    int lowNote = 28, highNote = 88;

    void spectrum (const float* src, int len, double rate)
    {
        if ((int) win.size() != len)
        {
            win.resize ((size_t) len);
            for (int i = 0; i < len; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * 3.14159265f * (float) i / (float) (len - 1));
        }
        buf.assign (kFft, {});
        double mean = 0;
        for (int i = 0; i < len; ++i) mean += src[i];
        mean /= len;
        for (int i = 0; i < len && i < kFft; ++i) buf[(size_t) i] = { (float) (src[i] - mean) * win[(size_t) i], 0.0f };
        fft (buf);
        mag.resize (kFft / 2);
        for (int k = 0; k < kFft / 2; ++k) mag[(size_t) k] = std::abs (buf[(size_t) k]);
        binHz = rate / kFft;
    }

    // local maxima from 35 Hz to 3.2 kHz, at least -40 dB under the strongest, refined on the log magnitude
    void findPeaks (double rate)
    {
        peaks.clear();
        const int k0 = std::max (2, (int) (35.0 / binHz)), k1 = std::min (kFft / 2 - 3, (int) (std::min (3200.0, rate * 0.45) / binHz));
        float top = 0;
        for (int k = k0; k <= k1; ++k) top = std::max (top, mag[(size_t) k]);
        if (top <= 0) return;
        const float minAmp = top * 0.01f;
        // a peak must stand over its surroundings (+-12 Hz), so a Hann main lobe's shoulders don't count
        const int span = std::max (2, (int) (5.0 / binHz));
        for (int k = k0; k <= k1; ++k)
        {
            const float m = mag[(size_t) k];
            if (m < minAmp || m < mag[(size_t) k - 1] || m < mag[(size_t) k + 1]) continue;
            bool isMax = true;
            for (int j = std::max (1, k - span); j <= std::min (kFft / 2 - 1, k + span) && isMax; ++j)
                if (mag[(size_t) j] > m) isMax = false;
            if (! isMax) continue;
            const float y0 = std::log (mag[(size_t) k - 1] + 1e-12f), y1 = std::log (m), y2 = std::log (mag[(size_t) k + 1] + 1e-12f);
            const float den = y0 - 2.0f * y1 + y2;
            const float d = den < 0.0f ? std::clamp (0.5f * (y0 - y2) / den, -0.5f, 0.5f) : 0.0f;
            peaks.push_back ({ (k + d) * binHz, m });
        }
    }

    // the peak nearest hz within +-cents (index, -1 = none)
    int peakNear (double hz, double cents) const
    {
        int best = -1;
        double bd = 1e9;
        const double tol = std::pow (2.0, cents / 1200.0);
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            if (peaks[i].amp <= 0) continue;
            const double ratio = peaks[i].hz / hz;
            if (ratio < 1.0 / tol || ratio > tol) continue;
            const double dd = std::abs (std::log (ratio));
            if (dd < bd) { bd = dd; best = (int) i; }
        }
        return best;
    }

    void findNotes (double a4)
    {
        found.clear();
        constexpr int kHarm = 40;
        constexpr double kTop = 3300.0;
        float first = 0;
        for (int round = 0; round < 7; ++round)
        {
            float bestSal = 0;
            int bestNote = -1;
            std::array<int, kHarm + 1> bestIdx {};
            for (int midi = lowNote; midi <= highNote; ++midi)
            {
                const double f0 = a4 * std::pow (2.0, (midi - 69) / 12.0);
                std::array<int, kHarm + 1> idx {};
                idx.fill (-1);
                float sal = 0;
                for (int h = 1; h <= kHarm; ++h)
                {
                    // strings are a little stiff: their upper partials run sharp
                    const double hz = h * f0 * std::sqrt (1.0 + 0.00008 * h * h);
                    if (hz > kTop) break;
                    idx[(size_t) h] = peakNear (hz, h == 1 ? 30.0 : 40.0);
                    // every candidate counts its partials over the same range, weighted by their frequency (not by
                    // their number), so a low note with a weak fundamental still outscores its own octave
                    if (idx[(size_t) h] >= 0) sal += peaks[(size_t) idx[(size_t) h]].amp * (float) (1000.0 / (hz + 250.0));
                }
                // a note has its fundamental (else every chord would also be heard an octave lower); a high one
                // also its octave (a lone high peak is a lower note's partial)
                if (idx[1] < 0 || (f0 > 600.0 && idx[2] < 0)) continue;
                if (sal > bestSal) { bestSal = sal; bestNote = midi; bestIdx = idx; }
            }
            if (bestNote < 0) break;
            // how loud the note itself is: its first few partials (the score above leans toward low notes, which
            // have many partials in range, so it doesn't say how much of the chord each note is)
            float level = 0;
            for (int h = 1; h <= 4; ++h)
                if (bestIdx[(size_t) h] >= 0) level += peaks[(size_t) bestIdx[(size_t) h]].amp;
            if (round == 0) first = level;
            else if (level < first * 0.08f || bestSal < 1e-6f) break;
            // a note right on a partial of a lower note already found is most likely that partial: it counts only
            // when it is clearly loud (a chord's own notes rarely sit there; when they do, a lower one says it too)
            bool onPartial = false;
            const double fb = a4 * std::pow (2.0, (bestNote - 69) / 12.0);
            for (const auto& nt : found)
            {
                const double fl = a4 * std::pow (2.0, (nt.midi - 69) / 12.0);
                const double h = fb / fl;
                const double hr = std::round (h);
                if (hr >= 2 && hr <= 16 && std::abs (1200.0 * std::log2 (h / hr)) < 40.0 && (int) hr % 2 == 1) onPartial = true;
            }
            if (onPartial && level < first * 0.4f)
            {
                // not a note: take its fundamental out and look again
                if (bestIdx[1] >= 0) peaks[(size_t) bestIdx[1]].amp = 0.0f;
                continue;
            }
            // the same pitch class an octave apart is fine, the same note twice is not
            bool dup = false;
            for (const auto& nt : found) dup |= nt.midi == bestNote;
            if (! dup) found.push_back ({ bestNote, level });
            // take this note's partials out: a partial much stronger than the note's own neighbouring partials
            // has another note on it too, so it keeps the difference
            std::array<float, kHarm + 2> amp {};
            for (int h = 1; h <= kHarm; ++h) amp[(size_t) h] = bestIdx[(size_t) h] >= 0 ? peaks[(size_t) bestIdx[(size_t) h]].amp : 0.0f;
            for (int h = 1; h <= kHarm; ++h)
            {
                const int i = bestIdx[(size_t) h];
                if (i < 0) continue;
                const float nb = std::max (amp[(size_t) h - 1], amp[(size_t) h + 1]);
                auto& p = peaks[(size_t) i];
                if (h == 1 || nb <= 0 || p.amp <= 2.0f * nb) p.amp = 0.0f;
                else p.amp -= nb;
            }
        }
    }

    static void fft (std::vector<std::complex<float>>& a)
    {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[i], a[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const double ang = -2.0 * 3.14159265358979 / (double) len;
            const std::complex<float> wl ((float) std::cos (ang), (float) std::sin (ang));
            for (size_t i = 0; i < n; i += len)
            {
                std::complex<float> w (1.0f, 0.0f);
                for (size_t j = 0; j < len / 2; ++j)
                {
                    const auto u = a[i + j], v = a[i + j + len / 2] * w;
                    a[i + j] = u + v;
                    a[i + j + len / 2] = u - v;
                    w *= wl;
                }
            }
        }
    }
};
} // namespace chords
