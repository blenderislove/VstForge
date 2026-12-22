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
    // Bend: the note pushed up (bend = semitones above the fretted note, 0 = let go; vibrato is a wobbling bend);
    // Legato: a new note with no pick attack (hammer-on, pull-off, a step of a slide); Muted: the last stroke died
    // within ~0.1 s (palm mute)
    enum Type { Stroke, Note, Chord, NotChord, Bend, Legato, Muted } type = Stroke;
    double t = 0.0;     // when (the caller's clock, seconds)
    float vel = 0.0f;   // Stroke: how hard, 0..1
    int midi = -1;      // Note: the note; Chord: the lowest note heard
    int root = -1, pcs = 0;
    float bend = 0.0f;  // Bend: semitones above the fretted note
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
        refNote = -1; offFrames = pendingSteps = 0; pendingNear = -1; leftAt = -1; bendSent = 0.0f;
        muteAt = muteEnd = muteFrom = -1;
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
                // the stroke before: if it was still being judged for a palm mute, judge it by how fast it fell so far
                if (muteFrom >= 0 && count - muteFrom >= (long long) (0.04 * rate)) judgeMute (t, out);
                muteFrom = -1;
                muteAt = count + (long long) (0.03 * rate);   // its level once the attack is past
                muteEnd = count + (long long) (0.13 * rate);
                strokeAt = t;
                strokeDue = count + peakWait;             // how hard: the attack's peak, 15 ms on
                strokePeak = fast;
                refNote = -1;                             // the new note sets the bends' reference
                if (bendSent > 0.0f) { Heard b; b.type = Heard::Bend; b.t = t; b.bend = 0.0f; out.push_back (b); bendSent = 0.0f; }
            }
            if (count == muteAt) { muteFrom = count; muteLev = lev; }
            if (count == muteEnd && muteFrom >= 0) { judgeMute (t, out); muteFrom = -1; }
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
            if (tracker.push (v))
            {
                const bool picked = count - lastOnset < (long long) (0.25 * rate);
                if (tracker.changed)
                {
                    tracker.changed = false;
                    // the picked note (a note changing later, with no attack, is a bend or legato: read below)
                    if (picked && tracker.voiced && tracker.confidence > 0.85f && tracker.note > options.lowNote)
                    {
                        lastNote = tracker.note;
                        refNote = tracker.note;
                        Heard h;
                        h.type = Heard::Note;
                        h.t = t;
                        h.midi = tracker.note;
                        out.push_back (h);
                    }
                }
                followPitch (t, out);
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

    // How a held note moves, from the exact pitch every ~8 ms: a jump onto another semitone with no attack = legato
    // (hammer-on, pull-off, a slide's step); a glide above the note = a bend (vibrato = a small one, wobbling).
    void followPitch (double t, std::vector<Heard>& out)
    {
        if (! tracker.voiced || tracker.confidence < 0.8f)
        {
            if (! tracker.voiced) offFrames = std::min (offFrames + 1, 100);
            if (offFrames > 6 && bendSent > 0.0f) { Heard b; b.type = Heard::Bend; b.t = t; b.bend = 0.0f; out.push_back (b); bendSent = 0.0f; }
            return;
        }
        offFrames = 0;
        const float p = tracker.midiExact;
        if (refNote < 0)
        {
            if (tracker.haveNote && count - lastOnset > (long long) (0.02 * rate)) refNote = tracker.note;
            prevPitch = p;
            return;
        }
        // leaving the note: when did the pitch first move off it?
        const float dev = p - (float) refNote;
        if (std::abs (dev) < 0.25f) leftAt = -1;
        else if (leftAt < 0) leftAt = count;
        const int near = (int) std::lround (p);
        const bool onSemitone = std::abs (p - (float) near) < 0.2f;
        // a fretted note lands on its semitone quickly (a hammer-on, pull-off, a slide's step: within ~45 ms) and
        // stays (two readings); a bend glides there slowly. Far off and settled (past a 3-semitone bend) = legato too.
        const bool quick = leftAt >= 0 && count - leftAt <= (long long) (0.045 * rate);
        const bool far = dev > 3.2f || dev < -0.6f;
        if (onSemitone && near != refNote && std::abs (near - refNote) != 12 && (quick || far) && near > options.lowNote)
            pendingSteps = near == pendingNear ? pendingSteps + 1 : 1;
        else
            pendingSteps = 0;
        pendingNear = near;
        if (pendingSteps >= 2)
        {
            pendingSteps = 0;
            refNote = near;
            lastNote = near;
            leftAt = -1;
            if (bendSent > 0.0f) { Heard b; b.type = Heard::Bend; b.t = t; b.bend = 0.0f; out.push_back (b); bendSent = 0.0f; }
            Heard h;
            h.type = Heard::Legato;
            h.t = t;
            h.midi = near;
            out.push_back (h);
        }
        else if (! quick || ! onSemitone)
        {
            const float bend = std::clamp (dev, 0.0f, 3.0f);
            const float shown = bend < 0.1f ? 0.0f : bend;   // in-tune notes waver a little: not a bend
            if (std::abs (shown - bendSent) > 0.04f)
            {
                Heard b;
                b.type = Heard::Bend;
                b.t = t;
                b.bend = shown;
                out.push_back (b);
                bendSent = shown;
            }
        }
        prevPitch = p;
    }

    // a palm-muted stroke dies fast: over ~80 dB a second (a ringing string loses ~10-30)
    void judgeMute (double t, std::vector<Heard>& out)
    {
        const double secs = (double) (count - muteFrom) / rate;
        if (secs <= 0.0 || muteLev < 1e-7f) return;
        const double dbPerSec = 10.0 * std::log10 (std::max (1e-12, (double) muteLev) / std::max (1e-12, (double) lev)) / secs;
        if (dbPerSec > 80.0)
        {
            Heard h;
            h.type = Heard::Muted;
            h.t = t;
            out.push_back (h);
        }
    }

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
    bool soloMode = false, armed = true;
    int refNote = -1, offFrames = 0, pendingNear = -1, pendingSteps = 0;
    long long leftAt = -1;
    float prevPitch = 0.0f, bendSent = 0.0f, muteLev = 0.0f;
    long long muteAt = -1, muteEnd = -1, muteFrom = -1;   // the last thing read after a stroke was one note, not a chord
    int lastNote = -1;
    double strokeAt = 0.0;
    float strokePeak = 0.0f;
};
} // namespace guitar
