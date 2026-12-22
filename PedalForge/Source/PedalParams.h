#pragma once
// PedalForge parameter table: plain C++, shared by the engine, the plugin and the tests.
#include <array>
#include <string_view>
#include <cmath>
#include <algorithm>

namespace pedal
{
// New modules are appended so chain orders saved by older versions keep their meaning.
enum ModuleId { mGate, mSwell, mWah, mVibe, mPhaser, mFlanger, mChorus, mTrem, mRotary, mDelay, mReverb,
                mPedalWah, mHarm, mLoop, mBass, mSlicer, mStepFilter, mArp, mCrush, mRing, mFreeze, mSynth, kNumModules };
// pseudo-modules for parameters that belong to the routing blocks
inline constexpr int kSplitBlock = -2, kMergeBlock = -3;
// lanes: where a pedal sits. Pre -> Split -> (Path A || Path B) -> Merge -> Post
enum Lane { kLanePre = 0, kLaneA = 1, kLaneB = 2, kLanePost = 3 };

struct ModuleInfo
{
    const char* name;
    const char* shortName;
    const char* placement;   // where it usually goes relative to the amp
    unsigned colour;         // pedal enclosure colour (ARGB)
};

inline const ModuleInfo kModules[kNumModules] {
    { "Noise Gate",      "GATE",    "Before the amp (first in chain)", 0xff3a3f47 },
    { "Auto Swell",      "SWELL",   "Before the amp",                  0xff6b5b95 },
    { "Envelope Filter", "ENV",     "Before the amp",                  0xffc0392b },
    { "Uni-Vibe",        "VIBE",    "Before the amp (into some drive)", 0xff8e44ad },
    { "Phaser",          "PHASE",   "Before the amp",                  0xffe67e22 },
    { "Flanger",         "FLANGE",  "Before or after the amp",         0xff7f8c8d },
    { "Chorus",          "CHORUS",  "Before or after the amp",         0xff2980b9 },
    { "Tremolo",         "TREM",    "After the amp (or before)",       0xff16a085 },
    { "Rotary",          "ROTARY",  "After the amp",                   0xff8d6e63 },
    { "Delay",           "DELAY",   "After the amp",                   0xff27ae60 },
    { "Reverb",          "VERB",    "After the amp (last)",            0xff34495e },
    { "Wah",             "WAH",     "Before the amp",                  0xff1f1f1f },
    { "Harmonizer",      "HARM",    "Before or after the amp (clean signal tracks best)", 0xffd4a017 },
    { "FX Loop",         "LOOP",    "Where the amp goes: put your TONE3000 / amp plugin in here", 0xff6f757e },
    { "Bass",            "BASS",    "Before the amp, first after the tuner (a clean signal tracks best)", 0xff1f3a5f },
    { "Slicer",          "SLICE",   "After the amp (chops the whole sound in time)", 0xffb3262e },
    { "Step Filter",     "STEP",    "Before or after the amp",          0xff1e8a7a },
    { "Arpeggiator",     "ARP",     "Before the amp (a clean signal works best)", 0xff4d7f9a },
    { "Bit Crusher",     "CRUSH",   "Before or after the amp",          0xff5d6d3e },
    { "Ring Mod",        "RING",    "Before the amp (or after for a cleaner clang)", 0xff9c3d54 },
    { "Freeze",          "FREEZE",  "After the amp (or before it, into the amp)", 0xff4a90b8 },
    { "Guitar Synth",    "SYNTH",   "Before the amp (a clean signal tracks best)", 0xff6c3483 },
};

enum ParamKind { kFloat, kBool, kChoice };

#define RATES "1/4|1/8|1/8T|1/16|1/16T|1/32"
#define SCALES "Major (Ionian)|Dorian|Phrygian|Lydian|Mixolydian|Minor (Aeolian)|Locrian|Harmonic Minor|Melodic Minor|Major Pentatonic|Minor Pentatonic|Blues"
#define INTERVALS "Off|-Oct|-6th|-5th|-4th|-3rd|-2nd|Unison|+2nd|+3rd|+4th|+5th|+6th|+7th|+Oct|+Oct+3rd|+Oct+5th|+2 Oct"
// scale steps (in 7-note units) for each interval choice above; index 0 = Off
inline constexpr int kIntervalDegrees[18] { 0, -7, -5, -4, -3, -2, -1, 0, 1, 2, 3, 4, 5, 6, 7, 9, 11, 14 };

struct ParamSpec
{
    const char* id;
    const char* name;
    int module;           // -1 = global, -2 = split block, -3 = merge block
    ParamKind kind;
    float min, max, def, centre;   // centre <= 0: linear
    const char* unit;
    const char* choices;  // '|' separated, for kChoice
};

// Order matters: ParamIndex below must match this table.
inline const ParamSpec kParams[] {
    // global
    { "inGain",      "Input",          -1, kFloat, -24, 24, 0, 0, "dB", nullptr },
    { "outGain",     "Output",         -1, kFloat, -24, 24, 0, 0, "dB", nullptr },
    { "trails",      "Trails",         -1, kBool,  0, 1, 1, 0, "", nullptr },
    { "width",       "Stereo Width",   -1, kFloat, 0, 2, 1, 0, "x", nullptr },
    { "balance",     "Balance",        -1, kFloat, -1, 1, 0, 0, "", nullptr },
    // gate
    { "gateOn",      "Gate On",        mGate, kBool, 0, 1, 0, 0, "", nullptr },
    { "gateThresh",  "Threshold",      mGate, kFloat, -90, -20, -60, 0, "dB", nullptr },
    { "gateRelease", "Release",        mGate, kFloat, 10, 1000, 120, 150, "ms", nullptr },
    { "gateRange",   "Range",          mGate, kFloat, -90, 0, -70, 0, "dB", nullptr },
    // swell
    { "swellOn",     "Swell On",       mSwell, kBool, 0, 1, 0, 0, "", nullptr },
    { "swellRise",   "Rise",           mSwell, kFloat, 30, 3000, 600, 500, "ms", nullptr },
    { "swellSens",   "Sensitivity",    mSwell, kFloat, -60, -10, -40, 0, "dB", nullptr },
    // envelope filter
    { "wahOn",       "Env Filter On",  mWah, kBool, 0, 1, 0, 0, "", nullptr },
    { "wahSens",     "Sensitivity",    mWah, kFloat, 0, 1, 0.6f, 0, "", nullptr },
    { "wahFreq",     "Range",          mWah, kFloat, 100, 2000, 300, 500, "Hz", nullptr },
    { "wahQ",        "Peak",           mWah, kFloat, 0.5f, 12, 5, 3, "", nullptr },
    { "wahDecay",    "Decay",          mWah, kFloat, 20, 600, 120, 120, "ms", nullptr },
    { "wahMode",     "Mode",           mWah, kChoice, 0, 1, 0, 0, "", "Low-pass|Band-pass" },
    { "wahDir",      "Direction",      mWah, kChoice, 0, 1, 0, 0, "", "Up|Down" },
    { "wahMix",      "Mix",            mWah, kFloat, 0, 1, 1, 0, "", nullptr },
    // uni-vibe
    { "vibeOn",      "Vibe On",        mVibe, kBool, 0, 1, 0, 0, "", nullptr },
    { "vibeSpeed",   "Speed",          mVibe, kFloat, 0.3f, 12, 3, 3, "Hz", nullptr },
    { "vibeIntensity","Intensity",     mVibe, kFloat, 0, 1, 0.7f, 0, "", nullptr },
    { "vibeMode",    "Mode",           mVibe, kChoice, 0, 1, 0, 0, "", "Chorus|Vibrato" },
    { "vibeLevel",   "Volume",         mVibe, kFloat, -12, 12, 0, 0, "dB", nullptr },
    // phaser
    { "phaserOn",    "Phaser On",      mPhaser, kBool, 0, 1, 0, 0, "", nullptr },
    { "phRate",      "Rate",           mPhaser, kFloat, 0.03f, 10, 0.4f, 1, "Hz", nullptr },
    { "phDepth",     "Depth",          mPhaser, kFloat, 0, 1, 0.8f, 0, "", nullptr },
    { "phFeedback",  "Feedback",       mPhaser, kFloat, 0, 0.9f, 0.3f, 0, "", nullptr },
    { "phStages",    "Stages",         mPhaser, kChoice, 0, 3, 0, 0, "", "4|6|8|12" },
    { "phCenter",    "Center",         mPhaser, kFloat, 0, 1, 0.5f, 0, "", nullptr },
    { "phMix",       "Mix",            mPhaser, kFloat, 0, 1, 0.5f, 0, "", nullptr },
    { "phSpread",    "Stereo",         mPhaser, kFloat, 0, 1, 0, 0, "", nullptr },
    // flanger
    { "flangerOn",   "Flanger On",     mFlanger, kBool, 0, 1, 0, 0, "", nullptr },
    { "flRate",      "Rate",           mFlanger, kFloat, 0.02f, 5, 0.25f, 0.5f, "Hz", nullptr },
    { "flDepth",     "Depth",          mFlanger, kFloat, 0, 1, 0.7f, 0, "", nullptr },
    { "flManual",    "Manual",         mFlanger, kFloat, 0.3f, 10, 2.5f, 2, "ms", nullptr },
    { "flFeedback",  "Feedback",       mFlanger, kFloat, -0.95f, 0.95f, 0.5f, 0, "", nullptr },
    { "flMix",       "Mix",            mFlanger, kFloat, 0, 1, 0.5f, 0, "", nullptr },
    { "flSpread",    "Stereo",         mFlanger, kFloat, 0, 1, 0.5f, 0, "", nullptr },
    // chorus
    { "chorusOn",    "Chorus On",      mChorus, kBool, 0, 1, 0, 0, "", nullptr },
    { "chRate",      "Rate",           mChorus, kFloat, 0.05f, 6, 0.8f, 1, "Hz", nullptr },
    { "chDepth",     "Depth",          mChorus, kFloat, 0, 1, 0.5f, 0, "", nullptr },
    { "chVoices",    "Voices",         mChorus, kChoice, 0, 2, 1, 0, "", "1|2|3" },
    { "chTone",      "Tone",           mChorus, kFloat, 0, 1, 0.6f, 0, "", nullptr },
    { "chMix",       "Mix",            mChorus, kFloat, 0, 1, 0.5f, 0, "", nullptr },
    { "chWidth",     "Width",          mChorus, kFloat, 0, 1, 0.7f, 0, "", nullptr },
    // tremolo
    { "tremOn",      "Tremolo On",     mTrem, kBool, 0, 1, 0, 0, "", nullptr },
    { "trRate",      "Rate",           mTrem, kFloat, 0.5f, 15, 5, 4, "Hz", nullptr },
    { "trDepth",     "Depth",          mTrem, kFloat, 0, 1, 0.6f, 0, "", nullptr },
    { "trShape",     "Shape",          mTrem, kChoice, 0, 4, 0, 0, "", "Sine|Triangle|Square|Harmonic|Opto" },
    { "trSync",      "Sync",           mTrem, kChoice, 0, 5, 0, 0, "", "Off|1/4|1/8|1/8T|1/16|1/16T" },
    { "trStereo",    "Stereo",         mTrem, kFloat, 0, 1, 0, 0, "", nullptr },
    // rotary
    { "rotaryOn",    "Rotary On",      mRotary, kBool, 0, 1, 0, 0, "", nullptr },
    { "rtSpeed",     "Speed",          mRotary, kChoice, 0, 2, 1, 0, "", "Brake|Slow|Fast" },
    { "rtAccel",     "Ramp",           mRotary, kFloat, 0.25f, 3, 1, 1, "x", nullptr },
    { "rtBalance",   "Horn/Drum",      mRotary, kFloat, -1, 1, 0, 0, "", nullptr },
    { "rtSpread",    "Mic Spread",     mRotary, kFloat, 0, 1, 0.7f, 0, "", nullptr },
    { "rtDrive",     "Drive",          mRotary, kFloat, 0, 1, 0.2f, 0, "", nullptr },
    { "rtMix",       "Mix",            mRotary, kFloat, 0, 1, 1, 0, "", nullptr },
    // delay
    { "delayOn",     "Delay On",       mDelay, kBool, 0, 1, 1, 0, "", nullptr },
    { "dlTime",      "Time",           mDelay, kFloat, 20, 2500, 380, 400, "ms", nullptr },
    { "dlSync",      "Sync",           mDelay, kChoice, 0, 8, 0, 0, "", "Off|1/2|1/4.|1/4|1/8.|1/4T|1/8|1/8T|1/16" },
    { "dlFeedback",  "Feedback",       mDelay, kFloat, 0, 1.05f, 0.35f, 0, "", nullptr },
    { "dlMix",       "Mix",            mDelay, kFloat, 0, 1, 0.3f, 0, "", nullptr },
    { "dlTone",      "Tone",           mDelay, kFloat, 0, 1, 0.5f, 0, "", nullptr },
    { "dlMod",       "Mod",            mDelay, kFloat, 0, 1, 0.2f, 0, "", nullptr },
    { "dlMode",      "Type",           mDelay, kChoice, 0, 7, 2, 0, "", "Digital|Analog|Tape|Reverse|Lo-Fi|Crystal|Multi-Tap|Cloud" },
    { "dlStereo",    "Stereo",         mDelay, kChoice, 0, 3, 2, 0, "", "Stereo|Ping-Pong|Wide|Mono" },
    { "dlSpread",    "Spread",         mDelay, kFloat, 0, 1, 0.7f, 0, "", nullptr },
    { "dlDuck",      "Duck",           mDelay, kFloat, 0, 1, 0, 0, "", nullptr },
    // reverb
    { "reverbOn",    "Reverb On",      mReverb, kBool, 0, 1, 1, 0, "", nullptr },
    { "rvMode",      "Type",           mReverb, kChoice, 0, 12, 1, 0, "", "Spring|Plate|Room|Chamber|Hall|Cathedral|Shimmer|Gated|Reverse|Bloom|Cloud|Swell|Chorale" },
    { "rvDecay",     "Decay",          mReverb, kFloat, 0, 1, 0.5f, 0, "", nullptr },
    { "rvPredelay",  "Pre-delay",      mReverb, kFloat, 0, 250, 20, 40, "ms", nullptr },
    { "rvTone",      "Tone",           mReverb, kFloat, 0, 1, 0.5f, 0, "", nullptr },
    { "rvMix",       "Mix",            mReverb, kFloat, 0, 1, 0.25f, 0, "", nullptr },
    { "rvMod",       "Mod",            mReverb, kFloat, 0, 1, 0.3f, 0, "", nullptr },
    { "rvShimmer",   "Character",      mReverb, kFloat, 0, 1, 0.4f, 0, "", nullptr },
    { "rvWidth",     "Width",          mReverb, kFloat, 0, 1, 1, 0, "", nullptr },
    { "rvLowCut",    "Low Cut",        mReverb, kFloat, 20, 600, 120, 150, "Hz", nullptr },
    // wah pedal
    { "pwOn",        "Wah On",         mPedalWah, kBool, 0, 1, 0, 0, "", nullptr },
    { "pwPedal",     "Pedal",          mPedalWah, kFloat, 0, 1, 0.5f, 0, "", nullptr },
    { "pwMode",      "Mode",           mPedalWah, kChoice, 0, 2, 0, 0, "", "Pedal|Auto|Envelope" },
    { "pwModel",     "Voicing",        mPedalWah, kChoice, 0, 2, 0, 0, "", "Cry Baby|Vox|Wide" },
    { "pwRate",      "Auto Rate",      mPedalWah, kFloat, 0.1f, 8, 1.5f, 1.5f, "Hz", nullptr },
    { "pwSens",      "Env Sens",       mPedalWah, kFloat, 0, 1, 0.6f, 0, "", nullptr },
    { "pwQ",         "Resonance",      mPedalWah, kFloat, 0.5f, 2, 1, 1, "x", nullptr },
    { "pwLevel",     "Volume",         mPedalWah, kFloat, -12, 12, 0, 0, "dB", nullptr },
    // harmonizer
    { "hmOn",        "Harmonizer On",  mHarm, kBool, 0, 1, 0, 0, "", nullptr },
    { "hmKey",       "Key",            mHarm, kChoice, 0, 11, 4, 0, "", "C|C#|D|D#|E|F|F#|G|G#|A|A#|B" },
    { "hmMode",      "Scale",          mHarm, kChoice, 0, 12, 5, 0, "",
      "Major (Ionian)|Dorian|Phrygian|Lydian|Mixolydian|Minor (Aeolian)|Locrian|Harmonic Minor|Melodic Minor|Major Pentatonic|Minor Pentatonic|Blues|Chromatic (fixed)" },
    { "hmV1",        "Voice 1",        mHarm, kChoice, 0, 17, 9, 0, "", INTERVALS },
    { "hmV1Level",   "V1 Level",       mHarm, kFloat, 0, 1, 0.7f, 0, "", nullptr },
    { "hmV1Pan",     "V1 Pan",         mHarm, kFloat, -1, 1, -0.6f, 0, "", nullptr },
    { "hmV2",        "Voice 2",        mHarm, kChoice, 0, 17, 0, 0, "", INTERVALS },
    { "hmV2Level",   "V2 Level",       mHarm, kFloat, 0, 1, 0.6f, 0, "", nullptr },
    { "hmV2Pan",     "V2 Pan",         mHarm, kFloat, -1, 1, 0.6f, 0, "", nullptr },
    { "hmDry",       "Dry",            mHarm, kFloat, 0, 1, 1, 0, "", nullptr },
    { "hmDetune",    "Detune",         mHarm, kFloat, 0, 30, 6, 0, "ct", nullptr },
    { "hmOnset",     "Onset",          mHarm, kChoice, 0, 1, 0, 0, "", "Slide to the harmony|Silent until found" },
    { "hmGlide",     "Glide",          mHarm, kFloat, 0, 200, 30, 50, "ms", nullptr },
    // stereo position of each stereo effect's own signal (the dry guitar stays where it is)
    { "phPan",       "Pan",            mPhaser, kFloat, -1, 1, 0, 0, "", nullptr },
    { "flPan",       "Pan",            mFlanger, kFloat, -1, 1, 0, 0, "", nullptr },
    { "chPan",       "Pan",            mChorus, kFloat, -1, 1, 0, 0, "", nullptr },
    { "trPan",       "Pan",            mTrem, kFloat, -1, 1, 0, 0, "", nullptr },
    { "rtPan",       "Pan",            mRotary, kFloat, -1, 1, 0, 0, "", nullptr },
    { "dlPan",       "Pan",            mDelay, kFloat, -1, 1, 0, 0, "", nullptr },
    { "rvPan",       "Pan",            mReverb, kFloat, -1, 1, 0, 0, "", nullptr },
    // FX loop: hosts another plugin (e.g. TONE3000) inside the chain
    // reverb, more controls
    { "rvSize",      "Size",           mReverb, kFloat, 0, 1, 0.5f, 0, "", nullptr },
    { "rvDiffusion", "Diffusion",      mReverb, kFloat, 0, 1, 0.75f, 0, "", nullptr },
    { "rvBass",      "Bass",           mReverb, kFloat, 0.5f, 2, 1.2f, 1, "x", nullptr },
    { "rvModRate",   "Mod Rate",       mReverb, kFloat, 0.05f, 5, 0.6f, 0.8f, "Hz", nullptr },
    { "loopOn",      "FX Loop On",     mLoop, kBool, 0, 1, 1, 0, "", nullptr },
    { "lpSend",      "Send",           mLoop, kFloat, -24, 24, 0, 0, "dB", nullptr },
    { "lpReturn",    "Return",         mLoop, kFloat, -24, 24, 0, 0, "dB", nullptr },
    { "lpMix",       "Mix",            mLoop, kFloat, 0, 1, 1, 0, "", nullptr },
    { "lpPhase",     "Flip Phase",     mLoop, kBool, 0, 1, 0, 0, "", nullptr },
    // bass: turns the guitar into a bass an octave (or two) down
    { "bsOn",        "Bass On",        mBass, kBool, 0, 1, 0, 0, "", nullptr },
    { "bsOctave",    "Octave",         mBass, kChoice, 0, 1, 0, 0, "", "-1 Oct|-2 Oct" },
    { "bsBass",      "Bass",           mBass, kFloat, 0, 1, 0.8f, 0, "", nullptr },
    { "bsSub",       "Sub",            mBass, kFloat, 0, 1, 0.3f, 0, "", nullptr },
    { "bsDry",       "Guitar",         mBass, kFloat, 0, 1, 0, 0, "", nullptr },
    { "bsTone",      "Tone",           mBass, kFloat, 150, 4000, 900, 800, "Hz", nullptr },
    { "bsSquash",    "Squash",         mBass, kFloat, 0, 1, 0.4f, 0, "", nullptr },
    { "bsLevel",     "Volume",         mBass, kFloat, -12, 12, 0, 0, "dB", nullptr },
    { "bsPlaying",   "Playing",        mBass, kChoice, 0, 1, 0, 0, "", "Single notes|Chords" },
    // harmonizer, later: every note of a chord gets its own harmony (the last knob of the type, see typeKnobs)
    { "hmPlaying",   "Playing",        mHarm, kChoice, 0, 1, 0, 0, "", "Single notes|Chords" },
    // slicer: chops the sound to a rhythm, in time with the song
    { "slOn",        "Slicer On",      mSlicer, kBool, 0, 1, 0, 0, "", nullptr },
    { "slPattern",   "Pattern",        mSlicer, kChoice, 0, 15, 7, 0, "",
      "8ths|16ths|Gallop|Reverse Gallop|Off-beats|Dotted|Triplets|Trance 1|Trance 2|Trance 3|Half Time|Syncopated|3-3-2|Five of Eight|Seven of 16|Build-up" },
    { "slRate",      "Rate",           mSlicer, kChoice, 0, 5, 3, 0, "", RATES },
    { "slDepth",     "Depth",          mSlicer, kFloat, 0, 1, 1, 0, "", nullptr },
    { "slGate",      "Length",         mSlicer, kFloat, 0.1f, 1, 0.7f, 0, "", nullptr },
    { "slSmooth",    "Smooth",         mSlicer, kFloat, 0.5f, 30, 3, 5, "ms", nullptr },
    { "slSwing",     "Swing",          mSlicer, kFloat, 0, 0.6f, 0, 0, "", nullptr },
    { "slStereo",    "Ping-Pong",      mSlicer, kFloat, 0, 1, 0, 0, "", nullptr },
    { "slLevel",     "Volume",         mSlicer, kFloat, -12, 12, 0, 0, "dB", nullptr },
    // step filter: a filter that jumps (or slides) to a new cutoff every step
    { "sfOn",        "Step Filter On", mStepFilter, kBool, 0, 1, 0, 0, "", nullptr },
    { "sfPattern",   "Pattern",        mStepFilter, kChoice, 0, 11, 4, 0, "",
      "Up|Down|Up-Down|Octaves|Acid 1|Acid 2|Pulse|Wobble|Funk|Skip|Random Walk|Stairs" },
    { "sfRate",      "Rate",           mStepFilter, kChoice, 0, 5, 3, 0, "", RATES },
    { "sfLow",       "Low",            mStepFilter, kFloat, 80, 2000, 300, 400, "Hz", nullptr },
    { "sfHigh",      "High",           mStepFilter, kFloat, 500, 12000, 3000, 2500, "Hz", nullptr },
    { "sfReso",      "Resonance",      mStepFilter, kFloat, 0, 1, 0.6f, 0, "", nullptr },
    { "sfGlide",     "Glide",          mStepFilter, kFloat, 0, 1, 0.2f, 0, "", nullptr },
    { "sfType",      "Type",           mStepFilter, kChoice, 0, 2, 0, 0, "", "Low-pass|Band-pass|High-pass" },
    { "sfDrive",     "Drive",          mStepFilter, kFloat, 0, 1, 0.2f, 0, "", nullptr },
    { "sfMix",       "Mix",            mStepFilter, kFloat, 0, 1, 1, 0, "", nullptr },
    // arpeggiator: plays your note (or chord) as a moving arpeggio, in time
    { "arOn",        "Arpeggiator On", mArp, kBool, 0, 1, 0, 0, "", nullptr },
    { "arChord",     "Chord",          mArp, kChoice, 0, 9, 0, 0, "",
      "Major|Minor|Power|Octaves|Sus4|Major 7|Minor 7|Dom 7|In key: triad|In key: 7th" },
    { "arPattern",   "Pattern",        mArp, kChoice, 0, 4, 0, 0, "", "Up|Down|Up-Down|Random|Bounce" },
    { "arRate",      "Rate",           mArp, kChoice, 0, 5, 3, 0, "", RATES },
    { "arRange",     "Octaves",        mArp, kChoice, 0, 2, 0, 0, "", "1|2|3" },
    { "arGate",      "Length",         mArp, kFloat, 0.2f, 1, 0.8f, 0, "", nullptr },
    { "arGlide",     "Glide",          mArp, kFloat, 0, 1, 0, 0, "", nullptr },
    { "arKey",       "Key",            mArp, kChoice, 0, 11, 4, 0, "", "C|C#|D|D#|E|F|F#|G|G#|A|A#|B" },
    { "arScale",     "Scale",          mArp, kChoice, 0, 11, 5, 0, "", SCALES },
    { "arDry",       "Dry",            mArp, kFloat, 0, 1, 0.3f, 0, "", nullptr },
    { "arLevel",     "Arp Level",      mArp, kFloat, 0, 1, 1, 0, "", nullptr },
    { "crushOn",     "Bit Crusher On", mCrush, kBool, 0, 1, 0, 0, "", nullptr },
    { "bcBits",      "Bits",           mCrush, kFloat, 2, 16, 6, 0, "bit", nullptr },
    { "bcRate",      "Rate",           mCrush, kFloat, 400, 44100, 8000, 6000, "Hz", nullptr },
    { "bcTone",      "Tone",           mCrush, kFloat, 800, 20000, 12000, 4000, "Hz", nullptr },
    { "bcMix",       "Mix",            mCrush, kFloat, 0, 1, 1, 0, "", nullptr },
    { "bcLevel",     "Volume",         mCrush, kFloat, -12, 12, 0, 0, "dB", nullptr },
    { "ringOn",      "Ring Mod On",    mRing, kBool, 0, 1, 0, 0, "", nullptr },
    { "rmCarrier",   "Carrier",        mRing, kChoice, 0, 1, 0, 0, "", "Fixed|Your note" },
    { "rmFreq",      "Frequency",      mRing, kFloat, 20, 3000, 440, 300, "Hz", nullptr },
    { "rmInterval",  "Interval",       mRing, kChoice, 0, 7, 2, 0, "",
      "Unison|Octave down|Fifth up|Octave up|Octave + fifth|Two octaves up|Tritone up|Minor third up" },
    { "rmLfoRate",   "LFO Rate",       mRing, kFloat, 0.1f, 12, 2, 2, "Hz", nullptr },
    { "rmLfoDepth",  "LFO Depth",      mRing, kFloat, 0, 1, 0, 0, "", nullptr },
    { "rmMix",       "Mix",            mRing, kFloat, 0, 1, 0.6f, 0, "", nullptr },
    { "freezeOn",    "Freeze On",      mFreeze, kBool, 0, 1, 0, 0, "", nullptr },
    { "fzMode",      "Mode",           mFreeze, kChoice, 0, 2, 0, 0, "", "Hold|Every note|Stack" },
    { "fzRise",      "Rise",           mFreeze, kFloat, 5, 3000, 150, 300, "ms", nullptr },
    { "fzFall",      "Fall",           mFreeze, kFloat, 20, 5000, 600, 600, "ms", nullptr },
    { "fzTone",      "Tone",           mFreeze, kFloat, 500, 20000, 8000, 3000, "Hz", nullptr },
    { "fzLevel",     "Freeze Level",   mFreeze, kFloat, 0, 1.5f, 0.6f, 0, "", nullptr },
    { "fzDry",       "Dry",            mFreeze, kFloat, 0, 1, 1, 0, "", nullptr },
    { "synthOn",     "Guitar Synth On", mSynth, kBool, 0, 1, 0, 0, "", nullptr },
    { "gsNotes",     "Notes",          mSynth, kChoice, 0, 1, 0, 0, "", "One at a time|Chords" },
    { "gsWave",      "Wave",           mSynth, kChoice, 0, 3, 0, 0, "", "Saw|Square|Sine|Two saws" },
    { "gsOctave",    "Octave",         mSynth, kChoice, 0, 3, 2, 0, "", "-2|-1|0|+1" },
    { "gsSub",       "Sub",            mSynth, kFloat, 0, 1, 0.3f, 0, "", nullptr },
    { "gsFilter",    "Filter",         mSynth, kFloat, 100, 10000, 1500, 1200, "Hz", nullptr },
    { "gsReso",      "Resonance",      mSynth, kFloat, 0, 1, 0.3f, 0, "", nullptr },
    { "gsSweep",     "Sweep",          mSynth, kFloat, 0, 1, 0.5f, 0, "", nullptr },
    { "gsDecay",     "Decay",          mSynth, kFloat, 20, 3000, 300, 300, "ms", nullptr },
    { "gsAttack",    "Attack",         mSynth, kFloat, 1, 3000, 5, 150, "ms", nullptr },
    { "gsGlide",     "Glide",          mSynth, kFloat, 0, 500, 0, 0, "ms", nullptr },
    { "gsDry",       "Dry",            mSynth, kFloat, 0, 1, 0, 0, "", nullptr },
    { "gsLevel",     "Synth Level",    mSynth, kFloat, 0, 1.5f, 1, 0, "", nullptr },
    // routing (Helix style): Split -> Path A / Path B -> Merge. module -2 = Split block, -3 = Merge block
    { "spType",      "Split Type",     kSplitBlock, kChoice, 0, 2, 0, 0, "", "Y Split|A/B Route|Crossover" },
    { "spRoute",     "Route To",       kSplitBlock, kFloat, -1, 1, 0, 0, "", nullptr },
    { "spFreq",      "Crossover",      kSplitBlock, kFloat, 80, 4000, 500, 500, "Hz", nullptr },
    { "mgALevel",    "A Level",        kMergeBlock, kFloat, -24, 12, 0, 0, "dB", nullptr },
    { "mgAPan",      "A Pan",          kMergeBlock, kFloat, -1, 1, 0, 0, "", nullptr },
    { "mgBLevel",    "B Level",        kMergeBlock, kFloat, -24, 12, 0, 0, "dB", nullptr },
    { "mgBPan",      "B Pan",          kMergeBlock, kFloat, -1, 1, 0, 0, "", nullptr },
    { "mgBPhase",    "B Polarity Flip", kMergeBlock, kBool, 0, 1, 0, 0, "", nullptr },
};

enum ParamIndex
{
    pInGain, pOutGain, pTrails, pWidth, pBalance,
    pGateOn, pGateThresh, pGateRelease, pGateRange,
    pSwellOn, pSwellRise, pSwellSens,
    pWahOn, pWahSens, pWahFreq, pWahQ, pWahDecay, pWahMode, pWahDir, pWahMix,
    pVibeOn, pVibeSpeed, pVibeIntensity, pVibeMode, pVibeLevel,
    pPhaserOn, pPhRate, pPhDepth, pPhFeedback, pPhStages, pPhCenter, pPhMix, pPhSpread,
    pFlangerOn, pFlRate, pFlDepth, pFlManual, pFlFeedback, pFlMix, pFlSpread,
    pChorusOn, pChRate, pChDepth, pChVoices, pChTone, pChMix, pChWidth,
    pTremOn, pTrRate, pTrDepth, pTrShape, pTrSync, pTrStereo,
    pRotaryOn, pRtSpeed, pRtAccel, pRtBalance, pRtSpread, pRtDrive, pRtMix,
    pDelayOn, pDlTime, pDlSync, pDlFeedback, pDlMix, pDlTone, pDlMod, pDlMode, pDlStereo, pDlSpread, pDlDuck,
    pReverbOn, pRvMode, pRvDecay, pRvPredelay, pRvTone, pRvMix, pRvMod, pRvShimmer, pRvWidth, pRvLowCut,
    pPwOn, pPwPedal, pPwMode, pPwModel, pPwRate, pPwSens, pPwQ, pPwLevel,
    pHmOn, pHmKey, pHmMode, pHmV1, pHmV1Level, pHmV1Pan, pHmV2, pHmV2Level, pHmV2Pan, pHmDry, pHmDetune, pHmOnset, pHmGlide,
    pPhPan, pFlPan, pChPan, pTrPan, pRtPan, pDlPan, pRvPan,
    pRvSize, pRvDiffusion, pRvBass, pRvModRate,
    pLoopOn, pLpSend, pLpReturn, pLpMix, pLpPhase,
    pBsOn, pBsOctave, pBsBass, pBsSub, pBsDry, pBsTone, pBsSquash, pBsLevel, pBsPlaying,
    pHmPlaying,
    pSlOn, pSlPattern, pSlRate, pSlDepth, pSlGate, pSlSmooth, pSlSwing, pSlStereo, pSlLevel,
    pSfOn, pSfPattern, pSfRate, pSfLow, pSfHigh, pSfReso, pSfGlide, pSfType, pSfDrive, pSfMix,
    pArOn, pArChord, pArPattern, pArRate, pArRange, pArGate, pArGlide, pArKey, pArScale, pArDry, pArLevel,
    pCrushOn, pBcBits, pBcRate, pBcTone, pBcMix, pBcLevel,
    pRingOn, pRmCarrier, pRmFreq, pRmInterval, pRmLfoRate, pRmLfoDepth, pRmMix,
    pFreezeOn, pFzMode, pFzRise, pFzFall, pFzTone, pFzLevel, pFzDry,
    pSynthOn, pGsNotes, pGsWave, pGsOctave, pGsSub, pGsFilter, pGsReso, pGsSweep, pGsDecay, pGsAttack, pGsGlide, pGsDry, pGsLevel,
    pSpType, pSpRoute, pSpFreq, pMgALevel, pMgAPan, pMgBLevel, pMgBPan, pMgBPhase,
    kNumParams
};
static_assert (sizeof (kParams) / sizeof (kParams[0]) == kNumParams, "param table and enum out of sync");

// the on/off switch of each module
inline constexpr int kOnParam[kNumModules] { pGateOn, pSwellOn, pWahOn, pVibeOn, pPhaserOn, pFlangerOn,
                                             pChorusOn, pTremOn, pRotaryOn, pDelayOn, pReverbOn, pPwOn, pHmOn, pLoopOn, pBsOn,
                                             pSlOn, pSfOn, pArOn, pCrushOn, pRingOn, pFreezeOn, pSynthOn };

// ---------------------------------------------------------------- the board: pedal slots and splits
// The board holds up to kMaxSlots pedals. Each slot can hold any pedal type, so a type can be used several
// times. A slot's automatable controls are generic: knob k of a slot is the k-th control of whatever pedal
// sits there (typeKnobs). The table above stays the per-type definition (ranges, defaults, names), and the
// effect code still reads its settings by ParamIndex from a per-pedal copy of the table.
// Splits ("joints") have fixed parameter blocks: the 8 entries pSpType..pMgBPhase, one block per split.
inline constexpr int kMaxSlots = 24, kSlotKnobs = 14, kMaxSplits = 8;
inline constexpr int kSplitFirst = pSpType, kSplitParams = 8;
static_assert (pMgBPhase - pSpType + 1 == kSplitParams, "split parameters must stay together");

struct TypeKnobs { int count = 0; int param[kSlotKnobs] {}; };
// knob list of each pedal type: all its parameters except the on switch, in table order
inline const std::array<TypeKnobs, kNumModules>& typeKnobs()
{
    static const std::array<TypeKnobs, kNumModules> t = []
    {
        std::array<TypeKnobs, kNumModules> r {};
        for (int i = 0; i < kNumParams; ++i)
        {
            const int m = kParams[i].module;
            if (m < 0 || i == kOnParam[m]) continue;
            auto& k = r[(size_t) m];
            if (k.count < kSlotKnobs) k.param[k.count++] = i;
        }
        return r;
    }();
    return t;
}

// normalised (0..1) <-> real value; floats with a centre use the same skew as JUCE's setSkewForCentre
inline float skewOf (const ParamSpec& s)
{
    return std::log (0.5f) / std::log ((s.centre - s.min) / (s.max - s.min));
}
inline float toNorm (const ParamSpec& s, float v)
{
    const float n = std::clamp ((v - s.min) / (s.max - s.min), 0.0f, 1.0f);
    if (s.kind != kFloat) return std::round (n * (s.max - s.min)) / (s.max - s.min);
    return s.centre > 0.0f ? std::pow (n, skewOf (s)) : n;
}
inline float fromNorm (const ParamSpec& s, float n)
{
    n = std::clamp (n, 0.0f, 1.0f);
    if (s.kind != kFloat) return s.min + std::round (n * (s.max - s.min));
    if (s.centre > 0.0f) n = n <= 0.0f ? 0.0f : std::exp (std::log (n) / skewOf (s));
    return s.min + (s.max - s.min) * n;
}

// a slot's values (on switch + knobs, normalised) written into a full parameter table (out = kNumParams floats)
inline void slotToParams (int type, const float* norm, float* out)
{
    out[kOnParam[type]] = norm[0] > 0.5f ? 1.0f : 0.0f;
    const auto& tk = typeKnobs()[(size_t) type];
    for (int k = 0; k < tk.count; ++k)
        out[tk.param[k]] = fromNorm (kParams[tk.param[k]], norm[k + 1]);
}
inline void defaultParams (float* out) { for (int i = 0; i < kNumParams; ++i) out[i] = kParams[i].def; }
// which knob of a pedal type a parameter is (-1: none, e.g. the on switch)
inline int knobOf (int type, int param)
{
    const auto& tk = typeKnobs()[(size_t) type];
    for (int k = 0; k < tk.count; ++k) if (tk.param[k] == param) return k;
    return -1;
}

// the pedal library, by category
struct Category { const char* name; int types[6]; };
inline const Category kCategories[] {
    { "Dynamics",        { mGate, mSwell, -1 } },
    { "Filter & Wah",    { mPedalWah, mWah, -1 } },
    { "Modulation",      { mChorus, mPhaser, mFlanger, mVibe, mTrem, mRotary } },
    { "Pitch",           { mHarm, mBass, -1 } },
    { "Synth & Lo-fi",   { mSynth, mRing, mCrush, mFreeze, -1 } },
    { "Delay & Reverb",  { mDelay, mReverb, -1 } },
    { "Rhythm & Arp",    { mSlicer, mStepFilter, mArp, -1 } },
    { "Amp & Plugins",   { mLoop, -1 } },
};
inline constexpr int kNumCategories = (int) (sizeof (kCategories) / sizeof (kCategories[0]));

// ---------------------------------------------------------------- scales for the harmonizer
struct Scale { int size; int notes[7]; };
inline const Scale kScales[13] {
    { 7, { 0, 2, 4, 5, 7, 9, 11 } },  // Major (Ionian)
    { 7, { 0, 2, 3, 5, 7, 9, 10 } },  // Dorian
    { 7, { 0, 1, 3, 5, 7, 8, 10 } },  // Phrygian
    { 7, { 0, 2, 4, 6, 7, 9, 11 } },  // Lydian
    { 7, { 0, 2, 4, 5, 7, 9, 10 } },  // Mixolydian
    { 7, { 0, 2, 3, 5, 7, 8, 10 } },  // Minor (Aeolian)
    { 7, { 0, 1, 3, 5, 6, 8, 10 } },  // Locrian
    { 7, { 0, 2, 3, 5, 7, 8, 11 } },  // Harmonic minor
    { 7, { 0, 2, 3, 5, 7, 9, 11 } },  // Melodic minor
    { 5, { 0, 2, 4, 7, 9 } },         // Major pentatonic
    { 5, { 0, 3, 5, 7, 10 } },        // Minor pentatonic
    { 6, { 0, 3, 5, 6, 7, 10 } },     // Blues
    { 7, { 0, 2, 4, 5, 7, 9, 11 } },  // Chromatic (fixed): parallel intervals from the major scale shape
};
inline bool scaleIsMinor (int mode) { return mode == 1 || mode == 2 || mode == 5 || mode == 6 || mode == 7 || mode == 8 || mode == 10 || mode == 11; }

// Semitones from a played note to its harmony, staying inside key/scale.
// Notes outside the scale keep their offset from the nearest scale note below.
inline int harmonySemitones (int playedMidi, int key, int mode, int intervalChoice)
{
    if (intervalChoice <= 0) return 0;
    const int deg7 = kIntervalDegrees[intervalChoice];
    const int oct = (int) std::floor ((double) deg7 / 7.0), rem = deg7 - 7 * oct;
    if (mode == 12)   // chromatic: fixed (parallel) intervals
    {
        static const int fixed[7] { 0, 2, 4, 5, 7, 9, 11 };
        return 12 * oct + fixed[rem];
    }
    const auto& sc = kScales[mode];
    const int S = sc.size;
    const int steps = oct * S + (int) std::lround (rem * (double) S / 7.0);
    const int rel = ((playedMidi - key) % 12 + 12) % 12;
    int idx = 0;
    for (int i = 0; i < S; ++i)
        if (sc.notes[i] <= rel) idx = i;
    const int chroma = rel - sc.notes[idx];
    const int j = idx + steps;
    const int octShift = (int) std::floor ((double) j / (double) S);
    const int jj = j - octShift * S;
    const int target = (playedMidi - rel) + sc.notes[jj] + 12 * octShift + chroma;
    return target - playedMidi;
}

inline int paramIndex (std::string_view id)
{
    for (int i = 0; i < kNumParams; ++i)
        if (id == kParams[i].id) return i;
    return -1;
}

// ---------------------------------------------------------------- which controls matter right now
// Returns nullptr when the control is in use, otherwise a short reason why it has no effect in the current
// setting (the interface dims it and shows the reason as a tooltip). Verified by an automated scan that
// turns every knob in every switch setting and checks whether the sound changes.
inline const char* inactiveReason (int i, const float* v)
{
    auto is = [v] (int p, int value) { return (int) std::lround (v[p]) == value; };
    const bool bothVoicesOff = is (pHmV1, 0) && is (pHmV2, 0);
    switch (i)
    {
        case pTrRate:     return is (pTrSync, 0) ? nullptr : "Sync is on: the tempo sets the rate";
        case pDlTime:     return is (pDlSync, 0) ? nullptr : "Sync is on: the tempo sets the time";
        case pDlMod:      return is (pDlMode, 3) ? "Reverse delay has no modulation" : nullptr;
        case pDlStereo:   return is (pDlMode, 6) ? "Multi-Tap places its taps left and right itself" : nullptr;
        case pDlSpread:   return (is (pDlMode, 6) || is (pDlStereo, 1) || is (pDlStereo, 2)) ? nullptr
                                 : "Only for Ping-Pong, Wide or Multi-Tap";
        case pRvPredelay: return is (pRvMode, 0) ? "A spring tank has no pre-delay" : nullptr;
        case pRvMod:      return is (pRvMode, 0) ? "Not used by the spring tank" : nullptr;
        case pRvShimmer:  return (is (pRvMode, 6) || is (pRvMode, 9) || is (pRvMode, 10) || is (pRvMode, 11) || is (pRvMode, 12)) ? nullptr
                                 : "Only for Shimmer (amount), Bloom (feedback), Cloud (wash), Swell (speed), Chorale (vowel)";
        case pSpRoute:    return is (pSpType, 1) ? nullptr : "Only for the A/B Route split";
        case pSpFreq:     return is (pSpType, 2) ? nullptr : "Only for the Crossover split";
        case pRvSize:
        case pRvDiffusion:
        case pRvBass:
        case pRvModRate:  return is (pRvMode, 0) ? "The spring tank has its own fixed character" : nullptr;
        case pPwPedal:    return is (pPwMode, 0) ? nullptr : "Only in Pedal mode";
        case pPwRate:     return is (pPwMode, 1) ? nullptr : "Only in Auto mode";
        case pPwSens:     return is (pPwMode, 2) ? nullptr : "Only in Envelope mode";
        case pHmKey:      return bothVoicesOff ? "Both voices are off"
                                 : is (pHmMode, 12) ? "Chromatic (fixed) ignores the key" : nullptr;
        case pHmMode:     return bothVoicesOff ? "Both voices are off" : nullptr;
        case pHmDetune:
        case pHmPlaying:  return bothVoicesOff ? "Both voices are off" : nullptr;
        case pHmOnset:    return bothVoicesOff ? "Both voices are off"
                                 : is (pHmPlaying, 1) ? "Chords: each note gets its harmony straight away" : nullptr;
        case pHmGlide:    return bothVoicesOff ? "Both voices are off"
                                 : is (pHmPlaying, 1) ? "Chords: each note gets its harmony straight away"
                                 : is (pHmOnset, 1) ? "Only used when Onset is Slide" : nullptr;
        case pSlPattern: case pSlRate: case pSlGate: case pSlSmooth: case pSlSwing: case pSlStereo:
                          return v[pSlDepth] <= 0.001f ? "Depth is 0: nothing is chopped" : nullptr;
        case pSfPattern: case pSfRate: case pSfLow: case pSfHigh: case pSfReso: case pSfGlide: case pSfType: case pSfDrive:
                          return v[pSfMix] <= 0.001f ? "Mix is 0: only the dry sound" : nullptr;
        case pArKey:
        case pArScale:    return v[pArChord] < 7.5f ? "Only for the In key chords" : nullptr;
        case pArChord: case pArPattern: case pArRate: case pArRange: case pArGate: case pArGlide:
                          return v[pArLevel] <= 0.001f ? "Arp Level is 0: only the dry sound" : nullptr;
        case pBcBits: case pBcRate: case pBcTone:
                          return v[pBcMix] <= 0.001f ? "Mix is 0: only the dry sound" : nullptr;
        case pRmFreq:     return v[pRmMix] <= 0.001f ? "Mix is 0: only the dry sound"
                                 : is (pRmCarrier, 1) ? "The carrier follows the note you play (Interval sets how far up)" : nullptr;
        case pRmInterval: return v[pRmMix] <= 0.001f ? "Mix is 0: only the dry sound"
                                 : is (pRmCarrier, 0) ? "Only when the carrier follows your note" : nullptr;
        case pRmLfoRate:  return v[pRmMix] <= 0.001f ? "Mix is 0: only the dry sound"
                                 : v[pRmLfoDepth] <= 0.001f ? "LFO Depth is 0: the carrier stays put" : nullptr;
        case pRmCarrier: case pRmLfoDepth:
                          return v[pRmMix] <= 0.001f ? "Mix is 0: only the dry sound" : nullptr;
        case pFzMode: case pFzRise: case pFzTone:
                          return v[pFzLevel] <= 0.001f ? "Freeze Level is 0: nothing is held" : nullptr;
        case pFzFall:     return v[pFzLevel] <= 0.001f ? "Freeze Level is 0: nothing is held"
                                 : is (pFzMode, 0) ? "Hold: used when you switch the freeze off" : nullptr;
        case pGsGlide:    return v[pGsLevel] <= 0.001f ? "Synth Level is 0: only the dry sound"
                                 : is (pGsNotes, 1) ? "Chords: every note sounds on its own, no glide" : nullptr;
        case pGsDecay:    return v[pGsLevel] <= 0.001f ? "Synth Level is 0: only the dry sound"
                                 : v[pGsSweep] <= 0.001f ? "Sweep is 0: the filter doesn't move" : nullptr;
        case pGsNotes: case pGsWave: case pGsOctave: case pGsSub: case pGsFilter: case pGsReso: case pGsSweep: case pGsAttack:
                          return v[pGsLevel] <= 0.001f ? "Synth Level is 0: only the dry sound" : nullptr;
        case pHmV1Level:
        case pHmV1Pan:    return is (pHmV1, 0) ? "Voice 1 is off" : nullptr;
        case pHmV2Level:
        case pHmV2Pan:    return is (pHmV2, 0) ? "Voice 2 is off" : nullptr;
        default:          return nullptr;
    }
}

// ---------------------------------------------------------------- chain presets
struct Preset
{
    const char* name;
    const char* hint;                      // where to put this instance
    std::array<int, kNumModules> order;    // chain order
    const char* settings;                  // "id=value id=value ..." (anything not listed = default, pedals off)
};

inline const std::array<int, kNumModules> kDefaultOrder { mGate, mPedalWah, mSwell, mWah, mHarm, mVibe, mPhaser, mLoop,
                                                          mFlanger, mChorus, mTrem, mRotary, mDelay, mReverb, mBass,
                                                          mArp, mStepFilter, mSlicer, mCrush, mRing, mFreeze, mSynth };

inline const Preset kPresets[] {
    { "Post-amp: Tape Delay + Plate", "After the amp/cab", kDefaultOrder,
      "delayOn=1 dlMode=2 dlTime=380 dlFeedback=0.35 dlMix=0.28 dlMod=0.25 reverbOn=1 rvMode=1 rvDecay=0.45 rvMix=0.22" },
    { "Pre-amp: Gate + Vibe", "Before the amp", kDefaultOrder,
      "gateOn=1 gateThresh=-62 vibeOn=1 vibeSpeed=2.2 vibeIntensity=0.75 vibeMode=0" },
    { "Hendrix Machine Gun Vibe", "Before a driven amp", kDefaultOrder,
      "vibeOn=1 vibeSpeed=4.5 vibeIntensity=0.85 vibeMode=0 vibeLevel=2" },
    { "Gilmour Lead", "After the amp", kDefaultOrder,
      "phaserOn=1 phRate=0.25 phDepth=0.6 phFeedback=0.2 phMix=0.4 delayOn=1 dlMode=0 dlTime=440 dlFeedback=0.4 dlMix=0.3 dlTone=0.6 dlMod=0.15 reverbOn=1 rvMode=4 rvDecay=0.6 rvMix=0.25" },
    { "Surf Spring + Trem", "After the amp", { mGate, mPedalWah, mSwell, mWah, mHarm, mVibe, mPhaser, mLoop, mFlanger, mChorus, mRotary, mDelay, mReverb, mTrem, mBass, mArp, mStepFilter, mSlicer, mCrush, mRing, mFreeze, mSynth },
      "reverbOn=1 rvMode=0 rvDecay=0.55 rvMix=0.45 rvTone=0.6 tremOn=1 trRate=6.5 trDepth=0.6 trShape=0" },
    { "Leslie Organ Rock", "After the amp", kDefaultOrder,
      "rotaryOn=1 rtSpeed=1 rtSpread=0.8 rtDrive=0.35 reverbOn=1 rvMode=1 rvDecay=0.35 rvMix=0.15" },
    { "80s Chorus + Digital Delay", "After the amp", kDefaultOrder,
      "chorusOn=1 chRate=0.7 chDepth=0.55 chVoices=1 chMix=0.5 chWidth=0.9 delayOn=1 dlMode=0 dlSync=6 dlFeedback=0.3 dlMix=0.25 dlTone=0.75 dlStereo=1 reverbOn=1 rvMode=4 rvDecay=0.4 rvMix=0.18" },
    { "Jet Flanger", "Before or after the amp", kDefaultOrder,
      "flangerOn=1 flRate=0.12 flDepth=0.9 flManual=1.5 flFeedback=0.75 flMix=0.5" },
    { "Funk Envelope", "Before the amp", kDefaultOrder,
      "wahOn=1 wahSens=0.7 wahFreq=280 wahQ=6 wahDecay=100 wahMode=1 wahMix=1" },
    { "Ambient Swells", "After the amp", kDefaultOrder,
      "swellOn=1 swellRise=900 swellSens=-42 delayOn=1 dlMode=1 dlTime=520 dlFeedback=0.55 dlMix=0.35 dlTone=0.4 dlMod=0.4 reverbOn=1 rvMode=6 rvDecay=0.8 rvMix=0.45 rvShimmer=0.5" },
    { "Shoegaze Wall", "After the amp", kDefaultOrder,
      "flangerOn=1 flRate=0.08 flDepth=0.8 flFeedback=0.4 flMix=0.4 delayOn=1 dlMode=3 dlTime=600 dlFeedback=0.45 dlMix=0.35 reverbOn=1 rvMode=6 rvDecay=0.9 rvMix=0.55 rvShimmer=0.6" },
    { "Harmonic Trem (Brownface)", "After the amp", kDefaultOrder,
      "tremOn=1 trShape=3 trRate=4.5 trDepth=0.75 reverbOn=1 rvMode=0 rvDecay=0.35 rvMix=0.2" },
    { "Doom Trem + Hall", "After the amp", kDefaultOrder,
      "tremOn=1 trShape=4 trRate=3 trDepth=0.8 trStereo=0.6 reverbOn=1 rvMode=4 rvDecay=0.85 rvMix=0.4 rvPredelay=60" },
    { "Classic Wah Lead", "Before a driven amp", kDefaultOrder,
      "pwOn=1 pwMode=0 pwModel=0 pwPedal=0.6 delayOn=1 dlMode=1 dlTime=360 dlFeedback=0.3 dlMix=0.22" },
    { "Funk Auto-Wah", "Before the amp", kDefaultOrder,
      "pwOn=1 pwMode=2 pwModel=1 pwSens=0.75 pwQ=1.2" },
    { "Twin Guitar Harmony (3rds)", "Before or after the amp", kDefaultOrder,
      "hmOn=1 hmKey=4 hmMode=5 hmV1=9 hmV1Level=0.75 hmV1Pan=-0.7 hmV2=0 hmDry=1 delayOn=1 dlMode=0 dlTime=320 dlFeedback=0.2 dlMix=0.15 dlStereo=2" },
    { "Maiden Harmony (3rds + 5ths)", "Before the amp", kDefaultOrder,
      "hmOn=1 hmKey=4 hmMode=5 hmV1=9 hmV1Level=0.7 hmV1Pan=-0.8 hmV2=11 hmV2Level=0.55 hmV2Pan=0.8 hmDry=1" },
    { "Octave Doubler (wide)", "After the amp", kDefaultOrder,
      "hmOn=1 hmMode=12 hmV1=1 hmV1Level=0.6 hmV1Pan=-0.9 hmV2=7 hmV2Level=0.6 hmV2Pan=0.9 hmDetune=12 hmDry=1" },
    { "Crystal Echoes", "After the amp", kDefaultOrder,
      "delayOn=1 dlMode=5 dlTime=480 dlFeedback=0.55 dlMix=0.35 dlStereo=1 reverbOn=1 rvMode=9 rvDecay=0.7 rvMix=0.35" },
    { "Edge Dotted-8th", "After the amp", kDefaultOrder,
      "delayOn=1 dlMode=0 dlSync=4 dlFeedback=0.4 dlMix=0.35 dlTone=0.7 dlStereo=2 dlSpread=0.8 reverbOn=1 rvMode=4 rvDecay=0.45 rvMix=0.2" },
    { "Cloud Delay + Cathedral", "After the amp", kDefaultOrder,
      "delayOn=1 dlMode=7 dlTime=650 dlFeedback=0.6 dlMix=0.4 dlDuck=0.5 reverbOn=1 rvMode=5 rvDecay=0.8 rvMix=0.45 rvLowCut=200" },
    { "80s Gated Verb", "After the amp", kDefaultOrder,
      "reverbOn=1 rvMode=7 rvDecay=0.4 rvMix=0.5 chorusOn=1 chMix=0.4 chWidth=1" },
    // ---- studio reverbs
    { "Cloud Pad (huge wash)", "After the amp", kDefaultOrder,
      "reverbOn=1 rvMode=10 rvDecay=0.75 rvMix=0.5 rvSize=0.8 rvMod=0.6 rvModRate=0.4 rvShimmer=0.7 rvLowCut=250 rvTone=0.45" },
    { "Swell Ambience", "After the amp", kDefaultOrder,
      "reverbOn=1 rvMode=11 rvDecay=0.6 rvMix=0.5 rvShimmer=0.45 rvPredelay=30 delayOn=1 dlTime=420 dlFeedback=0.3 dlMix=0.2" },
    { "Choir Verb", "After the amp", kDefaultOrder,
      "reverbOn=1 rvMode=12 rvDecay=0.6 rvMix=0.4 rvShimmer=0.35 rvMod=0.5 chorusOn=1 chMix=0.3" },
    { "Lush Plate", "After the amp", kDefaultOrder,
      "reverbOn=1 rvMode=1 rvDecay=0.55 rvMix=0.35 rvSize=0.7 rvDiffusion=0.9 rvMod=0.4 rvPredelay=25 rvLowCut=150" },
    // ---- parallel routing (Helix-style paths). pathA= / pathB= list pedal numbers placed in that path.
    { "Crossover Shimmer (tight lows)", "After the amp", kDefaultOrder,
      "spType=2 spFreq=350 pathB=10,6 reverbOn=1 rvMode=6 rvDecay=0.7 rvMix=0.6 rvShimmer=0.5 chorusOn=1 chMix=0.4" },
    { "Split Stereo Rig (rotary L, echoes R)", "After the amp", kDefaultOrder,
      "spType=0 pathA=8 pathB=9,10 mgAPan=-0.7 mgBPan=0.7 rotaryOn=1 rtSpeed=1 delayOn=1 dlTime=380 dlFeedback=0.35 dlMix=0.45 dlStereo=3 reverbOn=1 rvMode=4 rvDecay=0.4 rvMix=0.3" },
    { "Clean Slate (all off)", "Anywhere", kDefaultOrder,
      "delayOn=0 reverbOn=0" },
    // ---- rhythm and arpeggios (in time with the song)
    { "Trance Gate + Echo", "After the amp", kDefaultOrder,
      "slOn=1 slPattern=7 slRate=3 slDepth=1 slGate=0.65 slSmooth=2 slStereo=0.4 delayOn=1 dlSync=4 dlFeedback=0.35 dlMix=0.25 dlStereo=1" },
    { "Acid Step Filter", "Before or after the amp", kDefaultOrder,
      "sfOn=1 sfPattern=4 sfRate=3 sfLow=250 sfHigh=3500 sfReso=0.75 sfGlide=0.25 sfDrive=0.4 delayOn=1 dlSync=4 dlFeedback=0.3 dlMix=0.2" },
    { "Arpeggio Lead (in key)", "Before the amp", kDefaultOrder,
      "arOn=1 arChord=8 arPattern=0 arRate=3 arRange=1 arGate=0.75 arKey=4 arScale=5 arDry=0.25 arLevel=0.9 reverbOn=1 rvMode=1 rvDecay=0.45 rvMix=0.25" },
};
inline constexpr int kNumPresets = (int) (sizeof (kPresets) / sizeof (kPresets[0]));
} // namespace pedal
