#pragma once
// Chord progressions: common ones in any key, voiced smoothly (each chord moves as little as it can from the one
// before, with its root in the bass), played in a few rhythms. Plain C++, no JUCE: the editor lists them, previews
// them through the synth (ProgressionPlayer, audio thread) and drags them into the DAW as a MIDI file.
// Append progressions at the end only if an index is ever saved (today only the editor's last choice is).
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace synth
{
namespace prog
{
inline const char* kNoteNames[12] { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

// a chord quality: its name suffix and its notes above the root
struct Quality { const char* suffix; std::vector<int> notes; };
inline const Quality& quality (std::string_view q)
{
    static const std::vector<std::pair<std::string, Quality>> table {
        { "",     { "",     { 0, 4, 7 } } },
        { "m",    { "m",    { 0, 3, 7 } } },
        { "7",    { "7",    { 0, 4, 7, 10 } } },
        { "maj7", { "maj7", { 0, 4, 7, 11 } } },
        { "m7",   { "m7",   { 0, 3, 7, 10 } } },
        { "dim",  { "dim",  { 0, 3, 6 } } },
        { "m7b5", { "m7b5", { 0, 3, 6, 10 } } },
        { "sus4", { "sus4", { 0, 5, 7 } } },
        { "sus2", { "sus2", { 0, 2, 7 } } },
        { "add9", { "add9", { 0, 4, 7, 14 } } },
        { "9",    { "9",    { 0, 4, 7, 10, 14 } } },
        { "m9",   { "m9",   { 0, 3, 7, 10, 14 } } },
        { "maj9", { "maj9", { 0, 4, 7, 11, 14 } } },
        { "6",    { "6",    { 0, 4, 7, 9 } } },
        { "5",    { "5",    { 0, 7 } } },
    };
    for (const auto& [k, v] : table)
        if (k == q) return v;
    return table[0].second;
}

// one chord of a progression: semitones above the key's tonic, quality, length in beats
struct Step { int degree; const char* quality; double beats; };

struct Progression
{
    const char* name;      // what the list shows, with the Roman numerals
    const char* style;     // the kind of music it is known from
    bool minor;            // the key is a minor key (the tonic chord is minor)
    std::vector<Step> steps;
};

inline const std::vector<Progression>& progressions()
{
    // degrees: semitones above the tonic (major: I 0, ii 2, iii 4, IV 5, V 7, vi 9; minor: bIII 3, iv 5, bVI 8, bVII 10)
    static const std::vector<Progression> p {
        { "I - V - vi - IV",            "Pop (the four chords)", false, { { 0, "", 4 }, { 7, "", 4 }, { 9, "m", 4 }, { 5, "", 4 } } },
        { "vi - IV - I - V",            "Pop, emotional",        false, { { 9, "m", 4 }, { 5, "", 4 }, { 0, "", 4 }, { 7, "", 4 } } },
        { "I - vi - IV - V",            "50s / doo-wop",         false, { { 0, "", 4 }, { 9, "m", 4 }, { 5, "", 4 }, { 7, "", 4 } } },
        { "I - IV - V - IV",            "Rock / folk",           false, { { 0, "", 4 }, { 5, "", 4 }, { 7, "", 4 }, { 5, "", 4 } } },
        { "I - IV - vi - V",            "Pop rock",              false, { { 0, "", 4 }, { 5, "", 4 }, { 9, "m", 4 }, { 7, "", 4 } } },
        { "I - bVII - IV - I",          "Classic rock",          false, { { 0, "", 4 }, { 10, "", 4 }, { 5, "", 4 }, { 0, "", 4 } } },
        { "I - V - vi - iii - IV - I - IV - V", "Canon (Pachelbel)", false,
          { { 0, "", 2 }, { 7, "", 2 }, { 9, "m", 2 }, { 4, "m", 2 }, { 5, "", 2 }, { 0, "", 2 }, { 5, "", 2 }, { 7, "", 2 } } },
        { "12-bar blues",               "Blues / rock and roll", false,
          { { 0, "7", 4 }, { 0, "7", 4 }, { 0, "7", 4 }, { 0, "7", 4 }, { 5, "7", 4 }, { 5, "7", 4 },
            { 0, "7", 4 }, { 0, "7", 4 }, { 7, "7", 4 }, { 5, "7", 4 }, { 0, "7", 4 }, { 7, "7", 4 } } },
        { "ii - V - I",                 "Jazz",                  false, { { 2, "m7", 4 }, { 7, "7", 4 }, { 0, "maj7", 8 } } },
        { "I - vi - ii - V",            "Jazz turnaround",       false, { { 0, "maj7", 4 }, { 9, "m7", 4 }, { 2, "m7", 4 }, { 7, "7", 4 } } },
        { "IV - V - iii - vi",          "J-pop (royal road)",    false, { { 5, "maj7", 4 }, { 7, "7", 4 }, { 4, "m7", 4 }, { 9, "m", 4 } } },
        { "IVmaj7 - iii7 - ii7 - Imaj7", "Lo-fi / neo soul",     false, { { 5, "maj7", 4 }, { 4, "m7", 4 }, { 2, "m7", 4 }, { 0, "maj9", 4 } } },
        { "I - iii - IV - iv",          "Ballad (minor four)",   false, { { 0, "", 4 }, { 4, "m", 4 }, { 5, "", 4 }, { 5, "m", 4 } } },
        { "I - III - IV - iv",          "Alternative",           false, { { 0, "", 4 }, { 4, "", 4 }, { 5, "", 4 }, { 5, "m", 4 } } },
        { "I - IV",                     "Gospel / soul vamp",    false, { { 0, "add9", 4 }, { 5, "add9", 4 } } },
        { "i - bVI - bIII - bVII",      "Minor pop / epic",      true,  { { 0, "m", 4 }, { 8, "", 4 }, { 3, "", 4 }, { 10, "", 4 } } },
        { "i - bVII - bVI - bVII",      "Minor rock",            true,  { { 0, "m", 4 }, { 10, "", 4 }, { 8, "", 4 }, { 10, "", 4 } } },
        { "i - iv - v - i",             "Minor, simple",         true,  { { 0, "m", 4 }, { 5, "m", 4 }, { 7, "m", 4 }, { 0, "m", 4 } } },
        { "i - bVII - bVI - V",         "Andalusian / flamenco", true,  { { 0, "m", 4 }, { 10, "", 4 }, { 8, "", 4 }, { 7, "", 4 } } },
        { "i - iv - bVII - bIII",       "Minor ballad",          true,  { { 0, "m", 4 }, { 5, "m", 4 }, { 10, "", 4 }, { 3, "", 4 } } },
        { "ii - V - i",                 "Minor jazz",            true,  { { 2, "m7b5", 4 }, { 7, "7", 4 }, { 0, "m7", 8 } } },
        { "i - bVI - bVII - i",         "Film / metal",          true,  { { 0, "5", 4 }, { 8, "5", 4 }, { 10, "5", 4 }, { 0, "5", 4 } } },
    };
    return p;
}

enum Rhythm { Held = 0, Quarters, Eighths, Arpeggio, Ballad, kNumRhythms };
inline const char* kRhythmNames[kNumRhythms] { "Held chords", "Quarter notes", "Eighth notes", "Arpeggio", "Ballad (bass, then chord)" };

struct Note { double beat, length; int note; float velocity; };   // beats from the start

struct Chord { std::string name; double beat, beats; int root; };   // root = MIDI note of the bass

// the chords of a progression in a key (tonic pitch class 0..11); lengthScale 0.5 = twice as fast, 2 = twice as slow
inline std::vector<Chord> chordsOf (const Progression& p, int tonic, double lengthScale = 1.0)
{
    std::vector<Chord> out;
    double beat = 0;
    for (const auto& s : p.steps)
    {
        const int pc = (tonic + s.degree) % 12;
        Chord c;
        c.name = std::string (kNoteNames[pc]) + quality (s.quality).suffix;
        c.beat = beat;
        c.beats = s.beats * lengthScale;
        c.root = 36 + pc;
        if (c.root < 40) c.root += 12;   // the bass from E2 to D#3
        beat += c.beats;
        out.push_back (c);
    }
    return out;
}

// the upper notes of each chord: close voicings between about G3 and E5, each as near as possible to the one
// before (the sum of how far every voice moves), the first one around middle C
inline std::vector<std::vector<int>> voicings (const Progression& p, int tonic)
{
    std::vector<std::vector<int>> out;
    std::vector<int> prev;
    for (const auto& s : p.steps)
    {
        const auto& q = quality (s.quality);
        const int root = (tonic + s.degree) % 12;
        std::vector<int> best;
        double bestCost = 1e9;
        // every inversion (a 9th counts as the 2nd, so the voicing stays close), at every octave that keeps it in range
        std::vector<int> pcs;
        for (int x : q.notes) pcs.push_back ((root + x) % 12);
        std::sort (pcs.begin(), pcs.end(), [root] (int a, int b) { return (a - root + 12) % 12 < (b - root + 12) % 12; });
        const int n = (int) pcs.size();
        for (int inv = 0; inv < n; ++inv)
            for (int base = 48; base <= 72; ++base)
            {
                if ((base - pcs[(size_t) inv]) % 12 != 0) continue;
                std::vector<int> v;
                for (int k = 0; k < n; ++k)
                {
                    int x = pcs[(size_t) ((inv + k) % n)];
                    while (x < base) x += 12;
                    if (! v.empty()) while (x <= v.back()) x += 12;
                    v.push_back (x);
                }
                if (v.front() < 55 || v.back() > 77) continue;
                double cost = 0;
                if (prev.empty())
                    for (int x : v) cost += std::abs (x - 62);   // around D4 (middle of the range)
                else
                {
                    // each voice to the nearest voice of the chord before, both ways
                    int worst = 0;
                    for (int x : v) { int d = 99; for (int y : prev) d = std::min (d, std::abs (x - y)); cost += d; worst = std::max (worst, d); }
                    cost += 2.0 * worst;   // one voice leaping sounds worse than several stepping
                    for (int y : prev) { int d = 99; for (int x : v) d = std::min (d, std::abs (x - y)); cost += d; }
                    cost += 0.3 * std::abs ((v.front() + v.back()) - (prev.front() + prev.back()));   // don't drift
                }
                if (cost < bestCost) { bestCost = cost; best = v; }
            }
        out.push_back (best);
        prev = best;
    }
    return out;
}

// the notes of the whole progression in a rhythm (4/4)
inline std::vector<Note> notesOf (const Progression& p, int tonic, Rhythm rhythm, double lengthScale = 1.0)
{
    const auto chords = chordsOf (p, tonic, lengthScale);
    const auto voices = voicings (p, tonic);
    std::vector<Note> out;
    for (size_t i = 0; i < chords.size(); ++i)
    {
        const auto& c = chords[i];
        const auto& v = voices[i];
        const double end = c.beat + c.beats;
        auto chordAt = [&] (double b, double len, float vel)
        {
            for (int x : v) out.push_back ({ b, len, x, vel });
        };
        switch (rhythm)
        {
            case Held:
                out.push_back ({ c.beat, c.beats * 0.98, c.root, 0.72f });
                chordAt (c.beat, c.beats * 0.98, 0.62f);
                break;
            case Quarters:
            case Eighths:
            {
                const double step = rhythm == Quarters ? 1.0 : 0.5;
                for (double b = c.beat; b < end - 1e-9; b += step)
                {
                    const bool down = std::fmod (b, 1.0) < 1e-9;
                    const bool one = std::fmod (b, 4.0) < 1e-9;
                    out.push_back ({ b, step * 0.85, c.root, one ? 0.78f : 0.66f });
                    chordAt (b, step * 0.8, (one ? 0.7f : down ? 0.6f : 0.5f));
                }
                break;
            }
            case Arpeggio:
            {
                out.push_back ({ c.beat, c.beats * 0.98, c.root, 0.7f });
                // up and back down in eighths, without repeating the top note
                std::vector<int> pattern (v.begin(), v.end());
                for (int k = (int) v.size() - 2; k >= 1; --k) pattern.push_back (v[(size_t) k]);
                int k = 0;
                for (double b = c.beat; b < end - 1e-9; b += 0.5, ++k)
                    out.push_back ({ b, std::min (0.9, end - b), pattern[(size_t) k % pattern.size()], std::fmod (b, 1.0) < 1e-9 ? 0.64f : 0.52f });
                break;
            }
            case Ballad:
                for (double b = c.beat; b < end - 1e-9; b += 2.0)
                {
                    out.push_back ({ b, std::min (2.0, end - b) * 0.95, c.root, 0.72f });
                    if (b + 1.0 < end - 1e-9) chordAt (b + 1.0, std::min (1.0, end - b - 1.0) * 0.95, 0.56f);
                }
                break;
            default: break;
        }
    }
    std::sort (out.begin(), out.end(), [] (const Note& a, const Note& b) { return a.beat < b.beat || (a.beat == b.beat && a.note < b.note); });
    return out;
}

inline double lengthBeats (const Progression& p, double lengthScale = 1.0)
{
    double b = 0;
    for (const auto& s : p.steps) b += s.beats * lengthScale;
    return b;
}

// ---------------------------------------------------------------- preview on the audio thread
// A progression in seconds: note-ons and note-offs, sorted. Built on the message thread, never changed after.
struct Sequence
{
    struct Event { double time; int note; float velocity; };   // velocity 0 = note off
    std::vector<Event> events;
    double length = 0;   // seconds (whole bars): it loops
    std::vector<std::pair<double, int>> chordStarts;   // seconds, chord index: which chord to light
};

inline Sequence toSequence (const std::vector<Note>& notes, const std::vector<Chord>& chords, double totalBeats, double bpm)
{
    Sequence s;
    const double spb = 60.0 / std::max (20.0, bpm);
    for (const auto& n : notes)
    {
        s.events.push_back ({ n.beat * spb, n.note, n.velocity });
        s.events.push_back ({ (n.beat + n.length) * spb, n.note, 0.0f });
    }
    // offs before ons at the same time, so a repeated note sounds again
    std::stable_sort (s.events.begin(), s.events.end(), [] (const Sequence::Event& a, const Sequence::Event& b)
                      { return a.time < b.time || (a.time == b.time && a.velocity < b.velocity); });
    s.length = totalBeats * spb;
    for (size_t i = 0; i < chords.size(); ++i) s.chordStarts.push_back ({ chords[i].beat * spb, (int) i });
    return s;
}

// Plays a Sequence in a loop. The message thread swaps sequences (play / stop) with atomics; the audio thread
// calls collect() each block for the events in it, and sends offs for every note it still holds when stopped.
class ProgressionPlayer
{
public:
    struct Hit { int offset; int note; float velocity; };
    // message thread
    void play (const Sequence* s) { pending.store (s); startRequest.store (true); }
    void stop()                   { stopRequest.store (true); }
    const Sequence* nowPlaying() const { return acked.load(); }
    double position() const       { return shownPos.load(); }

    // audio thread: events in the next n samples (offsets in the block), at most maxHits
    int collect (double sr, int n, Hit* out, int maxHits)
    {
        int count = 0;
        auto releaseAll = [&]
        {
            for (int k = 0; k < 128; ++k)
                if (held[(size_t) k] && count < maxHits) { out[count++] = { 0, k, 0.0f }; held[(size_t) k] = false; }
        };
        if (stopRequest.exchange (false)) { releaseAll(); cur = nullptr; acked.store (nullptr); }
        if (startRequest.exchange (false)) { releaseAll(); cur = pending.load(); t = 0; idx = 0; acked.store (cur); }
        if (cur == nullptr || cur->length <= 0) return count;
        const double dur = n / sr;
        double start = t;
        int offset = 0;
        while (true)
        {
            const double end = std::min (start + (dur - offset / sr), cur->length);
            while (idx < cur->events.size() && cur->events[idx].time < end)
            {
                const auto& e = cur->events[idx++];
                if (e.time < start || count >= maxHits) continue;
                const int at = std::clamp (offset + (int) ((e.time - start) * sr), 0, n - 1);
                out[count++] = { at, e.note, e.velocity };
                held[(size_t) (e.note & 127)] = e.velocity > 0;
            }
            const int used = offset + (int) std::lround ((end - start) * sr);
            if (end < cur->length || used >= n) { t = end; break; }
            offset = used; start = 0; idx = 0; t = 0;   // loop
        }
        shownPos.store (t);
        return count;
    }

private:
    std::atomic<const Sequence*> pending { nullptr }, acked { nullptr };
    std::atomic<bool> startRequest { false }, stopRequest { false };
    std::atomic<double> shownPos { 0.0 };
    const Sequence* cur = nullptr;
    double t = 0;
    size_t idx = 0;
    std::array<bool, 128> held {};
};
} // namespace prog
} // namespace synth
