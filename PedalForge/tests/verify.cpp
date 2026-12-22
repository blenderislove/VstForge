#include "../Source/PedalEngine.h"
#include <cstdio>
#include <memory>
#include <vector>
#include <string>
#include <map>
#include <set>
const int SR = 48000;
static float midiHz (double n) { return (float) (440.0 * std::pow (2.0, (n - 69) / 12.0)); }
struct Pluck
{
    std::vector<float> buf; size_t len = 0, pos = 0; float c = 0, apx = 0, apy = 0, damp = 0.997f; uint32_t rng = 1;
    float hp = 0, hpc = 0;
    void pluck (double hz, uint32_t seed, float weakFund = 0.0f)
    {
        const double total = SR / hz - 0.5;              // averaging filter adds half a sample
        len = (size_t) std::floor (total - 0.1); const double frac = total - (double) len;   // allpass covers 0.1..1.1
        c = (float) ((1.0 - frac) / (1.0 + frac));
        buf.assign (len, 0.0f); pos = 0; rng = seed | 1u; apx = apy = 0;
        float lp = 0;
        for (auto& v : buf) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; lp += ((float) (int32_t) rng / 2147483648.0f - lp) * 0.5f; v = lp; }
        hpc = weakFund > 0 ? 1.0f - std::exp (-2 * 3.14159f * 180.0f / SR) : 0.0f;
    }
    float tick()
    {
        const float y = buf[pos], nxt = buf[(pos + 1) % len];
        const float avg = damp * 0.5f * (y + nxt);
        const float ap = c * avg + apx - c * apy; apx = avg; apy = ap;   // fractional-delay tuning
        buf[pos] = ap;
        pos = (pos + 1) % len;
        if (hpc > 0) { hp += (y - hp) * hpc; return (y - hp) * 2.0f; }
        return y;
    }
};


static std::vector<float> sigL, sigR;
struct DummyAmp : pedal::LoopHost
{
    int lat = 64; std::vector<float> bl = std::vector<float> (64, 0.0f), br = std::vector<float> (64, 0.0f); size_t pos = 0;
    bool processLoop (float* L, float* R, int n) override
    {
        for (int i = 0; i < n; ++i)
        {
            const float l = std::tanh (L[i] * 4.0f) * 0.4f, r = std::tanh (R[i] * 4.0f) * 0.4f;
            L[i] = bl[pos]; R[i] = br[pos]; bl[pos] = l; br[pos] = r; pos = (pos + 1) % 64;
        }
        return true;
    }
    int loopLatency() override { return lat; }
};
static void makeSignal()
{
    const int notes[] { 52, 57, 64, 59, 47, 62 };
    for (int k = 0; k < 6; ++k)
    {
        Pluck p; p.pluck (midiHz (notes[k]), 77 + k); p.damp = 0.998f;
        for (int i = 0; i < SR / 5; ++i) { const float x = p.tick() * 0.35f; sigL.push_back (x); sigR.push_back (x * (k % 2 ? 0.6f : 1.0f)); }
    }
    for (int i = 0; i < SR / 2; ++i) { sigL.push_back (0); sigR.push_back (0); }   // let tails show
}
static std::vector<float> render (const std::map<int, float>& set)
{
    auto e = std::make_unique<pedal::Engine>();
    DummyAmp amp; e->setLoopHost (&amp);
    for (int m = 0; m < pedal::kNumModules; ++m) e->params[pedal::kOnParam[m]] = 0;
    for (auto& [k, v] : set) e->params[k] = v;
    e->prepare (SR, 256);
    auto L = sigL, R = sigR;
    for (size_t i = 0; i < L.size(); i += 256)
        e->process (&L[i], &R[i], (int) std::min<size_t> (256, L.size() - i), 100.0);
    std::vector<float> out; out.reserve (L.size() * 2);
    for (size_t i = 0; i < L.size(); ++i) { out.push_back (L[i]); out.push_back (R[i]); }
    return out;
}
static bool same (const std::vector<float>& a, const std::vector<float>& b)
{
    for (size_t i = 0; i < a.size(); ++i) if (std::abs (a[i] - b[i]) > 1e-6f) return false;
    return true;
}
static std::string comboName (const std::vector<int>& idx, const std::vector<int>& vals)
{
    std::string s;
    for (size_t k = 0; k < idx.size(); ++k)
    {
        const auto& p = pedal::kParams[idx[k]];
        std::string choice;
        if (p.kind == pedal::kChoice)
        {
            std::string all (p.choices); int n = 0; size_t st = 0;
            for (size_t i = 0; i <= all.size(); ++i)
                if (i == all.size() || all[i] == '|') { if (n == vals[k]) choice = all.substr (st, i - st); ++n; st = i + 1; }
        }
        else choice = vals[k] ? "on" : "off";
        s += std::string (p.name) + "=" + choice + " ";
    }
    return s;
}
static int mismatch = 0, checks = 0;
int main()
{
    makeSignal();
    // which values of the switches to try (all, unless the list is huge)
    std::map<int, std::vector<int>> tryVals {
        { pedal::pTrSync, { 0, 2 } }, { pedal::pDlSync, { 0, 3 } }, { pedal::pHmKey, { 4 } },
        { pedal::pHmMode, { 5, 12 } }, { pedal::pHmV1, { 0, 9 } }, { pedal::pHmV2, { 0, 11 } },
        { pedal::pSlPattern, { 7, 10 } }, { pedal::pSlRate, { 1, 3 } },
        { pedal::pSfPattern, { 4 } }, { pedal::pSfRate, { 3 } },
        { pedal::pArChord, { 0, 3, 8 } }, { pedal::pArPattern, { 0, 3 } }, { pedal::pArRate, { 3 } }, { pedal::pArRange, { 0, 1 } },
        { pedal::pArKey, { 4 } }, { pedal::pArScale, { 5 } },
        { pedal::pRmInterval, { 0, 2 } }, { pedal::pGsWave, { 0, 2 } }, { pedal::pGsOctave, { 1, 2 } } };
    for (int m = 0; m < pedal::kNumModules; ++m)
    {
        std::vector<int> sw, knobs;
        for (int i = 0; i < pedal::kNumParams; ++i)
        {
            if (pedal::kParams[i].module != m || i == pedal::kOnParam[m]) continue;
            (pedal::kParams[i].kind == pedal::kFloat ? knobs : sw).push_back (i);
        }
        std::vector<std::vector<int>> vals;
        for (int i : sw)
        {
            std::vector<int> v;
            if (tryVals.count (i)) v = tryVals[i];
            else for (int x = (int) pedal::kParams[i].min; x <= (int) pedal::kParams[i].max; ++x) v.push_back (x);
            vals.push_back (v);
        }
        // iterate over all combinations of switch values
        std::vector<size_t> ix (sw.size(), 0);
        std::map<std::string, std::vector<std::string>> unused;   // param name -> combos where it does nothing
        int combos = 0;
        while (true)
        {
            std::map<int, float> base { { pedal::kOnParam[m], 1.0f } };
            std::vector<int> cv;
            for (size_t k = 0; k < sw.size(); ++k) { base[sw[k]] = (float) vals[k][ix[k]]; cv.push_back (vals[k][ix[k]]); }
            const auto ref = render (base);
            const std::string cname = comboName (sw, cv);
            float pv[pedal::kNumParams];
            for (int i = 0; i < pedal::kNumParams; ++i) pv[i] = pedal::kParams[i].def;
            for (auto& [k, v] : base) pv[k] = v;
            auto check = [&] (int p, bool noEffect)
            {
                const bool dimmed = pedal::inactiveReason (p, pv) != nullptr;
                const bool knownArtifact = p == pedal::pGateRange || p == pedal::pGateRelease || p == pedal::pRtAccel;
                if (dimmed && ! noEffect) { ++mismatch; printf ("   DIMMED BUT AUDIBLE: %s in [%s]\n", pedal::kParams[p].name, cname.c_str()); }
                if (! dimmed && noEffect && ! knownArtifact) { ++mismatch; printf ("   NOT DIMMED BUT SILENT: %s in [%s]\n", pedal::kParams[p].name, cname.c_str()); }
                ++checks;
            };
            for (int p : knobs)
            {
                auto a = base, b = base;
                a[p] = pedal::kParams[p].min; b[p] = pedal::kParams[p].max;
                check (p, same (render (a), render (b)));
            }
            for (size_t k = 0; k < sw.size(); ++k)
            {
                const auto& sp = pedal::kParams[sw[k]];
                bool anyDiff = false;
                for (int x = (int) sp.min; x <= (int) sp.max && ! anyDiff; ++x)
                {
                    if (x == cv[k]) continue;
                    auto a = base; a[sw[k]] = (float) x;
                    anyDiff = ! same (render (a), ref);
                }
                check (sw[k], ! anyDiff);
            }
            ++combos;
            size_t k = 0;
            while (k < ix.size() && ++ix[k] == vals[k].size()) { ix[k] = 0; ++k; }
            if (k == ix.size()) break;
        }
        (void) unused;
    }
    printf ("checked %d control/setting pairs: %d mismatches\n", checks, mismatch);
    return mismatch == 0 ? 0 : 1;
}
