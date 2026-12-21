// Chord progressions (Progressions.h): every progression parses, names in a key, voicings (the chord's notes, in
// range, above the bass, no low mud, moving little), every rhythm's notes inside the progression, and the preview
// player (loops, releases every note when stopped).
#include "../Source/Progressions.h"
#include <cstdio>
#include <map>
#include <set>
#include <string>

using namespace synth::prog;
static int fails = 0;
static void check (bool ok, const std::string& what) { std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (! ok) ++fails; }

int main()
{
    const auto& all = progressions();
    auto find = [&] (const char* name) -> const Progression& { for (const auto& p : all) if (p.name == name) return p; std::printf ("  no progression \"%s\"\n", name); ++fails; return all[0]; };
    auto names = [] (const std::vector<Chord>& cs) { std::string s; for (const auto& c : cs) s += (s.empty() ? "" : " ") + c.name; return s; };
    auto namesIn = [&] (const char* prog, int key) { return names (chordsOf (find (prog), key)); };

    // ---- the list
    {
        std::string errs;
        for (const auto& e : detail::parseErrors()) errs += "\n    " + e;
        check (detail::parseErrors().empty(), "every progression parses" + errs);
        check (all.size() >= 200, std::to_string (all.size()) + " progressions");
        // the first 22 keep their places (progIndex is saved in sessions)
        const char* first[] { "I - V - vi - IV", "vi - IV - I - V", "I - vi - IV - V", "I - IV - V - IV", "I - IV - vi - V", "I - bVII - IV - I",
                              "I - V - vi - iii - IV - I - IV - V", "12-bar blues", "ii - V - I", "I - vi - ii - V", "IV - V - iii - vi",
                              "IVmaj7 - iii7 - ii7 - Imaj7", "I - iii - IV - iv", "I - III - IV - iv", "I - IV", "i - bVI - bIII - bVII",
                              "i - bVII - bVI - bVII", "i - iv - v - i", "i - bVII - bVI - V", "i - iv - bVII - bIII", "ii - V - i", "i - bVI - bVII - i" };
        bool same = true;
        for (size_t i = 0; i < 22; ++i) same &= all[i].name == first[i];
        check (same, "the first 22 progressions keep their places");
        std::map<std::string, int> perGroup;
        bool groupsOk = true, lengthOk = true, countOk = true, unique = true;
        std::set<std::string> seen;
        for (const auto& p : all)
        {
            ++perGroup[p.group];
            groupsOk &= std::find (groups().begin(), groups().end(), p.group) != groups().end();
            const double len = lengthBeats (p);
            if (std::fmod (len, 4.0) != 0.0) { lengthOk = false; std::printf ("  %s: %g beats\n", p.name.c_str(), len); }
            countOk &= ! p.steps.empty() && p.steps.size() <= 16;
            std::string sig;
            for (const auto& s : p.steps) sig += std::to_string (s.degree) + s.quality + "/" + std::to_string (s.bass) + ":" + std::to_string (s.beats) + " ";
            if (! seen.insert (sig).second) { unique = false; std::printf ("  %s: the same chords as another one\n", p.name.c_str()); }
        }
        check (groupsOk, "every progression is in a listed group");
        check (lengthOk, "every progression is whole bars");
        check (countOk, "1 to 16 chords each (the panel's cells)");
        check (unique, "no two progressions are the same");
        std::string g;
        for (const auto& name : groups()) g += " " + name + " " + std::to_string (perGroup[name]) + ",";
        std::printf ("      per group:%s\n", g.c_str());
    }

    // ---- names in keys
    check (namesIn ("I - V - vi - IV", 0) == "C G Am F", "I V vi IV in C: " + namesIn ("I - V - vi - IV", 0));
    check (namesIn ("I - V - vi - IV", 7) == "G D Em C", "in G: " + namesIn ("I - V - vi - IV", 7));
    check (namesIn ("ii - V - I", 2) == "Em7 A7 Dmaj7", "ii V I in D: " + namesIn ("ii - V - I", 2));
    check (namesIn ("i - bVII - bVI - V", 9) == "Am G F E", "Andalusian in A minor: " + namesIn ("i - bVII - bVI - V", 9));
    check (namesIn ("I - V/3rd - vi - IV", 0) == "C G/B Am F", "slash bass: " + namesIn ("I - V/3rd - vi - IV", 0));
    check (namesIn ("i - v/3rd - iv/3rd - V", 9) == "Am Em/G Dm/F E", "lament in A minor: " + namesIn ("i - v/3rd - iv/3rd - V", 9));
    check (namesIn ("Jazz blues", 5) == "F7 Bb7 F7 Cm7 F7 Bb7 Bdim7 F7 D7 Gm7 C7 F7 D7 Gm7 C7", "jazz blues in F: " + namesIn ("Jazz blues", 5));
    check (namesIn ("iiø7 - V7alt - im6", 0) == "Dm7b5 G7alt Cm6", "minor ii V i: " + namesIn ("iiø7 - V7alt - im6", 0));
    check (namesIn ("7 - 3 - 6 - 2 - 5 - 1", 0) == "Bm7b5 E7b9 Am9 D9 G13 Cmaj9", "7-3-6-2-5-1: " + namesIn ("7 - 3 - 6 - 2 - 5 - 1", 0));
    check (namesIn ("ii7 - IV (V in bass) - Iadd9", 0) == "Dm7 F/G Cadd9", "4 over 5: " + namesIn ("ii7 - IV (V in bass) - Iadd9", 0));
    check (find ("i - bVI - bIII - bVII").minor && ! find ("I - IV").minor && find ("ii - V - i").minor && ! find ("iv7 - bVII7 - Imaj7").minor, "minor keys found from the tonic chord");
    check (lengthBeats (find ("12-bar blues")) == 48.0 && find ("12-bar blues").form, "12-bar blues is a 12-bar form");
    {
        bool twelve = true;
        for (const auto& p : all)
            if (p.group == "Blues" && p.name.find ("12-bar") != std::string::npos) twelve &= lengthBeats (p) == 48.0 && p.form;
        check (twelve && lengthBeats (find ("8-bar blues")) == 32.0 && lengthBeats (find ("16-bar blues")) == 64.0, "every 12-bar blues is 12 bars (8-bar 8, 16-bar 16)");
    }

    // ---- voicings: every progression, every key
    {
        bool notesOk = true, mustOk = true, rangeOk = true, countOk = true, aboveBass = true, noMud = true, sameTwice = true;
        int worstMove = 0, worstProgTop = 0;
        double topSum = 0, moveSum = 0, worstAvgTop = 0;
        int changes = 0;
        std::string worstName;
        for (const auto& p : all)
            for (int key = 0; key < 12; ++key)
            {
                const auto v = voicings (p, key);
                const auto cs = chordsOf (p, key);
                sameTwice &= v == voicings (p, key);
                double progTop = 0;
                int progChanges = 0;
                for (size_t i = 0; i < p.steps.size(); ++i)
                {
                    const auto& q = quality (p.steps[i].quality);
                    const int root = (key + p.steps[i].degree) % 12, bass = cs[i].root;
                    std::set<int> allowed, must, got;
                    for (size_t k = 0; k < q.notes.size(); ++k)
                    {
                        allowed.insert ((root + q.notes[k]) % 12);
                        if (q.must[k] || (q.notes[k] == 0 && bass % 12 != root)) must.insert ((root + q.notes[k]) % 12);
                    }
                    for (int x : v[i]) got.insert (x % 12);
                    const auto where = p.name + " in " + kNoteNames[key] + ", chord " + std::to_string (i + 1);
                    for (int x : got) if (! allowed.count (x)) { if (notesOk) std::printf ("  %s: a note not in the chord\n", where.c_str()); notesOk = false; }
                    for (int x : must) if (! got.count (x)) { if (mustOk) std::printf ("  %s: misses a needed note\n", where.c_str()); mustOk = false; }
                    if (v[i].size() < 3 || v[i].size() + 1 > 7) countOk = false;
                    if (v[i].empty() || v[i].front() < kVoiceLow || v[i].back() > kVoiceHigh) rangeOk = false;
                    if (bass < 40 || bass > 51 || v[i].front() <= bass) aboveBass = false;
                    // the whole chord, bass included: nothing closer than a minor 3rd below E3
                    std::vector<int> full { bass };
                    full.insert (full.end(), v[i].begin(), v[i].end());
                    for (size_t k = 1; k < full.size(); ++k)
                        if (full[k - 1] < 52 && full[k] - full[k - 1] < 3)
                        {
                            if (noMud) std::printf ("  %s: %d and %d low down\n", where.c_str(), full[k - 1], full[k]);
                            noMud = false;
                        }
                    if (i > 0)
                    {
                        int move = 0;
                        for (int x : v[i]) { int d = 99; for (int y : v[i - 1]) d = std::min (d, std::abs (x - y)); move = std::max (move, d); moveSum += d; }
                        const int top = std::abs (v[i].back() - v[i - 1].back());
                        topSum += top;
                        progTop += top;
                        worstProgTop = std::max (worstProgTop, top);
                        ++changes;
                        ++progChanges;
                        if (move > 5 && getenv ("SHOW")) std::printf ("  %s: a voice moves %d\n", where.c_str(), move);
                        worstMove = std::max (worstMove, move);
                    }
                }
                if (progChanges > 0 && progTop / progChanges > worstAvgTop) { worstAvgTop = progTop / progChanges; worstName = p.name + " in " + kNoteNames[key]; }
            }
        char buf[200];
        check (notesOk, "every voiced note belongs to its chord (" + std::to_string (all.size()) + " progressions, 12 keys)");
        check (mustOk, "every voicing keeps the chord's 3rd, 7th and colour notes");
        check (countOk, "3 to 7 notes in every chord (bass included)");
        check (rangeOk, "every voicing between E3 and G5");
        check (aboveBass, "the bass is E2..D#3 and below every chord note");
        check (noMud, "no notes closer than a minor 3rd below E3");
        check (sameTwice, "the same voicings every time");
        std::snprintf (buf, sizeof buf, "top voice moves %.2f semitones on average (worst progression %.2f: %s; largest step %d)",
                       topSum / changes, worstAvgTop, worstName.c_str(), worstProgTop);
        check (topSum / changes <= 2.5 && worstAvgTop <= 4.0, buf);
        std::snprintf (buf, sizeof buf, "voices move %.2f semitones per chord change in all (largest single move %d)", moveSum / changes, worstMove);
        check (moveSum / changes <= 6.0 && worstMove <= 7, buf);
    }
    // smooth voice leading on the classic ones: ii - V - I keeps two notes, moves the rest by step
    {
        const auto v = voicings (find ("ii - V - I"), 0);
        int common = 0, moveTotal = 0;
        for (int x : v[1]) for (int y : v[0]) common += x == y;
        for (size_t k = 0; k < v[1].size() && v[0].size() == v[1].size(); ++k) moveTotal += std::abs (v[1][k] - v[0][k]);
        check (common >= 1 && moveTotal <= 4, "ii7 to V7 in C: " + std::to_string (common) + " common notes, " + std::to_string (moveTotal) + " semitones of movement");
    }

    // ---- every rhythm: notes inside the progression, no note started again while it still sounds
    for (int r = 0; r < kNumRhythms; ++r)
    {
        bool inside = true, noOverlap = true;
        size_t count = 0;
        for (const auto& p : all)
            for (double sc : { 0.5, 1.0, 2.0 })
            {
                auto q = p;
                for (auto& s : q.steps) s.beats *= sc;
                const auto notes = notesOf (q, 3, (Rhythm) r);
                const double len = lengthBeats (q);
                inside &= ! notes.empty();
                count += notes.size();
                std::map<int, double> until;
                for (const auto& n : notes)
                {
                    inside &= n.beat >= 0 && n.length > 0 && n.beat + n.length <= len + 1e-6 && n.velocity > 0 && n.velocity <= 1;
                    if (until.count (n.note) && until[n.note] > n.beat + 1e-9)
                    {
                        if (noOverlap && getenv ("SHOW")) std::printf ("  %s x%g: note %d at %g\n", p.name.c_str(), sc, n.note, n.beat);
                        noOverlap = false;
                    }
                    until[n.note] = std::max (until[n.note], n.beat + n.length);
                }
            }
        check (inside && noOverlap, std::string ("rhythm ") + kRhythmNames[r] + ": " + std::to_string (count) + " notes, all inside, none restarted while held");
    }
    {
        const auto& p = find ("I - V - vi - IV");
        const auto half = chordsOf (p, 0, 0.5);
        check (lengthBeats (p, 0.5) == 8.0 && half[1].beat == 2.0, "half-bar chords: 2 bars");
        // pushed eighths: the G chord comes on the "and" of 4 of bar 1
        const auto notes = notesOf (p, 0, PopPush);
        const auto g = voicings (p, 0)[1];
        bool pushed = false;
        for (const auto& n : notes) pushed |= std::abs (n.beat - 3.5) < 1e-9 && n.note == g.front();
        check (pushed, "pushed eighths: the next chord comes an eighth early");
    }

    // ---- the player: loops, and a stop releases what is held
    {
        const auto& p = find ("I - V - vi - IV");
        const auto notes = notesOf (p, 0, Held);
        const auto seq = toSequence (notes, chordsOf (p, 0), lengthBeats (p), 120.0);
        check (std::abs (seq.length - 8.0) < 1e-9, "4 bars at 120 = 8 s");
        int firstChord = 0;
        for (const auto& n : notes) firstChord += n.beat == 0.0;
        const int want = 2 * (int) notes.size() + firstChord;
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
        check (ons == want, "two passes and the first chord again: " + std::to_string (ons) + " note-ons (want " + std::to_string (want) + ")");
        check (! held.empty(), "notes are held while playing");
        pl.stop();
        const int k = pl.collect (sr, 512, hits.data(), (int) hits.size());
        for (int i = 0; i < k; ++i) if (hits[(size_t) i].velocity <= 0) held.erase (hits[(size_t) i].note);
        check (held.empty() && pl.nowPlaying() == nullptr, "stop releases every held note");
    }
    std::printf ("progressions: %s\n", fails == 0 ? "ALL OK" : "FAILED");
    return fails == 0 ? 0 : 1;
}
