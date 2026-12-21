// SynthForge engine checks for every model: sound comes out, stays finite and below clipping,
// notes stop after release, the sustain pedal holds them, voice stealing survives a flood of notes,
// and the CPU cost of a full chord stays small. Run via tests/run.sh.
#include "../Source/SynthEngine.h"
#include <chrono>
#include <cstdio>
#include <vector>
#include <memory>

using namespace synth;
static int failures = 0;
#define CHECK(cond, ...) do { if (! (cond)) { std::printf ("  FAIL: " __VA_ARGS__); std::printf ("\n"); ++failures; } } while (0)

struct Stats { float peak = 0, rms = 0; bool finite = true; };

static Stats run (Engine& e, int samples)
{
    std::vector<float> L ((size_t) samples), R ((size_t) samples);
    Stats s;
    double sum = 0;
    for (int pos = 0; pos < samples; pos += 480)
    {
        const int n = std::min (480, samples - pos);
        e.render (L.data() + pos, R.data() + pos, n);
    }
    for (int i = 0; i < samples; ++i)
    {
        const float l = L[(size_t) i], r = R[(size_t) i];
        if (! std::isfinite (l) || ! std::isfinite (r)) s.finite = false;
        s.peak = std::max (s.peak, std::max (std::fabs (l), std::fabs (r)));
        sum += 0.5 * (l * l + r * r);
    }
    s.rms = (float) std::sqrt (sum / samples);
    return s;
}

static float db (float x) { return 20.0f * std::log10 (std::max (x, 1.0e-9f)); }

// A stand-in for the user's samples: a sung-like tone (220 Hz + harmonics, slow vibrato) at A3, soft and loud
static std::shared_ptr<SampleSet> testSamples()
{
    std::vector<RawSample> raw;
    for (int layer = 0; layer < 2; ++layer)
    {
        RawSample r;
        r.name = layer == 0 ? "choir_A3_soft.wav" : "choir A3 loud.wav";
        r.sampleRate = 44100.0;
        const float a = layer == 0 ? 0.1f : 0.4f;
        for (int i = 0; i < 44100 * 2; ++i)
        {
            const float t = (float) i / 44100.0f;
            float x = 0.0f;
            for (int h = 1; h <= 6; ++h) x += std::sin (kTwoPi * 220.0f * (float) h * t) / (float) h;
            r.l.push_back (a * x * std::min (1.0f, t / 0.05f));
        }
        raw.push_back (std::move (r));
    }
    return SampleSet::build (raw, "test");
}
static const auto gTestSamples = testSamples();

// ---- spectrum helpers for the piano / choir checks (Goertzel: power of x at one frequency, Hann window)
static float powerAt (const std::vector<float>& x, int from, int len, float hz, float sr)
{
    const float w = kTwoPi * hz / sr, cw = 2.0f * std::cos (w);
    double s1 = 0, s2 = 0;
    for (int i = 0; i < len; ++i)
    {
        const double win = 0.5 - 0.5 * std::cos (kTwoPi * (float) i / (float) (len - 1));
        const double s0 = x[(size_t) (from + i)] * win + cw * s1 - s2;
        s2 = s1; s1 = s0;
    }
    return (float) (s1 * s1 + s2 * s2 - cw * s1 * s2);
}
static float bandPower (const std::vector<float>& x, int from, int len, float lo, float hi, float sr)
{
    float sum = 0;
    for (float f = lo; f < hi; f += 10.0f) sum += powerAt (x, from, len, f, sr);
    return sum;
}
static float centroid (const std::vector<float>& x, int from, int len, float sr)
{
    double num = 0, den = 0;
    for (float f = 20.0f; f < 12000.0f; f += 10.0f) { const float p = std::sqrt (powerAt (x, from, len, f, sr)); num += p * f; den += p; }
    return (float) (num / den);
}
// one note, dry, mono (L+R)/2
static std::vector<float> playNote (int model, const float* knobs, int note, float vel, float holdSec, float totalSec)
{
    const float sr = 48000.0f;
    Engine e;
    e.model = model; e.space = 0.0f; e.release = 0.2f;
    for (int k = 0; k < kNumKnobs; ++k) e.knobs[model][k] = knobs[k];
    e.prepare (sr);
    e.noteOn (note, vel);
    const int total = (int) (totalSec * sr), off = (int) (holdSec * sr);
    std::vector<float> L ((size_t) total), R ((size_t) total), m ((size_t) total);
    bool released = false;
    for (int pos = 0; pos < total; pos += 64)
    {
        if (! released && pos >= off) { e.noteOff (note); released = true; }
        e.render (L.data() + pos, R.data() + pos, std::min (64, total - pos));
    }
    for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (L[i] + R[i]);
    return m;
}
static float rmsDb (const std::vector<float>& x, int from, int len)
{
    double s = 0;
    for (int i = 0; i < len; ++i) s += (double) x[(size_t) (from + i)] * x[(size_t) (from + i)];
    return 10.0f * (float) std::log10 (s / len + 1e-20);
}

int main()
{
    const float sr = 48000.0f;
    for (int m = 0; m < kNumModels; ++m)
    {
        const char* name = kModels[m].name;
        std::printf ("%s\n", name);

        Engine e;
        e.model = m; e.samples = gTestSamples.get(); e.space = 0.0f; e.release = 0.2f;
        e.prepare (sr);

        // chord (a bass plays one note at a time: its level is set for that)
        if (m == kBass) e.noteOn (48, 0.8f);
        else for (int n : { 48, 60, 64, 67 }) e.noteOn (n, 0.8f);
        const auto held = run (e, (int) sr);
        CHECK (held.finite, "%s: output not finite", name);
        CHECK (held.rms > 0.005f, "%s: too quiet (%.1f dB)", name, db (held.rms));
        CHECK (held.peak < 0.99f, "%s: hitting the clipper (peak %.2f)", name, held.peak);
        std::printf ("  chord rms %.1f dB, peak %.2f\n", db (held.rms), held.peak);

        // let go during a slow attack (sliding across the on-screen keys): the note must still stop
        {
            Engine a;
            a.model = m; a.samples = gTestSamples.get(); a.space = 0.0f; a.release = 0.3f; a.attack = 0.6f;   // ~0.9 s fade-in
            a.prepare (sr);
            a.noteOn (60, 0.8f);
            run (a, 480);   // 10 ms in
            a.noteOff (60);
            run (a, (int) (sr * 4));
            const auto after = run (a, (int) sr);
            CHECK (a.activeVoices() == 0 && after.rms < 1.0e-5f, "%s: note released during its attack keeps sounding (%.1f dB)", name, db (after.rms));
        }

        // release -> silence and voices freed
        for (int n : { 48, 60, 64, 67 }) e.noteOff (n);   // (harmless for keys that weren't played)
        run (e, (int) (sr * 3));
        const auto after = run (e, (int) (sr * 0.2f));
        CHECK (after.peak < 1.0e-3f, "%s: still sounding after release (%.4f)", name, after.peak);
        CHECK (e.activeVoices() == 0, "%s: %d voices left after release", name, e.activeVoices());

        // sustain pedal keeps notes going after note-off
        e.setSustain (true);
        e.noteOn (60, 0.8f); run (e, 4800); e.noteOff (60);
        run (e, (int) (sr * 0.5f));
        CHECK (e.activeVoices() == 1, "%s: pedal did not hold the note", name);
        e.setSustain (false);
        run (e, (int) (sr * 3));
        CHECK (e.activeVoices() == 0, "%s: note did not stop when the pedal came up", name);

        // flood: more notes than voices
        for (int i = 0; i < 80; ++i) { e.noteOn (30 + i, 1.0f); run (e, 64); }
        const auto flood = run (e, 4800);
        CHECK (flood.finite, "%s: flood not finite", name);
        e.allNotesOff();
        run (e, (int) (sr * 1));

        // extremes: lowest and highest keys, bent, at every knob extreme
        for (float kv : { 0.0f, 1.0f })
        {
            for (int k = 0; k < kNumKnobs; ++k) e.knobs[m][k] = kv;
            e.setPitchBend (kv > 0.5f ? 2.0f : -2.0f);
            e.setModWheel (kv);
            e.noteOn (21, 1.0f); e.noteOn (108, 1.0f);
            const auto x = run (e, (int) sr);
            CHECK (x.finite && x.peak < 1.0f, "%s: knobs at %.0f broke the output", name, kv);
            e.allNotesOff (true);
        }

        // CPU: 8-note chord for 2 s
        Engine c;
        c.model = m; c.samples = gTestSamples.get(); c.space = 0.3f;
        c.prepare (sr);
        for (int n : { 36, 48, 55, 60, 64, 67, 71, 76 }) c.noteOn (n, 0.8f);
        const auto t0 = std::chrono::steady_clock::now();
        run (c, (int) (sr * 2));
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
        const double load = ms / 2000.0 * 100.0;
        std::printf ("  8 notes: %.1f%% of one core\n", load);
        CHECK (load < 25.0, "%s: too heavy (%.1f%%)", name, load);
    }


    // Piano: a real piano's character
    {
        std::printf ("Piano model\n");
        const float sr = 48000.0f;
        const float* grand = kModels[kPiano].defaults;
        // louder = brighter (the hammer squeezes its felt); harder felt = brighter
        const auto soft = playNote (kPiano, grand, 60, 0.25f, 1.0f, 0.5f), loud = playNote (kPiano, grand, 60, 1.0f, 1.0f, 0.5f);
        const float cs = centroid (soft, 0, 14400, sr), cl = centroid (loud, 0, 14400, sr);
        std::printf ("  C4 brightness (spectral centroid): soft %.0f Hz, loud %.0f Hz\n", cs, cl);
        CHECK (cl > cs * 1.5f, "Piano: loud notes should be much brighter than soft ones (%.0f vs %.0f Hz)", cl, cs);
        float felt[kNumKnobs], hard[kNumKnobs];
        for (int k = 0; k < kNumKnobs; ++k) felt[k] = hard[k] = grand[k];
        felt[0] = 0.0f; hard[0] = 1.0f;
        const float cf = centroid (playNote (kPiano, felt, 60, 0.7f, 1.0f, 0.5f), 0, 14400, sr);
        const float ch = centroid (playNote (kPiano, hard, 60, 0.7f, 1.0f, 0.5f), 0, 14400, sr);
        CHECK (ch > cf * 1.3f, "Piano: Hardness should brighten the tone (%.0f vs %.0f Hz)", ch, cf);

        // stretched partials: the 10th partial of C2 sits above 10 x f0 (stiff strings)
        const auto c2 = playNote (kPiano, grand, 36, 0.9f, 3.0f, 1.0f);
        const float f0 = noteToHz (36.0f);
        float best = 0, bestHz = 0;
        for (float r = 0.995f; r < 1.03f; r += 0.0002f)
        {
            const float p = powerAt (c2, 2400, 43200, 10.0f * f0 * r, sr);
            if (p > best) { best = p; bestHz = 10.0f * f0 * r; }
        }
        const float stretch = bestHz / (10.0f * f0);
        std::printf ("  C2 10th partial at %.4f x 10 f0 (stretched)\n", stretch);
        CHECK (stretch > 1.003f && stretch < 1.02f, "Piano: C2's 10th partial should be stretched sharp (%.4f)", stretch);

        // bass rings longer than treble: time to fall 40 dB below the attack
        auto ringTime = [&] (int note)
        {
            const auto x = playNote (kPiano, grand, note, 0.8f, 12.0f, 12.0f);
            const float start = rmsDb (x, 0, 2400);
            for (int pos = 0; pos + 2400 <= (int) x.size(); pos += 2400)
                if (rmsDb (x, pos, 2400) < start - 40.0f) return (float) pos / sr;
            return 12.0f;
        };
        const float tLow = ringTime (36), tMid = ringTime (60), tHigh = ringTime (84);
        std::printf ("  time to -40 dB: C2 %.1f s, C4 %.1f s, C6 %.1f s\n", tLow, tMid, tHigh);
        CHECK (tLow > tMid && tMid > tHigh * 1.3f, "Piano: low notes should ring longer than high ones");

        // two-stage decay: the prompt sound falls fast, the aftersound slowly
        const auto c4 = playNote (kPiano, grand, 60, 0.8f, 6.0f, 6.0f);
        const float early = (rmsDb (c4, 2400, 4800) - rmsDb (c4, 24000, 4800)) / 0.45f;
        const float late = (rmsDb (c4, 96000, 9600) - rmsDb (c4, 192000, 9600)) / 2.0f;
        std::printf ("  C4 decay: %.0f dB/s at first, %.0f dB/s later\n", early, late);
        CHECK (early > late * 1.8f && late > 0.5f, "Piano: no two-stage decay (%.1f vs %.1f dB/s)", early, late);

        // dampers: a released note stops; the top keys have none and ring on
        Engine d;
        d.model = kPiano; d.space = 0.0f; d.release = 0.2f;
        d.prepare (sr);
        d.noteOn (60, 0.8f); d.noteOn (98, 0.8f);
        run (d, 24000);
        d.noteOff (60); d.noteOff (98);
        run (d, 24000);
        CHECK (d.activeVoices() == 1, "Piano: after 0.5 s, only the undamped top key should still ring (%d voices)", d.activeVoices());
        d.allNotesOff();
        run (d, 24000);
        CHECK (d.activeVoices() == 0, "Piano: all notes off should stop undamped keys too");
    }

    // Choir: vowels come from formants, singers spread around the pitch
    {
        std::printf ("Choir model\n");
        const float sr = 48000.0f;
        float kn[kNumKnobs];
        for (int k = 0; k < kNumKnobs; ++k) kn[k] = kModels[kChoir].defaults[k];
        auto vowel = [&] (float pos, int note)
        {
            kn[0] = pos;
            return playNote (kChoir, kn, note, 0.8f, 2.0f, 2.0f);
        };
        const auto ooh = vowel (0.0f, 48), aah = vowel (0.5f, 48), ee = vowel (1.0f, 48);
        auto share = [&] (const std::vector<float>& x, float lo, float hi)
        {
            return bandPower (x, 24000, 48000, lo, hi, sr) / bandPower (x, 24000, 48000, 50.0f, 5000.0f, sr);
        };
        // F1 of Aah ~600-700 Hz, F2 of Ee ~1800 Hz, Ooh's energy low
        const float aF1 = share (aah, 500, 900), eF1 = share (ee, 500, 900);
        // Ee: a peak at F2 over a valley where Aah has its F2
        const float aF2 = share (aah, 1600, 2300) / share (aah, 800, 1300), eF2 = share (ee, 1600, 2300) / share (ee, 800, 1300);
        const float oLow = share (ooh, 50, 450), aLow = share (aah, 50, 450);
        auto dB = [] (float x) { return 10.0f * std::log10 (x + 1e-12f); };
        std::printf ("  C3 share of energy at 500-900 Hz: Aah %.0f dB, Ee %.0f dB; 1.6-2.3 kHz over 0.8-1.3 kHz: Aah %.0f dB, Ee %.0f dB; <450 Hz: Ooh %.1f dB, Aah %.1f dB\n",
                     dB (aF1), dB (eF1), dB (aF2), dB (eF2), dB (oLow), dB (aLow));
        CHECK (aF1 > eF1 * 2.0f, "Choir: Aah should have its first formant near 600-700 Hz");
        CHECK (eF2 > aF2 * 10.0f, "Choir: Ee should have its second formant near 2 kHz");
        CHECK (oLow > aLow * 1.3f, "Choir: Ooh should be darker than Aah");
        // every vowel at about the same loudness
        float lo = 1e9f, hi = -1e9f;
        for (float pos : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
            for (int note : { 48, 64, 76 })
            {
                const float l = rmsDb (vowel (pos, note), 24000, 48000);
                lo = std::min (lo, l); hi = std::max (hi, l);
            }
        std::printf ("  vowels and registers within %.1f dB\n", hi - lo);
        CHECK (hi - lo < 8.0f, "Choir: vowels differ too much in loudness (%.1f dB)", hi - lo);

        // ensemble: the singers spread around the pitch, more with the Ensemble knob
        auto spread = [&] (float ens)
        {
            float k2[kNumKnobs];
            for (int k = 0; k < kNumKnobs; ++k) k2[k] = kModels[kChoir].defaults[k];
            k2[2] = ens; k2[3] = 0.0f;   // no vibrato
            ChoirVoice v;
            NoteStart s; s.note = 60; s.velocity = 0.8f; s.sr = sr; s.seed = 77; s.knobs = k2;
            v.start (s);
            BlockCtx c; c.sr = sr; c.knobs = k2;
            float L[64], R[64], sum = 0;
            int blocks = 0;
            for (int b = 0; b < 1500; ++b)
            {
                v.render (L, R, 64, c);
                if (b < 750) continue;   // after the scoops
                float mn = 1e9f, mx = -1e9f;
                for (const auto& g : v.sing) { const float ct = 1200.0f * std::log2 (g.inc * sr / noteToHz (60.0f)); mn = std::min (mn, ct); mx = std::max (mx, ct); }
                sum += mx - mn; ++blocks;
            }
            return sum / (float) blocks;
        };
        const float tight = spread (0.0f), wide = spread (1.0f);
        std::printf ("  singers spread over %.1f cents (Ensemble 0) .. %.1f cents (Ensemble 1)\n", tight, wide);
        CHECK (tight > 1.0f && wide > tight * 2.5f && wide > 15.0f, "Choir: singers should spread with Ensemble (%.1f, %.1f)", tight, wide);
    }

    // Bass with Glide: one note at a time, sliding to a new key and back to the key still held
    {
        std::printf ("Bass glide\n");
        Engine g;
        g.model = kBass; g.space = 0.0f; g.release = 0.1f;
        g.knobs[kBass][5] = 0.3f;
        g.prepare (sr);
        // pitch from zero crossings of the dry output (a low tone, Tone down so the fundamental dominates)
        g.knobs[kBass][0] = 0.0f; g.knobs[kBass][1] = 0.0f; g.knobs[kBass][3] = 0.0f;
        auto pitch = [&] (int samples)
        {
            std::vector<float> L ((size_t) samples), R ((size_t) samples);
            for (int pos = 0; pos < samples; pos += 256) g.render (L.data() + pos, R.data() + pos, std::min (256, samples - pos));
            int crossings = 0;
            for (int i = 1; i < samples; ++i) crossings += (L[(size_t) i - 1] < 0.0f && L[(size_t) i] >= 0.0f) ? 1 : 0;
            return (float) crossings * sr / (float) samples;
        };
        g.noteOn (45, 0.8f);                 // A2, 110 Hz
        pitch ((int) (sr * 0.3f));
        const float a = pitch ((int) (sr * 0.5f));
        g.noteOn (52, 0.8f);                 // E3, 164.8 Hz, legato
        CHECK (g.activeVoices() == 1, "Bass glide: %d voices for two keys (should be one)", g.activeVoices());
        pitch ((int) (sr * 0.5f));
        const float e = pitch ((int) (sr * 0.5f));
        g.noteOff (52);                      // back to the A still held
        pitch ((int) (sr * 0.5f));
        const float back = pitch ((int) (sr * 0.5f));
        std::printf ("  A2 %.1f Hz, slid to %.1f Hz, back to %.1f Hz\n", a, e, back);
        CHECK (std::fabs (a - 110.0f) < 4.0f && std::fabs (e - 164.8f) < 5.0f && std::fabs (back - 110.0f) < 4.0f,
               "Bass glide: pitches wrong (%.1f, %.1f, %.1f)", a, e, back);
        g.noteOff (45);
        pitch ((int) (sr * 2.0f));
        CHECK (g.activeVoices() == 0, "Bass glide: note still sounding after both keys came up");
    }

    // Your Samples: note names in file names, velocity layers, pitch, loop on / off
    {
        std::printf ("Your Samples\n");
        struct Case { const char* file; int note; };
        const Case cases[] { { "Aah_C4.wav", 60 }, { "choir F#3 soft.wav", 54 }, { "Bb2.flac", 46 }, { "oo-c-1.wav", 0 },
                             { "Cab_take1.wav", -1 }, { "aah_60.wav", 60 }, { "Choir_A3_v2.wav", 57 }, { "noname.wav", -1 } };
        for (const auto& t : cases)
        {
            const int got = SampleSet::noteFromName (t.file);
            CHECK (got == t.note, "Your Samples: \"%s\" read as note %d (should be %d)", t.file, got, t.note);
        }
        const auto& set = *gTestSamples;
        CHECK (set.zones.size() == 2 && set.find (57, 0.1f) == &set.zones[0] && set.find (57, 0.95f) == &set.zones[1],
               "Your Samples: soft keys should play the quiet layer, hard keys the loud one");
        Engine s;
        s.model = kSampler; s.samples = gTestSamples.get(); s.space = 0.0f; s.release = 0.1f;
        s.knobs[kSampler][1] = 0.6f;   // loop
        s.prepare (sr);
        s.noteOn (69, 0.9f);             // A4: the A3 sample an octave up
        auto run2 = [&] (int samples, float* hz)
        {
            std::vector<float> L ((size_t) samples), R ((size_t) samples);
            for (int pos = 0; pos < samples; pos += 256) s.render (L.data() + pos, R.data() + pos, std::min (256, samples - pos));
            int cross = 0; double sum = 0;
            for (int i = 1; i < samples; ++i) { cross += (L[(size_t) i - 1] < 0.0f && L[(size_t) i] >= 0.0f) ? 1 : 0; sum += L[(size_t) i] * L[(size_t) i]; }
            if (hz) *hz = (float) cross * sr / (float) samples;
            return std::sqrt (sum / samples);
        };
        float hz = 0;
        run2 ((int) (sr * 0.3f), nullptr);
        run2 ((int) (sr * 0.5f), &hz);
        CHECK (std::fabs (hz - 440.0f) < 8.0f, "Your Samples: A4 from an A3 sample plays %.1f Hz", hz);
        run2 ((int) (sr * 4.0f), nullptr);
        const double held = run2 ((int) (sr * 0.5f), nullptr);
        CHECK (held > 0.01, "Your Samples: a held note with Loop on stopped (2 s sample, 5 s in)");
        s.noteOff (69);
        run2 ((int) (sr * 2.0f), nullptr);
        CHECK (s.activeVoices() == 0, "Your Samples: note still sounding after release");
        s.knobs[kSampler][1] = 0.0f;   // play once
        s.noteOn (69, 0.9f);
        run2 ((int) (sr * 3.0f), nullptr);
        CHECK (s.activeVoices() == 0, "Your Samples: with Loop at 0 the note should end with the sample");
        std::printf ("  pitch %.1f Hz, looped level %.3f\n", hz, held);
    }

    std::printf (failures ? "%d FAILURES\n" : "all good\n", failures);
    return failures ? 1 : 0;
}
