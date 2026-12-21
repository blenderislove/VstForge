#pragma once
// Real (sampled) drums that PercForge downloads on request, so the samples never live in git or in the plugin.
// A pack is a zip on the GitHub release "kits-2" of VstForge: stereo FLAC hits + pack.json (pieces -> zones -> hits,
// each hit with the velocity it was played at). Built by tools/make_packs.py; the list of pieces is generated from
// the built packs by tools/make_catalog.py (PackCatalog.h), so the kit builder can offer pieces before their pack is
// downloaded. Installed packs live in <user app data>/PercForge/Kits/<pack id>/ and work offline from then on.
//
// The kit builder has slots (kick, snare, hi-hat, toms, cymbals...). A slot holds one piece; the piece's zones
// play these pads (numbers as in Sounds.h).

#include <juce_core/juce_core.h>
#include <array>
#include <vector>

#ifndef PERCFORGE_PACKS_URL
 #define PERCFORGE_PACKS_URL "https://github.com/blenderislove/VstForge/releases/download/kits-2/"
#endif

namespace realkits
{
struct Pack { const char* id; const char* name; const char* licence; int sizeMB; const char* about; int fullSizeMB; };   // fullSizeMB 0 = no Full edition
struct CatPiece { const char* pack; const char* id; const char* name; const char* kind; };
} // namespace realkits

#include "PackCatalog.h"   // kPacks[] and kCatalog[] (generated)

namespace realkits
{
constexpr int kNumPacks = (int) (sizeof (kPacks) / sizeof (kPacks[0]));
constexpr int kNumCatalog = (int) (sizeof (kCatalog) / sizeof (kCatalog[0]));

inline juce::File kitsFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("PercForge").getChildFile ("Kits");
}
inline juce::File folderFor (const juce::String& packId) { return kitsFolder().getChildFile (packId); }
inline bool isInstalled (const juce::String& packId)     { return folderFor (packId).getChildFile ("pack.json").existsAsFile(); }
inline bool isInstalled (const Pack& p, bool full)      { return isInstalled (juce::String (p.id) + (full && p.fullSizeMB > 0 ? "-full" : "")); }
inline juce::String urlFor (const juce::String& packId)  { return juce::String (PERCFORGE_PACKS_URL) + "PercForge-" + packId + ".zip"; }
inline const Pack* findPack (const juce::String& id)
{
    for (const auto& p : kPacks) if (id == p.id) return &p;
    return nullptr;
}
inline const CatPiece* findPiece (const juce::String& ref)   // "pack/piece"
{
    for (const auto& c : kCatalog) if (ref == juce::String (c.pack) + "/" + c.id) return &c;
    return nullptr;
}

// ---- kit builder slots
enum Slot { sKick, sSnare, sHihat, sTom1, sTom2, sFloor1, sFloor2, sCrash1, sCrash2, sCrash3, sRide, sChina,
            sSplash, sSplash2, sStack, sCowbell, sTambourine, kNumSlots };
struct ZonePad { const char* zone; int pad; };
struct SlotInfo { const char* name; std::vector<const char*> kinds; std::vector<ZonePad> zones; };
inline const std::array<SlotInfo, kNumSlots>& slots()
{
    static const std::array<SlotInfo, kNumSlots> s {
        SlotInfo { "Kick",        { "kick" },             { { "main", 0 }, { "main", 29 } } },
        SlotInfo { "Snare",       { "snare" },            { { "main", 1 }, { "rimshot", 2 }, { "sidestick", 3 } } },
        SlotInfo { "Hi-hat",      { "hihat" },            { { "closed", 4 }, { "pedal", 5 }, { "open", 6 }, { "half", 19 }, { "splash", 20 } } },
        SlotInfo { "Tom 1",       { "tom", "snare" },     { { "main", 7 }, { "rim", 16 } } },
        SlotInfo { "Tom 2",       { "tom", "snare" },     { { "main", 8 }, { "rim", 17 } } },
        SlotInfo { "Floor tom",   { "tom" },              { { "main", 9 }, { "rim", 18 } } },
        SlotInfo { "Floor tom 2", { "tom" },              { { "main", 30 }, { "rim", 31 } } },
        SlotInfo { "Crash 1",     { "crash" },            { { "main", 10 }, { "choke", 21 } } },
        SlotInfo { "Crash 2",     { "crash" },            { { "main", 11 }, { "choke", 22 } } },
        SlotInfo { "Crash 3",     { "crash", "ride" },    { { "main", 24 } } },
        SlotInfo { "Ride",        { "ride" },             { { "main", 12 }, { "bell", 13 }, { "edge", 23 } } },
        SlotInfo { "China",       { "china", "stack" },   { { "main", 14 } } },
        SlotInfo { "Splash",      { "crash", "splash" },  { { "main", 15 } } },
        SlotInfo { "Splash 2",    { "crash", "splash" },  { { "main", 25 } } },
        SlotInfo { "Stack",       { "stack", "china" },   { { "main", 26 } } },
        SlotInfo { "Cowbell",     { "cowbell" },          { { "main", 27 } } },
        SlotInfo { "Tambourine",  { "tambourine" },       { { "main", 28 } } },
    };
    return s;
}
inline bool slotAccepts (int slot, const juce::String& kind)
{
    for (const char* k : slots()[(size_t) slot].kinds) if (kind == k) return true;
    return false;
}

// the peak level (dBFS) a piece's hardest hit is brought to when loaded: drums near full scale, cymbals and
// percussion lower, as they sit in a mix
inline float targetPeakDb (const juce::String& kind)
{
    if (kind == "kick" || kind == "snare") return -4.0f;
    if (kind == "tom")                     return -5.0f;
    if (kind == "crash" || kind == "china") return -10.0f;
    if (kind == "ride")                    return -10.0f;
    if (kind == "hihat" || kind == "stack" || kind == "splash") return -12.0f;
    if (kind == "cowbell")                 return -14.0f;
    return -16.0f;   // tambourine, other percussion
}

// a choice per slot: "pack/piece", or empty = PercForge's generated sound
using KitChoice = std::array<juce::String, kNumSlots>;

// ---- starting kits: one click fills every slot, then any slot can be changed
struct Recipe { const char* name; const char* about; std::array<const char*, kNumSlots> pieces; };
inline const std::vector<Recipe>& recipes()
{
    // slot order: kick, snare, hi-hat, tom 1, tom 2, floor tom, floor tom 2, crash 1, crash 2, crash 3, ride, china,
    //             splash, splash 2, stack, cowbell, tambourine
    static const std::vector<Recipe> r {
        { "Jazz club", "A club house kit played with sticks: small kick, open snare, dark ride, flat ride",
          { "virtuosity/kick", "virtuosity/snare", "virtuosity/hh", "virtuosity/htom", "", "virtuosity/ltom", "",
            "virtuosity/crash", "virtuosity/crashsizzle", "virtuosity/flatride", "virtuosity/ride", "", "", "", "",
            "vcsl/cowbell1", "vcsl/tamb3" } },
        { "Jazz brushes", "Brushes on snare, hi-hat, ride and crash",
          { "virtuosity/kick", "unruly/snare14brush", "unruly/hat14brush", "virtuosity/htom", "", "virtuosity/ltom", "",
            "unruly/crash16brush", "virtuosity/crashsizzle", "", "unruly/ride20brush", "", "", "", "",
            "vcsl/cowbell1", "vcsl/tamb3" } },
        { "Rock", "A big, roomy kit: 24\" kick, four toms, crashes, china and stack",
          { "bigrusty/kick24", "bigrusty/snare14", "bigrusty/hat14", "bigrusty/tom14", "bigrusty/tom15", "bigrusty/tom18",
            "bigrusty/tom22", "bigrusty/crash17", "bigrusty/crashsizzle17", "bigrusty/ridesizzle19", "bigrusty/ride22",
            "bigrusty/china18", "", "", "bigrusty/stack", "vcsl/cowbell1", "vcsl/tamb3" } },
        { "Metal", "Deeply sampled, tight and punchy: double kick, three crashes, china and stack",
          { "smdrums/kick", "smdrums/snare65", "smdrums/hat", "smdrums/tom1", "smdrums/tom2", "smdrums/tom3", "smdrums/tom4",
            "smdrums/crash17", "smdrums/crash16", "smdrums/crash15", "smdrums/ride20", "smdrums/china", "smdrums/crash13",
            "", "bigrusty/stack", "vcsl/cowbell2", "vcsl/tamb4" } },
        { "Funk", "Tight 20\" kick, crisp 13\" snare, hi-hat on the tip, stereo overheads",
          { "unruly/kick20", "unruly/snare13", "unruly/hat14", "bigrusty/tom14", "", "bigrusty/tom18", "",
            "unruly/crash16", "bigrusty/crashsizzle17", "", "unruly/ride20", "", "", "", "",
            "vcsl/cowbell1", "vcsl/tamb3" } },
        { "Indie", "Dry and characterful: dirty kick, muted maple snare, snares-off toms",
          { "unruly/kick20dirty", "frankensnare/maple14muted", "unruly/hat14shank", "unruly/tom13", "", "unruly/tom22", "",
            "unruly/crash16bow", "bigrusty/crashsizzle17", "", "bigrusty/ridesizzle19", "", "", "", "",
            "vcsl/cowbell1", "vcsl/tamb3" } },
        { "Punk brushes", "Swirly: a marching bass drum as kick, brushed snare and hats, five toms, broken crash and splash",
          { "swirly/kickmarch", "swirly/snare", "swirly/hat", "swirly/tommhi", "swirly/tommlow", "swirly/tomfloor", "",
            "swirly/crash", "swirly/crashbroken", "", "swirly/ride", "swirly/china", "swirly/splash", "swirly/splashcracked", "",
            "swirly/cowbell", "vcsl/tamb3" } },
        { "Garage (lo-fi)", "Gogodze: a small kit heard through seven mics, close to far rooms; cymbals from Swirly",
          { "gogodze/kick", "gogodze/snare", "gogodze/hat", "gogodze/tomhi", "gogodze/tommid", "gogodze/tomlo", "",
            "swirly/crashbroken", "unruly/crash16bow", "", "swirly/ride", "", "swirly/splashcracked", "", "",
            "vcsl/cowbell1", "vcsl/tamb3" } },
        { "Hand drums", "Cajon kick, brushed snare and hats, djembe, darbouka and bongos on the toms",
          { "swirly/kickcajon", "swirly/snare", "swirly/hatquarter", "swirly/bongohi", "swirly/bongolo", "swirly/djembe", "swirly/darbouka",
            "swirly/splash", "virtuosity/crashsizzle", "", "virtuosity/ride", "", "", "", "",
            "swirly/cowbell", "vcsl/tamb3" } },
    };
    return r;
}

// what the background job is doing, for the editor
enum class Stage { idle, downloading, unpacking, loading, done, failed };
} // namespace realkits
