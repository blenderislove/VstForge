// The guitar-to-synth pedals: Bit Crusher, Ring Mod, Freeze, Guitar Synth (one note and chords).
// Each check measures the sound: levels, and the strength of single frequencies (Goertzel).
#include "../Source/PedalEngine.h"
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace pedal;
static const double SR = 48000.0;
static int fails = 0;
static void check (bool ok, const char* what, const std::string& detail = {})
{
    std::printf ("%s  %s %s\n", ok ? "ok  " : "FAIL", what, detail.c_str());
    if (! ok) ++fails;
}
static std::string db (double v) { char b[32]; std::snprintf (b, sizeof b, "%+.1f dB", v); return b; }

// a plucked note: 8 harmonics, the high ones dying first
static void pluck (std::vector<float>& x, double t0, double hz, double amp = 0.25, double tau = 1.2)
{
    for (size_t i = (size_t) (t0 * SR); i < x.size(); ++i)
    {
        const double t = (double) i / SR - t0;
        double v = 0.0;
        for (int k = 1; k <= 8; ++k) v += std::sin (2.0 * 3.14159265 * hz * k * t) / k * std::exp (-t * k * 0.8);
        x[i] += (float) (amp * v * std::exp (-t / tau) * std::min (1.0, t / 0.002));
    }
}
static double midiHz (int m) { return 440.0 * std::pow (2.0, (m - 69) / 12.0); }
// strength of one frequency over [a, b) seconds
static double tone (const std::vector<float>& x, double a, double b, double hz)
{
    const size_t i0 = (size_t) (a * SR), i1 = std::min (x.size(), (size_t) (b * SR));
    const double w = 2.0 * 3.14159265 * hz / SR, cw = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (size_t i = i0; i < i1; ++i)
    {
        const double win = 0.5 - 0.5 * std::cos (2.0 * 3.14159265 * (double) (i - i0) / (double) (i1 - i0));
        const double s0 = x[i] * win + cw * s1 - s2;
        s2 = s1; s1 = s0;
    }
    return std::sqrt (std::max (0.0, s1 * s1 + s2 * s2 - cw * s1 * s2)) / (double) (i1 - i0);
}
static double rms (const std::vector<float>& x, double a, double b)
{
    double e = 0; size_t n = 0;
    for (size_t i = (size_t) (a * SR); i < std::min (x.size(), (size_t) (b * SR)); ++i) { e += (double) x[i] * x[i]; ++n; }
    return std::sqrt (e / std::max<size_t> (1, n));
}

// ms from t0 to the end of the first output period on the new pitch at half its later level (-1 = never)
static double noteArrives (const std::vector<float>& y, double t0, double hz)
{
    const double lvl = rms (y, t0 + 0.3, t0 + 0.5);
    size_t last = 0;
    for (size_t i = (size_t) (t0 * SR); i < (size_t) ((t0 + 0.3) * SR); ++i)
        if (y[i - 1] < 0 && y[i] >= 0)
        {
            if (last && std::abs ((double) (i - last) / SR * hz - 1) < 0.03 && rms (y, (double) last / SR, (double) i / SR) > 0.5 * lvl)
                return ((double) i / SR - t0) * 1000;
            last = i;
        }
    return -1;
}

// runs one pedal over a mono signal; `on(t)` can switch it during the run
template <typename Set>
static std::vector<float> run (int type, const std::vector<float>& in, Set set, std::function<bool (double)> on = {})
{
    float p[kNumParams];
    defaultParams (p);
    p[kOnParam[type]] = 1.0f;
    set (p);
    auto mod = makeModule (type);
    mod->prepare (SR);
    std::vector<float> L = in, R = in;
    Context c;
    c.sr = SR;
    c.p = p;
    for (size_t i = 0; i < L.size(); i += 256)
    {
        if (on) p[kOnParam[type]] = on ((double) i / SR) ? 1.0f : 0.0f;
        mod->process (&L[i], &R[i], (int) std::min<size_t> (256, L.size() - i), c);
    }
    return L;
}

int main()
{
    // ---- Bit Crusher
    {
        std::vector<float> x ((size_t) (1.0 * SR));
        for (size_t i = 0; i < x.size(); ++i) x[i] = 0.3f * (float) std::sin (2.0 * 3.14159265 * 440.0 * (double) i / SR);
        const auto mild = run (mCrush, x, [] (float* p) { p[pBcBits] = 8; p[pBcRate] = 44100; p[pBcTone] = 20000; });
        const auto hard = run (mCrush, x, [] (float* p) { p[pBcBits] = 3; p[pBcRate] = 44100; p[pBcTone] = 20000; });
        const auto slow = run (mCrush, x, [] (float* p) { p[pBcBits] = 16; p[pBcRate] = 2000; p[pBcTone] = 20000; });
        const auto dry = run (mCrush, x, [] (float* p) { p[pBcMix] = 0; });
        const double level = 20 * std::log10 (rms (mild, 0.1, 1.0) / rms (x, 0.1, 1.0));
        // grit: energy that isn't the 440 Hz tone (odd harmonics of the steps; images of the slow sample rate)
        auto dirt = [&] (const std::vector<float>& y) { return tone (y, 0.1, 1.0, 1320) + tone (y, 0.1, 1.0, 2200) + tone (y, 0.1, 1.0, 1560); };
        bool same = true;
        for (size_t i = 0; i < x.size(); ++i) same = same && dry[i] == x[i];
        check (std::abs (level) < 1.5, "crusher: about the same level", db (level));
        check (dirt (hard) > 20 * dirt (mild) && tone (slow, 0.1, 1.0, 1560) > 0.003, "crusher: fewer bits = grit, lower rate = aliasing");
        check (same, "crusher: Mix 0 = the dry sound, untouched");
    }
    // ---- Ring Mod
    {
        std::vector<float> x ((size_t) (1.5 * SR));
        for (size_t i = 0; i < x.size(); ++i) x[i] = 0.3f * (float) std::sin (2.0 * 3.14159265 * 220.0 * (double) i / SR);
        const auto fixed = run (mRing, x, [] (float* p) { p[pRmFreq] = 440; p[pRmMix] = 1; });
        const double sum = tone (fixed, 0.3, 1.5, 660), diff = tone (fixed, 0.3, 1.5, 220), orig = tone (fixed, 0.3, 1.5, 440);
        check (sum > 0.05 && diff > 0.05 && orig < 0.01, "ring: 220 Hz times 440 Hz = 220 and 660, nothing at 440",
               std::to_string (sum) + " " + std::to_string (diff));
        std::vector<float> note ((size_t) (2.0 * SR));
        pluck (note, 0.05, 110.0);
        const auto follow = run (mRing, note, [] (float* p) { p[pRmCarrier] = 1; p[pRmInterval] = 2; p[pRmMix] = 1; });   // a fifth up: 165
        // 110 x 165 -> 55 and 275 (and harmonics' sums/differences); 165 itself shows only through the overtones
        check (tone (follow, 0.6, 1.8, 275) > 3 * tone (follow, 0.6, 1.8, 290), "ring: following the note (a fifth up) stays in tune");
        const double lvl = 20 * std::log10 (rms (fixed, 0.3, 1.5) / rms (x, 0.3, 1.5));
        check (std::abs (lvl) < 1.5, "ring: about the same level", db (lvl));
    }
    // ---- Freeze
    {
        std::vector<float> x ((size_t) (4.0 * SR));
        pluck (x, 0.3, midiHz (57), 0.25, 0.4);   // A3, dies in a second or so
        const auto held = run (mFreeze, x, [] (float* p) { p[pFzRise] = 50; });
        const double during = rms (x, 0.4, 0.6), after = rms (held, 2.5, 3.5);
        check (after > 0.25 * during && tone (held, 2.5, 3.5, midiHz (57)) > 4 * tone (held, 2.5, 3.5, midiHz (58)),
               "freeze (hold): the note goes on after it died, in tune", db (20 * std::log10 (after / during)));
        // switched off at 2 s: gone a Fall later
        const auto released = run (mFreeze, x, [] (float* p) { p[pFzFall] = 300; }, [] (double t) { return t < 2.0; });
        check (rms (released, 2.6, 3.5) < 0.01 * during, "freeze: switching off lets it go");
        // every note: the held sound follows the newest note
        std::vector<float> two ((size_t) (4.0 * SR));
        pluck (two, 0.3, midiHz (57), 0.25, 0.4);
        pluck (two, 1.5, midiHz (60), 0.25, 0.4);
        const auto every = run (mFreeze, two, [] (float* p) { p[pFzMode] = 1; p[pFzFall] = 100; p[pFzDry] = 0; });
        check (tone (every, 3.0, 3.8, midiHz (60)) > 3 * tone (every, 3.0, 3.8, midiHz (57)), "freeze (every note): holds the newest note");
        const auto stack = run (mFreeze, two, [] (float* p) { p[pFzMode] = 2; p[pFzDry] = 0; });
        check (tone (stack, 3.0, 3.8, midiHz (60)) > 0.002 && tone (stack, 3.0, 3.8, midiHz (57)) > 0.002, "freeze (stack): both notes held");
        // off: the guitar passes untouched
        const auto off = run (mFreeze, x, [] (float*) {}, [] (double) { return false; });
        bool same = true;
        for (size_t i = 0; i < x.size(); ++i) same = same && off[i] == x[i];
        check (same, "freeze off: untouched");
    }
    // ---- Guitar Synth: one note at a time
    {
        std::vector<float> x ((size_t) (2.0 * SR));
        pluck (x, 0.05, 110.0);
        const auto same = run (mSynth, x, [] (float* p) { p[pGsWave] = 2; p[pGsSub] = 0; p[pGsSweep] = 0; p[pGsFilter] = 3000; });
        const auto down = run (mSynth, x, [] (float* p) { p[pGsWave] = 2; p[pGsSub] = 0; p[pGsSweep] = 0; p[pGsFilter] = 3000; p[pGsOctave] = 1; });
        check (tone (same, 0.3, 1.2, 110) > 4 * tone (same, 0.3, 1.2, 220), "synth: a sine on the note played (110 Hz)");
        check (tone (down, 0.3, 1.2, 55) > 4 * tone (down, 0.3, 1.2, 110), "synth: Octave -1 plays it an octave down");
        const auto saw = run (mSynth, x, [] (float*) {});
        const double lvl = 20 * std::log10 (rms (saw, 0.1, 1.0) / rms (x, 0.1, 1.0));
        check (lvl > -6.0 && lvl < 6.0, "synth: about as loud as the guitar", db (lvl));
    }
    // ---- Guitar Synth: how soon a newly picked note sounds (it used to take 50-85 ms)
    for (auto [m, limit] : { std::pair { 40, 65.0 }, { 55, 35.0 }, { 69, 25.0 } })
    {
        std::vector<float> x ((size_t) (1.6 * SR));
        pluck (x, 0.05, midiHz (m - 5)); pluck (x, 0.8, midiHz (m));
        const auto y = run (mSynth, x, [] (float* p) { p[pGsWave] = 2; p[pGsSub] = 0; p[pGsSweep] = 0; p[pGsFilter] = 5000; p[pGsDry] = 0; });
        const double ms = noteArrives (y, 0.8, midiHz (m));
        char d[48]; std::snprintf (d, sizeof d, "%.1f ms (limit %.0f)", ms, limit);
        check (ms > 0 && ms < limit, ("synth: a new pick plays its note soon, MIDI " + std::to_string (m)).c_str(), d);
    }
    // ---- Guitar Synth: chords
    {
        std::vector<float> x ((size_t) (2.5 * SR));
        for (int m : { 48, 52, 55, 60, 64 }) pluck (x, 0.05 + 0.008 * (m - 48) / 4.0, midiHz (m), 0.12);   // C major, strummed
        const auto y = run (mSynth, x, [] (float* p) { p[pGsNotes] = 1; p[pGsWave] = 2; p[pGsSub] = 0; p[pGsSweep] = 0; p[pGsFilter] = 5000; });
        int found = 0;
        std::string line;
        for (int m : { 48, 52, 55 })
        {
            const double on = tone (y, 0.3, 1.5, midiHz (m)), off = std::max (tone (y, 0.3, 1.5, midiHz (m + 1)), tone (y, 0.3, 1.5, midiHz (m - 1)));
            line += std::to_string (m) + ":" + std::to_string ((int) (20 * std::log10 (on / std::max (1e-9, off)))) + "dB ";
            found += on > 4 * off;
        }
        double wrong = 0;
        for (int m : { 49, 50, 51, 53, 54, 56, 58 }) wrong = std::max (wrong, tone (y, 0.3, 1.5, midiHz (m)));
        check (found == 3 && wrong < 0.25 * tone (y, 0.3, 1.5, midiHz (48)), "synth chords: C, E and G each sound, notes not played don't", line);
    }
    std::printf ("synth fx: %s\n", fails == 0 ? "ALL OK" : "FAILED");
    return fails == 0 ? 0 : 1;
}
