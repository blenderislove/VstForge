#pragma once
// The jam session (message thread): the conductor's decisions (Jam.h) turned into grooves from the beat generator,
// handed to the audio thread's Drive. The processor owns it and ticks it from its timer, so the jam keeps going
// with the window closed. Plain C++ (no JUCE).
#include "Jam.h"
#include "BeatGen.h"
#include <deque>
#include <map>
#include <memory>
#include <string>

namespace jam
{
// a groove you liked ("Keep this"): its settings (with the kick it heard) and tempo
struct Kept
{
    beatgen::Settings set;
    double bpm = 120.0;
};

// the key a meter is remembered by: "4/4", "4/4 triplet", "7/8 223"
inline std::string meterKey (const Reading& r)
{
    std::string k = std::to_string (r.num) + "/" + std::to_string (r.den);
    if (r.triplet) k += " triplet";
    if (r.groups != nullptr) k += std::string (" ") + r.groups;
    return k;
}
inline std::string meterText (const Reading& r)
{
    std::string g;
    if (r.groups != nullptr)
        for (const char* c = r.groups; *c != 0; ++c) g += (g.empty() ? "" : "+") + std::string (1, *c);
    return std::to_string (r.num) + "/" + std::to_string (r.den) + (g.empty() ? "" : " (" + g + ")")
         + (r.triplet ? ", triplet feel" : "");
}

// does a style play this meter: the bar, straight or triplet, and an odd bar's groups
inline bool styleFits (const beatgen::Style& st, const Reading& r)
{
    if (st.num != r.num || st.den != r.den || st.konnakol) return false;
    const double perQuarter = st.steps / beatgen::barQuarters (st);
    const bool trip = (int) std::lround (perQuarter) % 3 == 0;   // 12 or 24 steps in 4/4, 9 in 3/4
    if (r.den == 4 && trip != r.triplet) return false;
    if (r.groups != nullptr && st.groups != nullptr && std::string (r.groups) != st.groups) return false;
    return true;
}
// the styles for a meter: the one you liked for it first, then the generator's style, then the rest in order
inline std::vector<int> stylesFor (const Reading& r, int liked, int generatorStyle)
{
    std::vector<int> out;
    auto add = [&] (int id) { if (id >= 0 && std::find (out.begin(), out.end(), id) == out.end() && styleFits (beatgen::styleOf (id), r)) out.push_back (id); };
    add (liked);
    add (generatorStyle);
    for (int i = 0; i < (int) beatgen::styles().size(); ++i) add (i);
    if (out.empty())   // nothing written for it (5/8): konnakol styles in the same bar, else the plainest 4/4
        for (int i = 0; i < (int) beatgen::styles().size(); ++i)
            if (beatgen::styles()[(size_t) i].num == r.num && beatgen::styles()[(size_t) i].den == r.den) out.push_back (i);
    if (out.empty()) out.push_back (0);
    return out;
}

class Session
{
public:
    Ear ear;
    Drive drive;
    Conductor conductor;
    std::atomic<bool> listening { false };   // the audio thread feeds the ear while on

    // options (message thread)
    bool kickOnAccents = true, followBusy = true, live = true;
    double earlyMs = 12.0;                   // the drums ahead of what they hear (your round-trip latency)
    int generatorStyle = 0;                  // used when it fits what you play
    std::map<std::string, int> liked;        // meter -> the style kept for it

    // what the UI shows
    enum class Shown { off, listening, comingIn, playing, paused };
    Shown shown = Shown::off;
    Reading heard;                           // what it hears (heard.heard = a steady pulse)
    // what comes in, for the meter and the help line: set by the audio thread / each tick
    std::atomic<bool> noInput { false };     // audio thread: the plugin's input is not connected (fed silence)
    float inputDb = -100.0f;                 // the loudest 10 ms of the last 0.2 s
    float quietFor = 0.0f;                   // seconds with nothing (below -60 dB) coming in
    int notesHeard = 0;                      // note starts in the last 4 s
    Reading guess;                           // the best reading so far, even if not steady yet
    int style = -1;                          // the style playing
    beatgen::Settings set;                   // the groove playing (this pass)
    std::shared_ptr<perc::GrooveSeq> current;   // the pass playing (or about to)

    void setListening (bool on, perc::GroovePlayer& player)
    {
        if (on == listening.load()) return;
        if (on)
        {
            ear.askReset();
            conductor.listen (true);
            shown = Shown::listening;
            style = -1;
            heard = guess = {};
            quietFor = 0.0f;
            notesHeard = 0;
            drive.stopNow.store (false);
            drive.startSeq.store (nullptr);
        }
        else
        {
            conductor.listen (false);
            // the audio thread only runs the drive while listening, so stop the drums here (not via the drive)
            drive.startSeq.store (nullptr);
            drive.stopNow.store (true);
            if (drive.running.load() || player.nowPlaying() == current.get()) player.stop();
            player.queue (nullptr);
            drive.running.store (false);
            player.setRate (1.0);
            queued.reset();
            shown = Shown::off;
        }
        listening.store (on);
    }

    // ~20 times a second (the processor's timer)
    void tick (perc::GroovePlayer& player, double sr)
    {
        if (! listening.load()) return;
        drive.early.store (earlyMs * 0.001 * sr);
        const auto h = read (ear);
        {
            // the meter, and whether anything comes in at all
            float top = -100.0f;
            for (int i = std::max (0, h.size() - 20); i < h.size(); ++i) top = std::max (top, h.lvl[(size_t) i]);
            inputDb = top;
            quietFor = top < -60.0f ? quietFor + 0.05f : 0.0f;
            const float thr = 0.3f * detail::percentile (h.on, 0.97f);
            notesHeard = 0;
            for (int i = std::max (1, h.size() - 400); i + 1 < h.size(); ++i)
                if (h.on[(size_t) i] > thr && thr > 0.5f && h.on[(size_t) i] > h.on[(size_t) i - 1] && h.on[(size_t) i] >= h.on[(size_t) i + 1]) ++notesHeard;
            if (++guessTick % 5 == 0) guess = analyse (h, conductor.tempo);   // a guess for the screen, a few times a second
        }
        const auto st = conductor.step (h);
        if (conductor.now.heard) heard = conductor.now;
        else if (! st.start && shown == Shown::listening) heard = {};
        if (st.grid) drive.grid.write (gridOf (st.heard, ear));
        if (st.stop)
        {
            drive.stopNow.store (true);
            player.queue (nullptr);
            queued.reset();
            shown = Shown::paused;
        }
        if (st.start)
        {
            heard = st.heard;
            const auto fits = stylesFor (heard, likedFor (heard), generatorStyle);
            if (st.newMeter || style < 0 || std::find (fits.begin(), fits.end(), style) == fits.end())
                style = fits.front();
            startNew (heard);
            shown = Shown::comingIn;
        }
        else if (shown == Shown::comingIn || shown == Shown::playing)
        {
            const auto* now = player.nowPlaying();
            if (current != nullptr && now == current.get()) shown = Shown::playing;
            if (queued != nullptr && now == queued.get())
            {
                current = queued;        // the next pass has started
                set = queuedSet;
                queued.reset();
            }
            // the next pass waits in the player (new variation, your latest accents and busyness)
            if (shown == Shown::playing && queued == nullptr && now == current.get())
            {
                queuedSet = passFor (heard, set.seed * 1103515245u + 12345u);
                queued = make (queuedSet, heard.bpm());
                player.queue (queued.get());
            }
        }
    }

    // "Something else": the next style for this meter and a new variation, from the next 1
    void somethingElse (perc::GroovePlayer& player)
    {
        if (! heard.heard || style < 0) return;
        const auto fits = stylesFor (heard, likedFor (heard), generatorStyle);
        auto it = std::find (fits.begin(), fits.end(), style);
        style = fits[(size_t) (it == fits.end() ? 0 : (it - fits.begin() + 1) % (long) fits.size())];
        player.queue (nullptr);
        queued.reset();
        startNew (heard);
    }
    // "Keep this": the groove playing, remembered; its style becomes the one for this meter
    Kept keepThis()
    {
        if (style >= 0 && heard.heard) liked[meterKey (heard)] = style;
        Kept k;
        k.set = set;
        k.bpm = heard.heard ? heard.bpm() : 120.0;
        return k;
    }
    // a groove this session made, if it is that one (it stays alive while the audio thread may hold it)
    std::shared_ptr<perc::GrooveSeq> find (const perc::GrooveSeq* p) const
    {
        for (const auto& s : alive) if (p != nullptr && s.get() == p) return s;
        return nullptr;
    }
    std::string styleName() const { return style >= 0 ? beatgen::styleOf (style).name : std::string(); }

private:
    int guessTick = 0;
    std::shared_ptr<perc::GrooveSeq> queued;
    beatgen::Settings queuedSet;
    std::deque<std::shared_ptr<perc::GrooveSeq>> alive;   // the last few, so the audio thread never holds a freed one

    int likedFor (const Reading& r) const
    {
        const auto it = liked.find (meterKey (r));
        return it != liked.end() ? it->second : -1;
    }

    void startNew (const Reading& r)
    {
        set = passFor (r, set.seed * 2654435761u + 1013904223u);
        current = make (set, r.bpm());
        drive.startSeq.store (current.get());
    }

    // one pass: 4 bars of the style, a fill at the end, as busy as you play, the kick on your accents
    beatgen::Settings passFor (const Reading& r, uint32_t seed) const
    {
        beatgen::Settings s;
        s.style = style;
        s.bars = 4;
        s.fillEvery = 4;
        s.seed = seed % 1000000u + 1u;
        s.live = live;
        s.crashStart = false;
        if (followBusy)
        {
            s.variation = std::clamp (0.12f + 0.28f * (r.busy - 1.0f), 0.05f, 0.9f);
            if (r.busy > 2.2f) s.ghosts = std::clamp (0.15f * (r.busy - 2.0f), 0.0f, 0.6f);
        }
        if (kickOnAccents && ! r.accents.empty())
        {
            s.follow = true;
            s.kickBeats = r.accents;
            if (std::none_of (s.kickBeats.begin(), s.kickBeats.end(), [] (double b) { return b < 1e-6; }))
                s.kickBeats.insert (s.kickBeats.begin(), 0.0);   // always on the 1
            s.kickLen = r.barQuarters();
        }
        return s;
    }

    std::shared_ptr<perc::GrooveSeq> make (const beatgen::Settings& s, double bpm)
    {
        auto seq = std::make_shared<perc::GrooveSeq>();
        const double spb = 60.0 / std::max (30.0, bpm);
        for (const auto& hit : beatgen::generate (s))
            seq->events.push_back ({ hit.beat * spb, hit.note, hit.vel, hit.say });
        seq->bpm = std::max (30.0, bpm);
        for (double b : beatgen::barStarts ({ s })) seq->barStarts.push_back (b * spb);
        seq->bars = (int) seq->barStarts.size() - 1;
        seq->length = seq->barStarts.back();
        alive.push_back (seq);
        while (alive.size() > 8) alive.pop_front();
        return seq;
    }
};
} // namespace jam
