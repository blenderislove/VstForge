#pragma once
#include "../../common/FloatCmp.h"
// PedalForge DSP engine: plain C++ (no JUCE) so it can be tested standalone.
// Zero latency: every effect works sample by sample, nothing looks ahead.
#include "PedalParams.h"
#include "BoardModel.h"
#include <memory>
#include <mutex>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pedal
{
constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

inline float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }
inline float onePoleCoef (float hz, double sr) { return 1.0f - std::exp (-kTwoPi * hz / (float) sr); }
inline float timeCoef (float ms, double sr) { return 1.0f - std::exp (-1.0f / std::max (1.0f, ms * 0.001f * (float) sr)); }

// ---------------------------------------------------------------- building blocks
class DelayLine
{
public:
    void prepare (int maxSamples)
    {
        int size = 1;
        while (size < maxSamples + 4) size <<= 1;
        buf.assign ((size_t) size, 0.0f);
        mask = size - 1;
        w = 0;
    }
    void clear() { std::fill (buf.begin(), buf.end(), 0.0f); }
    void push (float x) { buf[(size_t) w] = x; w = (w + 1) & mask; }
    // d = samples ago (1 = most recently pushed), fractional, cubic (Hermite) interpolation
    float read (float d) const
    {
        d = std::clamp (d, 1.0f, (float) (mask - 3));
        const float pos = (float) w - d;
        const int i = (int) std::floor (pos);
        const float f = pos - (float) i;
        const float xm1 = at (i - 1), x0 = at (i), x1 = at (i + 1), x2 = at (i + 2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }
    int capacity() const { return mask - 4; }
private:
    float at (int i) const { return buf[(size_t) (i & mask)]; }
    std::vector<float> buf { 0.0f };
    int mask = 0, w = 0;
};

struct Allpass1   // first-order allpass
{
    float x1 = 0, y1 = 0;
    float process (float x, float a) { const float y = a * x + x1 - a * y1; x1 = x; y1 = y; return y; }
    void reset() { x1 = y1 = 0; }
};
inline float allpassCoef (float fc, double sr)
{
    const float t = std::tan (kPi * std::clamp (fc, 10.0f, 0.45f * (float) sr) / (float) sr);
    return (t - 1.0f) / (t + 1.0f);
}

struct Svf   // TPT state-variable filter
{
    float ic1 = 0, ic2 = 0, g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0;
    void set (float fc, float q, double sr)
    {
        g = std::tan (kPi * std::clamp (fc, 10.0f, 0.45f * (float) sr) / (float) sr);
        k = 1.0f / std::max (0.1f, q);
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    // returns low, band, high through refs
    void process (float x, float& lp, float& bp, float& hp)
    {
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
        lp = v2; bp = v1; hp = x - k * v1 - v2;
    }
    void reset() { ic1 = ic2 = 0; }
};

struct Lfo
{
    float phase = 0;
    float advance (float hz, double sr) { phase += hz / (float) sr; phase -= std::floor (phase); return phase; }
    static float sine (float ph) { return std::sin (kTwoPi * ph); }
    static float tri (float ph) { return 4.0f * std::abs (ph - std::floor (ph + 0.5f)) - 1.0f; }   // -1..1
};

// Positions a stereo signal: 0 = as is, -1 = everything moved to the left, +1 = to the right.
// The far side is folded in (not thrown away) and the level is kept steady. Smoothed, so automation won't click.
struct Panner
{
    float s = 0.0f;
    void apply (float& l, float& r, float target)
    {
        s += (target - s) * 0.002f;
        const float p = s, ap = std::abs (p), g = 1.0f - 0.29f * ap;
        const float nl = (l * (p <= 0.0f ? 1.0f : 1.0f - p) + r * (p < 0.0f ? -p : 0.0f)) * g;
        const float nr = (r * (p >= 0.0f ? 1.0f : 1.0f + p) + l * (p > 0.0f ? p : 0.0f)) * g;
        l = nl; r = nr;
    }
};

struct Context
{
    double sr = 48000.0;
    double bpm = 120.0;
    const float* p = nullptr;   // parameter values, indexed by ParamIndex
    bool acceptInput = true;    // false = pedal bypassed but its tail keeps ringing (trails)
    double ppq = -1.0;          // the song position in beats at the first sample (-1: not playing, keep own time)
};

// Song time for the rhythmic pedals: follows the host's beat position while it plays, runs on its own when stopped
struct BeatClock
{
    double beat = 0.0;
    double start (const Context& c) const { return c.ppq >= 0.0 ? c.ppq : beat; }
    void end (double startBeat, double inc, int n) { beat = startBeat + inc * n; }
};
inline double rateBeats (int choice)   // RATES: 1/4|1/8|1/8T|1/16|1/16T|1/32
{
    static const double b[] { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
    return b[std::clamp (choice, 0, 5)];
}
// Where we are in the step grid: step number (0..15) and how far into the step (0..1). Swing moves every second
// step later (0.6 = almost a triplet feel).
inline void stepAt (double beat, double stepBeats, float swing, int& step, float& frac)
{
    const double pair = 2.0 * stepBeats;
    const double pairs = std::floor (beat / pair);
    const double pos = beat / pair - pairs;   // 0..1 through the pair
    const double split = 0.5 + 0.5 * (double) swing;
    const bool odd = pos >= split;
    frac = (float) (odd ? (pos - split) / (1.0 - split) : pos / split);
    step = (int) (((long long) pairs * 2 + (odd ? 1 : 0)) & 15);
}

inline double syncBeats (int choice, bool delayTable)
{
    // delay: Off|1/2|1/4.|1/4|1/8.|1/4T|1/8|1/8T|1/16   trem: Off|1/4|1/8|1/8T|1/16|1/16T
    static const double d[] { 0, 2.0, 1.5, 1.0, 0.75, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25 };
    static const double t[] { 0, 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0 };
    return delayTable ? d[std::clamp (choice, 0, 8)] : t[std::clamp (choice, 0, 5)];
}

// Implemented by the plugin: runs the hosted plugin (e.g. TONE3000) on a block of audio, in place.
struct LoopHost
{
    virtual ~LoopHost() = default;
    virtual bool processLoop (float* L, float* R, int n) = 0;   // false = nothing loaded (signal passes)
    virtual int loopLatency() = 0;                              // samples the hosted plugin delays its output
};

class Module
{
public:
    virtual ~Module() = default;
    virtual bool alwaysRun() const { return false; }   // handles its own on/off (needed for constant latency)
    virtual void prepare (double sr) = 0;
    virtual void reset() = 0;
    virtual void process (float* L, float* R, int n, const Context& c) = 0;
    virtual bool hasTrails() const { return false; }
};

// ---------------------------------------------------------------- 1. Noise gate
class Gate : public Module
{
public:
    void prepare (double s) override { sr = s; reset(); }
    void reset() override { env = 0; gain = 1; hold = 0; open = true; }
    void process (float* L, float* R, int n, const Context& c) override
    {
        const float thr = dbToGain (c.p[pGateThresh]);
        const float thrClose = thr * 0.5f;   // 6 dB hysteresis
        const float floorGain = dbToGain (c.p[pGateRange]);
        const float relCoef = timeCoef (c.p[pGateRelease], sr);
        const float atkCoef = timeCoef (0.8f, sr), envRel = timeCoef (40.0f, sr);
        const int holdSamples = (int) (0.03 * sr);
        for (int i = 0; i < n; ++i)
        {
            const float a = std::max (std::abs (L[i]), std::abs (R[i]));
            env += (a - env) * (a > env ? 0.5f : envRel);
            if (env > thr) { open = true; hold = holdSamples; }
            else if (env < thrClose && --hold <= 0) open = false;
            const float target = open ? 1.0f : floorGain;
            gain += (target - gain) * (target > gain ? atkCoef : relCoef);
            L[i] *= gain; R[i] *= gain;
        }
    }
private:
    double sr = 48000;
    float env = 0, gain = 1;
    int hold = 0;
    bool open = true;
};

// ---------------------------------------------------------------- 2. Auto swell (volume swell on every new note)
class Swell : public Module
{
public:
    void prepare (double s) override { sr = s; reset(); }
    void reset() override { fast = slow = 0; gain = 1; cooldown = 0; }
    void process (float* L, float* R, int n, const Context& c) override
    {
        const float thr = dbToGain (c.p[pSwellSens]);
        const float inc = 1.0f / std::max (1.0f, c.p[pSwellRise] * 0.001f * (float) sr);
        const float fA = timeCoef (1.0f, sr), fR = timeCoef (30.0f, sr);
        const float sA = timeCoef (80.0f, sr), sR = timeCoef (400.0f, sr);
        for (int i = 0; i < n; ++i)
        {
            const float a = 0.5f * (std::abs (L[i]) + std::abs (R[i]));
            fast += (a - fast) * (a > fast ? fA : fR);
            slow += (a - slow) * (a > slow ? sA : sR);
            if (cooldown > 0) --cooldown;
            if (cooldown == 0 && fast > thr && fast > slow * 2.2f)
            {
                gain = 0.0f;                         // new note: start from silence
                cooldown = (int) (0.06 * sr);
            }
            gain = std::min (1.0f, gain + inc);
            const float g = gain * gain * (3.0f - 2.0f * gain);   // smooth S-curve
            L[i] *= g; R[i] *= g;
        }
    }
private:
    double sr = 48000;
    float fast = 0, slow = 0, gain = 1;
    int cooldown = 0;
};

// ---------------------------------------------------------------- 3. Envelope filter (auto-wah)
class EnvFilter : public Module
{
public:
    void prepare (double s) override { sr = s; reset(); }
    void reset() override { env = 0; fl.reset(); fr.reset(); countdown = 0; }
    void process (float* L, float* R, int n, const Context& c) override
    {
        const float sens = c.p[pWahSens], base = c.p[pWahFreq], q = c.p[pWahQ];
        const float rel = timeCoef (c.p[pWahDecay], sr), atk = timeCoef (4.0f, sr);
        const bool band = c.p[pWahMode] > 0.5f, down = c.p[pWahDir] > 0.5f;
        const float mix = c.p[pWahMix];
        const float lpGain = 1.0f / (1.0f + 0.16f * q), bpGain = 1.2f / (1.0f + 0.35f * q);   // keep level steady as Peak rises
        for (int i = 0; i < n; ++i)
        {
            const float a = 0.5f * (std::abs (L[i]) + std::abs (R[i]));
            env += (a - env) * (a > env ? atk : rel);
            if (--countdown <= 0)
            {
                const float oct = std::clamp (env * sens * 40.0f, 0.0f, 5.0f);
                const float fc = base * std::exp2 (down ? -oct * 0.6f : oct);
                fl.set (fc, q, sr); fr.set (fc, q, sr);
                countdown = 4;
            }
            float lp, bp, hp;
            fl.process (L[i], lp, bp, hp);
            const float wl = band ? bp * bpGain : lp * lpGain;
            fr.process (R[i], lp, bp, hp);
            const float wr = band ? bp * bpGain : lp * lpGain;
            L[i] += (wl - L[i]) * mix;
            R[i] += (wr - R[i]) * mix;
        }
    }
private:
    double sr = 48000;
    float env = 0;
    Svf fl, fr;
    int countdown = 0;
};

// ---------------------------------------------------------------- 4. Uni-Vibe (lamp + photocells + 4 staggered phase stages)
class UniVibe : public Module
{
public:
    void prepare (double s) override { sr = s; reset(); }
    void reset() override { lamp = 0.5f; for (auto& a : apL) a.reset(); for (auto& a : apR) a.reset(); countdown = 0; }
    void process (float* L, float* R, int n, const Context& c) override
    {
        const float speed = c.p[pVibeSpeed], inten = c.p[pVibeIntensity];
        const bool vibrato = c.p[pVibeMode] > 0.5f;
        const float level = dbToGain (c.p[pVibeLevel]);
        const float heat = timeCoef (12.0f, sr), cool = timeCoef (45.0f, sr);   // lamp heats faster than it cools
        static const float caps[4] { 15e-9f, 220e-9f, 470e-12f, 4.7e-9f };
        for (int i = 0; i < n; ++i)
        {
            const float ph = lfo.advance (speed, sr);
            // the original's LFO is lopsided: a sharper peak and a wider trough
            float s = Lfo::sine (ph);
            s = s > 0 ? std::pow (s, 0.7f) : -std::pow (-s, 1.3f);
            const float target = std::clamp (0.5f + 0.5f * inten * s, 0.0f, 1.0f);
            lamp += (target - lamp) * (target > lamp ? heat : cool);
            if (--countdown <= 0)
            {
                // photocell: bright lamp = low resistance, log-ish response
                const float res = 3000.0f * std::pow (60.0f, 1.0f - lamp);
                for (int k = 0; k < 4; ++k)
                    coef[k] = allpassCoef (1.0f / (kTwoPi * res * caps[k]), sr);
                countdown = 8;
            }
            float l = L[i], r = R[i];
            for (int k = 0; k < 4; ++k) { l = apL[k].process (l, coef[k]); r = apR[k].process (r, coef[k]); }
            if (vibrato) { L[i] = l * level; R[i] = r * level; }
            else         { L[i] = 0.5f * (L[i] + l) * level * 1.4f; R[i] = 0.5f * (R[i] + r) * level * 1.4f; }
        }
    }
private:
    double sr = 48000;
    Lfo lfo;
    float lamp = 0.5f, coef[4] {};
    Allpass1 apL[4], apR[4];
    int countdown = 0;
};

// ---------------------------------------------------------------- 5. Phaser
class Phaser : public Module
{
public:
    void prepare (double s) override { sr = s; reset(); }
    void reset() override { for (auto& a : apL) a.reset(); for (auto& a : apR) a.reset(); fbL = fbR = 0; countdown = 0; }
    void process (float* L, float* R, int n, const Context& c) override
    {
        static const int stageCounts[4] { 4, 6, 8, 12 };
        const int stages = stageCounts[std::clamp ((int) c.p[pPhStages], 0, 3)];
        const float rate = c.p[pPhRate], depth = c.p[pPhDepth], fb = c.p[pPhFeedback];
        const float centre = c.p[pPhCenter], mix = c.p[pPhMix], spread = c.p[pPhSpread] * 0.5f;
        for (int i = 0; i < n; ++i)
        {
            const float ph = lfo.advance (rate, sr);
            if (--countdown <= 0)
            {
                auto fcFor = [&] (float phase)
                {
                    const float pos = std::clamp (centre + depth * 0.5f * Lfo::sine (phase), 0.0f, 1.0f);
                    return 80.0f * std::pow (6000.0f / 80.0f, pos);
                };
                aL = allpassCoef (fcFor (ph), sr);
                aR = allpassCoef (fcFor (ph + spread), sr);
                countdown = 4;
            }
            float l = L[i] + fbL * fb, r = R[i] + fbR * fb;
            for (int k = 0; k < stages; ++k) { l = apL[k].process (l, aL); r = apR[k].process (r, aR); }
            fbL = l; fbR = r;
            panner.apply (l, r, c.p[pPhPan]);
            L[i] = L[i] * (1.0f - mix) + l * mix;
            R[i] = R[i] * (1.0f - mix) + r * mix;
        }
    }
private:
    double sr = 48000;
    Lfo lfo;
    Allpass1 apL[12], apR[12];
    Panner panner;
    float aL = 0, aR = 0, fbL = 0, fbR = 0;
    int countdown = 0;
};

// ---------------------------------------------------------------- 6. Flanger
class Flanger : public Module
{
public:
    void prepare (double s) override { sr = s; dl.prepare ((int) (0.03 * s)); dr.prepare ((int) (0.03 * s)); reset(); }
    void reset() override { dl.clear(); dr.clear(); }
    void process (float* L, float* R, int n, const Context& c) override
    {
        const float rate = c.p[pFlRate], depth = c.p[pFlDepth], manual = c.p[pFlManual];
        const float fb = c.p[pFlFeedback], mix = c.p[pFlMix], spread = c.p[pFlSpread] * 0.5f;
        const float ms = (float) sr * 0.001f;
        for (int i = 0; i < n; ++i)
        {
            const float ph = lfo.advance (rate, sr);
            const float dL = std::max (0.05f, manual * (1.0f + depth * 0.9f * Lfo::tri (ph))) * ms;
            const float dR = std::max (0.05f, manual * (1.0f + depth * 0.9f * Lfo::tri (ph + spread))) * ms;
            const float yl = dl.read (dL), yr = dr.read (dR);
            dl.push (std::tanh (L[i] + yl * fb));
            dr.push (std::tanh (R[i] + yr * fb));
            float wl = yl, wr = yr;
            panner.apply (wl, wr, c.p[pFlPan]);
            L[i] = L[i] * (1.0f - mix) + wl * mix;
            R[i] = R[i] * (1.0f - mix) + wr * mix;
        }
    }
private:
    double sr = 48000;
    Lfo lfo;
    DelayLine dl, dr;
    Panner panner;
};

// ---------------------------------------------------------------- 7. Chorus (BBD style, 1-3 voices, stereo)
class Chorus : public Module
{
public:
    void prepare (double s) override { sr = s; dl.prepare ((int) (0.05 * s)); dr.prepare ((int) (0.05 * s)); reset(); }
    void reset() override { dl.clear(); dr.clear(); lpL = lpR = 0; }
    void process (float* L, float* R, int n, const Context& c) override
    {
        const float rate = c.p[pChRate], depth = c.p[pChDepth], mix = c.p[pChMix], width = c.p[pChWidth];
        const int voices = std::clamp ((int) c.p[pChVoices], 0, 2) + 1;
        const float lpc = onePoleCoef (2000.0f * std::exp2 (c.p[pChTone] * 3.0f), sr);
        const float ms = (float) sr * 0.001f;
        for (int i = 0; i < n; ++i)
        {
            const float ph = lfo.advance (rate, sr);
            dl.push (L[i]); dr.push (R[i]);
            float wl = 0, wr = 0;
            for (int v = 0; v < voices; ++v)
            {
                const float vp = ph + (float) v / (float) voices;
                const float base = (7.0f + 4.0f * (float) v) * ms, mod = depth * 3.0f * ms;
                wl += dl.read (base + mod * Lfo::tri (vp));
                wr += dr.read (base + mod * Lfo::tri (vp + 0.5f * width));
            }
            wl /= (float) voices; wr /= (float) voices;
            lpL += (wl - lpL) * lpc; lpR += (wr - lpR) * lpc;
            const float makeup = 1.0f + 0.8f * mix;
            float cl = lpL, cr = lpR;
            panner.apply (cl, cr, c.p[pChPan]);
            L[i] = (L[i] * (1.0f - mix) + cl * mix) * makeup;
            R[i] = (R[i] * (1.0f - mix) + cr * mix) * makeup;
        }
    }
private:
    double sr = 48000;
    Lfo lfo;
    DelayLine dl, dr;
    Panner panner;
    float lpL = 0, lpR = 0;
};

// ---------------------------------------------------------------- 8. Tremolo
class Tremolo : public Module
{
public:
    void prepare (double s) override { sr = s; reset(); }
    void reset() override { lpL = lpR = 0; optoL = optoR = 1; }
    void process (float* L, float* R, int n, const Context& c) override
    {
        const int sync = (int) c.p[pTrSync];
        const float rate = sync > 0 ? (float) (c.bpm / 60.0 / syncBeats (sync, false)) : c.p[pTrRate];
        const float depth = c.p[pTrDepth], stereo = c.p[pTrStereo] * 0.5f;
        const int shape = (int) c.p[pTrShape];
        const float split = onePoleCoef (700.0f, sr);
        const float optoA = timeCoef (4.0f, sr), optoR_ = timeCoef (35.0f, sr);
        for (int i = 0; i < n; ++i)
        {
            const float ph = lfo.advance (rate, sr);
            auto wave = [&] (float p)
            {
                switch (shape)
                {
                    case 1:  return Lfo::tri (p);
                    case 2:
                    case 4:  return std::tanh (5.0f * Lfo::sine (p)) / std::tanh (5.0f);
                    default: return Lfo::sine (p);
                }
            };
            float wl = wave (ph), wr = wave (ph + stereo);
            if (shape == 4)   // opto: lamp + photocell smear the square
            {
                optoL += (wl - optoL) * (wl > optoL ? optoA : optoR_); wl = optoL;
                optoR += (wr - optoR) * (wr > optoR ? optoA : optoR_); wr = optoR;
            }
            if (shape == 3)   // harmonic: bass and treble pulse in opposite phase
            {
                lpL += (L[i] - lpL) * split; lpR += (R[i] - lpR) * split;
                const float hl = L[i] - lpL, hr = R[i] - lpR;
                L[i] = (lpL * (1.0f - depth * (0.5f - 0.5f * wl)) + hl * (1.0f - depth * (0.5f + 0.5f * wl))) * 1.15f;
                R[i] = (lpR * (1.0f - depth * (0.5f - 0.5f * wr)) + hr * (1.0f - depth * (0.5f + 0.5f * wr))) * 1.15f;
            }
            else
            {
                const float makeup = 1.0f + depth * 0.3f;
                L[i] *= (1.0f - depth * (0.5f - 0.5f * wl)) * makeup;
                R[i] *= (1.0f - depth * (0.5f - 0.5f * wr)) * makeup;
            }
            panner.apply (L[i], R[i], c.p[pTrPan]);
        }
    }
private:
    double sr = 48000;
    Lfo lfo;
    float lpL = 0, lpR = 0, optoL = 1, optoR = 1;
    Panner panner;
};

// ---------------------------------------------------------------- 9. Rotary speaker (Leslie)
class Rotary : public Module
{
public:
    void prepare (double s) override
    {
        sr = s;
        horn.prepare ((int) (0.01 * s)); drum.prepare ((int) (0.01 * s));
        reset();
    }
    void reset() override { horn.clear(); drum.clear(); xover.reset(); hornLpL = hornLpR = 0; }
    void process (float* L, float* R, int n, const Context& c) override
    {
        const int mode = (int) c.p[pRtSpeed];
        const float accel = c.p[pRtAccel];
        const float hornTarget = mode == 2 ? 6.7f : mode == 1 ? 0.83f : 0.0f;
        const float drumTarget = mode == 2 ? 5.6f : mode == 1 ? 0.67f : 0.0f;
        // the light horn spins up fast; the heavy drum takes seconds
        const float hCoef = timeCoef ((hornTarget > hornSpeed ? 600.0f : 1200.0f) * accel, sr);
        const float dCoef = timeCoef ((drumTarget > drumSpeed ? 3500.0f : 4500.0f) * accel, sr);
        const float bal = c.p[pRtBalance];
        const float hornGain = std::min (1.0f, 1.0f + bal), drumGain = std::min (1.0f, 1.0f - bal);
        const float micAng = c.p[pRtSpread] * kPi * 0.5f;
        const float drive = 1.0f + c.p[pRtDrive] * 6.0f, driveNorm = 1.0f / std::tanh (drive);
        const float mix = c.p[pRtMix];
        const float ms = (float) sr * 0.001f;
        xover.set (800.0f, 0.707f, sr);
        for (int i = 0; i < n; ++i)
        {
            hornSpeed += (hornTarget - hornSpeed) * hCoef;
            drumSpeed += (drumTarget - drumSpeed) * dCoef;
            hornAng += hornSpeed / (float) sr; hornAng -= std::floor (hornAng);
            drumAng += drumSpeed / (float) sr; drumAng -= std::floor (drumAng);

            const float in = std::tanh (0.5f * (L[i] + R[i]) * drive) * driveNorm;
            float lo, bp, hi;
            xover.process (in, lo, bp, hi);
            horn.push (hi + bp * 0.5f);
            drum.push (lo + bp * 0.5f);

            float out[2];
            for (int m = 0; m < 2; ++m)
            {
                const float mic = m == 0 ? -micAng : micAng;
                const float ch = std::cos (kTwoPi * hornAng - mic);
                const float cd = std::cos (kTwoPi * drumAng - mic);
                // Doppler (moving source) + directional loudness + horn beaming brightness
                float h = horn.read ((1.2f + 0.45f * ch) * ms) * (0.6f + 0.4f * ch);
                float& lp = m == 0 ? hornLpL : hornLpR;
                lp += (h - lp) * onePoleCoef (5500.0f + 4500.0f * ch, sr);
                h = lp;
                const float d = drum.read ((1.2f + 0.2f * cd) * ms) * (0.75f + 0.25f * cd);
                out[m] = h * hornGain + d * drumGain;
            }
            panner.apply (out[0], out[1], c.p[pRtPan]);
            L[i] = L[i] * (1.0f - mix) + out[0] * mix * 0.62f;
            R[i] = R[i] * (1.0f - mix) + out[1] * mix * 0.62f;
        }
    }
private:
    double sr = 48000;
    DelayLine horn, drum;
    Svf xover;
    float hornSpeed = 0.83f, drumSpeed = 0.67f, hornAng = 0, drumAng = 0.3f;
    float hornLpL = 0, hornLpR = 0;
    Panner panner;
};

// ---------------------------------------------------------------- shared helpers for the new effects

// Pitch shifter: two crossfaded grains reading a delay line at another speed (zero added latency).
// Each grain keeps its own length, which only changes while that grain is silent: no clicks or pitch blips.
// One signed phase serves both directions (delay = grain * phase, shrinking for up, growing for down), so a ratio
// that swings across 1 (pitch correction around a note) keeps every tap where it was: no jump, no click.
class Shifter
{
public:
    void prepare (double sr) { buf.prepare ((int) (0.16 * sr) + 16); maxGrain = (float) (0.12 * sr); reset(); }
    void reset() { buf.clear(); phase = 0.0f; grainA = grainB = -1.0f; }
    void push (float x) { buf.push (x); }
    float read (float ratio, float grain)
    {
        grain = std::clamp (grain, 32.0f, maxGrain);
        if (grainA < 0.0f) grainA = grainB = grain;
        const float prev = phase;
        phase += (1.0f - ratio) / grain;
        if (phase >= 1.0f || phase < 0.0f) { phase -= std::floor (phase); grainA = grain; }     // tap A restarts (silent)
        if ((prev < 0.5f) != (phase < 0.5f) && std::abs (phase - prev) < 0.5f) grainB = grain;  // tap B restarts (silent)
        auto tap = [&] (float ph, float g)
        {
            const float w = std::sin (kPi * ph);
            return buf.read (g * ph + 2.0f) * w * w;
        };
        float p2 = phase + 0.5f; p2 -= std::floor (p2);
        return tap (phase, grainA) + tap (p2, grainB);
    }
private:
    DelayLine buf;
    float phase = 0.0f, grainA = -1.0f, grainB = -1.0f, maxGrain = 4800.0f;
};

// Formant-keeping pitch shifter (PSOLA) for voices: two-period grains are cut on the voice's own pitch grid and
// laid down at the new period. Each grain plays at its original speed, so the vowel (formants) stays put and only
// the pitch moves: no chipmunk. Needs the pitch period; adds one to two periods of delay.
class PsolaShifter
{
public:
    void prepare (double sr)
    {
        maxPeriod = (float) (sr / 50.0);
        size_t n = 1; while (n < (size_t) (maxPeriod * 6.0f)) n <<= 1;
        buf.assign (n, 0.0f); mask = n - 1;
        unvoiced = (float) (0.006 * sr);
        reset();
    }
    void reset()
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        w = 0; mark = -1; next = 0.0f;
        for (auto& g : grains) g.len = 0;
    }
    void push (float x) { buf[(size_t) w & mask] = x; ++w; }
    // period: the input's pitch period in samples (<= 8: no pitch, the sound passes unshifted)
    float read (float ratio, float period)
    {
        const bool voiced = period > 8.0f;
        const float T0 = voiced ? std::clamp (period, 16.0f, maxPeriod) : unvoiced;
        next -= 1.0f;
        if (next <= 0.0f)
        {
            const int64_t T = (int64_t) std::lround (T0);
            // the newest mark whose grain (mark - T .. mark + T) is complete, stepping in whole periods so
            // every grain starts at the same point of the waveform
            if (mark < 0 || mark + T > w) mark = w - T;
            while (mark + 2 * T <= w) mark += T;
            for (auto& g : grains)
                if (g.len == 0)
                {
                    g.src = mark - T; g.len = (int) (2 * T); g.i = 0;
                    g.inc = 6.2831853f / (float) g.len;
                    break;
                }
            next += T0 / (voiced ? std::clamp (ratio, 0.5f, 2.0f) : 1.0f);
        }
        float y = 0.0f;
        for (auto& g : grains)
            if (g.len > 0)
            {
                y += buf[(size_t) (g.src + g.i) & mask] * (0.5f - 0.5f * std::cos (g.inc * (float) g.i));
                if (++g.i >= g.len) g.len = 0;
            }
        return y;
    }
private:
    struct Grain { int64_t src = 0; int len = 0, i = 0; float inc = 0.0f; };
    std::vector<float> buf;
    size_t mask = 0;
    int64_t w = 0, mark = -1;
    float next = 0.0f, maxPeriod = 960.0f, unvoiced = 288.0f;
    Grain grains[8];
};

// Schroeder allpass diffuser
struct Diffuser
{
    DelayLine d;
    float len = 100.0f;
    void prepare (int maxSamples) { d.prepare (maxSamples); }
    void clear() { d.clear(); }
    float process (float x, float g)
    {
        const float v = d.read (len);
        const float w = x + v * g;
        d.push (w);
        return v - w * g;
    }
};

// Monophonic pitch tracker: YIN on an 8 kHz copy, ~8 ms updates, down to ~36 Hz (8-string / drop tunings).
// The analysis window grows for low notes and shrinks for high ones, so both stay quick and stable.
class PitchTracker
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        dec = std::max (1, (int) std::lround (sr / 8000.0));
        dsr = sr / dec;
        maxTau = std::min (kRing - kMaxW - 4, (int) (dsr / 36.0));
        minTau = std::max (2, (int) (dsr / 1500.0));
        aa1.set (1100.0f, 0.541f, sr); aa2.set (1100.0f, 1.307f, sr);   // 4th-order Butterworth anti-alias
        reset();
    }
    void reset()
    {
        std::fill (std::begin (ring), std::end (ring), 0.0f);
        std::fill (std::begin (full), std::end (full), 0.0f);
        pos = decCount = hopCount = 0; fpos = 0;
        aa1.reset(); aa2.reset();
        restart();
        note = -1; period = 0; midiExact = 0;
    }
    // a new pick attack: forget the note so the next one is judged fresh (the old one stays in 'note' until replaced)
    void restart()
    {
        haveNote = false; pendingNote = -1; pendingCount = 0; histCount = 0; voiced = false; lastTau = 0;
        fresh = 0; fullFresh = 0;
    }
    // returns true when a new analysis finished (about every 8 ms)
    bool push (float x)
    {
        full[fpos] = x; fpos = (fpos + 1) & (kFull - 1);
        if (fullFresh < kFull) ++fullFresh;
        float lp, bp, hp, y;
        aa1.process (x, lp, bp, hp); y = lp;
        aa2.process (y, lp, bp, hp); y = lp;
        if (++decCount < dec) return false;
        decCount = 0;
        ring[pos] = y; pos = (pos + 1) & (kRing - 1);
        if (fresh < kRing) ++fresh;
        if (++hopCount < hop) return false;
        hopCount = 0;
        analyze();
        return true;
    }

    int note = -1;            // stable detected MIDI note (-1 = none yet)
    bool haveNote = false;    // a confirmed note since the last restart()
    bool voiced = false;      // a clear pitch is present right now
    bool changed = false;     // set when 'note' changed; the caller clears it
    float period = 0.0f;      // in samples at the full sample rate
    float midiExact = 0.0f;
    float confidence = 0.0f;  // 0 = noise .. 1 = perfectly periodic
    int analyses = 0;

private:
    static constexpr int kRing = 1024, kMaxW = 480, kMinW = 200, kFull = 8192;
    int hop = 64;   // decimated samples between analyses (64 = 8 ms)
public:
    void setHop (int h) { hop = std::clamp (h, 8, 64); }   // the synth listens more often: new notes sooner
    // the first reading of a new note from fewer periods (2.3 instead of 3): low notes sooner, a little less sure
    void setFastStart (bool on) { quickDiv = on ? 2.3f : 3.0f; }
private:
    float quickDiv = 3.0f;

    // YIN over the newest W samples, periods up to tauMax; returns tau (fractional) or -1, and the aperiodicity
    float yin (int W, float& aperiodicity, int tauMax, bool needDip = false)
    {
        const int N = W + tauMax;
        float* x = work;
        for (int i = 0; i < N; ++i) x[i] = ring[(pos - N + i + 4 * kRing) & (kRing - 1)];
        double e = 0.0;
        for (int i = tauMax; i < N; ++i) e += (double) x[i] * x[i];
        if (std::sqrt (e / W) < 0.002) return -1.0f;           // about -54 dBFS: silence
        double running = 0.0;
        d[0] = 1.0f;
        const int lim = std::min (tauMax, W);
        for (int tau = 1; tau <= lim; ++tau)
        {
            double sum = 0.0;
            for (int j = 0; j < W; ++j) { const float df = x[j] - x[j + tau]; sum += (double) df * df; }
            running += sum;
            d[tau] = running > 0.0 ? (float) (sum * tau / running) : 1.0f;
        }
        int best = -1;
        for (int tau = minTau; tau <= lim; ++tau)
            if (d[tau] < 0.15f)
            {
                while (tau + 1 <= lim && d[tau + 1] < d[tau]) ++tau;
                best = tau;
                break;
            }
        if (best < 0 && needDip) return -1.0f;   // short search range: the real period may lie beyond it
        if (best < 0)
        {
            float mn = 1e9f;
            for (int tau = minTau; tau <= lim; ++tau) if (d[tau] < mn) { mn = d[tau]; best = tau; }
        }
        // prefer the higher octave when it fits almost as well (avoids locking an octave low)
        for (int k = 0; k < 2; ++k)
        {
            const int half = (int) std::lround (best * 0.5f);
            if (half < minTau) break;
            int h = half;
            for (int j = std::max (minTau, half - 2); j <= half + 2; ++j) if (d[j] < d[h]) h = j;
            if (d[h] < 0.2f && d[h] < d[best] + 0.1f) best = h; else break;
        }
        aperiodicity = d[best];
        float t = (float) best;
        if (best > 1 && best < lim)
        {
            const float a = d[best - 1], b = d[best], c = d[best + 1];
            const float den = a - 2.0f * b + c;
            if (std::abs (den) > 1e-9f) t += std::clamp (0.5f * (a - c) / den, -0.5f, 0.5f);
        }
        return t;
    }

    void analyze()
    {
        ++analyses;
        // window: ~3 periods of the current note (short for high notes = fast, long for low notes = stable).
        // Right after a pick attack only audio from after the attack is used, so the old note can't leak in.
        // (a note found early by quickPath doesn't open the full window yet: that would reach back into the old note)
        const int avail = haveNote && fresh >= maxTau + 150 ? kMaxW : std::min (kMaxW, fresh - maxTau);
        if (avail < 150)
        {
            // Not enough of the new note yet for the full range (down to 36 Hz needs ~46 ms). Search only periods
            // the fresh audio already holds twice: high notes are found in ~10-20 ms, low ones wait.
            if (! quickPath()) voiced = false;
            return;
        }
        int W = lastTau > 0 ? std::clamp ((int) (3.0f * lastTau) + 32, kMinW, kMaxW) : kMinW;
        W = std::min (W, avail);
        float ap = 1.0f;
        float tau = yin (W, ap, maxTau);
        if (tau > 0 && (tau * 2.5f > (float) W || ap > 0.2f) && W < avail)   // low note or unsure: longer window
        {
            float ap2 = 1.0f;
            const int W2 = std::min (kMaxW, avail);
            const float t2 = yin (W2, ap2, maxTau);
            const bool lowNote = tau * 2.5f > (float) W;
            if (t2 > 0 && ap2 < 0.25f && (lowNote || ap2 <= ap)) { tau = t2; ap = ap2; W = W2; }
        }
        if (tau <= 0 || ap > 0.25f) { voiced = false; return; }
        if (! haveNote && tau * 2.2f > (float) W && W < kMaxW) { voiced = false; return; }   // low note: wait for ~2 periods
        voiced = true;
        confidence = 1.0f - ap;
        lastTau = tau;
        period = refine (tau * (float) dec, W);
        const float m = 69.0f + 12.0f * std::log2 ((float) sr / period / 440.0f);

        // median of the last 3 readings: ignores single-frame glitches
        hist[histCount % 3] = m; ++histCount;
        float med = m;
        if (histCount >= 3) { float a = hist[0], b = hist[1], c = hist[2]; med = std::max (std::min (a, b), std::min (std::max (a, b), c)); }
        midiExact = med;
        const int cand = (int) std::lround (med);

        if (! haveNote)
        {
            // fresh note: two readings that agree (or one very clean one) are enough
            if (cand == pendingNote || ap < 0.06f) { setNote (cand); }
            else { pendingNote = cand; pendingCount = 1; }
            return;
        }
        // hysteresis: vibrato and slightly flat/sharp notes don't flip the note
        if (std::abs (med - (float) note) <= 0.68f) { pendingCount = 0; return; }
        const bool octave = std::abs (std::abs (cand - note) - 12) == 0 || std::abs (cand - note) == 24;
        const int need = octave ? 7 : 3;   // octave jumps while a note decays are almost always errors
        if (cand == pendingNote) { if (++pendingCount >= need) setNote (cand); }
        else { pendingNote = cand; pendingCount = 1; }
    }
    // Early look at a fresh note: a clear dip within the short range only, never at its edge
    bool quickPath()
    {
        const int tauCap = std::min (maxTau, (int) ((float) fresh / quickDiv));
        const int W = std::min (kMaxW, fresh - tauCap);
        if (tauCap < 2 * minTau || W < 48) return false;
        float ap = 1.0f;
        const float tau = yin (W, ap, tauCap, true);
        if (tau <= 0 || ap > 0.12f || tau > 0.8f * (float) tauCap) return false;
        voiced = true;
        confidence = 1.0f - ap;
        lastTau = tau;
        period = refine (tau * (float) dec, W);
        const float m = 69.0f + 12.0f * std::log2 ((float) sr / period / 440.0f);
        hist[histCount % 3] = m; ++histCount;
        midiExact = m;
        const int cand = (int) std::lround (m);
        if (haveNote) return true;                          // the full analysis takes over the note changes
        if (cand == pendingNote || ap < 0.04f) setNote (cand);   // two readings that agree, or one very clean one
        else { pendingNote = cand; pendingCount = 1; }
        return true;
    }

    // Fine-tune the period on the full-rate signal around the coarse estimate (keeps high notes in tune)
    float refine (float T0, int W)
    {
        const int lo = std::max (2, (int) std::floor (T0) - dec - 1), hi = (int) std::ceil (T0) + dec + 1;
        const int Wf = std::min ({ std::max (256, (int) (3.0f * T0)), W * dec, fullFresh - hi - 2, kFull - hi - 2 });
        if (Wf < 64) return T0;
        float dv[64];
        const int n = std::min (63, hi - lo);
        for (int k = 0; k <= n; ++k)
        {
            const int L = lo + k;
            double sum = 0.0;
            const int start = fpos - Wf - L;
            for (int j = 0; j < Wf; ++j)
            {
                const float a = full[(start + j + 8 * kFull) & (kFull - 1)];
                const float b = full[(start + j + L + 8 * kFull) & (kFull - 1)];
                sum += (double) (a - b) * (a - b);
            }
            dv[k] = (float) sum;
        }
        int best = 0;
        for (int k = 1; k <= n; ++k) if (dv[k] < dv[best]) best = k;
        float t = (float) (lo + best);
        if (best > 0 && best < n)
        {
            const float a = dv[best - 1], b = dv[best], c = dv[best + 1];
            const float den = a - 2.0f * b + c;
            if (den > 1e-12f) t += std::clamp (0.5f * (a - c) / den, -0.5f, 0.5f);
        }
        return std::abs (t - T0) <= (float) dec + 1.0f ? t : T0;
    }

    void setNote (int n)
    {
        if (n != note || ! haveNote) changed = true;
        note = n; haveNote = true; pendingCount = 0; pendingNote = n;
    }

    double sr = 48000, dsr = 8000;
    int dec = 6, maxTau = 222, minTau = 5;
    float ring[kRing] {}, work[kRing] {}, d[kRing] {};
    int pos = 0, decCount = 0, hopCount = 0;
    Svf aa1, aa2;
    int pendingNote = -1, pendingCount = 0, histCount = 0, fresh = kRing;
    float full[kFull] {};
    int fpos = 0, fullFresh = kFull;
    float hist[3] {}, lastTau = 0;
};

// Key finder: Krumhansl-Kessler profiles. Returns key 0..11, isMinor; or root-only when one note dominates.
struct KeyGuess { int key = 0; int minor = -1; };   // minor: -1 = only the root was learned, 0 = major, 1 = minor
inline KeyGuess guessKey (const double (&hist)[12])
{
    static const double maj[12] { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static const double mnr[12] { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    double total = 0, top = 0; int topPc = 0;
    for (int i = 0; i < 12; ++i) { total += hist[i]; if (hist[i] > top) { top = hist[i]; topPc = i; } }
    KeyGuess g;
    if (total <= 0) return g;
    if (top / total > 0.5) { g.key = topPc; g.minor = -1; return g; }   // you played the root note
    auto corr = [&] (const double* prof, int key)
    {
        double mx = 0, my = 0;
        for (int i = 0; i < 12; ++i) { mx += hist[(i + key) % 12]; my += prof[i]; }
        mx /= 12; my /= 12;
        double sxy = 0, sxx = 0, syy = 0;
        for (int i = 0; i < 12; ++i)
        {
            const double a = hist[(i + key) % 12] - mx, b = prof[i] - my;
            sxy += a * b; sxx += a * a; syy += b * b;
        }
        return sxx > 0 ? sxy / std::sqrt (sxx * syy) : 0.0;
    };
    double best = -2;
    for (int k = 0; k < 12; ++k)
    {
        const double cm = corr (maj, k), cn = corr (mnr, k);
        if (cm > best) { best = cm; g.key = k; g.minor = 0; }
        if (cn > best) { best = cn; g.key = k; g.minor = 1; }
    }
    return g;
}

// ---------------------------------------------------------------- 10. Delay: 8 types, 4 stereo modes, ducking
class Delay : public Module
{
public:
    bool hasTrails() const override { return true; }
    void prepare (double s) override
    {
        sr = s;
        dl.prepare ((int) (5.5 * s)); dr.prepare ((int) (5.5 * s));
        shL.prepare (s); shR.prepare (s);
        static const float cloudMs[3] { 7.1f, 11.3f, 17.9f };
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < 3; ++k)
            {
                cloud[c][k].prepare ((int) (0.03 * s));
                cloud[c][k].len = cloudMs[k] * (c == 0 ? 1.0f : 1.13f) * 0.001f * (float) s;
            }
        reset();
    }
    void reset() override
    {
        dl.clear(); dr.clear(); shL.reset(); shR.reset();
        for (auto& c : cloud) for (auto& d : c) d.clear();
        lpL = lpR = hpL = hpR = 0; revL = revR = 0; curD = -1; drift = 0; duckEnv = 0; holdL = holdR = 0; crushCount = 0;
    }
    void process (float* L, float* R, int n, const Context& c) override
    {
        const int sync = (int) c.p[pDlSync];
        const float ms = sync > 0 ? (float) (60000.0 / c.bpm * syncBeats (sync, true)) : c.p[pDlTime];
        const float target = std::clamp (ms, 20.0f, 2500.0f) * 0.001f * (float) sr;
        if (curD < 0) curD = target;
        const int type = (int) c.p[pDlMode], stereo = (int) c.p[pDlStereo];
        const float fb = c.p[pDlFeedback], mix = c.p[pDlMix], tone = c.p[pDlTone], mod = c.p[pDlMod];
        const float spread = c.p[pDlSpread], duck = c.p[pDlDuck];
        float lo, hi, hpHz = 40.0f;
        switch (type)
        {
            case 1:  lo = 1200.0f; hi = 4500.0f; break;                    // analog (BBD): dark
            case 2:  lo = 2000.0f; hi = 8000.0f; hpHz = 140.0f; break;     // tape
            case 4:  lo = 700.0f;  hi = 3500.0f; hpHz = 300.0f; break;     // lo-fi: telephone-ish
            case 5:  lo = 3000.0f; hi = 16000.0f; break;                   // crystal
            case 7:  lo = 2000.0f; hi = 12000.0f; break;                   // cloud
            default: lo = 3000.0f; hi = 18000.0f; break;                   // digital, reverse, multi-tap
        }
        const float lpc = onePoleCoef (lo * std::pow (hi / lo, tone), sr);
        const float hpc = onePoleCoef (hpHz, sr);
        const float glide = timeCoef (type == 0 || type == 6 ? 60.0f : 180.0f, sr);
        const bool saturate = type == 1 || type == 2 || type == 4;
        const float ms1 = (float) sr * 0.001f;
        const float duckA = timeCoef (5.0f, sr), duckR = timeCoef (250.0f, sr);
        const float wideMul = stereo == 2 ? 1.0f + 0.25f * spread : 1.0f;

        for (int i = 0; i < n; ++i)
        {
            curD += (target - curD) * glide;
            const float inL = L[i], inR = R[i], mid = 0.5f * (inL + inR);

            float m = 0.0f;
            const float p1 = wow.advance (type == 2 ? 0.45f : 0.6f, sr);
            const float p2 = flutter.advance (6.3f, sr);
            if (type == 2)
            {
                drift += (noise() * 0.5f - drift) * 0.0005f;
                m = mod * (3.0f * Lfo::sine (p1) + 0.25f * Lfo::sine (p2) + 4.0f * drift) * ms1;
            }
            else
                m = mod * (type == 1 ? 2.0f : 1.2f) * Lfo::sine (p1) * ms1;
            const float dL = std::max (2.0f, curD + m);
            const float dR = std::max (2.0f, curD * wideMul + m);

            // ---- read the echoes
            float yl, yr, srcL, srcR;
            if (type == 3)   // reverse: replay each chunk backwards (two overlapping sin^2 windows)
            {
                yl = reverseRead (dl, revL, std::max (64.0f, curD));
                yr = stereo == 3 ? yl : reverseRead (dr, revR, std::max (64.0f, curD * wideMul));
                srcL = yl; srcR = yr;
            }
            else if (type == 6)   // multi-tap: rhythmic taps at 1/4, 2/4, 3/4 and the full time
            {
                const float t1 = dl.read (0.25f * dL), t2 = dl.read (0.5f * dL), t3 = dl.read (0.75f * dL), t4 = dl.read (dL);
                const float a = 0.6f * t1 + 0.35f * t3 + 0.8f * t4, b = 0.6f * t2 + 0.35f * t3 + 0.8f * t4;
                const float mm = 0.5f * (a + b);
                yl = mm + (a - mm) * spread; yr = mm + (b - mm) * spread;
                srcL = srcR = t4;
            }
            else
            {
                yl = dl.read (dL);
                yr = stereo == 3 ? yl : dr.read (dR);
                srcL = yl; srcR = yr;
            }

            // ---- feedback path
            lpL += (srcL - lpL) * lpc; lpR += (srcR - lpR) * lpc;
            hpL += (lpL - hpL) * hpc; hpR += (lpR - hpR) * hpc;
            float fL = lpL - hpL, fR = lpR - hpR;
            if (type == 4)   // lo-fi: crunchy 8-bit and a lower sample rate
            {
                if (crushCount-- <= 0) { holdL = std::round (fL * 128.0f) / 128.0f; holdR = std::round (fR * 128.0f) / 128.0f; crushCount = 2; }
                fL = holdL; fR = holdR;
            }
            if (type == 5)   // crystal: every repeat climbs an octave
            {
                shL.push (fL); shR.push (fR);
                fL = 0.25f * fL + 0.9f * shL.read (2.0f, 0.04f * (float) sr);
                fR = 0.25f * fR + 0.9f * shR.read (2.0f, 0.043f * (float) sr);
            }
            if (type == 7)   // cloud: each echo is smeared into a wash
                for (int k = 0; k < 3; ++k) { fL = cloud[0][k].process (fL, 0.6f); fR = cloud[1][k].process (fR, 0.6f); }
            fL *= fb; fR *= fb;
            if (saturate) { fL = std::tanh (fL * 1.3f) / 1.3f; fR = std::tanh (fR * 1.3f) / 1.3f; }
            else { if (std::abs (fL) > 1.0f) fL = std::tanh (fL); if (std::abs (fR) > 1.0f) fR = std::tanh (fR); }

            // ---- write, according to the stereo mode
            if (type == 6 || stereo == 3) { dl.push (mid + fL); dr.push (0.0f); }
            else if (stereo == 1)         { dl.push (mid + fR); dr.push (fL); }                         // ping-pong
            else if (stereo == 2)         { dl.push (inL + 0.85f * fL + 0.15f * fR); dr.push (inR + 0.85f * fR + 0.15f * fL); }   // wide
            else                          { dl.push (inL + fL); dr.push (inR + fR); }                   // true stereo

            // ---- output (ping-pong spread sets how hard the bounces pan)
            float wl = yl, wr = yr;
            if (stereo == 1 && type != 6)
            {
                const float a = 0.5f + 0.5f * spread, b = 0.5f - 0.5f * spread;
                wl = yl * a + yr * b; wr = yr * a + yl * b;
            }
            const float am = std::abs (mid);
            duckEnv += (am - duckEnv) * (am > duckEnv ? duckA : duckR);
            const float duckGain = 1.0f - duck * 0.9f * std::min (1.0f, duckEnv * 8.0f);
            panner.apply (wl, wr, c.p[pDlPan]);
            L[i] += wl * mix * duckGain;
            R[i] += wr * mix * duckGain;
        }
    }
private:
    float reverseRead (const DelayLine& line, float& posState, float T)
    {
        posState += 1.0f; if (posState >= T) posState -= T;
        const float s1 = posState, s2 = std::fmod (posState + 0.5f * T, T);
        const float w = std::sin (kPi * s1 / T), w1 = w * w;
        return line.read (2.0f * s1 + 1.0f) * w1 + line.read (2.0f * s2 + 1.0f) * (1.0f - w1);
    }
    float noise() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (float) (int32_t) rng / 2147483648.0f; }
    double sr = 48000;
    DelayLine dl, dr;
    Shifter shL, shR;
    Panner panner;
    Diffuser cloud[2][3];
    Lfo wow, flutter;
    float lpL = 0, lpR = 0, hpL = 0, hpR = 0, revL = 0, revR = 0, curD = -1, drift = 0, duckEnv = 0, holdL = 0, holdR = 0;
    int crushCount = 0;
    uint32_t rng = 0x1234567u;
};

// ---------------------------------------------------------------- 11. Reverb
// Studio-style algorithmic reverb (aimed at Valhalla / Strymon territory):
//   predelay -> early reflections -> input diffusion -> 16-line feedback delay network.
//   Every line is slowly modulated by its own smooth random LFO and contains its own allpass diffuser,
//   so echo density keeps building and the tail never settles into metallic resonances.
//   Decay is two-band (Bass multiplier for the lows) plus high damping (Tone). True stereo in and out.
struct SmoothRandom   // smooth random LFO: eases from one random target to the next
{
    float a = 0, b = 0, ph = 0; uint32_t r = 1;
    float rnd() { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return (float) (int32_t) r / 2147483648.0f; }
    void init (uint32_t seed) { r = seed | 1u; a = rnd(); b = rnd(); ph = 0.5f * (rnd() + 1.0f); }   // start mid-movement
    float next (float inc)
    {
        ph += inc;
        if (ph >= 1.0f) { ph -= 1.0f; a = b; b = rnd(); }
        return a + (b - a) * ph * ph * (3.0f - 2.0f * ph);   // smoothstep: same shape as a cosine ease, far cheaper
    }
};

class Reverb : public Module
{
public:
    bool hasTrails() const override { return true; }
    void prepare (double s) override
    {
        sr = s;
        const float k = (float) (s / 1000.0);
        for (auto* p : { &preL, &preR }) p->prepare ((int) (0.4 * s));
        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < 6; ++i) inDiff[c][i].prepare ((int) (kInMs[i] * 1.6f * k) + 8);
            for (int i = 0; i < 6; ++i) longDiff[c][i].prepare ((int) (kLongMs[i] * 1.6f * k) + 8);
        }
        for (int i = 0; i < N; ++i)
        {
            line[i].prepare ((int) (kLineMs[i] * kMaxSize * k) + 128);
            lineAp[i].prepare ((int) (kApMs[i] * kMaxSize * k) + 16);
        }
        { const float el2[4] { 2.9f, 6.3f, 3.4f, 7.1f }; for (int i = 0; i < 4; ++i) { erDiff[i].prepare ((int) (el2[i] * k) + 8); erDiff[i].len = el2[i] * k; } }
        shimmer.prepare ((int) (0.2 * s));
        revL.prepare ((int) (3.2 * s)); revR.prepare ((int) (3.2 * s));
        for (auto& sp : springs) sp.prepare (s);
        reset();
    }
    void reset() override
    {
        preL.clear(); preR.clear(); shimmer.clear(); revL.clear(); revR.clear();
        for (auto& c : inDiff) for (auto& d : c) d.clear();
        for (auto& c : longDiff) for (auto& d : c) d.clear();
        for (auto& d : erDiff) d.clear();
        for (int i = 0; i < N; ++i) { line[i].clear(); lineAp[i].clear(); lowS[i] = hiS[i] = 0; mod[i].init (0x9E3779B9u * (uint32_t) (i + 1)); }
        for (auto& sp : springs) sp.reset();
        shimPhase = 0; shimFb = 0; bloomFb[0] = bloomFb[1] = 0;
        for (auto& v : hp) v = 0;
        gateEnv = 0; gateGain = 0; gateHold = 0; revPos = 0;
        swFast = swSlow = 0; swGain = 1; swCool = 0;
        for (auto& f : formant) f.reset();
    }

    void process (float* L, float* R, int n, const Context& c) override
    {
        const int type = (int) c.p[pRvMode];
        const float decay = c.p[pRvDecay], tone = c.p[pRvTone], mix = c.p[pRvMix], modAmt = c.p[pRvMod];
        const float width = c.p[pRvWidth], character = c.p[pRvShimmer];
        const float hpc = onePoleCoef (c.p[pRvLowCut], sr);
        pan = c.p[pRvPan];
        if (type == 0) { processSpring (L, R, n, decay, tone, mix, width, hpc); return; }

        // ---- per-type character
        struct Cfg { float sizeMin, sizeMax, rtMin, rtMax, damp, er, inG, tankG, modScale, wet; bool longDiffusion; };
        static const Cfg cfgs[13] {
            { 1, 1, 1, 1, 5000, 0, 0.6f, 0.5f, 1, 1, false },                  // spring (separate engine)
            { 0.35f, 0.75f, 0.6f, 8.0f,  6500, 0.0f,  0.75f, 0.6f,  0.8f, 1.26f, false },   // plate
            { 0.18f, 0.45f, 0.25f, 3.0f, 5000, 1.0f,  0.6f,  0.45f, 0.5f, 1.27f,  false },   // room
            { 0.35f, 0.7f,  0.4f, 5.0f,  7000, 0.6f,  0.7f,  0.55f, 0.7f, 1.42f, false },   // chamber
            { 0.6f,  1.3f,  1.0f, 16.0f, 3500, 0.35f, 0.7f,  0.55f, 1.0f, 1.33f,  false },   // hall
            { 1.1f,  2.0f,  3.0f, 25.0f, 2200, 0.2f,  0.75f, 0.6f,  1.5f, 1.45f, false },   // cathedral
            { 0.7f,  1.4f,  1.5f, 18.0f, 4500, 0.15f, 0.72f, 0.55f, 1.2f, 0.76f,  false },   // shimmer
            { 0.3f,  0.6f,  2.5f, 2.5f,  5000, 0.4f,  0.75f, 0.6f,  0.5f, 2.04f,  false },   // gated
            { 0.6f,  1.2f,  1.5f, 6.0f,  3000, 0.0f,  0.7f,  0.55f, 0.8f, 1.95f,  false },   // reverse
            { 0.7f,  1.4f,  2.0f, 16.0f, 3000, 0.0f,  0.7f,  0.55f, 1.2f, 1.41f,  true  },   // bloom
            { 1.0f,  2.0f,  3.0f, 30.0f, 2600, 0.0f,  0.75f, 0.6f,  1.8f, 1.33f, true  },   // cloud
            { 0.6f,  1.3f,  1.0f, 16.0f, 3500, 0.2f,  0.7f,  0.55f, 1.0f, 1.41f,  false },   // swell
            { 0.6f,  1.3f,  1.0f, 14.0f, 3500, 0.2f,  0.7f,  0.55f, 1.1f, 0.50f,  false },   // chorale
        };
        const Cfg& cf = cfgs[std::clamp (type, 1, 12)];
        const float size = cf.sizeMin + (cf.sizeMax - cf.sizeMin) * c.p[pRvSize];
        const float rt60 = cf.rtMin + (cf.rtMax - cf.rtMin) * decay * decay;
        const float bass = c.p[pRvBass];
        const float diffusion = c.p[pRvDiffusion];
        const float inG = cf.inG * (0.55f + 0.45f * diffusion), tankG = cf.tankG * (0.4f + 0.6f * diffusion);
        const float k = (float) (sr / 1000.0);
        const float hiCoef = onePoleCoef (cf.damp * std::exp2 ((tone - 0.5f) * 3.0f), sr);
        const float lowCoef = onePoleCoef (300.0f, sr);
        const float modDepth = modAmt * cf.modScale * 0.0012f * (float) sr;     // up to ~1.2 ms * scale
        const float modRate = c.p[pRvModRate];
        const float preD = std::max (1.0f, c.p[pRvPredelay] * 0.001f * (float) sr);

        float len[N], gMid[N], gLow[N];
        for (int i = 0; i < N; ++i)
        {
            lineAp[i].len = std::min ((float) lineApCap (i), kApMs[i] * size * k);
            len[i] = std::min ((float) lineCap (i) - modDepth - 8.0f, kLineMs[i] * size * k);
            const float total = (len[i] + lineAp[i].len) / (float) sr;
            gMid[i] = std::pow (10.0f, -3.0f * total / rt60);
            gLow[i] = std::pow (10.0f, -3.0f * total / (rt60 * bass));
        }
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int d = 0; d < 6; ++d) inDiff[ch][d].len = kInMs[d] * k * (0.6f + 0.6f * size) * (ch ? 1.07f : 1.0f);
            for (int d = 0; d < 6; ++d) longDiff[ch][d].len = kLongMs[d] * k * (ch ? 1.09f : 1.0f);
        }
        const float erScale = (0.5f + size) * k;
        const float shimAmt = type == 6 ? character : 0.0f;
        const float bloomAmt = type == 9 ? 0.35f + 0.55f * character : 0.0f;
        const float W = 0.05f * (float) sr;
        const int holdSamples = (int) ((0.08f + decay * 0.52f) * (float) sr);
        const float gOpen = timeCoef (2.0f, sr), gClose = timeCoef (15.0f, sr), gEnv = timeCoef (40.0f, sr);
        const float revT = (0.25f + decay * 1.25f) * (float) sr;
        const float swRise = 1.0f / ((0.15f + character * 2.0f) * (float) sr);
        if (type == 12)   // chorale: two vowel formants that glide with Character
        {
            const float v = character;
            const float f1 = 300.0f + 500.0f * (1.0f - std::abs (v - 0.5f) * 2.0f) + 100.0f * v;   // oo..ah..ee
            const float f2 = 800.0f + 1600.0f * v;
            formant[0].set (f1, 6.0f, sr); formant[1].set (f1, 6.0f, sr);
            formant[2].set (f2, 8.0f, sr); formant[3].set (f2, 8.0f, sr);
        }

        for (int i = 0; i < n; ++i)
        {
            // ---- predelay + early reflections (also fed into the tank: walls become the start of the tail)
            preL.push (L[i] + (shimFb * shimAmt + bloomFb[0] * bloomAmt) * 0.45f);
            preR.push (R[i] + (shimFb * shimAmt + bloomFb[1] * bloomAmt) * 0.45f);
            float xl = preL.read (preD), xr = preR.read (preD);
            float el = 0, er = 0;
            if (cf.er > 0.0f)
                for (int t = 0; t < 12; ++t)
                {
                    el += preL.read (preD + kErMsL[t] * erScale) * kErG[t];
                    er += preR.read (preD + kErMsR[t] * erScale) * kErG[(t + 5) % 12];
                }
            el *= cf.er * 0.35f; er *= cf.er * 0.35f;
            if (cf.er > 0.0f) { el = erDiff[0].process (erDiff[1].process (el, 0.6f), 0.6f); er = erDiff[2].process (erDiff[3].process (er, 0.6f), 0.6f); }
            xl += el * 0.5f; xr += er * 0.5f;

            // ---- input diffusion (long chains for Bloom/Cloud: the swell)
            if (cf.longDiffusion)
            {
                const float lg = type == 10 ? 0.55f + 0.25f * character : 0.62f;
                for (int d = 0; d < 6; ++d) { xl = longDiff[0][d].process (xl, lg); xr = longDiff[1][d].process (xr, lg); }
            }
            for (int d = 0; d < 6; ++d) { xl = inDiff[0][d].process (xl, inG); xr = inDiff[1][d].process (xr, inG); }

            // ---- the tank
            float y[N];
            for (int j = 0; j < N; ++j)
            {
                const float m = modDepth > 0.0f ? modDepth * mod[j].next (modRate * kModJitter[j] / (float) sr) : 0.0f;
                float v = line[j].read (len[j] + m);
                v = lineAp[j].process (v, tankG);
                lowS[j] += (v - lowS[j]) * lowCoef;                       // two-band decay
                v = gMid[j] * v + (gLow[j] - gMid[j]) * lowS[j];
                hiS[j] += (v - hiS[j]) * hiCoef;                          // high damping
                y[j] = hiS[j];
            }
            // 16x16 Hadamard mix
            float h[N];
            for (int j = 0; j < N; ++j) h[j] = y[j];
            for (int st = 1; st < N; st *= 2)
                for (int a2 = 0; a2 < N; a2 += 2 * st)
                    for (int b2 = a2; b2 < a2 + st; ++b2) { const float p0 = h[b2], q0 = h[b2 + st]; h[b2] = p0 + q0; h[b2 + st] = p0 - q0; }
            for (int j = 0; j < N; ++j)
            {
                const float in = (j % 2 == 0 ? xl : xr) * kInSign[j] * 0.35f;
                line[j].push (in + h[j] * 0.25f);
            }
            float wl = 0, wr = 0;
            for (int j = 0; j < N; j += 2) { wl += y[j] * kOutSign[j]; wr += y[j + 1] * kOutSign[j + 1]; }
            wl = wl * 0.42f + el + xl * 0.3f; wr = wr * 0.42f + er + xr * 0.3f;

            if (type == 6 || type == 9)   // shimmer (+1 octave) / bloom (the tail feeds itself and swells)
            {
                if (type == 6)
                {
                    shimmer.push (0.5f * (wl + wr));
                    shimPhase += 1.0f / W; shimPhase -= std::floor (shimPhase);
                    const float p2 = shimPhase + 0.5f - std::floor (shimPhase + 0.5f);
                    const float sa = std::sin (kPi * shimPhase), sb = std::sin (kPi * p2);
                    shimFb = shimmer.read (W * (1.0f - shimPhase) + 2.0f) * sa * sa + shimmer.read (W * (1.0f - p2) + 2.0f) * sb * sb;
                }
                else { bloomFb[0] = std::tanh (wl); bloomFb[1] = std::tanh (wr); }
            }
            if (type == 7)   // gated: big and dense while you play, chopped off shortly after
            {
                const float a = 0.5f * (std::abs (L[i]) + std::abs (R[i]));
                gateEnv += (a - gateEnv) * (a > gateEnv ? 0.5f : gEnv);
                if (gateEnv > 0.004f) gateHold = holdSamples; else if (gateHold > 0) --gateHold;
                const float tgt = gateHold > 0 ? 1.0f : 0.0f;
                gateGain += (tgt - gateGain) * (tgt > gateGain ? gOpen : gClose);
                wl *= gateGain; wr *= gateGain;
            }
            if (type == 8)   // reverse: the tail swells up backwards
            {
                revL.push (wl); revR.push (wr);
                revPos += 1.0f; if (revPos >= revT) revPos -= revT;
                const float s1 = revPos, s2 = std::fmod (revPos + 0.5f * revT, revT);
                const float w = std::sin (kPi * s1 / revT), w1 = w * w;
                wl = revL.read (2.0f * s1 + 1.0f) * w1 + revL.read (2.0f * s2 + 1.0f) * (1.0f - w1);
                wr = revR.read (2.0f * s1 + 1.0f) * w1 + revR.read (2.0f * s2 + 1.0f) * (1.0f - w1);
            }
            if (type == 11)   // swell: every new note's reverb fades in (Character = how slowly)
            {
                const float a = 0.5f * (std::abs (L[i]) + std::abs (R[i]));
                swFast += (a - swFast) * (a > swFast ? 0.3f : 0.002f);
                swSlow += (a - swSlow) * (a > swSlow ? 0.0015f : 0.0002f);
                if (swCool > 0) --swCool;
                if (swCool == 0 && swFast > 0.004f && swFast > swSlow * 2.0f) { swGain = 0.0f; swCool = (int) (0.08 * sr); }
                swGain = std::min (1.0f, swGain + swRise);
                const float g = swGain * swGain;
                wl *= g; wr *= g;
            }
            if (type == 12)   // chorale: the tail sings through vowel formants
            {
                float lp, bp, hpv;
                formant[0].process (wl, lp, bp, hpv); float fl = bp;
                formant[2].process (wl, lp, bp, hpv); fl += bp * 0.7f;
                formant[1].process (wr, lp, bp, hpv); float fr = bp;
                formant[3].process (wr, lp, bp, hpv); fr += bp * 0.7f;
                wl = wl * 0.3f + fl * 1.6f; wr = wr * 0.3f + fr * 1.6f;
            }

            finish (wl, wr, width, hpc);
            panner.apply (wl, wr, pan);
            L[i] += wl * mix * cf.wet;
            R[i] += wr * mix * cf.wet;
        }
    }

private:
    static constexpr int N = 16;
    static constexpr float kMaxSize = 2.05f;
    // line lengths (ms at size 1): spread 31..109 ms, mutually prime-ish
    static constexpr float kLineMs[N] { 31.1f, 33.7f, 37.9f, 41.3f, 44.9f, 49.7f, 53.3f, 58.1f,
                                        62.9f, 67.3f, 72.7f, 78.5f, 84.1f, 91.3f, 99.7f, 109.1f };
    static constexpr float kApMs[N]   { 3.1f, 4.3f, 5.3f, 3.7f, 6.1f, 4.7f, 7.3f, 5.9f,
                                        8.3f, 6.7f, 9.1f, 7.9f, 10.3f, 8.9f, 11.9f, 9.7f };
    static constexpr float kInMs[6]   { 1.37f, 2.53f, 4.77f, 7.19f, 11.3f, 16.9f };
    static constexpr float kLongMs[6] { 41.0f, 53.0f, 67.0f, 83.0f, 101.0f, 127.0f };
    static constexpr float kErMsL[12] { 4.3f, 7.9f, 11.2f, 15.7f, 19.1f, 23.8f, 28.4f, 33.0f, 39.5f, 46.1f, 53.7f, 61.9f };
    static constexpr float kErMsR[12] { 5.1f, 8.8f, 12.6f, 14.9f, 20.7f, 25.3f, 27.1f, 35.2f, 41.8f, 44.6f, 56.3f, 64.4f };
    static constexpr float kErG[12]   { 0.84f, -0.71f, 0.62f, 0.55f, -0.49f, 0.43f, -0.38f, 0.33f, 0.29f, -0.25f, 0.21f, -0.18f };
    static constexpr float kInSign[N] { 1, 1, -1, 1, 1, -1, -1, 1, -1, 1, 1, -1, 1, -1, 1, 1 };
    static constexpr float kOutSign[N]{ 1, 1, -1, -1, 1, -1, 1, 1, -1, 1, -1, -1, 1, 1, -1, 1 };
    static constexpr float kModJitter[N] { 0.71f, 1.13f, 0.89f, 1.31f, 0.97f, 0.79f, 1.21f, 1.03f,
                                           0.83f, 1.17f, 0.93f, 1.27f, 0.77f, 1.07f, 0.87f, 1.19f };

    int lineCap (int i) const { return line[i].capacity(); }
    int lineApCap (int i) const { return lineAp[i].d.capacity() - 4; }

    // stereo width (mid/side) + 12 dB/oct low cut on the wet signal
    void finish (float& wl, float& wr, float width, float hpc)
    {
        const float m = 0.5f * (wl + wr), s = 0.5f * (wl - wr) * width;
        wl = m + s; wr = m - s;
        hp[0] += (wl - hp[0]) * hpc; hp[1] += (wr - hp[1]) * hpc;
        const float l1 = wl - hp[0], r1 = wr - hp[1];
        hp[2] += (l1 - hp[2]) * hpc; hp[3] += (r1 - hp[3]) * hpc;
        wl = l1 - hp[2]; wr = r1 - hp[3];
    }

    // Spring tank: 3 springs, each = stretched allpass chain (the "drip"/chirp) inside a feedback delay
    struct Spring
    {
        static constexpr int kStages = 24, kStretch = 6;
        float buf[kStages][kStretch * 2] {};
        int pos = 0;
        DelayLine loop;
        float lp = 0, loopLen = 1000;
        void prepare (double s) { loop.prepare ((int) (0.1 * s)); reset(); }
        void reset() { loop.clear(); lp = 0; for (auto& b : buf) for (auto& v : b) v = 0; pos = 0; }
        float process (float in, float a, float g, float lpc)
        {
            const float v = loop.read (loopLen);
            lp += (v - lp) * lpc;
            float x = in + lp * g;
            for (int s = 0; s < kStages; ++s)
            {
                const int xi = pos % kStretch, yi = kStretch + pos % kStretch;
                const float xk = buf[s][xi], yk = buf[s][yi];
                const float y = a * x + xk - a * yk;
                buf[s][xi] = x; buf[s][yi] = y;
                x = y;
            }
            pos = (pos + 1) % kStretch;
            loop.push (std::tanh (x));
            return v;
        }
    };

    void processSpring (float* L, float* R, int n, float decay, float tone, float mix, float width, float hpc)
    {
        static const float lens[3] { 0.0337f, 0.0411f, 0.0379f };
        const float rt = 1.0f + decay * 3.5f;
        const float lpc = onePoleCoef (2500.0f + tone * 4000.0f, sr);
        const float springHp = onePoleCoef (250.0f, sr);
        float g[3];
        for (int k = 0; k < 3; ++k)
        {
            springs[k].loopLen = lens[k] * (float) sr;
            g[k] = std::pow (10.0f, -3.0f * lens[k] / rt);
        }
        for (int i = 0; i < n; ++i)
        {
            const float s0 = springs[0].process (std::tanh (L[i] * 1.5f), 0.62f, g[0], lpc);
            const float s1 = springs[1].process (std::tanh (0.5f * (L[i] + R[i]) * 1.5f), 0.58f, g[1], lpc);
            const float s2 = springs[2].process (std::tanh (R[i] * 1.5f), 0.65f, g[2], lpc);
            float wl = s0 + 0.6f * s1, wr = s2 + 0.6f * s1;
            springLp[0] += (wl - springLp[0]) * springHp; springLp[1] += (wr - springLp[1]) * springHp;
            wl -= springLp[0]; wr -= springLp[1];
            finish (wl, wr, width, hpc);
            panner.apply (wl, wr, pan);
            L[i] += wl * mix * 0.9f;
            R[i] += wr * mix * 0.9f;
        }
    }

    double sr = 48000;
    DelayLine preL, preR, shimmer, revL, revR;
    Diffuser inDiff[2][6], longDiff[2][6], erDiff[4];
    DelayLine line[N];
    Diffuser lineAp[N];
    SmoothRandom mod[N];
    float lowS[N] {}, hiS[N] {}, hp[4] {}, springLp[2] {};
    float shimPhase = 0, shimFb = 0, bloomFb[2] {}, gateEnv = 0, gateGain = 0, revPos = 0;
    float swFast = 0, swSlow = 0, swGain = 1;
    int gateHold = 0, swCool = 0;
    Svf formant[4];
    Spring springs[3];
    Panner panner;
    float pan = 0.0f;
};

// ---------------------------------------------------------------- 12. Wah pedal
class PedalWah : public Module
{
public:
    void prepare (double s) override { sr = s; reset(); }
    void reset() override { fl.reset(); fr.reset(); pos = -1; env = 0; countdown = 0; }
    void process (float* L, float* R, int n, const Context& c) override
    {
        struct Model { float fmin, fmax, q, lpMix; };
        static const Model models[3] {
            { 350.0f, 2200.0f, 5.5f, 0.30f },   // Cry Baby
            { 450.0f, 1700.0f, 3.8f, 0.45f },   // Vox: smoother, more vocal
            { 250.0f, 3500.0f, 7.0f, 0.20f },   // Wide: modern, extended range
        };
        const Model& md = models[std::clamp ((int) c.p[pPwModel], 0, 2)];
        const int mode = (int) c.p[pPwMode];
        const float q = md.q * c.p[pPwQ];
        const float level = dbToGain (c.p[pPwLevel]) / (1.0f + 0.12f * q);
        const float smooth = timeCoef (15.0f, sr), envA = timeCoef (4.0f, sr), envR = timeCoef (120.0f, sr);
        if (pos < 0) pos = mode == 0 ? c.p[pPwPedal] : 0.5f;
        for (int i = 0; i < n; ++i)
        {
            float target;
            if (mode == 1) target = 0.5f + 0.5f * Lfo::sine (lfo.advance (c.p[pPwRate], sr));
            else if (mode == 2)
            {
                const float a = 0.5f * (std::abs (L[i]) + std::abs (R[i]));
                env += (a - env) * (a > env ? envA : envR);
                target = std::clamp (env * c.p[pPwSens] * 12.0f, 0.0f, 1.0f);
            }
            else target = c.p[pPwPedal];
            pos += (target - pos) * smooth;
            if (--countdown <= 0)
            {
                const float fc = md.fmin * std::pow (md.fmax / md.fmin, pos);   // wah pots are log-taper
                fl.set (fc, q, sr); fr.set (fc, q, sr);
                countdown = 4;
            }
            float lp, bp, hp;
            const float heel = 1.0f - pos;
            const float g = level * 1.6f * (1.0f + 0.8f * heel * heel);   // keep the heel (bass) position usable
            fl.process (L[i], lp, bp, hp);
            L[i] = (bp * fl.k * 2.2f + lp * md.lpMix) * g;
            fr.process (R[i], lp, bp, hp);
            R[i] = (bp * fr.k * 2.2f + lp * md.lpMix) * g;
        }
    }
private:
    double sr = 48000;
    Svf fl, fr;
    Lfo lfo;
    float pos = -1, env = 0;
    int countdown = 0;
};

// ---------------------------------------------------------------- 13. Harmonizer (pitch-tracked, in key)
// At every pick attack the harmony voices duck out until the new note is confirmed, then fade in on the
// right pitch: no burst of the previous interval, no warble while the tracker makes up its mind.
// ---------------------------------------------------------------- chord harmonizer (Playing: Chords)
// One pitch tracker can't follow a chord, and shifting the whole chord by one interval puts the other notes
// outside the key. Here every note of the chord moves by its own interval in the scale (a 3rd above C is E,
// above E is G, above G is B):
//  1. which notes sound: a ~170 ms spectrum (fine enough to tell C3 from E3 from G3). From low to high, a note
//     needs its own fundamental and another partial, and must not sit on a harmonic of a lower note found
//     (that is an overtone; a doubled octave moves with the lower note anyway).
//  2. the sound: an ~85 ms spectrum, 8x overlap. Every peak belongs to the note whose harmonic it is and moves,
//     with the bins around it, to that note's new pitch, its phase carried on from the last frame
//     (peak-locked phase vocoder, Laroche & Dolson 1999).
// The harmony voices lag the guitar by about 85 ms (low chord notes need that long to be told apart); the dry
// guitar is not delayed.
class ChordHarmony
{
public:
    static constexpr int kMaxNotes = 6, kMaxPeaks = 256;

    void prepare (double s)
    {
        sr = s;
        N = 1024;
        while (N < (int) (0.08 * sr)) N *= 2;          // 4096 at 44.1/48 kHz: low chord notes (34 Hz apart) stay apart
        NA = 2 * N;                                     // ~170 ms for finding the notes
        hop = N / 8;
        makeWindow (win, N); makeWindow (winA, NA);
        double sum2 = 0.0;
        for (float w : win) sum2 += (double) w * w;
        olaGain = (float) ((double) hop / sum2);
        inBuf.assign ((size_t) NA, 0.0f);
        re.assign ((size_t) NA, 0.0f); im.assign ((size_t) NA, 0.0f);
        mag.assign ((size_t) N / 2 + 1, 0.0f); ph.assign ((size_t) N / 2 + 1, 0.0f); prevPh = ph;
        magA.assign ((size_t) NA / 2 + 1, 0.0f);
        for (int v = 0; v < 2; ++v)
        {
            outRe[v].assign ((size_t) N, 0.0f); outIm[v].assign ((size_t) N, 0.0f);
            outPh[v].assign ((size_t) N / 2 + 1, 0.0f);
            ola[v].assign ((size_t) N, 0.0f);
        }
        written.assign ((size_t) N / 2 + 1, 0);
        cosT.resize ((size_t) NA / 2); sinT.resize ((size_t) NA / 2);
        for (int i = 0; i < NA / 2; ++i) { cosT[(size_t) i] = std::cos (kTwoPi * (float) i / (float) NA); sinT[(size_t) i] = std::sin (kTwoPi * (float) i / (float) NA); }
        reset();
    }

    void reset()
    {
        std::fill (inBuf.begin(), inBuf.end(), 0.0f);
        std::fill (prevPh.begin(), prevPh.end(), 0.0f);
        for (int v = 0; v < 2; ++v) { std::fill (ola[v].begin(), ola[v].end(), 0.0f); std::fill (outPh[v].begin(), outPh[v].end(), 0.0f); }
        for (auto& n : notes) n = {};
        inPos = 0; filled = 0; olaPos = 0; frameCount = 0;
    }

    // semitones of each voice for a played MIDI note (filled by the Harmonizer from key, scale and intervals)
    std::array<std::array<float, 128>, 2> shiftFor {};
    bool voiceOn[2] { false, false };

    // one sample in, the two voices' samples out (mono each)
    void push (float x, float& y0, float& y1)
    {
        inBuf[(size_t) inPos] = x;
        inPos = (inPos + 1) % NA;
        y0 = ola[0][(size_t) olaPos]; y1 = ola[1][(size_t) olaPos];
        ola[0][(size_t) olaPos] = 0.0f; ola[1][(size_t) olaPos] = 0.0f;
        olaPos = (olaPos + 1) % N;
        if (++filled >= hop) { filled = 0; frame(); }
    }

    int lowestNote() const
    {
        int n = -1;
        for (const auto& s : notes) if (s.on && (n < 0 || s.midi < n)) n = s.midi;
        return n;
    }

private:
    struct NoteState { int midi = -1; int seen = 0, missing = 0; bool on = false; float f0 = 0.0f; };
    struct Peak { int bin = 0; float hz = 0, mag = 0; int note = -1; int lo = 0, hi = 0; };
    struct DPeak { float hz = 0, amp = 0; };

    static void makeWindow (std::vector<float>& w, int n)
    {
        w.assign ((size_t) n, 0.0f);
        for (int i = 0; i < n; ++i) w[(size_t) i] = 0.5f - 0.5f * std::cos (kTwoPi * (float) i / (float) n);
    }

    // in-place radix-2 FFT of size n (n divides NA; the twiddles are NA's, strided)
    void fft (std::vector<float>& xr, std::vector<float>& xi, int n, bool inverse)
    {
        for (int i = 1, j = 0; i < n; ++i)
        {
            int b = n >> 1;
            for (; j & b; b >>= 1) j ^= b;
            j ^= b;
            if (i < j) { std::swap (xr[(size_t) i], xr[(size_t) j]); std::swap (xi[(size_t) i], xi[(size_t) j]); }
        }
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len >> 1, step = NA / len;
            for (int i = 0; i < n; i += len)
                for (int j = 0; j < half; ++j)
                {
                    const float wr = cosT[(size_t) (j * step)], wi = inverse ? sinT[(size_t) (j * step)] : -sinT[(size_t) (j * step)];
                    const size_t a = (size_t) (i + j), b = a + (size_t) half;
                    const float tr = xr[b] * wr - xi[b] * wi, ti = xr[b] * wi + xi[b] * wr;
                    xr[b] = xr[a] - tr; xi[b] = xi[a] - ti;
                    xr[a] += tr; xi[a] += ti;
                }
        }
    }

    static float wrap (float a) { return a - kTwoPi * std::floor ((a + kPi) / kTwoPi); }
    float binHz() const { return (float) sr / (float) N; }

    void frame()
    {
        if ((frameCount++ & 1) == 0)
            detectNotes();

        // ---- the sound: the last N samples
        const int K = N / 2;
        for (int i = 0; i < N; ++i)
        {
            re[(size_t) i] = inBuf[(size_t) ((inPos + NA - N + i) % NA)] * win[(size_t) i];
            im[(size_t) i] = 0.0f;
        }
        fft (re, im, N, false);
        float peakMax = 0.0f;
        for (int k = 0; k <= K; ++k)
        {
            mag[(size_t) k] = std::sqrt (re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k]);
            ph[(size_t) k] = std::atan2 (im[(size_t) k], re[(size_t) k]);
            peakMax = std::max (peakMax, mag[(size_t) k]);
        }
        nPeaks = 0;
        const float floorMag = std::max (peakMax * 0.0015f, 1e-4f);   // about -56 dB under the loudest partial
        for (int k = 1; k < K - 1 && nPeaks < kMaxPeaks; ++k)
        {
            const float m = mag[(size_t) k];
            if (m < floorMag || m <= mag[(size_t) k - 1] || m < mag[(size_t) k + 1])
                continue;
            const float expected = kTwoPi * (float) hop * (float) k / (float) N;
            const float dev = wrap (ph[(size_t) k] - prevPh[(size_t) k] - expected);
            const float hz = ((float) k + dev * (float) N / (kTwoPi * (float) hop)) * binHz();
            Peak pk; pk.bin = k; pk.hz = hz; pk.mag = m;
            peaks[(size_t) nPeaks++] = pk;
        }
        // regions: each peak owns the bins down to the lowest point towards its neighbours
        for (int p = 0; p < nPeaks; ++p)
        {
            auto& pk = peaks[(size_t) p];
            int lo = 1, hi = K - 1;
            if (p > 0) { const int a = peaks[(size_t) p - 1].bin; int b = a; for (int k = a; k < pk.bin; ++k) if (mag[(size_t) k] < mag[(size_t) b]) b = k; lo = b + 1; }
            if (p < nPeaks - 1) { const int a = peaks[(size_t) p + 1].bin; int b = pk.bin; for (int k = pk.bin; k < a; ++k) if (mag[(size_t) k] <= mag[(size_t) b]) b = k; hi = b; }
            pk.lo = std::max (1, std::min (lo, pk.bin));
            pk.hi = std::min (K - 1, std::max (hi, pk.bin));
        }
        prevPh = ph;

        assignPeaks();
        for (int v = 0; v < 2; ++v)
            if (voiceOn[v]) synth (v);
    }

    // ---- which notes sound, on the long (~85 ms) spectrum
    void detectNotes()
    {
        const int KA = NA / 2;
        for (int i = 0; i < NA; ++i)
        {
            re[(size_t) i] = inBuf[(size_t) ((inPos + i) % NA)] * winA[(size_t) i];
            im[(size_t) i] = 0.0f;
        }
        fft (re, im, NA, false);
        float top = 0.0f;
        for (int k = 0; k <= KA; ++k)
        {
            magA[(size_t) k] = std::sqrt (re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k]);
            top = std::max (top, magA[(size_t) k]);
        }
        const float hzA = (float) sr / (float) NA;
        nD = 0;
        for (int k = 2; k < KA - 2 && nD < kMaxPeaks; ++k)
        {
            const float m = magA[(size_t) k];
            if (m < top * 0.003f || m <= magA[(size_t) k - 1] || m < magA[(size_t) k + 1]) continue;
            // must rise clearly above the dips on both sides (a ripple of noise doesn't; a chord note next
            // to another chord note does)
            float dipL = m, dipR = m;
            for (int j = 1; j <= 3; ++j) { dipL = std::min (dipL, magA[(size_t) (k - j > 0 ? k - j : 0)]); dipR = std::min (dipR, magA[(size_t) std::min (k + j, KA)]); }
            if (m < 1.3f * std::max (dipL, dipR)) continue;
            // parabolic interpolation on log magnitude: the true frequency between bins
            const float a = std::log (magA[(size_t) k - 1] + 1e-9f), b = std::log (m + 1e-9f), c = std::log (magA[(size_t) k + 1] + 1e-9f);
            const float den = a - 2.0f * b + c;   // negative at a peak
            const float off = den < -1e-6f ? 0.5f * (a - c) / den : 0.0f;
            dpk[(size_t) nD++] = { ((float) k + std::clamp (off, -0.5f, 0.5f)) * hzA, m };
        }

        // Notes, low to high. A note must show its own fundamental and at least one more partial. A candidate
        // that sits on a harmonic of a lower note already found is that note's overtone, not a new note
        // (an octave or twelfth doubled on top moves with the lower note anyway: same pitch class, same interval).
        int found[kMaxNotes]; int nFound = 0;
        float foundF0[kMaxNotes] {}, foundAmp[kMaxNotes] {};
        int usedPeak[kMaxNotes];
        for (int midi = 36; midi <= 88; ++midi)
        {
            const float f0 = 440.0f * std::exp2 ((float) (midi - 69) / 12.0f);
            const int p1 = closest (f0, 0.025f);
            if (p1 < 0 || dpk[(size_t) p1].amp < top * 0.02f) continue;
            bool harmonic = false, samePeak = false;
            for (int i = 0; i < nFound; ++i)
            {
                samePeak = samePeak || usedPeak[i] == p1;
                const float r = dpk[(size_t) p1].hz / foundF0[i];
                const float h = std::round (r);
                harmonic = harmonic || (h >= 2.0f && h <= 12.0f && std::abs (r - h) < 0.018f * h);
            }
            if (harmonic || samePeak) continue;
            int support = 0;
            for (int h = 2; h <= 6; ++h)
                if (const int p = closest (f0 * (float) h, 0.03f); p >= 0 && dpk[(size_t) p].amp > top * 0.005f) ++support;
            if (support < 1) continue;
            if (nFound == kMaxNotes)
            {
                // full: keep the strongest fundamentals
                int weakest = 0;
                for (int i = 1; i < nFound; ++i) if (foundAmp[i] < foundAmp[weakest]) weakest = i;
                if (foundAmp[weakest] >= dpk[(size_t) p1].amp) continue;
                for (int i = weakest; i < nFound - 1; ++i) { found[i] = found[i + 1]; foundF0[i] = foundF0[i + 1]; foundAmp[i] = foundAmp[i + 1]; usedPeak[i] = usedPeak[i + 1]; }
                --nFound;
            }
            found[nFound] = midi; foundF0[nFound] = dpk[(size_t) p1].hz; foundAmp[nFound] = dpk[(size_t) p1].amp; usedPeak[nFound] = p1;
            ++nFound;
        }
        // a much weaker "note" next to strong ones is most likely leftover from them
        float strongest = 0.0f;
        for (int i = 0; i < nFound; ++i) strongest = std::max (strongest, foundAmp[i]);
        {
            int k = 0;
            for (int i = 0; i < nFound; ++i)
                if (foundAmp[i] >= strongest * 0.08f) { found[k] = found[i]; foundF0[k] = foundF0[i]; foundAmp[k] = foundAmp[i]; usedPeak[k] = usedPeak[i]; ++k; }
            nFound = k;
        }
        // a note comes in after 2 detections in a row and leaves after 4 misses (no flicker)
        for (auto& s : notes)
        {
            if (s.midi < 0) continue;
            bool here = false;
            for (int i = 0; i < nFound; ++i) here = here || found[i] == s.midi;
            if (here) { ++s.seen; s.missing = 0; if (s.seen >= 2) s.on = true; }
            else if (++s.missing > 4) s = {};
        }
        for (int i = 0; i < nFound; ++i)
        {
            bool known = false;
            for (auto& s : notes) known = known || s.midi == found[i];
            if (known) continue;
            for (auto& s : notes) if (s.midi < 0) { s.midi = found[i]; s.seen = 1; s.missing = 0; s.on = false; break; }
        }
        for (auto& s : notes) if (s.midi >= 0) s.f0 = 440.0f * std::exp2 ((float) (s.midi - 69) / 12.0f);
    }

    int closest (float hz, float tol) const
    {
        int best = -1; float bestErr = tol * hz;
        for (int p = 0; p < nD; ++p)
        {
            const float e = std::abs (dpk[(size_t) p].hz - hz);
            if (e < bestErr) { bestErr = e; best = p; }
        }
        return best;
    }

    // every peak belongs to the note whose harmonic it is (closest match); other peaks go by their own pitch
    void assignPeaks()
    {
        for (int p = 0; p < nPeaks; ++p)
        {
            auto& pk = peaks[(size_t) p];
            float bestErr = 0.03f; int owner = -1;
            for (const auto& s : notes)
            {
                if (! s.on) continue;
                const float h = std::round (pk.hz / s.f0);
                if (h < 1.0f || h > 24.0f) continue;
                const float err = std::abs (pk.hz - h * s.f0) / (h * s.f0) * (1.0f + 0.02f * h);   // prefer low harmonics
                if (err < bestErr) { bestErr = err; owner = s.midi; }
            }
            if (owner < 0)
                owner = std::clamp ((int) std::lround (69.0f + 12.0f * std::log2 (std::max (20.0f, pk.hz) / 440.0f)), 0, 127);
            pk.note = owner;
        }
    }

    void synth (int v)
    {
        const int K = N / 2;
        auto& yr = outRe[v]; auto& yi = outIm[v]; auto& oph = outPh[v];
        std::fill (yr.begin(), yr.end(), 0.0f); std::fill (yi.begin(), yi.end(), 0.0f);
        std::fill (written.begin(), written.end(), 0);
        for (int p = 0; p < nPeaks; ++p)
        {
            const auto& pk = peaks[(size_t) p];
            const float ratio = std::exp2 (shiftFor[(size_t) v][(size_t) pk.note] / 12.0f);
            const float hzOut = pk.hz * ratio;
            const int target = (int) std::lround (hzOut / binHz());
            if (target < 1 || target >= K) continue;
            const int d = target - pk.bin;
            // the peak's phase runs on at its new frequency; the bins around it keep their offsets to the peak
            const float phOut = oph[(size_t) target] + kTwoPi * (float) hop * hzOut / (float) sr;
            for (int k = pk.lo; k <= pk.hi; ++k)
            {
                const int kk = k + d;
                if (kk < 1 || kk >= K) continue;
                const float a = phOut + (ph[(size_t) k] - ph[(size_t) pk.bin]);
                yr[(size_t) kk] += mag[(size_t) k] * std::cos (a);
                yi[(size_t) kk] += mag[(size_t) k] * std::sin (a);
                written[(size_t) kk] = 1;
            }
        }
        for (int k = 1; k < K; ++k)
            if (written[(size_t) k]) oph[(size_t) k] = std::atan2 (yi[(size_t) k], yr[(size_t) k]);
        for (int k = 1; k < K; ++k) { yr[(size_t) (N - k)] = yr[(size_t) k]; yi[(size_t) (N - k)] = -yi[(size_t) k]; }
        yr[0] = yi[0] = 0.0f; yr[(size_t) K] = yi[(size_t) K] = 0.0f;
        fft (yr, yi, N, true);
        const float g = olaGain / (float) N;
        for (int i = 0; i < N; ++i)
            ola[v][(size_t) ((olaPos + i) % N)] += yr[(size_t) i] * win[(size_t) i] * g;
    }

    double sr = 48000.0;
    int N = 2048, NA = 4096, hop = 256, inPos = 0, filled = 0, olaPos = 0, nPeaks = 0, nD = 0, frameCount = 0;
    float olaGain = 1.0f;
    std::vector<float> win, winA, inBuf, re, im, mag, ph, prevPh, magA, cosT, sinT;
    std::vector<char> written;
    std::vector<float> outRe[2], outIm[2], outPh[2], ola[2];
    std::array<Peak, kMaxPeaks> peaks {};
    std::array<DPeak, kMaxPeaks> dpk {};
    std::array<NoteState, kMaxNotes * 2> notes {};
};

class Harmonizer : public Module
{
public:
    void prepare (double s) override
    {
        sr = s;
        tracker.prepare (s);
        for (auto& v : voices) v.prepare (s);
        for (auto& v : formantVoices) v.prepare (s);
        chord.prepare (s);
        reset();
    }
    void reset() override
    {
        tracker.reset();
        for (auto& v : voices) v.reset();
        for (auto& v : formantVoices) v.reset();
        chord.reset();
        lastChords = false;
        cKey = -1;
        voicePeriod = 0.0f;
        ratio[0] = ratio[1] = target[0] = target[1] = 1.0f;
        gate = 0.0f; gateTarget = 0.0f; switching = false; fastEnv = slowEnv = hfLp = hfFast = hfSlow = 0.0f; cooldown = 0;
        for (int v = 0; v < 2; ++v) { pos[v] = goal[v] = step[v] = 0.0f; }
        quietFor = 1 << 30;
        grain = 0.035f * (float) s_or (sr);
    }
    void process (float* L, float* R, int n, const Context& c) override
    {
        const int key = (int) c.p[pHmKey], mode = (int) c.p[pHmMode];
        const int iv[2] { (int) c.p[pHmV1], (int) c.p[pHmV2] };
        const float lvl[2] { c.p[pHmV1Level], c.p[pHmV2Level] };
        const float pan[2] { c.p[pHmV1Pan], c.p[pHmV2Pan] };
        const float dry = c.p[pHmDry], det = c.p[pHmDetune];
        const bool slide = (int) c.p[pHmOnset] == 0;
        glideSamples = std::max (1.0f, c.p[pHmGlide] * 0.001f * (float) sr);
        float gl[2], gr[2];
        for (int v = 0; v < 2; ++v)
        {
            const float a = (std::clamp (pan[v], -1.0f, 1.0f) + 1.0f) * kPi * 0.25f;
            gl[v] = std::cos (a) * 1.41421356f * lvl[v];
            gr[v] = std::sin (a) * 1.41421356f * lvl[v];
        }
        // Playing: Chords -> every note of the chord gets its own harmony (ChordHarmony)
        const bool chords = (int) std::lround (c.p[pHmPlaying]) == 1;
        if (chords != lastChords)
        {
            lastChords = chords;
            if (chords) chord.reset(); else { tracker.reset(); gate = gateTarget = 0.0f; }
        }
        if (chords)
        {
            processChords (L, R, n, key, mode, iv, det, gl, gr, dry);
            return;
        }

        const float duck = timeCoef (1.5f, sr), rise = timeCoef (8.0f, sr);
        const float fA = timeCoef (0.5f, sr), fR = timeCoef (25.0f, sr), sA = timeCoef (30.0f, sr), sR = timeCoef (250.0f, sr);
        const float hfCoef = onePoleCoef (1500.0f, sr);
        const bool paramsChanged = key != lastKey || mode != lastMode || iv[0] != lastIv[0] || iv[1] != lastIv[1] || fcmp::differs (det, lastDet);
        lastKey = key; lastMode = mode; lastIv[0] = iv[0]; lastIv[1] = iv[1]; lastDet = det;
        if (paramsChanged && tracker.haveNote) { retarget (key, mode, iv, det); slideTo(); }
        if (slide != lastSlide)   // switching the mode: start from where the voices are now
        {
            lastSlide = slide;
            for (int v = 0; v < 2; ++v) { pos[v] = goal[v] = std::log2 (ratio[v]); step[v] = 0.0f; }
            switching = false;
        }

        for (int i = 0; i < n; ++i)
        {
            const float mid = 0.5f * (L[i] + R[i]);

            // ---- pick attack: duck the voices and judge the next note fresh
            const float a = std::abs (mid);
            fastEnv += (a - fastEnv) * (a > fastEnv ? fA : fR);
            slowEnv += (a - slowEnv) * (a > slowEnv ? sA : sR);
            hfLp += (mid - hfLp) * hfCoef;                           // the pick's click lives above ~1.5 kHz
            const float h = std::abs (mid - hfLp);
            hfFast += (h - hfFast) * (h > hfFast ? fA : fR);
            hfSlow += (h - hfSlow) * (h > hfSlow ? sA : sR);
            if (cooldown > 0) --cooldown;
            const bool levelJump = fastEnv > 0.004f && fastEnv > slowEnv * 1.7f;
            const bool click = hfFast > 0.002f && hfFast > hfSlow * 2.5f;
            if (cooldown == 0 && (levelJump || click))
            {
                tracker.restart();
                if (! slide) gateTarget = 0.0f;
                cooldown = (int) (0.12 * sr);   // one attack = one restart
            }
            // Slide: after a pause the voices start on the note you play; within a phrase they start
            // from the last harmony and glide to the new one (no gap, no dip)
            quietFor = fastEnv < 0.002f ? std::min (quietFor + 1, 1 << 30) : 0;
            if (slide && quietFor == (int) (0.2 * sr))
            {
                for (int v = 0; v < 2; ++v) { pos[v] = goal[v] = step[v] = 0.0f; ratio[v] = 1.0f; }
                voicePeriod = 0.0f;
            }

            if (tracker.push (mid))
            {
                detected.store (tracker.voiced && tracker.haveNote ? tracker.note : -1);
                if (tracker.voiced && tracker.period > 8.0f)
                    voicePeriod = tracker.period;   // kept through short unvoiced bits (consonants) of a phrase
                if (tracker.voiced && tracker.period > 8.0f)
                    grain = tracker.period * 2.0f * std::max (1.0f, std::round (0.0175f * (float) sr / tracker.period));   // even: taps in phase
                if (tracker.changed)
                {
                    tracker.changed = false;
                    retarget (key, mode, iv, det);
                    if (slide) slideTo();
                    else if (gate > 0.05f) switching = true;     // legato change: dip, jump, come back
                    else { ratio[0] = target[0]; ratio[1] = target[1]; gateTarget = 1.0f; }
                }
                else if (tracker.haveNote && ! switching)
                    gateTarget = 1.0f;
            }
            if (slide)
            {
                gateTarget = 1.0f;
                for (int v = 0; v < 2; ++v)
                    if (! fcmp::isZero (step[v]))
                    {
                        pos[v] += step[v];
                        if ((step[v] > 0.0f) == (pos[v] >= goal[v])) { pos[v] = goal[v]; step[v] = 0.0f; }
                        ratio[v] = std::exp2 (pos[v]);
                    }
            }
            else if (switching)
            {
                gateTarget = 0.0f;
                if (gate < 0.03f) { ratio[0] = target[0]; ratio[1] = target[1]; switching = false; gateTarget = 1.0f; }
            }
            gate += (gateTarget - gate) * (gateTarget > gate ? rise : duck);

            float outL = L[i] * dry, outR = R[i] * dry;
            for (int v = 0; v < 2; ++v)
            {
                if (keepFormants) formantVoices[v].push (mid); else voices[v].push (mid);
                if (iv[v] <= 0) continue;
                const float y = (keepFormants ? formantVoices[v].read (ratio[v], voicePeriod)
                                              : voices[v].read (ratio[v], grain)) * gate;
                outL += y * gl[v]; outR += y * gr[v];
            }
            L[i] = outL; R[i] = outR;
        }
    }

    std::atomic<int> detected { -1 };                  // note being played (for the display)
    bool keepFormants = false;                         // voices: PSOLA (keeps the vowel) instead of the guitar shifter
    std::atomic<int> targetSemis[2] { { -999 }, { -999 } };
private:
    static double s_or (double v) { return v; }

    void processChords (float* L, float* R, int n, int key, int mode, const int* iv, float det,
                        const float* gl, const float* gr, float dry)
    {
        if (key != cKey || mode != cMode || iv[0] != cIv[0] || iv[1] != cIv[1] || fcmp::differs (det, cDet))
        {
            cKey = key; cMode = mode; cIv[0] = iv[0]; cIv[1] = iv[1]; cDet = det;
            for (int v = 0; v < 2; ++v)
            {
                chord.voiceOn[v] = iv[v] > 0;
                const float cents = (v == 0 ? det : -det) * 0.01f;
                for (int m = 0; m < 128; ++m)
                    chord.shiftFor[(size_t) v][(size_t) m] = (float) harmonySemitones (m, key, mode, iv[v]) + cents;
            }
        }
        for (int i = 0; i < n; ++i)
        {
            float y0 = 0.0f, y1 = 0.0f;
            chord.push (0.5f * (L[i] + R[i]), y0, y1);
            const float outL = L[i] * dry + y0 * gl[0] + y1 * gl[1];
            const float outR = R[i] * dry + y0 * gr[0] + y1 * gr[1];
            L[i] = outL; R[i] = outR;
        }
        const int low = chord.lowestNote();   // the display shows the lowest note of the chord and its harmony
        detected.store (low);
        for (int v = 0; v < 2; ++v)
            targetSemis[v].store (low >= 0 && iv[v] > 0 ? harmonySemitones (low, key, mode, iv[v]) : -999);
    }

    void retarget (int key, int mode, const int* iv, float det)
    {
        for (int v = 0; v < 2; ++v)
        {
            const int semis = harmonySemitones (tracker.note, key, mode, iv[v]);
            const float cents = (v == 0 ? det : -det) * (iv[v] > 0 ? 1.0f : 0.0f);
            target[v] = std::exp2 (((float) semis + cents * 0.01f) / 12.0f);
            targetSemis[v].store (iv[v] > 0 ? semis : -999);
        }
    }
    // glide each voice from where it is to its target, in a straight line in pitch
    void slideTo()
    {
        for (int v = 0; v < 2; ++v)
        {
            goal[v] = std::log2 (target[v]);
            const float dist = goal[v] - pos[v];
            step[v] = std::abs (dist) < 1e-6f ? 0.0f : dist / glideSamples;
            if (fcmp::isZero (step[v])) { pos[v] = goal[v]; ratio[v] = target[v]; }
        }
    }
    double sr = 48000;
    PitchTracker tracker;
    Shifter voices[2];
    PsolaShifter formantVoices[2];
    ChordHarmony chord;
    bool lastChords = false;
    int cKey = -1, cMode = -1, cIv[2] { -1, -1 };
    float cDet = -1.0f;
    float voicePeriod = 0.0f;
    float pos[2] {}, goal[2] {}, step[2] {};   // Slide: voice pitch in octaves (log2 of the ratio)
    float glideSamples = 1920.0f;
    int quietFor = 1 << 30;
    bool lastSlide = false;
    float ratio[2] { 1.0f, 1.0f }, target[2] { 1.0f, 1.0f };
    float grain = 1680.0f, gate = 0.0f, gateTarget = 0.0f, fastEnv = 0, slowEnv = 0, hfLp = 0, hfFast = 0, hfSlow = 0;
    bool switching = false;
    int cooldown = 0;
    int lastKey = -1, lastMode = -1, lastIv[2] { -1, -1 };
    float lastDet = -1.0f;
};

// ---------------------------------------------------------------- 14. FX Loop (hosts another plugin)
// The clean path is delayed by the hosted plugin's latency, so blending (Mix) stays in phase and the chain's
// total latency is the same whether the loop is on or off: REAPER can compensate it once and forget it.
class FxLoop : public Module
{
public:
    bool alwaysRun() const override { return true; }
    void setHost (LoopHost* h) { host.store (h); }
    int latency() const { auto* h = host.load(); return h != nullptr ? std::clamp (h->loopLatency(), 0, maxLatency) : 0; }
    void prepare (double s) override
    {
        sr = s;
        maxLatency = (int) (0.5 * s);
        dl.prepare (maxLatency + 8); dr.prepare (maxLatency + 8);
        wetL.assign (kChunk, 0.0f); wetR.assign (kChunk, 0.0f);
        reset();
    }
    void reset() override { dl.clear(); dr.clear(); first = true; }
    void process (float* L, float* R, int n, const Context& c) override
    {
        const bool on = c.p[pLoopOn] > 0.5f;
        const float send = dbToGain (c.p[pLpSend]);
        const float ret = dbToGain (c.p[pLpReturn]) * (c.p[pLpPhase] > 0.5f ? -1.0f : 1.0f);
        const float mix = c.p[pLpMix];
        const float fade = 1.0f / (0.015f * (float) sr);
        const int lat = latency();
        if (first) { g = on ? 1.0f : 0.0f; first = false; }
        for (int off = 0; off < n; off += kChunk)
        {
            const int m = std::min (kChunk, n - off);
            float* l = L + off; float* r = R + off;
            bool ok = false;
            auto* h = host.load();
            if (h != nullptr && (on || g > 0.0f))
            {
                for (int i = 0; i < m; ++i) { wetL[(size_t) i] = l[i] * send; wetR[(size_t) i] = r[i] * send; }
                ok = h->processLoop (wetL.data(), wetR.data(), m);
            }
            for (int i = 0; i < m; ++i)
            {
                dl.push (l[i]); dr.push (r[i]);
                const float cl = lat > 0 ? dl.read ((float) lat + 1.0f) : l[i];   // clean, delayed to line up with the loop
                const float cr = lat > 0 ? dr.read ((float) lat + 1.0f) : r[i];
                g = on ? std::min (1.0f, g + fade) : std::max (0.0f, g - fade);
                const float yl = ok ? wetL[(size_t) i] * ret : cl;
                const float yr = ok ? wetR[(size_t) i] * ret : cr;
                const float ll = cl * (1.0f - mix) + yl * mix, lr = cr * (1.0f - mix) + yr * mix;
                l[i] = cl + (ll - cl) * g;
                r[i] = cr + (lr - cr) * g;
            }
        }
    }
private:
    static constexpr int kChunk = 2048;
    double sr = 48000;
    std::atomic<LoopHost*> host { nullptr };
    DelayLine dl, dr;
    std::vector<float> wetL, wetR;
    float g = 1.0f;
    bool first = true;
    int maxLatency = 24000;
};

// ---------------------------------------------------------------- the tuner's input feed
// The audio thread only low-passes, decimates to ~8 kHz and writes a ring buffer. The analysis (FFT, YIN) runs
// on the UI thread (PolyTuner.h), so the tuner costs the audio almost nothing.
class TunerFeed
{
public:
    static constexpr int kRing = 1 << 15;   // ~4 s at 8 kHz
    void prepare (double sr)
    {
        dec = std::max (1, (int) std::lround (sr / 8000.0));
        rate = sr / dec;
        aa1.set ((float) (rate * 0.4), 0.541f, sr); aa2.set ((float) (rate * 0.4), 1.307f, sr);   // 4th-order Butterworth
        aa1.reset(); aa2.reset(); cnt = 0;
    }
    void push (const float* L, const float* R, int n)
    {
        uint32_t w = written.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
        {
            float lp, bp, hp, y = 0.5f * (L[i] + R[i]);
            aa1.process (y, lp, bp, hp); y = lp;
            aa2.process (y, lp, bp, hp);
            if (++cnt >= dec) { cnt = 0; ring[w & (kRing - 1)].store (lp, std::memory_order_relaxed); ++w; }
        }
        written.store (w, std::memory_order_release);
    }
    // the newest n samples (UI thread); false until that much has been recorded
    bool latest (float* out, int n) const
    {
        const uint32_t w = written.load (std::memory_order_acquire);
        if (n > kRing / 2 || w < (uint32_t) n) return false;
        for (int i = 0; i < n; ++i) out[i] = ring[(w - (uint32_t) n + (uint32_t) i) & (kRing - 1)].load (std::memory_order_relaxed);
        return true;
    }
    // the samples written since `pos` (UI thread; pos is advanced), at most max; a reader that fell more than half
    // the ring behind skips ahead
    int readNew (uint32_t& pos, float* out, int max) const
    {
        const uint32_t w = written.load (std::memory_order_acquire);
        if (w - pos > (uint32_t) (kRing / 2)) pos = w - (uint32_t) std::min (max, kRing / 2);
        const int n = (int) std::min<uint32_t> (w - pos, (uint32_t) max);
        for (int i = 0; i < n; ++i) out[i] = ring[(pos + (uint32_t) i) & (kRing - 1)].load (std::memory_order_relaxed);
        pos += (uint32_t) n;
        return n;
    }
    double rate = 8000.0;
    std::atomic<uint32_t> written { 0 };
private:
    Svf aa1, aa2;
    int dec = 6, cnt = 0;
    std::atomic<float> ring[kRing] {};
};

// A new pick attack: the pick's click, high up, jumps well above its recent level. One attack = one hit.
struct PickDetector
{
    void prepare (double sr)
    {
        hpf.set (2500.0f, 0.7f, sr);
        fastK = timeCoef (3.0f, sr); slowK = timeCoef (80.0f, sr);
        gap = (int) (0.065 * sr);
        reset();
    }
    void reset() { hpf.reset(); fast = slow = 0.0f; holdOff = 0; }
    bool push (float x)
    {
        float lp, bp, hp;
        hpf.process (x, lp, bp, hp);
        fast += (hp * hp - fast) * fastK; slow += (hp * hp - slow) * slowK;
        if (holdOff > 0) { --holdOff; return false; }
        if (fast > 3.0f * slow && fast > 1e-7f) { holdOff = gap; return true; }
        return false;
    }
    Svf hpf;
    float fast = 0.0f, slow = 0.0f, fastK = 0.01f, slowK = 0.001f;
    int gap = 3000, holdOff = 0;
};

// Lowest note of a chord (for the Bass pedal): a monophonic tracker finds a chord's common period, which is often
// below every string played (E2 + B2 repeat at E1; G B D at G0, out of range). Instead this measures the energy at
// every semitone from E1 up (Goertzel, on a 3 kHz copy, 65..120 ms window from the last strum, every ~10 ms) and takes the lowest
// note that clearly sounds: a peak no more than ~24 dB under the strongest one (34 dB for the note already playing),
// with its own octave above it (hum and leakage have none). A new note must win twice in a row, so a strum doesn't flicker between strings.
class LowestNote
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        dec = std::max (1, (int) std::lround (sr / 3000.0));
        dsr = sr / dec;
        aa1.set (600.0f, 0.541f, sr); aa2.set (600.0f, 1.307f, sr);
        win = std::min (kRing, (int) (0.12 * dsr));
        minWin = (int) (0.065 * dsr);
        hop = std::max (1, (int) (0.01 * dsr));
        pick.prepare (sr);
        for (int c = 0; c < kNotes; ++c)
            coef[c] = 2.0f * std::cos (kTwoPi * (float) (440.0 * std::pow (2.0, (kLowest + c - 69) / 12.0) / dsr));
        reset();
    }
    void reset()
    {
        std::fill (std::begin (ring), std::end (ring), 0.0f);
        aa1.reset(); aa2.reset(); pick.reset();
        pos = decCount = hopCount = filled = 0;
        hz = 0.0f; voiced = false; pending = -1; current = -1;
    }
    // returns true when a new reading is ready
    bool push (float x)
    {
        float lp, bp, hp, y;
        // a new strum: judge it on its own audio only, or the old chord would hold the old bass note ~100 ms longer
        if (pick.push (x)) { filled = 0; current = pending = -1; }
        aa1.process (x, lp, bp, hp); aa2.process (lp, y, bp, hp);
        if (++decCount < dec) return false;
        decCount = 0;
        ring[pos] = y; pos = (pos + 1) & (kRing - 1);
        if (filled < win) ++filled;
        if (++hopCount < hop) return false;
        hopCount = 0;
        analyze();
        return true;
    }
    float hz = 0.0f;          // the lowest note's frequency (0 = none yet)
    bool voiced = false;      // a chord (or note) is sounding now

private:
    static constexpr int kRing = 512, kLowest = 28, kTop = 62, kNotes = kTop - kLowest + 13;   // E1 .. D4, + octaves

    void analyze()
    {
        if (filled < minWin) return;   // keep the last reading until the new strum has enough audio
        const int W = std::min (filled, win);
        // Hann window, by rotating a phasor (no cos per sample)
        const float dw = kTwoPi / (float) W, cr = std::cos (dw), si = std::sin (dw);
        float re = 1.0f, im = 0.0f;
        for (int j = 0; j < W; ++j)
        {
            xw[j] = ring[(pos - W + j) & (kRing - 1)] * (0.5f - 0.5f * re);
            const float r2 = re * cr - im * si; im = re * si + im * cr; re = r2;
        }
        float e[kNotes], mx = 0.0f;
        for (int c = 0; c < kNotes; ++c)
        {
            float s1 = 0.0f, s2 = 0.0f;
            const float k = coef[c];
            for (int j = 0; j < W; ++j)
            {
                const float s0 = xw[j] + k * s1 - s2;
                s2 = s1; s1 = s0;
            }
            e[c] = std::max (0.0f, s1 * s1 + s2 * s2 - k * s1 * s2);
            if (c <= kTop - kLowest) mx = std::max (mx, e[c]);
        }
        // about -60 dBFS (Hann window: sum of window/2 squared): silence
        const float quiet = 1e-6f * 0.0625f * (float) W * (float) W;
        if (mx < quiet) { voiced = false; return; }
        int found = -1;
        for (int c = 0; c <= kTop - kLowest; ++c)
        {
            const float l = c > 0 ? e[c - 1] : 0.0f, r = e[c + 1];
            const float t = (c == current ? 0.0004f : 0.004f) * mx;   // the note playing may fade further before it's dropped
            if (e[c] >= t && e[c] >= l && e[c] >= r && e[c + 12] >= t) { found = c; break; }
        }
        if (found < 0) { voiced = false; return; }
        voiced = true;
        if (found != current)
        {
            if (found != pending) { pending = found; return; }   // wait for a second reading
            current = found;
        }
        pending = -1;
        // between semitones: parabola through the log energies around the peak
        const int c = current;
        float frac = 0.0f;
        if (c > 0)
        {
            const float a = std::log (e[c - 1] + 1e-20f), b = std::log (e[c] + 1e-20f), d = std::log (e[c + 1] + 1e-20f);
            const float den = a - 2.0f * b + d;
            if (std::abs (den) > 1e-6f) frac = std::clamp (0.5f * (a - d) / den, -0.5f, 0.5f);
        }
        hz = (float) (440.0 * std::pow (2.0, (kLowest + c + frac - 69) / 12.0));
    }

    double sr = 48000.0, dsr = 3000.0;
    int dec = 16, win = 360, minWin = 180, hop = 30;
    Svf aa1, aa2;
    PickDetector pick;
    float ring[kRing] {}, xw[kRing] {}, coef[kNotes] {};
    int pos = 0, decCount = 0, hopCount = 0, filled = 0, pending = -1, current = -1;
};

// ---------------------------------------------------------------- 15. Bass (guitar to bass)
// An octave (or two) down, like a bass player doubling the line. The tracker gives the note: the shifter's
// grains follow its period (smooth on single notes), and a sine an octave below it adds the weight a bass has
// ("Sub"). Before the shifter a low-pass follows the note and keeps mostly its fundamental: a guitar's second
// harmonic is often louder than the note itself, and shifted down it lands on the note played, so the bass would
// seem not to drop at all (high notes). The low-pass takes away energy, which is given back (every note about as
// loud as the guitar). Chords: LowestNote finds the lowest string sounding and the low-pass lets only that note
// into the shifter, so a strum gives one clean bass note instead of mush.
// Mono out in the middle; the guitar ("Guitar") keeps its stereo.
class Bass : public Module
{
public:
    void prepare (double s) override
    {
        sr = s;
        tracker.prepare (s);
        pick.prepare (s);
        lowest.prepare (s);
        shifter.prepare (s);
        ready = false;
        reset();
    }
    void reset() override
    {
        tracker.reset(); pick.reset(); lowest.reset(); shifter.reset();
        for (auto* f : { &dcBlock, &body1, &body2, &tone1, &tone2, &rumble }) f->reset();
        period = 0.0f; subHz = 0.0f; subPhase = 0.0f; msOct = 0.0f; lockErr = 0.0f; subGate = 0.0f; sqEnv = 0.0f;
        bodyHz = 0.0f; bodyCount = 0; voiced = false;
        msIn = msBody = 0.0f; bodyGain = 1.0f; lastTwoDown = -1;
        lastTone = -1.0f;
    }
    void process (float* L, float* R, int n, const Context& c) override
    {
        const int twoDown = (int) std::lround (c.p[pBsOctave]);
        const float ratio = twoDown == 1 ? 0.25f : 0.5f;
        const bool chords = (int) std::lround (c.p[pBsPlaying]) == 1;
        const float bassLvl = c.p[pBsBass], subLvl = c.p[pBsSub], dry = c.p[pBsDry];
        const float squash = c.p[pBsSquash];
        const float level = std::pow (10.0f, c.p[pBsLevel] / 20.0f);
        if (std::abs (c.p[pBsTone] - lastTone) > 0.5f)
        {
            lastTone = c.p[pBsTone];
            tone1.set (lastTone, 0.54f, sr); tone2.set (lastTone, 1.31f, sr);   // 4th-order low-pass: a bass amp's top end
        }
        if (! ready) { dcBlock.set (20.0f, 0.7f, sr); ready = true; }
        if (twoDown != lastTwoDown) { lastTwoDown = twoDown; rumble.set (twoDown == 1 ? 18.0f : 28.0f, 0.7f, sr); }   // keeps the lowest notes (drop tunings)
        const float gateK = timeCoef (12.0f, sr), hzK = timeCoef (6.0f, sr), bodyK = timeCoef (15.0f, sr / 32.0);
        const float sqA = timeCoef (8.0f, sr), sqR = timeCoef (150.0f, sr);
        const float msK = timeCoef (40.0f, sr), gainK = timeCoef (60.0f, sr), lockK = timeCoef (8.0f, sr);
        const float ratioSq = 1.0f + 7.0f * squash, thr = 0.06f;
        const float makeup = std::pow (10.0f, squash * 9.0f / 20.0f);
        float lp, bp, hp;
        for (int i = 0; i < n; ++i)
        {
            // no DC or rumble into the measuring: the low-pass below would keep it and the gain would boost it
            float mid;
            dcBlock.process (0.5f * (L[i] + R[i]), lp, bp, mid);
            const float x = mid;
            if (chords)
            {
                if (lowest.push (x))
                {
                    if (lowest.voiced && lowest.hz > 0.0f) period = (float) sr / lowest.hz;
                    voiced = lowest.voiced && period > 8.0f;
                }
            }
            else
            {
                if (pick.push (x)) tracker.restart();   // a new note: judge it fresh (old audio would hold the old one)
                if (tracker.push (x))
                {
                    if (tracker.voiced && tracker.period > 8.0f) period = tracker.period;
                    voiced = tracker.voiced && period > 8.0f;
                }
            }

            // the low-pass that keeps the note's fundamental (follows the note, glides between notes)
            if (--bodyCount <= 0)
            {
                bodyCount = 32;
                if (period > 8.0f)
                {
                    const float target = (float) sr / period * (chords ? 1.25f : 1.5f);
                    bodyHz = bodyHz <= 0.0f ? target : bodyHz + (target - bodyHz) * bodyK;
                }
                const float fc = bodyHz > 0.0f ? std::clamp (bodyHz, 60.0f, 2000.0f) : 400.0f;   // no note yet: dark
                body1.set (fc, 0.54f, sr); body2.set (fc, 1.31f, sr);
            }
            float xb;
            body1.process (x, xb, bp, hp);
            body2.process (xb, xb, bp, hp);
            // the low-pass takes away most of a guitar's energy (more on low strings, which are rich in harmonics):
            // give it back, so every note comes out about as loud as it went in. Both sides are measured without
            // delay, so a pick attack doesn't make the gain jump.
            msIn += (mid * mid - msIn) * msK;
            msBody += (xb * xb - msBody) * msK;
            if (msIn > 1e-9f)
            {
                const float want = std::clamp (std::sqrt (msIn / std::max (msBody, 1e-12f)), 1.0f, kMaxBoost);
                bodyGain += (want - bodyGain) * gainK;
            }
            xb *= bodyGain;

            // grains of an even number of periods: the two taps sit half a grain apart, so that half must be
            // whole periods too, or they meet out of phase and cancel the shifted note. No note yet: a fixed size.
            const float grain = period > 8.0f
                                    ? period * 2.0f * std::max (1.0f, std::round (0.0225f * (float) sr / period))
                                    : 0.05f * (float) sr;
            shifter.push (xb);
            const float oct = shifter.read (ratio, grain);

            // sub: a sine on the note, an octave (or two) down, as loud as the playing (full Sub = the guitar's level)
            subGate += ((voiced ? 1.0f : 0.0f) - subGate) * gateK;
            if (period > 8.0f) subHz += ((float) sr / period * ratio - subHz) * hzK;
            // locked in phase to the shifted note: two sines on (almost) the same pitch would otherwise beat,
            // a slow swell and dip in level that comes and goes with the tuning
            msOct += (oct * oct - msOct) * msK;
            const float e = oct * std::cos (kTwoPi * subPhase) / std::sqrt (2.0f * msOct + 1e-12f);
            lockErr += (e - lockErr) * lockK;
            subPhase += (subHz + kLockHz * lockErr) / (float) sr; subPhase -= std::floor (subPhase);
            const float sub = std::sin (kTwoPi * subPhase) * std::sqrt (2.0f * msIn) * subGate;

            float y = (bassLvl * oct * 0.92f + subLvl * sub) * 0.75f;   // unity with the guitar at the default settings
            rumble.process (y, lp, bp, hp); y = hp;
            tone1.process (y, lp, bp, hp); tone2.process (lp, y, bp, hp);

            // squash: a bass compressor, evens out the notes
            const float ay = std::abs (y);
            sqEnv += (ay - sqEnv) * (ay > sqEnv ? sqA : sqR);
            float g = 1.0f;
            if (squash > 0.001f && sqEnv > thr) g = std::pow (sqEnv / thr, 1.0f / ratioSq - 1.0f);
            y *= g * (squash > 0.001f ? makeup : 1.0f) * level;

            L[i] = y + dry * L[i];
            R[i] = y + dry * R[i];
        }
    }
private:
    static constexpr float kMaxBoost = 16.0f, kLockHz = 8.0f;
    double sr = 48000.0;
    PitchTracker tracker;
    PickDetector pick;
    LowestNote lowest;
    Shifter shifter;
    Svf dcBlock, body1, body2, tone1, tone2, rumble;
    int bodyCount = 0;
    bool ready = false, voiced = false;
    float period = 0.0f, subHz = 0.0f, subPhase = 0.0f, subGate = 0.0f, sqEnv = 0.0f, lastTone = -1.0f;
    int lastTwoDown = -1;
    float msOct = 0.0f, lockErr = 0.0f, bodyHz = 0.0f, msIn = 0.0f, msBody = 0.0f, bodyGain = 1.0f;
};

// ---------------------------------------------------------------- the board
// ---------------------------------------------------------------- 16. Slicer (rhythmic gate)
class Slicer : public Module
{
public:
    void prepare (double s) override { sr = s; reset(); }
    void reset() override { clock = {}; gL = gR = 1.0f; }
    void process (float* L, float* R, int n, const Context& c) override
    {
        // 16 steps per pattern, the level of each step (0 = silent)
        static const float pat[16][16] {
            { 1,0,1,0, 1,0,1,0, 1,0,1,0, 1,0,1,0 },                                  // 8ths (at 1/16: every other)
            { 1,1,1,1, 1,1,1,1, 1,1,1,1, 1,1,1,1 },                                  // 16ths
            { 1,0,1,1, 1,0,1,1, 1,0,1,1, 1,0,1,1 },                                  // gallop
            { 1,1,0,1, 1,1,0,1, 1,1,0,1, 1,1,0,1 },                                  // reverse gallop
            { 0,0,1,0, 0,0,1,0, 0,0,1,0, 0,0,1,0 },                                  // off-beats
            { 1,0,0,1, 0,0,1,0, 0,1,0,0, 1,0,0,1 },                                  // dotted
            { 1,1,0,1, 1,0,1,1, 0,1,1,0, 1,1,0,1 },                                  // triplets feel
            { 1,0,.6f,1, 0,.6f,1,0, 1,0,.6f,1, 0,.6f,1,.6f },                        // trance 1
            { 1,1,0,1, 1,0,1,1, 1,1,0,1, 1,0,1,0 },                                  // trance 2
            { 1,.5f,.8f,.5f, 1,.5f,.8f,0, 1,.5f,.8f,.5f, 1,0,.8f,.5f },              // trance 3
            { 1,0,0,0, 0,0,0,0, 1,0,0,0, 0,0,1,0 },                                  // half time
            { 1,0,0,1, 0,0,1,0, 0,1,0,0, 1,0,1,0 },                                  // syncopated
            { 1,0,0,1, 0,0,1,0, 1,0,0,1, 0,0,1,0 },                                  // 3-3-2
            { 1,0,1,1, 0,1,1,0, 1,0,1,1, 0,1,1,0 },                                  // five of eight
            { 1,0,1,0, 1,0,1,1, 0,1,0,1, 0,1,1,0 },                                  // seven of 16
            { 1,0,0,0, 1,0,0,0, 1,0,1,0, 1,1,1,1 },                                  // build-up
        };
        const int which = std::clamp ((int) std::lround (c.p[pSlPattern]), 0, 15);
        const double sb = rateBeats ((int) std::lround (c.p[pSlRate]));
        const float depth = c.p[pSlDepth], gate = c.p[pSlGate], swing = c.p[pSlSwing], pp = c.p[pSlStereo];
        const float level = dbToGain (c.p[pSlLevel]);
        const float coef = timeCoef (c.p[pSlSmooth], sr);
        const double inc = c.bpm / 60.0 / sr, beat0 = clock.start (c);
        for (int i = 0; i < n; ++i)
        {
            int step; float frac;
            stepAt (beat0 + inc * i, sb, swing, step, frac);
            const float on = frac < gate ? pat[which][step] : 0.0f;
            const float g = 1.0f - depth * (1.0f - on);
            // ping-pong: odd steps lean right, even steps left
            const bool odd = (step & 1) != 0;
            const float tl = g * (odd ? 1.0f - pp : 1.0f), tr = g * (odd ? 1.0f : 1.0f - pp);
            gL += (tl - gL) * coef; gR += (tr - gR) * coef;
            L[i] *= gL * level; R[i] *= gR * level;
        }
        clock.end (beat0, inc, n);
    }
private:
    double sr = 48000;
    BeatClock clock;
    float gL = 1.0f, gR = 1.0f;
};

// ---------------------------------------------------------------- 17. Step filter (sequenced cutoff)
class StepFilter : public Module
{
public:
    void prepare (double s) override { sr = s; reset(); }
    void reset() override { clock = {}; fL.reset(); fR.reset(); lastStep = -1; from = to = 0.5f; }
    void process (float* L, float* R, int n, const Context& c) override
    {
        // 16 steps, cutoff of each step from Low (0) to High (1)
        static const float pat[12][16] {
            { 0,.07f,.13f,.2f, .27f,.33f,.4f,.47f, .53f,.6f,.67f,.73f, .8f,.87f,.93f,1 },          // up
            { 1,.93f,.87f,.8f, .73f,.67f,.6f,.53f, .47f,.4f,.33f,.27f, .2f,.13f,.07f,0 },          // down
            { 0,.14f,.29f,.43f, .57f,.71f,.86f,1, .86f,.71f,.57f,.43f, .29f,.14f,0,.14f },          // up-down
            { 0,1,0,1, .2f,.8f,.2f,.8f, 0,1,0,1, .4f,.6f,.4f,1 },                                // octaves
            { .2f,.2f,.9f,.3f, .2f,.6f,.2f,1, .3f,.2f,.8f,.2f, .5f,.2f,.9f,.4f },                // acid 1
            { .1f,.5f,.1f,.7f, .1f,.3f,.9f,.1f, .1f,.6f,.1f,.8f, .2f,.1f,1,.4f },                // acid 2
            { 1,.2f,.2f,.2f, 1,.2f,.2f,.2f, 1,.2f,.2f,.2f, 1,.2f,.6f,.2f },                      // pulse
            { 0,.5f,1,.5f, 0,.5f,1,.5f, 0,.5f,1,.5f, 0,.5f,1,.5f },                              // wobble
            { .3f,.3f,.8f,.3f, .6f,.3f,.8f,.3f, .3f,.9f,.3f,.6f, .3f,.8f,.3f,.5f },              // funk
            { 1,0,0,.7f, 0,0,1,0, .5f,0,0,.8f, 0,1,0,0 },                                      // skip
            { .5f,.6f,.45f,.7f, .65f,.8f,.55f,.4f, .5f,.35f,.45f,.3f, .5f,.65f,.6f,.75f },       // random walk
            { 0,0,.33f,.33f, .67f,.67f,1,1, 0,0,.33f,.33f, .67f,.67f,1,1 },                      // stairs
        };
        const int which = std::clamp ((int) std::lround (c.p[pSfPattern]), 0, 11);
        const double sb = rateBeats ((int) std::lround (c.p[pSfRate]));
        const float lo = std::log (c.p[pSfLow]), hi = std::log (std::max (c.p[pSfHigh], c.p[pSfLow] + 10.0f));
        const float q = 0.6f + c.p[pSfReso] * 9.0f, glide = c.p[pSfGlide], mix = c.p[pSfMix];
        const int type = (int) std::lround (c.p[pSfType]);
        const float drive = 1.0f + c.p[pSfDrive] * 5.0f, driveNorm = 1.0f / std::tanh (drive);
        const float makeup = type == 1 ? 1.0f + 0.35f * q / 4.0f : 1.0f;   // band-pass loses level
        const double inc = c.bpm / 60.0 / sr, beat0 = clock.start (c);
        for (int i = 0; i < n; ++i)
        {
            int step; float frac;
            stepAt (beat0 + inc * i, sb, 0.0f, step, frac);
            if (step != lastStep) { from = lastStep < 0 ? pat[which][step] : cur; to = pat[which][step]; lastStep = step; }
            // glide: slide from the last step's cutoff over the first part of the step
            cur = glide > 0.001f ? from + (to - from) * std::min (1.0f, frac / glide) : to;
            if ((i & 15) == 0)
            {
                const float fc = std::exp (lo + (hi - lo) * cur);
                fL.set (fc, q, sr); fR.set (fc, q, sr);
            }
            float lp, bp, hp, lp2, bp2, hp2;
            const float xl = std::tanh (L[i] * drive) * driveNorm, xr = std::tanh (R[i] * drive) * driveNorm;
            fL.process (xl, lp, bp, hp); fR.process (xr, lp2, bp2, hp2);
            const float wl = (type == 0 ? lp : type == 1 ? bp : hp) * makeup;
            const float wr = (type == 0 ? lp2 : type == 1 ? bp2 : hp2) * makeup;
            L[i] = L[i] * (1.0f - mix) + wl * mix;
            R[i] = R[i] * (1.0f - mix) + wr * mix;
        }
        clock.end (beat0, inc, n);
    }
private:
    double sr = 48000;
    BeatClock clock;
    Svf fL, fR;
    int lastStep = -1;
    float from = 0.5f, to = 0.5f, cur = 0.5f;
};

// ---------------------------------------------------------------- 18. Arpeggiator (pitch steps in time)
// Plays what you play as an arpeggio: every step the whole sound moves to the next note of the chord shape
// (a pitch shifter, so chords work too). "In key" shapes follow your note in the chosen key and scale.
class Arpeggiator : public Module
{
public:
    void prepare (double s) override
    {
        sr = s;
        shift.prepare (s);
        tracker.prepare (s);
        reset();
    }
    void reset() override
    {
        clock = {}; shift.reset(); tracker.reset();
        lastStep = -1; idx = 0; pos = -1; env = 0.0f; ratioLog = 0.0f; targetLog = 0.0f; rng = 12345u;
    }
    void process (float* L, float* R, int n, const Context& c) override
    {
        const int chord = (int) std::lround (c.p[pArChord]), pattern = (int) std::lround (c.p[pArPattern]);
        const int range = 1 + (int) std::lround (c.p[pArRange]);
        const double sb = rateBeats ((int) std::lround (c.p[pArRate]));
        const float gate = c.p[pArGate], glide = c.p[pArGlide], dry = c.p[pArDry], wet = c.p[pArLevel];
        const double inc = c.bpm / 60.0 / sr, beat0 = clock.start (c);
        const float stepSamples = (float) (sb / inc);
        const float glideCoef = glide > 0.001f ? timeCoef (std::max (1.0f, glide * stepSamples / (float) sr * 1000.0f * 0.4f), sr) : 1.0f;
        const float att = timeCoef (3.0f, sr), rel = timeCoef (15.0f, sr);
        buildNotes (chord, range, (int) std::lround (c.p[pArKey]), (int) std::lround (c.p[pArScale]));
        for (int i = 0; i < n; ++i)
        {
            const float mid = 0.5f * (L[i] + R[i]);
            tracker.push (mid);
            int step; float frac;
            stepAt (beat0 + inc * i, sb, 0.0f, step, frac);
            if (step != lastStep)
            {
                lastStep = step;
                idx = nextIndex (pattern);
                targetLog = (float) semis[(size_t) idx] / 12.0f;
            }
            ratioLog += (targetLog - ratioLog) * glideCoef;
            const float target = frac < gate ? 1.0f : 0.0f;
            env += (target - env) * (target > env ? att : rel);
            // grains of an even number of the played note's periods (about 45 ms): the two taps then meet in phase.
            // A fixed size put two copies a non-musical 22 ms apart: a comb filter, heard as a metallic ring.
            const float per = tracker.period;
            const float grain = per > 8.0f ? per * 2.0f * std::max (1.0f, std::round (0.0225f * (float) sr / per))
                                           : (float) (0.045 * sr);
            shift.push (mid);
            const float y = shift.read (std::exp2 (ratioLog), grain) * env * wet;
            L[i] = L[i] * dry + y;
            R[i] = R[i] * dry + y;
        }
        clock.end (beat0, inc, n);
    }
private:
    // the notes of the arpeggio in semitones over the played note, low to high, over 'range' octaves + the top
    void buildNotes (int chord, int range, int key, int scale)
    {
        static const int shapes[8][4] { { 0, 4, 7, -1 }, { 0, 3, 7, -1 }, { 0, 7, -1, -1 }, { 0, -1, -1, -1 },
                                        { 0, 5, 7, -1 }, { 0, 4, 7, 11 }, { 0, 3, 7, 10 }, { 0, 4, 7, 10 } };
        int base[4] { 0, 4, 7, -1 };
        if (chord < 8)
            for (int k = 0; k < 4; ++k) base[k] = shapes[chord][k];
        else
        {
            // scale steps over the played note: unison, 3rd, 5th (and 7th); without a note yet: a major triad
            static const int ivs[4] { 7, 9, 11, 13 };   // INTERVALS: Unison, +3rd, +5th, +7th
            const int note = tracker.haveNote ? tracker.note : -1;
            for (int k = 0; k < 4; ++k)
                base[k] = (k == 3 && chord == 8) ? -1
                        : note >= 0 ? harmonySemitones (note, key, scale, ivs[k]) : (k == 0 ? 0 : k == 1 ? 4 : k == 2 ? 7 : 11);
        }
        count = 0;
        for (int o = 0; o < range; ++o)
            for (int k = 0; k < 4; ++k)
                if (base[k] >= 0 && (k == 0 || base[k] > 0)) semis[(size_t) count++] = base[k] + 12 * o;
        semis[(size_t) count++] = 12 * range;   // the top: the octave over the last
    }
    int nextIndex (int pattern)
    {
        const int m = std::max (1, count);
        ++pos;
        switch (pattern)
        {
            case 1:  return m - 1 - (pos % m);                                        // down
            case 2:  { const int per = std::max (1, 2 * m - 2); const int k = pos % per; return k < m ? k : per - k; }   // up-down
            case 3:                                                                   // random, never the same twice
            {
                rng = rng * 1664525u + 1013904223u;
                int k = (int) ((rng >> 8) % (uint32_t) m);
                if (k == idx && m > 1) k = (k + 1) % m;
                return k;
            }
            case 4:  { const int k = pos % (2 * m); return std::min (m - 1, (k / 2) + (k % 2) * 2); }   // bounce 1-3-2-4...
            default: return pos % m;                                                  // up
        }
    }
    double sr = 48000;
    BeatClock clock;
    Shifter shift;
    PitchTracker tracker;
    std::array<int, 16> semis {};
    int count = 1, lastStep = -1, idx = 0, pos = -1;
    float env = 0.0f, ratioLog = 0.0f, targetLog = 0.0f;
    uint32_t rng = 12345u;
};

// ---------------------------------------------------------------- shared: a pick attack, and band-limited waves
struct AttackDetect   // a new note: the level jumps well above its recent average, then must fall back to re-arm
{
    float fast = 0, slow = 0, kf = 0.1f, ks = 0.01f;
    int holdOff = 0, gap = 1000;
    bool armed = true;
    void prepare (double sr) { kf = timeCoef (3.0f, sr); ks = timeCoef (80.0f, sr); gap = (int) (0.08 * sr); reset(); }
    void reset() { fast = slow = 0; holdOff = 0; armed = true; }
    bool push (float x)
    {
        const float a = std::abs (x);
        fast += (a - fast) * kf;
        slow += (a - slow) * ks;
        if (! armed && fast < slow) armed = true;
        if (holdOff > 0) { --holdOff; return false; }
        if (armed && fast > 2.2f * slow && fast > 2e-3f) { armed = false; holdOff = gap; return true; }
        return false;
    }
};
inline float polyBlep (float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
struct Osc   // saw / square / sine / two detuned saws, phase in 0..1
{
    float ph = 0, ph2 = 0.37f, sub = 0;
    float tick (int wave, float hz, double sr)
    {
        const float dt = std::min (0.45f, hz / (float) sr);
        ph += dt; if (ph >= 1.0f) ph -= 1.0f;
        float y;
        switch (wave)
        {
            case 1:
            {
                y = ph < 0.5f ? 1.0f : -1.0f;
                y += polyBlep (ph, dt);
                float t2 = ph + 0.5f; if (t2 >= 1.0f) t2 -= 1.0f;
                y -= polyBlep (t2, dt);
                y *= 0.8f;   // a square is louder than a saw at the same peak
                break;
            }
            case 2: y = std::sin (kTwoPi * ph) * 1.2f; break;
            case 3:
            {
                const float dt2 = dt * 1.0081f;   // +14 cents
                ph2 += dt2; if (ph2 >= 1.0f) ph2 -= 1.0f;
                y = 0.6f * ((2.0f * ph - 1.0f - polyBlep (ph, dt)) + (2.0f * ph2 - 1.0f - polyBlep (ph2, dt2)));
                break;
            }
            default: y = 2.0f * ph - 1.0f - polyBlep (ph, dt); break;
        }
        return y;
    }
    // a square an octave below, for the sub
    float subTick (float hz, double sr)
    {
        const float dt = std::min (0.45f, 0.5f * hz / (float) sr);
        sub += dt; if (sub >= 1.0f) sub -= 1.0f;
        float y = sub < 0.5f ? 1.0f : -1.0f;
        y += polyBlep (sub, dt);
        float t2 = sub + 0.5f; if (t2 >= 1.0f) t2 -= 1.0f;
        return 0.7f * (y - polyBlep (t2, dt));
    }
};

// ---------------------------------------------------------------- 19. Bit crusher
class BitCrusher : public Module
{
public:
    void prepare (double s) override { sr = s; reset(); }
    void reset() override { holdL = holdR = 0; ph = 1.0f; lpL.reset(); lpR.reset(); lastTone = -1.0f; }
    void process (float* L, float* R, int n, const Context& c) override
    {
        const float q = std::exp2 (c.p[pBcBits] - 1.0f);   // levels per polarity: 6 bits = 32 steps each way
        const float step = std::clamp (c.p[pBcRate] / (float) sr, 0.0f, 1.0f);
        const float mix = c.p[pBcMix], gain = dbToGain (c.p[pBcLevel]);
        if (std::abs (c.p[pBcTone] - lastTone) > 0.5f)
        {
            lastTone = c.p[pBcTone];
            lpL.set (lastTone, 0.707f, sr); lpR.set (lastTone, 0.707f, sr);
        }
        for (int i = 0; i < n; ++i)
        {
            ph += step;
            if (ph >= 1.0f) { ph -= 1.0f; holdL = L[i]; holdR = R[i]; }   // fewer samples a second: hold each one longer
            float lp, bp, hp;
            lpL.process (std::round (std::clamp (holdL, -1.0f, 1.0f) * q) / q, lp, bp, hp);
            const float wl = lp;
            lpR.process (std::round (std::clamp (holdR, -1.0f, 1.0f) * q) / q, lp, bp, hp);
            const float wr = lp;
            L[i] = (L[i] + (wl - L[i]) * mix) * gain;
            R[i] = (R[i] + (wr - R[i]) * mix) * gain;
        }
    }
private:
    double sr = 48000.0;
    float holdL = 0, holdR = 0, ph = 1.0f, lastTone = -1.0f;
    Svf lpL, lpR;
};

// ---------------------------------------------------------------- 20. Ring modulator
// The guitar times a sine: fixed (clangy, out of tune on purpose) or following the note you play (metallic but in
// tune: the carrier sits an interval above your note).
class RingMod : public Module
{
public:
    void prepare (double s) override { sr = s; tracker.prepare (s); reset(); }
    void reset() override { tracker.reset(); phase = 0.0; lfo.phase = 0.0f; noteHz = 220.0f; hz = -1.0f; }
    void process (float* L, float* R, int n, const Context& c) override
    {
        static constexpr float kRatio[8] { 1.0f, 0.5f, 1.5f, 2.0f, 3.0f, 4.0f, 1.41421356f, 1.18920712f };
        const bool follow = (int) std::lround (c.p[pRmCarrier]) == 1;
        const float ratio = kRatio[std::clamp ((int) std::lround (c.p[pRmInterval]), 0, 7)];
        const float mix = c.p[pRmMix], depth = c.p[pRmLfoDepth];
        const float k = timeCoef (12.0f, sr);
        const float norm = 1.0f / std::sqrt ((1.0f - mix) * (1.0f - mix) + mix * mix);   // dry and ring don't add up in phase
        for (int i = 0; i < n; ++i)
        {
            const float x = 0.5f * (L[i] + R[i]);
            if (follow && tracker.push (x) && tracker.voiced && tracker.period > 2.0f)
                noteHz = (float) sr / tracker.period;
            const float target = follow ? noteHz * ratio : c.p[pRmFreq];
            hz = hz < 0.0f ? target : hz + (target - hz) * k;
            float f = hz;
            if (depth > 0.0f) f *= std::exp2 (depth * Lfo::sine (lfo.advance (c.p[pRmLfoRate], sr)));   // up to an octave either way
            phase += (double) f / sr;
            phase -= std::floor (phase);
            const float car = std::sin ((float) (kTwoPi * phase)) * 1.41421356f;   // a sine carrier halves the power: keep the level
            L[i] = (L[i] + (L[i] * car - L[i]) * mix) * norm;
            R[i] = (R[i] + (R[i] * car - R[i]) * mix) * norm;
        }
    }
private:
    double sr = 48000.0, phase = 0.0;
    PitchTracker tracker;
    Lfo lfo;
    float noteHz = 220.0f, hz = -1.0f;
};

// ---------------------------------------------------------------- 21. Freeze
// Holds a sound forever: a short piece of what you played is captured and played back as overlapping grains
// with random start points (a smooth drone, no loop click). Hold = switching it on holds what rings (or the next
// note if nothing does); Every note = each new note replaces the held one; Stack = each note joins the drone
// (three at most, the oldest fades). Runs itself so it can listen while off: switching on grabs what's ringing.
class Freeze : public Module
{
public:
    bool alwaysRun() const override { return true; }
    void prepare (double s) override
    {
        sr = s;
        capLen = (int) (0.4 * sr);
        grainLen = (int) (0.18 * sr);
        ring.assign ((size_t) capLen, 0.0f);
        for (auto& l : layers) l.buf.assign ((size_t) capLen, 0.0f);
        attack.prepare (sr);
        reset();
    }
    void reset() override
    {
        std::fill (ring.begin(), ring.end(), 0.0f);
        w = 0;
        for (auto& l : layers) { l.gain = 0; l.target = 0; l.active = false; l.age = 0; }
        capturing = -1; capPos = 0; captureIn = -1; armed = false; wasOn = false; dryG = 1.0f;
        attack.reset(); lpL.reset(); lpR.reset(); lastTone = -1.0f; stamp = 0;
    }
    void process (float* L, float* R, int n, const Context& c) override
    {
        const bool on = c.p[pFreezeOn] > 0.5f;
        const int mode = std::clamp ((int) std::lround (c.p[pFzMode]), 0, 2);
        const float rise = 1.0f / std::max (1.0f, c.p[pFzRise] * 0.001f * (float) sr);
        const float fall = 1.0f / std::max (1.0f, c.p[pFzFall] * 0.001f * (float) sr);
        const float level = c.p[pFzLevel], dryTarget = on ? c.p[pFzDry] : 1.0f;
        const float dryStep = 1.0f / (0.015f * (float) sr);
        if (std::abs (c.p[pFzTone] - lastTone) > 0.5f)
        {
            lastTone = c.p[pFzTone];
            lpL.set (lastTone, 0.707f, sr); lpR.set (lastTone, 0.707f, sr);
        }
        bool playing = false;
        for (auto& l : layers) playing = playing || l.active;
        if (! on && ! wasOn && ! playing && dryG >= 1.0f && capturing < 0)
        {
            // off and silent: just listen (so switching on can grab what rings); the sound passes untouched
            for (int i = 0; i < n; ++i) { ring[(size_t) w] = 0.5f * (L[i] + R[i]); w = (w + 1) % capLen; attack.push (ring[(size_t) ((w + capLen - 1) % capLen)]); }
            return;
        }
        for (int i = 0; i < n; ++i)
        {
            const float x = 0.5f * (L[i] + R[i]);
            ring[(size_t) w] = x;
            w = (w + 1) % capLen;
            const bool hit = attack.push (x);
            if (on && ! wasOn)
            {
                // switched on: hold what's ringing now, or the next note if it's quiet
                if (recentLevel() > 1e-4f) grabRing (mode);
                else armed = true;
            }
            if (! on && wasOn)
                for (auto& l : layers) l.target = 0.0f;   // let go: everything fades with Fall
            wasOn = on;
            if (on && hit && (armed || mode != 0)) { captureIn = (int) (0.05 * sr); armed = false; }   // just past the pick's click
            if (captureIn >= 0 && --captureIn < 0) startCapture();
            if (capturing >= 0)
            {
                auto& l = layers[(size_t) capturing];
                l.buf[(size_t) capPos] = x;
                if (++capPos >= capLen) finishCapture (mode);
            }
            // the held sound: grains from each layer, each layer rising and falling on its own
            float fl = 0.0f, fr = 0.0f;
            for (auto& l : layers)
            {
                if (! l.active) continue;
                const float step = l.target > l.gain ? rise : (mode == 2 && on ? fall * 0.25f : fall);
                l.gain = l.target > l.gain ? std::min (l.target, l.gain + step) : std::max (l.target, l.gain - step);
                if (l.gain <= 0.0f && l.target <= 0.0f) { l.active = false; continue; }
                float gl = 0.0f, gr = 0.0f;
                for (int v = 0; v < kGrains; ++v)
                {
                    gl += grain (l.voices[(size_t) v], l, rngL);
                    gr += grain (l.voicesR[(size_t) v], l, rngR);
                }
                fl += gl * l.gain;
                fr += gr * l.gain;
            }
            float lp, bp, hp;
            lpL.process (fl, lp, bp, hp); fl = lp;
            lpR.process (fr, lp, bp, hp); fr = lp;
            dryG = dryG < dryTarget ? std::min (dryTarget, dryG + dryStep) : std::max (dryTarget, dryG - dryStep);
            L[i] = L[i] * dryG + fl * level;
            R[i] = R[i] * dryG + fr * level;
        }
    }
private:
    static constexpr int kGrains = 4, kLayers = 3;
    struct Grain { int start = 0, age = 0; };
    struct Layer
    {
        std::vector<float> buf;
        float gain = 0, target = 0;
        bool active = false;
        int age = 0;   // capture order (stack: the oldest goes first)
        std::array<Grain, kGrains> voices, voicesR;
    };
    float grain (Grain& g, const Layer& l, uint32_t& rng)
    {
        if (g.age >= grainLen)
        {
            rng = rng * 1664525u + 1013904223u;
            g.start = (int) ((rng >> 8) % (uint32_t) std::max (1, capLen - grainLen));
            g.age = 0;
        }
        const float u = (float) g.age / (float) grainLen;
        const float win = 0.5f - 0.5f * std::cos (kTwoPi * u);
        const float y = l.buf[(size_t) (g.start + g.age)] * win;
        ++g.age;
        return y * 0.816f;   // four Hann grains at random phases add up to about the captured level
    }
    float recentLevel() const
    {
        double e = 0.0;
        for (float v : ring) e += (double) v * v;
        return (float) (e / (double) capLen);
    }
    int freeLayer()
    {
        for (int k = 0; k < kLayers; ++k) if (! layers[(size_t) k].active && k != capturing) return k;
        int oldest = 0;   // all busy: reuse the oldest
        for (int k = 1; k < kLayers; ++k) if (layers[(size_t) k].age < layers[(size_t) oldest].age) oldest = k;
        return oldest;
    }
    void startCapture()
    {
        capturing = freeLayer();
        capPos = 0;
    }
    void finishCapture (int mode)
    {
        auto& l = layers[(size_t) capturing];
        activate (l, mode);
        capturing = -1;
    }
    void grabRing (int mode)
    {
        const int k = freeLayer();
        auto& l = layers[(size_t) k];
        for (int i = 0; i < capLen; ++i) l.buf[(size_t) i] = ring[(size_t) ((w + i) % capLen)];
        activate (l, mode);
    }
    void activate (Layer& l, int mode)
    {
        if (mode != 2)
        {
            for (auto& o : layers) if (&o != &l) o.target = 0.0f;   // hold / every note: the new one replaces
        }
        else
        {
            int active = 0;
            for (auto& o : layers)
                if (&o != &l && o.active && o.target > 0.0f) { ++active; o.target *= 0.7f; }   // older notes sink under the new one
            if (active >= kLayers - 1)
            {
                Layer* oldest = nullptr;
                for (auto& o : layers) if (&o != &l && o.active && o.target > 0.0f && (! oldest || o.age < oldest->age)) oldest = &o;
                if (oldest) oldest->target = 0.0f;
            }
        }
        l.active = true;
        l.gain = 0.0f;
        l.target = mode == 2 ? 0.7f : 1.0f;   // stacked layers a little softer, so three stay about as loud as one
        l.age = ++stamp;
        for (int v = 0; v < kGrains; ++v)
        {
            l.voices[(size_t) v] = { 0, grainLen * v / kGrains };
            l.voicesR[(size_t) v] = { (capLen - grainLen) / 2, grainLen * v / kGrains + grainLen / 8 };
        }
    }
    double sr = 48000.0;
    int capLen = 19200, grainLen = 8640, w = 0, capturing = -1, capPos = 0, captureIn = -1, stamp = 0;
    bool armed = false, wasOn = false;
    float dryG = 1.0f, lastTone = -1.0f;
    uint32_t rngL = 12345u, rngR = 67890u;
    std::vector<float> ring;
    std::array<Layer, kLayers> layers;
    AttackDetect attack;
    Svf lpL, lpR;
};

// ---------------------------------------------------------------- 22. Guitar synth
// One at a time: the pitch tracker drives oscillators (bends and slides follow, glide between notes). Chords: a
// bank of semitone band-pass filters (E2 .. E6) listens for every note at once; each note found (a loudest
// neighbour, not just an overtone of a lower note) gets its own oscillator, loud as the note is. Both go through a
// resonant low-pass that sweeps open on every pick attack.
class GuitarSynth : public Module
{
public:
    void prepare (double s) override
    {
        sr = s;
        tracker.prepare (s);
        tracker.setHop (24);   // a reading every 3 ms
        tracker.setFastStart (true);
        attack.prepare (s);
        gateK = timeCoef (1.5f, s);
        maxWait = (int) (0.06 * s);
        dec = std::max (1, (int) std::lround (sr / 12000.0));
        dsr = sr / dec;
        aa1.set (2500.0f, 0.54f, sr); aa2.set (2500.0f, 1.31f, sr);
        for (int k = 0; k < kBands; ++k) bands[(size_t) k].set (noteHz (kLow + k), kBandQ, dsr);
        envK = timeCoef (4.0f, dsr);
        reset();
    }
    void reset() override
    {
        tracker.reset(); attack.reset();
        aa1.reset(); aa2.reset();
        for (auto& b : bands) b.reset();
        env.fill (0.0f); target.fill (0.0f); amp.fill (0.0f);
        for (auto& o : oscs) o = {};
        mono = {}; monoHz = 0.0f; monoTarget = 0.0f; inEnv = 0.0f; gate = 1.0f; waiting = 0; fenv = 0.0f; decCount = 0; pickCount = 0; filterCount = 0;
        filter.reset(); lowest = -1;
    }
    void process (float* L, float* R, int n, const Context& c) override
    {
        static constexpr float kOct[4] { 0.25f, 0.5f, 1.0f, 2.0f };
        const bool poly = (int) std::lround (c.p[pGsNotes]) == 1;
        const int wave = std::clamp ((int) std::lround (c.p[pGsWave]), 0, 3);
        const float oct = kOct[std::clamp ((int) std::lround (c.p[pGsOctave]), 0, 3)];
        const float subLvl = c.p[pGsSub], sweep = c.p[pGsSweep], dry = c.p[pGsDry], level = c.p[pGsLevel];
        const float q = 0.7f + 9.0f * c.p[pGsReso];
        const float fenvK = 1.0f - std::exp (-1.0f / std::max (1.0f, c.p[pGsDecay] * 0.001f * (float) sr));
        const float atkK = timeCoef (c.p[pGsAttack], sr), relK = timeCoef (60.0f, sr);
        const float glideK = c.p[pGsGlide] <= 0.0f ? 1.0f : timeCoef (c.p[pGsGlide], sr);
        for (int i = 0; i < n; ++i)
        {
            const float x = 0.5f * (L[i] + R[i]);
            const bool picked = attack.push (x);
            if (picked) fenv = 1.0f;   // every pick opens the filter
            fenv -= fenv * fenvK;
            float y = 0.0f;
            if (! poly)
            {
                // A new pick: judge the pitch from the new note only (the old one would hold the reading back for
                // a whole window) and stay quiet until it is found, rather than playing the old note meanwhile.
                if (picked) { tracker.restart(); waiting = maxWait; }
                if (tracker.push (x) && tracker.voiced && tracker.period > 2.0f)
                {
                    const float hz = (float) sr / tracker.period;
                    if (monoHz <= 0.0f || waiting > 0) monoHz = hz;   // a picked note starts on its pitch; glide is for legato
                    monoTarget = hz;
                    waiting = 0;
                }
                if (waiting > 0) --waiting;
                gate += ((waiting > 0 ? 0.0f : 1.0f) - gate) * gateK;
                if (monoHz > 0.0f) monoHz *= std::pow (monoTarget / monoHz, glideK);   // glide in pitch, not in Hz
                const float a = std::abs (x) * 1.4f;
                inEnv += (a - inEnv) * (a > inEnv ? atkK : relK);
                if (monoHz > 0.0f)
                {
                    const float f = monoHz * oct;
                    y = (mono.tick (wave, f, sr) + subLvl * mono.subTick (f, sr)) * inEnv * gate;
                }
            }
            else
            {
                // the note bank runs at ~12 kHz; notes are picked every 16 of its samples (~1.3 ms)
                float lp, bp, hp;
                aa1.process (x, lp, bp, hp); float z = lp;
                aa2.process (z, lp, bp, hp); z = lp;
                if (++decCount >= dec)
                {
                    decCount = 0;
                    for (int k = 0; k < kBands; ++k)
                    {
                        bands[(size_t) k].process (z, lp, bp, hp);
                        const float a = std::abs (bp) * (1.0f / kBandQ) * 3.2f;   // band-pass peak gain is Q: back to the note's level
                        env[(size_t) k] += (a - env[(size_t) k]) * envK;
                    }
                    if (++pickCount >= 16) { pickCount = 0; pickNotes(); }
                }
                for (int k = 0; k < kBands; ++k)
                {
                    float& av = amp[(size_t) k];
                    const float t = target[(size_t) k];
                    av += (t - av) * (t > av ? atkK : relK);
                    if (av < 1e-5f) continue;
                    const float f = noteHz (kLow + k) * oct;
                    float v = oscs[(size_t) k].tick (wave, f, sr);
                    if (k == lowest) v += subLvl * oscs[(size_t) k].subTick (f, sr);   // the sub under the lowest note only
                    y += v * av;
                }
            }
            // the filter, swept open by each pick
            if (++filterCount >= 16 || i == 0)
            {
                filterCount = 0;
                filter.set (std::min (0.45f * (float) sr, c.p[pGsFilter] * std::exp2 (5.0f * sweep * fenv)), q, sr);
            }
            float lp, bp, hp;
            filter.process (y, lp, bp, hp);
            const float out = lp * level * 0.8f;
            L[i] = L[i] * dry + out;
            R[i] = R[i] * dry + out;
        }
    }
private:
    static constexpr int kLow = 40, kBands = 49;   // E2 .. E6
    static constexpr float kBandQ = 13.0f;   // narrow enough to part neighbouring semitones, wide enough to speak fast
    static float noteHz (int midi) { return 440.0f * std::exp2 ((float) (midi - 69) / 12.0f); }
    void pickNotes()
    {
        float mx = 0.0f;
        for (float e : env) mx = std::max (mx, e);
        std::array<bool, kBands> on {};
        int count = 0;
        lowest = -1;
        for (int k = 0; k < kBands; ++k)
        {
            const float e = env[(size_t) k];
            const bool peak = (k == 0 || e > env[(size_t) (k - 1)]) && (k == kBands - 1 || e >= env[(size_t) (k + 1)]);
            bool note = peak && e > 0.003f && e > 0.12f * mx;
            // an overtone of a note already found (octave, octave + fifth, two octaves) isn't a note of its own
            for (int h : { 12, 19, 24, 28, 31 })
                if (note && k - h >= 0 && on[(size_t) (k - h)] && env[(size_t) (k - h)] > 0.15f * e) note = false;
            on[(size_t) k] = note && count < 6;
            if (on[(size_t) k]) { ++count; if (lowest < 0) lowest = k; }
        }
        for (int k = 0; k < kBands; ++k) target[(size_t) k] = on[(size_t) k] ? env[(size_t) k] * 1.4f : 0.0f;
    }
    double sr = 48000.0, dsr = 12000.0;
    int dec = 4, decCount = 0, pickCount = 0, filterCount = 0, lowest = -1;
    PitchTracker tracker;
    AttackDetect attack;
    Svf aa1, aa2, filter;
    std::array<Svf, kBands> bands;
    std::array<float, kBands> env {}, target {}, amp {};
    std::array<Osc, kBands> oscs;
    Osc mono;
    float monoHz = 0.0f, monoTarget = 0.0f, inEnv = 0.0f, fenv = 0.0f, envK = 0.01f, gate = 1.0f, gateK = 0.01f;
    int waiting = 0, maxWait = 2880;   // samples left to wait for a picked note's pitch
};

inline std::unique_ptr<Module> makeModule (int type)
{
    switch (type)
    {
        case mGate:     return std::make_unique<Gate>();
        case mSwell:    return std::make_unique<Swell>();
        case mWah:      return std::make_unique<EnvFilter>();
        case mVibe:     return std::make_unique<UniVibe>();
        case mPhaser:   return std::make_unique<Phaser>();
        case mFlanger:  return std::make_unique<Flanger>();
        case mChorus:   return std::make_unique<Chorus>();
        case mTrem:     return std::make_unique<Tremolo>();
        case mRotary:   return std::make_unique<Rotary>();
        case mDelay:    return std::make_unique<Delay>();
        case mReverb:   return std::make_unique<Reverb>();
        case mPedalWah: return std::make_unique<PedalWah>();
        case mHarm:     return std::make_unique<Harmonizer>();
        case mLoop:     return std::make_unique<FxLoop>();
        case mBass:     return std::make_unique<Bass>();
        case mSlicer:   return std::make_unique<Slicer>();
        case mStepFilter: return std::make_unique<StepFilter>();
        case mArp:      return std::make_unique<Arpeggiator>();
        case mCrush:    return std::make_unique<BitCrusher>();
        case mRing:     return std::make_unique<RingMod>();
        case mFreeze:   return std::make_unique<Freeze>();
        case mSynth:    return std::make_unique<GuitarSynth>();
        default:        return nullptr;
    }
}

// One pedal on the board. Created and destroyed on the UI thread; the audio thread only uses it while a
// published layout refers to it (see Engine::publish).
struct Unit
{
    explicit Unit (int t) : type (t), mod (makeModule (t)) { defaultParams (p); }
    const int type;
    std::unique_ptr<Module> mod;
    float p[kNumParams];            // this pedal's settings in the table layout, so the effect code reads them as before
    float enableGain = 0.0f;        // bypass crossfade
    bool fresh = true, idle = false;
    int silentFor = 0;
    int latency() const { return type == mLoop ? static_cast<const FxLoop*> (mod.get())->latency() : 0; }
};

// A split and its merge: the two paths' buffers, the latency alignment, the crossover and the merge mixer.
struct SplitState
{
    std::vector<float> aL, aR, bL, bR;
    DelayLine align[4];
    Svf xover[8];
    Panner pan[2];
    float gA = 1, gB = 1, mA = 1, mB = 1, sign = 1, lastX = -1;
    float p[kSplitParams] {};
    float acc[3] {};
    void prepare (double sr, int maxBlock)
    {
        for (auto* v : { &aL, &aR, &bL, &bR }) v->assign ((size_t) maxBlock, 0.0f);
        for (auto& d : align) d.prepare ((int) (0.5 * sr) + 8);
        for (auto& f : xover) f.reset();
        for (auto& q : pan) q = Panner {};
        gA = gB = mA = mB = sign = 1.0f; lastX = -1.0f;
    }
};

class Engine
{
public:
    using Types = std::array<int, kMaxSlots>;   // pedal type in each slot, -1 = empty

    Engine()
    {
        defaultParams (params);
        for (auto& sp : splitVals) for (int k = 0; k < kSplitParams; ++k) sp[k] = kParams[kSplitFirst + k].def;
        setLayout (kDefaultOrder, Lanes {});
    }

    // ---- parameter values, written by the plugin (or a test) before each process() call
    float params[kNumParams] {};                        // global settings; in the older interface, every pedal too
    float slotVals[kMaxSlots][1 + kSlotKnobs] {};       // slotMode: per slot, on switch + knobs (normalised 0..1)
    float splitVals[kMaxSplits][kSplitParams] {};       // slotMode: per split, real values (pSpType..pMgBPhase)
    bool slotMode = false;                              // false: every pedal reads params[] (one pedal per type)

    // ---- the board (UI thread). The audio thread picks the new layout up at its next block, without locking.
    void setBoard (board::Chain c, const Types& t)
    {
        std::lock_guard<std::mutex> lk (boardMutex);
        const auto used = board::slotsIn (c);
        for (int s = 0; s < kMaxSlots; ++s)
        {
            const int ty = t[(size_t) s];
            const bool onBoard = ty >= 0 && ty < kNumModules && std::find (used.begin(), used.end(), s) != used.end();
            if (! onBoard) { live[(size_t) s].reset(); types[(size_t) s] = -1; continue; }
            if (live[(size_t) s] == nullptr || live[(size_t) s]->type != ty)
            {
                auto u = std::make_shared<Unit> (ty);
                u->mod->prepare (sr);
                if (ty == mLoop) static_cast<FxLoop&> (*u->mod).setHost (loopHosts[(size_t) s]);
                live[(size_t) s] = std::move (u);
            }
            types[(size_t) s] = ty;
        }
        dropEmpty (c);
        chain = std::move (c);
        publish();
    }
    board::Chain getBoard() const { std::lock_guard<std::mutex> lk (boardMutex); return chain; }
    Types getTypes() const { std::lock_guard<std::mutex> lk (boardMutex); return types; }
    // the effect in a slot, for the UI's displays (UI thread; nullptr = empty)
    Module* module (int slot) const
    {
        std::lock_guard<std::mutex> lk (boardMutex);
        return slot >= 0 && slot < kMaxSlots && live[(size_t) slot] ? live[(size_t) slot]->mod.get() : nullptr;
    }
    void setLoopHost (int slot, LoopHost* h)
    {
        std::lock_guard<std::mutex> lk (boardMutex);
        if (slot < 0 || slot >= kMaxSlots) return;
        loopHosts[(size_t) slot] = h;
        if (live[(size_t) slot] && live[(size_t) slot]->type == mLoop) static_cast<FxLoop&> (*live[(size_t) slot]->mod).setHost (h);
    }
    // frees layouts the audio thread has moved past (UI thread; also done on every setBoard)
    void collectGarbage() { std::lock_guard<std::mutex> lk (boardMutex); collect(); }

    // ---- the older interface: one pedal of each type, slot number = module id, one split (Pre/A/B/Post)
    using Order = std::array<int, kNumModules>;
    using Lanes = std::array<int, kNumModules>;   // indexed by module id
    void setLayout (const Order& order, const Lanes& lanes)
    {
        board::Chain pre, a, b, post;
        for (int m : order)
        {
            if (m < 0 || m >= kNumModules) continue;
            const int ln = lanes[(size_t) m];
            (ln == kLaneA ? a : ln == kLaneB ? b : ln == kLanePost ? post : pre).push_back (board::Node::pedal (m));
        }
        board::Chain c = pre;
        if (! a.empty() || ! b.empty())
        {
            board::Node sp; sp.split = 0; sp.a = a; sp.b = b;
            c.push_back (sp);
        }
        for (auto& n : post) c.push_back (n);
        Types t; t.fill (-1);
        for (int m = 0; m < kNumModules; ++m) t[(size_t) m] = m;
        setBoard (c, t);
    }
    void setOrder (const Order& order) { setLayout (order, getLanes()); }
    void setLanes (const Lanes& lanes) { setLayout (getOrder(), lanes); }
    Order getOrder() const
    {
        Order o {}; size_t k = 0;
        for (int s : board::slotsIn (getBoard())) if (s < kNumModules && k < o.size()) o[k++] = s;
        return o;
    }
    Lanes getLanes() const
    {
        Lanes l {};
        bool afterSplit = false;
        for (const auto& n : getBoard())
        {
            if (n.isSplit())
            {
                for (int s : board::slotsIn (n.a)) if (s < kNumModules) l[(size_t) s] = kLaneA;
                for (int s : board::slotsIn (n.b)) if (s < kNumModules) l[(size_t) s] = kLaneB;
                afterSplit = true;
            }
            else if (n.slot < kNumModules) l[(size_t) n.slot] = afterSplit ? kLanePost : kLanePre;
        }
        return l;
    }
    void setLoopHost (LoopHost* h) { setLoopHost (mLoop, h); }

    // ---- live signal info for the UI: is the signal stereo here? 0 = mono (L == R), 1 = fully different.
    // Pedals that are off report what passes through them.
    std::atomic<float> stereoOut[kMaxSlots] {};                                   // leaving each pedal
    std::atomic<float> stereoIn { 0 };                                            // entering the board
    std::atomic<float> stereoA[kMaxSplits] {}, stereoB[kMaxSplits] {}, stereoMerge[kMaxSplits] {};
    // share of the real-time budget each pedal uses (0.01 = 1 % of one core), smoothed over about a second.
    // An FX Loop counts the plugin it hosts.
    std::atomic<float> cpuLoad[kMaxSlots] {};

    // ---- key learning (call start/stop from the UI; poll state/result)
    void startLearn() { learnState.store (1); learnProgress.store (0); learnCmd.store (1); }
    void stopLearn()  { learnCmd.store (2); }
    std::atomic<int> learnState { 0 };        // 0 idle, 1 listening, 2 result ready
    std::atomic<float> learnProgress { 0 };
    std::atomic<int> learnedKey { 0 }, learnedMinor { -1 };
    std::atomic<int> learnNote { -1 };        // what the learner hears right now

    // ---- tuner: the UI reads tunerFeed while tunerListen is set; tunerMute silences the output (Polytune style)
    TunerFeed tunerFeed;
    std::atomic<bool> tunerListen { false }, tunerMute { false };

    int latency() const { return latencyNow.load(); }   // what the chain adds in total (only hosted plugins)

    // output meters (peak of the last block)
    std::atomic<float> peakL { 0 }, peakR { 0 };

    void prepare (double sampleRate, int maxBlockSize)
    {
        std::lock_guard<std::mutex> lk (boardMutex);
        sr = sampleRate;
        maxBlock = std::max (1, maxBlockSize);
        for (auto& u : live)
            if (u) { u->mod->prepare (sr); u->fresh = true; u->idle = false; u->silentFor = 0; }
        for (auto& sp : splits) sp.prepare (sr, maxBlock);
        learner.prepare (sampleRate);
        tunerFeed.prepare (sampleRate);
        for (auto* v : { &scratchL, &scratchR, &inCopyL, &inCopyR }) v->assign ((size_t) maxBlock, 0.0f);
        std::fill (std::begin (stereoAcc), std::end (stereoAcc), 0.0f);
        inAcc = 0.0f;
        inG = dbToGain (params[pInGain]); outG = dbToGain (params[pOutGain]);
        widthS = params[pWidth]; balS = params[pBalance];
        muteG = tunerMute.load() ? 0.0f : 1.0f;
        prepared = true;
        latencyNow.store (snaps.empty() ? 0 : computeLatency (*snaps.back()));
    }

    // ppq: the song position in beats at the first sample while the host plays (-1 = stopped: rhythmic pedals
    // keep their own time)
    void process (float* L, float* R, int n, double bpm, double ppq = -1.0)
    {
        if (! prepared) return;
        float pl = 0.0f, pr = 0.0f;
        const double beatsPerSample = (bpm > 20.0 ? bpm : 120.0) / 60.0 / sr;
        for (int off = 0; off < n; off += maxBlock)
            processChunk (L + off, R + off, std::min (maxBlock, n - off), bpm, pl, pr,
                          ppq >= 0.0 ? ppq + off * beatsPerSample : -1.0);
        peakL.store (pl); peakR.store (pr);
    }

private:
    struct Op { int kind, id, buf; };   // kind 0: pedal (id = slot), 1: split, 2: merge (id = split).
                                        // buf: 0 = main line, 1 + 2 * split = its path A, 2 + 2 * split = path B
    struct Snapshot
    {
        std::shared_ptr<Unit> keep[kMaxSlots];   // keeps the pedals alive while the audio thread may use them
        Unit* unit[kMaxSlots] {};
        Op ops[kMaxSlots + 2 * kMaxSplits] {};
        int numOps = 0;
        uint64_t gen = 0;
    };

    void dropEmpty (board::Chain& c)
    {
        for (size_t i = 0; i < c.size();)
        {
            auto& n = c[i];
            if (n.isSplit()) { dropEmpty (n.a); dropEmpty (n.b); ++i; }
            else if (n.slot < 0 || n.slot >= kMaxSlots || types[(size_t) n.slot] < 0) c.erase (c.begin() + (long) i);
            else ++i;
        }
    }

    static void compile (const board::Chain& c, int buf, Snapshot& s)
    {
        for (const auto& n : c)
        {
            if (s.numOps >= (int) (sizeof (s.ops) / sizeof (s.ops[0])) - 1) return;
            if (n.isSplit())
            {
                s.ops[s.numOps++] = { 1, n.split, buf };
                compile (n.a, 1 + 2 * n.split, s);
                compile (n.b, 2 + 2 * n.split, s);
                s.ops[s.numOps++] = { 2, n.split, buf };
            }
            else s.ops[s.numOps++] = { 0, n.slot, buf };
        }
    }

    // Publishing: the audio thread reads 'next' at the start of each block and reports the generation it uses
    // in 'ackGen'. Older layouts (and pedals only they refer to) are freed here, on the UI thread.
    void publish()
    {
        auto snap = std::make_unique<Snapshot>();
        snap->gen = ++genCounter;
        for (int s = 0; s < kMaxSlots; ++s) { snap->keep[s] = live[(size_t) s]; snap->unit[s] = live[(size_t) s].get(); }
        compile (chain, 0, *snap);
        latencyNow.store (computeLatency (*snap));
        next.store (snap.get(), std::memory_order_release);
        snaps.push_back (std::move (snap));
        collect();
    }
    void collect()
    {
        const uint64_t ack = ackGen.load (std::memory_order_acquire);
        if (snaps.size() < 2) return;
        auto newest = snaps.back().get();
        snaps.erase (std::remove_if (snaps.begin(), snaps.end(),
                                     [&] (const std::unique_ptr<Snapshot>& s) { return s.get() != newest && s->gen < ack; }),
                     snaps.end());
    }
    static int computeLatency (const Snapshot& s)
    {
        int lat[1 + 2 * kMaxSplits] {};
        for (int i = 0; i < s.numOps; ++i)
        {
            const auto& op = s.ops[i];
            if (op.kind == 0) { if (s.unit[op.id]) lat[op.buf] += s.unit[op.id]->latency(); }
            else if (op.kind == 1) lat[1 + 2 * op.id] = lat[2 + 2 * op.id] = lat[op.buf];
            else lat[op.buf] = std::max (lat[1 + 2 * op.id], lat[2 + 2 * op.id]);
        }
        return lat[0];
    }

    void processChunk (float* L, float* R, int n, double bpm, float& pl, float& pr, double ppq)
    {
        if (Snapshot* s = next.load (std::memory_order_acquire); s != cur) cur = s;
        if (cur != nullptr) ackGen.store (cur->gen, std::memory_order_release);

        if (tunerListen.load (std::memory_order_relaxed)) tunerFeed.push (L, R, n);   // the raw input

        Context ctx;
        ctx.sr = sr; ctx.bpm = bpm > 20.0 ? bpm : 120.0; ctx.ppq = ppq;
        const float inTarget = dbToGain (params[pInGain]);
        const float sm = timeCoef (20.0f, sr);
        for (int i = 0; i < n; ++i) { inG += (inTarget - inG) * sm; L[i] *= inG; R[i] *= inG; }

        runLearner (L, R, n);
        measure (stereoIn, inAcc, L, R, n);

        int lat[1 + 2 * kMaxSplits] {};
        if (cur != nullptr)
            for (int k = 0; k < cur->numOps; ++k)
            {
                const auto& op = cur->ops[k];
                float* bl = L; float* br = R;
                if (op.buf > 0)
                {
                    auto& sp = splits[(size_t) ((op.buf - 1) / 2)];
                    const bool isA = (op.buf - 1) % 2 == 0;
                    bl = (isA ? sp.aL : sp.bL).data(); br = (isA ? sp.aR : sp.bR).data();
                }
                if (op.kind == 0)
                {
                    Unit* u = cur->unit[op.id];
                    if (u == nullptr) continue;
                    if (slotMode) slotToParams (u->type, slotVals[op.id], u->p);
                    else std::copy (params, params + kNumParams, u->p);
                    const auto t0 = std::chrono::steady_clock::now();
                    processUnit (*u, bl, br, n, ctx);
                    const double took = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
                    const float load = (float) (took * sr / n);
                    const float smooth = std::min (1.0f, (float) n / (float) sr * 3.0f);   // ~0.3 s smoothing
                    cpuLoad[op.id].store (cpuLoad[op.id].load (std::memory_order_relaxed) * (1.0f - smooth) + load * smooth,
                                          std::memory_order_relaxed);
                    lat[op.buf] += u->latency();
                    measure (stereoOut[op.id], stereoAcc[op.id], bl, br, n);
                }
                else
                {
                    auto& sp = splits[(size_t) op.id];
                    const int a = 1 + 2 * op.id, b = 2 + 2 * op.id;
                    if (op.kind == 1)
                    {
                        if (slotMode) std::copy (splitVals[op.id], splitVals[op.id] + kSplitParams, sp.p);
                        else std::copy (params + kSplitFirst, params + kSplitFirst + kSplitParams, sp.p);
                        split (sp, bl, br, n);
                        lat[a] = lat[b] = lat[op.buf];
                        measure (stereoA[op.id], sp.acc[0], sp.aL.data(), sp.aR.data(), n);
                        measure (stereoB[op.id], sp.acc[1], sp.bL.data(), sp.bR.data(), n);
                    }
                    else
                    {
                        // a hosted plugin adds latency: delay the other path so both line up again at the merge
                        alignPath (sp, 0, n, lat[b] - lat[a]);
                        alignPath (sp, 1, n, lat[a] - lat[b]);
                        merge (sp, bl, br, n);
                        lat[op.buf] = std::max (lat[a], lat[b]);
                        measure (stereoMerge[op.id], sp.acc[2], bl, br, n);
                    }
                }
            }
        latencyNow.store (lat[0], std::memory_order_relaxed);

        // master: output gain, stereo width (mid/side), balance, tuner mute
        const float outTarget = dbToGain (params[pOutGain]);
        const float muteTarget = tunerMute.load (std::memory_order_relaxed) ? 0.0f : 1.0f;
        for (int i = 0; i < n; ++i)
        {
            outG += (outTarget - outG) * sm;
            widthS += (params[pWidth] - widthS) * sm;
            balS += (params[pBalance] - balS) * sm;
            muteG += (muteTarget - muteG) * sm;
            const float m = 0.5f * (L[i] + R[i]), s = 0.5f * (L[i] - R[i]) * widthS;
            float l = (m + s) * outG * muteG, r = (m - s) * outG * muteG;
            l *= std::min (1.0f, 1.0f - balS);
            r *= std::min (1.0f, 1.0f + balS);
            L[i] = l; R[i] = r;
            pl = std::max (pl, std::abs (l)); pr = std::max (pr, std::abs (r));
        }
    }

    // how different L and R are (side energy / total), smoothed over ~0.3 s
    void measure (std::atomic<float>& out, float& acc, const float* L, const float* R, int n)
    {
        float side = 0.0f, tot = 1e-12f;
        for (int i = 0; i < n; ++i) { const float d = L[i] - R[i]; side += d * d; tot += L[i] * L[i] + R[i] * R[i]; }
        if (tot < 1e-9f * (float) n) return;   // silence: keep showing the last state
        const float k = std::min (1.0f, (float) n / (0.3f * (float) sr));
        acc += (std::min (1.0f, 2.0f * side / tot) - acc) * k;
        out.store (acc, std::memory_order_relaxed);
    }

    // split parameter k (relative to pSpType)
    static constexpr int kType = pSpType - kSplitFirst, kRoute = pSpRoute - kSplitFirst, kFreq = pSpFreq - kSplitFirst,
                         kALevel = pMgALevel - kSplitFirst, kAPan = pMgAPan - kSplitFirst, kBLevel = pMgBLevel - kSplitFirst,
                         kBPan = pMgBPan - kSplitFirst, kBPhase = pMgBPhase - kSplitFirst;

    void split (SplitState& sp, const float* L, const float* R, int n)
    {
        const int type = (int) sp.p[kType];
        const float route = sp.p[kRoute];
        const float tA = type == 1 ? std::min (1.0f, 1.0f - route) : 1.0f;
        const float tB = type == 1 ? std::min (1.0f, 1.0f + route) : 1.0f;
        const float sm = timeCoef (20.0f, sr);
        if (type == 2 && fcmp::differs (sp.p[kFreq], sp.lastX))
        {
            sp.lastX = sp.p[kFreq];
            for (auto& f : sp.xover) f.set (sp.lastX, 0.7071f, sr);
        }
        float* aL = sp.aL.data(); float* aR = sp.aR.data(); float* bL = sp.bL.data(); float* bR = sp.bR.data();
        for (int i = 0; i < n; ++i)
        {
            sp.gA += (tA - sp.gA) * sm; sp.gB += (tB - sp.gB) * sm;
            if (type == 2)   // Linkwitz-Riley 4th order: lows to A, highs to B, they sum back flat
            {
                float lp, bp, hp, lp2, hp2;
                sp.xover[0].process (L[i], lp, bp, hp);  sp.xover[1].process (lp, lp2, bp, hp);  aL[i] = lp2;
                sp.xover[2].process (L[i], lp, bp, hp);  sp.xover[3].process (hp, lp, bp, hp2);  bL[i] = hp2;
                sp.xover[4].process (R[i], lp, bp, hp);  sp.xover[5].process (lp, lp2, bp, hp);  aR[i] = lp2;
                sp.xover[6].process (R[i], lp, bp, hp);  sp.xover[7].process (hp, lp, bp, hp2);  bR[i] = hp2;
            }
            else
            {
                aL[i] = L[i] * sp.gA; aR[i] = R[i] * sp.gA;
                bL[i] = L[i] * sp.gB; bR[i] = R[i] * sp.gB;
            }
        }
    }

    static void alignPath (SplitState& sp, int path, int n, int delay)
    {
        float* l = path == 0 ? sp.aL.data() : sp.bL.data();
        float* r = path == 0 ? sp.aR.data() : sp.bR.data();
        DelayLine& dl = sp.align[path * 2];
        DelayLine& dr = sp.align[path * 2 + 1];
        const int d = std::clamp (delay, 0, dl.capacity() - 4);
        for (int i = 0; i < n; ++i)
        {
            dl.push (l[i]); dr.push (r[i]);
            if (d > 0) { l[i] = dl.read ((float) d + 1.0f); r[i] = dr.read ((float) d + 1.0f); }
        }
    }

    void merge (SplitState& sp, float* L, float* R, int n)
    {
        const float tA = dbToGain (sp.p[kALevel]), tB = dbToGain (sp.p[kBLevel]);
        const float tSign = sp.p[kBPhase] > 0.5f ? -1.0f : 1.0f;
        const float sm = timeCoef (20.0f, sr);
        const int type = (int) sp.p[kType];
        for (int i = 0; i < n; ++i)
        {
            sp.mA += (tA - sp.mA) * sm; sp.mB += (tB - sp.mB) * sm; sp.sign += (tSign - sp.sign) * sm;
            float al = sp.aL[(size_t) i] * sp.mA, ar = sp.aR[(size_t) i] * sp.mA;
            float bl = sp.bL[(size_t) i] * sp.mB * sp.sign, br = sp.bR[(size_t) i] * sp.mB * sp.sign;
            sp.pan[0].apply (al, ar, sp.p[kAPan]);
            sp.pan[1].apply (bl, br, sp.p[kBPan]);
            // Y split: both paths carry the full signal, so they're summed at half level (dry A + dry B = the dry
            // signal, unity). Crossover bands already add up to the full signal. A/B route: unity overall.
            const float k = type == 2 ? 1.0f : 1.0f / std::max (1e-3f, sp.gA + sp.gB);
            L[i] = (al + bl) * k; R[i] = (ar + br) * k;
        }
    }

    void processUnit (Unit& u, float* L, float* R, int n, const Context& base)
    {
        Context ctx = base;
        ctx.p = u.p;
        const bool trails = params[pTrails] > 0.5f;
        const float fade = 1.0f / (0.015f * (float) sr);   // 15 ms bypass crossfade
        Module* mod = u.mod.get();
        const bool on = u.p[kOnParam[u.type]] > 0.5f;
        if (u.fresh) { u.enableGain = on ? 1.0f : 0.0f; u.fresh = false; }
        float& g = u.enableGain;
        if (mod->alwaysRun()) { mod->process (L, R, n, ctx); return; }

        if (mod->hasTrails())
        {
            // delay/reverb: the dry signal always passes untouched. Switching the pedal fades its INPUT,
            // so with Trails on, echoes and reverb tails keep ringing after you switch it off.
            if (! on && g <= 0.0f && (! trails || u.idle)) return;
            for (int i = 0; i < n; ++i)
            {
                g = on ? std::min (1.0f, g + fade) : std::max (0.0f, g - fade);
                scratchL[(size_t) i] = L[i] * g;
                scratchR[(size_t) i] = R[i] * g;
                inCopyL[(size_t) i] = scratchL[(size_t) i];
                inCopyR[(size_t) i] = scratchR[(size_t) i];
            }
            mod->process (scratchL.data(), scratchR.data(), n, ctx);
            float energy = 0.0f;
            const float outScale = trails ? 1.0f : g;
            for (int i = 0; i < n; ++i)
            {
                const float wl = scratchL[(size_t) i] - inCopyL[(size_t) i];
                const float wr = scratchR[(size_t) i] - inCopyR[(size_t) i];
                L[i] += wl * outScale;
                R[i] += wr * outScale;
                energy += wl * wl + wr * wr;
            }
            // once a switched-off tail has been silent for 3 s (longer than any echo gap), stop spending CPU on it
            if (on || g > 0.0f || energy > 1e-10f * (float) n) u.silentFor = 0;
            else u.silentFor += n;
            u.idle = ! on && u.silentFor > (int) (3.0 * sr);
            return;
        }

        if (! on && g <= 0.0f) return;
        if (on && g >= 1.0f) { mod->process (L, R, n, ctx); return; }
        std::copy (L, L + n, scratchL.begin()); std::copy (R, R + n, scratchR.begin());
        mod->process (scratchL.data(), scratchR.data(), n, ctx);
        for (int i = 0; i < n; ++i)
        {
            g = on ? std::min (1.0f, g + fade) : std::max (0.0f, g - fade);
            L[i] += (scratchL[(size_t) i] - L[i]) * g;
            R[i] += (scratchR[(size_t) i] - R[i]) * g;
        }
    }

    // Listens to the input while learning and builds a note histogram, then guesses root/key.
    void runLearner (const float* L, const float* R, int n)
    {
        const int cmd = learnCmd.exchange (0);
        if (cmd == 1) { std::fill (std::begin (hist), std::end (hist), 0.0); voicedFrames = 0; learner.reset(); learnState.store (1); learnProgress.store (0); }
        const bool listening = learnState.load() == 1;
        if (! listening) return;
        const int framesNeeded = 560;   // ~6 s of played notes (the tracker analyses ~94 times a second)
        for (int i = 0; i < n; ++i)
            if (learner.push (0.5f * (L[i] + R[i])))
            {
                learnNote.store (learner.voiced ? learner.note : -1);
                if (learner.voiced && learner.note >= 0)
                {
                    hist[learner.note % 12] += 1.0;
                    ++voicedFrames;
                }
            }
        learnProgress.store (std::min (1.0f, (float) voicedFrames / (float) framesNeeded));
        if (cmd == 2 || voicedFrames >= framesNeeded)
        {
            const auto gk = guessKey (hist);
            learnedKey.store (gk.key); learnedMinor.store (gk.minor);
            learnState.store (voicedFrames > 0 ? 2 : 0);
        }
    }

    double sr = 48000;
    int maxBlock = 512;
    bool prepared = false;

    // UI side (under boardMutex)
    mutable std::mutex boardMutex;
    board::Chain chain;
    Types types = [] { Types t; t.fill (-1); return t; }();
    std::array<std::shared_ptr<Unit>, kMaxSlots> live;
    std::array<LoopHost*, kMaxSlots> loopHosts {};
    std::vector<std::unique_ptr<Snapshot>> snaps;
    uint64_t genCounter = 0;

    // shared
    std::atomic<Snapshot*> next { nullptr };
    std::atomic<uint64_t> ackGen { 0 };
    std::atomic<int> latencyNow { 0 };

    // audio side
    Snapshot* cur = nullptr;
    std::array<SplitState, kMaxSplits> splits;
    float stereoAcc[kMaxSlots] {}, inAcc = 0;
    std::vector<float> scratchL, scratchR, inCopyL, inCopyR;
    float inG = 1, outG = 1, widthS = 1, balS = 0, muteG = 1;
    PitchTracker learner;
    std::atomic<int> learnCmd { 0 };
    double hist[12] {};
    int voicedFrames = 0;
};
} // namespace pedal
