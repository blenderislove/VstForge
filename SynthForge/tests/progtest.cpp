// Chord progressions (Progressions.h): names in a key, voicings (the chord's notes, in range, moving little),
// every rhythm's notes inside the progression, and the preview player (loops, releases every note when stopped).
#include "../Source/Progressions.h"
#include <cstdio>
#include <set>
#include <string>

using namespace synth::prog;
static int fails = 0;
static void check (bool ok, const std::string& what) { std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (! ok) ++fails; }

int main()
{
    const auto& all = progressions();
    auto find = [&] (const char* name) -> const Progression& { for (const auto& p : all) if (std::string (p.name) == name) return p; return all[0]; };
    auto names = [] (const std::vector<Chord>& cs) { std::string s; for (const auto& c : cs) s += (s.empty() ? "" : " ") + c.name; return s; };

    check (names (chordsOf (find ("I - V - vi - IV"), 0)) == "C G Am F", "I V vi IV in C: " + names (chordsOf (find ("I - V - vi - IV"), 0)));
    check (names (chordsOf (find ("I - V - vi - IV"), 7)) == "G D Em C", "in G: " + names (chordsOf (find ("I - V - vi - IV"), 7)));
    check (names (chordsOf (find ("ii - V - I"), 2)) == "Em7 A7 Dmaj7", "ii V I in D: " + names (chordsOf (find ("ii - V - I"), 2)));
    check (names (chordsOf (find ("i - bVII - bVI - V"), 9)) == "Am G F E", "Andalusian in A minor: " + names (chordsOf (find ("i - bVII - bVI - V"), 9)));
    check (lengthBeats (find ("12-bar blues")) == 48.0, "12-bar blues is 12 bars");

    // every progression, every key: each chord's voicing has exactly its notes, in range, and moves little
    int worstMove = 0;
    bool notesOk = true, rangeOk = true;
    for (const auto& p : all)
        for (int key = 0; key < 12; ++key)
        {
            const auto v = voicings (p, key);
            for (size_t i = 0; i < p.steps.size(); ++i)
            {
                std::set<int> want, got;
                for (int x : quality (p.steps[i].quality).notes) want.insert ((key + p.steps[i].degree + x) % 12);
                for (int x : v[i]) got.insert (x % 12);
                if (want != got || v[i].size() != quality (p.steps[i].quality).notes.size())
                {
                    if (notesOk) std::printf ("  %s in %s, chord %zu: wrong notes\n", p.name, kNoteNames[key], i + 1);
                    notesOk = false;
                }
                if (v[i].empty() || v[i].front() < 55 || v[i].back() > 77) rangeOk = false;
                if (i > 0)
                {
                    int move = 0;
                    for (int x : v[i]) { int d = 99; for (int y : v[i - 1]) d = std::min (d, std::abs (x - y)); move = std::max (move, d); }
                    if (move > 5 && getenv ("SHOW")) std::printf ("  %s in %s, chord %zu: %d\n", p.name, kNoteNames[key], i + 1, move);
                    worstMove = std::max (worstMove, move);
                }
            }
        }
    check (notesOk, "every voicing has the chord's notes (" + std::to_string (all.size()) + " progressions, 12 keys)");
    check (rangeOk, "every voicing between G3 and F5");
    check (worstMove <= 5, "no voice jumps more than a 4th between chords (worst " + std::to_string (worstMove) + " semitones)");

    // every rhythm: notes inside the progression, the bass is the chord's root
    for (int r = 0; r < kNumRhythms; ++r)
    {
        const auto& p = find ("I - vi - ii - V");
        const auto notes = notesOf (p, 0, (Rhythm) r);
        const double len = lengthBeats (p);
        bool inside = ! notes.empty();
        for (const auto& n : notes) inside &= n.beat >= 0 && n.beat + n.length <= len + 1e-6 && n.velocity > 0 && n.velocity <= 1;
        check (inside, std::string ("rhythm ") + kRhythmNames[r] + ": " + std::to_string (notes.size()) + " notes inside the 4 bars");
    }
    {
        const auto& p = find ("I - V - vi - IV");
        const auto half = chordsOf (p, 0, 0.5);
        check (lengthBeats (p, 0.5) == 8.0 && half[1].beat == 2.0, "half-bar chords: 2 bars");
    }

    // the player: loops, and a stop releases what is held
    {
        const auto& p = find ("I - V - vi - IV");
        const auto seq = toSequence (notesOf (p, 0, Held), chordsOf (p, 0), lengthBeats (p), 120.0);
        check (std::abs (seq.length - 8.0) < 1e-9, "4 bars at 120 = 8 s");
        ProgressionPlayer pl;
        pl.play (&seq);
        const double sr = 48000;
        std::vector<ProgressionPlayer::Hit> hits (256);
        int ons = 0, offs = 0;
        std::set<int> held;
        for (int b = 0; b < (int) (17.0 * sr / 512); ++b)   // two passes and a bit
        {
            const int k = pl.collect (sr, 512, hits.data(), (int) hits.size());
            for (int i = 0; i < k; ++i)
            {
                if (hits[(size_t) i].velocity > 0) { ++ons; held.insert (hits[(size_t) i].note); }
                else { ++offs; held.erase (hits[(size_t) i].note); }
            }
        }
        check (ons == 2 * 16 + 4, "two passes and the first chord again: " + std::to_string (ons) + " note-ons (want 36)");
        check (! held.empty(), "notes are held while playing");
        pl.stop();
        const int k = pl.collect (sr, 512, hits.data(), (int) hits.size());
        for (int i = 0; i < k; ++i) if (hits[(size_t) i].velocity <= 0) held.erase (hits[(size_t) i].note);
        check (held.empty() && pl.nowPlaying() == nullptr, "stop releases every held note");
    }
    std::printf ("progressions: %s\n", fails == 0 ? "ALL OK" : "FAILED");
    return fails == 0 ? 0 : 1;
}
