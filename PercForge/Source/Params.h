#pragma once
#include "DrumEngine.h"
#include <string_view>

// One table describes every per-pad control. Order = layout order in the editor.
namespace perc
{
enum Group { gBody, gTone, gNoise, gMotion, gRes, gChar, gOut, gSample, gTrigger, gStrip, gShape, kNumGroups };

struct ParamSpec
{
    const char* id;
    const char* name;
    float min, max, centre;   // centre <= 0 means linear
    const char* unit;
    bool isInt;
    int group;
    bool fromTemplate;        // false = kept when loading a template (note, choke, sample settings)
};

inline const ParamSpec kSpecs[] {
    { "bodyLevel",     "Body",          0.0f,    1.0f,   0.0f, "",   false, gBody, true },
    { "material",      "Material",      0.0f,    3.0f,   0.0f, "",   true,  gBody, true },
    { "bodyTune",      "Body Tune",    20.0f, 4000.0f, 200.0f, "Hz", false, gBody, true },
    { "bodyDecay",     "Body Decay",   10.0f, 8000.0f, 500.0f, "ms", false, gBody, true },
    { "bodyDamp",      "Damping",       0.0f,    2.0f,   0.0f, "",   false, gBody, true },
    { "strike",        "Strike",        0.0f,    1.0f,   0.0f, "",   false, gBody, true },
    { "hardness",      "Hardness",      0.0f,    1.0f,   0.0f, "",   false, gBody, true },
    { "wires",         "Wires",         0.0f,    1.0f,   0.0f, "",   false, gBody, true },
    { "pedal",         "Hat Pedal",     0.0f,    1.0f,   0.0f, "",   false, gBody, true },
    { "pitch",         "Pitch",        20.0f, 4000.0f, 200.0f, "Hz", false, gTone, true },
    { "pitchEnv",      "Sweep",       -48.0f,   48.0f,   0.0f, "st", false, gTone, true },
    { "pitchDecay",    "Sweep Time",    1.0f, 4000.0f, 100.0f, "ms", false, gTone, true },
    { "shape",         "Shape",         0.0f,    1.0f,   0.0f, "",   false, gTone, true },
    { "fmRatio",       "FM Ratio",      0.1f,   16.0f,   1.5f, "",   false, gTone, true },
    { "fmAmount",      "FM Amount",     0.0f,    1.0f,   0.0f, "",   false, gTone, true },
    { "fmDecay",       "FM Decay",      5.0f, 6000.0f, 400.0f, "ms", false, gTone, true },
    { "toneLevel",     "Tone",          0.0f,    1.0f,   0.0f, "",   false, gTone, true },
    { "toneDecay",     "Tone Decay",   10.0f, 6000.0f, 400.0f, "ms", false, gTone, true },

    { "noiseLevel",    "Noise",         0.0f,    1.0f,   0.0f, "",   false, gNoise, true },
    { "noiseDecay",    "Noise Decay",   5.0f, 6000.0f, 300.0f, "ms", false, gNoise, true },
    { "metal",         "Metal",         0.0f,    1.0f,   0.0f, "",   false, gNoise, true },
    { "grain",         "Grain",         0.0f,    1.0f,   0.0f, "",   false, gNoise, true },
    { "filterFreq",    "Filter",       60.0f,16000.0f,2000.0f, "Hz", false, gNoise, true },
    { "filterQ",       "Resonance",     0.3f,   10.0f,   1.5f, "",   false, gNoise, true },
    { "filterEnv",     "Filter Env",   -4.0f,    4.0f,   0.0f, "oct",false, gNoise, true },
    { "filterEnvTime", "Env Time",      5.0f, 5000.0f, 300.0f, "ms", false, gNoise, true },

    { "lfoRate",       "LFO Rate",      0.1f,   60.0f,   5.0f, "Hz", false, gMotion, true },
    { "lfoPitch",      "LFO Pitch",     0.0f,   24.0f,   2.0f, "st", false, gMotion, true },
    { "lfoAmp",        "LFO Amp",       0.0f,    1.0f,   0.0f, "",   false, gMotion, true },
    { "lfoFilter",     "LFO Filter",    0.0f,    4.0f,   0.0f, "oct",false, gMotion, true },
    { "repeats",       "Repeats",       0.0f,    8.0f,   0.0f, "",   true,  gMotion, true },
    { "repeatGap",     "Gap",           5.0f,  600.0f,  60.0f, "ms", false, gMotion, true },
    { "chaos",         "Chaos",         0.0f,    1.0f,   0.0f, "",   false, gMotion, true },

    { "resPitch",      "Res Pitch",    30.0f, 3000.0f, 250.0f, "Hz", false, gRes, true },
    { "resFeedback",   "Res Feedback",  0.0f,  0.985f,   0.0f, "",   false, gRes, true },
    { "resMix",        "Res Mix",       0.0f,    1.0f,   0.0f, "",   false, gRes, true },

    { "click",         "Click",         0.0f,    1.0f,   0.0f, "",   false, gChar, true },
    { "attack",        "Swell",         0.0f, 4000.0f, 150.0f, "ms", false, gChar, true },
    { "drive",         "Drive",         0.0f,    1.0f,   0.0f, "",   false, gChar, true },
    { "fold",          "Fold",          0.0f,    1.0f,   0.0f, "",   false, gChar, true },
    { "crush",         "Crush",         0.0f,    1.0f,   0.0f, "",   false, gChar, true },

    { "level",         "Volume",      -36.0f,    6.0f,   0.0f, "dB", false, gOut, true },
    { "pan",           "Pan",          -1.0f,    1.0f,   0.0f, "",   false, gOut, true },
    { "space",         "Space",         0.0f,    1.0f,   0.0f, "",   false, gOut, true },
    { "velSens",       "Velocity",      0.0f,    1.0f,   0.0f, "",   false, gOut, true },
    { "velTone",       "Vel Tone",      0.0f,    1.0f,   0.0f, "",   false, gOut, true },

    { "sampleLevel",   "Sample",        0.0f,    1.0f,   0.0f, "",   false, gSample, false },
    { "synthLevel",    "Synth",         0.0f,    1.0f,   0.0f, "",   false, gSample, false },
    { "sampleTune",    "Tune",        -24.0f,   24.0f,   0.0f, "st", false, gSample, false },
    { "sampleStart",   "Start",         0.0f,    0.9f,   0.0f, "",   false, gSample, false },
    { "sampleLength",  "Length",       10.0f,10000.0f, 800.0f, "ms", false, gSample, false },
    { "reverse",       "Reverse",       0.0f,    1.0f,   0.0f, "",   true,  gSample, false },

    { "note",          "MIDI Note",     0.0f,  127.0f,   0.0f, "",   true,  gTrigger, false },
    { "choke",         "Choke",         0.0f,    4.0f,   0.0f, "",   true,  gTrigger, false },

    // Channel strip: appended after everything else (host parameter order), kept when loading sounds or kits
    { "eqLow",         "Low",         -12.0f,   12.0f,   0.0f, "dB", false, gStrip, false },
    { "eqMidFreq",     "Mid Freq",    200.0f, 8000.0f,1000.0f, "Hz", false, gStrip, false },
    { "eqMid",         "Mid",         -12.0f,   12.0f,   0.0f, "dB", false, gStrip, false },
    { "eqHigh",        "High",        -12.0f,   12.0f,   0.0f, "dB", false, gStrip, false },
    { "compThresh",    "Threshold",   -48.0f,    0.0f,   0.0f, "dB", false, gStrip, false },
    { "compRatio",     "Ratio",         1.0f,   20.0f,   4.0f, ":1", false, gStrip, false },
    { "compAttack",    "Attack",        0.1f,  100.0f,  10.0f, "ms", false, gStrip, false },
    { "compRelease",   "Release",      10.0f, 1000.0f, 150.0f, "ms", false, gStrip, false },
    { "compMakeup",    "Makeup",        0.0f,   24.0f,   0.0f, "dB", false, gStrip, false },
    { "bus",           "Bus",           0.0f,    5.0f,   0.0f, "",   true,  gStrip, false },

    // Drum shape: appended last (host order after the strip); defaults change nothing
    { "sampleHold",    "Hold",          0.0f, 5000.0f, 300.0f, "ms", false, gShape, false },
    { "lowCut",        "Low Cut",      20.0f, 2000.0f, 150.0f, "Hz", false, gShape, false },
    { "highCut",       "High Cut",   1000.0f,20000.0f,6000.0f, "Hz", false, gShape, false },
    { "punch",         "Punch",        -1.0f,    1.0f,   0.0f, "",   false, gShape, false },
    { "sustain",       "Sustain",      -1.0f,    1.0f,   0.0f, "",   false, gShape, false },
    // Mic levels (Full packs: close mics, overheads, room kept apart); -40 dB = off
    { "micClose",      "Close Mic",   -40.0f,    6.0f,   0.0f, "dB", false, gShape, false },
    { "micOH",         "Overheads",   -40.0f,    6.0f,   0.0f, "dB", false, gShape, false },
    { "micRoom",       "Room Mic",    -40.0f,    6.0f,   0.0f, "dB", false, gShape, false },
    // Stereo width of a recorded hit: 0 = mono, 1 = as recorded (default, no change), 2 = wider
    { "width",         "Width",         0.0f,    2.0f,   1.0f, "",   false, gShape, false },
    // MIDI coming in for this drum (appended): velocity scaled and offset before it plays (grooves unchanged)
    { "inVelScale",    "MIDI Vel %",   10.0f,  300.0f,   0.0f, "%",  true,  gTrigger, false },
    { "inVelOffset",   "MIDI Vel +",  -64.0f,   64.0f,   0.0f, "",   true,  gTrigger, false },
};
constexpr int kNumSpecs = (int) (sizeof (kSpecs) / sizeof (kSpecs[0]));
constexpr int kNumShapeSpecs = 11;   // the specs appended after the strip (shape, then MIDI input)
constexpr int kFirstStripSpec = kNumSpecs - 10 - kNumShapeSpecs;   // host parameters for these come after the global ones

// Pointer-to-member table, same order as kSpecs
struct FieldRef { float PadParams::* f = nullptr; int PadParams::* i = nullptr; };
inline const FieldRef kFields[] {
    { &PadParams::bodyLevel }, { nullptr, &PadParams::material }, { &PadParams::bodyTune }, { &PadParams::bodyDecay },
    { &PadParams::bodyDamp }, { &PadParams::strike }, { &PadParams::hardness }, { &PadParams::wires }, { &PadParams::pedal },
    { &PadParams::pitch }, { &PadParams::pitchEnv }, { &PadParams::pitchDecay }, { &PadParams::shape },
    { &PadParams::fmRatio }, { &PadParams::fmAmount }, { &PadParams::fmDecay }, { &PadParams::toneLevel },
    { &PadParams::toneDecay },
    { &PadParams::noiseLevel }, { &PadParams::noiseDecay }, { &PadParams::metal }, { &PadParams::grain },
    { &PadParams::filterFreq }, { &PadParams::filterQ }, { &PadParams::filterEnv }, { &PadParams::filterEnvTime },
    { &PadParams::lfoRate }, { &PadParams::lfoPitch }, { &PadParams::lfoAmp }, { &PadParams::lfoFilter },
    { nullptr, &PadParams::repeats }, { &PadParams::repeatGap }, { &PadParams::chaos },
    { &PadParams::resPitch }, { &PadParams::resFeedback }, { &PadParams::resMix },
    { &PadParams::click }, { &PadParams::attack }, { &PadParams::drive }, { &PadParams::fold }, { &PadParams::crush },
    { &PadParams::level }, { &PadParams::pan }, { &PadParams::space }, { &PadParams::velSens }, { &PadParams::velTone },
    { &PadParams::sampleLevel }, { &PadParams::synthLevel }, { &PadParams::sampleTune }, { &PadParams::sampleStart },
    { &PadParams::sampleLength }, { nullptr, &PadParams::reverse },
    { nullptr, &PadParams::note }, { nullptr, &PadParams::choke },
    { &PadParams::eqLow }, { &PadParams::eqMidFreq }, { &PadParams::eqMid }, { &PadParams::eqHigh },
    { &PadParams::compThresh }, { &PadParams::compRatio }, { &PadParams::compAttack }, { &PadParams::compRelease },
    { &PadParams::compMakeup }, { nullptr, &PadParams::bus },
    { &PadParams::sampleHold }, { &PadParams::lowCut }, { &PadParams::highCut }, { &PadParams::punch }, { &PadParams::sustain },
    { &PadParams::micClose }, { &PadParams::micOH }, { &PadParams::micRoom }, { &PadParams::width },
    { nullptr, &PadParams::inVelScale }, { nullptr, &PadParams::inVelOffset },
};
static_assert (sizeof (kFields) / sizeof (kFields[0]) == sizeof (kSpecs) / sizeof (kSpecs[0]), "tables out of sync");

inline float getField (const PadParams& p, int i)
{
    const auto& r = kFields[i];
    return r.f != nullptr ? p.*(r.f) : (float) (p.*(r.i));
}

inline void setField (PadParams& p, int i, float v)
{
    const auto& r = kFields[i];
    if (r.f != nullptr) p.*(r.f) = v;
    else                p.*(r.i) = (int) std::lround (v);
}

inline int fieldIndex (const char* id)
{
    for (int i = 0; i < kNumSpecs; ++i)
        if (std::string_view (kSpecs[i].id) == id)
            return i;
    return -1;
}

inline const char* groupName (int g)
{
    static const char* n[kNumGroups] { "ACOUSTIC BODY", "TONE (electronic)", "NOISE / METAL", "MOTION", "RESONATOR", "CHARACTER",
                                       "OUTPUT", "YOUR SAMPLE", "TRIGGER", "CHANNEL STRIP (EQ + compressor, before Space)",
                                       "DRUM SHAPE (hold, cuts, transients)" };
    return n[g];
}
} // namespace perc
