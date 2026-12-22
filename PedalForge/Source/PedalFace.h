#pragma once
// What is printed on each pedal and where: every control of the pedal type sits on the pedal itself.
//   - up to 3 big knobs (the main controls) in a row under the display
//   - the other controls as mini knobs, mini toggle switches (2-3 choices, on/off) or rotary selectors
//     (4+ choices): two beside the footswitch, the rest in rows under the big knobs
//   - pedals with many controls are wider (widthUnits), like big pedals in real life
//   - the space left between the controls and the footswitch shows the skin's picture, with the name over it
// Plain C++ (no JUCE), used by the editor for drawing and for hit-testing.
#include "PedalParams.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace face
{
struct Box { float x = 0, y = 0, w = 0, h = 0; float cx() const { return x + w * 0.5f; } float cy() const { return y + h * 0.5f; }
             float r() const { return x + w; } float b() const { return y + h; } };

enum Kind { kKnob, kMini, kSelector, kToggle, kTreadle };

// engage (bypass) switch styles seen on real pedals
enum Switch { kStomp,     // bare metal dome on a hex nut
              kTopper,    // metal switch with a big coloured plastic cap on it
              kSoft,      // small soft-touch button with a rubber top
              kRing,      // metal button inside a light ring (the ring is the LED)
              kPad,       // wide rubber pad over the lower part of the pedal (compact pedals)
              kNumSwitches };
inline const char* const kSwitchNames[kNumSwitches] { "stomp", "topper", "soft", "ring", "pad" };

// each type's usual switch, for variety on the board (a skin can choose others)
inline constexpr Switch kDefaultSwitch[pedal::kNumModules] {
    kPad,     // gate
    kSoft,    // swell
    kTopper,  // env
    kStomp,   // vibe
    kStomp,   // phaser
    kRing,    // flanger
    kPad,     // chorus
    kTopper,  // trem
    kRing,    // rotary
    kSoft,    // delay
    kRing,    // reverb
    kStomp,   // wah
    kPad,     // harmonizer
    kSoft,    // loop
    kStomp,   // bass
    kTopper,  // slicer
    kRing,    // step filter
    kPad,     // arpeggiator
    kStomp,   // bit crusher
    kRing,    // ring mod
    kSoft,    // freeze (a soft switch, like the real ones)
    kTopper,  // guitar synth
};

// the big knobs of each type (-1: none); the wah's main control is its treadle
inline constexpr int kMain[pedal::kNumModules][3] {
    { pedal::pGateThresh, pedal::pGateRelease, pedal::pGateRange },
    { pedal::pSwellRise,  pedal::pSwellSens,   -1 },
    { pedal::pWahSens,    pedal::pWahFreq,     pedal::pWahQ },
    { pedal::pVibeSpeed,  pedal::pVibeIntensity, pedal::pVibeLevel },
    { pedal::pPhRate,     pedal::pPhDepth,     pedal::pPhFeedback },
    { pedal::pFlRate,     pedal::pFlDepth,     pedal::pFlFeedback },
    { pedal::pChRate,     pedal::pChDepth,     pedal::pChMix },
    { pedal::pTrRate,     pedal::pTrDepth,     pedal::pTrPan },
    { pedal::pRtDrive,    pedal::pRtBalance,   pedal::pRtMix },
    { pedal::pDlTime,     pedal::pDlFeedback,  pedal::pDlMix },
    { pedal::pRvDecay,    pedal::pRvTone,      pedal::pRvMix },
    { pedal::pPwPedal,    -1,                  -1 },
    { pedal::pHmV1Level,  pedal::pHmV2Level,   pedal::pHmDry },
    { pedal::pLpSend,     pedal::pLpReturn,    pedal::pLpMix },
    { pedal::pBsBass,     pedal::pBsSub,       pedal::pBsTone },
    { pedal::pSlDepth,    pedal::pSlGate,      pedal::pSlSmooth },
    { pedal::pSfLow,      pedal::pSfHigh,      pedal::pSfReso },
    { pedal::pArGate,     pedal::pArDry,       pedal::pArLevel },
    { pedal::pBcBits,     pedal::pBcRate,      pedal::pBcMix },
    { pedal::pRmFreq,     pedal::pRmLfoDepth,  pedal::pRmMix },
    { pedal::pFzRise,     pedal::pFzLevel,     pedal::pFzDry },
    { pedal::pGsFilter,   pedal::pGsSweep,     pedal::pGsLevel },
};

inline int choiceCount (int p)
{
    const auto& s = pedal::kParams[p];
    return s.kind == pedal::kFloat ? 0 : (int) std::lround (s.max - s.min) + 1;
}

inline Kind kindOf (int p, bool main)
{
    if (p == pedal::pPwPedal) return kTreadle;
    const auto& s = pedal::kParams[p];
    if (s.kind == pedal::kFloat) return main ? kKnob : kMini;
    return choiceCount (p) <= 3 ? kToggle : kSelector;
}

// all the type's controls: the main ones first, then the rest in table order
inline std::vector<int> controlsOf (int type)
{
    std::vector<int> out;
    for (int p : kMain[type]) if (p >= 0) out.push_back (p);
    const auto& tk = pedal::typeKnobs()[(size_t) type];
    for (int k = 0; k < tk.count; ++k)
        if (std::find (out.begin(), out.end(), tk.param[k]) == out.end()) out.push_back (tk.param[k]);
    return out;
}
inline int mainCount (int type)
{
    int n = 0;
    for (int p : kMain[type]) if (p >= 0) ++n;
    return n;
}

// design sizes for a 252 px tall pedal, whose usual width is about 112 px per width unit
inline constexpr float kDesignH = 252.0f, kUnitW = 112.0f, kCellW = 30.0f;
inline int columnsFor (float w, float sy) { return std::max (1, (int) ((w - 14.0f * sy) / (kCellW * sy))); }

// width in pedal widths: 1, 1.5 or 2, the smallest that holds every control
inline float widthUnits (int type)
{
    if (type == pedal::mPedalWah) return 1.5f;   // the treadle takes the left side
    if (type == pedal::mLoop) return 2.0f;       // room for the signal-path screen
    const int extras = (int) controlsOf (type).size() - mainCount (type);
    for (float u : { 1.0f, 1.5f, 2.0f })
    {
        const int rows = u < 1.25f ? 1 : 2;
        if (extras <= 2 + rows * columnsFor (kUnitW * u, 1.0f)) return u;
    }
    return 2.0f;
}

// short label printed under a control
inline std::string label (int p)
{
    static const char* const map[][2] {
        { "Sensitivity", "SENS" }, { "Feedback", "FDBK" }, { "Pre-delay", "PRE" }, { "Diffusion", "DIFF" },
        { "Character", "CHAR" }, { "Resonance", "RESO" }, { "Mic Spread", "SPREAD" }, { "Horn/Drum", "HORN" },
        { "Threshold", "THRESH" }, { "Release", "REL" }, { "Intensity", "INTENS" }, { "Volume", "VOL" },
        { "Direction", "DIR" }, { "Voicing", "VOICE" }, { "Auto Rate", "AUTO" }, { "Env Sens", "ENV" },
        { "Mod Rate", "M.RATE" }, { "Low Cut", "LO CUT" }, { "Flip Phase", "FLIP" }, { "V1 Level", "V1" },
        { "V2 Level", "V2" }, { "Voice 1", "INT 1" }, { "Voice 2", "INT 2" }, { "V1 Pan", "V1 PAN" },
        { "V2 Pan", "V2 PAN" }, { "Stages", "STAGE" }, { "Center", "CENTER" }, { "Manual", "MANUAL" },
        { "Spread", "SPREAD" }, { "Stereo", "STEREO" }, { "Detune", "DETUNE" }, { "Balance", "HORN" },
        { "Playing", "PLAY" }, { "Arp Level", "ARP" }, { "Ping-Pong", "P.PONG" }, { "Pattern", "PATT" },
        { "Octaves", "OCT" }, { "Synth Level", "SYNTH" }, { "Freeze Level", "FREEZE" }, { "LFO Rate", "LFO" },
        { "LFO Depth", "DEPTH" }, { "Carrier", "CARR" }, { "Frequency", "FREQ" }, { "Interval", "INTVL" },
    };
    const char* name = pedal::kParams[p].name;
    for (const auto& m : map) if (std::strcmp (m[0], name) == 0) return m[1];
    std::string s (name);
    for (auto& c : s) c = (char) std::toupper ((unsigned char) c);
    return s.size() > 6 ? s.substr (0, 6) : s;
}

struct Control { int param = -1; Kind kind = kMini; int steps = 0; float x = 0, y = 0, r = 0; Box area; };

struct Face
{
    std::vector<Control> controls;
    Box display, art, name, sw;   // art.h == 0: no room for a picture
    float ledX = 0, ledY = 0;
    bool ledInSwitch = false;     // ring switch: its ring is the LED
    float sy = 1;
};

// the face of a w x h pedal of this type
inline Face layout (int type, float w, float h, Switch sw)
{
    Face f;
    const float sy = h / kDesignH;
    f.sy = sy;
    f.display = { 9.0f, 20.0f * sy, w - 18.0f, 14.0f * sy };
    if (type == pedal::mLoop) f.display = { 12.0f, 14.0f * sy, w - 24.0f, 96.0f * sy };   // the signal-path screen

    const auto ctl = controlsOf (type);
    const int nMain = mainCount (type);
    std::vector<int> extras (ctl.begin() + nMain, ctl.end());

    // the engage switch
    if (sw == kPad) f.sw = { 8.0f, h * 0.755f, w - 16.0f, h * 0.245f - 8.0f };
    else
    {
        const float d = std::clamp (h * 0.13f, 24.0f, 36.0f) * (sw == kSoft ? 0.85f : 1.0f);
        f.sw = { w * 0.5f - d * 0.5f, h - h * 0.135f - d * 0.5f, d, d };
    }
    f.ledInSwitch = sw == kRing;
    if (sw == kPad) { f.ledX = w * 0.5f; f.ledY = f.sw.y - 7.0f * sy; }
    else { f.ledX = w * 0.5f; f.ledY = f.sw.y - 8.0f * sy; }

    const float miniR = std::min (8.0f * sy, w * 0.09f);
    float y = f.display.b() + 4.0f * sy;
    float gridX0 = 7.0f, gridW = w - 14.0f;

    if (type == pedal::mPedalWah)
    {
        // treadle on the left, the other controls in a grid on its right
        Control t; t.param = pedal::pPwPedal; t.kind = kTreadle;
        t.area = { 9.0f, y + 2.0f * sy, (w - 18.0f) * 0.5f, 104.0f * sy };
        f.controls.push_back (t);
        gridX0 = t.area.r() + 4.0f;
        gridW = w - 7.0f - gridX0;
    }
    else if (nMain > 0)
    {
        const float r = std::min (13.0f * sy, w / (float) std::max (3, nMain) * 0.24f);
        const float ky = y + r + 7.0f * sy;
        const float pad = w < kUnitW * 1.25f * sy ? w * 0.08f : w * 0.12f;
        for (int i = 0; i < nMain; ++i)
        {
            Control c; c.param = ctl[(size_t) i]; c.kind = kindOf (c.param, true); c.steps = choiceCount (c.param);
            c.x = pad + ((float) i + 0.5f) * (w - 2.0f * pad) / (float) nMain;
            c.y = ky; c.r = r;
            f.controls.push_back (c);
        }
        y = ky + r + 13.0f * sy;
    }

    // two controls beside the footswitch (not with the wide pad)
    size_t next = 0;
    if (sw != kPad)
        for (int side = 0; side < 2 && next < extras.size(); ++side, ++next)
        {
            Control c; c.param = extras[next]; c.kind = kindOf (c.param, false); c.steps = choiceCount (c.param);
            c.r = miniR;
            c.x = side == 0 ? 7.0f + miniR + 6.0f * sy : w - 7.0f - miniR - 6.0f * sy;
            c.y = f.sw.cy() - 4.0f * sy;
            f.controls.push_back (c);
        }

    // the rest in rows
    const float cellH = 2.0f * miniR + 13.0f * sy;
    const int cols = std::max (1, (int) (gridW / (kCellW * sy)));
    float rowY = type == pedal::mPedalWah ? f.display.b() + 6.0f * sy : y;
    while (next < extras.size())
    {
        const int n = (int) std::min ((size_t) cols, extras.size() - next);
        for (int i = 0; i < n; ++i, ++next)
        {
            Control c; c.param = extras[next]; c.kind = kindOf (c.param, false); c.steps = choiceCount (c.param);
            c.r = miniR;
            c.x = gridX0 + ((float) i + 0.5f) * gridW / (float) n;
            c.y = rowY + miniR + 2.0f * sy;
            f.controls.push_back (c);
        }
        rowY += cellH;
    }
    float top = type == pedal::mPedalWah ? std::max (rowY, f.controls[0].area.b() + 4.0f * sy) : std::max (y, rowY);
    top += 2.0f * sy;

    // the picture fills what is left above the switch (and the LED)
    const float bottom = std::min (f.sw.y, f.ledY - 6.0f * sy) - 4.0f * sy;
    if (bottom - top > 24.0f * sy) f.art = { 7.0f, top, w - 14.0f, bottom - top };
    const float nameH = std::min (22.0f * sy, w * 0.17f);
    const float nameY = f.art.h > 0 ? std::max (f.art.y, f.art.b() - nameH - 3.0f * sy) : top;
    f.name = { 4.0f, nameY, w - 8.0f, nameH };
    return f;
}
} // namespace face
