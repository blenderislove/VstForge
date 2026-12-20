#pragma once
// Presets and resets for the Drum page sections, the Mixer and Humanize. Plain data: "id=value id=value ...".
//   Drum page: ids are pad fields (Params.h), applied to the selected pad.
//   Mixer:     "<bus>.<id>" with bus = kick snare toms hats cymbals perc (ids of PercForgeProcessor::kBusSpecs), or a
//              global parameter id (glue, spaceLevel...).
//   Humanize:  global ids (humOn, humTiming...).
//   "id=*" means the parameter's own default.
// A preset is applied on top of its section's reset, so it always gives the same result.

#include <algorithm>
#include <vector>

namespace presets
{
struct Preset { const char* name; const char* values; };
struct Section { const char* reset; std::vector<Preset> list; };

// Drum page sections, in DrumView's order: 0 shape, 1 tone, 2 compressor, 3 out, 4 mics
inline const Section& drumSection (int s)
{
    static const Section sections[5] {
        { "sampleTune=0 sampleStart=0 attack=0 sampleHold=* sampleLength=10000 punch=0 sustain=0",
          { { "Tight (short)",   "sampleHold=80 sampleLength=250 punch=0.4" },
            { "Punchy",          "punch=0.6 sustain=-0.2" },
            { "Long ring",       "sustain=0.5" },
            { "Gated",           "sampleHold=150 sampleLength=60 punch=0.3" },
            { "Soft attack",     "attack=15 punch=-0.4" },
            { "Tune down a bit", "sampleTune=-3" },
            { "Tune up a bit",   "sampleTune=3" } } },
        { "lowCut=20 eqLow=0 eqMid=0 eqMidFreq=1000 eqHigh=0 highCut=20000",
          { { "Kick: deep",       "lowCut=30 eqLow=5 eqMidFreq=400 eqMid=-5 eqHigh=2" },
            { "Kick: click",      "lowCut=35 eqLow=2 eqMidFreq=3500 eqMid=5" },
            { "Snare: crack",     "lowCut=80 eqMidFreq=2500 eqMid=3 eqHigh=4" },
            { "Snare: fat",       "eqLow=4 eqMidFreq=250 eqMid=3 highCut=12000" },
            { "Toms: boom",       "eqLow=4 eqMidFreq=600 eqMid=-4" },
            { "Cymbals: tamed",   "lowCut=300 eqHigh=-3" },
            { "Bright",           "eqHigh=5" },
            { "Dark",             "highCut=6000 eqHigh=-2" },
            { "Lo-fi (telephone)", "lowCut=500 highCut=4000 eqMidFreq=1500 eqMid=4" } } },
        { "compThresh=0 compRatio=* compAttack=* compRelease=* compMakeup=0",
          { { "Gentle",                "compThresh=-12 compRatio=2 compAttack=30 compRelease=200 compMakeup=2" },
            { "Punchy (slow attack)",  "compThresh=-18 compRatio=4 compAttack=25 compRelease=120 compMakeup=4" },
            { "Snare smack",           "compThresh=-24 compRatio=5 compAttack=8 compRelease=100 compMakeup=6" },
            { "Tight",                 "compThresh=-20 compRatio=6 compAttack=3 compRelease=80 compMakeup=5" },
            { "Squashed",              "compThresh=-32 compRatio=12 compAttack=0.5 compRelease=60 compMakeup=12" } } },
        { "level=0 pan=0 space=0 velSens=0.2 bus=*",
          { { "Roomy",             "space=0.5" },
            { "A bit left",        "pan=-0.3" },
            { "A bit right",       "pan=0.3" },
            { "Even hits",         "velSens=0" },
            { "Very dynamic",      "velSens=0.6" } } },
        { "micClose=0 micOH=0 micRoom=0",
          { { "Close mics only",   "micOH=-40 micRoom=-40" },
            { "Dry (no room)",     "micClose=2 micRoom=-40" },
            { "Overheads up",      "micOH=3" },
            { "Room heavy",        "micRoom=4 micClose=-2" } } },
    };
    return sections[std::clamp (s, 0, 4)];
}

// The whole mixer: every bus back to its defaults (flat EQ, no compression, centre, no room), glue off
inline const Section& mixer()
{
    static const Section m {
        "glue=*",   // the busses are reset in code (all 12 controls of all 6)
        { { "Rock punch",
            "kick.eqLow=4 kick.eqMidFreq=400 kick.eqMid=-4 kick.eqHigh=3 kick.compThresh=-18 kick.compRatio=4 kick.compAttack=10 kick.compRelease=120 kick.compMakeup=4 "
            "snare.eqLow=2 snare.eqMidFreq=900 snare.eqMid=2 snare.eqHigh=4 snare.compThresh=-20 snare.compRatio=4 snare.compAttack=5 snare.compMakeup=4 snare.room=0.3 "
            "toms.eqLow=3 toms.eqMidFreq=500 toms.eqMid=-3 toms.eqHigh=2 toms.compThresh=-16 toms.compRatio=3 toms.compMakeup=3 toms.room=0.25 "
            "hats.eqLow=-6 hats.eqHigh=2 hats.level=-3 hats.pan=0.3 cymbals.eqLow=-4 cymbals.eqHigh=1 cymbals.level=-2 "
            "perc.level=-4 perc.pan=-0.3 perc.room=0.3 glue=0.3" },
          { "Metal tight",
            "kick.eqLow=3 kick.eqMidFreq=300 kick.eqMid=-6 kick.eqHigh=7 kick.compThresh=-24 kick.compRatio=6 kick.compAttack=2 kick.compRelease=80 kick.compMakeup=6 "
            "snare.eqMidFreq=1200 snare.eqMid=3 snare.eqHigh=5 snare.compThresh=-22 snare.compRatio=6 snare.compAttack=3 snare.compRelease=100 snare.compMakeup=6 snare.room=0.15 "
            "toms.eqMidFreq=400 toms.eqMid=-4 toms.eqHigh=3 toms.compThresh=-20 toms.compRatio=4 toms.compMakeup=4 "
            "hats.eqLow=-9 hats.level=-4 cymbals.eqLow=-6 cymbals.level=-3 glue=0.4" },
          { "Jazz natural",
            "kick.eqLow=-2 kick.level=-2 snare.eqHigh=2 snare.room=0.3 toms.room=0.3 cymbals.eqHigh=2 cymbals.level=1 hats.pan=0.25 perc.room=0.3" },
          { "Vintage warm",
            "kick.eqLow=2 kick.eqHigh=-3 kick.compThresh=-14 kick.compRatio=2 kick.compAttack=30 kick.compMakeup=2 "
            "snare.eqLow=2 snare.eqHigh=-3 snare.compThresh=-14 snare.compRatio=2 snare.compAttack=30 snare.compMakeup=2 snare.room=0.2 "
            "toms.eqLow=2 toms.eqHigh=-3 toms.room=0.2 hats.eqHigh=-4 cymbals.eqHigh=-4 cymbals.level=-2 glue=0.25" },
          { "Big room",
            "kick.room=0.4 snare.room=0.6 snare.compThresh=-18 snare.compRatio=3 snare.compMakeup=3 toms.room=0.6 toms.compThresh=-16 toms.compRatio=3 toms.compMakeup=3 "
            "hats.room=0.3 cymbals.room=0.5 perc.room=0.5 glue=0.3" },
          { "Lo-fi crushed",
            "kick.eqMidFreq=1500 kick.eqMid=4 kick.compThresh=-30 kick.compRatio=10 kick.compAttack=1 kick.compRelease=60 kick.compMakeup=10 "
            "snare.eqMidFreq=1500 snare.eqMid=4 snare.compThresh=-30 snare.compRatio=10 snare.compAttack=1 snare.compRelease=60 snare.compMakeup=10 "
            "hats.eqHigh=-8 cymbals.eqHigh=-8 toms.eqHigh=-6 glue=0.6" },
          // huge symphonic black metal: scooped clicky kick and cracking snare kept hard, toms and snare thrown into a
          // big dark hall, cymbals pushed back and wide, the glue pumping the whole kit
          { "Metal: huge hall (symphonic)",
            "kick.eqLow=5 kick.eqMidFreq=350 kick.eqMid=-9 kick.eqHigh=8 kick.compThresh=-22 kick.compRatio=6 kick.compAttack=2 kick.compRelease=60 kick.compMakeup=7 kick.level=1 kick.room=0.05 "
            "snare.eqLow=3 snare.eqMidFreq=2200 snare.eqMid=4 snare.eqHigh=5 snare.compThresh=-24 snare.compRatio=5 snare.compAttack=4 snare.compRelease=80 snare.compMakeup=6 snare.room=0.55 "
            "toms.eqLow=5 toms.eqMidFreq=450 toms.eqMid=-6 toms.eqHigh=4 toms.compThresh=-24 toms.compRatio=5 toms.compAttack=4 toms.compMakeup=6 toms.room=0.6 "
            "hats.eqLow=-12 hats.eqHigh=1 hats.level=-6 hats.pan=0.3 cymbals.eqLow=-9 cymbals.eqHigh=2 cymbals.level=-3 cymbals.room=0.4 "
            "perc.level=-6 perc.room=0.4 glue=0.6 spaceSize=0.9 spaceDark=0.5 spaceLevel=0.45" },
          // machine-like extreme metal: dry, very compressed and clicky, every hit the same size; only a small room
          { "Metal: machine (tight, clicky)",
            "kick.eqLow=3 kick.eqMidFreq=300 kick.eqMid=-10 kick.eqHigh=11 kick.compThresh=-34 kick.compRatio=14 kick.compAttack=0.5 kick.compRelease=40 kick.compMakeup=12 "
            "snare.eqLow=1 snare.eqMidFreq=1600 snare.eqMid=5 snare.eqHigh=7 snare.compThresh=-32 snare.compRatio=10 snare.compAttack=1 snare.compRelease=60 snare.compMakeup=11 snare.room=0.12 "
            "toms.eqMidFreq=400 toms.eqMid=-7 toms.eqHigh=6 toms.compThresh=-30 toms.compRatio=8 toms.compAttack=1 toms.compMakeup=9 toms.room=0.1 "
            "hats.eqLow=-12 hats.level=-6 hats.pan=0.25 cymbals.eqLow=-10 cymbals.eqHigh=-1 cymbals.level=-4 "
            "perc.level=-6 glue=0.75 spaceSize=0.3 spaceDark=0.3 spaceLevel=0.15" },
          // the big hall and the same EQ as "huge hall", but compressors that only catch the peaks (slow attack, low ratio),
          // so a soft verse stays soft and the chorus comes in big
          { "Metal: huge, dynamic",
            "kick.eqLow=5 kick.eqMidFreq=350 kick.eqMid=-9 kick.eqHigh=8 kick.compThresh=-12 kick.compRatio=3 kick.compAttack=8 kick.compRelease=80 kick.compMakeup=3 kick.level=1 kick.room=0.05 "
            "snare.eqLow=3 snare.eqMidFreq=2200 snare.eqMid=4 snare.eqHigh=5 snare.compThresh=-14 snare.compRatio=3 snare.compAttack=10 snare.compRelease=100 snare.compMakeup=3 snare.room=0.55 "
            "toms.eqLow=5 toms.eqMidFreq=450 toms.eqMid=-6 toms.eqHigh=4 toms.compThresh=-14 toms.compRatio=2.5 toms.compAttack=10 toms.compMakeup=2 toms.room=0.6 "
            "hats.eqLow=-12 hats.eqHigh=1 hats.level=-6 hats.pan=0.3 cymbals.eqLow=-9 cymbals.eqHigh=2 cymbals.level=-3 cymbals.room=0.4 "
            "perc.level=-6 perc.room=0.4 glue=0.25 spaceSize=0.9 spaceDark=0.5 spaceLevel=0.45" },
          // death metal, squashed: every bus hard on its compressor (fast attack on the kick for the click, a slower one
          // on the snare so its crack comes through and the release lets it swell back), a loud short room, and the glue
          // all the way so the whole kit breathes with the kick and snare
          { "Death metal: pumping (squashed)",
            "kick.eqLow=6 kick.eqMidFreq=330 kick.eqMid=-11 kick.eqHigh=9 kick.compThresh=-30 kick.compRatio=10 kick.compAttack=4 kick.compRelease=45 kick.compMakeup=10 kick.level=3 kickPunch=0.75 monoBass=120 "
            "snare.eqLow=3 snare.eqMidFreq=1900 snare.eqMid=5 snare.eqHigh=6 snare.compThresh=-36 snare.compRatio=12 snare.compAttack=6 snare.compRelease=140 snare.compMakeup=12 snare.room=0.45 "
            "toms.eqLow=4 toms.eqMidFreq=420 toms.eqMid=-7 toms.eqHigh=5 toms.compThresh=-32 toms.compRatio=10 toms.compAttack=4 toms.compRelease=120 toms.compMakeup=10 toms.room=0.4 "
            "hats.eqLow=-12 hats.level=-7 hats.pan=0.3 cymbals.eqLow=-10 cymbals.eqHigh=1 cymbals.compThresh=-26 cymbals.compRatio=4 cymbals.compAttack=5 "
            "cymbals.compRelease=150 cymbals.compMakeup=4 cymbals.level=-4 cymbals.room=0.3 "
            "perc.level=-6 glue=1 spaceSize=0.45 spaceDark=0.45 spaceLevel=0.35" } } };
    return m;
}

inline const Section& humanize()
{
    static const Section h {
        "humTiming=* humFeel=* humSnare=* humHats=* humKick=* humVel=* humDrift=* humStrength=* humRepeat=* humLook=*",
        { { "Subtle studio",        "humTiming=3 humSnare=1 humKick=0.8 humVel=5 humDrift=3" },
          { "Live rock",            "" },
          { "Laid back",            "humTiming=6 humFeel=6 humSnare=8 humHats=3 humKick=0.5 humVel=8 humDrift=6" },
          { "Pushing (punk)",       "humTiming=5 humFeel=-5 humSnare=-3 humHats=-2 humKick=0.7 humVel=10 humDrift=4" },
          { "Jazz, loose",          "humTiming=10 humFeel=3 humSnare=4 humHats=2 humKick=0.3 humVel=15 humDrift=10 humRepeat=10" },
          { "Machine (velocity only)", "humTiming=0 humSnare=0 humKick=1 humVel=8 humDrift=4" },
          { "Sloppy",               "humTiming=15 humKick=0.2 humVel=20 humDrift=15" } } };
    return h;
}
// MIDI maps for e-drum kits: "in>pad" pairs (incoming note -> the PercForge pad note that plays it). Notes not listed
// play the pad with that note. PercForge's pads follow General MIDI plus Roland's rim / edge notes (tom rims 50 47 58,
// ride edge 59, bell 53), so most kits only need their edge and extra-tom notes moved.
struct MidiMap { const char* name; const char* pairs; const char* about; };
inline const std::vector<MidiMap>& midiMaps()
{
    static const std::vector<MidiMap> m {
        { "General MIDI", "", "Notes as they come: kick 36, snare 38 / rim 40 / cross-stick 37, hats 42 / 46 / pedal 44, "
                              "toms 48 45 43 41, crash 49 57, ride 51 / bell 53, china 52, splash 55" },
        { "Roland V-Drums (TD)", "26>46 22>42 55>49 52>57 39>33",
          "Hi-hat edges, crash edges and tom 4 rim moved onto their drums; snare rim 40, tom rims 50 47 58, ride edge 59 "
          "and bell 53 as PercForge has them. Grab a cymbal to choke it." },
        { "Alesis (Nitro, Surge, Strike)", "26>46 22>42 55>49 52>57 39>33",
          "Like Roland: General MIDI heads, edges moved onto their cymbals. Grab a cymbal to choke it." },
        { "Yamaha DTX", "47>45 26>46 22>42 55>49 52>57",
          "General MIDI style with tom 2 on 47; edges moved onto their cymbals" },
        { "EFNOTE", "26>46 22>42 55>49 52>57 39>33",
          "EFNOTE's default notes follow Roland's; edges moved onto their cymbals" },
    };
    return m;
}
} // namespace presets
