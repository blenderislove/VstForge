#include "../Source/PedalEngine.h"
#include <cstdio>
#include <memory>
#include <string>
#include <map>
#include <functional>

const int SR = 48000;

static void writeWav (const std::string& path, const std::vector<float>& L, const std::vector<float>& R)
{
    FILE* f = fopen (path.c_str(), "wb");
    const uint32_t n = (uint32_t) L.size(), bytes = n * 4;
    auto u32 = [f] (uint32_t v) { fwrite (&v, 4, 1, f); };
    auto u16 = [f] (uint16_t v) { fwrite (&v, 2, 1, f); };
    fwrite ("RIFF", 1, 4, f); u32 (36 + bytes); fwrite ("WAVEfmt ", 1, 8, f);
    u32 (16); u16 (1); u16 (2); u32 (SR); u32 (SR * 4); u16 (4); u16 (16);
    fwrite ("data", 1, 4, f); u32 (bytes);
    for (uint32_t i = 0; i < n; ++i)
        for (float s : { L[i], R[i] }) { int16_t v = (int16_t) std::lround (std::clamp (s, -1.0f, 1.0f) * 32767.0f); fwrite (&v, 2, 1, f); }
    fclose (f);
}

// ---------------- Karplus-Strong guitar
struct String
{
    std::vector<float> buf; size_t pos = 0; float last = 0; float damp = 0.996f; bool active = false;
    uint32_t rng = 1;
    void pluck (float freq, float vel, uint32_t seed, float brightness = 0.5f)
    {
        const size_t len = (size_t) std::max (2.0, SR / (double) freq);
        buf.assign (len, 0.0f); pos = 0; rng = seed | 1u; active = true;
        float lp = 0;
        for (auto& v : buf)
        {
            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
            const float w = (float) (int32_t) rng / 2147483648.0f;
            lp += (w - lp) * (0.25f + brightness * 0.6f);
            v = lp * vel;
        }
    }
    float tick()
    {
        if (! active) return 0.0f;
        const size_t nxt = (pos + 1) % buf.size();
        const float y = buf[pos];
        buf[pos] = damp * 0.5f * (y + buf[nxt]);
        pos = nxt;
        return y;
    }
};

struct Guitar
{
    String strings[6];
    uint32_t seed = 99;
    // midi notes for a strum, -1 = muted string
    void strum (const int (&notes)[6], float vel, std::vector<std::pair<int, int>>& events, int at, bool down = true)
    {
        for (int s = 0; s < 6; ++s)
        {
            const int idx = down ? s : 5 - s;
            if (notes[idx] >= 0) events.push_back ({ at + s * (int) (0.012 * SR), (idx << 8) | notes[idx] });
        }
        (void) vel;
    }
};

static float midiHz (int n) { return 440.0f * std::pow (2.0f, (n - 69) / 12.0f); }

// render guitar part into mono buffer
static std::vector<float> guitarPart (int bars, double bpm, int style)
{
    Guitar g;
    std::vector<std::pair<int, int>> ev;   // (sample, string<<8 | note)
    const int beat = (int) (60.0 / bpm * SR);
    const int Em[6] { 40, 47, 52, 55, 59, 64 }, C[6] { -1, 48, 52, 55, 60, 64 };
    const int G[6] { 43, 47, 50, 55, 59, 67 },  D[6] { -1, -1, 50, 57, 62, 66 };
    const int* chords[4] { Em, C, G, D };
    for (int bar = 0; bar < bars; ++bar)
    {
        const int* ch = chords[bar % 4];
        const int t0 = bar * 4 * beat;
        if (style == 0)        // arpeggio
        {
            const int order[8] { 0, 2, 3, 4, 5, 4, 3, 2 };
            for (int k = 0; k < 8; ++k)
            {
                int s = order[k];
                if (ch[s] < 0) s = 2 + k % 4;
                ev.push_back ({ t0 + k * beat / 2, (s << 8) | ch[s] });
            }
        }
        else if (style == 1)   // strummed chords, one per bar + a push
        {
            int notes[6]; for (int s = 0; s < 6; ++s) notes[s] = ch[s];
            g.strum (reinterpret_cast<const int (&)[6]> (notes), 1.0f, ev, t0);
            g.strum (reinterpret_cast<const int (&)[6]> (notes), 0.7f, ev, t0 + beat * 2 + beat / 2, false);
        }
        else                   // single-note lead line, sparse (for swells / delays)
        {
            const int lead[4][2] { { 71, 74 }, { 72, 76 }, { 74, 79 }, { 78, 74 } };
            ev.push_back ({ t0, (4 << 8) | lead[bar % 4][0] });
            ev.push_back ({ t0 + beat * 2, (5 << 8) | lead[bar % 4][1] });
        }
    }
    const int total = bars * 4 * beat + 3 * SR;
    std::vector<float> out ((size_t) total, 0.0f);
    std::sort (ev.begin(), ev.end());
    size_t e = 0;
    for (int i = 0; i < total; ++i)
    {
        while (e < ev.size() && ev[e].first <= i)
        {
            const int s = ev[e].second >> 8, note = ev[e].second & 0xff;
            g.strings[s].pluck (midiHz (note), 0.5f, g.seed += 7919, style == 2 ? 0.6f : 0.45f);
            g.strings[s].damp = style == 2 ? 0.9985f : 0.997f;
            ++e;
        }
        float x = 0;
        for (auto& st : g.strings) x += st.tick();
        out[(size_t) i] = x * 0.35f;
    }
    return out;
}

// simple "amp" so pre-amp effects can be heard the way they'd hit a real amp
static void amp (std::vector<float>& L, std::vector<float>& R, float gain)
{
    float lpL = 0, lpR = 0, hpL = 0, hpR = 0;
    const float lc = 1.0f - std::exp (-2 * 3.14159f * 4500.0f / SR), hc = 1.0f - std::exp (-2 * 3.14159f * 90.0f / SR);
    for (size_t i = 0; i < L.size(); ++i)
    {
        float l = std::tanh (L[i] * gain) / std::tanh (gain) * 0.6f, r = std::tanh (R[i] * gain) / std::tanh (gain) * 0.6f;
        lpL += (l - lpL) * lc; lpR += (r - lpR) * lc;
        hpL += (lpL - hpL) * hc; hpR += (lpR - hpR) * hc;
        L[i] = lpL - hpL; R[i] = lpR - hpR;
    }
}

struct Rig
{
    std::unique_ptr<pedal::Engine> e = std::make_unique<pedal::Engine>();
    Rig() { e->prepare (SR, 512); }
    void preset (const char* settings)
    {
        for (int i = 0; i < pedal::kNumParams; ++i) e->params[i] = pedal::kParams[i].def;
        for (int m = 0; m < pedal::kNumModules; ++m) e->params[pedal::kOnParam[m]] = 0;
        std::string s (settings);
        size_t p = 0;
        while (p < s.size())
        {
            size_t sp = s.find (' ', p); if (sp == std::string::npos) sp = s.size();
            const auto tok = s.substr (p, sp - p);
            const auto eq = tok.find ('=');
            if (eq != std::string::npos)
            {
                const int idx = pedal::paramIndex (tok.substr (0, eq));
                if (idx < 0) printf ("UNKNOWN PARAM %s\n", tok.c_str());
                else e->params[idx] = std::stof (tok.substr (eq + 1));
            }
            p = sp + 1;
        }
        e->prepare (SR, 512);
    }
    void run (std::vector<float>& L, std::vector<float>& R, double bpm = 90, std::function<void (size_t)> automation = {})
    {
        for (size_t i = 0; i < L.size(); i += 256)
        {
            if (automation) automation (i);
            const int n = (int) std::min<size_t> (256, L.size() - i);
            e->process (&L[i], &R[i], n, bpm);
        }
    }
};

static std::vector<float> tourL, tourR;
static void addToTour (const char* label, const std::vector<float>& L, const std::vector<float>& R)
{
    float peak = 0; bool bad = false;
    for (size_t i = 0; i < L.size(); ++i) { peak = std::max ({ peak, std::abs (L[i]), std::abs (R[i]) }); bad |= ! std::isfinite (L[i]) || ! std::isfinite (R[i]); }
    printf ("%-34s peak %.2f %s\n", label, peak, bad ? "NaN!" : "");
    const float g = peak > 0.9f ? 0.9f / peak : 1.0f;
    for (size_t i = 0; i < L.size(); ++i) { tourL.push_back (L[i] * g); tourR.push_back (R[i] * g); }
    for (int i = 0; i < SR / 2; ++i) { tourL.push_back (0); tourR.push_back (0); }
}


int main()
{
    const auto strum = guitarPart (4, 90, 1);
    double inE = 0; for (float v : strum) inE += v * v;
    const char* tests[][2] {
        {"Wah CryBaby mid", "pwOn=1"}, {"Wah Vox toe", "pwOn=1 pwModel=1 pwPedal=1"}, {"Wah Wide heel", "pwOn=1 pwModel=2 pwPedal=0"},
        {"Wah auto", "pwOn=1 pwMode=1"}, {"Wah envelope", "pwOn=1 pwMode=2"},
        {"Harm 3rd", "hmOn=1"}, {"Harm 3rd+5th", "hmOn=1 hmV2=11"},
        {"Delay digital", "delayOn=1 dlMode=0"}, {"Delay analog", "delayOn=1 dlMode=1"}, {"Delay tape", "delayOn=1 dlMode=2"},
        {"Delay reverse", "delayOn=1 dlMode=3"}, {"Delay lo-fi", "delayOn=1 dlMode=4"}, {"Delay crystal", "delayOn=1 dlMode=5"},
        {"Delay multitap", "delayOn=1 dlMode=6"}, {"Delay cloud", "delayOn=1 dlMode=7"}, {"Delay pingpong", "delayOn=1 dlStereo=1"},
        {"Delay wide", "delayOn=1 dlStereo=2"}, {"Delay mono", "delayOn=1 dlStereo=3"},
        {"Rev spring", "reverbOn=1 rvMode=0"}, {"Rev plate", "reverbOn=1 rvMode=1"}, {"Rev room", "reverbOn=1 rvMode=2"},
        {"Rev chamber", "reverbOn=1 rvMode=3"}, {"Rev hall", "reverbOn=1 rvMode=4"}, {"Rev cathedral", "reverbOn=1 rvMode=5"},
        {"Rev shimmer", "reverbOn=1 rvMode=6"}, {"Rev gated", "reverbOn=1 rvMode=7"}, {"Rev reverse", "reverbOn=1 rvMode=8"},
        {"Rev bloom", "reverbOn=1 rvMode=9"},
        {"Bass -1 oct", "bsOn=1"}, {"Bass -1 oct + guitar", "bsOn=1 bsDry=1"}, {"Bass chords", "bsOn=1 bsPlaying=1"},
        {"Bit crusher", "crushOn=1"}, {"Ring mod fixed", "ringOn=1"}, {"Ring mod follow", "ringOn=1 rmCarrier=1"},
        {"Freeze hold", "freezeOn=1"}, {"Freeze every note", "freezeOn=1 fzMode=1"},
        {"Synth mono", "synthOn=1"}, {"Synth chords", "synthOn=1 gsNotes=1"} };
    for (auto& t : tests)
    {
        auto L = strum, R = strum; Rig r; r.preset (t[1]); r.run (L, R);
        double e = 0; for (size_t i = 0; i < L.size(); ++i) e += 0.5 * (L[i] * L[i] + R[i] * R[i]);
        double side = 0; for (size_t i = 0; i < L.size(); ++i) { const double d = 0.5 * (L[i] - R[i]); side += d * d; }
        printf ("%-18s %+5.1f dB   stereo width %4.0f%%\n", t[0], 10 * std::log10 (e / inE), 100.0 * std::sqrt (side / e));
    }
}
