// Jam: does the drummer hear what you play (tempo, straight/triplet, the bar, the 1), come in on time, stay on
// your grid when you drift, and stop when you stop? Strummed Karplus-Strong chords stand in for a guitar.
#include <cstdio>
#include <cstdlib>
#include "JamSession.h"
#include <cstdio>
#include <cstring>
#include <memory>
#include <tuple>
#include <random>
#include <string>

static int failures = 0;
static void check (bool ok, const std::string& what)
{
    std::printf ("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (! ok) ++failures;
}

constexpr double kSr = 48000.0;

// a riff: per tatum of the bar, how hard (0 = rest) and whether the low string is in it
struct Riff
{
    const char* name;
    std::vector<float> hits;   // one per tatum
    std::vector<int> low;      // tatums with the low string
    bool triplet;
    int num, den;
    const char* groups;
    int quarterTatums;
};

// strummed chords: a few Karplus-Strong strings, the low one only where asked
struct Guitar
{
    struct Str { std::vector<float> buf; size_t i = 0; float last = 0.0f; float amp = 0.0f; float start = 0.0f; };
    std::vector<Str> strings;
    double muteAt = -1.0;   // the hand mutes the strings here (the guitarist stops)
    std::mt19937 rng { 7 };
    void pluck (double atSample, float vel, bool withLow, double now)
    {
        static const double freqs[] { 82.4, 123.5, 164.8, 207.7, 246.9 };
        std::uniform_real_distribution<float> u (-1.0f, 1.0f);
        for (int k = withLow ? 0 : 1; k < 5; ++k)
        {
            Str s;
            s.buf.resize ((size_t) (kSr / freqs[k]));
            for (auto& v : s.buf) v = u (rng) * vel * 0.25f;
            s.start = (float) (atSample + k * 0.004 * kSr - now);   // a strum spreads over ~16 ms
            s.amp = 1.0f;
            strings.push_back (std::move (s));
        }
        if (strings.size() > 40) strings.erase (strings.begin(), strings.begin() + (long) (strings.size() - 40));
    }
    // a whole downstroke mutes the strings before it (no endless wash)
    void render (float* out, int n, double now)
    {
        std::fill (out, out + n, 0.0f);
        const bool muted = muteAt >= 0.0 && now >= muteAt;
        for (auto& s : strings)
            for (int j = 0; j < n; ++j)
            {
                if (s.start > 0.0f) { s.start -= 1.0f; continue; }
                const float v = s.buf[s.i];
                const size_t nx = (s.i + 1) % s.buf.size();
                s.buf[s.i] = (muted ? 0.9f : 0.996f) * 0.5f * (v + s.buf[nx]);
                s.i = nx;
                out[j] += v;
            }
    }
};

// plays `bars` of the riff from sample `from`; quarterSec may change over the bars (drift); returns the downbeats
struct Played { std::vector<double> downbeats; double end = 0.0; };
static Played schedule (const Riff& rf, double from, int bars, double quarterSec0, double quarterSec1, std::vector<std::tuple<double, float, bool>>& notes,
                        double jitterMs, std::mt19937& rng)
{
    Played p;
    std::normal_distribution<double> jit (0.0, jitterMs * 0.001 * kSr);
    double t = from;
    const int K = (int) rf.hits.size();
    for (int b = 0; b < bars; ++b)
    {
        const double qs = quarterSec0 + (quarterSec1 - quarterSec0) * b / std::max (1, bars - 1);
        const double tat = qs * kSr / rf.quarterTatums;
        p.downbeats.push_back (t);
        for (int k = 0; k < K; ++k)
            if (rf.hits[(size_t) k] > 0.0f)
                notes.push_back ({ t + k * tat + jit (rng), rf.hits[(size_t) k],
                                   std::find (rf.low.begin(), rf.low.end(), k) != rf.low.end() });
        t += K * tat;
    }
    p.end = t;
    return p;
}

static std::vector<Riff> riffs()
{
    return {
        { "4/4 eighths", { 1, .45f, .6f, .45f, .9f, .45f, .6f, .45f }, { 0, 4 }, false, 4, 4, nullptr, 2 },
        { "4/4 syncopated chug", { 1, .5f, 0, .8f, 0, .5f, .7f, 0 }, { 0, 3 }, false, 4, 4, nullptr, 2 },
        { "4/4 shuffle", { 1, 0, .5f, .8f, 0, .5f, .9f, 0, .5f, .8f, 0, .5f }, { 0, 6 }, true, 4, 4, nullptr, 3 },
        { "3/4", { 1, .4f, .7f, .4f, .7f, .4f }, { 0 }, false, 3, 4, nullptr, 2 },
        { "6/8", { 1, .45f, .45f, .85f, .45f, .45f }, { 0, 3 }, false, 6, 8, nullptr, 2 },
        { "5/4 (3+2)", { 1, .4f, .6f, .4f, .6f, .4f, .9f, .4f, .6f, .4f }, { 0, 6 }, false, 5, 4, nullptr, 2 },
        { "7/8 (2+2+3)", { 1, .4f, .8f, .4f, .8f, .4f, .4f }, { 0 }, false, 7, 8, "223", 2 },
        { "7/8 (3+2+2)", { 1, .4f, .4f, .8f, .4f, .8f, .4f }, { 0 }, false, 7, 8, "322", 2 },
        { "9/8 (2+2+2+3)", { 1, .4f, .75f, .4f, .75f, .4f, .75f, .4f, .4f }, { 0 }, false, 9, 8, "2223", 2 },
    };
}

// runs the ear over the notes, block by block; calls each(now) every ~33 ms
template <typename F>
static void run (jam::Ear& ear, const std::vector<std::tuple<double, float, bool>>& notes, double until, F each)
{
    Guitar g;
    std::vector<float> buf (256);
    size_t next = 0;
    auto sorted = notes;
    std::sort (sorted.begin(), sorted.end());
    double now = 0.0, nextStep = 0.0;
    while (now < until)
    {
        while (next < sorted.size() && std::get<0> (sorted[next]) < now + 256)
        {
            g.pluck (std::get<0> (sorted[next]), std::get<1> (sorted[next]), std::get<2> (sorted[next]), now);
            ++next;
        }
        g.render (buf.data(), 256, now);
        ear.process (buf.data(), nullptr, 256);
        now += 256;
        if (now >= nextStep) { each (now); nextStep += 0.05 * kSr; }
    }
}

static void testHearing()
{
    std::printf ("hearing what you play:\n");
    for (const auto& rf : riffs())
        for (double bpm : { 90.0, 128.0 })
        {
            if (rf.num == 6 && rf.den == 8 && bpm > 100) continue;   // 6/8 at a walking pace
            jam::Ear ear;
            ear.prepare (kSr);
            std::vector<std::tuple<double, float, bool>> notes;
            std::mt19937 rng (3);
            const double qs = 60.0 / (rf.num == 6 && rf.den == 8 ? bpm * 1.0 : bpm);
            const auto played = schedule (rf, 0.3 * kSr, 6, qs, qs, notes, 5.0, rng);
            jam::Reading r;
            run (ear, notes, std::min (played.downbeats[4], played.downbeats[0] + 10.0 * kSr), [&] (double) {});   // when the drummer decides: when the drummer decides
            r = jam::analyse (jam::read (ear));
            const double bpmHeard = r.bpm();
            // where the reading's 1 falls against the played downbeats
            const double dbSample = ear.hopCentre (r.downbeatHop - 0.5);
            double off = 1e9;
            for (double d : played.downbeats) off = std::min (off, std::abs (dbSample - d));
            char what[256];
            std::snprintf (what, sizeof what, "%-22s %3.0f bpm: heard %d/%d%s%s %.1f bpm, 1 off by %.0f ms, sure %.1f, busy %.1f",
                           rf.name, bpm, r.num, r.den, r.triplet ? " triplet" : "", r.groups ? (std::string (" ") + r.groups).c_str() : "",
                           bpmHeard, off / kSr * 1000.0, r.confidence, r.busy);
            const bool ok = r.heard && r.num == rf.num && r.den == rf.den && r.triplet == rf.triplet
                            && std::abs (bpmHeard / bpm - 1.0) < 0.02 && off < 0.03 * kSr
                            && (rf.groups == nullptr || (r.groups != nullptr && std::string (r.groups) == rf.groups));
            check (ok, what);
        }
}

// a seq like the beat generator's: a kick on each 1, a snare on the other quarters
static std::shared_ptr<perc::GrooveSeq> seqFor (const jam::Reading& r, int bars)
{
    auto s = std::make_shared<perc::GrooveSeq>();
    s->bpm = r.bpm();
    const double q = 60.0 / s->bpm, barQ = r.barQuarters();
    for (int b = 0; b < bars; ++b)
        for (double k = 0; k < barQ - 1e-9; k += 1.0)
            s->events.push_back ({ (b * barQ + k) * q, k == 0 ? 36 : 38, 0.8f });
    s->length = bars * barQ * q;
    s->bars = bars;
    return s;
}

// the whole loop: ear -> conductor -> drive -> player; drum 1s against your 1s
static void testPlayAlong (const Riff& rf, double bpm0, double bpm1, int bars, const char* label, double meanMs = 12.0)
{
    jam::Ear ear;
    ear.prepare (kSr);
    jam::Conductor cond;
    cond.listen (true);
    cond.stopBars = 1;   // stop after a bar without a note
    jam::Drive drive;
    perc::GroovePlayer player;
    std::vector<std::shared_ptr<perc::GrooveSeq>> keep;
    std::vector<std::tuple<double, float, bool>> notes;
    std::mt19937 rng (11);
    const auto played = schedule (rf, 0.5 * kSr, bars, 60.0 / bpm0, 60.0 / bpm1, notes, 4.0, rng);
    // then 2.5 bars of silence, then 6 bars again
    const double back = played.end + 2.5 * 4.0 * 60.0 / bpm1 * rf.hits.size() / (4.0 * rf.quarterTatums) * kSr;
    const auto again = schedule (rf, back, 6, 60.0 / bpm1, 60.0 / bpm1, notes, 4.0, rng);
    std::vector<double> drumOnes, drumAll;
    double startedAt = -1.0, restartedAt = -1.0;
    Guitar g;
    std::vector<float> buf (256);
    auto sorted = notes;
    std::sort (sorted.begin(), sorted.end());
    size_t next = 0;
    double now = 0.0, nextStep = 0.0;
    g.muteAt = played.end;
    while (now < again.end)
    {
        if (now >= back) g.muteAt = -1.0;
        while (next < sorted.size() && std::get<0> (sorted[next]) < now + 256)
        {
            g.pluck (std::get<0> (sorted[next]), std::get<1> (sorted[next]), std::get<2> (sorted[next]), now);
            ++next;
        }
        g.render (buf.data(), 256, now);
        ear.process (buf.data(), nullptr, 256);
        if (now >= nextStep)
        {
            nextStep += 0.05 * kSr;
            const auto st = cond.step (jam::read (ear));
            if (st.grid) drive.grid.write (jam::gridOf (st.heard, ear));
            if (st.stop) drive.stopNow.store (true);
            if (st.start)
            {
                if (getenv ("JAMDBG")) std::printf ("    start at %.2f s: %d/%d%s %.1f bpm, 1 at %.3f s (you: %.3f + n * %.3f)\n", now / kSr, st.heard.num, st.heard.den,
                                                    st.heard.triplet ? " trip" : "", st.heard.bpm(), ear.hopCentre (st.heard.downbeatHop - 0.5) / kSr,
                                                    played.downbeats[0] / kSr, (played.downbeats[1] - played.downbeats[0]) / kSr);
                keep.push_back (seqFor (st.heard, 4));
                drive.startSeq.store (keep.back().get());
            }
        }
        drive.process (player, (double) ear.total.load(), 256, kSr);
        std::array<perc::GroovePlayer::Hit, 64> hits;
        const int c = player.collect (kSr, 256, hits.data(), (int) hits.size());
        for (int i = 0; i < c; ++i)
        {
            const double at = now + hits[(size_t) i].offset;
            drumAll.push_back (at);
            if (hits[(size_t) i].note == 36) drumOnes.push_back (at);
            if (at < back && startedAt < 0.0) startedAt = at;
            if (at >= back && restartedAt < 0.0) restartedAt = at;
        }
        now += 256;
    }
    // drum 1s against the nearest played 1 (after the first two bars of playing along)
    std::vector<double> ones = played.downbeats;
    ones.insert (ones.end(), again.downbeats.begin(), again.downbeats.end());
    double sum = 0.0, worst = 0.0;
    int n = 0, offBeat = 0;
    for (size_t i = 0; i < drumOnes.size(); ++i)
    {
        // while you play (the drums may add a 1 after you stop, before they hear the silence)
        const bool during = (drumOnes[i] < played.end - 0.05 * kSr) || (drumOnes[i] >= back && drumOnes[i] < again.end - 0.05 * kSr);
        if (i < 2 || ! during) continue;
        double best = 1e18;
        for (double d : ones) best = std::min (best, std::abs (drumOnes[i] - d));
        if (best > 0.25 * kSr) { ++offBeat; continue; }   // after a pause the first 1 may come a bar later than yours
        sum += best; worst = std::max (worst, best); ++n;
    }
    const double barSec = rf.hits.size() / (double) rf.quarterTatums * 60.0 / bpm0;
    double lastBeforePause = 0.0;
    for (double d : drumAll) if (d < back) lastBeforePause = std::max (lastBeforePause, d);
    char what[300];
    std::snprintf (what, sizeof what, "%-22s %s: in after %.1f bars, 1s off by %.1f ms (worst %.1f), stops %.2f s after you, back after %.1f bars",
                   rf.name, label, (startedAt - played.downbeats[0]) / kSr / barSec, n ? sum / n / kSr * 1000.0 : -1.0, worst / kSr * 1000.0,
                   (lastBeforePause - played.end) / kSr, (restartedAt - back) / kSr / barSec);
    if (offBeat) std::printf ("    (%d drum 1s away from yours)\n", offBeat);
    const bool ok = startedAt > 0.0 && (startedAt - played.downbeats[0]) / kSr < 3.2 * barSec && n > 4 && sum / n < meanMs * 0.001 * kSr
                    && worst < 0.035 * kSr && offBeat == 0 && lastBeforePause - played.end < 1.7 * barSec * kSr
                    && restartedAt > 0.0 && (restartedAt - back) / kSr < 3.2 * barSec;
    check (ok, what);
}

// the whole session with the beat generator: a real style for the meter, the kick on the 1s, passes queued
static void testSession (const Riff& rf, double bpm, const char* expectStyleWord)
{
    jam::Session ses;
    perc::GroovePlayer player;
    ses.ear.prepare (kSr);
    ses.earlyMs = 0.0;
    ses.countIn = false;   // by ear
    ses.setListening (true, player);
    std::vector<std::tuple<double, float, bool>> notes;
    std::mt19937 rng (5);
    const auto played = schedule (rf, 0.5 * kSr, 14, 60.0 / bpm, 60.0 / bpm, notes, 4.0, rng);
    Guitar g;
    std::vector<float> buf (256);
    auto sorted = notes;
    std::sort (sorted.begin(), sorted.end());
    size_t next = 0;
    double now = 0.0, nextStep = 0.0;
    int kicksOnOne = 0, ones = 0, passes = 0;
    const perc::GrooveSeq* last = nullptr;
    while (now < played.end)
    {
        while (next < sorted.size() && std::get<0> (sorted[next]) < now + 256)
        {
            g.pluck (std::get<0> (sorted[next]), std::get<1> (sorted[next]), std::get<2> (sorted[next]), now);
            ++next;
        }
        g.render (buf.data(), 256, now);
        ses.ear.process (buf.data(), nullptr, 256);
        if (now >= nextStep) { nextStep += 0.05 * kSr; ses.tick (player, kSr); }
        ses.drive.process (player, (double) ses.ear.total.load() - 256, 256, kSr);
        std::array<perc::GroovePlayer::Hit, 64> hits;
        const int c = player.collect (kSr, 256, hits.data(), (int) hits.size());
        if (player.nowPlaying() != last) { last = player.nowPlaying(); if (last) ++passes; }
        for (int i = 0; i < c; ++i)
            if (hits[(size_t) i].note == beatgen::kKick)
                for (double d : played.downbeats)
                    if (std::abs (now + hits[(size_t) i].offset - d) < 0.03 * kSr) ++kicksOnOne;
        now += 256;
    }
    for (double d : played.downbeats) if (d > played.downbeats[4]) ++ones;
    char what[300];
    std::snprintf (what, sizeof what, "%-22s %3.0f bpm: plays \"%s\", kick on %d of your last %d 1s, %d passes",
                   rf.name, bpm, ses.styleName().c_str(), kicksOnOne, ones, passes);
    check (ses.styleName().find (expectStyleWord) != std::string::npos && kicksOnOne >= ones - 1 && passes >= 2, what);
    // "Keep this" remembers the style for this meter
    const auto k = ses.keepThis();
    check (k.set.style == ses.style && ses.liked.count (jam::meterKey (ses.heard)) == 1 && std::abs (k.bpm - bpm) < 2.0,
           "keep this: the groove and its style for " + jam::meterKey (ses.heard));
    // Listen off: the drums stop (the processor stops running the drive then, so the session must stop them itself)
    ses.setListening (false, player);
    std::array<perc::GroovePlayer::Hit, 64> after;
    int late = 0;
    for (int b = 0; b < 40; ++b)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        if (ses.listening.load()) ses.drive.process (player, (double) ses.ear.total.load(), 256, kSr);   // as the processor does
        late += player.collect (kSr, 256, after.data(), (int) after.size()) > 0 ? 1 : 0;
    }
    check (player.nowPlaying() == nullptr && late <= 1, "listen off: the drums stop");
}

// Counted in: your tempo and bar are set; a count-in bar, two bars you play alone, then the drums join with your
// accents on the kick. A one-beat rest inside the riff doesn't stop them; stopping does (after 2 bars); starting
// again off the old grid, they join on your next 1.
static void testCountIn()
{
    std::printf ("counted in:\n");
    const auto rf = riffs()[1];   // the syncopated chug: accents on the 1 and the "and" of 2
    jam::Session ses;
    perc::GroovePlayer player;
    ses.ear.prepare (kSr);
    ses.earlyMs = 0.0;
    ses.countIn = true;
    ses.countBpm = 120.0;
    ses.meter = 0;
    ses.aloneBars = 2;
    ses.stopBars = 2;
    ses.setListening (true, player);
    const double bar = 2.0 * kSr;   // 4/4 at 120
    std::vector<std::tuple<double, float, bool>> notes;
    std::mt19937 rng (9);
    // you come in after the count-in bar: 8 bars, a beat's rest in bar 6 (the "and" of 2 .. 4 gone), then stop
    auto a = schedule (rf, 1.0 * bar, 8, 0.5, 0.5, notes, 4.0, rng);
    notes.erase (std::remove_if (notes.begin(), notes.end(), [&] (const auto& n)
                 { const double t = std::get<0> (n); return t > a.downbeats[5] + 0.3 * bar && t < a.downbeats[5] + 0.999 * bar; }), notes.end());
    // then 4 bars of nothing, and you start again half a beat off the old grid
    const double again = a.end + 4.0 * bar + 0.25 * kSr;
    auto b = schedule (rf, again, 6, 0.5, 0.5, notes, 4.0, rng);
    std::sort (notes.begin(), notes.end());

    Guitar g;
    g.muteAt = -1.0;
    std::vector<float> buf (256);
    size_t next = 0;
    double now = 0.0, nextStep = 0.0, firstKick = -1.0, stoppedAt = -1.0, backKick = -1.0;
    bool pausedInRest = false;
    std::vector<double> kicks;
    while (now < b.end)
    {
        while (next < notes.size() && std::get<0> (notes[next]) < now + 256)
        {
            g.pluck (std::get<0> (notes[next]), std::get<1> (notes[next]), std::get<2> (notes[next]), now);
            ++next;
        }
        g.muteAt = (now > a.end && now < again) ? a.end : -1.0;
        g.render (buf.data(), 256, now);
        ses.ear.process (buf.data(), nullptr, 256);
        if (now >= nextStep) { nextStep += 0.05 * kSr; ses.tick (player, kSr); }
        ses.drive.process (player, (double) ses.ear.total.load() - 256, 256, kSr);
        std::array<perc::GroovePlayer::Hit, 64> hits;
        const int c = player.collect (kSr, 256, hits.data(), (int) hits.size());
        for (int i = 0; i < c; ++i)
            if (hits[(size_t) i].note == beatgen::kKick)
            {
                const double t = now + hits[(size_t) i].offset;
                kicks.push_back (t);
                if (firstKick < 0.0) firstKick = t;
                if (stoppedAt >= 0.0 && backKick < 0.0 && t > again) backKick = t;
            }
        if (now > a.downbeats[5] && now < a.downbeats[6] + 0.5 * bar && ses.shown == jam::Session::Shown::paused) pausedInRest = true;
        if (stoppedAt < 0.0 && now > a.end && ses.shown == jam::Session::Shown::paused) stoppedAt = now;
        now += 256;
    }
    char what[200];
    std::snprintf (what, sizeof what, "the drums join after the count-in and your 2 bars (first kick %.0f ms off the bar)", (firstKick - 3.0 * bar) / kSr * 1000.0);
    check (firstKick >= 0.0 && std::abs (firstKick - 3.0 * bar) < 0.01 * kSr, what);
    int onOne = 0, ones = 0, onAnd2 = 0;
    for (int k = 2; k < 8; ++k)
    {
        ++ones;
        const double d = a.downbeats[(size_t) k];
        for (double t : kicks)
        {
            if (std::abs (t - d) < 0.02 * kSr) ++onOne;
            if (std::abs (t - (d + 1.5 * 0.5 * kSr)) < 0.02 * kSr) { ++onAnd2; break; }
        }
    }
    std::snprintf (what, sizeof what, "kick on your 1s (%d of %d) and on your accent on the and of 2 (%d)", onOne, ones, onAnd2);
    check (onOne >= ones - 1 && onAnd2 >= ones - 2, what);
    check (! pausedInRest, "a beat's rest inside the riff doesn't stop the drums");
    std::snprintf (what, sizeof what, "you stop: the drums stop after 2 bars (%.1f bars)", (stoppedAt - a.end) / bar);
    check (stoppedAt > a.end + 1.8 * bar && stoppedAt < a.end + 3.0 * bar, what);
    std::snprintf (what, sizeof what, "you start again off the old grid: they join on your next 1 (%.0f ms off)",
                   backKick < 0.0 ? 9999.0 : (backKick - b.downbeats[1]) / kSr * 1000.0);
    check (backKick >= 0.0 && std::abs (backKick - b.downbeats[1]) < 0.03 * kSr, what);
}

int main()
{
    testHearing();
    std::printf ("playing along:\n");
    const auto rs = riffs();
    testPlayAlong (rs[0], 120.0, 120.0, 12, "steady 120");
    testPlayAlong (rs[0], 110.0, 118.0, 16, "drifting 110->118", 16.0);   // a fast drift: 8 bpm in 35 s
    testPlayAlong (rs[2], 96.0, 96.0, 12, "steady 96");
    testPlayAlong (rs[6], 130.0, 130.0, 12, "steady 130");
    testPlayAlong (rs[3], 140.0, 140.0, 14, "steady 140");
    std::printf ("the session:\n");
    testSession (rs[0], 120.0, "");
    testSession (rs[6], 130.0, "7/8");
    testSession (rs[2], 100.0, "huffle");
    testCountIn();
    std::printf (failures ? "jam: %d FAILED\n" : "jam: ALL OK\n", failures);
    return failures ? 1 : 0;
}
