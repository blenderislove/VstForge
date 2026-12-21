#pragma once
// Sound packs: ready-made sounds built on the models. Plain C++.
// A sound's place in allSounds() is its program number in the host: append new packs / sounds at the END.
// `trimDb` evens out loudness between sounds; tests/leveltest.cpp measures it and fails when a sound drifts.
#include "Models.h"
#include <vector>

namespace synth
{
struct Sound
{
    const char* name;
    int model;
    float knobs[kNumKnobs];
    float attack, release, space;   // 0..1 knob positions
    float trimDb;
};

struct Pack
{
    const char* name;
    std::vector<Sound> sounds;
};

inline const std::vector<Pack>& packs()
{
    static const std::vector<Pack> p {
        { "Essentials", {
            //  name                model     knobs (see kModels for names)                attack release space  trim
            { "Grand Piano",       kPiano,   { 0.50f, 0.65f, 0.55f, 0.12f, 0.35f, 0.60f }, 0.00f, 0.25f, 0.25f, -0.4f },
            { "Bright Pop Piano",  kPiano,   { 0.80f, 0.95f, 0.45f, 0.15f, 0.45f, 0.70f }, 0.00f, 0.20f, 0.20f,  1.8f },
            { "Soft Felt Piano",   kPiano,   { 0.10f, 0.25f, 0.65f, 0.08f, 0.15f, 0.50f }, 0.00f, 0.35f, 0.35f, -2.2f },
            { "Honky-Tonk",        kPiano,   { 0.70f, 0.80f, 0.40f, 0.85f, 0.50f, 0.50f }, 0.00f, 0.20f, 0.15f,  4.3f },

            { "Rock Organ",        kOrgan,   { 0.80f, 1.00f, 0.60f, 0.00f, 0.55f, 0.70f }, 0.00f, 0.10f, 0.15f, -0.1f },
            { "Jazz Organ",        kOrgan,   { 0.70f, 0.90f, 0.00f, 0.70f, 0.10f, 0.40f }, 0.00f, 0.08f, 0.15f, -0.2f },
            { "Gospel Full",       kOrgan,   { 1.00f, 1.00f, 1.00f, 0.30f, 0.30f, 0.65f }, 0.00f, 0.12f, 0.30f, -0.2f },
            { "Church Flutes",     kOrgan,   { 0.60f, 0.80f, 0.25f, 0.00f, 0.00f, 0.00f }, 0.15f, 0.35f, 0.65f,  0.4f },

            { "String Ensemble",   kStrings, { 0.50f, 0.50f, 0.35f, 0.30f, 0.30f, 0.75f }, 0.45f, 0.45f, 0.40f, -0.4f },
            { "Slow Strings",      kStrings, { 0.35f, 0.60f, 0.30f, 0.15f, 0.40f, 0.85f }, 0.70f, 0.60f, 0.55f,  1.3f },
            { "Chamber Strings",   kStrings, { 0.65f, 0.25f, 0.45f, 0.55f, 0.00f, 0.50f }, 0.35f, 0.35f, 0.30f, -0.1f },
            { "Synth Strings",     kStrings, { 0.75f, 0.90f, 0.00f, 0.00f, 0.50f, 1.00f }, 0.45f, 0.50f, 0.45f, -0.8f },

            { "Choir Aahs",        kChoir,   { 0.50f, 0.20f, 0.60f, 0.35f, 0.50f, 0.75f }, 0.45f, 0.50f, 0.50f, -1.0f },
            { "Choir Oohs",        kChoir,   { 0.00f, 0.15f, 0.60f, 0.30f, 0.35f, 0.75f }, 0.50f, 0.55f, 0.55f,  1.2f },
            { "Dark Choir",        kChoir,   { 0.20f, 0.30f, 0.75f, 0.25f, 0.20f, 0.80f }, 0.55f, 0.60f, 0.60f,  0.7f },
            { "Airy Voices",       kChoir,   { 0.75f, 0.60f, 0.50f, 0.20f, 0.70f, 1.00f }, 0.55f, 0.60f, 0.55f,  3.0f },
        } },
        { "Bass & Pads", {
            // Bass knobs: Tone, Envelope, Decay, Sub, Drive, Glide (above 0 = one note at a time, sliding)
            { "Finger Bass",       kBass,    { 0.30f, 0.15f, 0.45f, 0.20f, 0.15f, 0.00f }, 0.00f, 0.12f, 0.05f,  0.4f },
            { "Pick Bass",         kBass,    { 0.50f, 0.35f, 0.35f, 0.10f, 0.30f, 0.00f }, 0.00f, 0.10f, 0.05f, -0.2f },
            { "Sub Bass",          kBass,    { 0.10f, 0.05f, 0.80f, 1.00f, 0.05f, 0.00f }, 0.00f, 0.15f, 0.00f, -0.1f },
            { "Synth Bass",        kBass,    { 0.30f, 0.60f, 0.30f, 0.50f, 0.35f, 0.00f }, 0.00f, 0.12f, 0.10f, -0.1f },
            { "Acid Slide",        kBass,    { 0.20f, 0.95f, 0.25f, 0.10f, 0.60f, 0.30f }, 0.00f, 0.10f, 0.10f,  0.5f },
            { "Growl Bass",        kBass,    { 0.45f, 0.45f, 0.55f, 0.40f, 0.90f, 0.15f }, 0.00f, 0.12f, 0.05f,  3.0f },
            // Pad knobs: Brightness, Motion, Detune, Air, Sweep, Width
            { "Warm Pad",          kPad,     { 0.40f, 0.35f, 0.45f, 0.15f, 0.35f, 0.80f }, 0.45f, 0.55f, 0.45f, -0.4f },
            { "Glass Pad",         kPad,     { 0.80f, 0.25f, 0.25f, 0.40f, 0.15f, 0.90f }, 0.35f, 0.60f, 0.55f, -0.7f },
            { "Slow Sweep",        kPad,     { 0.55f, 0.50f, 0.50f, 0.20f, 0.85f, 0.85f }, 0.50f, 0.60f, 0.50f, -0.1f },
            { "Dark Drone",        kPad,     { 0.15f, 0.60f, 0.60f, 0.10f, 0.50f, 0.70f }, 0.60f, 0.70f, 0.60f,  1.5f },
            { "Airy Pad",          kPad,     { 0.60f, 0.30f, 0.40f, 0.85f, 0.30f, 1.00f }, 0.50f, 0.60f, 0.55f, -0.4f },
        } },
        { "Your Samples", {
            // plays the folder of samples you load (Sampler.h); its level is set when it loads, so no trim
            { "Your Samples",      kSampler, { 1.00f, 0.50f, 0.00f, 0.00f, 0.00f, 0.70f }, 0.00f, 0.30f, 0.20f,  0.0f },
            { "Your Samples: Choir", kSampler, { 0.85f, 0.60f, 0.00f, 0.60f, 0.25f, 0.85f }, 0.25f, 0.50f, 0.45f,  0.0f },
        } },
    };
    return p;
}

struct SoundRef { int pack; int index; const Sound* sound; };

inline const std::vector<SoundRef>& allSounds()
{
    static const std::vector<SoundRef> all = []
    {
        std::vector<SoundRef> v;
        for (int p = 0; p < (int) packs().size(); ++p)
            for (int i = 0; i < (int) packs()[(size_t) p].sounds.size(); ++i)
                v.push_back ({ p, i, &packs()[(size_t) p].sounds[(size_t) i] });
        return v;
    }();
    return all;
}
} // namespace synth
