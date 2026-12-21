#pragma once
// SynthForge engine: voices, envelopes, MIDI handling, effects. Plain C++, no JUCE.
// Real-time rules: render() and the note/controller calls never allocate, lock or log.
// prepare() allocates (reverb lines) and must be called off the audio thread or before playback.
#include "Models.h"
#include "Piano.h"
#include "Organ.h"
#include "Strings.h"
#include "Choir.h"
#include "Bass.h"
#include "Pad.h"
#include "Sampler.h"
#include <atomic>
#include <array>
#include <vector>

namespace synth
{
constexpr int kMaxVoices = 32;
constexpr int kChunk = 64;   // voices render in chunks of at most this many samples

// Output level per model: measured with tests/leveltest.cpp so every instrument plays at about the same loudness
inline float modelGain (int model)
{
    static const float g[kNumModels] { 0.35f, 0.79f, 1.05f, 0.8f, 0.53f, 0.2f, 1.0f };
    return (model >= 0 && model < kNumModels) ? g[model] : 1.0f;
}

// Knob -> seconds for the shared envelope
inline float attackSeconds (float a)  { return 0.001f + 4.0f * a * a * a; }
inline float releaseSeconds (float r) { return 0.03f + 6.0f * std::pow (r, 2.5f); }

struct Voice
{
    bool active = false, released = false, sustained = false;
    int note = -1, model = kPiano;
    uint64_t age = 0;
    float env = 0.0f, attackInc = 1.0f, releaseCoef = 0.999f;
    bool attacking = true;

    PianoVoice piano;
    OrganVoice organ;
    StringsVoice strings;
    ChoirVoice choir;
    BassVoice bass;
    PadVoice pad;
    SamplerVoice sampler;

    void start (int m, const NoteStart& s, float attackSec, uint64_t when)
    {
        active = true; released = false; sustained = false; attacking = true;
        note = s.note; model = m; age = when;
        env = 0.0f;
        attackInc = 1.0f / std::max (1.0f, attackSec * s.sr);
        switch (model)
        {
            case kPiano: piano.start (s); break;
            case kOrgan: organ.start (s); break;
            case kStrings: strings.start (s); break;
            case kChoir: choir.start (s); break;
            case kBass: bass.start (s); break;
            case kPad: pad.start (s); break;
            case kSampler: sampler.start (s); break;
            default: piano.start (s); break;
        }
    }

    // force = stop it whatever it is (all notes off, a re-struck key), not just a key coming up
    void release (float releaseSec, float sr, bool force = false)
    {
        released = true; sustained = false;
        attacking = false;   // let go during the attack: fade from here (still attacking, the two balanced out and the note hung on)
        if (model == kPiano && ! force)
        {
            // the piano's damper: none on the top keys (they ring out on their own), slower on heavy bass strings
            piano.release();
            releaseSec = piano.damperSeconds (releaseSec);
        }
        releaseCoef = t60Coef (releaseSec, sr);
    }

    // adds this voice into L/R
    void render (float* L, float* R, int n, const BlockCtx& c)
    {
        float vl[kChunk], vr[kChunk];
        bool alive = true;
        switch (model)
        {
            case kPiano: alive = piano.render (vl, vr, n, c); break;
            case kOrgan: alive = organ.render (vl, vr, n, c); break;
            case kStrings: alive = strings.render (vl, vr, n, c); break;
            case kChoir: alive = choir.render (vl, vr, n, c); break;
            case kBass: alive = bass.render (vl, vr, n, c); break;
            case kPad: alive = pad.render (vl, vr, n, c); break;
            case kSampler: alive = sampler.render (vl, vr, n, c); break;
            default: alive = piano.render (vl, vr, n, c); break;
        }
        const float g = modelGain (model);
        for (int i = 0; i < n; ++i)
        {
            if (attacking)
            {
                env += attackInc;
                if (env >= 1.0f) { env = 1.0f; attacking = false; }
            }
            if (released)
                env *= releaseCoef;
            L[i] += vl[i] * env * g;
            R[i] += vr[i] * env * g;
        }
        if (! alive || (released && env < 1.0e-4f))
            active = false;
    }
};

// Freeverb-style stereo reverb: 8 combs + 4 allpasses per side
class Reverb
{
public:
    void prepare (float sr)
    {
        static const int combs[8] { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
        static const int aps[4] { 556, 441, 341, 225 };
        const float scale = sr / 44100.0f;
        for (int ch = 0; ch < 2; ++ch)
        {
            const int spread = ch * 23;
            for (int i = 0; i < 8; ++i) comb[ch][i].init ((int) ((float) (combs[i] + spread) * scale));
            for (int i = 0; i < 4; ++i) ap[ch][i].init ((int) ((float) (aps[i] + spread) * scale));
        }
    }

    // amount 0..1: bigger room and more of it
    void process (float* L, float* R, int n, float amount)
    {
        if (amount <= 0.0005f && idle)
            return;
        const float fb = 0.70f + 0.27f * amount;
        const float wet = 1.4f * amount;
        float peak = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float in = (L[i] + R[i]) * 0.015f;
            float out[2] {};
            for (int ch = 0; ch < 2; ++ch)
            {
                for (auto& c : comb[ch]) out[ch] += c.tick (in, fb, 0.3f);
                for (auto& a : ap[ch])   out[ch] = a.tick (out[ch]);
            }
            L[i] += out[0] * wet;
            R[i] += out[1] * wet;
            peak = std::max (peak, std::fabs (out[0]) + std::fabs (out[1]));
        }
        idle = peak < 1.0e-6f;
    }

private:
    struct Comb
    {
        std::vector<float> buf; int pos = 0; float store = 0.0f;
        void init (int len) { buf.assign ((size_t) std::max (1, len), 0.0f); pos = 0; store = 0.0f; }
        float tick (float x, float fb, float damp)
        {
            const float y = buf[(size_t) pos];
            store = y * (1.0f - damp) + store * damp;
            buf[(size_t) pos] = x + store * fb;
            if (++pos >= (int) buf.size()) pos = 0;
            return y;
        }
    };
    struct Allpass
    {
        std::vector<float> buf; int pos = 0;
        void init (int len) { buf.assign ((size_t) std::max (1, len), 0.0f); pos = 0; }
        float tick (float x)
        {
            const float b = buf[(size_t) pos];
            buf[(size_t) pos] = x + b * 0.5f;
            if (++pos >= (int) buf.size()) pos = 0;
            return b - x;
        }
    };
    Comb comb[2][8];
    Allpass ap[2][4];
    bool idle = true;
};

class Engine
{
public:
    // ---- settings: set these before render() each block (audio thread) ----
    int model = kPiano;
    float knobs[kNumModels][kNumKnobs] {};   // each model keeps its own, so ringing notes keep their sound
    float attack = 0.0f, release = 0.2f;     // 0..1 knob positions
    float space = 0.2f;                      // reverb 0..1
    float volumeDb = 0.0f;
    float trimDb = 0.0f;                     // the sound's level trim (Packs.h)
    // Your Samples: set by the processor; it keeps every set alive while notes might still play it
    std::atomic<const SampleSet*> samples { nullptr };

    Engine()
    {
        for (int m = 0; m < kNumModels; ++m)
            for (int k = 0; k < kNumKnobs; ++k)
                knobs[m][k] = kModels[m].defaults[k];
    }

    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        reverb.prepare (sr);
        organBus.prepare (sr);
        allNotesOff (true);
        outGain = dbToGain (volumeDb + trimDb);
    }

    // Bass with Glide above 0 plays one note at a time: a new key slides the sounding note there, and letting go
    // slides back to the key still held (like a mono synth)
    bool mono() const { return model == kBass && knobs[kBass][5] > 0.02f; }

    // ---- MIDI ----
    void noteOn (int note, float velocity)
    {
        if (velocity <= 0.0f) { noteOff (note); return; }
        const int m = (model >= 0 && model < kNumModels) ? model : kPiano;
        if (mono())
        {
            holdKey (note);
            if (auto* v = monoVoice())
            {
                v->note = note;
                v->bass.glideTo (note, knobs[kBass], sr);
                return;
            }
        }
        // the same key again: let the old note ring out underneath (like a re-struck piano string)
        for (auto& v : voices)
            if (v.active && v.note == note && ! v.released)
                v.release (std::min (releaseSeconds (release), 0.6f), sr, true);

        auto& v = pickVoice();
        NoteStart s;
        s.note = note; s.velocity = std::clamp (velocity, 0.0f, 1.0f); s.sr = sr;
        s.seed = (uint32_t) (++counter * 2654435761u) ^ (uint32_t) note;
        s.knobs = knobs[m];
        s.samples = samples.load (std::memory_order_acquire);
        v.start (m, s, attackSeconds (attack), counter);
    }

    void noteOff (int note)
    {
        if (mono())
        {
            dropKey (note);
            auto* v = monoVoice();
            if (v != nullptr && v->note == note && numHeld > 0)
            {
                v->note = held[(size_t) numHeld - 1];
                v->bass.glideTo (v->note, knobs[kBass], sr);
                return;
            }
        }
        for (auto& v : voices)
            if (v.active && v.note == note && ! v.released && ! v.sustained)
            {
                if (sustainPedal) v.sustained = true;
                else              v.release (releaseSeconds (release), sr);
            }
    }

    void setSustain (bool down)
    {
        sustainPedal = down;
        if (! down)
            for (auto& v : voices)
                if (v.active && v.sustained)
                    v.release (releaseSeconds (release), sr);
    }

    void setPitchBend (float semitones) { pitchMul = std::exp2 (semitones / 12.0f); }
    void setModWheel (float m) { modWheel = clamp01 (m); }

    void allNotesOff (bool hard = false)
    {
        sustainPedal = false;
        numHeld = 0;
        for (auto& v : voices)
        {
            if (hard) v.active = false;
            else if (v.active) v.release (0.05f, sr, true);
        }
    }

    int activeVoices() const
    {
        int n = 0;
        for (const auto& v : voices) n += v.active ? 1 : 0;
        return n;
    }

    // ---- audio: overwrites L/R ----
    void render (float* L, float* R, int numSamples)
    {
        ScopedFlushDenormals noDenormals;
        for (int pos = 0; pos < numSamples; pos += kChunk)
        {
            const int n = std::min (kChunk, numSamples - pos);
            float* l = L + pos;
            float* r = R + pos;
            std::fill (l, l + n, 0.0f);
            std::fill (r, r + n, 0.0f);

            // organ notes go through the organ's own drive and rotor first
            float ol[kChunk] {}, orr[kChunk] {};
            bool anyOrgan = false;
            for (auto& v : voices)
                if (v.active)
                {
                    BlockCtx c;
                    c.sr = sr; c.pitchMul = pitchMul; c.mod = modWheel; c.knobs = knobs[v.model];
                    const bool isOrgan = v.model == kOrgan;
                    anyOrgan |= isOrgan;
                    v.render (isOrgan ? ol : l, isOrgan ? orr : r, n, c);
                }
            if (anyOrgan || organTail > 0)
            {
                organTail = anyOrgan ? (int) sr : organTail - n;   // let the rotor's delay line empty out
                organBus.process (ol, orr, n, knobs[kOrgan], modWheel);
                for (int i = 0; i < n; ++i) { l[i] += ol[i]; r[i] += orr[i]; }
            }

            reverb.process (l, r, n, clamp01 (space));

            // volume ramps across the chunk; a soft clip keeps chords from going over 0 dB harshly
            const float target = dbToGain (volumeDb + trimDb);
            const float step = (target - outGain) / (float) n;
            for (int i = 0; i < n; ++i)
            {
                outGain += step;
                l[i] = std::tanh (l[i] * outGain);
                r[i] = std::tanh (r[i] * outGain);
            }
        }
    }

private:
    // the held keys, newest last (mono bass)
    std::array<int, 16> held {};
    int numHeld = 0;
    void dropKey (int note)
    {
        int w = 0;
        for (int i = 0; i < numHeld; ++i)
            if (held[(size_t) i] != note) held[(size_t) w++] = held[(size_t) i];
        numHeld = w;
    }
    void holdKey (int note)
    {
        dropKey (note);
        if (numHeld == (int) held.size()) { std::copy (held.begin() + 1, held.end(), held.begin()); --numHeld; }
        held[(size_t) numHeld++] = note;
    }
    Voice* monoVoice()
    {
        for (auto& v : voices)
            if (v.active && v.model == kBass && ! v.released) return &v;
        return nullptr;
    }

    Voice& pickVoice()
    {
        Voice* best = nullptr;
        for (auto& v : voices)
            if (! v.active) return v;
        // a released note, the quietest first
        for (auto& v : voices)
            if (v.released && (best == nullptr || v.env < best->env)) best = &v;
        if (best != nullptr) return *best;
        // otherwise the oldest note
        best = &voices[0];
        for (auto& v : voices)
            if (v.age < best->age) best = &v;
        return *best;
    }

    std::array<Voice, kMaxVoices> voices;
    Reverb reverb;
    OrganBus organBus;
    int organTail = 0;
    float sr = 48000.0f, pitchMul = 1.0f, modWheel = 0.0f, outGain = 1.0f;
    bool sustainPedal = false;
    uint64_t counter = 0;
};
} // namespace synth
