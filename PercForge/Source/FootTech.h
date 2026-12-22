#pragma once
// Bass-drum foot techniques, read from the timing of the kicks. Plain C++.
//
// Drummers do not play every kick the same way:
//   heel up    the whole leg drives the beater, heel off the footboard (the everyday loud stroke)
//   heel down  heel resting on the board, only the ankle moves (soft, spaced-out kicks: jazz, ballads)
//   slide      heel-toe / slide: one foot, two quick strokes, the foot sliding up the board for the second (gallops)
//   swivel     the foot pivots left and right on the board, one stroke each way, for runs faster than an ankle can
//              play (fast single-foot bursts and very fast double-kick runs)
// Which foot: kicks closer than 170 ms in a run of three or more alternate between the feet on a double pedal (as the
// 3D drummer plays them), a kick 2 note is the left foot, everything else the right foot.
#include <algorithm>
#include <vector>

namespace perc
{
enum class FootTech { HeelUp = 0, HeelDown, Slide, Swivel };

inline const char* footTechName (FootTech t)
{
    switch (t)
    {
        case FootTech::HeelDown: return "heel down";
        case FootTech::Slide:    return "heel-toe slide";
        case FootTech::Swivel:   return "swivel";
        case FootTech::HeelUp:
        default:                 return "heel up";
    }
}
// a short mark for the grid ("" = heel up, the usual stroke: not marked)
inline const char* footTechMark (FootTech t)
{
    switch (t)
    {
        case FootTech::HeelDown: return "hd";
        case FootTech::Slide:    return "sl";
        case FootTech::Swivel:   return "sw";
        case FootTech::HeelUp:
        default:                 return "";
    }
}

struct FootStroke
{
    double t = 0.0;      // seconds
    float vel = 0.0f;
    bool leftKick = false;   // a kick 2 note (left foot whatever the run)
    bool left = false;       // which foot plays it (filled in)
    FootTech tech = FootTech::HeelUp;   // (filled in)
};

// thresholds (seconds) shared by the grid and the 3D drummer
constexpr double kRunGap = 0.17;       // double-kick runs: kicks closer than this alternate feet
constexpr double kSwivelGap = 0.11;    // one foot, strokes closer than this, three or more in a row: swivel
constexpr double kSlideGap = 0.14;     // one foot, two strokes closer than this: heel-toe slide
constexpr double kHeelDownGap = 0.3;   // soft kicks at least this far from the foot's other strokes: heel down
constexpr float kHeelDownVel = 0.45f;

// strokes sorted by time; fills in foot and technique
inline void classifyKicks (std::vector<FootStroke>& k)
{
    const int n = (int) k.size();
    // feet: runs of 3+ kicks under kRunGap alternate, starting on the right foot
    for (int i = 0; i < n;)
    {
        int j = i + 1;
        while (j < n && k[(size_t) j].t - k[(size_t) j - 1].t < kRunGap) ++j;
        const bool run = j - i >= 3;
        bool next = false;
        for (int m = i; m < j; ++m)
        {
            auto& s = k[(size_t) m];
            if (s.leftKick) { s.left = true; next = false; continue; }
            s.left = run && next;
            next = run && ! s.left;
        }
        i = j;
    }
    // techniques, foot by foot
    for (int foot = 0; foot < 2; ++foot)
    {
        std::vector<int> idx;
        for (int i = 0; i < n; ++i) if (k[(size_t) i].left == (foot == 1)) idx.push_back (i);
        const int m = (int) idx.size();
        auto gapBefore = [&] (int a) { return a > 0 ? k[(size_t) idx[(size_t) a]].t - k[(size_t) idx[(size_t) a - 1]].t : 1e9; };
        for (int a = 0; a < m;)
        {
            // a burst: this foot's strokes each closer than kSlideGap to the one before
            int b = a + 1;
            while (b < m && gapBefore (b) <= kSlideGap) ++b;
            const int len = b - a;
            bool fastAll = true;
            for (int c = a + 1; c < b; ++c) fastAll = fastAll && gapBefore (c) <= kSwivelGap;
            for (int c = a; c < b; ++c)
            {
                auto& s = k[(size_t) idx[(size_t) c]];
                if (len >= 3 && fastAll)  s.tech = FootTech::Swivel;
                else if (len >= 2)        s.tech = FootTech::Slide;
                else
                {
                    const double after = c + 1 < m ? k[(size_t) idx[(size_t) c + 1]].t - s.t : 1e9;
                    s.tech = s.vel < kHeelDownVel && gapBefore (c) >= kHeelDownGap && after >= kHeelDownGap
                                 ? FootTech::HeelDown : FootTech::HeelUp;
                }
            }
            a = b;
        }
    }
}
} // namespace perc
