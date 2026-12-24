// Konnakol said out loud: a small speech synth for the drum syllables (Ta, Ka, Ki, Di, Mi, Gi, Na, Thom, Jo, Nu).
// Each syllable = a consonant (a noise burst, a voiced burst, a nasal hum or a hiss) into a vowel (a glottal pulse
// through three formant resonators), sometimes closing on a nasal (Thom). Plain C++, real-time safe: no allocation.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <atomic>
#include <vector>

namespace konnakol
{
// how a syllable is made
struct Shape
{
    enum Onset { stop, voicedStop, nasal, aspirated, affricate } onset = stop;
    float burstHz = 4000.0f;          // where the consonant's noise sits
    float f1 = 730, f2 = 1090, f3 = 2440;   // the vowel
    bool closeNasal = false;          // ends on m / n
    float pitch = 1.0f;               // relative to the voice's pitch (Ta a little higher: it leads)
    float gain = 1.0f;                // evens the vowels (an open a passes less of the pulse than i)
};

inline Shape shapeOf (const char* s)
{
    Shape sh;
    if (s == nullptr || s[0] == 0) return sh;
    const char c0 = (char) (s[0] | 0x20), c1 = s[1] != 0 ? (char) (s[1] | 0x20) : 0;
    // the vowel: the first a / e / i / o / u
    char v = 'a';
    for (const char* p = s; *p != 0; ++p)
    {
        const char c = (char) (*p | 0x20);
        if (c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u') { v = c; break; }
    }
    switch (v)
    {
        case 'i': sh.f1 = 290; sh.f2 = 2250; sh.f3 = 2950; sh.gain = 0.33f; break;
        case 'e': sh.f1 = 480; sh.f2 = 1900; sh.f3 = 2600; sh.gain = 0.6f; break;
        case 'o': sh.f1 = 560; sh.f2 = 850;  sh.f3 = 2400; sh.gain = 0.6f; break;
        case 'u': sh.f1 = 320; sh.f2 = 800;  sh.f3 = 2250; sh.gain = 0.33f; break;
        default:  break;
    }
    const size_t n = std::strlen (s);
    sh.closeNasal = n > 2 && ((s[n - 1] | 0x20) == 'm' || (s[n - 1] | 0x20) == 'n');
    if (c0 == 't' && c1 == 'h') { sh.onset = Shape::aspirated; sh.burstHz = 3500; sh.pitch = 0.88f; }   // Thom: low, round
    else if (c0 == 't')        { sh.onset = Shape::stop; sh.burstHz = 4200; sh.pitch = 1.08f; }        // Ta leads
    else if (c0 == 'k')        { sh.onset = Shape::stop; sh.burstHz = 1900; }
    else if (c0 == 'd')        { sh.onset = Shape::voicedStop; sh.burstHz = 3200; sh.pitch = 0.97f; }
    else if (c0 == 'g')        { sh.onset = Shape::voicedStop; sh.burstHz = 1700; sh.pitch = 0.97f; }
    else if (c0 == 'm' || c0 == 'n') { sh.onset = Shape::nasal; sh.pitch = 0.95f; }
    else if (c0 == 'j')        { sh.onset = Shape::affricate; sh.burstHz = 2800; }
    return sh;
}

// a resonator (two-pole band-pass, unity gain at the centre)
struct Reson
{
    float a1 = 0, a2 = 0, g = 0, y1 = 0, y2 = 0;
    void set (float hz, float bw, float sr)
    {
        const float r = std::exp (-3.14159265f * bw / sr), w = 6.2831853f * hz / sr;
        a1 = 2.0f * r * std::cos (w);
        a2 = -r * r;
        g = (1.0f - r) * std::sqrt (1.0f - 2.0f * r * std::cos (2.0f * w) + r * r);   // 1 at the centre, low or high
    }
    float process (float x)
    {
        const float y = g * x + a1 * y1 + a2 * y2;
        y2 = y1;
        y1 = y;
        return y;
    }
    void clear() { y1 = y2 = 0.0f; }
};

class Voice
{
public:
    void prepare (double sampleRate) { sr = (float) sampleRate; t = -1.0f; }
    bool busy() const { return pending || t >= 0.0f; }   // (a syllable waiting to start counts)

    // say a syllable `delaySamples` from now, lasting about `seconds` (the gap to the next stroke), at `level`
    void start (const char* syllable, int delaySamples, float seconds, float level)
    {
        sh = shapeOf (syllable);
        delay = std::max (0, delaySamples);
        len = std::clamp (seconds, 0.07f, 0.28f);
        amp = level;
        t = -1.0f;
        pending = true;
        for (auto* r : { &r1, &r2, &r3, &rb, &rn }) r->clear();
        phase = 0.0f;
    }

    // adds into out[0..n)
    void render (float* out, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            if (delay > 0) { --delay; continue; }
            if (pending) { pending = false; t = 0.0f; setFormants (sh.f1, sh.f2, sh.f3); rb.set (sh.burstHz, sh.burstHz * 0.5f, sr); rn.set (260.0f, 90.0f, sr); }
            if (t < 0.0f) return;
            out[i] += amp * sh.gain * 1.3f * sample();
            t += 1.0f / sr;
            if (t > len + 0.04f) { t = -1.0f; return; }
        }
    }

private:
    Shape sh;
    float sr = 48000.0f, t = -1.0f, len = 0.15f, amp = 0.5f, phase = 0.0f;
    int delay = 0;
    bool pending = false;
    uint32_t rng = 0x9e3779b9u;
    Reson r1, r2, r3, rb, rn;

    void setFormants (float f1, float f2, float f3)
    {
        r1.set (f1, 80.0f, sr);
        r2.set (f2, 110.0f, sr);
        r3.set (f3, 160.0f, sr);
    }
    float noise()
    {
        rng = rng * 1664525u + 1013904223u;
        return (float) (int32_t) rng * (1.0f / 2147483648.0f);
    }
    float sample()
    {
        // when the voice starts and how the consonant sounds
        float voiceOn = 0.012f, burstLen = 0.008f, burstAmp = 1.2f;
        switch (sh.onset)
        {
            case Shape::stop:       voiceOn = 0.016f; burstLen = 0.010f; burstAmp = 1.4f; break;
            case Shape::voicedStop: voiceOn = 0.004f; burstLen = 0.007f; burstAmp = 0.7f; break;
            case Shape::nasal:      voiceOn = 0.0f;   burstLen = 0.0f;   burstAmp = 0.0f; break;
            case Shape::aspirated:  voiceOn = 0.030f; burstLen = 0.030f; burstAmp = 0.9f; break;
            case Shape::affricate:  voiceOn = 0.020f; burstLen = 0.028f; burstAmp = 1.0f; break;
        }
        float y = 0.0f;
        if (t < burstLen)
        {
            const float e = sh.onset == Shape::stop ? std::exp (-t / 0.004f) : 1.0f - t / std::max (1.0e-4f, burstLen);
            y += burstAmp * e * rb.process (noise()) * 1.2f;
        }
        if (t >= voiceOn)
        {
            const float tv = t - voiceOn, body = len - voiceOn;
            // spoken pitch: a little fall over the syllable
            const float f0 = 150.0f * sh.pitch * (1.0f - 0.12f * std::min (1.0f, tv / std::max (0.03f, body)));
            phase += f0 / sr;
            if (phase >= 1.0f) phase -= 1.0f;
            // a glottal pulse: a quick open-close each period, plus breath
            const float pulse = phase < 0.4f ? std::sin (3.14159265f * phase / 0.4f) : 0.0f;
            float src = pulse * pulse - 0.25f + 0.08f * noise();
            if (sh.onset == Shape::aspirated && tv < 0.02f) src += 0.4f * noise();
            const float attack = std::min (1.0f, tv / 0.012f);
            const float fall = tv < body * 0.55f ? 1.0f : std::max (0.0f, 1.0f - (tv - body * 0.55f) / (body * 0.45f + 0.04f));
            float env = attack * fall;
            // the opening nasal (m, n) or the closing one (Thom): a low hum, the formants damped
            const bool inNasal = (sh.onset == Shape::nasal && tv < 0.045f) || (sh.closeNasal && tv > body * 0.6f);
            const float vowel = r1.process (src) * 1.0f + r2.process (src) * 0.55f + r3.process (src) * 0.25f;
            const float hum = rn.process (src) * 0.6f;
            y += env * (inNasal ? 0.25f * vowel + hum : vowel) * 2.2f;
        }
        return y;
    }
};

// ---- a recorded voice (the "Konnakol voice" pack): one take per syllable, and a louder one for accents
inline constexpr int kSyllables = 10;
inline const char* const kSyllableNames[kSyllables] { "Ta", "Ka", "Ki", "Di", "Mi", "Gi", "Na", "Thom", "Jo", "Nu" };
inline int syllableIndex (const char* s)
{
    if (s == nullptr) return -1;
    for (int i = 0; i < kSyllables; ++i)
    {
        const char* a = kSyllableNames[i];
        const char* b = s;
        while (*a != 0 && *b != 0 && ((*a | 0x20) == (*b | 0x20))) { ++a; ++b; }
        if (*a == 0 && *b == 0) return i;
    }
    return -1;
}
struct Take { std::vector<float> s; double rate = 48000.0; bool empty() const { return s.empty(); } };
struct Recorded { Take normal[kSyllables], loud[kSyllables]; };

// plays one recorded take: from its start, cut (with a short fade) when the next stroke comes
class TakeVoice
{
public:
    void prepare (double sampleRate) { sr = sampleRate; take = nullptr; }
    bool busy() const { return take != nullptr; }
    void start (const Take* t, int delaySamples, float seconds, float level)
    {
        take = t;
        pos = 0.0;
        delay = std::max (0, delaySamples);
        gain = level;
        step = t->rate / sr;
        // let it ring a little past the next stroke, but not over the one after
        stopAt = std::min ((double) t->s.size(), std::max (0.12, 1.6 * (double) seconds) * t->rate);
    }
    void render (float* out, int n)
    {
        if (take == nullptr) return;
        const auto& s = take->s;
        const double fade = 0.02 * take->rate;
        for (int i = 0; i < n; ++i)
        {
            if (delay > 0) { --delay; continue; }
            if (pos + 1.0 >= stopAt) { take = nullptr; return; }
            const size_t k = (size_t) pos;
            const float f = (float) (pos - (double) k);
            float v = s[k] + (s[k + 1] - s[k]) * f;
            if (pos > stopAt - fade) v *= (float) ((stopAt - pos) / fade);
            out[i] += gain * v;
            pos += step;
        }
    }

private:
    const Take* take = nullptr;
    double sr = 48000.0, pos = 0.0, step = 1.0, stopAt = 0.0;
    int delay = 0;
    float gain = 1.0f;
};

// a few voices, so a fast run of syllables doesn't cut each one off; a recorded take where the voice pack has one,
// else the synthesised syllable
class Speaker
{
public:
    void prepare (double sampleRate)
    {
        for (auto& v : voices) v.prepare (sampleRate);
        for (auto& v : takes) v.prepare (sampleRate);
    }
    // the recorded voice (message thread; the set must stay alive while it may play)
    void setRecorded (const Recorded* r) { recorded.store (r, std::memory_order_release); }
    bool hasRecorded() const { return recorded.load() != nullptr; }

    void say (const char* syllable, int delaySamples, float seconds, float level, bool accent = false)
    {
        if (const auto* r = recorded.load (std::memory_order_acquire); r != nullptr)
            if (const int i = syllableIndex (syllable); i >= 0)
            {
                const Take* t = accent && ! r->loud[i].empty() ? &r->loud[i] : ! r->normal[i].empty() ? &r->normal[i] : &r->loud[i];
                if (! t->empty())
                {
                    auto& v = takes[nextTake];
                    nextTake = (nextTake + 1) % kVoices;
                    v.start (t, delaySamples, seconds, level * 0.8f);
                    return;
                }
            }
        auto& v = voices[next];
        next = (next + 1) % kVoices;
        v.start (syllable, delaySamples, seconds, level);
    }
    void render (float* out, int n)
    {
        for (auto& v : voices) if (v.busy()) v.render (out, n);
        for (auto& v : takes) if (v.busy()) v.render (out, n);
    }

private:
    static constexpr int kVoices = 3;
    Voice voices[kVoices];
    TakeVoice takes[kVoices];
    int next = 0, nextTake = 0;
    std::atomic<const Recorded*> recorded { nullptr };
};
} // namespace konnakol

namespace konnakol
{
// where a syllable is drawn: 0 = Ta (the lead, on top), 1 = Ka / Ki / Gi (the k / g sounds), 2 = Di / Mi / Na /
// Thom / Jo / Nu (the low ones). The three rows let the eye tell them apart like a melody.
inline int rowOf (const char* s)
{
    if (s == nullptr || s[0] == 0) return 2;
    const char c0 = (char) (s[0] | 0x20), c1 = s[1] != 0 ? (char) (s[1] | 0x20) : 0;
    if (c0 == 't' && c1 != 'h') return 0;
    if (c0 == 'k' || c0 == 'g') return 1;
    return 2;
}
} // namespace konnakol
