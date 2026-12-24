#include <cstring>
#include <set>
// PercForge engine tests: multi-hit detection, channel strip, glue, velocity-aware sample picking.
// Plain g++, no JUCE:  PercForge/tests/run.sh
#include "DrumEngine.h"
#include "Konnakol.h"
#include "Sounds.h"
#include "FootTech.h"
#include "Trigger.h"
#include "MultiHit.h"
#include "Grooves.h"
#include "Humanizer.h"
#include "BeatGen.h"
#include "Params.h"
#include <chrono>
#include <cstdio>
#include <string_view>

using namespace perc;

static int failures = 0;
static void check (bool ok, const char* what, double value = 0.0)
{
    std::printf ("%s  %-58s %10.3f\n", ok ? "ok  " : "FAIL", what, value);
    if (! ok) ++failures;
}

struct Rng
{
    uint32_t s;
    float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (s & 0xffffff) / 16777216.0f; }
};

// A synthetic multi-hit take of one drum: known hit times and strengths
struct Take { std::vector<float> x; std::vector<int> onsets; std::vector<float> strength; };

static Take makeTake (const char* kind, int hits, float spacing, double sr, uint32_t seed)
{
    Rng r { seed };
    Take t;
    double time = 0.3;
    for (int i = 0; i < hits; ++i)
    {
        t.onsets.push_back ((int) (time * sr));
        t.strength.push_back (0.05f + 0.95f * r.next());
        time += spacing * (1.0 + 0.3 * r.next());
    }
    t.x.assign ((size_t) ((time + 1.5) * sr), 0.0f);
    for (auto& v : t.x) v = (r.next() - 0.5f) * 2e-4f;   // room noise
    const std::string_view k (kind);
    for (size_t h = 0; h < t.onsets.size(); ++h)
    {
        const float v = t.strength[h], amp = 0.03f + 0.95f * std::pow (v, 1.7f);
        float y = 0.0f, ph = 0.0f;
        const int len = (int) (sr * (k == "tom" ? 3.0 : 0.8));
        for (int i = 0; i < len && t.onsets[h] + i < (int) t.x.size(); ++i)
        {
            const float tt = (float) i / (float) sr, n = r.next() * 2.0f - 1.0f;
            float s = 0.0f;
            if (k == "snare")
            {
                y += (0.12f + 0.75f * v) * (n - y);
                s = 0.9f * y * std::exp (-tt / (0.07f + 0.07f * v)) + 0.55f * std::sin (kTwoPi * 180.0f * tt) * std::exp (-tt / 0.05f);
            }
            else if (k == "kick")
            {
                ph += kTwoPi * (48.0f + 130.0f * std::exp (-tt / 0.035f)) / (float) sr;
                s = std::sin (ph) * std::exp (-tt / (0.18f + 0.18f * v)) + n * (0.15f + 0.6f * v) * std::exp (-tt / 0.004f);
            }
            else   // tom: rings long, next hit can land on the tail
            {
                ph += kTwoPi * 140.0f * (1.0f + 0.35f * v * std::exp (-tt / 0.04f)) / (float) sr;
                y += 0.5f * (n - y);
                s = std::sin (ph) * std::exp (-tt / (0.22f + 0.3f * v)) + 0.25f * y * std::exp (-tt / 0.02f);
            }
            const float fadeOut = std::min (1.0f, (float) (len - i) / (float) (len / 4));   // no abrupt ends
            t.x[(size_t) (t.onsets[h] + i)] += amp * std::min (1.0f, (float) i / (float) (sr * 0.0008)) * fadeOut * s;
        }
    }
    return t;
}

static void testDetection (const char* kind, int hits, float spacing)
{
    const double sr = 48000.0;
    const auto take = makeTake (kind, hits, spacing, sr, 77u + (uint32_t) hits);
    const auto found = multihit::detect (take.x.data(), (int) take.x.size(), sr);

    // match each real hit to a found hit within 6 ms
    int matched = 0;
    std::vector<std::pair<float, int>> pairs;   // (true strength, found velocity)
    for (size_t h = 0; h < take.onsets.size(); ++h)
        for (const auto& f : found)
            if (std::abs (f.start - take.onsets[h]) < (int) (0.006 * sr))
            {
                ++matched;
                pairs.push_back ({ take.strength[h], f.velocity });
                break;
            }
    const float recall = (float) matched / (float) hits;
    const int extra = (int) found.size() - matched;

    // velocity must follow strength: count rank inversions between pairs
    int ordered = 0, total = 0;
    for (size_t a = 0; a < pairs.size(); ++a)
        for (size_t b = a + 1; b < pairs.size(); ++b)
            if (std::abs (pairs[a].first - pairs[b].first) > 0.1f)
            {
                ++total;
                if ((pairs[a].first > pairs[b].first) == (pairs[a].second > pairs[b].second)) ++ordered;
            }
    char what[96];
    std::snprintf (what, sizeof what, "%s: hits found (of %d)", kind, hits);
    check (recall >= 0.9f, what, recall * 100.0);
    std::snprintf (what, sizeof what, "%s: extra false hits", kind);
    check (extra <= std::max (1, hits / 20), what, extra);
    std::snprintf (what, sizeof what, "%s: velocity follows strike strength (%% pairs)", kind);
    check (total > 0 && (float) ordered / (float) total > 0.93f, what, total ? 100.0 * ordered / total : 0.0);

    bool sane = true;
    for (size_t i = 0; i < found.size(); ++i)
    {
        sane = sane && found[i].end > found[i].start && found[i].velocity >= 1 && found[i].velocity <= 127;
        if (i + 1 < found.size()) sane = sane && found[i].end <= found[i + 1].start;
    }
    std::snprintf (what, sizeof what, "%s: slices ordered, no overlap, velocity 1..127", kind);
    check (sane, what);
}

static float sineGainDb (Biquad& bq, double sr, float hz)
{
    bq.reset();
    float peak = 0.0f;
    const int n = (int) sr;
    for (int i = 0; i < n; ++i)
    {
        const float y = bq.process (0, std::sin (kTwoPi * hz * (float) i / (float) sr));
        if (i > n / 2) peak = std::max (peak, std::abs (y));
    }
    return 20.0f * std::log10 (peak);
}

static void testStrip()
{
    const double sr = 48000.0;
    Biquad lo, hi, mid;
    lo.set (Biquad::LowShelf, sr, 100.0f, 6.0f, 0.7f);
    hi.set (Biquad::HighShelf, sr, 8000.0f, -6.0f, 0.7f);
    mid.set (Biquad::Peak, sr, 1000.0f, 9.0f, 1.0f);
    check (std::abs (sineGainDb (lo, sr, 25.0f) - 6.0f) < 0.5f, "low shelf +6 dB at 25 Hz", sineGainDb (lo, sr, 25.0f));
    check (std::abs (sineGainDb (lo, sr, 4000.0f)) < 0.3f, "low shelf leaves 4 kHz alone", sineGainDb (lo, sr, 4000.0f));
    check (std::abs (sineGainDb (hi, sr, 18000.0f) + 6.0f) < 0.8f, "high shelf -6 dB at 18 kHz", sineGainDb (hi, sr, 18000.0f));
    check (std::abs (sineGainDb (hi, sr, 200.0f)) < 0.3f, "high shelf leaves 200 Hz alone", sineGainDb (hi, sr, 200.0f));
    check (std::abs (sineGainDb (mid, sr, 1000.0f) - 9.0f) < 0.3f, "mid bell +9 dB at 1 kHz", sineGainDb (mid, sr, 1000.0f));

    // compressor: 0 dBFS sine, threshold -20, ratio 4 -> about -15 dB once settled
    Compressor c;
    c.prepare (sr);
    c.set (-20.0f, 4.0f, 5.0f, 100.0f, 0.0f);
    std::vector<float> L ((size_t) sr), R;
    for (size_t i = 0; i < L.size(); ++i) L[i] = std::sin (kTwoPi * 220.0f * (float) i / (float) sr);
    R = L;
    c.process (L.data(), R.data(), (int) L.size());
    float pk = 0.0f;
    for (size_t i = L.size() / 2; i < L.size(); ++i) pk = std::max (pk, std::abs (L[i]));
    check (std::abs (20.0f * std::log10 (pk) + 15.0f) < 1.0f, "compressor 4:1 at -20 dB: 0 dB in -> about -15 dB", 20.0f * std::log10 (pk));

    // strip with default settings changes nothing (old sessions sound the same)
    PadStrip st;
    st.prepare (sr);
    PadParams def;
    st.update (def);
    std::vector<float> a (4096), b;
    Rng r { 9 };
    for (auto& v : a) v = r.next() * 2.0f - 1.0f;
    b = a;
    std::vector<float> a2 = a;
    st.process (a.data(), a2.data(), (int) a.size());
    check (a == b, "default channel strip is bit-exact bypass");
}

static void testEngine()
{
    const double sr = 48000.0;

    // velocity-aware picking: hits recorded at 10, 20 ... 120 in one bucket
    auto ePtr = std::make_unique<Engine>();   // big (32 pads x 4 voices): keep it off the stack
    auto& e = *ePtr;
    e.prepare (sr);
    SampleSet set;
    std::vector<std::shared_ptr<const Sample>> keep;
    for (int v = 10; v <= 120; v += 10)
    {
        auto s = std::make_shared<Sample>();
        s->data.assign (1000, 0.5f);
        s->recVel = (float) v;
        s->spanDb = 30.0f;
        set.buckets[1].push_back (s);   // all in Soft, so every velocity falls back to the same bucket
    }
    e.sampleSets[0].store (&set);
    bool near = true, noRepeat = true;
    float worstGainErr = 0.0f;
    for (int i = 0; i < 400; ++i)
    {
        const int want = 10 + (i * 37) % 111;
        float g = 1.0f, g2 = 1.0f;
        const Sample* s = e.pickSample (0, (float) want / 127.0f, g);
        const Sample* s2 = e.pickSample (0, (float) want / 127.0f, g2);   // same velocity twice in a row
        near = near && s != nullptr && std::abs (s->recVel - (float) want) <= 20.0f;
        noRepeat = noRepeat && s2 != s;
        // the gain nudge goes the right way and stays within 6 dB
        const float expect = std::clamp (((float) want - s->recVel) / 127.0f * 30.0f, -6.0f, 6.0f);
        worstGainErr = std::max (worstGainErr, std::abs (20.0f * std::log10 (g) - expect));
    }
    check (near, "picks hits recorded within 20 velocity of the request");
    check (noRepeat, "same velocity twice never repeats the same hit");
    check (worstGainErr < 0.01f, "gain fine-tune matches the velocity gap", worstGainErr);
    e.sampleSets[0].store (nullptr);

    // full engine: every pad busy; once plain, once with strip + glue on every pad
    auto run = [sr] (bool strips, float& peakOut, bool& finiteOut, float& glueGr)
    {
        auto fPtr = std::make_unique<Engine>();
        auto& f = *fPtr;
        f.prepare (sr);
        for (int p = 0; p < kNumPads; ++p)
        {
            auto& pp = f.pads[(size_t) p];
            pp.note = 36 + p;
            pp.noiseLevel = 0.8f;
            pp.bodyLevel = p % 2 ? 1.0f : 0.0f;
            pp.space = 0.4f;
            if (strips)
            {
                pp.eqLow = 4.0f; pp.eqMid = -3.0f; pp.eqHigh = 3.0f;
                pp.compThresh = -24.0f; pp.compRatio = 6.0f; pp.compMakeup = 6.0f;
            }
        }
        f.glue = strips ? 0.7f : 0.0f;
        std::vector<float> L (256), R (256);
        peakOut = 0.0f;
        finiteOut = true;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < (int) (sr * 4 / 256); ++b)
        {
            if (b % 8 == 0)
                for (int p = 0; p < kNumPads; p += 3)
                    f.noteOn (36 + (p + b) % kNumPads, 0.3f + 0.7f * (float) ((b * 7) % 10) / 10.0f);
            std::fill (L.begin(), L.end(), 0.0f);
            std::fill (R.begin(), R.end(), 0.0f);
            f.render (L.data(), R.data(), 256);
            for (int i = 0; i < 256; ++i)
            {
                finiteOut = finiteOut && std::isfinite (L[(size_t) i]) && std::isfinite (R[(size_t) i]);
                peakOut = std::max (peakOut, std::abs (L[(size_t) i]));
            }
        }
        glueGr = f.glueReduction.load();
        return std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    };
    float peak, gr, gr0, peak0;
    bool finite, finite0;
    const double plain = run (false, peak0, finite0, gr0);
    const double withStrips = run (true, peak, finite, gr);
    check (finite && finite0 && peak < 20.0f, "busy kit with strips + glue stays finite", peak);
    check (gr > 0.0f, "glue meter reports gain reduction", gr);
    check (withStrips / plain < 1.3, "CPU: strips + glue on all 16 pads vs plain (ratio)", withStrips / plain);

    // the strip parameters sit after the trigger controls (host parameter order)
    check (std::string_view (kSpecs[kFirstStripSpec].id) == "eqLow" && std::string_view (kSpecs[kFirstStripSpec - 1].id) == "choke",
           "strip params appended after the original ones");
}

static void testBussesAndStereo()
{
    const double sr = 48000.0;
    auto make = [&] (float)
    {
        auto e = std::make_unique<Engine>();
        e->prepare (sr);
        auto& pp = e->pads[10];   // a cymbal pad: sample only
        pp.note = 49; pp.synthLevel = 0.0f; pp.sampleLevel = 1.0f; pp.drive = 0.0f; pp.velSens = 0.0f; pp.bus = 4;
        pp.bodyLevel = 0.0f; pp.toneLevel = 0.0f; pp.noiseLevel = 0.0f; pp.click = 0.0f; pp.space = 0.0f;
        return e;
    };
    auto smp = std::make_shared<Sample>();
    smp->sampleRate = sr;
    for (int i = 0; i < (int) sr * 2; ++i) { const float t = (float) i / (float) sr; smp->data.push_back (0.3f * std::sin (kTwoPi * 440.0f * t) * std::exp (-t)); smp->side.push_back (0.1f * std::sin (kTwoPi * 660.0f * t) * std::exp (-t)); }
    SampleSet set; set.buckets[2].push_back (smp);

    auto run = [&] (Engine& e, std::vector<float>& L, std::vector<float>& R, int samples, std::vector<int> hitsAt)
    {
        L.assign ((size_t) samples, 0.0f); R.assign ((size_t) samples, 0.0f);
        for (int pos = 0; pos < samples; pos += 256)
        {
            for (int h : hitsAt) if (h >= pos && h < pos + 256) e.noteOn (49, 0.8f);
            e.render (L.data() + pos, R.data() + pos, std::min (256, samples - pos));
        }
    };
    auto rms = [] (const std::vector<float>& x, int a, int b) { double s = 0; for (int i = a; i < b; ++i) s += (double) x[(size_t) i] * x[(size_t) i]; return std::sqrt (s / (b - a)); };
    std::vector<float> L, R;

    auto e1 = make (1.0f); e1->sampleSets[10].store (&set);
    run (*e1, L, R, (int) sr, { 0 });
    double diff = 0; for (size_t i = 0; i < L.size(); ++i) diff = std::max (diff, (double) std::abs (L[i] - R[i]));
    check (diff > 0.05, "stereo sample keeps its width (max |L-R|)", diff);
    const double base = rms (L, 0, (int) sr / 2);

    auto e2 = make (1.0f); e2->sampleSets[10].store (&set); e2->buses[4].level = -6.0f;
    run (*e2, L, R, (int) sr, { 0 });
    const double quieter = 20 * std::log10 (rms (L, 0, (int) sr / 2) / base);
    check (std::abs (quieter + 6.0) < 0.3, "cymbal bus at -6 dB is 6 dB quieter", quieter);

    auto e3 = make (1.0f); e3->sampleSets[10].store (&set); e3->buses[4].room = 1.0f; e3->spaceLevel = 1.0f;
    std::vector<float> L3, R3; run (*e3, L3, R3, (int) sr * 2, { 0 });
    auto e6 = make (1.0f); e6->sampleSets[10].store (&set); e6->spaceLevel = 1.0f;
    run (*e6, L, R, (int) sr * 2, { 0 });
    std::vector<float> roomOnly (L.size()); for (size_t i = 0; i < L.size(); ++i) roomOnly[i] = L3[i] - L[i];
    check (rms (roomOnly, (int) (sr * 0.2), (int) (sr * 2.0)) > 0.005, "bus room send feeds the room (wet rms)", rms (roomOnly, (int) (sr * 0.2), (int) (sr * 2.0)));
    e6->sampleSets[10].store (nullptr);

    // width: 0 = mono, 2 = twice the recorded side; mono bass: the kick bus's low side goes, the rest stays
    auto sideRms = [&] (Engine& e)
    {
        run (e, L, R, (int) sr, { 0 });
        double s = 0; for (int i = 0; i < (int) sr; ++i) { const double d = 0.5 * (L[(size_t) i] - R[(size_t) i]); s += d * d; }
        return std::sqrt (s / sr);
    };
    auto w0 = make (1.0f); w0->strokeVariation = 0.0f; w0->cymbalSpots = 0.0f; w0->pads[10].width = 0.0f; w0->sampleSets[10].store (&set);
    auto w1 = make (1.0f); w1->strokeVariation = 0.0f; w1->cymbalSpots = 0.0f; w1->sampleSets[10].store (&set);
    auto w2 = make (1.0f); w2->strokeVariation = 0.0f; w2->cymbalSpots = 0.0f; w2->pads[10].width = 2.0f; w2->sampleSets[10].store (&set);
    const double s0 = sideRms (*w0), s1 = sideRms (*w1), s2 = sideRms (*w2);
    check (s0 < 1e-7 && std::abs (s2 / s1 - 2.0) < 0.05, "width: 0 = mono, 2 = twice as wide", s2 / s1);
    auto low = std::make_shared<Sample>();
    low->sampleRate = sr;
    for (int i = 0; i < (int) sr * 2; ++i) { const float t = (float) i / (float) sr; low->data.push_back (0.3f * std::sin (kTwoPi * 55.0f * t) * std::exp (-t)); low->side.push_back (0.2f * std::sin (kTwoPi * 50.0f * t) * std::exp (-t)); }
    SampleSet lowSet; lowSet.buckets[2].push_back (low);
    auto m0 = make (1.0f); m0->strokeVariation = 0.0f; m0->cymbalSpots = 0.0f; m0->pads[10].bus = 0; m0->sampleSets[10].store (&lowSet);
    auto m1 = make (1.0f); m1->strokeVariation = 0.0f; m1->cymbalSpots = 0.0f; m1->pads[10].bus = 0; m1->monoBassHz = 150.0f; m1->sampleSets[10].store (&lowSet);
    auto m2 = make (1.0f); m2->strokeVariation = 0.0f; m2->cymbalSpots = 0.0f; m2->monoBassHz = 150.0f; m2->sampleSets[10].store (&lowSet);   // the cymbal bus: untouched
    const double b0 = sideRms (*m0), b1 = sideRms (*m1), b2 = sideRms (*m2);
    check (b1 < b0 * 0.2 && std::abs (b2 - b0) < b0 * 1e-4, "mono bass: the kick's low end in the middle, cymbals untouched", 20.0 * std::log10 (b1 / b0));
    for (auto* e : { w0.get(), w1.get(), w2.get(), m0.get(), m1.get(), m2.get() }) e->sampleSets[10].store (nullptr);

    // a second hit 0.3 s later must not cut the first one (sampled pads ring on)
    auto e4 = make (1.0f); e4->sampleSets[10].store (&set);
    run (*e4, L, R, (int) sr, { 0, (int) (sr * 0.3) });
    auto e5 = make (1.0f); e5->sampleSets[10].store (&set);
    std::vector<float> L2, R2; run (*e5, L2, R2, (int) sr, { (int) (sr * 0.3) });
    double firstTail = 0; for (int i = (int) (sr * 0.32); i < (int) (sr * 0.5); ++i) firstTail += std::abs (L[(size_t) i] - L2[(size_t) i]);
    check (firstTail > 50.0, "second cymbal hit lets the first ring on", firstTail);
    for (auto* e : { e1.get(), e2.get(), e3.get(), e4.get(), e5.get() }) e->sampleSets[10].store (nullptr);
}

// Plugins on the busses (BusInsert): they run after the bus's EQ/compressor, a bus with a plugin keeps running when
// silent (tape hiss, tails), and the latency compensation delays keep every bus in time with the slowest plugin.
struct FakeDelayPlugin : BusInsert
{
    int d = 300; bool on = true; float hiss = 0.0f;
    std::vector<float> l = std::vector<float> (4096, 0.0f), r = std::vector<float> (4096, 0.0f);
    int pos = 0;
    bool inUse() const override { return on; }
    bool processInsert (float* L, float* R, int n) override
    {
        for (int i = 0; i < n; ++i)
        {
            l[(size_t) pos] = L[i]; r[(size_t) pos] = R[i];
            const int rd = (pos - d + 4096) % 4096;
            L[i] = l[(size_t) rd] + hiss; R[i] = r[(size_t) rd] + hiss;
            pos = (pos + 1) % 4096;
        }
        return true;
    }
};

static void testBusPlugins()
{
    const double sr = 48000.0;
    auto smp = std::make_shared<Sample>();
    smp->sampleRate = sr;
    for (int i = 0; i < (int) sr / 2; ++i) smp->data.push_back (0.3f * std::sin (kTwoPi * 440.0f * (float) i / (float) sr));
    SampleSet set; set.buckets[2].push_back (smp);
    auto make = [&]
    {
        auto e = std::make_unique<Engine>();
        e->prepare (sr);
        for (int p : { 10, 11 })
        {
            auto& pp = e->pads[(size_t) p];   // sample-only pads
            pp.note = p == 10 ? 49 : 57; pp.synthLevel = 0.0f; pp.sampleLevel = 1.0f; pp.drive = 0.0f; pp.velSens = 0.0f;
            pp.bodyLevel = 0.0f; pp.toneLevel = 0.0f; pp.noiseLevel = 0.0f; pp.click = 0.0f; pp.space = 0.0f;
            pp.bus = p == 10 ? 4 : 1;
            e->sampleSets[(size_t) p].store (&set);
        }
        return e;
    };
    // the first sample where a pad (alone) is heard
    auto onset = [&] (Engine& e, int note)
    {
        std::vector<float> L (8192, 0.0f), R (8192, 0.0f);
        e.noteOn (note, 0.8f);
        for (int pos = 0; pos < 8192; pos += 256) e.render (L.data() + pos, R.data() + pos, 256);
        for (int i = 0; i < 8192; ++i) if (std::abs (L[(size_t) i]) > 1e-4f) return i;
        return -1;
    };
    FakeDelayPlugin plug;

    auto e1 = make();
    e1->inserts[4] = &plug;
    const int late = onset (*e1, 49);
    check (std::abs (late - 300) <= 2, "a plugin on the cymbal bus runs (its 300-sample delay heard)", late);

    // compensation as the processor sets it: the other busses wait for the slowest plugin
    auto e2 = make();
    FakeDelayPlugin plug2;
    e2->inserts[4] = &plug2;
    for (int b = 0; b < kNumBuses; ++b) e2->busDelay[(size_t) b].store (b == 4 ? 0 : 300);
    e2->sendDelay.store (300);
    const int cym = onset (*e2, 49);
    auto e3 = make();
    FakeDelayPlugin plug3;
    e3->inserts[4] = &plug3;
    for (int b = 0; b < kNumBuses; ++b) e3->busDelay[(size_t) b].store (b == 4 ? 0 : 300);
    const int snare = onset (*e3, 57);
    check (std::abs (cym - snare) <= 2, "other busses wait for the plugin's latency (onset difference)", std::abs (cym - snare));

    // turned off: straight through
    auto e4 = make();
    FakeDelayPlugin off; off.on = false;
    e4->inserts[4] = &off;
    check (onset (*e4, 49) <= 2, "a plugin turned off passes the bus straight through");

    // a bus with a plugin keeps running without hits (a tape machine's hiss is heard)
    auto e5 = make();
    FakeDelayPlugin tape; tape.hiss = 0.001f;
    e5->inserts[4] = &tape;
    std::vector<float> L (2048, 0.0f), R (2048, 0.0f);
    e5->render (L.data(), R.data(), 2048);
    check (std::abs (L[1000]) > 0.0005f, "a bus plugin runs while the bus is silent", L[1000]);
    for (auto* e : { e1.get(), e2.get(), e3.get(), e4.get(), e5.get() })
        for (int p : { 10, 11 }) e->sampleSets[(size_t) p].store (nullptr);

    // separate outputs: the cymbal bus on its own output, the snare bus on the main one
    auto e6 = make();
    std::vector<float> mL (4096, 0.0f), mR (4096, 0.0f), oL (4096, 0.0f), oR (4096, 0.0f);
    Engine::Outs outs;
    outs.L[4] = oL.data(); outs.R[4] = oR.data();
    e6->noteOn (49, 0.8f);
    for (int pos = 0; pos < 4096; pos += 256) e6->render (mL.data() + pos, mR.data() + pos, 256, &outs);
    double mainE = 0, ownE = 0;
    for (int i = 0; i < 4096; ++i) { mainE += mL[(size_t) i] * mL[(size_t) i]; ownE += oL[(size_t) i] * oL[(size_t) i]; }
    check (mainE < 1e-12 && ownE > 1.0, "a bus on its own output: heard there, not on the main one", ownE);
    std::fill (oL.begin(), oL.end(), 0.0f); std::fill (mL.begin(), mL.end(), 0.0f);
    e6->noteOn (57, 0.8f);
    for (int pos = 0; pos < 4096; pos += 256) e6->render (mL.data() + pos, mR.data() + pos, 256, &outs);
    double mainS = 0; for (float v : mL) mainS += v * v;
    check (mainS > 1.0, "the other busses stay on the main output", mainS);
    for (int p : { 10, 11 }) e6->sampleSets[(size_t) p].store (nullptr);
}

// Drum replacement: hits found in a recorded track (noise bursts that ring), on time, with velocity in order, a ghost
// note under the threshold ignored, the ring never firing twice, and close hits at the same level all found
static void testTrigger()
{
    const double sr = 48000.0;
    struct H { double t; float amp; };
    const std::vector<H> hits { { 0.10, 0.8f }, { 0.35, 0.4f }, { 0.60, 0.1f }, { 0.85, 0.02f /* ghost under -24 dB */ },
                                { 1.10, 0.6f }, { 1.19, 0.6f }, { 1.28, 0.6f }, { 1.37, 0.6f } };   // 90 ms apart, same level
    const int n = (int) (sr * 1.7);
    std::vector<float> x ((size_t) n, 0.0f);
    Rng r { 777 };
    for (const auto& h : hits)
    {
        const int s0 = (int) (h.t * sr);
        for (int i = 0; i < (int) (0.25 * sr) && s0 + i < n; ++i)
        {
            const float t = (float) i / (float) sr;
            const float body = std::sin (kTwoPi * 190.0f * t) * 0.7f + (r.next() * 2.0f - 1.0f) * 0.3f;
            x[(size_t) (s0 + i)] += h.amp * body * std::exp (-t / 0.035f) * std::min (1.0f, (float) i / 24.0f);
        }
    }
    TriggerLane lane;
    lane.prepare (sr);
    TriggerParams p;
    p.pad = 1;
    std::vector<std::pair<int, float>> found;
    TriggerLane::Hit out[16];
    for (int pos = 0; pos < n; pos += 256)
    {
        const int m = std::min (256, n - pos);
        const int c = lane.process (x.data() + pos, m, p, out, 16);
        for (int i = 0; i < c; ++i) found.push_back ({ pos + out[i].offset, out[i].velocity });
    }
    check (found.size() == 7, "trigger: 7 hits found (the ghost under the threshold is not)", (double) found.size());
    double worst = 0;
    const int expect[] { 0, 1, 2, 4, 5, 6, 7 };
    for (size_t i = 0; i < found.size() && i < 7; ++i)
        worst = std::max (worst, std::abs (found[i].first / sr - hits[(size_t) expect[i]].t) * 1000.0);
    check (worst < 3.0, "trigger: every hit within 3 ms (worst, ms)", worst);
    if (found.size() >= 3)
        check (found[0].second > found[1].second && found[1].second > found[2].second, "trigger: louder hits get higher velocity");
    p.dynamics = 0.0f;
    lane.reset();
    found.clear();
    for (int pos = 0; pos < n; pos += 256)
    {
        const int c = lane.process (x.data() + pos, std::min (256, n - pos), p, out, 16);
        for (int i = 0; i < c; ++i) found.push_back ({ pos + out[i].offset, out[i].velocity });
    }
    bool same = ! found.empty();
    for (auto& f : found) same = same && std::abs (f.second - 0.8f) < 1e-4f;
    check (same, "trigger: Dynamics at 0 = every hit at the same velocity");
}

// Drum shape: hold, low / high cut, punch / sustain, and the Drum page's preview
static void testShape()
{
    const double sr = 48000.0;
    // a long decaying noise hit as a stereo-less sample
    Sample smp;
    smp.sampleRate = sr;
    uint32_t r = 99;
    for (int i = 0; i < (int) (sr * 2.0); ++i)
    {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        smp.data.push_back ((float) (int32_t) r / 2147483648.0f * 0.5f * std::exp (-(float) i / (float) (sr * 0.4)));
    }
    PadParams base;
    base.synthLevel = 0.0f; base.sampleLevel = 1.0f; base.drive = 0.0f; base.velSens = 0.0f; base.bodyLevel = 0.0f;
    base.toneLevel = 0.0f; base.noiseLevel = 0.0f; base.click = 0.0f; base.attack = 0.0f; base.sampleLength = 10000.0f;
    HitPreview hp;
    auto levelAt = [&] (const PadParams& p, float ms)
    {
        hp.render (p, &smp, 1.0f, sr, 1500.0f);
        const size_t i = std::min (hp.out.size() - 1, (size_t) (ms / HitPreview::kStepMs));
        float pk = -120.0f;   // peak over 5 ms around the point
        for (size_t k = i; k < std::min (hp.out.size(), i + 20); ++k) pk = std::max (pk, hp.out[k]);
        return pk;
    };
    const float plain300 = levelAt (base, 300.0f);
    auto faded = base; faded.sampleLength = 100.0f;
    auto held = faded; held.sampleHold = 250.0f;
    check (levelAt (faded, 300.0f) < plain300 - 40.0f, "Decay 100 ms: gone by 300 ms", plain300 - levelAt (faded, 300.0f));
    check (std::abs (levelAt (held, 200.0f) - levelAt (base, 200.0f)) < 1.5f, "Hold 250 ms: full level at 200 ms",
           levelAt (held, 200.0f) - levelAt (base, 200.0f));
    check (levelAt (held, 450.0f) < levelAt (base, 450.0f) - 25.0f, "Hold 250 ms then Decay: fading by 450 ms",
           levelAt (base, 450.0f) - levelAt (held, 450.0f));

    auto punchy = base; punchy.punch = 1.0f;
    auto ringy = base;  ringy.sustain = 1.0f;
    auto tight = base;  tight.sustain = -1.0f;
    const float early0 = levelAt (base, 2.0f), late0 = levelAt (base, 600.0f);
    check (levelAt (punchy, 2.0f) > early0 + 3.0f, "Punch +1 raises the attack", levelAt (punchy, 2.0f) - early0);
    check (std::abs (levelAt (punchy, 600.0f) - late0) < 2.0f, "Punch leaves the tail", levelAt (punchy, 600.0f) - late0);
    check (levelAt (ringy, 600.0f) > late0 + 3.0f, "Sustain +1 raises the ring", levelAt (ringy, 600.0f) - late0);
    check (levelAt (tight, 600.0f) < late0 - 3.0f, "Sustain -1 shortens the ring", late0 - levelAt (tight, 600.0f));

    // cuts: 12 dB/oct, -3 dB at the corner
    Biquad hpF, lpF;
    hpF.set (Biquad::HighPass, sr, 200.0f, 0.0f, 0.7071f);
    lpF.set (Biquad::LowPass, sr, 4000.0f, 0.0f, 0.7071f);
    check (std::abs (sineGainDb (hpF, sr, 200.0f) + 3.0f) < 0.4f, "low cut -3 dB at its frequency", sineGainDb (hpF, sr, 200.0f));
    check (sineGainDb (hpF, sr, 50.0f) < -20.0f, "low cut: 2 octaves below -24 dB", sineGainDb (hpF, sr, 50.0f));
    check (std::abs (sineGainDb (lpF, sr, 4000.0f) + 3.0f) < 0.4f, "high cut -3 dB at its frequency", sineGainDb (lpF, sr, 4000.0f));
    check (std::abs (hpF.magnitudeDb (200.0, sr) + 3.0f) < 0.1f, "drawn EQ curve matches the filter", hpF.magnitudeDb (200.0, sr));

    // compressor preview: gain reduction shows, and out = shaped - reduction + makeup
    auto comp = base; comp.compThresh = -30.0f; comp.compRatio = 4.0f; comp.compMakeup = 3.0f;
    hp.render (comp, &smp, 1.0f, sr, 500.0f);
    float maxGr = 0.0f, worst = 0.0f;
    for (size_t i = 0; i < hp.gr.size(); ++i) maxGr = std::max (maxGr, hp.gr[i]);
    for (size_t i = 200; i < 1000 && i < hp.out.size(); ++i)
        worst = std::max (worst, std::abs (hp.out[i] - (hp.shaped[i] - hp.gr[i] + 3.0f)));
    check (maxGr > 10.0f, "preview shows the compressor's gain reduction", maxGr);
    check (worst < 1.5f, "preview: out = shaped - reduction + makeup", worst);

    // defaults change nothing: shape params at default = bit-exact as before
    PadStrip a, b;
    a.prepare (sr); b.prepare (sr);
    PadParams d;
    a.update (d); b.update (d);
    float L[256], R[256], L2[256], R2[256];
    for (int i = 0; i < 256; ++i) L[i] = L2[i] = R[i] = R2[i] = smp.data[(size_t) i];
    a.process (L, R, 256);
    check (std::memcmp (L, L2, sizeof (L)) == 0, "default shape controls are bit-exact bypass");
}

// Full packs: a hit with separate mic groups, mixed by the pad's and the kit's mic levels
static void testMics()
{
    const double sr = 48000.0;
    auto s = std::make_shared<Sample>();
    s->sampleRate = sr;
    s->multiMic = true;
    const int n = (int) (sr * 0.5);
    for (int m = 0; m < 3; ++m)
        for (int i = 0; i < n; ++i)   // close = 200 Hz, overheads = 2 kHz, room = 5 kHz, room also stereo
        {
            const float f = m == 0 ? 200.0f : m == 1 ? 2000.0f : 5000.0f;
            s->mics[(size_t) m].data.push_back (0.2f * std::sin (6.2831853f * f * (float) i / (float) sr));
            if (m == 2) s->mics[2].side.push_back (0.1f * std::sin (6.2831853f * f * (float) i / (float) sr));
        }
    auto set = std::make_shared<SampleSet>();
    set->buckets[2].push_back (s);
    auto run = [&] (float padRoom, float kitClose)
    {
        auto e = std::make_unique<Engine>();
        e->prepare (sr);
        auto& pp = e->pads[1];
        pp.note = 38; pp.synthLevel = 0.0f; pp.sampleLevel = 1.0f; pp.drive = 0.0f; pp.velSens = 0.0f; pp.bodyLevel = 0.0f;
        pp.toneLevel = 0.0f; pp.noiseLevel = 0.0f; pp.click = 0.0f; pp.space = 0.0f; pp.micRoom = padRoom;
        e->spaceLevel = 0.0f;
        e->micLevelDb[0] = kitClose;
        e->sampleSets[1].store (set.get());
        e->triggerPad (1, 0.9f);
        std::vector<float> L ((size_t) n / 2), R ((size_t) n / 2);
        e->render (L.data(), R.data(), n / 2);
        double side = 0, all = 0;
        for (int i = 1000; i < n / 2; ++i) { side += std::pow (L[(size_t) i] - R[(size_t) i], 2); all += std::pow (L[(size_t) i] + R[(size_t) i], 2); }
        return std::pair<double, double> { std::sqrt (side / (n / 2)), std::sqrt (all / (n / 2)) };
    };
    const auto base = run (0.0f, 0.0f), noRoom = run (-40.0f, 0.0f), noClose = run (0.0f, -200.0f);
    check (base.first > 0.05, "room mic's stereo side plays (|L-R| rms)", base.first);
    check (noRoom.first < 1e-4, "pad Room Mic off removes the room", noRoom.first);
    check (noClose.second < base.second * 0.95, "kit Close Mics off lowers the level", noClose.second / base.second);
}

// Grooves page player: every note once per loop, at the right sample, across block edges and the loop point
static void testGroovePlayer()
{
    GrooveSeq seq;
    for (int i = 0; i < 8; ++i) seq.events.push_back ({ i * 0.25, 36 + i, 0.8f });   // 8 notes, 2 s loop
    seq.length = 2.0;
    GroovePlayer pl;
    pl.setLoop (true);
    pl.play (&seq);
    const double sr = 48000.0;
    std::vector<long> times;
    std::vector<int> notes;
    GroovePlayer::Hit hits[64];
    long pos = 0;
    const int block = 1000;   // not a divisor of the loop: the loop point falls inside a block
    while (pos < (long) (sr * 4.0))
    {
        const int n = pl.collect (sr, block, hits, 64);
        for (int i = 0; i < n; ++i) { times.push_back (pos + hits[i].offset); notes.push_back (hits[i].note); }
        pos += block;
    }
    bool ok = times.size() == 16;
    for (size_t i = 0; ok && i < times.size(); ++i)
        ok = std::abs (times[i] - (long) std::lround ((double) i * 0.25 * sr)) <= 1 && notes[i] == 36 + (int) (i % 8);
    check (ok, "groove: 2 loops, every note once at its sample", (double) times.size());
    pl.setLoop (false);
    pl.play (&seq);
    int count = 0;
    for (int b = 0; b < 200; ++b) count += pl.collect (sr, block, hits, 64);
    check (count == 8 && pl.nowPlaying() == nullptr, "groove without loop plays once and stops", count);

    // a queued groove takes over exactly at the loop point
    GrooveSeq other;
    for (int i = 0; i < 4; ++i) other.events.push_back ({ i * 0.5, 60 + i, 0.8f });
    other.length = 2.0;
    pl.setLoop (true);
    pl.play (&seq);
    times.clear(); notes.clear();
    pos = 0;
    while (pos < (long) (sr * 4.0))
    {
        const int n = pl.collect (sr, block, hits, 64);
        for (int i = 0; i < n; ++i) { times.push_back (pos + hits[i].offset); notes.push_back (hits[i].note); }
        pos += block;
        if (pos == block * 10) pl.queue (&other);
    }
    ok = times.size() == 12 && pl.nowPlaying() == &other && pl.queued() == nullptr;
    for (size_t i = 8; ok && i < 12; ++i)
        ok = std::abs (times[i] - (long) std::lround ((2.0 + (double) (i - 8) * 0.5) * sr)) <= 1 && notes[i] == 60 + (int) (i - 8);
    check (ok, "groove: a queued groove starts exactly at the loop point", (double) times.size());

    // play from a cursor, and jump while playing
    pl.play (&seq, 1.0);
    int firstNote = -1, firstAt = -1;
    for (int b = 0; b < 4 && firstNote < 0; ++b)
    {
        const int n = pl.collect (sr, block, hits, 64);
        if (n > 0) { firstNote = hits[0].note; firstAt = b * block + hits[0].offset; }
    }
    bool cursorOk = firstNote == 40 && firstAt == 0;
    pl.seek (0.5);
    const int n2 = pl.collect (sr, block, hits, 64);
    cursorOk = cursorOk && n2 >= 1 && hits[0].note == 38 && hits[0].offset == 0;
    check (cursorOk, "groove: plays from the cursor, and jumps where asked", firstNote);
}

// Humanize: with zero variation every hit lands exactly one lookahead late; with variation hits spread around it, the
// kick stays tight, the snare drags, nothing is lost, every offset is inside its block, velocities stay in range
static void testHumanizer()
{
    const double sr = 48000.0;
    const int block = 512;
    auto run = [&] (const perc::HumanizeParams& p, std::vector<long>& delays, std::vector<int>& notes, std::vector<float>& vels, bool& inBlock)
    {
        perc::Humanizer h;
        h.prepare (sr);
        perc::Humanizer::Event out[256];
        long pos = 0;
        std::vector<long> sent;
        inBlock = true;
        for (int b = 0; b < 2000; ++b)
        {
            // a hit every 6000 samples, alternating kick / snare / hats
            for (int off = 0; off < block; ++off)
                if ((pos + off) % 6000 == 0)
                {
                    const int k = (int) ((pos + off) / 6000) % 3;
                    const perc::HumanRole role = k == 0 ? perc::HumanRole::kick : k == 1 ? perc::HumanRole::snare : perc::HumanRole::hats;
                    h.add ({ off, 0, 36 + k, 0.7f }, role, p);
                    sent.push_back (pos + off);
                }
            const int n = h.collect (block, out, 256);
            for (int i = 0; i < n; ++i)
            {
                inBlock = inBlock && out[i].offset >= 0 && out[i].offset < block;
                const long t = pos + out[i].offset;
                delays.push_back (t - sent[delays.size()]);   // the queue keeps the order: hits are far apart
                notes.push_back (out[i].note);
                vels.push_back (out[i].value);
            }
            pos += block;
        }
        return (int) sent.size();
    };
    const long look = (long) (25.0 * sr / 1000.0);
    {
        perc::HumanizeParams p;
        p.timingMs = 0; p.snareMs = 0; p.velPct = 0; p.driftPct = 0; p.repeatPct = 0;
        std::vector<long> d; std::vector<int> n; std::vector<float> v; bool inBlock = false;
        const int sent = run (p, d, n, v, inBlock);
        bool ok = (int) d.size() >= sent - 1 && inBlock;
        for (size_t i = 0; ok && i < d.size(); ++i) ok = std::abs (d[i] - look) <= 1 && std::abs (v[i] - 0.7f) < 1e-4f;
        check (ok, "humanize at zero: every hit exactly one lookahead late, velocity kept", (double) d.size());
    }
    {
        perc::HumanizeParams p;   // defaults: 6 ms timing, snare +3 ms, kick 0.6 tight, 8 % velocity
        std::vector<long> d; std::vector<int> n; std::vector<float> v; bool inBlock = false;
        const int sent = run (p, d, n, v, inBlock);
        double sum[3] {}, sq[3] {}; int cnt[3] {};
        float vmin = 1, vmax = 0;
        for (size_t i = 0; i < d.size(); ++i)
        {
            const int k = n[i] - 36;
            const double ms = (d[i] - look) * 1000.0 / sr;
            sum[k] += ms; sq[k] += ms * ms; cnt[k]++;
            vmin = std::min (vmin, v[i]); vmax = std::max (vmax, v[i]);
        }
        auto sd = [&] (int k) { const double m = sum[k] / cnt[k]; return std::sqrt (sq[k] / cnt[k] - m * m); };
        const double snareMean = sum[1] / cnt[1];
        check ((int) d.size() >= sent - 1 && inBlock, "humanize: no hit lost, all inside their block", (double) d.size());
        check (sd (2) > 2.5 && sd (2) < 5.0, "humanize: hats spread about 3.4 ms", sd (2));
        check (sd (0) < 0.5 * sd (2), "humanize: kick tighter than hats", sd (0));
        check (snareMean > 2.0 && snareMean < 4.0, "humanize: snare drags 3 ms", snareMean);
        check (vmin > 0.45f && vmax <= 1.0f && vmax - vmin > 0.1f, "humanize: velocities vary and stay in range", vmax - vmin);
    }
}

// Beat generator: every style makes hits inside the groove, the same seed gives the same groove, variation changes it,
// fills put toms / snare runs at the end of every Nth bar and a crash after them, blasts keep their density
static void testBeatGen()
{
    const auto& st = beatgen::styles();
    bool inside = true, sameSeed = true, varies = true, fills = true, crashes = true;
    for (int i = 0; i < (int) st.size(); ++i)
    {
        beatgen::Settings s;
        s.style = i; s.bars = 8; s.fillEvery = 4; s.variation = 0.6f; s.seed = 5;
        const auto a = beatgen::generate (s);
        const double L = beatgen::barQuarters (st[(size_t) i]);   // the bar in quarter notes (7/8 = 3.5)
        for (const auto& h : a)
            inside = inside && h.beat >= 0.0 && h.beat < 8.0 * L - 1e-9 && h.vel > 0.0f && h.vel <= 1.0f && h.note >= 21 && h.note <= 81;
        const auto b = beatgen::generate (s);
        sameSeed = sameSeed && a.size() == b.size() && std::equal (a.begin(), a.end(), b.begin(), [] (const auto& x, const auto& y)
                                                                    { return x.beat == y.beat && x.note == y.note && x.vel == y.vel; });
        bool differs = false;
        for (uint32_t seed = 6; seed < 12 && ! differs; ++seed)
        {
            s.seed = seed;
            const auto c = beatgen::generate (s);
            differs = c.size() != a.size();
            for (size_t k = 0; ! differs && k < c.size(); ++k) differs = c[k].beat != a[k].beat || c[k].note != a[k].note;
        }
        varies = varies && differs;
        // bars 4 and 8 (beats 14-16, 30-32) are fills: some toms or snares there; bar 5 starts with a crash
        auto countIn = [&] (double from, double to, std::initializer_list<int> notes)
        {
            int n = 0;
            for (const auto& h : a) if (h.beat >= from && h.beat < to && std::find (notes.begin(), notes.end(), h.note) != notes.end()) ++n;
            return n;
        };
        using namespace beatgen;
        fills = fills && countIn (4 * L - 2.0, 4 * L, { kSnare, kTomHi, kTomMid, kFloor, kCrash }) >= 2 && countIn (8 * L - 2.0, 8 * L, { kSnare, kTomHi, kTomMid, kFloor, kCrash }) >= 2;
        crashes = crashes && countIn (4 * L, 4 * L + 0.01, { kCrash, kCrash2, kChina }) == 1 && countIn (0.0, 0.01, { kCrash, kCrash2, kChina }) == 1;
        if (! (fills && crashes)) { std::printf ("   style %s\n", st[(size_t) i].name); fills = crashes = true; inside = false; }
    }
    // the same groove for several bars, a variation bar every 2nd bar, triplet fills over a straight beat
    {
        using namespace beatgen;
        auto barHits = [] (const std::vector<Hit>& g, int bar)
        {
            std::vector<std::pair<long, int>> v;
            for (const auto& x : g)
                if (x.beat >= bar * 4.0 + 0.02 && x.beat < bar * 4.0 + 4.0 - 0.02)   // (beat 1 may hold a crash; strokes are loose)
                    v.push_back ({ std::lround ((x.beat - bar * 4.0) * 24.0), x.note });   // (cymbal strokes are a little loose in time)
            std::sort (v.begin(), v.end());
            return v;
        };
        Settings d;
        d.style = 0; d.bars = 8; d.fillEvery = 4; d.variation = 0.9f; d.seed = 3; d.crashStart = false;
        d.diceEvery = 4;
        const auto g = generate (d);
        const bool same = barHits (g, 1) == barHits (g, 2) && barHits (g, 0) == barHits (g, 1) && barHits (g, 5) == barHits (g, 6);
        check (same, "beat generator: 'same groove for 4 bars' repeats bars 1-3 (and 6-7)");
        d.varyEvery = 2;
        const auto gv = generate (d);
        check (barHits (gv, 0) == barHits (gv, 2) && barHits (gv, 1) != barHits (gv, 0),
               "beat generator: a variation bar every 2nd bar, the others the same");
        int differ = 0;
        for (uint32_t seed = 1; seed <= 20; ++seed)
        {
            Settings e = d; e.diceEvery = 1; e.varyEvery = 0; e.seed = seed;
            const auto ge = generate (e);
            differ += barHits (ge, 1) != barHits (ge, 2) ? 1 : 0;
        }
        check (differ >= 10, "beat generator: a new dice every bar still changes bar to bar", differ);
        // triplet fills over the straight Rock beat: fill hits on thirds of a beat
        int tripletHits = 0, fillsSeen = 0;
        for (uint32_t seed = 1; seed <= 12; ++seed)
        {
            Settings t; t.style = 0; t.bars = 4; t.fillEvery = 4; t.fillLength = 1; t.fillFeel = 2; t.seed = seed; t.live = false;
            bool any = false;
            for (const auto& x : generate (t))
                if (x.beat >= 14.0 && x.beat < 16.0)
                {
                    const double f = (x.beat - std::floor (x.beat)) * 3.0;
                    if (std::abs (f - std::round (f)) < 1e-6 && std::abs (x.beat - std::round (x.beat)) > 1e-6) { ++tripletHits; any = true; }
                }
            fillsSeen += any ? 1 : 0;
        }
        check (fillsSeen == 12, "beat generator: 'Triplets' fills play triplets over a straight beat", fillsSeen);
        // songs keep the new settings; an older song text (9 fields) still reads
        Settings a; a.diceEvery = 2; a.varyEvery = 4; a.fillFeel = 2;
        const auto back = songFromText (songToText ({ a }));
        check (back.size() == 1 && back[0].diceEvery == 2 && back[0].varyEvery == 4 && back[0].fillFeel == 2, "beat generator: song text keeps dice / variation bar / fill feel");
        const auto old = songFromText ("0 4 4 1 0.300 0.000 0 1 5;");
        check (old.size() == 1 && old[0].diceEvery == 1 && old[0].varyEvery == 0, "beat generator: an older song text reads with each bar its own dice");
    }
    // song parts, on every style
    {
        using namespace beatgen;
        bool okInside = true, okSame = true;
        for (int i = 0; i < (int) st.size(); ++i)
            for (int part = 0; part < kNumParts; ++part)
            {
                Settings s; s.style = i; s.bars = 4; s.part = part; s.variation = 0.5f; s.seed = 9;
                const auto a = generate (s), b = generate (s);
                for (const auto& h : a) okInside = okInside && h.beat >= 0.0 && h.beat < lengthBeats (s) - 1e-9 && h.note >= 21 && h.note <= 81;
                okSame = okSame && a.size() == b.size() && ! a.empty();
            }
        check (okInside && okSame, "beat generator: every part of every style is in range and the same for the same seed");
        Settings p; p.style = 0; p.bars = 2; p.variation = 0.0f; p.crashStart = false; p.fillEvery = 0;
        p.part = kCountIn;
        int sticks = 0, other = 0;
        for (const auto& h : generate (p)) (h.note == kSide ? sticks : other)++;
        check (sticks == 8 && other == 0, "beat generator: count-in = sticks on every beat", sticks);
        p.part = kBridge;
        int snares = 0; bool onThree = true;
        for (const auto& h : generate (p)) if (h.note == kSnare) { ++snares; onThree = onThree && std::abs (std::fmod (h.beat, 4.0) - 2.0) < 1e-6; }
        check (snares == 2 && onThree, "beat generator: bridge = half-time, the snare on 3", snares);
        p.part = kOutro; p.bars = 4; p.fillEvery = 4;
        const auto o = generate (p);
        bool lastOnOne = true; int inLast = 0;
        for (const auto& h : o) if (h.beat >= 12.0) { ++inLast; lastOnOne = lastOnOne && std::abs (h.beat - 12.0) < 0.015; }   // (the hands land around the kick)
        check (inLast >= 3 && lastOnOne, "beat generator: outro ends on one last hit", inLast);
        p.part = kIntro; p.bars = 4;
        int earlySnares = 0, lateSnares = 0;
        for (const auto& h : generate (p)) if (h.note == kSnare) (h.beat < 8.0 ? earlySnares : lateSnares)++;
        check (earlySnares == 0 && lateSnares > 0, "beat generator: intro = the snare comes in halfway", lateSnares);
    }
    {
        using namespace beatgen;
        // drags: in a style with ghost notes, some backbeats get two soft grace notes just before them
        int ghostStyle = -1;
        for (int i = 0; i < (int) styles().size(); ++i) if (styles()[(size_t) i].ghosts && styles()[(size_t) i].steps == 16) { ghostStyle = i; break; }
        Settings d; d.style = ghostStyle; d.bars = 16; d.variation = 1.0f; d.seed = 4; d.live = false;
        const auto hits = generate (d);
        int drags = 0;
        for (size_t i = 0; i + 2 < hits.size(); ++i)
            if (hits[i].note == kSnare && hits[i].vel < 0.35f)
                for (size_t j = i + 1; j < hits.size() && hits[j].beat - hits[i].beat < 0.2; ++j)
                    if (hits[j].note == kSnare && hits[j].vel > 0.7f && hits[j].beat - hits[i].beat > 0.1 && hits[j].beat - hits[i].beat < 0.14) ++drags;
        check (ghostStyle >= 0 && drags > 0, "beat generator: drags (grace notes) before some backbeats", drags);
    }
    {
        // fills: some snare runs become press rolls (bounces a third of a stroke apart), some tom accents rimshots
        using namespace beatgen;
        int rims = 0, bounces = 0;
        for (uint32_t seed = 1; seed <= 40; ++seed)
        {
            Settings f; f.style = 0; f.bars = 8; f.fillEvery = 2; f.variation = 0.5f; f.seed = seed; f.live = false;
            const auto hits = generate (f);
            for (const auto& h : hits) if (h.note == kTomHiRim || h.note == kTomMidRim || h.note == kFloorRim) ++rims;
            for (size_t i = 1; i < hits.size(); ++i)
                if (hits[i].note == kSnare && hits[i - 1].note == kSnare && hits[i].beat - hits[i - 1].beat < 0.09
                    && hits[i].vel < hits[i - 1].vel * 0.8f) ++bounces;
        }
        check (rims > 0 && bounces > 0, "beat generator: press rolls and tom rimshots in fills", rims * 1000 + bounces);
    }
    {
        // konnakol: syllables counted in each beat / odd group; konnakol styles fill with tihais landing on the 1
        using namespace beatgen;
        const std::vector<int> four { 0, 4, 8, 12 };
        const bool words = std::string (konnakolAt (four, 16, 4)) == "Ta" && std::string (konnakolAt (four, 16, 5)) == "Ka"
                        && std::string (konnakolAt (four, 16, 7)) == "Mi";
        int konStyle = -1;
        for (int i = 0; i < (int) styles().size(); ++i) if (styles()[(size_t) i].konnakol && styles()[(size_t) i].num == 4) { konStyle = i; break; }
        int tihais = 0, unsaid = 0, total = 0;
        for (uint32_t seed = 1; seed <= 12; ++seed)
        {
            Settings k; k.style = konStyle; k.bars = 4; k.fillEvery = 1; k.fillLength = 2; k.variation = 0.3f; k.seed = seed; k.live = false;
            const auto hits = generate (k);
            for (const auto& h : hits) { ++total; if (h.say == nullptr) ++unsaid; }
            // a tihai in 16ths: 5 strokes, a rest, 5, a rest, 4 (the 5th is the band's 1): accents 6 sixteenths apart
            std::vector<double> starts;
            for (const auto& h : hits) if (h.say != nullptr && std::string (h.say) == "Thom") starts.push_back (h.beat);
            for (size_t i = 0; i + 1 < starts.size(); ++i)
                if (std::abs (starts[i + 1] - starts[i] - 1.5) < 0.02 && std::abs (std::fmod (starts[i + 1] + 1.5, 4.0)) < 0.02) ++tihais;
        }
        check (words && konStyle >= 0 && tihais > 0 && unsaid < total / 4, "beat generator: konnakol syllables, tihai fills", tihais);
    }
    // time signatures: bar lengths, beats where the groups start, songs that change meter
    {
        using namespace beatgen;
        auto find = [&st] (const char* name) { for (int i = 0; i < (int) st.size(); ++i) if (std::string (st[(size_t) i].name) == name) return i; return -1; };
        const int waltz = find ("Waltz (3/4)"), sevenEight = find ("7/8 (2 + 2 + 3)"), sixEight = find ("6/8 ballad"), five = find ("5/4 rock (3 + 2)");
        check (waltz >= 0 && sevenEight >= 0 && sixEight >= 0 && five >= 0, "time signatures: the odd-meter styles are there");
        check (barQuarters (st[(size_t) waltz]) == 3.0 && barQuarters (st[(size_t) sevenEight]) == 3.5 && barQuarters (st[(size_t) sixEight]) == 3.0
               && barQuarters (st[(size_t) five]) == 5.0, "time signatures: bar lengths 3/4, 7/8, 6/8, 5/4");
        const auto pulses = pulseSteps (st[(size_t) sevenEight]);
        check (pulses == std::vector<int> { 0, 4, 8 }, "time signatures: 7/8 counts 2 + 2 + 3");
        check (pulseSteps (st[(size_t) sixEight]) == std::vector<int> { 0, 6 }, "time signatures: 6/8 counts in two");
        Settings c; c.style = sevenEight; c.bars = 2; c.part = kCountIn; c.crashStart = false;
        std::vector<double> clicks;
        for (const auto& h : generate (c)) clicks.push_back (h.beat);
        check (clicks == std::vector<double> { 0.0, 1.0, 2.0, 3.5, 4.5, 5.5 }, "time signatures: a 7/8 count-in clicks on the groups", (double) clicks.size());
        bool everyStyleFits = true;
        for (int i = 0; i < (int) st.size(); ++i)
            for (const auto& ln : st[(size_t) i].lines)
            {
                const int len = (int) std::strlen (ln.steps);
                everyStyleFits = everyStyleFits && (st[(size_t) i].sayGroup > 0 || (len < st[(size_t) i].steps ? st[(size_t) i].steps % len == 0 : len % st[(size_t) i].steps == 0));   // running groups (5s over 4) cross the bars
                if (! everyStyleFits) { std::printf ("   style %s line %s\n", st[(size_t) i].name, ln.steps); break; }
            }
        check (everyStyleFits, "time signatures: every style's lines fit its bar");
        std::vector<Settings> song (3);
        song[0].style = 0; song[0].bars = 2;
        song[1].style = sevenEight; song[1].bars = 4;
        song[2].style = waltz; song[2].bars = 2;
        const auto starts = barStarts (song);
        const auto m = meters (song);
        check (std::abs (songBeats (song) - (8.0 + 14.0 + 6.0)) < 1e-9 && starts.size() == 9 && std::abs (starts[3] - 11.5) < 1e-9
               && m.size() == 3 && m[1].num == 7 && m[1].den == 8 && m[1].beat == 8.0 && m[2].beat == 22.0,
               "time signatures: a song changes meter where its sections do");
        bool songInside = true;
        for (const auto& h : generateSong (song)) songInside = songInside && h.beat < 28.0;
        check (songInside, "time signatures: the song's hits stay inside it");
    }
    // dynamics, build-ups, stops, band hits, pushes, pickup and one-hit fills, cymbal touches
    {
        using namespace beatgen;
        auto avgVel = [] (const std::vector<Hit>& g) { double v = 0; for (const auto& h : g) v += h.vel; return g.empty() ? 0.0 : v / (double) g.size(); };
        Settings b; b.style = 0; b.bars = 4; b.variation = 0.0f; b.fillEvery = 0; b.crashStart = false; b.seed = 4;
        Settings verse = b, chorus = b; verse.part = kVerse; chorus.part = kChorus;
        check (avgVel (generate (verse)) < avgVel (generate (chorus)) * 0.9, "dynamics: the verse is softer than the chorus");
        Settings flat = verse; flat.dynamics = false;
        check (avgVel (generate (flat)) > avgVel (generate (verse)), "dynamics: off = every part at full level");

        Settings st = b; st.stops = kStopAtEnd;
        bool stopOk = true; int chokes = 0;
        for (const auto& h : generate (st))
            if (h.beat >= 12.0)
            {
                chokes += h.note == kChoke || h.note == kChoke2;
                stopOk = stopOk && (h.beat < 12.0 + 0.6 || h.beat >= 15.5);   // 1 (+ the grab), then only the pickup
            }
        check (stopOk && chokes == 1, "stops: stop at the end = a hit, the crash grabbed, a pickup", chokes);

        Settings bh = b; bh.stops = kBandHits; bh.bars = 4;
        std::vector<double> at;
        for (const auto& h : generate (bh)) if (h.beat >= 12.0 && h.note == kKick) at.push_back (h.beat - 12.0);
        check (at == std::vector<double> { 0.0, 1.5, 3.0 }, "stops: band hits on 1, the and of 2, and 4", (double) at.size());

        Settings pu = b; pu.stops = kPushes; pu.bars = 8; pu.part = kChorus;
        bool pushOk = false, downbeatEmpty = true;
        for (const auto& h : generate (pu))
        {
            if (std::abs (h.beat - 15.5) < 0.015 && (h.note == kCrash || h.note == kCrash2)) pushOk = true;
            if (std::abs (h.beat - 16.0) < 1e-9 && (h.note == kKick || h.note == kCrash || h.note == kCrash2)) downbeatEmpty = false;
        }
        check (pushOk && downbeatEmpty, "stops: a push lands the crash on the and of 4, not on 1");

        std::vector<Settings> song { b, b };
        song[0].part = kVerse; song[1].part = kChorus;
        int swell = 0, buildSnares = 0;
        for (const auto& h : generateSong (song))
            if (h.beat >= 12.0 && h.beat < 16.0)
            {
                swell += h.note == kCrash && h.beat >= 14.0;
                buildSnares += h.note == kSnare;
            }
        check (swell >= 12 && buildSnares >= 8, "build-up: into the chorus, a snare build and a cymbal swell", swell);

        Settings one = b; one.fillEvery = 4; one.fillLength = 4;
        int lastBeat = 0;
        for (const auto& h : generate (one)) lastBeat += h.beat >= 15.0 && h.beat < 16.0;
        check (lastBeat >= 2 && lastBeat <= 3, "fills: a one-hit fill is one hit (snare + kick)", lastBeat);
        Settings pick = b; pick.fillEvery = 4; pick.fillLength = 3; pick.fillFeel = 1;
        int toms = 0, early = 0;
        for (const auto& h : generate (pick))
            if (h.note == kTomHi || h.note == kTomMid || h.note == kFloor) { ++toms; early += h.beat < 15.5 ? 1 : 0; }
        int snaresLate = 0;
        for (const auto& h : generate (pick)) snaresLate += h.note == kSnare && h.beat >= 15.5;
        check (early == 0 && toms + snaresLate >= 1, "fills: a pickup fill is just the last eighth", toms + snaresLate);

        int halfOpen = 0, bells = 0;
        for (uint32_t seed = 1; seed <= 20; ++seed)
        {
            Settings h = b; h.variation = 0.8f; h.seed = seed; h.cymbal = 1;   // closed hi-hat
            for (const auto& x : generate (h)) halfOpen += x.note == kHalfOpen;
            h.cymbal = 3;   // ride
            for (const auto& x : generate (h)) bells += x.note == kBell;
        }
        check (halfOpen > 0 && bells > 0, "cymbal touches: half-open hats and ride bell accents", halfOpen + bells);

        Settings t = b; t.stops = kPushes; t.dynamics = false; t.fillLength = 4;
        const auto back = songFromText (songToText ({ t }));
        check (back.size() == 1 && back[0].stops == kPushes && ! back[0].dynamics && back[0].fillLength == 4, "song text keeps stops, dynamics, one-hit fills");
        check (! songFromText ("0 4 4 1 0.300 0.000 0 1 5 4 4 0 2;")[0].dynamics, "an older song text plays without part dynamics");
    }
    // feel, kick follows the band, the newer styles
    {
        using namespace beatgen;
        auto find = [&st] (const char* name) { for (int i = 0; i < (int) st.size(); ++i) if (std::string (st[(size_t) i].name) == name) return i; return -1; };
        Settings b; b.style = find ("Boom bap"); b.bars = 2; b.variation = 0.0f; b.fillEvery = 0; b.crashStart = false;
        auto snareOffset = [] (const std::vector<Hit>& g)
        {
            for (const auto& h : g) if (h.note == kSnare && h.beat > 0.5) return h.beat - std::round (h.beat * 4.0) / 4.0;
            return -1.0;
        };
        check (snareOffset (generate (b)) > 0.02, "feel: boom bap's snare sits behind the beat");
        b.feel = 1;
        check (std::abs (snareOffset (generate (b))) < 1e-9, "feel: on the grid = exactly on the beat");
        b.style = 0; b.feel = 3;
        check (snareOffset (generate (b)) < -0.01, "feel: pushed = the snare a little early");

        followPattern() = makeFollow ({ 8.0, 8.02, 9.5, 10.5, 11.0 }, 4.0);   // a chord at 8 merges into one
        check (followPattern().beats == std::vector<double> { 0.0, 1.5, 2.5, 3.0 } && followPattern().length == 4.0, "follow: note starts -> a pattern from the bar");
        Settings f; f.style = 0; f.bars = 2; f.variation = 0.0f; f.fillEvery = 0; f.crashStart = false; f.follow = true;
        std::vector<double> kicks;
        for (const auto& h : generate (f)) if (h.note == kKick) kicks.push_back (h.beat);
        check (kicks == std::vector<double> { 0.0, 1.5, 2.5, 3.0, 4.0, 5.5, 6.5, 7.0 }, "follow: the kick plays the band's rhythm", (double) kicks.size());
        followPattern() = {};
        for (const char* n : { "Son clave (3-2) on the side stick", "Cascara (2-3) on the ride", "Songo", "Mozambique", "Purdie shuffle (half-time)", "Gospel chops (16th triplets)" })
            check (find (n) >= 0, n);
        Settings t; t.follow = true; t.feel = 2;
        const auto back = songFromText (songToText ({ t }));
        check (back.size() == 1 && back[0].follow && back[0].feel == 2, "song text keeps follow and feel");
    }
    // paradiddle fills: accents on each group's first note, taps softer; every kind stays inside the fill
    {
        using namespace beatgen;
        bool ok = true; int accents = 0, taps = 0;
        for (int kind : { 8, 9, 104, 105 })
        {
            forcedFill() = kind;
            for (uint32_t seed = 1; seed <= 12; ++seed)
            {
                Settings f; f.style = 0; f.bars = 2; f.fillEvery = 2; f.fillLength = 2; f.variation = 0.0f; f.crashStart = false;
                f.fillFeel = kind >= 100 ? 2 : 1; f.seed = seed;
                for (const auto& h : generate (f))
                    if (h.beat >= 4.0 && h.beat < 8.0 && h.note != kKick)
                    {
                        ok = ok && (h.note == kSnare || h.note == kTomHi || h.note == kTomMid || h.note == kFloor);
                        (h.vel > 0.66f ? accents : taps)++;
                    }
            }
        }
        forcedFill() = -1;
        check (ok && accents > 0 && taps > accents, "fills: paradiddles accent the groups, the rest are taps", accents);
        // doubles: now and then a quick second stroke on the same drum, on the same spot of each beat
        int fillsWithDoubles = 0;
        for (uint32_t seed = 1; seed <= 30; ++seed)
        {
            Settings f; f.style = 0; f.bars = 2; f.fillEvery = 2; f.fillLength = 1; f.variation = 0.0f; f.crashStart = false;
            f.fillFeel = 1; f.seed = seed; f.live = false;
            std::vector<double> spots;
            for (const auto& h : generate (f))
            {
                const double frac = h.beat * 8.0 - std::floor (h.beat * 8.0 + 1e-9);
                if (h.beat >= 6.0 && h.beat < 8.0 && std::abs (frac) < 1e-6 && std::fmod (h.beat * 8.0, 2.0) > 0.5) spots.push_back (std::fmod (h.beat, 1.0));
            }
            fillsWithDoubles += spots.empty() ? 0 : 1;
        }
        check (fillsWithDoubles >= 5 && fillsWithDoubles <= 25, "fills: some have doubles (32nds), not all", fillsWithDoubles);
    }
    // a drummer, not a machine: cymbal strokes vary, the crash after a fill is harder, the foot closes an open hat,
    // chorus hats are loose, a live drummer pushes the chorus
    {
        using namespace beatgen;
        Settings r; r.style = 0; r.bars = 4; r.variation = 0.0f; r.fillEvery = 2; r.crashStart = false; r.cymbal = 3; r.seed = 11;   // ride
        std::set<int> rideVels;
        float afterFill = 0.0f, plain = 0.0f;
        for (const auto& h : generate (r))
        {
            if (h.note == kRide) rideVels.insert ((int) std::lround (h.vel * 127.0f));
            if ((h.note == kCrash || h.note == kCrash2) && std::abs (h.beat - 8.0) < 0.015) afterFill = h.vel;
        }
        Settings c = r; c.crashStart = true; c.fillEvery = 0;
        for (const auto& h : generate (c)) if ((h.note == kCrash || h.note == kCrash2) && h.beat < 0.015) plain = h.vel;
        check (rideVels.size() >= 8, "drummer: no two ride strokes alike", (double) rideVels.size());
        check (afterFill > plain + 0.05f, "drummer: the crash after a fill comes harder", afterFill * 127.0);
        Settings o; o.style = 0; o.bars = 2; o.variation = 0.0f; o.fillEvery = 0; o.crashStart = false; o.seed = 2;
        // a pattern with an open hat on the "and" of 1 and nothing on 2: the foot closes it on 2
        editedStyle() = makeUserStyle ("open", 0, { { kKick, "x.......x......." }, { kSnare, "....x.......x..." }, { kCym, "x.......x.x.x.x." },
                                                    { kOpenHat, "..x............." } });
        Settings op = o; op.style = kEditStyle;
        bool closedOn2 = false;
        for (const auto& h : generate (op)) closedOn2 = closedOn2 || (h.note == kPedal && std::abs (h.beat - 1.0) < 0.02);
        editedStyle().reset();
        check (closedOn2, "drummer: the foot closes an open hat on the next beat");
        Settings ch = o; ch.part = kChorus; ch.variation = 0.0f; ch.live = false;
        int half = 0, open = 0;
        for (const auto& h : generate (ch)) { half += h.note == kHalfOpen; open += h.note == kOpenHat; }
        check (half > 0 && open > 0, "drummer: chorus hats open on the beats, half-open between", half);
        auto firstSnare = [] (const std::vector<Hit>& g) { for (const auto& h : g) if (h.note == kSnare || h.note == kRim) return h.beat; return -1.0; };
        Settings lv = ch; lv.live = true;
        check (firstSnare (generate (lv)) < firstSnare (generate (ch)) - 0.005, "drummer: live pushes the chorus a touch");
        check (! songFromText ("0 4 4 1 0.300 0.000 0 1 5 4 4 0 2 0 1 0 0;")[0].live && songFromText (songToText ({ lv }))[0].live,
               "song text keeps live; older songs play without it");
    }
    // a drummer's limbs: double kick alternates feet, fast strokes are lower, the hands land around the kick
    {
        using namespace beatgen;
        std::vector<Hit> h;
        for (int i = 0; i < 16; ++i) h.push_back ({ i * 0.25, kKick, 0.9f });     // 16th double kick
        for (int i = 0; i < 8; ++i) h.push_back ({ 8.0 + i * 0.125, kSnare, 0.9f });  // a 32nd snare run
        h.push_back ({ 12.0, kKick, 0.9f }); h.push_back ({ 12.0, kCrash, 0.9f });
        std::stable_sort (h.begin(), h.end(), [] (const Hit& a, const Hit& b) { return a.beat < b.beat; });
        playWithLimbs (h, 16.0, 3);
        float even = 0, odd = 0, run32 = 0; int nRun = 0; double crashAt = -1, kickAt = -1;
        int k = 0;
        for (const auto& x : h)
        {
            if (x.note == kKick && x.beat < 4.1) (k++ % 2 == 0 ? even : odd) += x.vel;
            if (x.note == kSnare && x.beat > 8.1) { run32 += x.vel; ++nRun; }
            if (x.note == kCrash) crashAt = x.beat;
            if (x.note == kKick && x.beat > 11.9) kickAt = x.beat;
        }
        check (odd < even * 0.95, "limbs: a double-kick run alternates a weaker foot", odd / even);
        check (run32 / nRun < 0.9f * 0.92f, "limbs: 32nd strokes can't be hit as hard", run32 / nRun);
        check (std::abs (crashAt - kickAt) > 1e-4 && std::abs (crashAt - kickAt) < 0.012, "limbs: crash and kick land a few ms apart", (crashAt - kickAt) * 1000.0);
    }
    // chorus backbeats are sometimes rimshots; the hi-hat foot loosens on some bars (live only)
    {
        using namespace beatgen;
        int rims = 0, rimsOff = 0, halfs = 0, halfsOff = 0;
        for (uint32_t seed = 1; seed <= 10; ++seed)
        {
            Settings c; c.style = 0; c.bars = 8; c.part = kChorus; c.seed = seed; c.fillEvery = 0; c.cymbal = 1;
            for (const auto& h : generate (c)) rims += h.note == kRim;
            c.live = false;
            for (const auto& h : generate (c)) rimsOff += h.note == kRim;
            Settings v; v.style = 0; v.bars = 8; v.seed = seed; v.fillEvery = 0; v.variation = 0.0f; v.cymbal = 1;
            for (const auto& h : generate (v)) halfs += h.note == kHalfOpen;
            v.live = false;
            for (const auto& h : generate (v)) halfsOff += h.note == kHalfOpen;
        }
        check (rims > 0 && rimsOff == 0, "drummer: some chorus backbeats are rimshots", rims);
        check (halfs > 0 && halfsOff == 0, "drummer: the hi-hat foot loosens on some bars", halfs);
    }
    // crescendo / decrescendo over a section
    {
        using namespace beatgen;
        auto halves = [] (const Settings& x)
        {
            double a = 0, b = 0; int na = 0, nb = 0;
            for (const auto& h : generate (x)) (h.beat < 8.0 ? (a += h.vel, ++na) : (b += h.vel, ++nb));
            return std::make_pair (a / na, b / nb);
        };
        Settings c; c.style = 0; c.bars = 4; c.variation = 0.0f; c.fillEvery = 0; c.crashStart = false; c.live = false;
        const auto flat = halves (c);
        c.crescendo = 1.0f;
        const auto up = halves (c);
        c.crescendo = -1.0f;
        const auto down = halves (c);
        check (up.first < up.second * 0.8 && down.first > down.second * 1.25 && std::abs (flat.first - flat.second) < flat.first * 0.1,
               "crescendo: harder over the section, or softer", up.second / up.first);
        c.crescendo = 0.5f;
        check (std::abs (songFromText (songToText ({ c }))[0].crescendo - 0.5f) < 1e-3f, "song text keeps the crescendo");
    }
    // your own styles (step editor): saved as text, numbered apart from the built-in ones, deleting keeps the numbers
    {
        using namespace beatgen;
        auto find = [&st] (const char* name) { for (int i = 0; i < (int) st.size(); ++i) if (std::string (st[(size_t) i].name) == name) return i; return -1; };
        const auto lines = linesOf (0);   // Rock
        check (! lines.empty() && lines.front().second.size() % (size_t) st[0].steps == 0, "own styles: a style's lines as whole bars", (double) lines.size());
        userStyles().clear();
        userStyles().push_back (makeUserStyle ("Mine", 0, { { kKick, "x.x" }, { kSnare, "....X.......X..." } }));
        userStyles().push_back (makeUserStyle ("Mine 7", find ("7/8 (2 + 2 + 3)"), { { kKick, "x...x...x....." } }));
        check (styleOf (kUserStyleBase).steps == 16 && std::strlen (styleOf (kUserStyleBase).lines[0].steps) == 16
               && styleOf (kUserStyleBase + 1).num == 7, "own styles: keep the base style's steps and time signature");
        Settings s; s.style = kUserStyleBase; s.bars = 1; s.variation = 0.0f; s.crashStart = false; s.fillEvery = 0;
        int kicks = 0;
        for (const auto& h : generate (s)) kicks += h.note == kKick;
        check (kicks == 2, "own styles: the generator plays your pattern", kicks);
        const auto text = userStylesToText();
        userStyles()[0] = nullptr;   // deleted
        const auto text2 = userStylesToText();
        userStylesFromText (text2);
        check (userStyles().size() == 2 && userStyles()[0] == nullptr && std::string (styleOf (kUserStyleBase + 1).name) == "Mine 7",
               "own styles: deleting one keeps the others' numbers");
        userStylesFromText (text);
        check (userStyles().size() == 2 && userStylesToText() == text, "own styles: saved as text, read back the same");
        const auto song = songFromText (songToText ({ s }));
        check (song.size() == 1 && song[0].style == kUserStyleBase, "own styles: a song keeps your style");
        userStyles().clear();
        check (styleOf (kUserStyleBase).name == st[0].name, "own styles: a missing one falls back to the first style");
    }
    check (inside, "beat generator: every style, hits inside the groove", (double) st.size());
    check (sameSeed, "beat generator: same seed, same groove");
    check (varies, "beat generator: a new seed varies every style");
    check (fills && crashes, "beat generator: fills every 4th bar, crash after them and at the start");
    beatgen::Settings plain;
    plain.variation = 0.0f; plain.fillEvery = 0; plain.crashStart = false; plain.bars = 2;
    plain.live = false;   // these check the written patterns, not a drummer playing them
    plain.style = 0;
    const auto rock = beatgen::generate (plain);
    check (rock.size() == 2 * (3 + 2 + 8), "beat generator: plain Rock 8ths = 3 kicks, 2 snares, 8 hats a bar", (double) rock.size());
    for (int i = 0; i < (int) st.size(); ++i)
        if (std::string (st[(size_t) i].name) == "Blast beat: bomb")
        {
            plain.style = i;
            int kicks = 0;
            for (const auto& h : beatgen::generate (plain)) kicks += h.note == beatgen::kKick;
            check (kicks == 32, "beat generator: bomb blast = 16th-note double kick", kicks);
        }
    auto count = [&] (const char* name, int note, double grid)
    {
        int n = 0;
        for (int i = 0; i < (int) st.size(); ++i)
            if (std::string (st[(size_t) i].name) == name)
            {
                plain.style = i;
                for (const auto& h : beatgen::generate (plain))
                    if (h.note == note)
                    {
                        const double k = h.beat / grid;
                        if (std::abs (k - std::round (k)) > 1e-9) return -1;   // off the grid
                        ++n;
                    }
            }
        return n;
    };
    // plain = 2 bars
    check (count ("Blast: double time, kick leads", beatgen::kKick, 0.25) == 32 && count ("Blast: double time, kick leads", beatgen::kSnare, 0.125) == 32,
           "beat generator: double-time blast = kick on 16ths, snare between");
    check (count ("Snare, kick kick kick", beatgen::kKick, 0.25) == 24 && count ("Snare, kick kick kick", beatgen::kSnare, 1.0) == 8,
           "beat generator: snare kick kick kick");
    check (count ("Snare kick kick (16th triplets)", beatgen::kKick, 1.0 / 6.0) == 32 && count ("Snare kick kick (16th triplets)", beatgen::kSnare, 0.5) == 16,
           "beat generator: 16th-triplet snare kick kick");
    check (count ("Triplet double kick", beatgen::kKick, 1.0 / 3.0) == 24, "beat generator: triplet double kick");
    {
        // a song: sections one after the other, saved and read back as text
        std::vector<beatgen::Settings> song (3);
        song[0].style = 0; song[0].bars = 4; song[1].style = 25; song[1].bars = 8; song[1].variation = 0.5f; song[2].style = 40; song[2].bars = 2;
        song[2].crashStart = false; song[2].seed = 777;
        const auto hits = beatgen::generateSong (song);
        bool inOrder = beatgen::songBars (song) == 14 && ! hits.empty() && hits.back().beat < 56.0;
        const auto first = beatgen::generate (song[0]);
        size_t k = 0;
        for (; k < first.size(); ++k) inOrder = inOrder && hits[k].beat == first[k].beat && hits[k].note == first[k].note;
        inOrder = inOrder && hits[k].beat >= 16.0;
        const auto back = beatgen::songFromText (beatgen::songToText (song));
        bool same = back.size() == 3;
        for (size_t i = 0; same && i < 3; ++i)
            same = back[i].style == song[i].style && back[i].bars == song[i].bars && back[i].crashStart == song[i].crashStart
                   && back[i].seed == song[i].seed && std::abs (back[i].variation - song[i].variation) < 0.001f;
        check (inOrder, "beat generator: song = sections one after the other");
        check (same, "beat generator: song saved as text reads back the same");
    }
    int metal = 0;
    for (const auto& x : st) metal += beatgen::familyOf (x) == "Metal";
    check (metal >= 30, "beat generator: metal styles", metal);
}

// cymbals: one plate per cymbal (a new stroke sinks the tails already ringing on it, bell and bow alike), other pads untouched
static void testCymbalPlates()
{
    auto ePtr = std::make_unique<Engine>();
    auto& e = *ePtr;
    e.prepare (48000.0);
    e.triggerPad (12, 0.8f);   // ride
    e.triggerPad (13, 0.8f);   // ride bell: the same plate
    e.triggerPad (12, 0.8f);
    e.triggerPad (0, 0.8f);    // kick
    e.triggerPad (0, 0.8f);
    check (std::abs (e.voiceAt (12, 0).duckLevel() - 0.36f) < 1e-4f && std::abs (e.voiceAt (13, 0).duckLevel() - 0.6f) < 1e-4f
           && e.voiceAt (12, 1).duckLevel() == 1.0f, "cymbals: a new stroke sinks the tails already ringing on the same cymbal", e.voiceAt (12, 0).duckLevel());
    check (e.voiceAt (0, 0).duckLevel() == 1.0f, "cymbals: drums are not ducked");
    std::vector<float> L (48000), R (48000);
    e.render (L.data(), R.data(), 48000);
    bool finite = true;
    for (float x : L) finite = finite && std::isfinite (x);
    check (finite, "cymbals: per-stroke tone keeps the output finite");
}

// Play harder: the whole kit and each bus scale how hard every hit is played
static void testPlayHarder()
{
    auto level = [] (float harder, float busHarder, int pad)
    {
        auto ePtr = std::make_unique<Engine>();
        auto& e = *ePtr;
        e.prepare (48000.0);
        e.pads[(size_t) pad].velSens = 1.0f;
        e.harder = harder;
        e.busHarder[(size_t) e.pads[(size_t) pad].bus] = busHarder;
        e.triggerPad (pad, 0.5f);
        std::vector<float> L (24000), R (24000);
        e.render (L.data(), R.data(), 24000);
        double sum = 0; for (float x : L) sum += x * x;
        return std::sqrt (sum / 24000.0);
    };
    const double base = level (0.0f, 0.0f, 0), harder = level (0.5f, 0.0f, 0), softer = level (-0.5f, 0.0f, 0), bus = level (0.0f, 0.5f, 0);
    check (harder > base * 1.2 && softer < base * 0.8 && std::abs (bus - harder) < base * 0.01,
           "play harder: the kit and each bus hit harder or softer", harder / base);
}

// the snare wires buzz with a kick (and toms), not with a hi-hat; it dies away; 0 = exactly as before
static void testSnareBuzz()
{
    auto run = [] (float buzz, int pad)
    {
        auto ePtr = std::make_unique<Engine>();
        auto& e = *ePtr;
        e.prepare (48000.0);
        e.snareBuzz = buzz;
        e.pads[0].bus = 0;   // kick bus
        e.pads[4].bus = 3;   // hats bus
        e.triggerPad (pad, 0.9f);
        std::vector<float> L (48000), R (48000);
        e.render (L.data(), R.data(), 48000);
        return L;
    };
    auto diff = [] (const std::vector<float>& a, const std::vector<float>& b, int from, int to)
    {
        double s = 0; for (int i = from; i < to; ++i) s += (a[(size_t) i] - b[(size_t) i]) * (a[(size_t) i] - b[(size_t) i]);
        return std::sqrt (s / (to - from));
    };
    const auto kick0 = run (0.0f, 0), kick1 = run (1.0f, 0), hat0 = run (0.0f, 4), hat1 = run (1.0f, 4);
    const double early = diff (kick0, kick1, 0, 4800), late = diff (kick0, kick1, 38400, 48000);
    check (early > 1e-4 && late < early * 0.01, "snare buzz: the wires answer a kick and die away", early);
    check (diff (hat0, hat1, 0, 48000) < 1e-9, "snare buzz: not from a hi-hat", diff (hat0, hat1, 0, 48000) * 1e6);
}

// cymbal spots: each stroke reshaped a little (a short comb that sweeps as the plate wobbles), same level, finite;
// 0 = exactly as before
// a sound from the library on a pad (the engine's bare defaults aren't real drums)
static void useSound (Engine& e, int pad, const char* category, const char* name)
{
    for (const auto& t : templates())
        if (std::string (t.category) == category && std::string (t.name) == name)
        {
            const auto note = e.pads[(size_t) pad].note;
            const auto bus = e.pads[(size_t) pad].bus;
            e.pads[(size_t) pad] = t.params;
            e.pads[(size_t) pad].note = note;
            e.pads[(size_t) pad].bus = bus;
            return;
        }
    check (false, "useSound: no such sound");
}

static void testCymbalSpots()
{
    auto run = [] (float spots, int pad)
    {
        auto ePtr = std::make_unique<Engine>();
        auto& e = *ePtr;
        e.prepare (48000.0);
        e.cymbalSpots = spots;
        useSound (e, 10, "Rock", "Crash"); useSound (e, 12, "Rock", "Ride"); useSound (e, 14, "Rock", "China");
        useSound (e, 4, "Rock", "Hat Closed"); useSound (e, 0, "Rock", "Rock Kick");
        std::vector<float> L (96000), R (96000);
        e.triggerPad (pad, 0.8f);
        e.render (L.data(), R.data(), 48000);
        e.triggerPad (pad, 0.6f);
        e.render (L.data() + 48000, R.data() + 48000, 48000);
        return L;
    };
    auto rms = [] (const std::vector<float>& a) { double s = 0; for (float x : a) s += x * x; return std::sqrt (s / (double) a.size()); };
    bool finite = true, levelOk = true, changed = true;
    double worstDb = 0;
    for (int pad : { 10, 12, 14, 4 })   // crash, ride, china, hi-hat
    {
        const auto off = run (0.0f, pad), on = run (1.0f, pad);
        for (float x : on) finite = finite && std::isfinite (x);
        const double db = 20.0 * std::log10 (rms (on) / std::max (1e-12, rms (off)));
        worstDb = std::max (worstDb, std::abs (db));
        levelOk = levelOk && std::abs (db) < 1.5;
        std::vector<float> d (off.size());
        for (size_t i = 0; i < d.size(); ++i) d[i] = on[i] - off[i];
        changed = changed && rms (d) > rms (off) * 0.05;
    }
    check (finite && levelOk, "cymbal spots: same level (within 1.5 dB), finite", worstDb);
    check (changed, "cymbal spots: every stroke reshaped");
    const auto kick0 = run (0.0f, 0), kick1 = run (1.0f, 0);
    double d = 0; for (size_t i = 0; i < kick0.size(); ++i) d += std::abs (kick0[i] - kick1[i]);
    check (d == 0.0, "cymbal spots: drums untouched");
}

// kick punch: a thump and click under every kick (low end up), nothing on other drums, 0 = exactly as before
static void testKickPunch()
{
    auto run = [] (float punch, int pad)
    {
        auto ePtr = std::make_unique<Engine>();
        auto& e = *ePtr;
        e.prepare (48000.0);
        e.kickPunch = punch;
        // a tight kick with no sub of its own, like the recorded metal kicks the punch is for (the generated kicks
        // already have a sine sweep under them, which the punch only adds a little to)
        useSound (e, 0, "Metal", "Metal Kick"); useSound (e, 1, "Metal", "Metal Snare");
        e.pads[0].toneLevel = 0.0f;
        e.pads[0].bus = 0; e.pads[1].bus = 1;
        std::vector<float> L (24000), R (24000);
        for (int k = 0; k < 6; ++k)   // a quick double-kick run, then let it ring
        {
            e.triggerPad (pad, 0.9f);
            e.render (L.data() + k * 1500, R.data() + k * 1500, 1500);
        }
        e.render (L.data() + 9000, R.data() + 9000, 15000);
        return L;
    };
    auto low = [] (const std::vector<float>& a)
    {
        double lp = 0, s = 0; for (float x : a) { lp += (x - lp) * 0.008; s += lp * lp; }   // below ~60 Hz
        return std::sqrt (s / (double) a.size());
    };
    const auto k0 = run (0.0f, 0), k1 = run (1.0f, 0), s0 = run (0.0f, 1), s1 = run (1.0f, 1);
    bool finite = true; for (float x : k1) finite = finite && std::isfinite (x) && std::abs (x) < 8.0f;
    // against a kick with its own body: about +2 dB below 60 Hz (the test once ran on a kick with no low end at all)
    const double upDb = 20.0 * std::log10 (low (k1) / std::max (1e-9, low (k0)));
    check (finite && upDb > 1.5, "kick punch: more low end under the kick (dB)", upDb);
    double d = 0; for (size_t i = 0; i < s0.size(); ++i) d += std::abs (s0[i] - s1[i]);
    check (d == 0.0, "kick punch: not on the snare");
}

// the e-drum hi-hat pedal: an open-hat stroke plays open / half-open / closed by the pedal; shutting the pedal
// closes a ringing open hat
static void testHatPedal()
{
    auto ePtr = std::make_unique<Engine>();
    auto& e = *ePtr;
    e.prepare (48000.0);
    const bool route = e.livePadForOpenHat (0.0f) == 6 && e.livePadForOpenHat (0.5f) == 19 && e.livePadForOpenHat (1.0f) == 4;
    std::vector<float> L (48000), R (48000);
    e.setHatPedal (0.0f);
    e.triggerPad (6, 0.9f);
    e.render (L.data(), R.data(), 4800);
    e.setHatPedal (1.0f);
    e.render (L.data(), R.data(), 9600);   // 60 ms close, then quiet
    double tail = 0; for (int i = 4800; i < 9600; ++i) tail = std::max (tail, (double) std::abs (L[(size_t) i]));
    check (route && tail < 1e-3, "hi-hat pedal: open / half / closed by CC4, shutting it closes the open hat", tail);
}

// foot techniques from the kicks' timing: gallop pair = heel-toe slide, very fast double kick = swivel on each foot,
// soft spaced kicks = heel down, the rest heel up
// the drummer's character (the Grooves page's map and shape): each axis does what it says, the defaults change nothing
// hand edits on the grid and a section's own kick: applied after everything, kept in the song text
static void testGridEdits()
{
    using namespace beatgen;
    Settings s;
    s.style = 0; s.bars = 2; s.seed = 5; s.live = false;
    const auto plain = generate (s);
    auto has = [] (const std::vector<Hit>& hs, int note, double beat) {
        return std::any_of (hs.begin(), hs.end(), [&] (const Hit& h) { return h.note == note && std::abs (h.beat - beat) < 0.1; });
    };
    check (has (plain, kSnare, 1.0), "grid edits: the plain groove has a snare on 2");
    s.edits = { { 1.0, kSnare, 0.0f }, { 2.75, kCowbell, 0.9f } };
    const auto edited = generate (s);
    check (! has (edited, kSnare, 1.0) && has (edited, kCowbell, 2.75), "grid edits: snare on 2 taken out, a cowbell added");
    check (edited.size() == plain.size(), "grid edits: nothing else changed", (double) edited.size() - (double) plain.size());
    s.follow = true; s.kickBeats = { 0.0, 1.5, 2.5 }; s.kickLen = 4.0;
    const auto kicked = generate (s);
    check (has (kicked, kKick, 1.5) && has (kicked, kKick, 6.5), "own kick: follows the section's pattern in every bar");
    const auto back = songFromText (songToText ({ s, Settings() }));
    check (back.size() == 2 && back[0].edits.size() == 2 && std::abs (back[0].edits[1].beat - 2.75) < 1e-3 && back[0].edits[1].note == kCowbell
           && back[0].kickBeats.size() == 3 && std::abs (back[0].kickLen - 4.0) < 1e-6 && back[1].edits.empty() && back[1].kickBeats.empty(),
           "grid edits + own kick survive the song text");
    // a 25-field song (before) still reads
    check (songFromText ("0 4 4 1 0.300 -1.000 0 1 1 1 0 0 0 0 1 0 0 1 0.00 0.00 -1.00 -1.00 0.00 0.00 0.00;").size() == 1, "older song text still reads");
}

// polyrhythms: tuplets off the grid, groupings across the bar line, a polymeter sliding against the bar
static void testPolyrhythms()
{
    using namespace beatgen;
    Settings s;
    s.style = 0; s.bars = 4; s.seed = 9; s.live = false; s.fillEvery = 0;
    auto beatsOf = [] (const std::vector<Hit>& hs, int note) { std::vector<double> b; for (const auto& h : hs) if (h.note == note) b.push_back (h.beat); return b; };
    auto find = [] (const char* name) { for (int i = 0; i < (int) polyrhythms().size(); ++i) if (std::string (polyrhythms()[(size_t) i].name) == name) return i; return 0; };
    s.poly = find ("5 over 4"); s.polyVoice = 0;   // ride bell
    auto b = beatsOf (generate (s), kBell);
    bool even = b.size() == 20;
    for (size_t i = 0; even && i < b.size(); ++i) even = std::abs (b[i] - 0.8 * (double) i) < 1e-6;
    check (even, "polyrhythm 5 over 4: five even bell strokes a bar, off the grid", (double) b.size());
    s.poly = find ("Dotted eighths (3s in 16ths)"); s.polyVoice = 1;   // cowbell
    const auto hs = generate (s);
    int accents = 0, onBar = 0;
    for (const auto& h : hs) if (h.note == kCowbell) { ++accents; if (std::abs (std::fmod (h.beat, 4.0)) < 1e-6) ++onBar; }
    check (accents == (int) std::ceil (16.0 / 0.75) && onBar == 2, "polyrhythm 3s in 16ths: an accent every 3 sixteenths, back on the 1 every 3 bars", accents);
    s.poly = find ("Polymeter: a bar of 3 beats"); s.polyVoice = 4;   // kick
    const auto k = beatsOf (generate (s), kKick);
    bool cycles = ! k.empty();
    for (double x : k) cycles = cycles && std::any_of (k.begin(), k.end(), [x] (double y) { return x + 3.0 >= 16.0 - 1e-9 || std::abs (y - (x + 3.0)) < 1e-6; });
    check (cycles, "polymeter: the kick's line repeats every 3 beats against the 4/4 bar", (double) k.size());
    s.poly = find ("3 over 2 (hemiola)"); s.polyVoice = 2; s.fillEvery = 4; s.fillLength = 1;   // hats; a 2-beat fill in bar 4
    const auto withFill = generate (s);
    check (std::none_of (withFill.begin(), withFill.end(), [] (const Hit& h) { return h.note == kHat && h.beat >= 14.0 - 1e-9; }),
           "polyrhythm: the fill keeps its place");
    const auto back = songFromText (songToText ({ s }));
    check (back.size() == 1 && back[0].poly == s.poly && back[0].polyVoice == 2, "polyrhythm survives the song text");
}

// the generated tone layer rings out (a shadowed toneCoef once cut every electronic kick / tom / cowbell to a click)
static void testToneRings()
{
    for (const char* name : { "Sub Boom", "Kick", "Tom", "Cowbell" })
    {
        const SoundTemplate* t = nullptr;
        for (const auto& x : templates()) if (std::string (x.category) == "Electronic Drums" && std::string (x.name) == name) t = &x;
        if (t == nullptr) { check (false, (std::string ("tone rings: no template ") + name).c_str()); continue; }
        auto e = std::make_unique<Engine>();
        e->prepare (48000.0);
        e->pads[0] = t->params;
        e->pads[0].note = 36;
        e->noteOn (36, 0.8f);
        std::vector<float> L (14400), R (14400);
        for (int i = 0; i < 14400; i += 256) e->render (L.data() + i, R.data() + i, std::min (256, 14400 - i));
        double early = 0, late = 0;
        for (int i = 0; i < 2400; ++i) early += L[(size_t) i] * L[(size_t) i];
        for (int i = 4800; i < 9600; ++i) late += L[(size_t) i] * L[(size_t) i];
        const double drop = 10.0 * std::log10 ((early / 2400 + 1e-20) / (late / 4800 + 1e-20));
        check (drop < 30.0, (std::string ("tone rings: electronic ") + name + " still sounds 100-200 ms after the hit (drop in dB)").c_str(), drop);
    }
}

// A pad left at "sample only" (synth 0) with no recording on it, e.g. a kit switched back to generated sounds in
// an older version: it must still sound.
static void testSynthWithoutSamples()
{
    auto e = std::make_unique<Engine>();
    e->prepare (48000.0);
    e->pads[0] = templates()[0].params;
    e->pads[0].note = 36;
    e->pads[0].synthLevel = 0.0f;
    e->noteOn (36, 0.8f);
    std::vector<float> L (9600), R (9600);
    for (int i = 0; i < 9600; i += 256) e->render (L.data() + i, R.data() + i, std::min (256, 9600 - i));
    double en = 0;
    for (auto v : L) en += v * v;
    const double db = 10.0 * std::log10 (en / 9600 + 1e-20);
    check (db > -60.0, "synth 0 with no samples still sounds (dB)", db);
}

// konnakol for notes as they come: 16ths = Ta Ka Di Mi, triplets = Ta Ki Ta, a late 16th still counted, a kick under a hat = one
static void testLiveKonnakol()
{
    auto said = [] (std::initializer_list<double> beats)
    {
        beatgen::LiveCounter c;
        std::string out;
        for (double b : beats)
            if (const char* s = c.at (b, 0.06)) out += std::string (s) + " ";
        return out;
    };
    check (said ({ 0.0, 0.25, 0.5, 0.75, 1.0 }) == "Ta Ka Di Mi Ta ", "live konnakol: 16ths");
    check (said ({ 0.0, 1.0 / 3.0, 2.0 / 3.0, 1.0 }) == "Ta Ki Ta Ta ", "live konnakol: triplets");
    check (said ({ 0.0, 0.01, 0.27, 0.98 }) == "Ta Ka Ta ", "live konnakol: loose timing, one stroke under another");
    check (said ({ 0.0, 0.125, 0.25, 0.375 }) == "Ta Ka Di Mi ", "live konnakol: 32nds");
}

// konnakol out loud: every syllable sounds, none clips, all about as loud (within 4 dB)
static void testKonnakolVoice()
{
    double lo = 1e9, hi = -1e9;
    float peak = 0.0f;
    for (const char* syl : { "Ta", "Ka", "Ki", "Di", "Mi", "Gi", "Na", "Thom", "Jo", "Nu" })
    {
        konnakol::Voice v;
        v.prepare (48000.0);
        v.start (syl, 0, 0.2f, 1.0f);
        std::vector<float> o (16000, 0.0f);
        v.render (o.data(), (int) o.size());
        double e = 0;
        for (float x : o) { e += x * x; peak = std::max (peak, std::abs (x)); }
        const double db = 10.0 * std::log10 (e / (double) o.size() + 1e-20);
        lo = std::min (lo, db);
        hi = std::max (hi, db);
    }
    check (lo > -30.0 && hi - lo < 4.0 && peak < 1.0f, "konnakol syllables: level spread (dB)", hi - lo);
}

// the recorded voice: a take plays for its syllable (cut when the next stroke comes), the synth covers the others
static void testRecordedVoice()
{
    auto set = std::make_unique<konnakol::Recorded>();
    set->normal[0].rate = 48000.0;
    for (int i = 0; i < 24000; ++i) set->normal[0].s.push_back (0.5f * std::sin (0.05f * (float) i));
    set->normal[0].s.push_back (0.0f);
    konnakol::Speaker sp;
    sp.prepare (44100.0);
    sp.setRecorded (set.get());
    std::vector<float> o (44100, 0.0f);
    sp.say ("Ta", 0, 0.1f, 1.0f);
    sp.render (o.data(), (int) o.size());
    int last = 0;
    for (int i = 0; i < (int) o.size(); ++i) if (std::abs (o[(size_t) i]) > 1e-4f) last = i;
    // 0.1 s gap -> plays 0.16 s (1.6x), then a 20 ms fade: gone by ~0.17 s, though the take is 0.5 s long
    check (last > 4400 && last < 8000, "recorded take: cut when the next stroke comes (samples)", last);
    std::fill (o.begin(), o.end(), 0.0f);
    sp.say ("Ka", 0, 0.2f, 1.0f);   // no take for Ka: the synthesised one
    sp.render (o.data(), (int) o.size());
    double e = 0; for (float x : o) e += x * x;
    check (e > 1.0, "no take for a syllable: the generated voice says it", e);
}

static void testCharacter()
{
    using namespace beatgen;
    auto base = []
    {
        Settings s; s.style = 0; s.bars = 16; s.variation = 0.3f; s.fillEvery = 0; s.crashStart = false; s.live = true; s.seed = 7;
        return s;
    };
    auto count = [] (const Settings& s, std::initializer_list<int> notes, float maxVel = 2.0f)
    {
        int n = 0;
        for (const auto& h : generate (s))
            for (int k : notes) n += h.note == k && h.vel <= maxVel;
        return n;
    };
    auto meanVel = [] (const Settings& s)
    {
        double v = 0; int n = 0;
        for (const auto& h : generate (s)) { v += h.vel; ++n; }
        return n > 0 ? v / n : 0.0;
    };
    // defaults: the same hits as written (the character's fields at their defaults)
    {
        Settings a = base(), b = base();
        b.loud = 0.0f; b.ghosts = -1.0f; b.cymbals = -1.0f; b.push = 0.0f; b.loose = 0.0f; b.hats = 0.0f;
        const auto ha = generate (a), hb = generate (b);
        bool same = ha.size() == hb.size();
        for (size_t i = 0; same && i < ha.size(); ++i) same = ha[i].note == hb[i].note && ha[i].beat == hb[i].beat && ha[i].vel == hb[i].vel;
        check (same, "character: the defaults play the style as written");
    }
    // ghost notes: none, or lots, in a rock style
    {
        Settings s = base();
        s.ghosts = 0.0f;
        const int none = count (s, { kSnare }, 50.0f / 127.0f);
        s.ghosts = 1.0f;
        const int lots = count (s, { kSnare }, 50.0f / 127.0f);
        check (none == 0 && lots > 40, "character: ghost notes none or lots", lots);
    }
    // soft .. loud: levels, cross-stick when soft, rimshots when loud
    {
        Settings s = base();
        s.loud = -1.0f; const double soft = meanVel (s); const int sides = count (s, { kSide });
        s.loud = 0.0f;  const double mid = meanVel (s);
        s.loud = 1.0f;  const double loud = meanVel (s); const int rims = count (s, { kRim });
        check (soft < mid * 0.8 && loud > mid * 1.1 && sides > 8 && rims > 8, "character: soft .. loud (levels, cross-stick, rimshots)", loud / soft);
    }
    // laid back .. pushed: the backbeat later or earlier
    {
        auto snareOffset = [&] (float push)
        {
            Settings s = base(); s.variation = 0.0f; s.live = false; s.push = push;
            double off = 0; int n = 0;
            for (const auto& h : generate (s))
                if (h.note == kSnare) { off += h.beat - std::round (h.beat); ++n; }
            return off / std::max (1, n);
        };
        const double back = snareOffset (-1.0f), on = snareOffset (0.0f), front = snareOffset (1.0f);
        check (back > on + 0.02 && front < on - 0.01, "character: laid back .. pushed moves the backbeat", (back - front) * 1000.0);
    }
    // tight .. loose: the hats' wobble in time
    {
        auto wobble = [&] (float loose)
        {
            Settings s = base(); s.variation = 0.0f; s.live = false; s.swing = 0.0f; s.loose = loose;
            double dev = 0; int n = 0;
            for (const auto& h : generate (s))
                if (h.note == kHat) { const double e = h.beat * 4.0 - std::round (h.beat * 4.0); dev += e * e; ++n; }
            return std::sqrt (dev / std::max (1, n));
        };
        const double tight = wobble (-1.0f), as = wobble (0.0f), loose = wobble (1.0f);
        check (tight < 1e-6 && loose > as * 2.0, "character: machine tight .. loose", loose / std::max (1e-9, as));
    }
    // hats: closed .. washy
    {
        Settings s = base(); s.variation = 0.6f;
        s.hats = -1.0f; const int closed = count (s, { kHalfOpen, kOpenHat });
        s.hats = 0.0f;  const int as = count (s, { kHalfOpen, kOpenHat });
        s.hats = 1.0f;  const int washy = count (s, { kHalfOpen, kOpenHat });
        check (closed < as && washy > as + 8, "character: hats closed .. washy", washy);
    }
    // cymbals: touches and extra crashes
    {
        Settings s = base(); s.style = 0; s.cymbal = 0;
        s.cymbals = 0.0f; const int few = count (s, { kHalfOpen, kBell, kCrash, kCrash2 });
        s.cymbals = 1.0f; const int lots = count (s, { kHalfOpen, kBell, kCrash, kCrash2 });
        check (lots > few + 6, "character: more cymbals", lots - few);
    }
    // song text keeps them; an older song (19 fields) gets the defaults
    {
        Settings s = base();
        s.loud = 0.5f; s.ghosts = 0.25f; s.cymbals = 0.75f; s.push = -0.5f; s.loose = 1.0f; s.hats = -0.25f;
        const auto b = songFromText (songToText ({ s }))[0];
        const auto old = songFromText ("0 4 4 1 0.300 0.000 0 1 5 4 4 0 2 0 1 0 0 1 0.00;")[0];
        check (std::abs (b.loud - 0.5f) < 1e-3f && std::abs (b.ghosts - 0.25f) < 1e-3f && std::abs (b.cymbals - 0.75f) < 1e-3f
               && std::abs (b.push + 0.5f) < 1e-3f && std::abs (b.loose - 1.0f) < 1e-3f && std::abs (b.hats + 0.25f) < 1e-3f
               && old.loud == 0.0f && old.ghosts < 0.0f && old.cymbals < 0.0f && old.push == 0.0f && old.loose == 0.0f && old.hats == 0.0f,
               "character: song text keeps it; older songs play as written");
    }
}

static void testFootTech()
{
    std::vector<FootStroke> k;
    k.push_back ({ 0.0, 0.9f }); k.push_back ({ 0.1, 0.8f });                       // gallop
    k.push_back ({ 1.0, 0.3f }); k.push_back ({ 1.6, 0.3f });                       // soft, spaced
    k.push_back ({ 2.2, 0.9f });                                                    // a loud single
    for (int i = 0; i < 12; ++i) k.push_back ({ 3.0 + i * 0.047, 0.9f });           // 32nds at 160 BPM
    classifyKicks (k);
    bool ok = k[0].tech == FootTech::Slide && k[1].tech == FootTech::Slide && ! k[0].left && ! k[1].left
           && k[2].tech == FootTech::HeelDown && k[3].tech == FootTech::HeelDown && k[4].tech == FootTech::HeelUp;
    int swivels = 0, lefts = 0;
    for (size_t i = 5; i < k.size(); ++i) { swivels += k[i].tech == FootTech::Swivel; lefts += k[i].left; }
    check (ok && swivels == 12 && lefts == 6, "foot technique: slide, heel down, heel up, swivel on fast double kick", swivels);
}

int main()
{
    testFootTech();
    testCharacter();
    testGridEdits();
    testPolyrhythms();
    testToneRings();
    testSynthWithoutSamples();
    testKonnakolVoice();
    testLiveKonnakol();
    testRecordedVoice();
    testHatPedal();
    testKickPunch();
    testCymbalSpots();
    testSnareBuzz();
    testPlayHarder();
    testCymbalPlates();
    testDetection ("snare", 40, 0.40f);
    testDetection ("kick", 32, 0.45f);
    testDetection ("tom", 24, 1.0f);
    testDetection ("snare", 100, 0.30f);
    testStrip();
    testEngine();
    testBussesAndStereo();
    testBusPlugins();
    testTrigger();
    testShape();
    testMics();
    testGroovePlayer();
    testHumanizer();
    testBeatGen();
    std::printf (failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}
