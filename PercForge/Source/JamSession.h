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

// the time signatures you can be counted in to (the jam's own list: append only, the index is a user setting)
struct Meter { const char* name; int num, den, quarterTatums, barTatums; bool triplet; const char* groups; };
inline const std::vector<Meter>& meters()
{
    static const std::vector<Meter> m {
        { "4/4", 4, 4, 2, 8, false, nullptr },
        { "4/4 shuffle / triplets", 4, 4, 3, 12, true, nullptr },
        { "3/4", 3, 4, 2, 6, false, nullptr },
        { "6/8", 6, 8, 2, 6, false, nullptr },
        { "5/4", 5, 4, 2, 10, false, nullptr },
        { "7/8 (2+2+3)", 7, 8, 2, 7, false, "223" },
        { "7/8 (3+2+2)", 7, 8, 2, 7, false, "322" },
        { "9/8 (2+2+2+3)", 9, 8, 2, 9, false, "2223" },
    };
    return m;
}
// a meter and tempo as if heard
inline Reading readingFor (int meter, double bpm)
{
    const auto& m = meters()[(size_t) std::clamp (meter, 0, (int) meters().size() - 1)];
    Reading r;
    r.heard = true;
    r.num = m.num; r.den = m.den; r.groups = m.groups; r.triplet = m.triplet;
    r.quarterTatums = m.quarterTatums; r.barTatums = m.barTatums;
    r.tatumHops = 60.0 / std::clamp (bpm, 30.0, 300.0) / kHopSeconds / m.quarterTatums;
    r.confidence = 3.0f;
    r.busy = 2.0f;
    return r;
}

class Session
{
public:
    Ear ear;
    Drive drive;
    Conductor conductor;
    std::atomic<bool> listening { false };   // the audio thread feeds the ear while on

    // options (message thread)
    // how it starts: counted in (your tempo and time signature, set before; you play the first bars alone, then the
    // drums join with what you played) or by ear (it works out tempo and time signature from your playing)
    bool countIn = true;
    double countBpm = 120.0;
    int meter = 0;                           // index into meters()
    int aloneBars = 2;                       // bars you play alone after the count-in (0 = the drums start at once)
    bool click = true;                       // a soft hi-hat on the beats while you play alone
    int stopBars = 2;                        // bars without a note before the drums stop (0 = never)
    bool kickOnAccents = true, followBusy = true, live = true;
    double earlyMs = 12.0;                   // the drums ahead of what they hear (your round-trip latency)
    int generatorStyle = 0;                  // used when it fits what you play
    std::map<std::string, int> liked;        // meter -> the style kept for it

    // what the UI shows
    enum class Shown { off, listening, comingIn, playing, paused, counting, alone };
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
            drive.countStart.store (-1.0);
            queued.reset();
            if (countIn)
            {
                // the tempo and bar are yours: count in now, then you play alone, then the drums join
                heard = readingFor (meter, countBpm);
                const auto fits = stylesFor (heard, likedFor (heard), generatorStyle);
                style = fits.front();
                current = makeIntro (heard);
                drive.countQuarter.store (60.0 / heard.bpm() * ear.sampleRate());
                drive.countBarQuarters.store (heard.barQuarters());
                drive.countSeq.store (current.get());
                shown = Shown::counting;
            }
        }
        else
        {
            conductor.listen (false);
            // the audio thread only runs the drive while listening, so stop the drums here (not via the drive)
            drive.startSeq.store (nullptr);
            drive.countSeq.store (nullptr);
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
        if (countIn) { tickCounted (player, h); return; }
        conductor.stopBars = stopBars;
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
            nextPasses (player);
    }

    // where the counted-in jam is: the count-in bar, then your bars alone, then the drums (passes like by ear)
    int barsIn (double& barPos) const
    {
        Grid g;
        if (drive.countStart.load() < 0.0 || ! drive.grid.read (g) || ! g.valid()) { barPos = 0.0; return -1; }
        const double bars = ((double) ear.total.load() - g.downbeat) / (g.quarter * g.barQuarters);
        barPos = bars - std::floor (bars);
        return (int) std::floor (bars);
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
    double pausedAtHop = 0.0;

    void nextPasses (perc::GroovePlayer& player)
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
            if (countIn) feelFromLastBars (2);
            queuedSet = passFor (heard, set.seed * 1103515245u + 12345u);
            queued = make (queuedSet, heard.bpm());
            player.queue (queued.get());
        }
    }

    // counted in: your accents and busyness from the last `bars` bars, on the grid you were counted in to
    void feelFromLastBars (double bars, double toSample = -1.0)
    {
        Grid g;
        if (! drive.grid.read (g) || ! g.valid()) return;
        const double to = toSample >= 0.0 ? toSample : (double) ear.total.load();
        const double from = std::max (g.downbeat, to - bars * g.quarter * g.barQuarters);
        const auto f = feelOnGrid (read (ear), ear.hopSize(), g.quarter, g.downbeat, g.barQuarters, from, to,
                                   heard.triplet ? 1.0 / 3.0 : 0.25);
        if (f.notes < 2) return;   // nothing played: keep what it had
        heard.accents = f.accents;
        heard.busy = f.busy;
    }

    void tickCounted (perc::GroovePlayer& player, const Heard& h)
    {
        double pos = 0.0;
        const int bar = barsIn (pos);
        if (bar < 0) return;   // the audio thread hasn't started the count yet
        Grid g;
        drive.grid.read (g);
        const double barSamples = g.quarter * g.barQuarters;
        const double sr = ear.sampleRate();
        if (shown == Shown::counting || shown == Shown::alone)
        {
            shown = bar < 1 ? Shown::counting : Shown::alone;
            // just before your bars end: what you played becomes the first pass, queued to start on the next 1
            const double end = g.downbeat + (1 + aloneBars) * barSamples;
            if (queued == nullptr && (double) ear.total.load() >= end - 0.2 * sr)
            {
                feelFromLastBars (std::max (1, aloneBars));
                queuedSet = passFor (heard, set.seed * 2654435761u + 1013904223u);
                queued = make (queuedSet, heard.bpm());
                player.queue (queued.get());
            }
            if (queued != nullptr && player.nowPlaying() == queued.get())
            {
                current = queued;
                set = queuedSet;
                queued.reset();
                shown = Shown::playing;
            }
            return;
        }
        const double barHops = barSamples / ear.hopSize();
        if (shown == Shown::playing && stopBars > 0
            && noNotesFor (h, (int) std::max (100.0, stopBars * barHops)) && silentFor (h, 50))
        {
            drive.stopNow.store (true);
            player.queue (nullptr);
            queued.reset();
            shown = Shown::paused;
            pausedAtHop = (double) (h.first + h.size());
            return;
        }
        if (shown == Shown::paused)
        {
            // you start again: that first note is a 1 (same tempo); the drums join on the next one
            const double note = lastNoteHop (h, 60);
            if (note > pausedAtHop)
            {
                Grid ng = g;
                ng.downbeat = ear.hopCentre (note - 0.5);
                drive.grid.write (ng);
                startNew (heard);
                shown = Shown::comingIn;
            }
            return;
        }
        nextPasses (player);
    }

    // the count-in bar (sticks on the beats), then your bars alone (a soft hi-hat on the beats, or nothing)
    std::shared_ptr<perc::GrooveSeq> makeIntro (const Reading& r)
    {
        beatgen::Settings s;
        s.style = style;
        s.part = beatgen::kCountIn;
        s.bars = 1;
        s.live = false;
        s.crashStart = false;
        s.fillEvery = 0;
        const double spb = 60.0 / std::max (30.0, r.bpm());
        const double barQ = beatgen::barQuarters (beatgen::styleOf (style));
        auto seq = std::make_shared<perc::GrooveSeq>();
        const auto sticks = beatgen::generate (s);
        for (const auto& hit : sticks) seq->events.push_back ({ hit.beat * spb, hit.note, hit.vel, nullptr });
        for (int b = 1; b <= aloneBars && click; ++b)
            for (const auto& hit : sticks)
                seq->events.push_back ({ (b * barQ + hit.beat) * spb, beatgen::kHat, hit.vel * 0.45f, nullptr });
        seq->bpm = std::max (30.0, r.bpm());
        for (int b = 0; b <= 1 + aloneBars; ++b) seq->barStarts.push_back (b * barQ * spb);
        seq->bars = 1 + aloneBars;
        seq->length = seq->barStarts.back();
        alive.push_back (seq);
        while (alive.size() > 8) alive.pop_front();
        return seq;
    }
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
