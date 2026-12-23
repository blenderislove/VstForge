#pragma once
#include "../../common/FloatCmp.h"
// Jam: the drummer listens to you playing (a guitar sent into the Trigger input) and plays along.
//  - Ear (audio thread): how strongly something starts in every 10 ms "hop" (onset strength), low notes on their
//    own, and the level. Kept in a ring the message thread reads.
//  - analyse() (message thread): the pulse, straight or triplet, how long the bar is (4/4, 3/4, 6/8, 5/4, 7/8, 9/8,
//    5/8), the groups of an odd bar (2+2+3 ...), where the 1 is, how busy you play and where you accent.
//  - Conductor (message thread): waits until it has heard enough, says when to come in, follows tempo drift and
//    stops when you stop (silence, not a ringing chord).
//  - Lock (audio thread): keeps the groove's quarter notes on the heard grid (tempo + phase), early by the latency.
// Plain C++: no JUCE; the Ear and Lock don't allocate.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>
#include "Grooves.h"

namespace jam
{
inline constexpr int kRing = 2048;              // hops kept (~20 s)
inline constexpr double kHopSeconds = 0.01;

// ---------------------------------------------------------------- the ear (audio thread)
class Ear
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        hop = std::max (16, (int) std::lround (sr * kHopSeconds));
        const double twoPi = 6.283185307179586;
        aLow = (float) (1.0 - std::exp (-twoPi * 180.0 / sr));
        aHigh = (float) (1.0 - std::exp (-twoPi * 2000.0 / sr));
        reset();
    }
    void reset()
    {
        pos = 0;
        eAll = eLow = eHigh = 0.0f;
        lp1 = lp2 = 0.0f;
        for (auto* p : { &pAll, &pLow, &pHigh }) p->fill (-100.0f);
        hops.store (0);
        total.store (0);
    }
    int hopSize() const { return hop; }
    double sampleRate() const { return sr; }

    // from another thread: start over at the next block
    void askReset() { resetAsked.store (true); }

    // r may be null (mono)
    void process (const float* l, const float* r, int n)
    {
        if (resetAsked.exchange (false)) reset();
        for (int i = 0; i < n; ++i)
        {
            const float x = r != nullptr ? 0.5f * (l[i] + r[i]) : l[i];
            lp1 += aLow * (x - lp1);
            lp2 += aHigh * (x - lp2);
            const float hi = x - lp2;
            eAll += x * x;
            eLow += lp1 * lp1;
            eHigh += hi * hi;
            if (++pos == hop) emit();
        }
        total.store (total.load (std::memory_order_relaxed) + n, std::memory_order_release);
    }

    // the ring (message thread reads; one writer)
    std::array<std::atomic<float>, kRing> onset {}, lowOnset {}, level {};
    std::atomic<int64_t> hops { 0 };    // hops written
    std::atomic<int64_t> total { 0 };   // samples heard since reset: the clock the Lock uses
    // the middle of hop h, in samples of that clock
    double hopCentre (double h) const { return (h + 0.5) * hop; }

private:
    static float db (float e) { return 10.0f * std::log10 (e + 1e-11f); }
    void emit()
    {
        const float inv = 1.0f / (float) hop;
        const float a = db (eAll * inv), lo = db (eLow * inv), hi = db (eHigh * inv);
        // a rise against the quieter of the two hops before (an attack often spans two hops); quiet noise doesn't count
        // (from no lower than -60 dB and at most 24 dB: the first note after silence counts like any other)
        auto rise = [] (float now, const std::array<float, 2>& prev)
        {
            return std::clamp (now - std::max (-60.0f, std::min (prev[0], prev[1])), 0.0f, 24.0f);
        };
        const float gate = std::clamp ((a + 62.0f) / 20.0f, 0.0f, 1.0f);
        const float on = (rise (a, pAll) + rise (hi, pHigh) + 0.5f * rise (lo, pLow)) * gate;
        const float low = rise (lo, pLow) * gate;
        auto push = [] (std::array<float, 2>& p, float v) { p[1] = p[0]; p[0] = v; };
        push (pAll, a); push (pLow, lo); push (pHigh, hi);
        const int64_t h = hops.load (std::memory_order_relaxed);
        const size_t k = (size_t) (h % kRing);
        onset[k].store (on, std::memory_order_relaxed);
        lowOnset[k].store (low, std::memory_order_relaxed);
        level[k].store (a, std::memory_order_relaxed);
        hops.store (h + 1, std::memory_order_release);
        eAll = eLow = eHigh = 0.0f;
        pos = 0;
    }

    std::atomic<bool> resetAsked { false };
    double sr = 48000.0;
    int hop = 480, pos = 0;
    float aLow = 0.0f, aHigh = 0.0f, lp1 = 0.0f, lp2 = 0.0f;
    float eAll = 0.0f, eLow = 0.0f, eHigh = 0.0f;
    std::array<float, 2> pAll {}, pLow {}, pHigh {};
};

// what the message thread copies out of the ring
struct Heard
{
    std::vector<float> on, low, lvl;   // oldest first
    int64_t first = 0;                 // absolute hop index of on[0]
    int size() const { return (int) on.size(); }
};
inline Heard read (const Ear& ear, int maxHops = 1400)
{
    Heard h;
    const int64_t end = ear.hops.load (std::memory_order_acquire);
    const int n = (int) std::min<int64_t> ({ end, (int64_t) maxHops, (int64_t) kRing - 8 });
    h.first = end - n;
    h.on.resize ((size_t) n); h.low.resize ((size_t) n); h.lvl.resize ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const size_t k = (size_t) ((h.first + i) % kRing);
        h.on[(size_t) i] = ear.onset[k].load (std::memory_order_relaxed);
        h.low[(size_t) i] = ear.lowOnset[k].load (std::memory_order_relaxed);
        h.lvl[(size_t) i] = ear.level[k].load (std::memory_order_relaxed);
    }
    return h;
}

// ---------------------------------------------------------------- what it hears (message thread)
struct Reading
{
    bool heard = false;            // a steady pulse in what was played
    double tatumHops = 0.0;        // the fastest steady pulse (an eighth, or a triplet eighth), in hops
    bool triplet = false;          // the beat splits in three
    int barTatums = 8;             // the bar in tatums
    int quarterTatums = 2;         // tatums per quarter note (2 straight, 3 triplet; 6/8 = 2)
    int num = 4, den = 4;
    const char* groups = nullptr;  // odd bars: the groups in eighths ("223")
    double downbeatHop = 0.0;      // a 1 (absolute hop index, fractional)
    float confidence = 0.0f;       // how clearly the pulse shows (1 = none, 2+ = clear)
    float busy = 0.0f;             // notes per quarter lately
    std::vector<double> accents;   // strong notes, quarters from the 1 (within a bar)
    double quarterHops() const { return tatumHops * quarterTatums; }
    double barQuarters() const { return (double) barTatums / quarterTatums; }
    double bpm() const { return quarterHops() > 0.0 ? 60.0 / (quarterHops() * kHopSeconds) : 0.0; }
    bool sameMeter (const Reading& o) const { return num == o.num && den == o.den && triplet == o.triplet; }
};

namespace detail
{
inline float at (const std::vector<float>& v, double p)
{
    if (p < 0.0) return 0.0f;
    const int i = (int) p;
    if (i + 1 >= (int) v.size()) return i < (int) v.size() ? v[(size_t) i] : 0.0f;
    const float f = (float) (p - i);
    return v[(size_t) i] * (1.0f - f) + v[(size_t) i + 1] * f;
}
// the strength on a grid of period T starting at phase ph, over [from, to)
inline float comb (const std::vector<float>& x, double T, double ph, int from, int to)
{
    float s = 0.0f;
    int n = 0;
    double p = ph;
    while (p < from) p += T;
    for (; p < to - 1; p += T) { s += std::max (x[(size_t) p], at (x, p)); ++n; }   // a hop's width of slack
    return n > 0 ? s / (float) n : 0.0f;
}
inline float percentile (std::vector<float> v, float q)
{
    if (v.empty()) return 0.0f;
    const size_t k = std::min (v.size() - 1, (size_t) (q * (float) (v.size() - 1)));
    std::nth_element (v.begin(), v.begin() + (long) k, v.end());
    return v[k];
}
} // namespace detail

// the level you play at (loud hops), and whether the last `hops` were quiet against it
inline float playingLevel (const Heard& h) { return detail::percentile (h.lvl, 0.9f); }
inline bool activeHop (float lvl, float playing) { return lvl > std::max (-56.0f, playing - 26.0f); }
inline bool silentFor (const Heard& h, int hops)
{
    if (h.size() < hops) return false;
    const float pl = playingLevel (h);
    for (int i = h.size() - hops; i < h.size(); ++i)
        if (activeHop (h.lvl[(size_t) i], pl)) return false;
    return true;
}
// hops since you started playing again (the last silence of 0.25 s or more), up to all of them
inline int playedFor (const Heard& h)
{
    const float pl = playingLevel (h);
    int quiet = 0;
    for (int i = h.size() - 1; i >= 0; --i)
    {
        quiet = activeHop (h.lvl[(size_t) i], pl) ? 0 : quiet + 1;
        if (quiet >= 25) return h.size() - 1 - i - quiet + 1;
    }
    return h.size();
}

// no new note for the last `hops` (a chord left ringing counts as stopping)
inline bool noNotesFor (const Heard& h, int hops)
{
    if (h.size() < hops + 50) return false;
    const float thr = 0.3f * detail::percentile (h.on, 0.97f);
    for (int i = h.size() - hops; i < h.size(); ++i)
        if (h.on[(size_t) i] > thr && thr > 0.0f) return false;
    return true;
}

// tempoHint > 0: a tempo heard before (quarter bpm): pulses near it are preferred (after a pause).
// keepDownbeat >= 0: the 1 already followed (absolute hop) in a bar of keepBar tatums: while the bar is heard the
// same, it stays where it is.
inline Reading analyse (const Heard& h, double tempoHint = 0.0, double keepDownbeat = -1.0, int keepBar = 0)
{
    using namespace detail;
    Reading r;
    const int n = h.size();
    const int played = playedFor (h);
    const int from = n - std::min (played, 1200);   // the last stretch of playing, at most 12 s
    if (n - from < 150) return r;
    const std::vector<float> x (h.on.begin() + from, h.on.end());
    const std::vector<float> lo (h.low.begin() + from, h.low.end());
    const int N = (int) x.size();

    // autocorrelation of the onset strength (normalised)
    double mean = 0.0;
    for (float v : x) mean += v;
    mean /= N;
    const int maxLag = std::min (N - 60, 460);
    if (maxLag < 60) return r;
    std::vector<float> ac ((size_t) maxLag + 1, 0.0f);
    for (int L = 0; L <= maxLag; ++L)
    {
        double s = 0.0;
        for (int i = L; i < N; ++i) s += (x[(size_t) i] - mean) * (x[(size_t) (i - L)] - mean);
        ac[(size_t) L] = (float) (s / (N - L));
    }
    if (ac[0] <= 1e-9f) return r;
    for (auto& v : ac) v /= ac[0];
    auto acAt = [&] (double L) { return L <= maxLag ? at (ac, L) : 0.0f; };

    // the beat: 55..210 bpm, a tempo prior around 115 (or the tempo heard before), helped by the bar above it
    double best = 0.0, bestL = 0.0;
    for (double L = 28.0; L <= 110.0; L += 0.25)
    {
        const double bpm = 60.0 / (L * kHopSeconds);
        const double centre = tempoHint > 0.0 ? tempoHint : 110.0, width = tempoHint > 0.0 ? 0.25 : 0.6;
        const double prior = std::exp (-0.5 * std::pow (std::log2 (bpm / centre) / width, 2.0));
        const double s = (acAt (L) + 0.5 * acAt (2.0 * L) + 0.25 * acAt (4.0 * L)) * prior;
        if (s > best) { best = s; bestL = L; }
    }
    if (bestL <= 0.0) return r;
    const double P = bestL;

    // where the beat falls, then does it split in two or three: that gives the tatum (the fastest steady pulse)
    double ph = 0.0;
    float phBest = -1.0f;
    for (double p = 0.0; p < P; p += 0.5)
        if (const float c = comb (x, P, p, 0, N); c > phBest) { phBest = c; ph = p; }
    const float half = comb (x, P, ph + P / 2.0, 0, N);
    const float thirds = 0.5f * (comb (x, P, ph + P / 3.0, 0, N) + comb (x, P, ph + 2.0 * P / 3.0, 0, N));
    const int sub = thirds > 1.3f * half && thirds > 0.22f * phBest ? 3 : 2;

    // the tatum fine-tuned for the sharpest grid over a stretch [a, N)
    auto tune = [&] (double T0, double ph0, int a, double span, double& T, double& phase)
    {
        float bestC = -1.0f;
        T = T0; phase = std::fmod (ph0, T0);
        for (double t = T0 * (1.0 - span); t <= T0 * (1.0 + span); t += T0 * 0.0025)
            for (double p = 0.0; p < t; p += 0.25)
                if (const float c = comb (x, t, a + p, a, N); c > bestC) { bestC = c; T = t; phase = a + p; }
        return bestC;
    };
    double T = 0.0, phT = 0.0;
    {
        const float bestC = tune (P / sub, ph, 0, 0.03, T, phT);
        float avg = 0.0f;
        int k = 0;
        for (double p = 0.0; p < T; p += 0.5, ++k) avg += comb (x, T, p, 0, N);
        r.confidence = avg > 0.0f ? bestC / (avg / (float) k) : 0.0f;
    }

    // nothing on every other tatum: the pulse is twice as slow (an eighth-note riff heard as sixteenths)
    {
        const float a = comb (x, 2.0 * T, phT, 0, N), b = comb (x, 2.0 * T, phT + T, 0, N);
        if (std::min (a, b) < 0.2f * std::max (a, b))
        {
            if (b > a) phT += T;
            T *= 2.0;
        }
    }

    // the strength on each tatum (with the low notes counted twice), mean removed
    std::vector<float> st;
    for (double p = phT; p < N - 1; p += T)
    {
        const int i = (int) std::lround (p);
        float v = 0.0f, l = 0.0f;
        for (int d = -1; d <= 1; ++d)
            if (i + d >= 0 && i + d < N) { v = std::max (v, x[(size_t) (i + d)]); l = std::max (l, lo[(size_t) (i + d)]); }
        st.push_back (v + 2.0f * l);
    }
    const int S = (int) st.size();
    if (S < 12) return r;
    {
        float m = 0.0f;
        for (float v : st) m += v;
        m /= (float) S;
        for (auto& v : st) v -= m;
    }
    // how alike the strengths are k tatums apart (-1..1)
    auto corr = [&] (int k)
    {
        double sxy = 0.0, sxx = 0.0, syy = 0.0;
        for (int i = k; i < S; ++i) { sxy += st[(size_t) i] * st[(size_t) (i - k)]; sxx += st[(size_t) i] * st[(size_t) i]; syy += st[(size_t) (i - k)] * st[(size_t) (i - k)]; }
        return (S - k >= 6 && sxx > 0.0 && syy > 0.0) ? sxy / std::sqrt (sxx * syy) : -1.0;
    };
    // do the strengths come in groups of two or three tatums (straight / triplet-ish)
    auto grouped = [&] (int g)
    {
        std::vector<double> sum ((size_t) g, 0.0);
        std::vector<int> cnt ((size_t) g, 0);
        for (int i = 0; i < S; ++i) { sum[(size_t) (i % g)] += st[(size_t) i]; ++cnt[(size_t) (i % g)]; }
        double top = 0.0;
        for (int o = 0; o < g; ++o)   // the phase of the groups doesn't matter: the spread of the bins does
            top = std::max (top, std::abs (sum[(size_t) o] / std::max (1, cnt[(size_t) o])));
        return top;
    };
    const bool threes = grouped (3) > 1.25 * grouped (2);

    // the bar: the repeat (in tatums) that shows strongest (a riff may repeat every two bars); 6 and 12 are one
    // family, sorted out below with 9 by how the notes group
    struct Cand { int k; double weight; };
    const Cand cands[] { { 8, 1.1 }, { 6, 1.05 }, { 10, 0.97 }, { 7, 1.0 }, { 9, 0.97 }, { 5, 0.9 } };
    double barBest = -1e9;
    int k0 = 8;
    for (const auto& c : cands)
    {
        // a riff that repeats every two bars helps, but only with its own bar (a 4-beat riff also repeats at 12)
        const double c1 = corr (c.k), c2 = corr (2 * c.k);
        const double sc = ((c2 > -1.0 ? 0.5 * (c1 + c2) : c1) + 0.3) * c.weight;
        if (sc > barBest) { barBest = sc; k0 = c.k; }
    }
    const double dottedBpm = 60.0 / (3.0 * T * kHopSeconds);
    r.barTatums = k0; r.num = 4; r.den = 4; r.quarterTatums = 2; r.triplet = false;
    if (k0 == 6)
    {
        if (! threes) { r.num = 3; r.den = 4; }                                    // 3/4 (or 6/8: the accents say, below)
        else if (dottedBpm < 88.0) { r.num = 6; r.den = 8; }                      // a slow 6/8
        else { r.barTatums = 12; r.quarterTatums = 3; r.triplet = true; }         // a shuffle / 12/8 feel in 4
    }
    else if (k0 == 8) {}
    else if (k0 == 10) { r.num = 5; r.den = 4; }
    else { r.num = k0; r.den = 8; }
    const int K = r.barTatums;

    // where the 1 is: the one already followed; else where you started playing (the first note after a silence is
    // nearly always a 1); else the tatum of the bar with the strongest (low) notes
    std::vector<float> strength ((size_t) K, 0.0f);
    for (int i = 0; i < S; ++i) strength[(size_t) (i % K)] += st[(size_t) i];
    int one = (int) (std::max_element (strength.begin(), strength.end()) - strength.begin());
    auto tatumOf = [&] (double hop) { return (int) (((long long) std::lround ((hop - phT) / T) % K + K) % K); };
    if (keepDownbeat >= 0.0 && keepBar == K)
        one = tatumOf (keepDownbeat - (double) (h.first + from));
    else if (played < h.size() - 1 && played <= 1200)
    {
        const float thr = 0.3f * percentile (x, 0.97f);
        for (int i = 0; i < N; ++i)
            if (x[(size_t) i] > thr) { one = tatumOf (i); break; }
    }
    auto pos = [&] (int j) { return strength[(size_t) ((one + j) % K)]; };
    // 3/4 or 6/8 with straight eighths: 6/8 leans on 1 and 4, 3/4 on 1, 3 and 5
    if (! threes && K == 6 && pos (3) > 1.15f * std::max (pos (2), pos (4))) { r.num = 6; r.den = 8; }
    // the groups of an odd bar
    if (K == 7) r.groups = pos (3) + pos (5) > pos (2) + pos (4) ? "322" : "223";
    // 9: 3 + 3 + 3 = a 3/4 with triplets, else 9/8 (2 + 2 + 2 + 3)
    if (K == 9 && threes && pos (3) + pos (6) > 1.15f * (pos (2) + pos (4)))
    {
        r.num = 3; r.den = 4; r.quarterTatums = 3; r.triplet = true;
    }
    else if (K == 9) r.groups = "2223";
#ifdef JAM_DEBUG
    std::printf ("  K %d one %d strengths:", K, one); for (float v : strength) std::printf (" %.1f", v); std::printf ("\n");
#endif
    if (K == 5) r.groups = "23";

    // the grid for the drums from the last few seconds only (you may be drifting): the tatum, and the last 1 on it
    double dbLong = phT + one * T;
    while (dbLong + K * T < N) dbLong += K * T;
    double Ts = T, phS = phT;
    const int recent = std::max (0, N - (int) std::max (350.0, 2.0 * K * T));
    tune (T, phT, recent, 0.02, Ts, phS);
    double db = phS + std::round ((dbLong - phS) / Ts) * Ts;
    while (db + K * Ts < N) db += K * Ts;
    while (db >= N) db -= K * Ts;
    r.tatumHops = Ts;
    r.downbeatHop = (double) (h.first + from) + db;

    // how busy: notes per quarter over the last two bars
    T = Ts;
    {
        const float thr = 0.3f * percentile (x, 0.97f);
        const int span = (int) std::min<double> (N - 2, 2.0 * K * T);
        int notes = 0;
        std::vector<double> peaks;
        for (int i = N - span; i < N - 1; ++i)
            if (i > 0 && x[(size_t) i] > thr && x[(size_t) i] > x[(size_t) i - 1] && x[(size_t) i] >= x[(size_t) i + 1])
            {
                ++notes;
                peaks.push_back (i);
            }
        r.busy = (float) notes / (float) std::max (0.5, span / (T * r.quarterTatums));
        // the strong ones, on the tatum grid, as quarters from the 1
        float top = 0.0f;
        for (double p : peaks) top = std::max (top, x[(size_t) p]);
        for (double p : peaks)
            if (x[(size_t) p] > 0.6f * top)
            {
                const double tat = std::fmod (std::round ((p - db) / T) + 1000.0 * K, (double) K);
                const double q = tat / r.quarterTatums;
                if (std::none_of (r.accents.begin(), r.accents.end(), [q] (double a) { return std::abs (a - q) < 1e-6; }))
                    r.accents.push_back (q);
            }
        std::sort (r.accents.begin(), r.accents.end());
    }
    r.heard = r.confidence > 1.5f && N >= 2.0 * T * std::min (K, 8);
    return r;
}

// ---------------------------------------------------------------- what you played on a grid you were counted in to
// The tempo and the 1 are known (count-in): where you accent and how busy you play in [fromSample, toSample) of the
// Ear's clock. quarterSamples / downbeatSample = the grid; stepQ = the steps accents snap to (0.25 = 16ths, 1/3 triplets).
struct Feel
{
    std::vector<double> accents;   // quarters from the 1 (within a bar)
    float busy = 0.0f;             // notes per quarter
    int notes = 0;
};
inline Feel feelOnGrid (const Heard& h, double hopSamples, double quarterSamples, double downbeatSample, double barQuarters,
                        double fromSample, double toSample, double stepQ, double lagHops = 0.5)
{
    Feel f;
    if (h.size() < 8 || quarterSamples <= 0.0 || hopSamples <= 0.0) return f;
    const float thr = std::max (0.5f, 0.3f * detail::percentile (h.on, 0.97f));
    const int steps = std::max (1, (int) std::lround (barQuarters / stepQ));
    std::vector<float> sum ((size_t) steps, 0.0f);
    for (int i = 1; i + 1 < h.size(); ++i)
    {
        const float v = h.on[(size_t) i];
        if (! (v > thr && v > h.on[(size_t) i - 1] && v >= h.on[(size_t) i + 1])) continue;
        // one note = the biggest rise within +-60 ms (a strum and its ringing make several small ones)
        bool biggest = true;
        for (int j = std::max (0, i - 6); j <= std::min (h.size() - 1, i + 6) && biggest; ++j)
            if (j != i && (h.on[(size_t) j] > v || (h.on[(size_t) j] >= v && j < i))) biggest = false;
        if (! biggest) continue;
        const double t = ((double) (h.first + i) - lagHops + 0.5) * hopSamples;
        if (t < fromSample || t >= toSample) continue;
        ++f.notes;
        double q = std::fmod ((t - downbeatSample) / quarterSamples, barQuarters);
        if (q < 0.0) q += barQuarters;
        const int st = (int) std::lround (q / stepQ) % steps;
        sum[(size_t) st] += v + 0.5f * h.low[(size_t) i];   // the low string counts more: chugs, root notes
    }
    const double quarters = (toSample - fromSample) / quarterSamples;
    f.busy = (float) (f.notes / std::max (0.5, quarters));
    const float top = *std::max_element (sum.begin(), sum.end());
#ifdef JAM_DEBUG
    std::printf ("  feel %d notes:", f.notes); for (float v : sum) std::printf (" %.0f", v); std::printf ("\n");
#endif
    if (top > 0.0f)
        for (int st = 0; st < steps; ++st)
            if (sum[(size_t) st] > 0.45f * top) f.accents.push_back (st * stepQ);
    return f;
}
// the newest note start (absolute hop), or -1
inline double lastNoteHop (const Heard& h, int withinHops)
{
    const float thr = std::max (0.5f, 0.3f * detail::percentile (h.on, 0.97f));
    for (int i = h.size() - 2; i >= std::max (1, h.size() - withinHops); --i)
        if (h.on[(size_t) i] > thr && h.on[(size_t) i] > h.on[(size_t) i - 1] && h.on[(size_t) i] >= h.on[(size_t) i + 1])
            return (double) (h.first + i);
    return -1.0;
}

// ---------------------------------------------------------------- the grid the drums follow (message -> audio thread)
struct Grid
{
    double quarter = 0.0;    // samples per quarter note
    double downbeat = 0.0;   // a 1, in the Ear's sample clock
    double barQuarters = 4.0;
    bool valid() const { return quarter > 0.0; }
};
class SharedGrid
{
public:
    void write (const Grid& g)   // one writer
    {
        ver.fetch_add (1, std::memory_order_acq_rel);
        q.store (g.quarter, std::memory_order_relaxed);
        db.store (g.downbeat, std::memory_order_relaxed);
        bar.store (g.barQuarters, std::memory_order_relaxed);
        ver.fetch_add (1, std::memory_order_acq_rel);
    }
    bool read (Grid& g) const
    {
        const uint32_t a = ver.load (std::memory_order_acquire);
        if (a & 1u) return false;
        g.quarter = q.load (std::memory_order_relaxed);
        g.downbeat = db.load (std::memory_order_relaxed);
        g.barQuarters = bar.load (std::memory_order_relaxed);
        return ver.load (std::memory_order_acquire) == a;
    }
private:
    std::atomic<uint32_t> ver { 0 };
    std::atomic<double> q { 0.0 }, db { 0.0 }, bar { 4.0 };
};

// ---------------------------------------------------------------- the conductor (message thread)
class Conductor
{
public:
    enum class State { off, waiting, playing, paused };
    struct Step
    {
        bool start = false, stop = false;   // come in at the next 1 / stop now
        bool newMeter = false;              // what you play changed bar: a new groove (start says when)
        bool grid = false;                  // publish `heard`'s grid
        Reading heard;
    };
    State state = State::off;
    Reading now;            // the last reading used
    double tempo = 0.0;     // the tempo followed (quarter bpm), kept through pauses
    int stopBars = 2;       // bars without a note (and silence) before the drums stop; 0 = never

    void listen (bool on) { state = on ? State::waiting : State::off; steady = 0; if (! on) tempo = 0.0; }

    // ~30 times a second
    Step step (const Heard& h)
    {
        Step s;
        if (state == State::off) return s;
        // you stopped = no new note for stopBars bars and half a second of silence (a pause inside a riff, or a chord
        // left ringing, is not stopping); 0 = never stop by itself
        const bool quiet = silentFor (h, 30);
        if (state == State::playing && stopBars > 0
            && noNotesFor (h, (int) std::max (100.0, stopBars * now.barTatums * now.tatumHops)) && silentFor (h, 50))
        {
            state = State::paused;
            s.stop = true;
            steady = 0;
            return s;
        }
        if (quiet) { if (state != State::playing) steady = 0; return s; }   // a rest: keep going, don't re-read
        auto r = analyse (h, tempo, state == State::playing ? now.downbeatHop : -1.0, now.barTatums);
        if (! r.heard) { steady = 0; return s; }
        const bool same = last.heard && last.sameMeter (r) && std::abs (r.bpm() / last.bpm() - 1.0) < 0.03;
        steady = same ? steady + 1 : 0;
        last = r;
        if (state == State::waiting || state == State::paused)
        {
            // enough heard: two bars and 3.5 s (a bar after a pause, when the tempo is known), the reading steady
            const double bar = r.barTatums * r.tatumHops;
            const double need = state == State::paused ? bar : std::max (2.0 * bar, 350.0);
            if (steady >= 16 && playedFor (h) >= need)
            {
                s.newMeter = ! now.heard || ! now.sameMeter (r);
                now = r;
                tempo = r.bpm();
                s.start = s.grid = true;
                s.heard = r;
                state = State::playing;
            }
            return s;
        }
        // playing: follow the tempo (gently), or change bar when you clearly do
        if (! r.sameMeter (now))
        {
            meterChange = r.sameMeter (pendingMeter) ? meterChange + 1 : 1;
            pendingMeter = r;
            if (meterChange >= 30)   // a second of the new bar
            {
                now = r;
                tempo = r.bpm();
                s.newMeter = s.start = s.grid = true;
                s.heard = r;
                meterChange = 0;
            }
            return s;
        }
        meterChange = 0;
        if (steady >= 3)
        {
            tempo = tempo * 0.5 + r.bpm() * 0.5;
            now = r;
            s.grid = true;
            s.heard = r;
        }
        return s;
    }

private:
    Reading last, pendingMeter;
    int steady = 0, meterChange = 0;
};

// a reading as the grid the drums follow; lagHops = how late the ear marks an attack (measured in jamtest)
inline Grid gridOf (const Reading& r, const Ear& ear, double lagHops = 0.5)
{
    Grid g;
    g.quarter = r.quarterHops() * ear.hopSize();
    g.downbeat = ear.hopCentre (r.downbeatHop - lagHops);
    g.barQuarters = r.barQuarters();
    return g;
}

// ---------------------------------------------------------------- the lock (audio thread)
// Where the groove should be (in quarters) against where it is: the player's speed for this block, or a jump.
struct Lock
{
    // seqQ = where the groove is (quarters), seqBpm its written tempo, at sample `now` of the Ear's clock.
    // early = samples the drums are played ahead (round-trip latency). Returns the speed; jumpQ != 0 = jump by that.
    static double rate (const Grid& g, double now, double early, double seqQ, double seqBpm, double sr, double& jumpQ)
    {
        jumpQ = 0.0;
        if (! g.valid() || seqBpm <= 0.0) return 1.0;
        const double target = (now + early - g.downbeat) / g.quarter;
        double err = std::fmod (target - seqQ, g.barQuarters);
        if (err < 0.0) err += g.barQuarters;
        if (err > 0.5 * g.barQuarters) err -= g.barQuarters;
        const double base = (60.0 / seqBpm * sr) / g.quarter;
        if (std::abs (err) > 0.4) { jumpQ = err; return base; }
        return base * std::clamp (1.0 + 0.5 * err, 0.9, 1.1);   // half the error gone each quarter
    }
    // the next 1 at or after sample `now` (with the drums `early`), as samples from now
    static double untilDownbeat (const Grid& g, double now, double early)
    {
        const double bar = g.quarter * g.barQuarters;
        const double k = std::ceil ((now + early - g.downbeat) / bar - 1e-9);
        return g.downbeat + k * bar - early - now;
    }
};

// ---------------------------------------------------------------- the jam's part of the audio thread
// Around the groove player: comes in on the next 1, keeps the groove on the grid, stops when told.
class Drive
{
public:
    SharedGrid grid;                                            // message thread writes
    std::atomic<const perc::GrooveSeq*> startSeq { nullptr };  // message thread: come in with this at the next 1
    std::atomic<bool> stopNow { false };
    std::atomic<double> early { 0.0 };                          // samples the drums play ahead (latency)
    std::atomic<bool> running { false };                        // the jam's groove is playing
    // count-in: start this now (the tempo is yours, set before), and the grid with its 1 here; countStart = the
    // Ear's clock where the drums started (-1 until then)
    std::atomic<const perc::GrooveSeq*> countSeq { nullptr };
    std::atomic<double> countQuarter { 0.0 }, countBarQuarters { 4.0 }, countStart { -1.0 };

    // before player.collect(); now = the Ear's clock at the start of this block (after it heard this block)
    void process (perc::GroovePlayer& player, double now, int n, double sr)
    {
        if (stopNow.exchange (false))
        {
            pending = nullptr;
            if (running.load()) player.stop();
            running.store (false);
        }
        if (const auto* s = startSeq.exchange (nullptr)) pending = s;
        Grid g;
        if (grid.read (g)) lastGrid = g;
        if (const auto* c = countSeq.exchange (nullptr))
        {
            // counted in: the drums start at this block; what you play comes back `early` later on the Ear's clock
            lastGrid.quarter = countQuarter.load();
            lastGrid.barQuarters = countBarQuarters.load();
            lastGrid.downbeat = now + early.load();
            grid.write (lastGrid);   // (the session doesn't write the grid while it counts you in)
            pending = nullptr;
            player.setLoop (true);
            player.setRate ((60.0 / c->bpm * sr) / lastGrid.quarter);
            player.play (c, 0.0);
            running.store (true);
            startedAt = true;
            countStart.store (now);
            return;
        }
        g = lastGrid;
        if (! g.valid()) return;
        const double e = early.load();
        if (pending != nullptr)
        {
            const double rate0 = (60.0 / pending->bpm * sr) / g.quarter;
            const double o = Lock::untilDownbeat (g, now, e);
            if (o < n)
            {
                player.setLoop (true);
                player.setRate (rate0);
                player.play (pending, -std::max (0.0, o) / sr * rate0);
                pending = nullptr;
                running.store (true);
                startedAt = true;
            }
            return;
        }
        if (! running.load()) return;
        const auto* seq = player.audioSeq();
        if (seq == nullptr)
        {
            if (! startedAt) running.store (false);   // stopped from elsewhere
            return;
        }
        startedAt = false;
        double jumpQ = 0.0;
        const double secPerQ = 60.0 / seq->bpm;
        const double r = Lock::rate (g, now, e, player.timeNow() / secPerQ, seq->bpm, sr, jumpQ);
        player.setRate (r);
        if (! fcmp::isZero (jumpQ) && seq->length > 0.0)
        {
            double t = std::fmod (player.timeNow() + jumpQ * secPerQ, seq->length);
            if (t < 0.0) t += seq->length;
            player.seek (t);
        }
    }

private:
    const perc::GrooveSeq* pending = nullptr;
    Grid lastGrid;
    bool startedAt = false;   // play() asked; the player takes it in its next collect()
};
} // namespace jam
