#pragma once
// Piano: a modal model of struck strings, a felt hammer and a soundboard. No samples.
//
// Each key has 1 (low bass), 2 (bass) or 3 (the rest) strings tuned a hair apart. Every string vibrates in stretched,
// inharmonic partials (f_n = n f0 sqrt(1 + B n^2), B growing toward the treble, which is what makes a piano sound
// like a piano and not an organ). Each partial is a few decaying sines ("modes"):
//   - a loud, quickly dying one: the "prompt" sound (the string's vertical motion, which feeds the bridge hard),
//   - one per string, quieter and long-lived: the aftersound. Slightly detuned, they beat and swap energy.
// So every note dies in two stages, like a real piano. Higher partials die faster (sigma = s0 + b3 f^2), bass rings long.
//
// The hammer sets the spectrum: where it hits (about 1/8 of the string) notches partials 8, 16, ...; how long the felt
// stays on the string sets how bright the note is. A loud note squeezes the felt: shorter contact, harder felt, many
// more partials. That velocity -> spectrum link matters more than anything else.
//
// The soundboard colours every partial with a fixed response (bumps and dips, weak lowest fundamentals) and gives the
// hammer its knock: a short pulse + felt noise ringing a few wooden body modes. Note-off drops the damper (felt kills
// highs first, low wound strings a little slower) with a soft thud; the top ~1.5 octaves have no dampers, as on a grand.
#include "Models.h"

namespace synth
{
struct PianoVoice
{
    static constexpr int kMaxModes = 192;   // partials x modes per partial, padded to groups of 4
    static constexpr int kBody = 8;
    static constexpr int kFirstUndamped = 89;   // F6 and up: no dampers

    // modes, structure of arrays so four run side by side
    float mc[kMaxModes] {}, ms[kMaxModes] {};    // state (rotating vector; its length is the amplitude)
    float mw[kMaxModes] {}, mr[kMaxModes] {};    // angular frequency (rad/sample at no bend), decay per sample
    float mcw[kMaxModes] {}, msw[kMaxModes] {};  // rotation incl. decay, for the current bend
    float mgl[kMaxModes] {}, mgr[kMaxModes] {};
    int numModes = 0;
    float lastBend = -1.0f;

    // body (soundboard + hammer knock): two-pole resonators excited by the hammer pulse, felt noise and the damper thud
    float bA1[kBody] {}, bA2[kBody] {}, bY1[kBody] {}, bY2[kBody] {}, bGl[kBody] {}, bGr[kBody] {};
    float pulsePhase = 1.0f, pulseInc = 0.0f, pulseAmp = 0.0f;
    float noiseEnv = 0.0f, noiseDecay = 0.0f;
    float thudEnv = 0.0f, thudDecay = 0.0f, thudLevel = 0.0f;
    float bodyLevel = 0.0f;
    Svf noiseFilter;
    OnePole thudLp;
    OnePole toneL, toneR;
    Rng rng;
    float velocity = 0.8f, note = 60.0f, f0 = 261.6f;
    bool undamped = false;

    // how long the damper takes to stop the string, from the release knob's time
    float damperSeconds (float releaseSec) const
    {
        if (undamped) return 1.0e6f;   // no damper: the note rings out on its own
        // heavy wound bass strings take a bit longer to stop than thin treble ones
        return releaseSec * std::clamp (std::exp2 ((60.0f - note) / 30.0f), 0.6f, 2.0f);
    }

    // stiffness of the string (inharmonicity): lowest in the tenor, rising fast toward the treble
    static float stiffness (float key)
    {
        if (key >= 40.0f) return std::min (0.02f, 1.4e-4f * std::exp2 ((key - 40.0f) / 10.0f));
        return 1.4e-4f * std::exp2 ((40.0f - key) / 30.0f);
    }

    // the soundboard's response at f (amplitude): weak below ~90 Hz, then gentle bumps and dips
    static float board (float f)
    {
        const float lf = (f * f) / (f * f + 85.0f * 85.0f);
        const float oct = std::log2 (std::max (f, 20.0f) / 100.0f);
        const float ripple = 1.0f + 0.28f * std::sin (oct * 4.1f + 0.7f) + 0.16f * std::sin (oct * 9.3f + 2.1f);
        return lf * ripple;
    }

    void start (const NoteStart& s)
    {
        const float* k = s.knobs;
        const float sr = s.sr, v = clamp01 (s.velocity);
        velocity = v;
        note = (float) s.note;
        undamped = s.note >= kFirstUndamped;
        rng.seed (s.seed);
        f0 = noteToHz (note);

        const int nStrings = s.note < 32 ? 1 : (s.note < 46 ? 2 : 3);
        const int perPartial = nStrings + 1;   // prompt + one per string (a single string: its second polarisation)
        const float B = stiffness (note);

        // ---- hammer: how long the felt stays on the string sets the brightness (the corner of its low-pass).
        // Bass hammers are big and slow, treble ones small and quick; harder felt (knob) and a faster hammer
        // (velocity: the felt squeezes harder) both shorten the contact and raise the corner.
        const float hard = clamp01 (k[0]);
        const float fc = 900.0f * std::exp2 ((note - 60.0f) / 24.0f) * std::exp2 ((hard - 0.5f) * 1.6f)
                       * std::exp2 (2.0f * (v - 0.7f));
        const float tau = 0.8f / (kPi * fc);   // contact time (s), for the knock
        // soft felt / soft playing also falls off more steeply; a hard, fast hammer keeps a flatter top
        const float slope = lerp (3.0f, 1.5f, clamp01 (0.5f * hard + 0.7f * v - 0.1f));   // power of the roll-off
        const float beta = std::clamp (0.125f - (note - 60.0f) * 0.0006f, 0.09f, 0.14f);    // strike point
        const float tilt = lerp (-0.75f, 0.25f, clamp01 (k[1]));                             // lid closed .. open

        // ---- decay: fundamental's aftersound T60 by register; the Decay knob scales it
        const float decayScale = std::exp2 ((k[2] - 0.5f) * 2.5f);
        const float T1 = std::clamp (30.0f * std::exp2 (-(note - 40.0f) / 20.0f), 2.0f, 35.0f) * decayScale;
        const float b3 = 3.6e-7f / decayScale;   // frequency-dependent loss: 5 kHz dies in ~0.75 s
        const float promptRatio = std::clamp (4.0f - (note - 60.0f) * 0.03f, 2.5f, 5.5f);   // prompt dies this much faster
        const float afterLevel = std::clamp (0.28f - (note - 60.0f) * 0.004f, 0.18f, 0.45f);

        // ---- unisons: detune knob from a tuned grand (< 1 cent) to honky-tonk
        const float spreadCents = lerp (0.25f, 22.0f, k[3] * k[3]);
        float stringCents[3] { 0.0f, 0.0f, 0.0f };
        if (nStrings == 1)
            stringCents[0] = 0.04f;   // the two polarisations of one string, a hair apart
        else
        {
            static const float shape[3] { -0.55f, 0.6f, -0.05f };
            for (int st = 0; st < nStrings; ++st)
                stringCents[st] = spreadCents * (shape[st] + 0.25f * rng.bipolar());
        }

        // stereo: low keys left, high keys right (Width), each partial a little apart as the soundboard spreads them
        const float width = clamp01 (k[5]);
        const float keyPan = std::clamp ((note - 64.0f) / 40.0f, -1.0f, 1.0f) * 0.8f * width;

        const float fMax = std::min (0.45f * sr, 13000.0f);
        const int maxPartials = std::min (64, kMaxModes / perPartial);
        numModes = 0;
        double energy = 0.0;
        for (int p = 1; p <= maxPartials; ++p)
        {
            const float n = (float) p;
            const float fn = n * f0 * std::sqrt (1.0f + B * n * n);
            if (fn * 1.01f > fMax)
                break;
            // hammer: strike-point comb (softened: the hammer has width) x the felt's low-pass
            const float strike = 0.12f + 0.88f * std::fabs (std::sin (kPi * n * beta));
            const float felt = std::pow (1.0f + (fn / fc) * (fn / fc), -0.5f * slope);
            const float lid = std::pow (fn / 500.0f, tilt);
            float a = strike * felt * board (fn) * lid * dbToGain (1.0f * rng.bipolar());   // every strike a little different
            if (a < 1.0e-5f)
                continue;

            const float sigma = 6.9077553f / T1 + b3 * fn * fn;   // 1/s, 60 dB = 6.9
            const float pan = std::clamp (keyPan + 0.35f * width * rng.bipolar(), -1.0f, 1.0f);
            for (int m = 0; m < perPartial; ++m)
            {
                const bool prompt = m == 0;
                const int st = prompt ? 0 : m - 1;
                float cents = prompt ? 0.0f : stringCents[st];
                cents += 0.15f * rng.bipolar();   // strings of one note are never exactly alike
                const float f = fn * std::exp2 (cents / 1200.0f);
                float sig = prompt ? sigma * promptRatio : sigma * (0.85f + 0.3f * rng.unipolar());
                const float amp = prompt ? a : a * afterLevel / std::sqrt ((float) nStrings);
                const int i = numModes++;
                mw[i] = kTwoPi * f / sr;
                mr[i] = std::exp (-sig / sr);
                mc[i] = 0.0f;
                ms[i] = 0.0f;
                // start in sine phase (no click), the amplitude goes into the state's length
                mc[i] = amp;
                const float pp = prompt ? pan * 0.5f : std::clamp (pan + 0.3f * width * (float) (st - 1), -1.0f, 1.0f);
                mgl[i] = std::cos ((pp + 1.0f) * kPi * 0.25f);
                mgr[i] = std::sin ((pp + 1.0f) * kPi * 0.25f);
                energy += (double) amp * amp;
            }
        }
        // pad to a multiple of 4 with silent modes
        while ((numModes & 3) != 0 && numModes < kMaxModes)
        {
            const int i = numModes++;
            mc[i] = ms[i] = 0.0f; mw[i] = 0.0f; mr[i] = 0.0f; mgl[i] = mgr[i] = 0.0f;
        }
        // overall level: louder with velocity, same loudness per key whatever the spectrum
        const float level = (0.06f + 0.94f * std::pow (v, 1.6f)) * 0.5f / (float) std::sqrt (std::max (1.0e-9, energy));
        for (int i = 0; i < numModes; ++i)
            mc[i] *= level;
        lastBend = -1.0f;

        // ---- body / knock
        static const float bodyHz[kBody] { 92.0f, 140.0f, 205.0f, 290.0f, 410.0f, 580.0f, 850.0f, 1250.0f };
        static const float bodyT[kBody] { 0.22f, 0.18f, 0.15f, 0.12f, 0.09f, 0.07f, 0.05f, 0.04f };
        // the knock sits lower for bass keys (bigger hammer, longer strings near the board's centre)
        const float bodyShift = std::exp2 ((note - 60.0f) / 48.0f);
        for (int b = 0; b < kBody; ++b)
        {
            const float w = kTwoPi * std::min (bodyHz[b] * bodyShift, 0.4f * sr) / sr;
            const float r = std::exp (-6.9077553f / (bodyT[b] * sr));
            bA1[b] = 2.0f * r * std::cos (w);
            bA2[b] = r * r;
            bY1[b] = bY2[b] = 0.0f;
            const float g = (1.0f - r) * 2.0f * std::sin (w) * (b < 3 ? 1.0f : 0.7f) * (b % 2 ? -1.0f : 1.0f);   // peak gain 1
            bGl[b] = g * (1.0f + 0.25f * (b % 3 - 1));
            bGr[b] = g * (1.0f - 0.25f * (b % 3 - 1));
        }
        // the hammer's force: a half-sine as long as the contact time
        pulsePhase = 0.0f;
        pulseInc = 1.0f / std::max (1.0f, 2.0f * tau * sr);   // a little longer at the board than at the string
        const float knock = clamp01 (k[4]);
        pulseAmp = knock * (0.05f + 0.95f * std::pow (v, 1.3f)) * 3.0f * std::exp2 ((note - 60.0f) / 36.0f);   // treble knocks more
        noiseEnv = knock * (0.05f + 0.95f * v * v) * 0.12f;
        noiseDecay = t60Coef (lerp (0.045f, 0.012f, clamp01 ((note - 21.0f) / 87.0f)), sr);
        noiseFilter.reset();
        noiseFilter.set (std::clamp (f0 * 4.0f, 400.0f, 6000.0f) * (0.6f + 0.6f * hard), 0.9f, sr);
        thudEnv = 0.0f; thudLevel = knock * (0.2f + 0.5f * v) * 1.5f;
        thudDecay = t60Coef (0.05f, sr);
        thudLp.set (250.0f, sr);
        thudLp.z = 0.0f;
        bodyLevel = 1.0f;

        const float cutoff = lerp (2800.0f, 18000.0f, clamp01 (k[1]) * clamp01 (k[1]));
        toneL.set (cutoff, sr);
        toneR.set (cutoff * 1.06f, sr);   // a hair of stereo difference
        toneL.z = toneR.z = 0.0f;
    }

    // the key comes up: the damper lands (a soft felt thud); the engine's envelope does the stopping
    void release()
    {
        if (! undamped)
            thudEnv = thudLevel;
    }

    // writes n samples into L/R (n <= 64); returns false once the note has died away
    bool render (float* L, float* R, int n, const BlockCtx& c)
    {
        if (std::fabs (c.pitchMul - lastBend) > 1.0e-7f)
        {
            lastBend = c.pitchMul;
            for (int i = 0; i < numModes; ++i)
            {
                const float w = std::min (mw[i] * c.pitchMul, kPi * 0.98f);
                mcw[i] = mr[i] * std::cos (w);
                msw[i] = mr[i] * std::sin (w);
            }
        }

        float a[64] {}, b[64] {};
        float loudest = 0.0f;
        int lastLive = 0;   // modes run from low partials to high, and the high ones die first: stop computing them
        for (int m = 0; m < numModes; m += 4)
        {
            // four modes side by side: independent chains, so the CPU overlaps them
            float c0 = mc[m], c1 = mc[m + 1], c2 = mc[m + 2], c3 = mc[m + 3];
            float s0 = ms[m], s1 = ms[m + 1], s2 = ms[m + 2], s3 = ms[m + 3];
            const float w0 = mcw[m], w1 = mcw[m + 1], w2 = mcw[m + 2], w3 = mcw[m + 3];
            const float x0 = msw[m], x1 = msw[m + 1], x2 = msw[m + 2], x3 = msw[m + 3];
            const float l0 = mgl[m], l1 = mgl[m + 1], l2 = mgl[m + 2], l3 = mgl[m + 3];
            const float r0 = mgr[m], r1 = mgr[m + 1], r2 = mgr[m + 2], r3 = mgr[m + 3];
            for (int i = 0; i < n; ++i)
            {
                float t;
                t = c0 * w0 - s0 * x0; s0 = c0 * x0 + s0 * w0; c0 = t;
                t = c1 * w1 - s1 * x1; s1 = c1 * x1 + s1 * w1; c1 = t;
                t = c2 * w2 - s2 * x2; s2 = c2 * x2 + s2 * w2; c2 = t;
                t = c3 * w3 - s3 * x3; s3 = c3 * x3 + s3 * w3; c3 = t;
                a[i] += s0 * l0 + s1 * l1 + s2 * l2 + s3 * l3;
                b[i] += s0 * r0 + s1 * r1 + s2 * r2 + s3 * r3;
            }
            mc[m] = c0; mc[m + 1] = c1; mc[m + 2] = c2; mc[m + 3] = c3;
            ms[m] = s0; ms[m + 1] = s1; ms[m + 2] = s2; ms[m + 3] = s3;
            const float group = std::max (std::max (c0 * c0 + s0 * s0, c1 * c1 + s1 * s1),
                                          std::max (c2 * c2 + s2 * s2, c3 * c3 + s3 * s3));
            loudest = std::max (loudest, group);
            if (group > 1.0e-14f)   // above -140 dB
                lastLive = m + 4;
        }
        numModes = lastLive;
        loudest = std::sqrt (loudest);

        // hammer knock, felt noise and damper thud through the body
        if (bodyLevel > 0.0f)
        {
            float peak = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                float x = 0.0f;
                if (pulsePhase < 1.0f)
                {
                    const float ph = pulsePhase;
                    x += pulseAmp * 4.0f * ph * (1.0f - ph);   // half-sine-ish force pulse
                    pulsePhase += pulseInc;
                }
                noiseFilter.tick (rng.bipolar() * noiseEnv);
                noiseEnv *= noiseDecay;
                x += thudLp.lowpass (thudEnv * rng.bipolar()) * 2.0f;   // felt on the strings: a dull, low thud
                thudEnv *= thudDecay;
                float bl = noiseFilter.bp, br = noiseFilter.bp;
                for (int k = 0; k < kBody; ++k)
                {
                    const float y = bA1[k] * bY1[k] - bA2[k] * bY2[k] + x;
                    bY2[k] = bY1[k]; bY1[k] = y;
                    bl += y * bGl[k];
                    br += y * bGr[k];
                }
                a[i] += bl;
                b[i] += br;
                peak = std::max (peak, std::fabs (bl) + std::fabs (br));
            }
            const bool excited = pulsePhase < 1.0f || noiseEnv > 1.0e-6f || thudEnv > 1.0e-6f;
            if (! excited && peak < 1.0e-6f)
            {
                bodyLevel = 0.0f;   // silent: stop computing it until the damper thud
                for (int k = 0; k < kBody; ++k) bY1[k] = bY2[k] = 0.0f;
            }
        }
        else if (thudEnv > 0.0f)
            bodyLevel = 1.0f;

        for (int i = 0; i < n; ++i)
        {
            L[i] = toneL.lowpass (a[i]);
            R[i] = toneR.lowpass (b[i]);
        }
        return loudest > 2.0e-5f || bodyLevel > 0.0f;
    }
};
} // namespace synth
