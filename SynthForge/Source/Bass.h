#pragma once
#include "../../common/FloatCmp.h"
// Bass: from a round electric bass to a squelchy synth bass, on one set of knobs.
// Each note is a band-limited saw and a square (the difference of two saws half a cycle apart) an octave apart
// in feel, plus a sine an octave below (Sub), through a 24 dB low-pass (two state-variable filters) whose cutoff
// jumps up at the start and falls back (Envelope, Decay): low Envelope = a finger-played bass, high = a synth pluck,
// and with it some resonance for an acid squelch. A short filtered noise burst is the finger or pick, Drive warms
// or growls it, and Glide (above 0) makes the bass play one note at a time, sliding between notes (SynthEngine.h).
#include "Models.h"

namespace synth
{
struct BassVoice
{
    SawOsc saw, sawB;           // sawB runs half a cycle behind saw: saw - sawB = a square
    SineOsc sub;
    Svf lp1, lp2, click;
    float f0 = 55.0f, target = 55.0f, glideCoef = 0.0f, velocity = 0.8f;
    float filterEnv = 1.0f, filterDecay = 0.0f, ampEnv = 1.0f, ampDecay = 0.0f, clickEnv = 0.0f, clickDecay = 0.0f;
    Smoothed cutoffS;
    Rng rng;

    void start (const NoteStart& s)
    {
        rng.seed (s.seed);
        f0 = target = noteToHz ((float) s.note);
        velocity = s.velocity;
        saw.phase = rng.unipolar() * 0.1f;
        sawB.phase = saw.phase + 0.5f;
        sub.reset (0.0f);
        lp1.reset(); lp2.reset(); click.reset();
        pluck (s.knobs, s.sr);
        cutoffS.v = cutoffFor (s.knobs);
    }

    // the filter and amp envelopes start again (a new note, or a slide that is played harder)
    void pluck (const float* k, float sr)
    {
        filterEnv = 1.0f;
        filterDecay = t60Coef (lerp (0.08f, 1.6f, k[2] * k[2]), sr);
        ampEnv = 1.0f;
        ampDecay = t60Coef (lerp (2.0f, 14.0f, k[2]), sr);   // a bass string fades slowly; synth basses hold
        clickEnv = 1.0f;
        clickDecay = t60Coef (0.012f, sr);
    }

    // Glide: the same voice slides to a new note (legato, the envelopes keep going)
    void glideTo (int note, const float* k, float sr)
    {
        target = noteToHz ((float) note);
        const float seconds = lerp (0.02f, 0.4f, k[5]);   // most of the way there in this time
        glideCoef = 1.0f - std::exp (-3.0f / (seconds * sr));
    }

    float cutoffFor (const float* k) const
    {
        return std::clamp (f0 * lerp (1.2f, 24.0f, k[0] * k[0]) + 60.0f, 60.0f, 16000.0f);
    }

    bool render (float* L, float* R, int n, const BlockCtx& c)
    {
        const float* k = c.knobs;
        const float sr = c.sr;
        // glide per block (smooth enough at 64 samples; the oscillators follow per block)
        if (glideCoef > 0.0f && fcmp::differs (f0, target))
        {
            const float a = 1.0f - std::pow (1.0f - glideCoef, (float) n);
            f0 = std::abs (target - f0) < 0.01f ? target : f0 + (target - f0) * a;
        }
        const float hz = f0 * c.pitchMul;
        saw.setFreq (hz, sr);
        sawB.setFreq (hz, sr);
        sub.setFreq (hz * 0.5f, sr);

        const float envOct = lerp (0.0f, 5.0f, k[1]) * (0.4f + 0.6f * velocity);
        const float q = lerp (0.7f, 4.5f, k[1] * k[1]);   // more envelope, more squelch
        const float base = cutoffS.next (cutoffFor (k) * std::exp2 (3.0f * c.mod), 0.3f);   // mod wheel opens it
        const float subLvl = k[3] * 0.9f;
        const float drive = lerp (1.0f, 8.0f, k[4] * k[4]);
        const float driveComp = 1.0f / std::sqrt (drive);
        click.set (lerp (1200.0f, 3500.0f, velocity), 1.2f, sr);
        const float clickLvl = (0.15f + 0.5f * k[1]) * velocity;

        // the filter moves per sample with its envelope; the coefficients are set every 8 samples
        for (int i = 0; i < n; ++i)
        {
            if ((i & 7) == 0)
            {
                const float cut = std::min (base * std::exp2 (envOct * filterEnv), 0.45f * sr);
                lp1.set (cut, q, sr);
                lp2.set (cut, 0.7f, sr);
            }
            const float a = saw.tick(), b = sawB.tick();
            float x = 0.65f * a + 0.35f * (a - b) * 0.7f + subLvl * sub.tick();
            click.tick (rng.bipolar());
            x += click.bp * clickEnv * clickLvl;
            x = std::tanh (x * drive) * driveComp;
            lp1.tick (x);
            lp2.tick (lp1.lp);
            const float out = lp2.lp * ampEnv * (0.45f + 0.55f * velocity) * 0.5f;
            L[i] = out; R[i] = out;   // a bass sits in the middle
            filterEnv *= filterDecay;
            ampEnv = 0.35f + (ampEnv - 0.35f) * ampDecay;   // falls to a held level, never away
            clickEnv *= clickDecay;
        }
        return true;   // the shared envelope ends the note
    }
};
} // namespace synth
