#pragma once
#include "../../common/FloatCmp.h"
// PercForge drum engine: plain C++ (no JUCE dependency) so it can be tested on its own.
// Every pad runs the same "percussive shaper", so any pad can become a kick, snare, hat,
// cymbal, sub boom, bell, scrape, swell, scream or glitch just by turning knobs.
//
// Per voice:  tone osc (pitch sweep + FM + shape)  ┐
//             noise/metal/grain -> 2-pole bandpass ├─ mix -> LFO amp -> swell -> resonator
//             click                                ┘     -> fold -> drive -> crush -> pan
// Per pad:    channel strip (3-band EQ -> compressor), then the Space send, so the room hears the
//             compressed drum, like a send after the channel's dynamics on a mixing desk.
// Global:     dark FDN reverb ("Space") fed by each pad's send, then the glue compressor.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>
#include <memory>

namespace perc
{
constexpr int kNumPads = 32;
constexpr int kNumBasePads = 16;   // the original pads; 16..31 are articulations and extra cymbals (Sounds.h)
constexpr int kVoicesPerPad = 8;   // sampled cymbals ring 10 s or more and overlap
constexpr int kMaxModes = 32;
constexpr float kBodyGain = 0.5f;
constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

struct PadParams
{
    int   note          = 36;
    // Tone
    float pitch         = 60.0f;   // Hz (also tunes metal oscillators)
    float pitchEnv      = 24.0f;   // semitones; positive = falls to pitch, negative = rises to pitch
    float pitchDecay    = 40.0f;   // ms
    float shape         = 0.0f;    // sine -> squashed square
    float fmRatio       = 1.5f;    // modulator / carrier frequency
    float fmAmount      = 0.0f;
    float fmDecay       = 200.0f;  // ms
    float toneLevel     = 1.0f;
    float toneDecay     = 300.0f;  // ms to -60 dB
    // Noise
    float noiseLevel    = 0.0f;
    float noiseDecay    = 100.0f;
    float metal         = 0.0f;    // white noise -> metallic oscillators
    float grain         = 0.0f;    // continuous -> sparse crackle
    float filterFreq    = 5000.0f;
    float filterQ       = 0.8f;
    float filterEnv     = 0.0f;    // octaves of filter sweep (+ = starts brighter)
    float filterEnvTime = 100.0f;  // ms
    // Motion
    float lfoRate       = 5.0f;    // Hz
    float lfoPitch      = 0.0f;    // semitones
    float lfoAmp        = 0.0f;    // tremolo depth
    float lfoFilter     = 0.0f;    // octaves
    int   repeats       = 0;       // re-hits after the first (flam, clap, heartbeat, rattle)
    float repeatGap     = 30.0f;   // ms
    float chaos         = 0.0f;    // random variation per hit
    // Resonator
    float resPitch      = 200.0f;  // Hz
    float resFeedback   = 0.6f;
    float resMix        = 0.0f;
    // Character
    float click         = 0.0f;
    float attack        = 0.0f;    // ms, swell-in (decays wait until the swell finishes)
    float drive         = 0.2f;
    float fold          = 0.0f;    // wavefolder
    float crush         = 0.0f;
    // Output
    float level         = 0.0f;    // dB
    float pan           = 0.0f;
    float space         = 0.0f;    // reverb send
    float velSens       = 0.7f;
    int   choke         = 0;
    // Your own samples
    float sampleLevel   = 1.0f;
    float synthLevel    = 1.0f;    // blend: turn to 0 for pure sample
    float sampleTune    = 0.0f;    // semitones
    float sampleStart   = 0.0f;    // 0..0.9 of the file
    float sampleLength  = 10000.0f;// ms fade-out (max = play whole file)
    int   reverse       = 0;
    // Acoustic body (modal physical model)
    float bodyLevel     = 0.0f;
    int   material      = 0;       // 0 membrane (drum head), 1 wood/bar, 2 plate (cymbal), 3 bell
    float bodyTune      = 100.0f;  // Hz, fundamental
    float bodyDecay     = 400.0f;  // ms, of the fundamental
    float bodyDamp      = 0.6f;    // higher partials die faster
    float strike        = 0.3f;    // 0 = centre (round, boomy) .. 1 = edge (bright, overtone-rich)
    float hardness      = 0.5f;    // soft mallet / brush .. hard stick
    float wires         = 0.0f;    // snare wires buzzing with the head
    float pedal         = 0.0f;    // how much the hi-hat pedal (CC4) shortens this pad
    float velTone       = 0.5f;    // how much harder hits get brighter and bend up
    // Channel strip (defaults change nothing, so old sessions sound the same)
    float eqLow         = 0.0f;    // dB, shelf at 100 Hz
    float eqMidFreq     = 1000.0f; // Hz
    float eqMid         = 0.0f;    // dB, bell
    float eqHigh        = 0.0f;    // dB, shelf at 8 kHz
    float compThresh    = 0.0f;    // dB
    float compRatio     = 1.0f;    // 1 = off
    float compAttack    = 10.0f;   // ms
    float compRelease   = 150.0f;  // ms
    float compMakeup    = 0.0f;    // dB
    int   bus           = 0;       // group bus: 0 kick, 1 snare, 2 toms, 3 hats, 4 cymbals, 5 perc
    // Drum shape (defaults change nothing)
    float sampleHold    = 0.0f;    // ms the sample plays at full level before Length's fade starts
    float lowCut        = 20.0f;   // Hz, 12 dB/oct; 20 = off
    float highCut       = 20000.0f;// Hz, 12 dB/oct; 20000 = off
    float punch         = 0.0f;    // -1..1 transient shaper: louder / softer attack
    float sustain       = 0.0f;    // -1..1 transient shaper: longer / shorter ring
    // Mic levels for Full packs (dB; -40 = off): close mics, overheads, room
    float micClose      = 0.0f;
    float micOH         = 0.0f;
    float micRoom       = 0.0f;
    float width         = 1.0f;   // a stereo hit's width: 0 = mono, 1 = as recorded, 2 = wider
    // what comes in as MIDI for this drum (e-drums, MIDI items; not the Grooves page): velocity x scale % + offset
    int   inVelScale    = 100;
    int   inVelOffset   = 0;
};

// ---------------------------------------------------------------- group busses
constexpr int kNumBuses = 6;

// A plugin loaded on a group bus (the processor hosts it; the engine only calls it). It runs after the bus's own EQ
// and compressor, before its level, pan and room send.
struct BusInsert
{
    virtual ~BusInsert() = default;
    virtual bool inUse() const = 0;                          // loaded and on: the bus keeps running even when silent
    virtual bool processInsert (float* L, float* R, int n) = 0;   // false = passed straight through this time
};
// Hosted plugins can delay their bus (lookahead): every other path is delayed to match, up to this many samples
constexpr int kMaxBusDelay = 1 << 15;
inline const char* busName (int b)
{
    static const char* n[kNumBuses] { "Kick", "Snare", "Toms", "Hats", "Cymbals", "Perc" };
    return n[std::clamp (b, 0, kNumBuses - 1)];
}
// which bus a pad starts on (pad numbers as in Sounds.h)
inline int defaultBus (int pad)
{
    switch (pad)
    {
        case 0: case 29:                                          return 0;
        case 1: case 2: case 3:                                   return 1;
        case 7: case 8: case 9: case 16: case 17: case 18: case 30: case 31: return 2;
        case 4: case 5: case 6: case 19: case 20:                 return 3;
        case 27: case 28:                                         return 5;
        default:                                                  return 4;
    }
}
struct BusParams
{
    float eqLow = 0, eqMidFreq = 1000, eqMid = 0, eqHigh = 0;
    float compThresh = 0, compRatio = 1, compAttack = 10, compRelease = 150, compMakeup = 0;
    float level = 0, pan = 0, room = 0;   // dB, -1..1, send to the Space
};

inline const char* materialName (int m)
{
    static const char* n[4] { "Drum Head", "Wood", "Cymbal", "Bell" };
    return n[std::clamp (m, 0, 3)];
}

// Mode frequency ratios for each material
struct ModeTable { int count; float ratio[kMaxModes]; bool central[kMaxModes]; };
inline const ModeTable& modeTable (int material)
{
    static const ModeTable membrane { 16,
        { 1.0f, 1.594f, 2.136f, 2.296f, 2.653f, 2.918f, 3.156f, 3.501f, 3.600f, 3.652f, 4.060f, 4.154f, 4.601f, 4.832f, 4.903f, 5.131f },
        { true, false, false, true, false, false, false, false, true, false, false, false, false, false, true, false } };
    static const ModeTable wood { 7,
        { 1.0f, 2.756f, 3.93f, 5.404f, 8.933f, 13.344f, 18.64f }, { true, true, true, true, true, true, true } };
    static const ModeTable bell { 12,
        { 0.5f, 1.0f, 1.183f, 1.506f, 2.0f, 2.514f, 2.662f, 3.011f, 4.166f, 5.433f, 6.796f, 8.215f },
        { true, true, true, true, true, true, true, true, true, true, true, true } };
    static const ModeTable plate = []
    {
        ModeTable t { kMaxModes, {}, {} };
        uint32_t h = 0x2545F491u;
        for (int i = 0; i < kMaxModes; ++i)
        {
            h ^= h << 13; h ^= h >> 17; h ^= h << 5;
            const float jitter = 1.0f + 0.09f * ((float) (h & 0xffff) / 65535.0f - 0.5f);
            t.ratio[i] = std::exp (std::log (52.0f) * (float) i / (float) (kMaxModes - 1)) * jitter;
            t.central[i] = true;
        }
        t.ratio[0] = 1.0f;
        return t;
    }();
    switch (material)
    {
        case 1:  return wood;
        case 2:  return plate;
        case 3:  return bell;
        default: return membrane;
    }
}

// A loaded audio file (mono-summed), owned outside the audio thread
struct Sample
{
    std::vector<float> data;
    double sampleRate = 44100.0;
    std::vector<float> side;  // stereo samples: (L - R) / 2; 'data' then holds (L + R) / 2. Empty = mono
    // Full packs: the hit's mic groups kept apart (close, overheads, room), each mid + side, all the same length.
    // Then 'data' / 'side' are unused; the voice mixes the mics with the pad's and the kit's mic levels.
    struct Mic { std::vector<float> data, side; };
    std::array<Mic, 3> mics;
    bool multiMic = false;
    // the recording's own peak (max |L|, |R|, all mics summed) when the pack lists it: Ogg packs smear the sharpest
    // peaks a little, so kits are levelled by the original recording's peak and sound the same as from FLAC
    float sourcePeak = 0.0f;
    size_t length() const
    {
        if (! multiMic) return data.size();
        for (const auto& m : mics) if (! m.data.empty()) return m.data.size();
        return 0;
    }
    float recVel = -1.0f;     // 1..127 when cut from a multi-hit take: the velocity it was played at
    float spanDb = 0.0f;      // loudness range of its take (for gain fine-tuning between recorded hits)
};

// Expression buckets, chosen by velocity: Ghost, Soft, Hard, Accent
constexpr int kNumBuckets = 4;
inline const char* bucketName (int b)
{
    static const char* n[kNumBuckets] { "Ghost", "Soft", "Hard", "Accent" };
    return n[b];
}
inline int bucketForVelocity (float vel01)
{
    const int v = (int) std::lround (vel01 * 127.0f);
    return v <= 40 ? 0 : v <= 80 ? 1 : v <= 110 ? 2 : 3;
}

struct SampleSet
{
    std::array<std::vector<std::shared_ptr<const Sample>>, kNumBuckets> buckets;
    bool empty() const
    {
        for (auto& b : buckets) if (! b.empty()) return false;
        return true;
    }
};

inline float decayCoef (float ms, double sr)
{
    const double samples = std::max (1.0, (double) ms * 0.001 * sr);
    return (float) std::exp (std::log (0.001) / samples); // -60 dB after 'ms'
}

class Voice
{
public:
    bool active = false;
    uint32_t sampleGen = 0;   // which published sample set of its pad the sample came from (see Engine::setGen)
    bool playsSample() const { return sample != nullptr; }

    void trigger (const PadParams& p, float velocity, double sampleRate, uint32_t seed, const Sample* smp = nullptr, float pedalClosed = 0.0f,
                  float sampleGainIn = 1.0f, const float* kitMicDb = nullptr)
    {
        sampleGain = sampleGainIn;
        {
            const float padDb[3] { p.micClose, p.micOH, p.micRoom };
            for (int m = 0; m < 3; ++m)
                micGain[m] = padDb[m] <= -39.9f ? 0.0f : std::pow (10.0f, (padDb[m] + (kitMicDb != nullptr ? kitMicDb[m] : 0.0f)) / 20.0f);
        }
        sr = sampleRate;
        invSr = (float) (1.0 / sampleRate);
        rng = seed | 1u;
        prm = p;
        active = true;
        choking = false;
        chokeGain = 1.0f;
        chokeMs = 15.0f;
        duckGain = duckTarget = 1.0f;
        strokeTone = 0.0f; toneLp = 0.0f; spotOn = false;
        phase = modPhase = lfoPhase = 0.0f;
        for (auto& m : metalPhase) m = 0.0f;
        ic1 = ic2 = jc1 = jc2 = 0.0f;
        crushCount = 0;
        held = 0.0f;
        coefCountdown = 0;
        std::fill (resBuf.begin(), resBuf.end(), 0.0f);
        resWrite = 0;
        resLp = resPeak = 0.0f;

        // --- chaos: random variation per hit ---
        const float c = p.chaos;
        chaosSemis   = c * 5.0f * bipolar();
        chaosFilter  = std::exp2 (c * 1.2f * bipolar());
        chaosDecay   = 1.0f + c * 0.45f * bipolar();
        chaosLevel   = 1.0f - c * 0.35f * uniform();
        const float chaosRes = std::exp2 (c * 0.4f * bipolar());
        // hi-hat pedal: closing the pedal shortens every decay of this pad
        chaosDecay *= 1.0f - std::clamp (pedalClosed * p.pedal, 0.0f, 1.0f) * 0.93f;

        baseHz   = p.pitch * std::exp2 (chaosSemis / 12.0f);
        pAmt     = p.pitchEnv;
        pCoef    = decayCoef (p.pitchDecay * chaosDecay, sr);
        fmIndex  = p.fmAmount * 6.0f;
        fmRatio  = p.fmRatio;
        fmCoef   = decayCoef (p.fmDecay * chaosDecay, sr);
        toneLvl  = p.toneLevel;
        toneCoef = decayCoef (p.toneDecay * chaosDecay, sr);

        noiseLvl  = p.noiseLevel;
        noiseCoef = decayCoef (p.noiseDecay * chaosDecay, sr);
        grainDensity = 1.0f - p.grain * 0.997f;
        grainGain = std::min (6.0f, 1.0f / std::sqrt (grainDensity));
        fEnvAmt   = p.filterEnv;
        fEnvCoef  = decayCoef (p.filterEnvTime, sr);

        clickLvl  = p.click;
        clickCoef = decayCoef (6.0f, sr);

        static const float ratios[6] { 205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f };
        for (int i = 0; i < 6; ++i)
            metalInc[i] = ratios[i] * (baseHz / 400.0f) * invSr;

        lfoInc = p.lfoRate * invSr;
        lfoOn  = p.lfoPitch > 0.0f || p.lfoAmp > 0.0f || p.lfoFilter > 0.0f;

        resDelay = std::clamp ((float) sr / (p.resPitch * chaosRes), 2.0f, (float) (kResBuf - 4));
        resFb    = std::clamp (p.resFeedback, 0.0f, 0.985f);
        resNorm  = std::sqrt (1.0f - resFb * 0.97f);

        swellInc  = p.attack < 0.05f ? 1.0f : invSr / (p.attack * 0.001f);
        swell     = swellInc >= 1.0f ? 1.0f : 0.0f;
        swellDone = swell >= 1.0f;

        shapeK    = 0.01f + p.shape * 10.0f;
        shapeNorm = 1.0f / std::tanh (shapeK);
        foldGain  = 1.5f + p.fold * 6.0f;
        driveGain = 1.0f + p.drive * 8.0f;
        driveNorm = 1.0f / std::tanh (driveGain);
        crushOn     = p.crush > 0.001f;
        crushHold   = 1 + (int) (p.crush * p.crush * 24.0f);
        crushLevels = std::pow (2.0f, 16.0f - p.crush * 13.0f);

        const float vel = std::clamp (velocity, 0.0f, 1.0f);
        velBright = std::exp2 ((vel - 1.0f) * p.velSens * 1.5f);  // softer hits are darker
        const float velGain = (1.0f - p.velSens) + p.velSens * std::pow (vel, 1.5f);
        const float gain = velGain * chaosLevel * std::pow (10.0f, p.level / 20.0f);
        const float angle = (std::clamp (p.pan, -1.0f, 1.0f) + 1.0f) * kPi * 0.25f;
        gainS = gain * std::clamp (p.width, 0.0f, 2.0f);   // a stereo sample's width rides on top of the pan
        gainL = gain * std::cos (angle) * 1.41421356f;
        gainR = gain * std::sin (angle) * 1.41421356f;
        sendAmt = p.space;

        sample = (smp != nullptr && smp->length() > 1) ? smp : nullptr;
        if (sample != nullptr)
        {
            sampleInc = (float) (sample->sampleRate / sr) * std::exp2 ((p.sampleTune + chaosSemis) / 12.0f);
            sampleCoef = p.sampleLength >= 9990.0f ? 1.0f : decayCoef (p.sampleLength * chaosDecay, sr);
        }
        // no recording on this pad: the generated sound is all there is (a pad left at "sample only" after its
        // samples went away would be silent)
        synthLvl = sample != nullptr ? p.synthLevel : 1.0f;
        // a recording played as it is: no drive colouring at all (and the stereo width stays exact)
        cleanSample = synthLvl < 0.001f && p.drive < 0.001f && p.fold <= 0.0f && p.crush <= 0.0f;

        // --- acoustic body: modal resonators excited by a stick/mallet burst ---
        numModes = 0;
        bodyLvl = p.bodyLevel;
        bodyPeak = 0.0f;
        wireFollow = 0.0f;
        wireHp = 0.0f; wirePrev = 0.0f;
        if (bodyLvl > 0.0f)
        {
            const auto& tab = modeTable (p.material);
            const float tune = p.bodyTune * std::exp2 (chaosSemis / 12.0f);
            float norm = 0.0f;
            for (int m = 0; m < tab.count; ++m)
            {
                const float f = tune * tab.ratio[m];
                if (f >= 0.42f * (float) sr) continue;
                // strike position: centre favours the fundamental and the round (central) modes
                float tilt = std::pow ((float) m + 1.0f, -(1.5f - p.strike * 1.35f));
                if (p.material == 2)
                {
                    // cymbals: energy sits in the upper partials; edge hits push it higher and wider
                    const float centre = std::log (5.0f + p.strike * 14.0f);
                    const float d = (std::log (tab.ratio[m]) - centre) / 0.95f;
                    tilt = std::exp (-0.5f * d * d) + (m == 0 ? 0.12f : 0.0f);
                }
                const float centralGain = tab.central[m] ? 1.0f : 0.08f + p.strike * 0.92f;
                const float amp = tilt * centralGain * (1.0f + 0.12f * bipolar());   // every hit slightly different
                const float decayMs = p.bodyDecay * chaosDecay * std::pow (tab.ratio[m], -p.bodyDamp * 1.4f);
                const int mode = numModes++;
                modeF[mode] = f;
                modeR[mode] = std::exp (std::log (0.001f) / std::max (8.0f, decayMs * 0.001f * (float) sr));
                const float w = kTwoPi * f * invSr;
                modeA1[mode] = 2.0f * modeR[mode] * std::cos (w);
                modeA2[mode] = modeR[mode] * modeR[mode];
                modeB[mode] = amp * std::sin (w);
                modeY1[mode] = modeY2[mode] = 0.0f;
                norm += amp * amp;
            }
            bodyNorm = norm > 0.0f ? 1.0f / std::sqrt (norm) : 1.0f;

            // velocity -> tone: harder = brighter exciter + tension pitch bend
            const float toneVel = std::exp2 ((vel - 1.0f) * p.velTone * 2.5f);
            const float hard = std::clamp (p.hardness, 0.0f, 1.0f);
            const float soft = 1.0f - hard;
            excLen   = std::max (1, (int) ((0.05f + soft * soft * 5.0f) * 0.001f * (float) sr));   // contact time
            const float excCut = std::min (0.45f * (float) sr, 350.0f * std::exp2 (hard * 5.6f) * toneVel);
            excCoef  = 1.0f - std::exp (-kTwoPi * excCut * invSr);
            excGain  = 1.0f;
            excNoise = 0.02f + 0.06f * hard;
            tension  = p.velTone * vel * vel * 1.2f;   // semitones
            tensionCoef = decayCoef (60.0f, sr);
            wireGain = p.wires * (0.6f + 0.6f * toneVel);
        }

        repeatsLeft = p.repeats;
        repeatGain  = 1.0f;
        repeatCounter = nextGap();
        restartEnvelopes();

        samplesLeft = (int) (20.0 * sr); // hard safety cap
    }

    // fades the hit out: 15 ms = grabbed; longer = a hi-hat closing, or an old cymbal tail making room for new ones
    void choke (float ms = 15.0f)
    {
        if (choking) { chokeMs = std::min (chokeMs, ms); return; }
        choking = true;
        chokeMs = ms;
    }
    // a new stroke on the same cymbal: the plate is already moving, so this tail sinks a little under the new hit
    void duck (float amount) { duckTarget *= amount; }
    float duckLevel() const { return duckTarget; }
    // each stroke lands a little differently: tone -1 (darker) .. 1 (brighter), and a slightly different place
    void setStroke (float tone, float pan)
    {
        strokeTone = std::clamp (tone, -1.0f, 1.0f);
        const float a = std::clamp (pan, -0.2f, 0.2f);
        gainL *= 1.0f - a;
        gainR *= 1.0f + a;
    }

    // where on the cymbal this stroke lands, beyond the spot the sample was recorded at: spot -1 (toward the bell)
    // .. 1 (toward the edge), amount 0..1, wobble = how much the plate swings afterwards (0..1), rnd = random bits.
    // A strike excites the plate's modes by how far it is from their nodal rings, so moving the spot reshapes a set
    // of narrow peaks and dips: a short comb (0.1..0.5 ms) of this stroke's own spacing. Nearer the edge more low
    // wash, nearer the bell thinner. The plate then wobbles on its stand (3..6 Hz, dying in about a second), sweeping
    // the comb slowly as it moves against the mics: the slow whoosh of a real crash.
    void setSpot (float spot, float amount, float wobble, uint32_t rnd)
    {
        if (amount <= 0.0f) return;
        auto next = [&rnd]
        {
            rnd = rnd * 1664525u + 1013904223u;
            return (float) ((rnd >> 8) & 0xffff) / 65536.0f;
        };
        spotOn = true;
        spotDelay0 = (float) sr * (0.0001f + 0.0004f * next());
        spotGain = std::clamp (spot, -1.0f, 1.0f) * 0.45f * amount;
        if (next() < 0.5f) spotGain = -spotGain;   // dips or peaks at this spacing: which modes this spot favours
        spotLow = std::clamp (spot, -1.0f, 1.0f) * 0.4f * amount;
        spotWobble = std::clamp (wobble, 0.0f, 1.0f) * 0.6f * amount;
        spotWobblePhase = 6.2831853f * next();
        spotWobbleInc = 6.2831853f * (3.0f + 3.0f * next()) / (float) sr;
        spotWobbleDecay = (float) std::exp (-1.0 / (1.1 * sr));
        spotLp = 0.0f;
        spotPos = 0;
        std::fill (std::begin (spotBuf), std::end (spotBuf), 0.0f);
        // the comb adds 1 + g^2 of power on average: keep the stroke's level
        spotNorm = 1.0f / std::sqrt (1.0f + spotGain * spotGain);
    }

    void render (float* L, float* R, float* sendL, float* sendR, int n)
    {
        const float spotLpCoef = 1.0f - std::exp (-2.0f * kPi * 900.0f / (float) sr);
        const float chokeCoef = decayCoef (chokeMs, sr);
        const float duckCoef = 1.0f - std::exp (-1.0f / (0.012f * (float) sr));   // ~12 ms glide
        const float strokeLpCoef = 1.0f - std::exp (-2.0f * kPi * 3500.0f / (float) sr);
        for (int i = 0; i < n && active; ++i)
        {
            // --- repeats ---
            if (repeatsLeft > 0 && --repeatCounter <= 0)
            {
                restartEnvelopes();
                --repeatsLeft;
                repeatGain *= 0.82f * (1.0f - prm.chaos * 0.3f * uniform());
                repeatCounter = nextGap();
            }

            // --- LFO ---
            float lfo = 0.0f;
            if (lfoOn)
            {
                lfo = std::sin (kTwoPi * lfoPhase);
                lfoPhase += lfoInc;
                if (lfoPhase >= 1.0f) lfoPhase -= 1.0f;
            }

            // --- tone: pitch sweep + phase-modulation FM + shaper ---
            float tone = 0.0f;
            if (toneLvl > 0.0f)
            {
                const float semis = pAmt * pEnv + lfo * prm.lfoPitch;
                const float f = baseHz * std::exp2 (semis / 12.0f);
                phase += f * invSr;
                if (phase >= 1.0f) phase -= std::floor (phase);
                float pm = 0.0f;
                if (fmIndex > 0.0f)
                {
                    modPhase += f * fmRatio * invSr;
                    if (modPhase >= 1.0f) modPhase -= std::floor (modPhase);
                    pm = fmIndex * fmEnv * std::sin (kTwoPi * modPhase) / kTwoPi;
                }
                const float s = std::sin (kTwoPi * (phase + pm));
                tone = std::tanh (shapeK * s) * shapeNorm;
            }
            pEnv *= pCoef;

            // --- noise source: white / crackle / metal ---
            const float white = nextNoise();
            float src = white;
            if (grainDensity < 0.999f)
                src = uniform() < grainDensity ? white * grainGain : 0.0f;
            if (prm.metal > 0.0f)
            {
                float metalSum = 0.0f;
                for (int m = 0; m < 6; ++m)
                {
                    metalPhase[m] += metalInc[m];
                    if (metalPhase[m] >= 1.0f) metalPhase[m] -= 1.0f;
                    metalSum += metalPhase[m] < 0.5f ? 1.0f : -1.0f;
                }
                src = (1.0f - prm.metal) * src + prm.metal * metalSum * (1.0f / 6.0f);
            }

            // --- 2-pole bandpass (x2) with envelope + LFO sweep ---
            float filtered = 0.0f;
            if (noiseLvl > 0.0f)
            {
                if (--coefCountdown <= 0)
                {
                    float fc = prm.filterFreq * chaosFilter * velBright
                             * std::exp2 (fEnvAmt * fEnv + lfo * prm.lfoFilter);
                    fc = std::clamp (fc, 20.0f, 0.45f * (float) sr);
                    const float g = std::tan (kPi * fc * invSr);
                    k  = 1.0f / std::max (0.1f, prm.filterQ);
                    a1 = 1.0f / (1.0f + g * (g + k));
                    a2 = g * a1;
                    a3 = g * a2;
                    coefCountdown = 16;
                }
                const float v3 = src - ic2;
                const float v1 = a1 * ic1 + a2 * v3;
                const float v2 = ic2 + a2 * ic1 + a3 * v3;
                ic1 = 2.0f * v1 - ic1;
                ic2 = 2.0f * v2 - ic2;
                const float w0 = v1 * k;
                const float w3 = w0 - jc2;
                const float w1 = a1 * jc1 + a2 * w3;
                const float w2 = jc2 + a2 * jc1 + a3 * w3;
                jc1 = 2.0f * w1 - jc1;
                jc2 = 2.0f * w2 - jc2;
                filtered = w1 * k * 2.0f;
            }

            const float smp = nextSample (lfo);

            // --- acoustic body ---
            float body = 0.0f;
            if (numModes > 0)
            {
                float e = 0.0f;
                if (excPos < excLen)
                {
                    // contact pulse: half-sine with unit area (longer = softer stick/mallet),
                    // plus a little high-passed texture so no two hits are identical
                    const float ph = ((float) excPos + 0.5f) / (float) excLen;
                    const float pulse = std::sin (kPi * ph) * kPi / (2.0f * (float) excLen);
                    const float tex = (white - excPrevWhite) * excNoise * (1.0f - ph);
                    excPrevWhite = white;
                    e = (pulse + tex) * excGain;
                    ++excPos;
                }
                excLp1 += (e - excLp1) * excCoef;
                excLp2 += (excLp1 - excLp2) * excCoef;
                const float ex = excLp2 * repeatGain;

                if (--modeCountdown <= 0)
                {
                    const float semis = pAmt * pEnv * 0.5f + tension * tEnv;
                    if (std::abs (semis - lastModeSemis) > 0.005f)
                    {
                        const float mul = std::exp2 (semis / 12.0f);
                        for (int m = 0; m < numModes; ++m)
                        {
                            const float w = std::min (kPi * 0.9f, kTwoPi * modeF[m] * mul * invSr);
                            modeA1[m] = 2.0f * modeR[m] * std::cos (w);
                        }
                        lastModeSemis = semis;
                    }
                    modeCountdown = 32;
                }
                tEnv *= tensionCoef;

                for (int m = 0; m < numModes; ++m)
                {
                    const float y = modeB[m] * ex + modeA1[m] * modeY1[m] - modeA2[m] * modeY2[m];
                    modeY2[m] = modeY1[m];
                    modeY1[m] = y;
                    body += y;
                }
                body *= bodyNorm * kBodyGain;
                bodyPeak = std::max (std::abs (body), bodyPeak * 0.9995f);

                // snare wires: high noise whose loudness follows the head's motion
                if (wireGain > 0.0f)
                {
                    const float a = std::abs (body);
                    wireFollow += (a - wireFollow) * (a > wireFollow ? 0.08f : 0.0012f);
                    wireHp = 0.82f * (wireHp + white - wirePrev);
                    wirePrev = white;
                    body += wireHp * wireFollow * wireGain * 1.2f;
                }
            }
            float x = ((tone * toneAmp * toneLvl + filtered * noiseEnv * noiseLvl + body * bodyLvl) * synthLvl
                       + smp * sampleEnv * prm.sampleLevel * sampleGain) * repeatGain
                    + white * clickEnv * clickLvl * synthLvl;

            // --- envelopes (amp decays wait for the swell to finish) ---
            clickEnv *= clickCoef;
            if (swellDone)
            {
                toneAmp  *= toneCoef;
                noiseEnv *= noiseCoef;
                fmEnv    *= fmCoef;
                fEnv     *= fEnvCoef;
                if (holdLeft > 0) --holdLeft;
                else              sampleEnv *= sampleCoef;
            }
            else
            {
                swell += swellInc;
                if (swell >= 1.0f) { swell = 1.0f; swellDone = true; }
                x *= swell * swell * swell;
            }

            if (lfoOn && prm.lfoAmp > 0.0f)
                x *= 1.0f - prm.lfoAmp * 0.5f * (1.0f - lfo);

            // --- resonator (tuned comb with damping) ---
            if (prm.resMix > 0.0f)
            {
                float rp = (float) resWrite - resDelay;
                if (rp < 0.0f) rp += (float) kResBuf;
                const int i0 = (int) rp;
                const float fr = rp - (float) i0;
                const int i1 = (i0 + 1) & (kResBuf - 1);
                const float d = resBuf[(size_t) i0] * (1.0f - fr) + resBuf[(size_t) i1] * fr;
                resLp += (d - resLp) * 0.55f;
                const float y = x + resFb * resLp;
                resBuf[(size_t) resWrite] = y;
                resWrite = (resWrite + 1) & (kResBuf - 1);
                resPeak = std::max (std::abs (y), resPeak * 0.9995f);
                x = x * (1.0f - prm.resMix) + y * prm.resMix * resNorm;
            }

            // --- wavefolder, drive, crush ---
            if (prm.fold > 0.0f)
                x = x * (1.0f - prm.fold) + prm.fold * std::sin (x * foldGain);
            if (! cleanSample)
                x = std::tanh (x * driveGain) * driveNorm;
            if (crushOn)
            {
                if (crushCount-- <= 0)
                {
                    held = std::round (x * crushLevels) / crushLevels;
                    crushCount = crushHold - 1;
                }
                x = held;
            }

            if (choking)
                chokeGain *= chokeCoef;
            duckGain += (duckTarget - duckGain) * duckCoef;
            if (! fcmp::isZero (strokeTone))
            {
                // tilt around 3.5 kHz: the highs of this stroke up to +3.5 dB or down to -6 dB
                toneLp += (x - toneLp) * strokeLpCoef;
                x = toneLp + (x - toneLp) * (1.0f + strokeTone * 0.5f);
            }
            if (spotOn)
            {
                spotBuf[spotPos] = x;
                const float d = std::min (spotDelay0 * (1.0f + spotWobble * std::sin (spotWobblePhase)), (float) (kSpotBuf - 2));
                spotWobblePhase += spotWobbleInc;
                if (spotWobblePhase > 6.2831853f) spotWobblePhase -= 6.2831853f;
                spotWobble *= spotWobbleDecay;
                const int di = (int) d;
                const float fr = d - (float) di;
                const float a = spotBuf[(spotPos - di) & (kSpotBuf - 1)], b = spotBuf[(spotPos - di - 1) & (kSpotBuf - 1)];
                spotPos = (spotPos + 1) & (kSpotBuf - 1);
                spotLp += (x - spotLp) * spotLpCoef;
                x = (x + spotGain * (a + (b - a) * fr)) * spotNorm + spotLow * spotLp;
            }
            const float out = x * chokeGain * duckGain;
            float l = out * gainL, r = out * gainR;
            if (! fcmp::isZero (sideNow))
            {
                const float sd = sideNow * sampleEnv * prm.sampleLevel * sampleGain * repeatGain * chokeGain * duckGain * gainS;
                l += sd; r -= sd;
            }
            L[i] += l;
            R[i] += r;
            if (sendAmt > 0.0f && sendL != nullptr)
            {
                sendL[i] += l * sendAmt;
                sendR[i] += r * sendAmt;
            }

            const bool sampleSilent = sample == nullptr || ! samplePlaying || sampleEnv < 1e-4f;
            const bool bodySilent = numModes == 0 || (excPos >= excLen && bodyPeak < 1e-4f);
            const bool silent = swellDone && repeatsLeft == 0 && sampleSilent && bodySilent
                             && toneAmp * toneLvl * synthLvl < 1e-4f
                             && noiseEnv * noiseLvl * synthLvl < 1e-4f
                             && clickEnv * clickLvl * synthLvl < 1e-4f
                             && (prm.resMix <= 0.0f || resPeak < 1e-4f);
            if (silent || chokeGain * duckGain < 1e-4f || --samplesLeft <= 0)
                active = false;
        }
    }

private:
    static constexpr int kResBuf = 8192; // power of two; enough for 30 Hz at 192 kHz

    void restartEnvelopes()
    {
        toneAmp = noiseEnv = clickEnv = pEnv = fmEnv = fEnv = 1.0f;
        excPos = 0;
        excLp1 = excLp2 = 0.0f;
        tEnv = 1.0f;
        if (sample != nullptr)
        {
            const double len = (double) sample->length();
            const double start = std::clamp ((double) prm.sampleStart, 0.0, 0.95) * len;
            samplePos = prm.reverse ? len - 1.0 - start : start;
            sampleEnv = 1.0f;
            samplePlaying = true;
            holdLeft = sampleCoef < 1.0f ? (int) (prm.sampleHold * 0.001 * sr) : 0;
        }
    }

    float nextSample (float lfo)
    {
        sideNow = 0.0f;
        if (sample == nullptr || ! samplePlaying)
            return 0.0f;
        if (sample->multiMic)
            return nextMultiMic (lfo);
        const auto& d = sample->data;
        const int n = (int) d.size();
        const int i0 = (int) samplePos;
        if (i0 < 0 || i0 >= n - 1)
        {
            samplePlaying = false;
            return 0.0f;
        }
        const float fr = (float) (samplePos - (double) i0);
        const float v = d[(size_t) i0] + (d[(size_t) i0 + 1] - d[(size_t) i0]) * fr;
        if (! sample->side.empty() && (size_t) i0 + 1 < sample->side.size())
        {
            const auto& sd = sample->side;
            sideNow = sd[(size_t) i0] + (sd[(size_t) i0 + 1] - sd[(size_t) i0]) * fr;
        }
        float inc = sampleInc;
        if (lfoOn && prm.lfoPitch > 0.0f)
            inc *= std::exp2 (lfo * prm.lfoPitch / 12.0f);
        samplePos += prm.reverse ? -(double) inc : (double) inc;
        return v;
    }

    // a Full-pack hit: each mic group read and mixed at its level
    float nextMultiMic (float lfo)
    {
        const int n = (int) sample->length();
        const int i0 = (int) samplePos;
        if (i0 < 0 || i0 >= n - 1)
        {
            samplePlaying = false;
            return 0.0f;
        }
        const float fr = (float) (samplePos - (double) i0);
        float v = 0.0f, sd = 0.0f;
        for (int m = 0; m < 3; ++m)
        {
            const auto& mic = sample->mics[(size_t) m];
            if (micGain[m] <= 0.0f || mic.data.empty())
                continue;
            v += micGain[m] * (mic.data[(size_t) i0] + (mic.data[(size_t) i0 + 1] - mic.data[(size_t) i0]) * fr);
            if (! mic.side.empty())
                sd += micGain[m] * (mic.side[(size_t) i0] + (mic.side[(size_t) i0 + 1] - mic.side[(size_t) i0]) * fr);
        }
        sideNow = sd;
        float inc = sampleInc;
        if (lfoOn && prm.lfoPitch > 0.0f)
            inc *= std::exp2 (lfo * prm.lfoPitch / 12.0f);
        samplePos += prm.reverse ? -(double) inc : (double) inc;
        return v;
    }

    int nextGap()
    {
        const float jitter = 1.0f + prm.chaos * 0.6f * bipolar();
        return std::max (1, (int) (prm.repeatGap * jitter * 0.001f * (float) sr));
    }

    float nextNoise()
    {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return (float) (int32_t) rng * (1.0f / 2147483648.0f);
    }
    float uniform()  { return 0.5f + 0.5f * nextNoise(); }
    float bipolar()  { return nextNoise(); }

    PadParams prm;
    double sr = 44100.0;
    float invSr = 1.0f / 44100.0f;
    uint32_t rng = 1;
    bool choking = false, crushOn = false, lfoOn = false, swellDone = true;
    float chokeMs = 15.0f, duckGain = 1.0f, duckTarget = 1.0f, strokeTone = 0.0f, toneLp = 0.0f;
    static constexpr int kSpotBuf = 256;   // power of two; 0.5 ms with the wobble fits up to 384 kHz
    bool spotOn = false;
    float spotBuf[kSpotBuf] {};
    int spotPos = 0;
    float spotDelay0 = 0.0f, spotGain = 0.0f, spotNorm = 1.0f, spotLow = 0.0f, spotLp = 0.0f;
    float spotWobble = 0.0f, spotWobblePhase = 0.0f, spotWobbleInc = 0.0f, spotWobbleDecay = 1.0f;
    float chokeGain = 1.0f;
    float chaosSemis = 0, chaosFilter = 1, chaosDecay = 1, chaosLevel = 1;
    float baseHz = 60, pAmt = 0, pEnv = 0, pCoef = 0;
    float phase = 0, modPhase = 0, fmIndex = 0, fmRatio = 1, fmEnv = 0, fmCoef = 0;
    float toneLvl = 0, toneAmp = 0, toneCoef = 0;
    float noiseLvl = 0, noiseEnv = 0, noiseCoef = 0;
    float grainDensity = 1, grainGain = 1;
    float fEnvAmt = 0, fEnv = 0, fEnvCoef = 0, velBright = 1;
    float clickLvl = 0, clickEnv = 0, clickCoef = 0;
    float metalPhase[6] {}, metalInc[6] {};
    float lfoPhase = 0, lfoInc = 0;
    float ic1 = 0, ic2 = 0, jc1 = 0, jc2 = 0, k = 1, a1 = 0, a2 = 0, a3 = 0;
    int coefCountdown = 0;
    std::array<float, kResBuf> resBuf {};
    int resWrite = 0;
    float resDelay = 100, resFb = 0, resNorm = 1, resLp = 0, resPeak = 0;
    float swell = 1, swellInc = 1;
    float shapeK = 0.01f, shapeNorm = 1, foldGain = 1, driveGain = 1, driveNorm = 1;
    int crushHold = 1, crushCount = 0;
    float crushLevels = 65536, held = 0;
    float gainL = 1, gainR = 1, gainS = 1, sendAmt = 0, sideNow = 0;
    bool cleanSample = false;
    int repeatsLeft = 0, repeatCounter = 0;
    float repeatGain = 1;
    int samplesLeft = 0;
    const Sample* sample = nullptr;
    double samplePos = 0.0;
    float sampleInc = 1.0f, sampleEnv = 1.0f, sampleCoef = 1.0f, synthLvl = 1.0f, sampleGain = 1.0f;
    bool samplePlaying = false;
    int holdLeft = 0;
    float micGain[3] { 1.0f, 1.0f, 1.0f };

    // acoustic body
    int numModes = 0, modeCountdown = 0;
    float modeF[kMaxModes] {}, modeR[kMaxModes] {}, modeA1[kMaxModes] {}, modeA2[kMaxModes] {}, modeB[kMaxModes] {};
    float modeY1[kMaxModes] {}, modeY2[kMaxModes] {};
    float bodyLvl = 0, bodyNorm = 1, bodyPeak = 0, lastModeSemis = 0;
    int excPos = 0, excLen = 1;
    float excCoef = 1, excGain = 1, excNoise = 0.05f, excPrevWhite = 0, excLp1 = 0, excLp2 = 0;
    float tension = 0, tEnv = 0, tensionCoef = 0;
    float wireGain = 0, wireFollow = 0, wireHp = 0, wirePrev = 0;
};

inline float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }

// RBJ biquad, stereo
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1[2] {}, z2[2] {};
    enum Type { LowShelf, Peak, HighShelf, HighPass, LowPass };

    void set (Type t, double sr, float freq, float gainDb, float q)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * 3.14159265358979 * std::clamp ((double) freq, 10.0, 0.45 * sr) / sr;
        const double cw = std::cos (w), sw = std::sin (w);
        double B0, B1, B2, A0, A1, A2;
        if (t == HighPass || t == LowPass)
        {
            const double alpha = sw / (2.0 * q);
            const double c = t == LowPass ? 1.0 - cw : 1.0 + cw;
            B0 = c / 2; B1 = t == LowPass ? c : -c; B2 = c / 2;
            A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha;
        }
        else if (t == Peak)
        {
            const double alpha = sw / (2.0 * q);
            B0 = 1 + alpha * A; B1 = -2 * cw; B2 = 1 - alpha * A;
            A0 = 1 + alpha / A; A1 = -2 * cw; A2 = 1 - alpha / A;
        }
        else
        {
            const double alpha = sw / 2.0 * std::sqrt (2.0);   // shelf slope 1
            const double sa = 2.0 * std::sqrt (A) * alpha;
            const double s = t == LowShelf ? -1.0 : 1.0;      // flips the cosine terms
            B0 = A * ((A + 1) + s * (A - 1) * cw + sa);
            B1 = -2 * s * A * ((A - 1) + s * (A + 1) * cw);
            B2 = A * ((A + 1) + s * (A - 1) * cw - sa);
            A0 = (A + 1) - s * (A - 1) * cw + sa;
            A1 = 2 * s * ((A - 1) - s * (A + 1) * cw);
            A2 = (A + 1) - s * (A - 1) * cw - sa;
        }
        b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0);
        a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
    }

    float process (int ch, float x)
    {
        const float y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0.0f; }

    // gain in dB at a frequency (for drawing the EQ curve)
    float magnitudeDb (double freq, double sr) const
    {
        const double w = 2.0 * 3.14159265358979 * freq / sr;
        const double c1 = std::cos (w), s1 = std::sin (w), c2 = std::cos (2 * w), s2 = std::sin (2 * w);
        const double nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2);
        const double dr = 1 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
        return (float) (10.0 * std::log10 ((nr * nr + ni * ni) / std::max (1e-20, dr * dr + di * di)));
    }
};

// Feed-forward compressor, stereo-linked peak detector, 6 dB soft knee
struct Compressor
{
    void prepare (double sampleRate) { sr = sampleRate; env = 0.0f; }

    void set (float thresholdDb, float ratioIn, float attackMs, float releaseMs, float makeupDb)
    {
        thr = thresholdDb;
        ratio = std::max (1.0f, ratioIn);
        att = std::exp (-1.0f / (float) (std::max (0.05f, attackMs) * 0.001 * sr));
        rel = std::exp (-1.0f / (float) (std::max (1.0f, releaseMs) * 0.001 * sr));
        makeup = makeupDb;
    }

    bool active() const { return ratio > 1.001f || std::abs (makeup) > 0.001f; }

    void process (float* L, float* R, int n)
    {
        const float slope = 1.0f - 1.0f / ratio, knee = 6.0f;
        for (int i = 0; i < n; ++i)
        {
            const float lvl = std::max (std::abs (L[i]), std::abs (R[i]));
            const float over = 20.0f * std::log10 (lvl + 1e-9f) - thr;
            float gr = 0.0f;
            if (over >= knee * 0.5f)       gr = slope * over;
            else if (over > -knee * 0.5f)  gr = slope * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee);
            env = gr > env ? att * env + (1.0f - att) * gr : rel * env + (1.0f - rel) * gr;
            const float g = std::pow (10.0f, (makeup - env) / 20.0f);
            L[i] *= g;
            R[i] *= g;
        }
    }

    float reductionDb() const { return env; }
    bool settled() const { return env < 0.01f; }

private:
    double sr = 44100.0;
    float thr = 0.0f, ratio = 1.0f, att = 0.0f, rel = 0.0f, makeup = 0.0f, env = 0.0f;
};

// Transient shaper: compares a fast and a slow envelope. Punch raises (or lowers) the level while the fast one leads
// (the attack); Sustain raises (or lowers) it while a slow-release envelope is above the fast one (the ring).
struct TransientShaper
{
    void prepare (double sampleRate)
    {
        auto c = [sampleRate] (float ms) { return std::exp (-1.0f / (float) (ms * 0.001 * sampleRate)); };
        fastAtt = c (0.3f); fastRel = c (40.0f); slowAtt = c (15.0f); longRel = c (1500.0f);
        fast = slow = longEnv = 0.0f;
    }
    void process (float* L, float* R, int n, float punch, float sustain)
    {
        for (int i = 0; i < n; ++i)
        {
            const float x = std::max (std::abs (L[i]), std::abs (R[i])) + 1e-6f;
            fast    = x > fast ? fastAtt * fast + (1 - fastAtt) * x : fastRel * fast + (1 - fastRel) * x;
            slow    = x > slow ? slowAtt * slow + (1 - slowAtt) * x : fastRel * slow + (1 - fastRel) * x;
            longEnv = x > longEnv ? fastAtt * longEnv + (1 - fastAtt) * x : longRel * longEnv + (1 - longRel) * x;
            const float attackDb = std::min (24.0f, std::max (0.0f, 20.0f * std::log10 (fast / slow)));
            const float ringDb   = std::min (24.0f, std::max (0.0f, 20.0f * std::log10 (longEnv / fast)));
            const float db = std::clamp (punch * attackDb * 0.6f + sustain * ringDb * 0.6f, -18.0f, 18.0f);
            const float g = std::pow (10.0f, db / 20.0f);
            L[i] *= g;
            R[i] *= g;
        }
    }
    float fastAtt = 0, fastRel = 0, slowAtt = 0, longRel = 0, fast = 0, slow = 0, longEnv = 0;
};

// One pad's channel strip: low / high cut, transient shaper, EQ, then compressor
class PadStrip
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        comp.prepare (sampleRate);
        shaper.prepare (sampleRate);
        for (auto& b : eq) b.reset();
        for (auto& b : cuts) b.reset();
        last = {};
        last.eqMidFreq = -1.0f;   // forces the first update
        last.lowCut = last.highCut = -1.0f;
    }

    void update (const PadParams& p)
    {
        if (fcmp::differs (p.eqLow, last.eqLow))                                  eq[0].set (Biquad::LowShelf, sr, 100.0f, p.eqLow, 0.7f);
        if (fcmp::differs (p.eqMid, last.eqMid) || fcmp::differs (p.eqMidFreq, last.eqMidFreq)) eq[1].set (Biquad::Peak, sr, p.eqMidFreq, p.eqMid, 1.0f);
        if (fcmp::differs (p.eqHigh, last.eqHigh))                                eq[2].set (Biquad::HighShelf, sr, 8000.0f, p.eqHigh, 0.7f);
        if (fcmp::differs (p.lowCut, last.lowCut))                                cuts[0].set (Biquad::HighPass, sr, p.lowCut, 0.0f, 0.7071f);
        if (fcmp::differs (p.highCut, last.highCut))                              cuts[1].set (Biquad::LowPass, sr, std::min (p.highCut, (float) (0.45 * sr)), 0.0f, 0.7071f);
        if (fcmp::differs (p.compThresh, last.compThresh) || fcmp::differs (p.compRatio, last.compRatio) || fcmp::differs (p.compAttack, last.compAttack)
            || fcmp::differs (p.compRelease, last.compRelease) || fcmp::differs (p.compMakeup, last.compMakeup))
            comp.set (p.compThresh, p.compRatio, p.compAttack, p.compRelease, p.compMakeup);
        eqOn[0] = std::abs (p.eqLow) > 0.01f;
        eqOn[1] = std::abs (p.eqMid) > 0.01f;
        eqOn[2] = std::abs (p.eqHigh) > 0.01f;
        cutOn[0] = p.lowCut > 20.5f;
        cutOn[1] = p.highCut < 19990.0f && p.highCut < 0.45 * sr;
        punch = p.punch;
        sustain = p.sustain;
        last = p;
    }

    void process (float* L, float* R, int n)
    {
        for (int b = 0; b < 2; ++b)
            if (cutOn[b])
                for (int i = 0; i < n; ++i)
                {
                    L[i] = cuts[b].process (0, L[i]);
                    R[i] = cuts[b].process (1, R[i]);
                }
        if (std::abs (punch) > 0.001f || std::abs (sustain) > 0.001f)
            shaper.process (L, R, n, punch, sustain);
        for (int b = 0; b < 3; ++b)
            if (eqOn[b])
                for (int i = 0; i < n; ++i)
                {
                    L[i] = eq[b].process (0, L[i]);
                    R[i] = eq[b].process (1, R[i]);
                }
        if (comp.active())
            comp.process (L, R, n);
    }

    float reductionDb() const { return comp.reductionDb(); }
    bool settled() const { return comp.settled(); }

    // the EQ + cuts response in dB at a frequency (for drawing)
    float responseDb (double freq) const
    {
        float db = 0.0f;
        for (int b = 0; b < 3; ++b) if (eqOn[b]) db += eq[b].magnitudeDb (freq, sr);
        for (int b = 0; b < 2; ++b) if (cutOn[b]) db += cuts[b].magnitudeDb (freq, sr);
        return db;
    }

private:
    double sr = 44100.0;
    Biquad eq[3], cuts[2];
    bool eqOn[3] {}, cutOn[2] {};
    TransientShaper shaper;
    float punch = 0.0f, sustain = 0.0f;
    Compressor comp;
    PadParams last;
};

// Dark 8-line feedback delay network reverb
class SpaceReverb
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (int i = 0; i < N; ++i)
        {
            const int maxLen = (int) (kBase[i] * 2.1 * sr / 48000.0) + 8;
            buf[i].assign ((size_t) maxLen, 0.0f);
            pos[i] = 0;
            lp[i] = 0.0f;
        }
        setParams (size, dark);
    }

    void setParams (float newSize, float newDark)
    {
        size = newSize;
        dark = newDark;
        const float rt60 = 0.5f + size * size * 11.5f;   // 0.5 s .. 12 s
        for (int i = 0; i < N; ++i)
        {
            len[i] = std::clamp ((int) (kBase[i] * (0.45 + size * 1.6) * sr / 48000.0), 16, (int) buf[i].size() - 2);
            g[i] = std::pow (10.0f, -3.0f * (float) len[i] / (rt60 * (float) sr));
        }
        damp = 0.15f + dark * 0.8f;
    }

    // Adds the wet signal (times level) to L/R
    void process (const float* inL, const float* inR, float* L, float* R, int n, float level)
    {
        for (int s = 0; s < n; ++s)
        {
            const float in = (inL[s] + inR[s]) * 0.5f;
            float y[N];
            for (int i = 0; i < N; ++i)
            {
                const int sz = (int) buf[i].size();
                int rp = pos[i] - len[i];
                if (rp < 0) rp += sz;
                lp[i] += (buf[i][(size_t) rp] - lp[i]) * (1.0f - damp);
                y[i] = lp[i];
            }
            // fast Hadamard mix
            float m[N];
            for (int i = 0; i < N; ++i) m[i] = y[i];
            for (int h = 1; h < N; h *= 2)
                for (int i = 0; i < N; i += h * 2)
                    for (int j = i; j < i + h; ++j)
                    {
                        const float a = m[j], b = m[j + h];
                        m[j] = a + b;
                        m[j + h] = a - b;
                    }
            for (int i = 0; i < N; ++i)
            {
                const int sz = (int) buf[i].size();
                buf[i][(size_t) pos[i]] = in + m[i] * 0.35355339f * g[i];
                if (++pos[i] >= sz) pos[i] = 0;
            }
            L[s] += (y[0] - y[2] + y[4] - y[6]) * 0.5f * level;
            R[s] += (y[1] - y[3] + y[5] - y[7]) * 0.5f * level;
        }
    }

private:
    static constexpr int N = 8;
    static constexpr double kBase[N] { 1031, 1327, 1523, 1871, 2053, 2311, 2683, 2971 };
    std::vector<float> buf[N];
    int pos[N] {}, len[N] {};
    float g[N] {}, lp[N] {};
    float damp = 0.5f, size = 0.5f, dark = 0.5f;
    double sr = 48000.0;
};

class Engine
{
public:
    std::array<PadParams, kNumPads> pads;
    std::array<std::atomic<int>, kNumPads> hitCounter {};
    std::array<std::atomic<float>, kNumPads> hitVelocity {};   // the last hit's velocity, for the kit views
    std::atomic<float> hatPedalShown { 0.0f };
    // Published by the plugin (message thread); read on the audio thread
    std::array<std::atomic<const SampleSet*>, kNumPads> sampleSets {};
    // Freeing replaced sample sets safely (message thread): each published set gets a generation number (setGen, stored
    // after the set). At the end of each block the audio thread publishes, per pad, the oldest generation a playing voice
    // still uses (oldestGenInUse, UINT32_MAX = none), then counts the block (blocksDone). A replaced set can go once two
    // blocks have passed since the swap and every voice of its pad plays a newer one.
    std::array<std::atomic<uint32_t>, kNumPads> setGen {};
    std::array<std::atomic<uint32_t>, kNumPads> oldestGenInUse {};
    std::atomic<uint32_t> blocksDone { 0 };
    void publishSampleUse()
    {
        for (int p = 0; p < kNumPads; ++p)
        {
            uint32_t oldest = UINT32_MAX;
            for (const auto& v : voices[(size_t) p])
                if (v.active && v.playsSample()) oldest = std::min (oldest, v.sampleGen);
            oldestGenInUse[(size_t) p].store (oldest);
        }
        blocksDone.fetch_add (1);
    }
    float spaceSize = 0.5f, spaceDark = 0.5f, spaceLevel = 0.5f;
    float glue = 0.0f;       // master bus compressor amount, 0 = off
    std::array<BusParams, kNumBuses> buses {};
    std::array<std::atomic<float>, kNumBuses> busReduction {};
    // gain reduction in dB for the meters (audio thread writes, editor reads)
    std::array<std::atomic<float>, kNumPads> padReduction {};
    std::atomic<float> glueReduction { 0.0f };
    float hatPedal = 0.0f;   // 0 = pedal up (open) .. 1 = pedal down (closed), from MIDI CC4
    float micLevelDb[3] { 0.0f, 0.0f, 0.0f };   // the whole kit's close / overhead / room mic levels (Full packs)
    // plugins on the busses (set once by the processor) and the delays that keep every path in time with the
    // slowest one: per bus (after its plugin), and the pads' direct room send (processor sets them, message thread)
    std::array<BusInsert*, kNumBuses> inserts {};
    std::array<std::atomic<int>, kNumBuses> busDelay {};
    std::atomic<int> sendDelay { 0 };

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& pv : voices)
            for (auto& v : pv)
                v.active = false;
        reverb.prepare (sampleRate);
        for (auto& st : strips) st.prepare (sampleRate);
        for (auto& st : busStrips) st.prepare (sampleRate);
        glueComp.prepare (sampleRate);
        lastGlue = -1.0f;
        for (auto& d : delays) d.prepare();
    }

    void noteOn (int note, float velocity)
    {
        for (int p = 0; p < kNumPads; ++p)
            if (pads[(size_t) p].note == note)
                triggerPad (p, velocity);
    }

    // the e-drum hi-hat pedal (MIDI CC4, 0 = up/open .. 1 = down/closed). Pressing it shut closes a ringing open
    // or half-open hat, as the real cymbals clamp together, even when the module sends no pedal note for a slow close.
    void setHatPedal (float closed)
    {
        if (closed >= kHatShut && hatPedal < kHatShut)
            for (int p : { 6, 19, 20 })
                for (auto& v : voices[(size_t) p])
                    if (v.active) v.choke (60.0f);
        hatPedal = closed;
        hatPedalShown.store (closed);
    }
    // which hi-hat pad a live open-hat stroke plays, from the pedal: open, half-open (pad 19), or closed (pad 4).
    // Modules like Roland's TD send their open-hat note for every position above "closed", with the real openness
    // only in CC4.
    int livePadForOpenHat (float closed) const
    {
        if (closed >= kHatShut) return 4;
        if (closed >= 0.3f) return 19;
        return 6;
    }
    static constexpr float kHatShut = 0.88f;

    // an e-drum cymbal grabbed: stop the pads on this note
    void chokeNote (int note)
    {
        for (int p = 0; p < kNumPads; ++p)
            if (pads[(size_t) p].note == note)
                for (auto& v : voices[(size_t) p])
                    if (v.active) v.choke();
    }

    void triggerPad (int p, float velocity)
    {
        const auto& prm = pads[(size_t) p];
        // "Play harder": the whole kit and each bus (kick, snare...) hit harder or softer, which picks harder or softer
        // recorded takes too, not just a louder copy
        velocity = std::clamp (velocity * (1.0f + harder + busHarder[(size_t) std::clamp (prm.bus, 0, kNumBuses - 1)]), 0.02f, 1.0f);
        // the snare's wires answer the kick and the toms (sympathetic buzz), a little later and much quieter
        // kick punch: a sub thump and a beater click laid under every kick (the "trigger" layer metal mixes use)
        if (kickPunch > 0.0f && prm.bus == 0)
        {
            punchSlot = 1 - punchSlot;
            auto& k = punch[(size_t) punchSlot];
            k.t = 0.0f; k.phase = 0.0f; k.gain = kickPunch * std::pow (velocity, 1.2f); k.click = 1.0f;
            punch[(size_t) (1 - punchSlot)].fade = true;   // the previous thump steps aside within a few ms
            k.fade = false;
        }
        if (snareBuzz > 0.0f && (prm.bus == 0 || prm.bus == 2))
            buzzKick += snareBuzz * std::pow (velocity, 1.5f) * (prm.bus == 0 ? 1.0f : 0.55f);
        const int plate = realCymbals ? plateOf (p) : 0;
        if (prm.choke > 0)
            for (int o = 0; o < kNumPads; ++o)
                if (o != p && pads[(size_t) o].choke == prm.choke)
                    for (auto& v : voices[(size_t) o])
                        if (v.active) v.choke (plate == kHatPlate ? 35.0f : 15.0f);   // a hi-hat closes, a crash is grabbed

        auto& pv = voices[(size_t) p];
        auto& slot = nextVoice[(size_t) p];
        if (plate > kHatPlate)
        {
            // a cymbal is one plate: every tail already ringing on it (bow, bell, edge) sinks a little under the new stroke
            for (int o = 0; o < kNumPads; ++o)
                if (plateOf (o) == plate)
                    for (auto& v : voices[(size_t) o])
                        if (v.active) v.duck (0.6f);
        }
        if (prm.bodyLevel > 0.0f || (prm.synthLevel < 0.01f && sampleSets[(size_t) p].load() != nullptr))
        {
            // acoustic and sampled: hits ring on and overlap like a real drum; the oldest fades out to make room
            // (slowly on cymbals, so the wash never drops away)
            auto& oldest = pv[(size_t) ((slot + 1) % kVoicesPerPad)];
            if (oldest.active) oldest.choke (plate > kHatPlate ? 150.0f : 15.0f);
        }
        else
        {
            for (auto& v : pv)
                if (v.active) v.choke();   // electronic: fade the previous hit
        }
        float sampleGain = 1.0f;
        const uint32_t gen = setGen[(size_t) p].load();   // before the set: a newer generation means the set is new too
        const Sample* smp = pickSample (p, velocity, sampleGain);
        pv[(size_t) slot].trigger (prm, velocity, sr, seed += 0x9E3779B9u, smp, hatPedal, sampleGain, micLevelDb);
        pv[(size_t) slot].sampleGen = gen;
        const bool skin = plate == 0 && (prm.bus == 1 || prm.bus == 2);   // snare and toms: where the stick lands on the head
        if ((plate >= kHatPlate || skin) && strokeVariation > 0.0f)
        {
            // no two strokes alike: brighter or darker, a touch left or right (where the stick lands)
            seed = seed * 1664525u + 1013904223u;
            const float a = (float) ((seed >> 8) & 0xffff) / 32768.0f - 1.0f;
            seed = seed * 1664525u + 1013904223u;
            const float b = (float) ((seed >> 8) & 0xffff) / 32768.0f - 1.0f;
            // a head is more even than a cymbal: a little off centre is a little darker or brighter
            pv[(size_t) slot].setStroke (a * (skin ? 0.3f : 0.6f) * strokeVariation, b * (skin ? 0.03f : 0.08f) * strokeVariation);
        }
        if (plate >= kHatPlate && cymbalSpots > 0.0f)
        {
            // cymbal spots: this stroke lands somewhere near the recorded spot, never exactly on it; the hi-hat is
            // held between two plates, so it barely wobbles
            seed = seed * 1664525u + 1013904223u;
            const float spot = (float) ((seed >> 8) & 0xffff) / 32768.0f - 1.0f;
            const float wobble = plate == kHatPlate ? 0.1f : std::min (1.0f, 0.3f + velocity);
            pv[(size_t) slot].setSpot (spot, cymbalSpots, wobble, seed ^ 0x5bd1e995u);
        }
        slot = (slot + 1) % kVoicesPerPad;
        hitVelocity[(size_t) p].store (velocity);
        hitCounter[(size_t) p].fetch_add (1);
    }

    // sympathetic snare buzz: band-passed noise (the wires) shaken at the snare head's rate (~190 Hz), swelling in
    // ~4 ms and dying in ~80 ms, into the snare bus (so the snare's EQ, compressor and room shape it too)
    float buzzKick = 0.0f, buzzEnv = 0.0f, buzzPhase = 0.0f;
    float buzzBp1[2] {}, buzzBp2[2] {}, buzzHp[2] {};
    uint32_t buzzSeed = 0x2545f491u;
    void renderBuzz (int c)
    {
        if (buzzKick <= 0.0f && buzzEnv < 1e-6f) return;
        const float fs = (float) sr;
        const float att = 1.0f - std::exp (-1.0f / (0.004f * fs)), dec = std::exp (-1.0f / (0.08f * fs));
        const float g = std::tan (kPi * 3800.0f / fs), k = 1.1f;   // band-pass around 3.8 kHz
        const float a1 = 1.0f / (1.0f + g * (g + k)), hp = 1.0f - std::exp (-2.0f * kPi * 900.0f / fs);
        const float sendAmt = pads[1].space;
        for (int i = 0; i < c; ++i)
        {
            // the kick's push builds the rattle quickly, then it rings off
            const float target = buzzKick;
            buzzEnv += (target - buzzEnv) * att;
            buzzKick *= dec;
            buzzEnv *= 0.99995f;
            buzzPhase += 190.0f / fs;
            if (buzzPhase >= 1.0f) buzzPhase -= 1.0f;
            const float shake = 0.55f + 0.45f * std::sin (2.0f * kPi * buzzPhase);
            for (int ch = 0; ch < 2; ++ch)
            {
                buzzSeed = buzzSeed * 1664525u + 1013904223u;
                const float n = (float) (int32_t) buzzSeed * (1.0f / 2147483648.0f);
                // TPT state-variable band-pass
                const float v1 = a1 * (buzzBp1[ch] + g * (n - buzzBp2[ch]));
                const float v2 = buzzBp2[ch] + g * v1;
                buzzBp1[ch] = 2.0f * v1 - buzzBp1[ch];
                buzzBp2[ch] = 2.0f * v2 - buzzBp2[ch];
                buzzHp[ch] += (v1 - buzzHp[ch]) * hp;
                const float y = (v1 - buzzHp[ch] * 0.5f) * buzzEnv * shake * 0.05f;
                (ch == 0 ? busL : busR)[1][i] += y;
                (ch == 0 ? sendL : sendR)[i] += y * sendAmt;
            }
        }
        busUsed[1] = true;
        if (buzzEnv < 1e-6f && buzzKick < 1e-6f) { buzzEnv = buzzKick = 0.0f; }
    }

    // kick punch: per hit a sine that sweeps from ~160 Hz down to ~48 Hz in a few tens of ms (the thump you feel), and
    // a 3 ms band-passed click around 3.5 kHz (the beater cutting through guitars), into the kick bus before its EQ
    // and compressor. Two layers alternate so fast double kicks overlap without clicks.
    struct PunchLayer { float t = 1.0f, phase = 0.0f, gain = 0.0f, click = 0.0f, fadeGain = 1.0f; bool fade = false; };
    std::array<PunchLayer, 2> punch {};
    int punchSlot = 0;
    float punchBp1 = 0.0f, punchBp2 = 0.0f;
    uint32_t punchSeed = 0x6c8e9cf5u;
    void renderPunch (int c)
    {
        if (punch[0].gain <= 0.0f && punch[1].gain <= 0.0f) return;
        const float fs = (float) sr, dt = 1.0f / fs;
        const float g = std::tan (kPi * 3500.0f / fs), k = 1.4f, a1 = 1.0f / (1.0f + g * (g + k));
        const float clickDec = std::exp (-1.0f / (0.003f * fs)), fadeDec = std::exp (-1.0f / (0.004f * fs));
        const float sendAmt = pads[0].space * 0.3f;
        for (int i = 0; i < c; ++i)
        {
            float y = 0.0f, clickIn = 0.0f;
            for (auto& L : punch)
            {
                if (L.gain <= 0.0f) continue;
                const float f = 48.0f + 112.0f * std::exp (-L.t / 0.016f);
                L.phase += f * dt;
                if (L.phase >= 1.0f) L.phase -= 1.0f;
                const float env = std::min (1.0f, L.t / 0.0012f) * std::exp (-L.t / 0.11f);
                if (L.fade) L.fadeGain *= fadeDec; else L.fadeGain = 1.0f;
                y += std::sin (2.0f * kPi * L.phase) * env * L.gain * L.fadeGain * 0.55f;
                clickIn += L.click * L.gain;
                L.click *= clickDec;
                L.t += dt;
                if (L.t > 0.6f || L.fadeGain < 1e-4f) { L.gain = 0.0f; L.fadeGain = 1.0f; L.fade = false; }
            }
            punchSeed = punchSeed * 1664525u + 1013904223u;
            const float n = (float) (int32_t) punchSeed * (1.0f / 2147483648.0f);
            const float v1 = a1 * (punchBp1 + g * (n * clickIn - punchBp2));
            const float v2 = punchBp2 + g * v1;
            punchBp1 = 2.0f * v1 - punchBp1;
            punchBp2 = 2.0f * v2 - punchBp2;
            y += v1 * 2.4f;
            busL[0][i] += y; busR[0][i] += y;
            sendL[i] += y * sendAmt; sendR[i] += y * sendAmt;
        }
        busUsed[0] = true;
    }

    // which cymbal a pad plays (pads that share one ring together): 0 = not a cymbal, kHatPlate = the hi-hat
    static constexpr int kHatPlate = 1;
    static int plateOf (int pad)
    {
        switch (pad)
        {
            case 4: case 5: case 6: case 19: case 20: return kHatPlate;
            case 10: return 2;                  // crash 1
            case 11: return 3;                  // crash 2
            case 12: case 13: case 23: return 4; // ride: bow, bell, edge
            case 14: return 5;                  // china
            case 15: return 6;                  // splash
            case 24: return 7;                  // crash 3
            case 25: return 8;                  // splash 2
            case 26: return 9;                  // stack
            default: return 0;
        }
    }
    float strokeVariation = 1.0f;   // 0 = every cymbal stroke the same (tests, renders)
    bool realCymbals = true;
    float harder = 0.0f;                          // -0.5 .. 0.5: every hit softer / harder
    float monoBassHz = 0.0f;                      // > 0: kick and toms in mono below this frequency (0 = off)
    std::array<std::array<float, 2>, kNumBuses> monoBassState {};
    float kickPunch = 0.0f;                       // 0 .. 1: a sub thump and beater click under every kick (0 = off)
    float cymbalSpots = 0.0f;                     // 0 .. 1: each cymbal stroke lands on a slightly different spot (0 = off)
    float snareBuzz = 0.0f;                       // 0 .. 1: how much the snare wires buzz with the kick and toms
    std::array<float, kNumBuses> busHarder {};    // the same per bus        // false = the old behaviour (A/B renders): every hit its own full tail
    const Voice& voiceAt (int pad, int v) const { return voices[(size_t) pad][(size_t) v]; }   // tests

    // Separate outputs: each bus and the room can go to its own pair instead of the main L/R (nullptr = main).
    // Index kNumBuses is the room (Space). The glue compressor works on the main output only.
    static constexpr int kNumOuts = kNumBuses + 1;
    struct Outs { float* L[kNumOuts] {}; float* R[kNumOuts] {}; };

    // Adds into L/R and the routed outputs (caller clears them)
    void render (float* L, float* R, int n, const Outs* outs = nullptr)
    {
        int off = 0;   // how far into the routed outputs this chunk starts
        if (std::abs (spaceSize - lastSize) > 1e-6f || std::abs (spaceDark - lastDark) > 1e-6f)
        {
            reverb.setParams (spaceSize, spaceDark);
            lastSize = spaceSize;
            lastDark = spaceDark;
        }
        if (fcmp::differs (glue, lastGlue))
        {
            // one knob: more glue = lower threshold and a little more ratio, level kept about the same
            const float thr = -4.0f - glue * 20.0f, ratio = 1.0f + glue * 3.0f;
            glueComp.set (thr, glue > 0.001f ? ratio : 1.0f, 10.0f, 180.0f, -thr * (1.0f - 1.0f / ratio) * 0.45f);
            lastGlue = glue;
        }
        while (n > 0)
        {
            const int c = std::min (n, kChunk);
            std::fill (sendL, sendL + c, 0.0f);
            std::fill (sendR, sendR + c, 0.0f);
            for (int b = 0; b < kNumBuses; ++b) { std::fill (busL[b], busL[b] + c, 0.0f); std::fill (busR[b], busR[b] + c, 0.0f); busUsed[b] = false; }
            for (int p = 0; p < kNumPads; ++p)
            {
                auto& pv = voices[(size_t) p];
                bool any = false;
                for (auto& v : pv) any = any || v.active;
                auto& st = strips[(size_t) p];
                if (! any && st.settled())
                {
                    padReduction[(size_t) p].store (0.0f, std::memory_order_relaxed);
                    continue;
                }
                std::fill (padL, padL + c, 0.0f);
                std::fill (padR, padR + c, 0.0f);
                for (auto& v : pv)
                    if (v.active)
                        v.render (padL, padR, nullptr, nullptr, c);
                st.update (pads[(size_t) p]);
                st.process (padL, padR, c);
                const float send = pads[(size_t) p].space;
                const int b = std::clamp (pads[(size_t) p].bus, 0, kNumBuses - 1);
                busUsed[b] = true;
                for (int i = 0; i < c; ++i)
                {
                    busL[b][i] += padL[i];
                    busR[b][i] += padR[i];
                    sendL[i] += padL[i] * send;
                    sendR[i] += padR[i] * send;
                }
                padReduction[(size_t) p].store (st.reductionDb(), std::memory_order_relaxed);
            }
            renderBuzz (c);
            renderPunch (c);
            // group busses: EQ, compressor, level, pan, room send (all neutral by default = straight through)
            for (int b = 0; b < kNumBuses; ++b)
            {
                auto& st = busStrips[(size_t) b];
                BusInsert* ins = inserts[(size_t) b];
                const bool plugged = ins != nullptr && ins->inUse();
                if (! busUsed[b] && st.settled() && ! plugged && delays[(size_t) b].silent())
                {
                    busReduction[(size_t) b].store (0.0f, std::memory_order_relaxed);
                    continue;
                }
                const auto& bp = buses[(size_t) b];
                PadParams sp;
                sp.eqLow = bp.eqLow; sp.eqMidFreq = bp.eqMidFreq; sp.eqMid = bp.eqMid; sp.eqHigh = bp.eqHigh;
                sp.compThresh = bp.compThresh; sp.compRatio = bp.compRatio; sp.compAttack = bp.compAttack;
                sp.compRelease = bp.compRelease; sp.compMakeup = bp.compMakeup;
                st.update (sp);
                st.process (busL[b], busR[b], c);
                if (plugged)
                    ins->processInsert (busL[b], busR[b], c);
                delays[(size_t) b].process (busL[b], busR[b], c, busDelay[(size_t) b].load (std::memory_order_relaxed));
                if (monoBassHz > 0.0f && (b == 0 || b == 2))
                {
                    // mono bass: the kick's and toms' low end in the middle (the side signal loses everything under
                    // monoBassHz, 12 dB/octave), so the bottom stays solid on any system and in mono
                    // (a 2nd-order high-pass on the side: TPT state-variable filter, Butterworth)
                    const float g = std::tan (kPi * std::min (monoBassHz, 0.45f * (float) sr) / (float) sr), k = 1.41421356f;
                    const float a1 = 1.0f / (1.0f + g * (g + k));
                    auto& ms = monoBassState[(size_t) b];
                    for (int i = 0; i < c; ++i)
                    {
                        const float m = 0.5f * (busL[b][i] + busR[b][i]), sd = 0.5f * (busL[b][i] - busR[b][i]);
                        const float v1 = a1 * (ms[0] + g * (sd - ms[1]));
                        const float v2 = ms[1] + g * v1;
                        ms[0] = 2.0f * v1 - ms[0];
                        ms[1] = 2.0f * v2 - ms[1];
                        const float hs = sd - k * v1 - v2;
                        busL[b][i] = m + hs;
                        busR[b][i] = m - hs;
                    }
                }
                const float g = dbToGain (bp.level), pan = std::clamp (bp.pan, -1.0f, 1.0f);
                const float gl = g * (pan > 0.0f ? 1.0f - pan : 1.0f), gr = g * (pan < 0.0f ? 1.0f + pan : 1.0f);
                float* oL = L;
                float* oR = R;
                if (outs != nullptr && outs->L[b] != nullptr) { oL = outs->L[b] + off; oR = outs->R[b] + off; }
                for (int i = 0; i < c; ++i)
                {
                    const float l = busL[b][i] * gl, r = busR[b][i] * gr;
                    oL[i] += l; oR[i] += r;
                    sendL[i] += l * bp.room; sendR[i] += r * bp.room;
                }
                busReduction[(size_t) b].store (st.reductionDb(), std::memory_order_relaxed);
            }
            // the pads' direct sends were added before the busses: delay them like a bus without a plugin
            delays[kNumBuses].process (sendL, sendR, c, sendDelay.load (std::memory_order_relaxed), true);
            if (outs != nullptr && outs->L[kNumBuses] != nullptr)
                reverb.process (sendL, sendR, outs->L[kNumBuses] + off, outs->R[kNumBuses] + off, c, spaceLevel * 0.6f);
            else
                reverb.process (sendL, sendR, L, R, c, spaceLevel * 0.6f);
            if (glueComp.active())
                glueComp.process (L, R, c);
            glueReduction.store (glueComp.reductionDb(), std::memory_order_relaxed);
            L += c; R += c; n -= c; off += c;
        }
    }

    // Velocity picks the bucket (falls back to the nearest bucket that has sounds);
    // within a bucket, rotate randomly without repeating the same file twice in a row.
    // Hits cut from a multi-hit take know the velocity they were played at: then only the few
    // recorded closest to this velocity take turns, and the gain is nudged toward the exact velocity.
    const Sample* pickSample (int p, float velocity, float& gainOut)
    {
        gainOut = 1.0f;
        const SampleSet* set = sampleSets[(size_t) p].load();
        if (set == nullptr)
            return nullptr;
        const int want = bucketForVelocity (velocity);
        for (int dist = 0; dist < kNumBuckets; ++dist)
            for (int b : { want - dist, want + dist })
            {
                if (b < 0 || b >= kNumBuckets) continue;
                const auto& bucket = set->buckets[(size_t) b];
                if (bucket.empty()) continue;
                const int count = (int) bucket.size();
                seed = seed * 1664525u + 1013904223u;
                auto& last = lastPick[(size_t) p][(size_t) b];
                if (bucket[0]->recVel > 0.0f)
                {
                    const float want127 = std::clamp (velocity, 0.0f, 1.0f) * 127.0f;
                    constexpr int K = 3;
                    int best[K] { -1, -1, -1 };
                    float bestD[K] { 1e9f, 1e9f, 1e9f };
                    for (int i = 0; i < count; ++i)
                    {
                        const float d = std::abs (bucket[(size_t) i]->recVel - want127);
                        for (int k = 0; k < K; ++k)
                            if (d < bestD[k])
                            {
                                for (int m = K - 1; m > k; --m) { bestD[m] = bestD[m - 1]; best[m] = best[m - 1]; }
                                bestD[k] = d; best[k] = i;
                                break;
                            }
                    }
                    int n = 0;
                    while (n < K && best[n] >= 0) ++n;
                    int idx = best[(seed >> 8) % (uint32_t) n];
                    if (n > 1 && idx == last)
                        for (int k = 0; k < n; ++k)
                            if (best[k] != last) { idx = best[k]; break; }
                    last = idx;
                    const auto& smp = *bucket[(size_t) idx];
                    const float dB = std::clamp ((want127 - smp.recVel) / 127.0f * smp.spanDb, -6.0f, 6.0f);
                    gainOut = dbToGain (dB);
                    return &smp;
                }
                int idx = (int) ((seed >> 8) % (uint32_t) count);
                if (count > 1 && idx == last) idx = (idx + 1) % count;
                last = idx;
                return bucket[(size_t) idx].get();
            }
        return nullptr;
    }

private:
    std::array<std::array<int, kNumBuckets>, kNumPads> lastPick {};

    static constexpr int kChunk = 256;
    double sr = 44100.0;
    uint32_t seed = 12345;
    std::array<std::array<Voice, kVoicesPerPad>, kNumPads> voices;
    std::array<int, kNumPads> nextVoice {};
    SpaceReverb reverb;
    float lastSize = -1.0f, lastDark = -1.0f;
    float sendL[kChunk] {}, sendR[kChunk] {};
    float padL[kChunk] {}, padR[kChunk] {};
    std::array<PadStrip, kNumPads> strips;
    std::array<PadStrip, kNumBuses> busStrips;
    float busL[kNumBuses][kChunk] {}, busR[kNumBuses][kChunk] {};
    bool busUsed[kNumBuses] {};
    Compressor glueComp;
    float lastGlue = -1.0f;

    // a stereo delay line for latency compensation; 0 samples = straight through
    struct Delay
    {
        std::vector<float> l, r;
        int pos = 0, quiet = 0;   // quiet = samples since the last non-zero input (to skip a silent bus)
        void prepare() { l.assign (kMaxBusDelay, 0.0f); r.assign (kMaxBusDelay, 0.0f); pos = 0; quiet = kMaxBusDelay; }
        bool silent() const { return quiet >= kMaxBusDelay; }
        // 'mixed' = the input was summed into a buffer that also holds other signal (always run)
        void process (float* L, float* R, int n, int d, bool mixed = false)
        {
            if (l.empty()) return;
            d = std::clamp (d, 0, kMaxBusDelay - 1);
            bool any = mixed;
            for (int i = 0; i < n && ! any; ++i) any = ! fcmp::isZero (L[i]) || ! fcmp::isZero (R[i]);
            quiet = any ? 0 : std::min (kMaxBusDelay, quiet + n);
            if (d == 0)
            {
                // keep the line filled, so a later delay starts from real history instead of a gap
                for (int i = 0; i < n; ++i) { l[(size_t) pos] = L[i]; r[(size_t) pos] = R[i]; pos = (pos + 1) % kMaxBusDelay; }
                return;
            }
            for (int i = 0; i < n; ++i)
            {
                l[(size_t) pos] = L[i]; r[(size_t) pos] = R[i];
                const int rd = (pos - d + kMaxBusDelay) % kMaxBusDelay;
                L[i] = l[(size_t) rd]; R[i] = r[(size_t) rd];
                pos = (pos + 1) % kMaxBusDelay;
            }
        }
    };
    std::array<Delay, kNumBuses + 1> delays;   // the busses, then the pads' room send
};

// One hit of one pad rendered offline, for drawing what Attack, Hold, Length, the cuts, Punch / Sustain and the
// compressor do (UI thread; never on the audio thread). Levels are peak dB per point, kStepMs apart.
class HitPreview
{
public:
    static constexpr float kStepMs = 0.25f;
    std::vector<float> raw;      // the hit as recorded (no envelope, no strip)
    std::vector<float> shaped;   // after the envelope, cuts, transient shaper and EQ = what the compressor hears
    std::vector<float> out;      // after the compressor
    std::vector<float> gr;       // compressor gain reduction, dB (positive)

    void render (const PadParams& p, const Sample* smp, float velocity, double sampleRate, float maxMs)
    {
        if (voice == nullptr) voice = std::make_unique<Voice>();
        PadParams plain = p;   // as recorded: only the level / pan / velocity that feed the compressor
        plain.attack = 0.0f; plain.sampleHold = 0.0f; plain.sampleLength = 10000.0f;
        plain.lowCut = 20.0f; plain.highCut = 20000.0f; plain.punch = plain.sustain = 0.0f;
        plain.eqLow = plain.eqMid = plain.eqHigh = 0.0f;
        plain.compRatio = 1.0f; plain.compMakeup = 0.0f;
        PadParams noComp = p;
        noComp.compRatio = 1.0f; noComp.compMakeup = 0.0f;
        pass (plain, smp, velocity, sampleRate, maxMs, raw, nullptr);
        pass (noComp, smp, velocity, sampleRate, maxMs, shaped, nullptr);
        pass (p, smp, velocity, sampleRate, maxMs, out, &gr);
        // the three can end at different times: same length, silence after the end
        const size_t n = std::max ({ raw.size(), shaped.size(), out.size() });
        for (auto* v : { &raw, &shaped, &out }) v->resize (n, -120.0f);
        gr.resize (n, 0.0f);
    }

    // the strip's EQ + cut response for these settings (dB)
    static float eqResponseDb (const PadParams& p, double freq, double sampleRate)
    {
        PadStrip st;
        st.prepare (sampleRate);
        st.update (p);
        return st.responseDb (freq);
    }

private:
    void pass (const PadParams& p, const Sample* smp, float velocity, double sr, float maxMs,
               std::vector<float>& level, std::vector<float>* reduction)
    {
        level.clear();
        if (reduction != nullptr) reduction->clear();
        PadStrip strip;
        strip.prepare (sr);
        strip.update (p);
        voice->trigger (p, velocity, sr, 0x5eed1234u, smp, 0.0f, 1.0f);   // same seed: the three passes match
        const int step = std::max (1, (int) (kStepMs * 0.001 * sr));
        const int total = (int) (maxMs * 0.001 * sr);
        std::vector<float> L ((size_t) step), R ((size_t) step);
        int quiet = 0;
        for (int pos = 0; pos < total; pos += step)
        {
            std::fill (L.begin(), L.end(), 0.0f);
            std::fill (R.begin(), R.end(), 0.0f);
            if (voice->active)
                voice->render (L.data(), R.data(), nullptr, nullptr, step);
            strip.process (L.data(), R.data(), step);
            float pk = 0.0f;
            for (int i = 0; i < step; ++i) pk = std::max ({ pk, std::abs (L[(size_t) i]), std::abs (R[(size_t) i]) });
            const float db = 20.0f * std::log10 (pk + 1e-9f);
            level.push_back (db);
            if (reduction != nullptr) reduction->push_back (strip.reductionDb());
            quiet = (! voice->active && db < -100.0f) ? quiet + 1 : 0;
            if (quiet > 40) break;   // 10 ms of silence after the voice ended
        }
    }
    std::unique_ptr<Voice> voice;   // big (resonator buffer): on the heap
};
} // namespace perc
