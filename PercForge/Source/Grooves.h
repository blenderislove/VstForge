#pragma once
// Grooves: MIDI files from a folder of yours, listed, previewed on the kit, and dragged into the DAW.
// GrooveSeq / GroovePlayer are plain C++ (the player runs on the audio thread: no allocation, no locks);
// loadGroove() (GroovesView.h) reads a .mid file with JUCE on the message thread.

#include <atomic>
#include <vector>
#include <algorithm>
#include <cmath>

namespace perc
{
struct GrooveSeq
{
    struct Event { double time; int note; float velocity; const char* say = nullptr; };   // say: konnakol syllable (static text)
    std::vector<Event> events;   // note-ons, sorted by time (seconds)
    double length = 0.0;         // seconds, whole bars
    double bpm = 120.0;
    int bars = 0;
    std::vector<double> barStarts;   // seconds, one per bar + the end (bars may differ in length); empty = equal bars
};

class GroovePlayer
{
public:
    struct Hit { int offset; int note; float velocity; const char* say = nullptr; };

    // message thread
    void play (const GrooveSeq* seq, double from = 0.0) { next.store (nullptr); startAt.store (from); pending.store (seq); startRequest.store (true); }
    void seek (double seconds)        { seekTo.store (std::max (0.0, seconds)); }   // jump there in what plays now
    void stop()                      { next.store (nullptr); stopRequest.store (true); }
    // what plays from the next loop on (the same length or not): the switch happens exactly at the loop point
    void queue (const GrooveSeq* seq) { next.store (seq); }
    const GrooveSeq* queued() const   { return next.load(); }
    void setLoop (bool on)           { loop.store (on); }
    const GrooveSeq* nowPlaying() const { return acked.load(); }   // what the audio thread uses (nullptr = stopped)
    double position() const          { return shownPos.load(); }
    const GrooveSeq* requested() const { return startRequest.load() ? pending.load() : nullptr; }
    // speed (1 = as written): the jam keeps the groove on the tempo it hears. play() from a negative time = start later.
    void setRate (double r)          { rate.store (std::isfinite (r) ? std::clamp (r, 0.25, 4.0) : 1.0); }
    // audio thread: where it is (seconds of the groove) and what it plays
    double timeNow() const           { return t; }
    double speed() const             { return rate.load(); }
    const GrooveSeq* audioSeq() const { return cur; }

    // audio thread: the groove's notes that fall in the next n samples
    int collect (double sr, int n, Hit* out, int maxHits)
    {
        if (stopRequest.exchange (false)) { cur = nullptr; acked.store (nullptr); }
        if (startRequest.exchange (false)) { cur = pending.load(); jump (startAt.load()); acked.store (cur); }
        if (const double s = seekTo.exchange (-1.0); s >= 0.0) jump (s);
        if (cur == nullptr || cur->length <= 0.0 || sr <= 0.0)
            return 0;
        int count = 0;
        double start = t;
        const double r = rate.load();
        const double dur = n / sr * r;
        int offset = 0;
        for (int passes = 0; passes < 64; ++passes)   // (a groove shorter than a block loops several times in it)
        {
            const double end = std::min (start + (dur - offset / sr * r), cur->length);
            while (idx < cur->events.size() && cur->events[idx].time < end)
            {
                const auto& e = cur->events[idx++];
                if (e.time >= start && count < maxHits)
                    out[count++] = { std::clamp (offset + (int) ((e.time - start) / r * sr), 0, n - 1), e.note, e.velocity, e.say };
            }
            const int used = offset + (int) std::lround ((end - start) / r * sr);
            if (end < cur->length || used >= n)
            {
                t = end;
                break;
            }
            // reached the end of the groove inside this block
            if (! loop.load()) { cur = nullptr; acked.store (nullptr); break; }
            if (auto* nx = next.exchange (nullptr)) { cur = nx; acked.store (cur); }
            offset = used;
            start = 0.0;
            idx = 0;
            t = 0.0;
        }
        shownPos.store (cur != nullptr ? t : 0.0);
        return count;
    }

private:
    void jump (double seconds)
    {
        t = 0.0;
        idx = 0;
        if (cur == nullptr || seconds >= cur->length) return;
        t = seconds;
        while (idx < cur->events.size() && cur->events[idx].time < t) ++idx;
    }

    std::atomic<double> startAt { 0.0 }, seekTo { -1.0 };
    std::atomic<const GrooveSeq*> pending { nullptr }, acked { nullptr }, next { nullptr };
    std::atomic<bool> startRequest { false }, stopRequest { false }, loop { true };
    std::atomic<double> shownPos { 0.0 }, rate { 1.0 };
    const GrooveSeq* cur = nullptr;
    double t = 0.0;
    size_t idx = 0;
};
} // namespace perc

