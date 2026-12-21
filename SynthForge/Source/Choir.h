#pragma once
// Choir: six singers per note, each a small source-filter voice. No samples.
//
// Source: a glottal pulse (Rosenberg-style flow derivative: smooth opening, quicker closing, a sharp closure that is
// band-limited with polyBLEP), not a saw: its spectrum has the voice's own low "glottal formant" and a -12 dB/oct
// fall. Louder or brighter = a quicker closure (more upper harmonics); breath noise puffs while the cords are open.
// Filter: five formants in cascade (an all-pole vocal tract, Klatt-style, unity gain at DC) from measured vowel
// formants (F1-F5 + bandwidths) of bass, tenor, alto and soprano, chosen by the note (bass for low keys, soprano for
// high), morphing between neighbours; each singer's tract is a few % longer or shorter. The Vowel knob morphs
// Ooh > Oh > Aah > Eh > Ee. High notes raise F1 above the pitch, as trained singers do.
// Ensemble: every singer has its own pitch offset, a slow random-walk drift, small cycle-to-cycle jitter, vibrato
// with its own rate and depth that comes in late, its own entry time and swell, and a scoop up into the pitch.
// Each singer has a place in the stereo field (Width).
#include "Models.h"

namespace synth
{
struct ChoirVoice
{
    static constexpr int kSingers = 6;
    static constexpr int kFormants = 5;
    static constexpr int kVowels = 5;
    static constexpr int kTypes = 4;   // bass, tenor, alto, soprano
    struct Vowel { float f[kFormants], bw[kFormants]; };
    // formant frequencies and bandwidths (Hz) of sung vowels, per voice type (the classic singing-synthesis tables)
    static constexpr Vowel kTable[kTypes][kVowels] {
        {   // bass
            { { 350,  600, 2400, 2675, 2950 }, { 40,  80, 100, 120, 120 } },   // Ooh
            { { 400,  750, 2400, 2600, 2900 }, { 40,  80, 100, 120, 120 } },   // Oh
            { { 600, 1040, 2250, 2450, 2750 }, { 60,  70, 110, 120, 130 } },   // Aah
            { { 400, 1620, 2400, 2800, 3100 }, { 40,  80, 100, 120, 120 } },   // Eh
            { { 250, 1750, 2600, 3050, 3340 }, { 60,  90, 100, 120, 120 } },   // Ee
        },
        {   // tenor
            { { 350,  600, 2700, 2900, 3300 }, { 40,  60, 100, 120, 120 } },
            { { 400,  800, 2600, 2800, 3000 }, { 40,  80, 100, 120, 120 } },
            { { 650, 1080, 2650, 2900, 3250 }, { 80,  90, 120, 130, 140 } },
            { { 400, 1700, 2600, 3200, 3580 }, { 70,  80, 100, 120, 120 } },
            { { 290, 1870, 2800, 3250, 3540 }, { 40,  90, 100, 120, 120 } },
        },
        {   // alto
            { { 325,  700, 2530, 3500, 4950 }, { 50,  60, 170, 180, 200 } },
            { { 450,  800, 2830, 3500, 4950 }, { 70,  80, 100, 130, 135 } },
            { { 800, 1150, 2800, 3500, 4950 }, { 80,  90, 120, 130, 140 } },
            { { 400, 1600, 2700, 3300, 4950 }, { 60,  80, 120, 150, 200 } },
            { { 350, 1700, 2700, 3700, 4950 }, { 50, 100, 120, 150, 200 } },
        },
        {   // soprano
            { { 325,  700, 2700, 3800, 4950 }, { 50,  60, 170, 180, 200 } },
            { { 450,  800, 2830, 3800, 4950 }, { 70,  80, 100, 130, 135 } },
            { { 800, 1150, 2900, 3900, 4950 }, { 80,  90, 120, 130, 140 } },
            { { 350, 2000, 2800, 3600, 4950 }, { 60, 100, 120, 150, 200 } },
            { { 270, 2140, 2950, 3900, 4950 }, { 60,  90, 100, 120, 120 } },
        },
    };

    // one singer
    struct Singer
    {
        float phase = 0.0f, inc = 0.0f;
        float detune = 0.0f, drift = 0.0f, driftVel = 0.0f, jit = 0.0f;
        float vibPhase = 0.0f, vibRate = 5.0f, vibDepth = 1.0f, vibDelay = 0.3f;
        float delay = 0.0f, scoop = 0.0f, swell = 0.1f, amp = 0.0f, shimmer = 0.0f;
        float tract = 1.0f, pan = 0.0f, gl = 0.7f, gr = 0.7f;
        OnePole tilt, breathHp;
        float a[kFormants] {}, b[kFormants] {}, c[kFormants] {}, y1[kFormants] {}, y2[kFormants] {};
    };

    Singer sing[kSingers];
    float f0 = 261.6f, note = 60.0f, velocity = 0.8f, age = 0.0f;
    Smoothed levelSm;
    Rng rng;

    // polyBLEP residual for a unit upward step (t = phase since the step, dt = phase step)
    static float blep (float t, float dt)
    {
        if (t < dt)        { t /= dt; return 0.5f * (t + t - t * t - 1.0f); }
        if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return 0.5f * (t * t + t + t + 1.0f); }
        return 0.0f;
    }
    // sin (pi x) for x in 0..1 (Bhaskara: within 0.002, plenty for a vocal-cord pulse)
    static float halfSine (float x)
    {
        const float p = x * (1.0f - x);
        return 16.0f * p / (5.0f - 4.0f * p);
    }

    // sum over harmonics (weighted 1/h^2) of the cascade's power gain: used to even out the vowels' loudness
    static float tractPower (const float* ff, const float* fb, float hz, float sr)
    {
        float rb[kFormants], rc[kFormants];
        for (int f = 0; f < kFormants; ++f)
        {
            const float rr = std::exp (-kPi * fb[f] / sr);
            rb[f] = 2.0f * rr * std::cos (kTwoPi * std::min (ff[f], 0.45f * sr) / sr);
            rc[f] = -rr * rr;
        }
        const float w0 = kTwoPi * hz / sr;
        const int nh = std::clamp ((int) (5000.0f / hz), 1, 40);
        float sum = 0.0f;
        for (int h = 1; h <= nh; ++h)
        {
            const float w = w0 * (float) h;
            const float c1 = std::cos (w), s1 = std::sin (w), c2 = std::cos (2.0f * w), s2 = std::sin (2.0f * w);
            float g = 1.0f;
            for (int f = 0; f < kFormants; ++f)
            {
                const float a = 1.0f - rb[f] - rc[f];
                const float re = 1.0f - rb[f] * c1 - rc[f] * c2, im = rb[f] * s1 + rc[f] * s2;
                g *= a * a / std::max (1.0e-12f, re * re + im * im);
            }
            sum += g / (float) (h * h);
        }
        return std::max (sum, 1.0e-6f);
    }

    void start (const NoteStart& s)
    {
        rng.seed (s.seed);
        note = (float) s.note;
        f0 = noteToHz (note);
        velocity = s.velocity;
        age = 0.0f;
        static const float spread[kSingers] { -1.0f, 0.15f, 0.85f, -0.5f, 0.6f, -0.15f };
        static const float place[kSingers] { -0.9f, -0.55f, -0.2f, 0.2f, 0.55f, 0.9f };
        for (int i = 0; i < kSingers; ++i)
        {
            auto& g = sing[i];
            g.detune = spread[i] + 0.25f * rng.bipolar();
            g.pan = place[i];
            g.drift = 0.6f * rng.bipolar();
            g.driftVel = 0.0f;
            g.jit = 0.0f;
            g.phase = rng.unipolar();
            g.vibPhase = rng.unipolar();
            g.vibRate = 4.6f + 1.2f * rng.unipolar();
            g.vibDepth = 0.65f + 0.7f * rng.unipolar();
            g.vibDelay = 0.2f + 0.4f * rng.unipolar();
            g.delay = 0.04f * rng.unipolar();               // nobody comes in exactly together
            g.scoop = -(10.0f + 40.0f * rng.unipolar());     // ... most slide up into the pitch
            g.swell = 0.07f + 0.12f * rng.unipolar();        // ... and swell in at their own speed
            g.amp = 0.0f;
            g.shimmer = 0.0f;
            g.tract = 1.0f + 0.045f * rng.bipolar();        // vocal tract length: everyone's vowel is a bit different
            g.tilt.z = 0.0f;
            g.breathHp.z = 0.0f;
            for (int f = 0; f < kFormants; ++f) g.y1[f] = g.y2[f] = 0.0f;
        }
    }

    bool render (float* L, float* R, int n, const BlockCtx& c)
    {
        const float* k = c.knobs;
        const float sr = c.sr;
        const float blockSec = (float) n / sr;
        age += blockSec;

        // ---- vowel for this note: voice type by pitch (bass .. soprano), vowel by knob, both morphing
        const float typePos = std::clamp ((note - 43.0f) / 9.0f, 0.0f, (float) (kTypes - 1) - 0.001f);
        const int t0 = (int) typePos;
        const float tt = typePos - (float) t0;
        const float vPos = clamp01 (k[0]) * (float) (kVowels - 1);
        const int v0 = std::min ((int) vPos, kVowels - 2);
        const float vt = vPos - (float) v0;
        // the mouth opens into the vowel over the first ~0.1 s (from a relaxed, neutral shape; no consonant)
        const float open = clamp01 (age / 0.1f);
        static const float neutral[kFormants] { 450.0f, 1350.0f, 2500.0f, 3400.0f, 4300.0f };
        float ff[kFormants], fb[kFormants];
        for (int f = 0; f < kFormants; ++f)
        {
            auto at = [&] (int type, bool bw)
            {
                const auto& a = kTable[type][v0];
                const auto& b = kTable[type][v0 + 1];
                return bw ? lerp (a.bw[f], b.bw[f], vt) : lerp (a.f[f], b.f[f], vt);
            };
            const float fr = lerp (at (t0, false), at (t0 + 1, false), tt);
            ff[f] = lerp (neutral[f], fr, 0.6f + 0.4f * open);
            fb[f] = lerp (at (t0, true), at (t0 + 1, true), tt) * 1.3f;   // a sung tone breathes: a bit wider
        }
        // high notes: singers open F1 above the pitch (and F2 follows)
        ff[0] = std::max (ff[0], f0 * c.pitchMul * 1.15f);
        ff[1] = std::max (ff[1], ff[0] + 250.0f);
        // every vowel at about the same loudness: the tract's power over the voice's harmonics (falling 6 dB/oct)
        const float level = 1.0f / std::sqrt (tractPower (ff, fb, f0 * c.pitchMul, sr));
        levelSm.next (level, age < 0.01f ? 1.0f : 0.3f);

        // ---- source settings
        const float bright = clamp01 (k[4]);
        // louder or brighter singing closes the cords faster: more upper harmonics
        const float tiltHz = lerp (900.0f, 6500.0f, bright) * (0.6f + 0.7f * velocity);
        const float effort = clamp01 (0.5f * bright + 0.6f * velocity - 0.1f);
        const float oq = lerp (0.72f, 0.5f, effort);           // open quotient: pressed voices close sooner
        const float tp = oq * lerp (0.62f, 0.76f, effort), tn = oq - tp;   // opening, then a quicker closing
        const float riseScale = tn / tp, edge = 1.0f;   // flow derivative: opening peak tn/tp, closing peak -1
        const float breath = clamp01 (k[1]);
        const float breathAmt = 0.04f + 0.55f * breath * breath;

        // ---- singers: pitch, level, vocal tract for this block
        const float ens = clamp01 (k[2]);
        const float spreadCents = lerp (2.0f, 20.0f, ens);
        const float vibDepth = k[3] * 28.0f + c.mod * 30.0f;
        float start[kSingers];
        for (int i = 0; i < kSingers; ++i)
        {
            auto& g = sing[i];
            // pitch drift: a slow random walk pulled back toward the singer's own pitch
            g.driftVel = 0.97f * g.driftVel + 0.03f * rng.bipolar();
            g.drift = std::clamp (g.drift + g.driftVel * 0.15f - g.drift * 0.004f, -1.5f, 1.5f);
            g.jit = 0.6f * g.jit + 0.4f * rng.bipolar();   // fast cycle-to-cycle wobble (jitter)
            g.vibPhase += g.vibRate * (1.0f + 0.04f * g.drift) * blockSec;
            if (g.vibPhase >= 1.0f) g.vibPhase -= 1.0f;
            const float sung = age - g.delay;
            const float vibFade = clamp01 ((sung - g.vibDelay) / 0.5f);
            const float scoopNow = g.scoop * std::exp (-std::max (0.0f, sung) / 0.07f);
            const float cents = g.detune * spreadCents + g.drift * (2.0f + 6.0f * ens) + g.jit * 3.0f + scoopNow
                              + vibDepth * g.vibDepth * vibFade * std::sin (kTwoPi * g.vibPhase);
            g.inc = std::min (f0 * c.pitchMul * std::exp2 (cents / 1200.0f) / sr, 0.45f);
            g.tilt.set (tiltHz, sr);
            g.breathHp.set (900.0f, sr);

            // swell in (smooth S-curve), then a little loudness shimmer
            start[i] = g.amp;
            g.shimmer = 0.9f * g.shimmer + 0.1f * rng.bipolar();
            const float x = clamp01 (sung / g.swell);
            g.amp = sung <= 0.0f ? 0.0f : x * x * (3.0f - 2.0f * x) * (1.0f + 0.06f * g.shimmer);

            // this singer's vocal tract: the vowel scaled by its length; F1 kept above the sung pitch
            const float hz = g.inc * sr;
            for (int f = 0; f < kFormants; ++f)
            {
                float fr = ff[f] * g.tract;
                if (f == 0) fr = std::max (fr, hz * 1.15f);
                if (f == 1) fr = std::max (fr, ff[0] * g.tract + 250.0f);
                fr = std::min (fr, 0.45f * sr);
                const float rr = std::exp (-kPi * fb[f] / sr);
                g.b[f] = 2.0f * rr * std::cos (kTwoPi * fr / sr);
                g.c[f] = -rr * rr;
                g.a[f] = 1.0f - g.b[f] - g.c[f];   // unity gain at DC
            }
            const float p = clamp01 ((g.pan * k[5] + 1.0f) * 0.5f);
            g.gl = std::cos (p * kPi * 0.5f);
            g.gr = std::sin (p * kPi * 0.5f);
        }
        const float norm = (0.45f + 0.55f * velocity) * 0.11f * levelSm.v;

        for (int i = 0; i < n; ++i)
        {
            float l = 0.0f, r = 0.0f;
            const float ramp = (float) i / (float) n;
            for (int si = 0; si < kSingers; ++si)
            {
                auto& g = sing[si];
                const float ph = g.phase, dt = g.inc;
                // glottal flow derivative over one cycle
                float d, flow;
                if (ph < tp)      { d = riseScale * halfSine (ph / tp);                flow = ph / tp; }
                else if (ph < oq) { d = -edge * halfSine (0.5f * (ph - tp) / tn);      flow = 1.0f - (ph - tp) / tn; }
                else              { d = 0.0f;                                          flow = 0.0f; }
                // the closure is a sudden step back up to zero: smooth it so it doesn't alias
                float t = ph - oq;
                if (t < 0.0f) t += 1.0f;
                d += edge * blep (t, dt);
                g.phase += dt;
                if (g.phase >= 1.0f) g.phase -= 1.0f;

                // breath: turbulence while the cords are open, plus a little all the time
                const float noise = g.breathHp.highpass (rng.bipolar()) * breathAmt * (0.25f + flow);
                float x = g.tilt.lowpass (d) + noise;
                for (int f = 0; f < kFormants; ++f)
                {
                    const float y = g.a[f] * x + g.b[f] * g.y1[f] + g.c[f] * g.y2[f];
                    g.y2[f] = g.y1[f]; g.y1[f] = y;
                    x = y;
                }
                x *= start[si] + (g.amp - start[si]) * ramp;
                l += x * g.gl;
                r += x * g.gr;
            }
            L[i] = l * norm;
            R[i] = r * norm;
        }
        return true;
    }
};
} // namespace synth
