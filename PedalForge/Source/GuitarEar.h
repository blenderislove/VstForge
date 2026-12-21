#pragma once
// What the on-screen guitarist hears: the guitar input (the tuner's ~8 kHz copy, TunerFeed) turned into strokes of
// the pick, single notes (solos, from the PitchTracker) and chords (Chords.h, read just after each strum).
// UI thread only. Plain C++ (no JUCE), tested by tests/guitartest.cpp.
#include "PedalEngine.h"
#include "Chords.h"
#include <string>
#include <vector>

namespace guitar
{
struct Heard
{
    enum Type { Stroke, Note, Chord, NotChord } type = Stroke;
    double t = 0.0;     // when (the caller's clock, seconds)
    float vel = 0.0f;   // Stroke: how hard, 0..1
    int midi = -1;      // Note: the note; Chord: the lowest note heard
    int root = -1, pcs = 0;
    std::string name;
};

class Ear
{
public:
    void prepare (double feedRate)
    {
        rate = feedRate;
        hpf.set (400.0f, 0.7f, rate);
        fastK = pedal::timeCoef (2.0f, rate);
        slowK = pedal::timeCoef (60.0f, rate);
        levK = pedal::timeCoef (25.0f, rate);
        gap = (int) (0.07 * rate);   // a strum's six strings come within ~50 ms: one stroke
        peakWait = (int) (0.015 * rate);
        tracker.prepare (rate);
        ring.assign (kRing, 0.0f);
        count = 0;
        lastOnset = -1000000;
        fast = slow = lev = 0.0f;
        holdOff = 0;
        pendingA = pendingB = -1;
        strokeDue = -1;
    }

    // new samples, the last one heard at tEnd; what was heard goes to out (in time order)
    void push (const float* x, int n, double tEnd, std::vector<Heard>& out)
    {
        for (int i = 0; i < n; ++i)
        {
            const double t = tEnd - (double) (n - 1 - i) / rate;
            const float v = x[i];
            ring[(size_t) (count & (kRing - 1))] = v;
            ++count;
            lev += (v * v - lev) * levK;
            float lp, bp, hp;
            hpf.process (v, lp, bp, hp);
            fast += (hp * hp - fast) * fastK;
            slow += (hp * hp - slow) * slowK;
            // a new pick stroke: the pick's click jumps well above its recent level
            // a stroke needs the click to fall back before the next one counts (a strum from silence stays high a while)
            if (! armed && fast < slow) armed = true;
            if (holdOff > 0) --holdOff;
            else if (armed && fast > 2.2f * slow && fast > 2e-6f)
            {
                armed = false;
                holdOff = gap;
                lastOnset = count;
                tracker.restart();
                pendingA = count + (int) (0.2 * rate);    // read the chord once it rings
                pendingB = count + (int) (0.55 * rate);   // and again, surer, if nothing new comes
                strokeAt = t;
                strokeDue = count + peakWait;             // how hard: the attack's peak, 15 ms on
                strokePeak = fast;
            }
            if (strokeDue >= 0)
            {
                strokePeak = std::max (strokePeak, fast);
                if (count >= strokeDue)
                {
                    strokeDue = -1;
                    Heard h;
                    h.type = Heard::Stroke;
                    h.t = strokeAt;
                    h.vel = velocity (strokePeak);
                    out.push_back (h);
                }
            }
            if (tracker.push (v) && tracker.changed)
            {
                tracker.changed = false;
                if (tracker.voiced && tracker.confidence > 0.85f && tracker.note > options.lowNote)   // nothing below the lowest string
                {
                    lastNote = tracker.note;
                    Heard h;
                    h.type = Heard::Note;
                    h.t = t;
                    h.midi = tracker.note;
                    out.push_back (h);
                }
            }
            if (count == pendingA || count == pendingB)
            {
                const int len = (int) std::min<long long> (count - lastOnset - (int) (0.01 * rate), kRing - 1);
                if (count == pendingA) pendingA = -1; else pendingB = -1;
                if (len > (int) (0.12 * rate)) readChord (len, t, out);
            }
        }
    }

    float level() const { return lev; }   // mean square of the input lately

    static float velocity (float ms) { return std::clamp ((10.0f * std::log10 (std::max (1e-9f, ms)) + 50.0f) / 34.0f, 0.1f, 1.0f); }

    // the guitar's range from the tuner's tuning (nothing below the lowest open string) and the power chord option;
    // the default: nothing below a drop-D low string
    void setOptions (const chords::Detector::Options& o) { options = o; }

private:
    static constexpr int kRing = 1 << 13;   // ~1 s at 8 kHz

    void readChord (int len, double t, std::vector<Heard>& out)
    {
        work.resize ((size_t) len);
        for (int i = 0; i < len; ++i) work[(size_t) i] = ring[(size_t) ((count - len + i) & (kRing - 1))];
        const auto r = detector.analyse (work.data(), len, rate, 440.0, options);
        if (! r.heard) return;
        Heard h;
        h.t = t;
        soloMode = ! (r.chord && r.notes.size() >= 3);
        if (! soloMode)
        {
            h.type = Heard::Chord;
            h.root = r.root;
            h.pcs = r.pitchClasses;
            h.name = r.name;
            h.midi = r.notes.empty() ? -1 : r.notes.front().midi;
        }
        else
        {
            h.type = Heard::NotChord;   // one note (a solo), or notes that make no chord
            h.midi = r.notes.empty() ? -1 : r.notes.front().midi;
        }
        out.push_back (h);
    }

    double rate = 8000.0;
    pedal::Svf hpf;
    pedal::PitchTracker tracker;
    chords::Detector detector;
    chords::Detector::Options options = [] { chords::Detector::Options o; o.lowNote = 37; return o; }();
    std::vector<float> ring, work;
    long long count = 0, lastOnset = -1000000, pendingA = -1, pendingB = -1;
    float fast = 0, slow = 0, lev = 0, fastK = 0.1f, slowK = 0.01f, levK = 0.01f;
    int gap = 560, holdOff = 0, peakWait = 120;
    long long strokeDue = -1;
    bool soloMode = false, armed = true;   // the last thing read after a stroke was one note, not a chord
    int lastNote = -1;
    double strokeAt = 0.0;
    float strokePeak = 0.0f;
};
} // namespace guitar
