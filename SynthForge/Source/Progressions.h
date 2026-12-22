#pragma once
#include "../../common/FloatCmp.h"
// Chord progressions: common ones in any key, grouped by style, voiced like a keyboard player would (the bass plays
// the root or the written bass note, the chord above it keeps common tones, moves by step and stays out of the
// mud), played in a few rhythms. Plain C++, no JUCE: the editor lists them, previews them through the synth
// (ProgressionPlayer, audio thread) and drags them into the DAW as a MIDI file.
// The list index and the rhythm index are saved in sessions (progIndex / progRhythm): append only.
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace synth
{
namespace prog
{
inline const char* kNoteNames[12] { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

// ---------------------------------------------------------------- chord qualities
// a chord quality: its name suffix, its notes above the root, and which of them the voicing must keep
// (a 9th chord can leave out the root, which the bass plays, and the 5th, which adds little)
struct Quality { std::string key, suffix; std::vector<int> notes; std::vector<bool> must; };

inline const std::vector<Quality>& qualities()
{
    static const std::vector<Quality> table = []
    {
        // key, shown suffix, intervals ("?" = may be left out)
        static const char* spec[][3] {
            { "",        "",         "0 4 7" },            { "m",       "m",        "0 3 7" },
            { "5",       "5",        "0 7" },              { "dim",     "dim",      "0 3 6" },
            { "aug",     "+",        "0 4 8" },            { "sus2",    "sus2",     "0 2 7" },
            { "sus4",    "sus4",     "0 5 7" },            { "add9",    "add9",     "0? 4 7 14" },
            { "madd9",   "m(add9)",  "0? 3 7 14" },        { "6",       "6",        "0? 4 7? 9" },
            { "m6",      "m6",       "0? 3 7? 9" },        { "69",      "6/9",      "0? 4 7? 9 14" },
            { "m69",     "m6/9",     "0? 3 7? 9 14" },     { "7",       "7",        "0? 4 7? 10" },
            { "maj7",    "maj7",     "0? 4 7? 11" },       { "m7",      "m7",       "0? 3 7? 10" },
            { "mmaj7",   "m(maj7)",  "0? 3 7? 11" },       { "m7b5",    "m7b5",     "0? 3 6 10" },
            { "dim7",    "dim7",     "0 3 6 9" },          { "7sus4",   "7sus4",    "0? 5 7? 10" },
            { "9sus4",   "9sus4",    "0? 5 7? 10 14" },    { "9",       "9",        "0? 4 7? 10 14" },
            { "maj9",    "maj9",     "0? 4 7? 11 14" },    { "m9",      "m9",       "0? 3 7? 10 14" },
            { "11",      "11",       "0? 7? 10 14 17" },   { "m11",     "m11",      "0? 3 7? 10 14? 17" },
            { "13",      "13",       "0? 4 7? 10 14? 21" },{ "maj7#11", "maj7#11",  "0? 4 7? 11 18" },
            { "7b9",     "7b9",      "0? 4 7? 10 13" },    { "7#9",     "7#9",      "0? 4 7? 10 15" },
            { "alt",     "7alt",     "0? 4 10 15 20" },
        };
        std::vector<Quality> t;
        for (const auto& s : spec)
        {
            Quality q { s[0], s[1], {}, {} };
            for (const char* c = s[2]; *c != 0;)
            {
                if (*c == ' ') { ++c; continue; }
                int v = 0;
                while (*c >= '0' && *c <= '9') v = v * 10 + (*c++ - '0');
                const bool opt = *c == '?';
                if (opt) ++c;
                q.notes.push_back (v);
                q.must.push_back (! opt);
            }
            t.push_back (q);
        }
        return t;
    }();
    return table;
}

inline const Quality* findQuality (std::string_view key)
{
    for (const auto& q : qualities())
        if (q.key == key) return &q;
    return nullptr;
}
inline const Quality& quality (std::string_view key) { const auto* q = findQuality (key); return q != nullptr ? *q : qualities()[0]; }

// ---------------------------------------------------------------- progressions
// one chord of a progression: semitones above the key's tonic, quality, length in beats, bass note (semitones above
// the tonic, -1 = the root)
struct Step { int degree; std::string quality; double beats; int bass = -1; };

struct Progression
{
    std::string name;      // what the list shows, with the Roman numerals
    std::string style;     // the kind of music it is known from
    std::string group;     // the list's sub-menu
    bool minor = false;    // the key is a minor key (the tonic chord is minor)
    bool form = false;     // a form (12-bar blues ...): keeps its bars whatever the chord length setting
    std::vector<Step> steps;
};

// the list's sub-menus, in order
inline const std::vector<std::string>& groups()
{
    static const std::vector<std::string> g { "Pop", "Rock", "Punk", "Metal", "Blues", "Jazz", "Soul / R&B", "Gospel", "Funk",
                                              "Latin / Bossa", "Reggae", "Country", "Folk", "Classical", "Film / Epic",
                                              "Lo-fi / Chill", "EDM", "Ambient", "Modal", "Cadences" };
    return g;
}

namespace detail
{
// a Roman numeral (with b / # in front) as semitones above the tonic of the major scale; -1 = not one
inline int roman (std::string_view s, size_t& pos, bool& lower)
{
    int acc = 0;
    while (pos < s.size() && (s[pos] == 'b' || s[pos] == '#')) acc += s[pos++] == 'b' ? -1 : 1;
    size_t start = pos;
    while (pos < s.size() && std::string_view ("IViv").find (s[pos]) != std::string_view::npos) ++pos;
    std::string r (s.substr (start, pos - start));
    if (r.empty()) return -1;
    lower = r[0] == 'i' || r[0] == 'v';
    for (auto& c : r) c = (char) std::toupper ((unsigned char) c);
    static const std::pair<const char*, int> table[] { { "I", 0 }, { "II", 2 }, { "III", 4 }, { "IV", 5 }, { "V", 7 }, { "VI", 9 }, { "VII", 11 } };
    for (const auto& [k, v] : table)
        if (r == k) return ((v + acc) % 12 + 12) % 12;
    return -1;
}

// one chord token: [b|#]numeral[quality][/numeral = secondary][_bass][:beats]. Upper case = major, lower = minor;
// "o" = dim, "o7" = dim7, "+" = aug, "7b5" on lower case = m7b5. The bass is a key degree (_V) or an interval of the
// chord (_3 = its 3rd, _5, _b7, _7)
inline bool parseStep (std::string tok, double defBeats, Step& out, bool& tonicMinor)
{
    out = Step { 0, "", defBeats, -1 };
    if (auto c = tok.find (':'); c != std::string::npos) { out.beats = std::atof (tok.c_str() + c + 1); tok.resize (c); }
    std::string bass;
    if (auto c = tok.find ('_'); c != std::string::npos) { bass = tok.substr (c + 1); tok.resize (c); }
    std::string target;
    if (auto c = tok.find ('/'); c != std::string::npos) { target = tok.substr (c + 1); tok.resize (c); }
    size_t pos = 0;
    bool lower = false;
    const int deg = roman (tok, pos, lower);
    if (deg < 0 || out.beats <= 0) return false;
    std::string suf = tok.substr (pos), key;
    if (suf == "o") key = "dim";
    else if (suf == "o7") key = "dim7";
    else if (suf == "+") key = "aug";
    else if (! lower || suf == "5") key = suf;
    else if (suf == "7b5") key = "m7b5";
    else key = "m" + suf;
    const auto* q = findQuality (key);
    if (q == nullptr) return false;
    out.quality = key;
    out.degree = deg;
    if (! target.empty())
    {
        size_t p = 0;
        bool l = false;
        const int t = roman (target, p, l);
        if (t < 0 || p != target.size()) return false;
        out.degree = (deg + t) % 12;
    }
    else if (deg == 0 && tonicMinor == false && lower) tonicMinor = true;
    if (! bass.empty())
    {
        size_t p = 0;
        bool l = false;
        const int k = roman (bass, p, l);
        if (k >= 0 && p == bass.size()) out.bass = k;
        else
        {
            // an interval of the chord: 3 and 5 follow its quality, the rest are major-scale steps (b = a half step down)
            int acc = 0;
            p = 0;
            while (p < bass.size() && (bass[p] == 'b' || bass[p] == '#')) acc += bass[p++] == 'b' ? -1 : 1;
            if (p + 1 != bass.size() || bass[p] < '2' || bass[p] > '7') return false;
            const int step = bass[p] - '0';
            auto has = [q] (int x) { return std::find (q->notes.begin(), q->notes.end(), x) != q->notes.end(); };
            int iv = step == 2 ? 2 : step == 4 ? 5 : step == 6 ? 9 : step == 7 ? 11 : 0;
            if (step == 3) iv = has (3) ? 3 : 4;
            if (step == 5) iv = has (6) ? 6 : has (8) ? 8 : 7;
            out.bass = ((out.degree + iv + acc) % 12 + 12) % 12;
        }
    }
    return true;
}

struct Entry { const char* group; const char* name; const char* style; const char* chords; };

// the chords of each progression as text: tokens as in parseStep, "=2" sets the default beats for the rest, a
// leading "!" marks a form (it keeps its bars)
inline const std::vector<Entry>& entries()
{
    static const std::vector<Entry> e {
        // ---- the first 22 (saved sessions point at them by index: never reorder)
        { "Pop", "I - V - vi - IV", "Pop (the four chords)", "I V vi IV" },
        { "Pop", "vi - IV - I - V", "Pop, emotional", "vi IV I V" },
        { "Pop", "I - vi - IV - V", "50s / doo-wop", "I vi IV V" },
        { "Rock", "I - IV - V - IV", "Rock / folk", "I IV V IV" },
        { "Pop", "I - IV - vi - V", "Pop rock", "I IV vi V" },
        { "Rock", "I - bVII - IV - I", "Classic rock", "I bVII IV I" },
        { "Classical", "I - V - vi - iii - IV - I - IV - V", "Canon (Pachelbel)", "=2 I V vi iii IV I IV V" },
        { "Blues", "12-bar blues", "Blues / rock and roll", "!I7 I7 I7 I7 IV7 IV7 I7 I7 V7 IV7 I7 V7" },
        { "Jazz", "ii - V - I", "Jazz", "ii7 V7 Imaj7:8" },
        { "Jazz", "I - vi - ii - V", "Jazz turnaround", "Imaj7 vi7 ii7 V7" },
        { "Pop", "IV - V - iii - vi", "J-pop (royal road)", "IVmaj7 V7 iii7 vi" },
        { "Lo-fi / Chill", "IVmaj7 - iii7 - ii7 - Imaj7", "Lo-fi / neo soul", "IVmaj7 iii7 ii7 Imaj9" },
        { "Pop", "I - iii - IV - iv", "Ballad (minor four)", "I iii IV iv" },
        { "Rock", "I - III - IV - iv", "Alternative", "I III IV iv" },
        { "Gospel", "I - IV", "Gospel / soul vamp", "Iadd9 IVadd9" },
        { "Pop", "i - bVI - bIII - bVII", "Minor pop / epic", "i bVI bIII bVII" },
        { "Rock", "i - bVII - bVI - bVII", "Minor rock", "i bVII bVI bVII" },
        { "Folk", "i - iv - v - i", "Minor, simple", "i iv v i" },
        { "Classical", "i - bVII - bVI - V", "Andalusian / flamenco", "i bVII bVI V" },
        { "Pop", "i - iv - bVII - bIII", "Minor ballad", "i iv bVII bIII" },
        { "Jazz", "ii - V - i", "Minor jazz", "ii7b5 V7 i7:8" },
        { "Metal", "i - bVI - bVII - i", "Film / metal", "i5 bVI5 bVII5 i5" },

        // ---- Pop
        { "Pop", "I - V - IV - V", "Pop / rock anthem", "I V IV V" },
        { "Pop", "I - IV - I - V", "Pop, simple", "I IV I V" },
        { "Pop", "vi - V - IV - V", "Pop, minor feel", "vi V IV V" },
        { "Pop", "I - V/3rd - vi - IV", "Pop, falling bass", "I V_3 vi IV" },
        { "Pop", "I - V/3rd - vi - I/5th - IV - I/3rd - ii - V", "Pop ballad, walking bass", "=2 I V_3 vi I_5 IV I_3 ii V" },
        { "Pop", "IV - I - V - vi", "Pop (starts on IV)", "IV I V vi" },
        { "Pop", "I - iii - vi - IV", "Pop ballad", "I iii vi IV" },
        { "Pop", "I - IV - ii - V", "Pop, bright", "I IV ii V" },
        { "Pop", "I - vi - iii - IV", "Pop, soft", "I vi iii IV" },
        { "Pop", "I - II - IV - I", "Pop (Lydian II)", "I II IV I" },
        { "Pop", "I - Isus4 - I - Isus2", "Pop, suspensions", "I Isus4 I Isus2" },
        { "Pop", "Iadd9 - Vsus4 - vi7 - IVadd9", "Modern pop, open chords", "Iadd9 Vsus4 vi7 IVadd9" },
        { "Pop", "vi - IV - I - V/3rd", "Pop, emotional, walking bass", "vi IV I V_3" },
        { "Pop", "IV - V - vi - iii", "Pop, rising then falling", "IV V vi iii" },
        { "Pop", "I - V - vi - V - IV - I - IV - V", "Pop verse", "=2 I V vi V IV I IV V" },
        { "Pop", "ii - IV - I - V", "Pop (starts on ii)", "ii IV I V" },
        { "Pop", "I - III7 - vi - IV", "Pop with a secondary dominant", "I III7 vi IV" },
        { "Pop", "I - I7 - IV - iv", "60s pop", "I I7 IV iv" },
        { "Pop", "I - II7 - IV - I", "60s pop (II7)", "I II7 IV I" },
        { "Pop", "i - bIII - bVII - iv", "Minor pop", "i bIII bVII iv" },
        { "Pop", "i - bIII - bVI - bVII", "Minor pop, rising", "i bIII bVI bVII" },

        // ---- Rock
        { "Rock", "I - bIII - IV", "Garage / classic rock", "I bIII IV:8" },
        { "Rock", "I - bVII - bVI - bVII", "Arena rock", "I bVII bVI bVII" },
        { "Rock", "I - bIII - bVII - IV", "Classic rock (borrowed chords)", "I bIII bVII IV" },
        { "Rock", "bVII - IV - I", "Rock (double plagal)", "bVII IV I:8" },
        { "Rock", "I - V - bVII - IV", "Rock anthem", "I V bVII IV" },
        { "Rock", "I5 - bIII5 - IV5 - I5", "Riff rock, power chords", "I5 bIII5 IV5 I5" },
        { "Rock", "i - bVI - bVII", "Minor rock", "i bVI bVII:8" },
        { "Rock", "i - bIII - bVII - IV", "Dorian rock", "i bIII bVII IV" },
        { "Rock", "I - IV - V", "Three-chord rock", "I IV V:8" },
        { "Rock", "I - bVI - bVII - I", "Heroic rock (borrowed bVI, bVII)", "I bVI bVII I" },
        { "Rock", "I - iii - IV - V", "Soft rock", "I iii IV V" },
        { "Rock", "Isus4 - I - IVsus2 - IV", "Jangle rock, suspensions", "=2 Isus4 I IVsus2 IV" },
        { "Rock", "i5 - bIII5 - iv5 - bVI5", "Grunge, power chords", "i5 bIII5 iv5 bVI5" },

        // ---- Punk (power chords)
        { "Punk", "I - IV - V - I", "Three chords, loud", "I5 IV5 V5 I5" },
        { "Punk", "I - V - vi - IV", "Pop punk", "I5 V5 vi5 IV5" },
        { "Punk", "I - IV - vi - V", "Pop punk", "I5 IV5 vi5 V5" },
        { "Punk", "vi - IV - I - V", "Pop punk, minor start", "vi5 IV5 I5 V5" },
        { "Punk", "I - bVII - IV - I", "Punk rock", "I5 bVII5 IV5 I5" },
        { "Punk", "i - bIII - bVII - bVI", "Skate punk, minor", "i5 bIII5 bVII5 bVI5" },
        { "Punk", "I - V - IV - I (fast)", "Hardcore, two beats each", "=2 I5 V5 IV5 I5" },
        { "Punk", "I - bVII - bVI - bVII", "Punk anthem", "I5 bVII5 bVI5 bVII5" },

        // ---- Metal
        { "Metal", "i - bII", "Phrygian chug", "i5 bII5" },
        { "Metal", "i - bVI - bVII", "Metal, minor", "i5 bVI5 bVII5:8" },
        { "Metal", "i - bVII - bVI - V", "Metal Andalusian", "i5 bVII5 bVI5 V5" },
        { "Metal", "i - iv - bVI - V", "Neoclassical (harmonic minor)", "i iv bVI V" },
        { "Metal", "i - bII - bVII - i", "Phrygian metal", "i5 bII5 bVII5 i5" },
        { "Metal", "i - bV", "Tritone riff", "i5 bV5" },
        { "Metal", "i - bVI - bVII - V", "Power metal", "i bVI bVII V" },
        { "Metal", "i - bVI - iv - V", "Harmonic minor", "i bVI iv V" },
        { "Metal", "i - bII - bIII - bII", "Phrygian climb", "i5 bII5 bIII5 bII5" },
        { "Metal", "i - bVII - bVI - bVII - i - bVI - bVII - V", "Galloping metal", "=2 i5 bVII5 bVI5 bVII5 i5 bVI5 bVII5 V5" },
        { "Metal", "i - bVI - bV", "Doom, slow and heavy", "i5:8 bVI5 bV5" },
        { "Metal", "i - bII - i - bVII", "Djent / Phrygian", "=2 i5 bII5 i5 bVII5" },

        // ---- Blues
        { "Blues", "12-bar blues, quick change", "Blues (IV in bar 2)", "!I7 IV7 I7 I7 IV7 IV7 I7 I7 V7 IV7 I7 V7" },
        { "Blues", "12-bar blues, V - V - I ending", "Slow blues", "!I7 I7 I7 I7 IV7 IV7 I7 I7 V7 V7 I7 I7" },
        { "Blues", "12-bar blues with turnaround", "Blues (I - IV - I - V at the end)", "!I7 IV7 I7 I7 IV7 IV7 I7 I7 V7 IV7 I7:2 IV7:2 I7:2 V7:2" },
        { "Blues", "Minor blues", "Minor blues", "!i7 i7 i7 i7 iv7 iv7 i7 i7 bVI7 V7 i7 V7" },
        { "Blues", "Minor blues, iiø - V ending", "Minor blues (jazz)", "!i7 i7 i7 i7 iv7 iv7 i7 i7 ii7b5 V7 i7 V7" },
        { "Blues", "Jazz blues", "Jazz blues (ii - V moves)", "!I7 IV7 I7 v7:2 I7:2 IV7 #ivo7 I7 VI7 ii7 V7 I7:2 VI7:2 ii7:2 V7:2" },
        { "Blues", "8-bar blues", "8-bar blues", "!I7 V7 IV7 IV7 I7 V7 I7 V7" },
        { "Blues", "8-bar blues with turnaround", "8-bar blues", "!I7 V7 IV7 IV7 I7 V7 I7:2 IV7:2 I7:2 V7:2" },
        { "Blues", "16-bar blues", "16-bar blues", "!I7 I7 I7 I7 IV7 IV7 I7 I7 V7 V7 I7 I7 V7 IV7 I7 V7" },
        { "Blues", "12-bar blues in 9ths", "Blues shuffle (9th chords)", "!I9 IV9 I9 I9 IV9 IV9 I9 I9 V9 IV9 I9 V7#9" },
        { "Blues", "Minor blues in 9ths", "Slow minor blues", "!i9 i9 i9 i9 iv9 iv9 i9 i9 bVI7 V7#9 i9 V7#9" },
        { "Blues", "I7 - IV7 - #iv°7 - I7/5th - VI7 - ii7 - V7", "Blues turnaround", "I7 IV7:2 #ivo7:2 I7_5:2 VI7:2 ii7:2 V7:2" },
        { "Blues", "8-bar minor blues", "Minor blues, 8 bars", "!i7 iv7 i7 bVI7 iv7 V7 i7:2 iv7:2 i7:2 V7:2" },
        { "Blues", "I7 - IV7 vamp", "Hill country blues", "I7:8 IV7:8" },

        // ---- Jazz
        { "Jazz", "ii7 - V7 - Imaj7 - VI7", "Jazz (ii - V - I and back)", "ii7 V7 Imaj7 VI7" },
        { "Jazz", "ii7 - bII7 - Imaj7", "Jazz ii - V - I with tritone sub", "ii7 bII7 Imaj7:8" },
        { "Jazz", "ii9 - V13 - Imaj9", "Jazz ii - V - I, extended", "ii9 V13 Imaj9:8" },
        { "Jazz", "iiø7 - V7alt - im6", "Minor ii - V - i, altered", "ii7b5 Valt i6:8" },
        { "Jazz", "iii7 - VI7 - ii7 - V7", "Jazz turnaround (secondary dominants)", "iii7 VI7 ii7 V7" },
        { "Jazz", "Imaj7 - VI7 - ii7 - V7", "Jazz turnaround (VI7)", "Imaj7 VI7 ii7 V7" },
        { "Jazz", "Imaj7 - #i°7 - ii7 - V7", "Jazz, passing diminished", "Imaj7 #io7 ii7 V7" },
        { "Jazz", "Rhythm changes, A section", "Jazz (I - vi - ii - V cycles)", "!=2 Imaj7 vi7 ii7 V7 iii7 VI7 ii7 V7 Imaj7 I7 IVmaj7 #ivo7 iii7 VI7 ii7 V7" },
        { "Jazz", "Rhythm changes, bridge (III7 - VI7 - II7 - V7)", "Jazz (dominant cycle)", "!III7:8 VI7:8 II7:8 V7:8" },
        { "Jazz", "iv7 - bVII7 - bIIImaj7 - bVImaj7 - iiø7 - V7 - i", "Jazz, falling cycle (minor)", "iv7 bVII7 bIIImaj7 bVImaj7 ii7b5 V7 i7:8" },
        { "Jazz", "ii7 - V7 - Imaj7 - IVmaj7 - viiø7 - III7 - vi7", "Jazz, falling cycle (major)", "ii7 V7 Imaj7 IVmaj7 vii7b5 III7 vi7:8" },
        { "Jazz", "iv7 - bVII7 - Imaj7", "Jazz backdoor ii - V", "iv7 bVII7 Imaj7:8" },
        { "Jazz", "Coltrane changes over ii - V - I", "Jazz (cycle of major thirds)", "ii7:2 bIII7:2 bVImaj7:2 VII7:2 IIImaj7:2 V7:2 Imaj7:4" },
        { "Jazz", "im7 - bVI7 - iiø7 - V7b9", "Minor jazz turnaround", "i7 bVI7 ii7b5 V7b9" },
        { "Jazz", "i - i(maj7) - i7 - i6", "Minor line cliché", "i imaj7 i7 i6" },
        { "Jazz", "I - I+ - I6 - I7", "Major line cliché", "I I+ I6 I7" },
        { "Jazz", "Imaj7 - bIIImaj7 - bVImaj7 - bIImaj7", "Jazz turnaround (all maj7)", "Imaj7 bIIImaj7 bVImaj7 bIImaj7" },
        { "Jazz", "iii7 - biii°7 - ii7 - V7", "Jazz, chromatic turnaround", "iii7 biiio7 ii7 V7" },
        { "Jazz", "ii7 - V7 - bii7 - bV7 - Imaj7", "Jazz, chromatic ii - Vs", "ii7:2 V7:2 bii7:2 bV7:2 Imaj7:8" },
        { "Jazz", "Imaj7 - IVmaj7 - iii7 - VI7 - ii7 - V7 - Imaj7 - V7", "Jazz ballad", "=2 Imaj7 IVmaj7 iii7 VI7 ii7 V7 Imaj7 V7" },
        { "Jazz", "Imaj7 - II7 - ii7 - V7", "Jazz (II7 to ii - V)", "Imaj7 II7 ii7 V7" },
        { "Jazz", "V9sus4 - V7b9 - Imaj9", "Jazz, sus dominant", "V9sus4 V7b9 Imaj9:8" },
        { "Jazz", "im7 - iv7 - iiø7 - V7alt", "Minor jazz", "i7 iv7 ii7b5 Valt" },

        // ---- Soul / R&B
        { "Soul / R&B", "Imaj9 - vi9 - ii9 - V13", "R&B ballad", "Imaj9 vi9 ii9 V13" },
        { "Soul / R&B", "ii9 - V13 - iii7 - vi9", "Neo soul loop", "ii9 V13 iii7 vi9" },
        { "Soul / R&B", "Imaj9 - IV9", "Soul two-chord vamp", "Imaj9 IV9" },
        { "Soul / R&B", "im9 - ivm9", "Minor neo soul vamp", "i9 iv9" },
        { "Soul / R&B", "ii9 - V13 - Imaj9 - VI7b9", "R&B turnaround", "ii9 V13 Imaj9 VI7b9" },
        { "Soul / R&B", "IVmaj9 - III7#9 - vi9", "Neo soul (III7 to vi)", "IVmaj9 III7#9 vi9:8" },
        { "Soul / R&B", "bVImaj7 - bVII9 - Imaj9", "Soul resolution", "bVImaj7 bVII9 Imaj9:8" },
        { "Soul / R&B", "Imaj7 - ii7 - iii7 - ii7", "Smooth soul", "Imaj7 ii7 iii7 ii7" },
        { "Soul / R&B", "ii9 - iii7 - IVmaj7 - V9sus4", "R&B climb", "ii9 iii7 IVmaj7 V9sus4" },
        { "Soul / R&B", "im9 - bVII9 - bVImaj7 - V7#9", "Minor R&B", "i9 bVII9 bVImaj7 V7#9" },
        { "Soul / R&B", "Imaj9 - I9 - IVmaj9 - ivm9", "Soul (I7 to IV, then minor iv)", "Imaj9 I9 IVmaj9 iv9" },
        { "Soul / R&B", "I6 - IV9", "Southern soul", "I6 IV9" },
        { "Soul / R&B", "iim11 - V13 - Imaj9", "Smooth R&B", "ii11 V13 Imaj9:8" },
        { "Soul / R&B", "vi9 - IVmaj9 - Imaj9 - V9sus4", "Modern R&B", "vi9 IVmaj9 Imaj9 V9sus4" },

        // ---- Gospel
        { "Gospel", "7 - 3 - 6 - 2 - 5 - 1", "Gospel (falling cycle)", "=2 vii7b5 III7b9 vi9 II9 V13 Imaj9:6" },
        { "Gospel", "I - I7/3rd - IV - #iv°7 - I/5th - VI7 - ii7 - V7", "Gospel walk-up (passing chords)", "=2 I I7_3 IV #ivo7 I_5 VI7 ii7 V7" },
        { "Gospel", "IV - #iv°7 - I/5th", "Gospel, passing diminished", "IV:2 #ivo7:2 I_5:4" },
        { "Gospel", "I - iii7 - IV - ivm6", "Gospel ballad (minor iv)", "I iii7 IV iv6" },
        { "Gospel", "ii7 - IV (V in bass) - Iadd9", "Gospel (4 over 5)", "ii7 IV_V Iadd9:8" },
        { "Gospel", "I7 - IV7 - I7 - V7", "Gospel shout", "=2 I7 IV7 I7 V7" },
        { "Gospel", "vi9 - III7#9 - vi9 - II9 - ii9 - V13 - Imaj9", "Minor gospel walk to the 1", "=2 vi9 III7#9 vi9 II9 ii9 V13 Imaj9:4" },
        { "Gospel", "III7 - VI7 - II7 - V7", "Gospel back-cycle", "III7 VI7 II7 V7" },
        { "Gospel", "IVmaj7 - ivm6 - Iadd9", "Gospel amen (minor iv)", "IVmaj7 iv6 Iadd9:8" },

        // ---- Funk
        { "Funk", "I9", "One-chord funk vamp", "I9:8" },
        { "Funk", "im7 - IV9", "Dorian funk", "i7 IV9" },
        { "Funk", "I9 - IV9", "Two-chord funk", "I9 IV9" },
        { "Funk", "I7#9", "The #9 vamp", "I7#9:8" },
        { "Funk", "im9 - bVII9", "Minor funk", "i9 bVII9" },
        { "Funk", "I13 - IV9 - I13 - bVII9", "Funk groove", "I13 IV9 I13 bVII9" },
        { "Funk", "I9 - IV9 - V7#9", "Funk turnaround", "I9:8 IV9 V7#9" },
        { "Funk", "im7 - ivm9", "Minor funk, two chords", "i7 iv9" },

        // ---- Latin / Bossa
        { "Latin / Bossa", "Imaj7 - II7 - ii7 - bII7", "Bossa nova", "Imaj7 II7 ii7 bII7" },
        { "Latin / Bossa", "im6 - iiø7 - V7b9 - im6", "Minor bossa", "i6 ii7b5 V7b9 i6" },
        { "Latin / Bossa", "Imaj9 - vi9 - ii9 - V7b9", "Bossa, extended", "Imaj9 vi9 ii9 V7b9" },
        { "Latin / Bossa", "I - IV - V - IV", "Son / salsa montuno", "=2 I IV V IV" },
        { "Latin / Bossa", "i - iv - V7 - iv", "Salsa, minor montuno", "=2 i iv V7 iv" },
        { "Latin / Bossa", "i - V7 - V7 - i", "Tango", "i V7 V7 i" },
        { "Latin / Bossa", "iv - bIII - bII - I", "Flamenco (Phrygian, ends on major)", "iv bIII bII I" },
        { "Latin / Bossa", "I - V7", "Cumbia, two chords", "I V7" },
        { "Latin / Bossa", "I6 - VI7b9 - ii7 - V7", "Samba", "I6 VI7b9 ii7 V7" },

        // ---- Reggae
        { "Reggae", "I - IV", "Reggae, two chords", "I IV" },
        { "Reggae", "i - iv", "Roots reggae, minor", "i iv" },
        { "Reggae", "i - bVII", "Roots reggae, minor two-chord", "i bVII" },
        { "Reggae", "I - vi - ii - V", "Rocksteady", "I vi ii V" },
        { "Reggae", "I - I7 - IV - V7", "Ska", "=2 I I7 IV V7" },

        // ---- Country
        { "Country", "I - I7 - IV - I - V7 - I", "Country (I7 into IV)", "I I7 IV I V7 I" },
        { "Country", "I - II7 - V7 - I", "Country (V of V)", "I II7 V7 I" },
        { "Country", "I - IV - V7 - I", "Country, three chords", "I IV V7 I" },
        { "Country", "I - VI7 - II7 - V7", "Ragtime / western swing", "I VI7 II7 V7" },
        { "Country", "I - IV - I - V - I", "Bluegrass", "I I IV IV I I V I" },
        { "Country", "I - I/3rd - IV - V", "Country ballad, walk-up", "I I_3 IV V" },
        { "Country", "I - I7 - IV - ivm - I - V7", "Honky-tonk", "I I7 IV iv I V7 I I" },
        { "Country", "I - V - IV - I", "Country / americana", "I V IV I" },

        // ---- Folk
        { "Folk", "i - bVII - i - IV", "Dorian folk", "i bVII i IV" },
        { "Folk", "i - bIII - bVII - i", "Minor folk ballad", "i bIII bVII i" },
        { "Folk", "I - ii - IV - I", "Folk", "I ii IV I" },
        { "Folk", "i - bVII - bVI - v", "Minor folk (natural minor)", "i bVII bVI v" },
        { "Folk", "I - vi - IV - I", "Lullaby / folk", "I vi IV I" },
        { "Folk", "i - iv - i - V", "Old minor (harmonic)", "i iv i V" },
        { "Folk", "I - Imaj7 - I7 - IV", "Folk, falling inner line", "I Imaj7 I7 IV" },
        { "Folk", "Iadd9 - IVadd9 - vi7 - Vsus4", "Open-string folk", "Iadd9 IVadd9 vi7 Vsus4" },

        // ---- Classical
        { "Classical", "I - IV - vii° - iii - vi - ii - V - I", "Baroque circle of fifths", "=2 I IV viio iii vi ii V I" },
        { "Classical", "i - iv - bVII - bIII - bVI - ii° - V - i", "Baroque circle of fifths (minor)", "=2 i iv bVII bIII bVI iio V i" },
        { "Classical", "i - v/3rd - iv/3rd - V", "Lament (falling bass)", "i v_3 iv_3 V" },
        { "Classical", "i - V - i - bVII - bIII - bVII - i - V", "Folia (Baroque)", "=2 i V i bVII bIII bVII i V" },
        { "Classical", "I7 - IV - II7 - V", "Monte (rising sequence)", "I7 IV II7 V" },
        { "Classical", "VI7 - ii - V7 - I", "Fonte (falling sequence)", "VI7 ii V7 I" },
        { "Classical", "I - V/3rd - vi - iii/3rd - IV - I/3rd - IV - V", "Canon, walking bass", "=2 I V_3 vi iii_3 IV I_3 IV V" },
        { "Classical", "i - bII/3rd - V7 - i", "Neapolitan cadence", "i bII_3 V7 i" },
        { "Classical", "i - iv - bVI7 - V", "Augmented sixth to V", "i iv bVI7 V" },
        { "Classical", "i - iv - V - I", "Picardy third", "i iv V I" },
        { "Classical", "I - IV (I in bass) - V7 (I in bass) - I", "Tonic pedal", "I IV_I V7_I I" },
        { "Classical", "I - V7 - V7 - I", "Waltz / march", "I V7 V7 I" },

        // ---- Film / Epic
        { "Film / Epic", "I - II", "Lydian wonder", "I:8 II:8" },
        { "Film / Epic", "Imaj7#11 - II (I in bass)", "Lydian pedal", "Imaj7#11:8 II_I:8" },
        { "Film / Epic", "i - iv - bVI - bVII", "Epic minor", "i iv bVI bVII" },
        { "Film / Epic", "I - bVI - I - bIII", "Chromatic mediants (fantasy)", "I bVI I bIII" },
        { "Film / Epic", "I - III - vi - IV", "Bittersweet (III major)", "I III vi IV" },
        { "Film / Epic", "i - bvi", "Dark magic (minor mediant)", "i:8 bvi:8" },
        { "Film / Epic", "i - bVI - bIII - V", "Trailer (minor with a major V)", "i bVI bIII V" },
        { "Film / Epic", "Iadd9 - V/3rd - vi7 - IVmaj7", "Cinematic piano", "Iadd9 V_3 vi7 IVmaj7" },
        { "Film / Epic", "i - bVI - bVII - i - bVI - bVII - V", "Trailer build", "=2 i bVI bVII i bVI bVII V:4" },
        { "Film / Epic", "I - iv - I - iv", "Bittersweet minor iv", "I iv I iv" },
        { "Film / Epic", "bVI - bVII - I", "Heroic cadence", "bVI bVII I:8" },

        // ---- Lo-fi / Chill
        { "Lo-fi / Chill", "Imaj9 - IVmaj9", "Lo-fi two-chord", "Imaj9 IVmaj9" },
        { "Lo-fi / Chill", "im9 - bVImaj7 - ivm9 - V7b9", "Lo-fi minor", "i9 bVImaj7 iv9 V7b9" },
        { "Lo-fi / Chill", "IVmaj7 - ivm6 - iii7 - vi7", "Lo-fi (minor iv)", "IVmaj7 iv6 iii7 vi7" },
        { "Lo-fi / Chill", "ii9 - V9 - iii7 - vi9", "Lo-fi jazz", "ii9 V9 iii7 vi9" },
        { "Lo-fi / Chill", "Imaj9 - iii7 - IVmaj9 - ivm6", "Lo-fi, soft", "Imaj9 iii7 IVmaj9 iv6" },
        { "Lo-fi / Chill", "im9 - bVImaj9 - bIIImaj7 - bVII9", "Lo-fi minor four", "i9 bVImaj9 bIIImaj7 bVII9" },
        { "Lo-fi / Chill", "IVmaj9 - V9sus4 - iii7 - vi9", "Chill (royal road, extended)", "IVmaj9 V9sus4 iii7 vi9" },
        { "Lo-fi / Chill", "Imaj9 - bVIImaj9", "Lo-fi drift", "Imaj9 bVIImaj9" },
        { "Lo-fi / Chill", "ii9 - bII7 - Imaj9 - VI7b9", "Lo-fi (tritone sub)", "ii9 bII7 Imaj9 VI7b9" },
        { "Lo-fi / Chill", "iii7 - vi9 - ii9 - Imaj9", "Chill, falling fifths", "iii7 vi9 ii9 Imaj9" },

        // ---- EDM
        { "EDM", "vi7 - IVmaj7 - Iadd9 - Vsus4", "EDM anthem", "vi7 IVmaj7 Iadd9 Vsus4" },
        { "EDM", "i - bIII - bVII - bVI", "Trance", "i bIII bVII bVI" },
        { "EDM", "IVadd9 - Vsus4 - vi7 - I/3rd", "Festival build", "IVadd9 Vsus4 vi7 I_3" },
        { "EDM", "i - bVI - bVII - v", "Trance, minor v", "i bVI bVII v" },
        { "EDM", "im9 - ivm9 - bVImaj9 - vm9", "Deep house (m9 stabs)", "i9 iv9 bVImaj9 v9" },
        { "EDM", "IVmaj9 - V9sus4 - vi9 - Iadd9/3rd", "Future bass", "IVmaj9 V9sus4 vi9 Iadd9_3" },
        { "EDM", "i - bVI - bVII - i", "Big room", "i bVI bVII i" },

        // ---- Ambient (long chords)
        { "Ambient", "Imaj9 - IVmaj7#11", "Ambient drift", "Imaj9:8 IVmaj7#11:8" },
        { "Ambient", "Isus2 - IVsus2", "Ambient, open", "Isus2:8 IVsus2:8" },
        { "Ambient", "im9 - bVImaj9", "Ambient, dark", "i9:8 bVImaj9:8" },
        { "Ambient", "Imaj7 - iii7", "Ambient float", "Imaj7:8 iii7:8" },
        { "Ambient", "Iadd9 - vi9 - IVmaj9 - Isus2", "Ambient, slow", "Iadd9:8 vi9:8 IVmaj9:8 Isus2:8" },
        { "Ambient", "im(add9) - bVIIadd9 - bVIadd9 - im(add9)", "Ambient, minor", "iadd9:8 bVIIadd9:8 bVIadd9:8 iadd9:8" },

        // ---- Modal
        { "Modal", "i - IV", "Dorian vamp", "i IV" },
        { "Modal", "im7 - iim7 - bIIImaj7 - iim7", "Dorian climb", "i7 ii7 bIIImaj7 ii7" },
        { "Modal", "I - bVII", "Mixolydian vamp", "I bVII" },
        { "Modal", "I - v - bVII - IV", "Mixolydian", "I v bVII IV" },
        { "Modal", "i - bII", "Phrygian vamp", "i bII" },
        { "Modal", "i - bII - bvii - i", "Phrygian", "i bII bvii i" },
        { "Modal", "I - II - vii - I", "Lydian", "I II vii I" },
        { "Modal", "I - bII", "Phrygian dominant", "I bII" },
        { "Modal", "i - bVII - IV - i", "Dorian", "i bVII IV i" },
        { "Modal", "I - IV - bVII - IV", "Mixolydian rock", "I IV bVII IV" },
        { "Modal", "im7 - bii7 (a half step up) - im7", "Modal jazz", "i7:8 i7:8 bii7:8 i7:8" },
        { "Modal", "i - V - i - bVI", "Harmonic minor", "i V i bVI" },

        // ---- Cadences
        { "Cadences", "IV - V7 - I", "Perfect cadence", "IV V7 I:8" },
        { "Cadences", "ii - V - I (triads)", "Cadence (triads)", "ii V I:8" },
        { "Cadences", "IV - I", "Plagal (amen) cadence", "IV I" },
        { "Cadences", "IV - ivm - I", "Minor plagal cadence", "IV iv I:8" },
        { "Cadences", "IV - V - vi", "Deceptive cadence", "IV V vi:8" },
        { "Cadences", "IV - I/5th - V7 - I", "Cadential 6-4", "IV I_5 V7 I" },
        { "Cadences", "I - ii - V", "Half cadence", "I ii V:8" },
        { "Cadences", "IV - bVII7 - I", "Backdoor cadence", "IV bVII7 I:8" },
        { "Cadences", "iv - V7 - i", "Minor perfect cadence", "iv V7 i:8" },
        { "Cadences", "bVI - bVII - i", "Aeolian cadence", "bVI bVII i:8" },
        { "Cadences", "i - iv/3rd - V", "Phrygian half cadence", "i iv_3 V:8" },
    };
    return e;
}

// texts that did not parse (the tests check this is empty)
inline std::vector<std::string>& parseErrors() { static std::vector<std::string> e; return e; }
} // namespace detail

inline const std::vector<Progression>& progressions()
{
    static const std::vector<Progression> all = []
    {
        std::vector<Progression> out;
        for (const auto& e : detail::entries())
        {
            Progression p;
            p.name = e.name;
            p.style = e.style;
            p.group = e.group;
            std::string text = e.chords;
            if (! text.empty() && text[0] == '!') { p.form = true; text.erase (0, 1); }
            double beats = 4.0;
            size_t i = 0;
            while (i < text.size())
            {
                while (i < text.size() && text[i] == ' ') ++i;
                size_t j = i;
                while (j < text.size() && text[j] != ' ') ++j;
                if (j == i) break;
                const std::string tok = text.substr (i, j - i);
                i = j;
                if (tok[0] == '=') { beats = std::atof (tok.c_str() + 1); continue; }
                Step s;
                if (detail::parseStep (tok, beats, s, p.minor)) p.steps.push_back (s);
                else detail::parseErrors().push_back (p.name + ": " + tok);
            }
            if (p.steps.empty()) p.steps.push_back ({ 0, "", 4.0, -1 });
            out.push_back (p);
        }
        return out;
    }();
    return all;
}

// ---------------------------------------------------------------- rhythms
enum Rhythm { Held = 0, Quarters, Eighths, Arpeggio, Ballad, PopPush, Skank, Bossa, Shuffle, kNumRhythms };
inline const char* kRhythmNames[kNumRhythms] { "Held chords", "Quarter notes", "Eighth notes", "Arpeggio", "Ballad (bass, then chord)",
                                               "Pop eighths (pushed)", "Reggae skank", "Bossa nova", "Gospel shuffle" };

struct Note { double beat, length; int note; float velocity; };   // beats from the start

struct Chord { std::string name; double beat, beats; int root; int pc; };   // root = MIDI note of the bass, pc = the chord's root

// the chords of a progression in a key (tonic pitch class 0..11); lengthScale 0.5 = twice as fast, 2 = twice as slow
inline std::vector<Chord> chordsOf (const Progression& p, int tonic, double lengthScale = 1.0)
{
    std::vector<Chord> out;
    double beat = 0;
    for (const auto& s : p.steps)
    {
        const int pc = (tonic + s.degree) % 12;
        const int bassPc = s.bass >= 0 ? (tonic + s.bass) % 12 : pc;
        Chord c;
        c.name = std::string (kNoteNames[pc]) + quality (s.quality).suffix;
        if (bassPc != pc) c.name += std::string ("/") + kNoteNames[bassPc];
        c.beat = beat;
        c.beats = s.beats * lengthScale;
        c.pc = pc;
        c.root = 36 + bassPc;
        if (c.root < 40) c.root += 12;   // the bass from E2 to D#3
        beat += c.beats;
        out.push_back (c);
    }
    return out;
}

// ---------------------------------------------------------------- voicing
// The upper notes (between E3 and G5) of each chord. Each chord's candidate voicings (which notes to keep, which
// octave) are scored on their own (spacing, no low clusters, register) and the whole progression is chosen at
// once (dynamic programming) so the voices move least, the top voice most of all, and the loop joins up.
constexpr int kVoiceLow = 52, kVoiceHigh = 79;

namespace detail
{
struct Voicing { std::vector<int> notes; double cost; };

// how bad it sounds to go from voicing a to voicing b
inline double moveCost (const std::vector<int>& a, const std::vector<int>& b)
{
    if (a.empty() || b.empty()) return 0;
    double c = 0;
    int worst = 0;
    if (a.size() == b.size())
        for (size_t k = 0; k < a.size(); ++k) { const int d = std::abs (a[k] - b[k]); c += d; worst = std::max (worst, d); }
    else
    {
        // each voice to the nearest voice of the other chord, both ways
        for (int x : b) { int d = 99; for (int y : a) d = std::min (d, std::abs (x - y)); c += 0.5 * d; worst = std::max (worst, d); }
        for (int y : a) { int d = 99; for (int x : b) d = std::min (d, std::abs (x - y)); c += 0.5 * d; }
        c += 1.0;
    }
    const int top = std::abs (a.back() - b.back());
    c += 0.6 * top + (top > 4 ? 1.5 * (top - 4) : 0.0) + (top > 7 ? 3.0 * (top - 7) : 0.0);
    if (worst > 5) c += 1.5 * (worst - 5);
    return c;
}

// the cost of one voicing on its own (notes sorted), or < 0 when it is not allowed
inline double spacingCost (const std::vector<int>& v, int bass)
{
    const int gap = v.front() - bass;
    if (gap < 3 || v.back() - v.front() > 22) return -1;
    double c = 0;
    if (gap < 5) c += 3.0;
    else if (gap < 7) c += 1.0;
    if (gap > 19) c += 0.5 * (gap - 19);
    for (size_t k = 1; k < v.size(); ++k)
    {
        const int a = v[k - 1], d = v[k] - a;
        if (d > 12) return -1;
        if (d <= 2 && a < 55) return -1;                       // seconds low down are mud
        if (d == 1) c += a < 64 ? 4.0 : 1.5;
        else if (d == 2 && a < 60) c += 1.5;
        if (a < 60 && d <= 3) c += 0.8;                       // close low notes: spread them (drop voicings)
        if (k > 1 && d > 9) c += 0.7 * (d - 9);               // holes between the upper voices
    }
    if (v.back() < 62) c += 0.8 * (62 - v.back());
    if (v.back() > 76) c += 0.8 * (v.back() - 76);
    double centre = 0;
    for (int x : v) centre += x;
    centre /= (double) v.size();
    c += 0.25 * std::max (0.0, std::abs (centre - 64.0) - 3.0);
    return c;
}

// every reasonable voicing of one chord above its bass, cheapest first, at most `keep`
inline std::vector<Voicing> candidates (int rootPc, const Quality& q, int bass, size_t keep)
{
    const bool slash = bass % 12 != rootPc;
    std::vector<int> must, opt, optIv;
    for (size_t k = 0; k < q.notes.size(); ++k)
    {
        const int pc = (rootPc + q.notes[k]) % 12;
        if (q.must[k] || (slash && q.notes[k] == 0)) must.push_back (pc);
        else { opt.push_back (pc); optIv.push_back (q.notes[k]); }
    }
    const bool hasFifth = std::find (q.notes.begin(), q.notes.end(), 7) != q.notes.end();
    const int fifthPc = (rootPc + 7) % 12;
    std::vector<Voicing> out;
    std::set<std::vector<int>> seen;
    for (int mask = 0; mask < (1 << opt.size()); ++mask)
    {
        std::vector<int> tones = must;
        double leftOut = 0;
        for (size_t k = 0; k < opt.size(); ++k)
            if (mask & (1 << k)) tones.push_back (opt[k]);
            else leftOut += optIv[k] == 0 ? 0.8 : optIv[k] == 7 ? 0.3 : 0.6;
        if (tones.size() > 5) continue;
        // the sets of pitch classes to voice: as they are, or with the root / 5th doubled (any note of a power chord)
        std::vector<std::pair<std::vector<int>, double>> sets;
        if (tones.size() >= 3) sets.push_back ({ tones, tones.size() == 3 && q.notes.size() > 3 ? 1.5 : tones.size() == 3 ? 0.6 : tones.size() == 5 ? 0.8 : 0.0 });
        if (tones.size() <= 3)
            for (int t : tones)
                if (q.notes.size() < 3 || t == rootPc || (hasFifth && t == fifthPc))
                {
                    auto d = tones;
                    d.push_back (t);
                    if (d.size() >= 3) sets.push_back ({ d, t == rootPc ? 0.4 : 0.6 });
                }
        for (const auto& [pcs, extra] : sets)
        {
            const size_t n = pcs.size();
            std::vector<int> pick (n);
            // every octave for every note: the first note of each pitch class at or above kVoiceLow, then up
            std::vector<int> idx (n, 0);
            std::vector<std::vector<int>> opts (n);
            for (size_t k = 0; k < n; ++k)
                for (int x = kVoiceLow; x <= kVoiceHigh; ++x)
                    if (x % 12 == pcs[k]) opts[k].push_back (x);
            while (true)
            {
                for (size_t k = 0; k < n; ++k) pick[k] = opts[k][(size_t) idx[k]];
                auto v = pick;
                std::sort (v.begin(), v.end());
                if (std::adjacent_find (v.begin(), v.end()) == v.end() && seen.insert (v).second)
                {
                    const double c = spacingCost (v, bass);
                    if (c >= 0) out.push_back ({ v, c + extra + leftOut });
                }
                size_t k = 0;
                while (k < n && ++idx[k] >= (int) opts[k].size()) idx[k++] = 0;
                if (k == n) break;
            }
        }
    }
    std::stable_sort (out.begin(), out.end(), [] (const Voicing& a, const Voicing& b) { return a.cost < b.cost; });
    if (out.size() > keep) out.resize (keep);
    return out;
}
} // namespace detail

inline std::vector<std::vector<int>> voicings (const Progression& p, int tonic)
{
    const size_t n = p.steps.size();
    std::vector<std::vector<detail::Voicing>> cand (n);
    std::map<std::tuple<int, std::string, int>, size_t> same;   // a chord that comes again has the same candidates
    const auto chords = chordsOf (p, tonic);
    for (size_t i = 0; i < n; ++i)
    {
        const auto key = std::make_tuple (chords[i].pc, p.steps[i].quality, chords[i].root);
        if (auto it = same.find (key); it != same.end()) { cand[i] = cand[it->second]; continue; }
        same[key] = i;
        cand[i] = detail::candidates (chords[i].pc, quality (p.steps[i].quality), chords[i].root, 40);
        if (cand[i].empty())   // can't happen with the qualities above; a plain close triad just in case
            cand[i].push_back ({ { 60 + chords[i].pc, 64 + chords[i].pc, 67 + chords[i].pc }, 0.0 });
    }
    // for each of the first chord's best few voicings: the cheapest path, including the way back to the start
    double bestTotal = 1e18;
    std::vector<size_t> bestPath;
    const size_t starts = std::min<size_t> (6, cand[0].size());
    for (size_t s = 0; s < starts; ++s)
    {
        std::vector<std::vector<double>> cost (n);
        std::vector<std::vector<size_t>> from (n);
        cost[0].assign (cand[0].size(), 1e18);
        cost[0][s] = cand[0][s].cost;
        for (size_t i = 1; i < n; ++i)
        {
            cost[i].assign (cand[i].size(), 1e18);
            from[i].assign (cand[i].size(), 0);
            for (size_t b = 0; b < cand[i].size(); ++b)
                for (size_t a = 0; a < cand[i - 1].size(); ++a)
                {
                    if (cost[i - 1][a] >= 1e17) continue;
                    const double c = cost[i - 1][a] + detail::moveCost (cand[i - 1][a].notes, cand[i][b].notes);
                    if (c < cost[i][b]) { cost[i][b] = c; from[i][b] = a; }
                }
            for (size_t b = 0; b < cand[i].size(); ++b) cost[i][b] += cand[i][b].cost;
        }
        for (size_t b = 0; b < cand[n - 1].size(); ++b)
        {
            const double total = cost[n - 1][b] + (n > 1 ? 0.5 * detail::moveCost (cand[n - 1][b].notes, cand[0][s].notes) : 0.0);
            if (total < bestTotal)
            {
                bestTotal = total;
                bestPath.assign (n, 0);
                bestPath[n - 1] = b;
                for (size_t i = n - 1; i > 0; --i) bestPath[i - 1] = from[i][bestPath[i]];
            }
        }
    }
    std::vector<std::vector<int>> out;
    for (size_t i = 0; i < n; ++i) out.push_back (cand[i][bestPath[i]].notes);
    return out;
}

// the notes of the whole progression in a rhythm (4/4)
inline std::vector<Note> notesOf (const Progression& p, int tonic, Rhythm rhythm, double lengthScale = 1.0)
{
    const auto chords = chordsOf (p, tonic, lengthScale);
    const auto voices = voicings (p, tonic);
    const double total = chords.empty() ? 0.0 : chords.back().beat + chords.back().beats;
    std::vector<Note> out;
    const size_t count = chords.size();
    for (size_t i = 0; i < count; ++i)
    {
        const auto& c = chords[i];
        const auto& v = voices[i];
        const double end = c.beat + c.beats;
        auto chordAt = [&out] (const std::vector<int>& vv, double b, double len, float vel)
        {
            for (int x : vv) out.push_back ({ b, len, x, vel });
        };
        // hits at positions of a repeating cycle (in beats from the song's start) that fall in this chord
        auto onGrid = [&] (std::initializer_list<double> pos, double cycle, auto&& fn)
        {
            for (double bar = std::floor (c.beat / cycle) * cycle; bar < end - 1e-9; bar += cycle)
                for (double q : pos)
                {
                    const double b = bar + q;
                    if (b >= c.beat - 1e-9 && b < end - 1e-9) fn (b, q);
                }
        };
        auto clampLen = [total] (double b, double len) { return std::min (len, total - b); };
        auto inChord = [end] (double b, double len) { return std::min (len, end - b); };
        // the chord root's 5th in the bass register (for bass lines that move)
        const int fifth = 36 + (c.pc + 7) % 12;   // C2..B2: never up among the chord notes
        switch (rhythm)
        {
            case Held:
                out.push_back ({ c.beat, c.beats * 0.98, c.root, 0.72f });
                chordAt (v, c.beat, c.beats * 0.98, 0.62f);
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
                    chordAt (v, b, step * 0.8, (one ? 0.7f : down ? 0.6f : 0.5f));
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
                    if (b + 1.0 < end - 1e-9) chordAt (v, b + 1.0, std::min (1.0, end - b - 1.0) * 0.95, 0.56f);
                }
                break;
            case PopPush:
            {
                // eighths, and each change comes an eighth early (on the "and" of the beat before), held over the bar line
                const bool pushed = i > 0 && chords[i - 1].beats >= 1.0 && c.beats >= 1.0;
                const bool pushNext = count > 1 && c.beats >= 1.0 && chords[(i + 1) % count].beats >= 1.0;
                const auto& next = chords[(i + 1) % count];
                for (double b = c.beat; b < end - 1e-9; b += 0.5)
                {
                    const bool first = b < c.beat + 1e-9, last = b + 0.5 > end - 1e-9;
                    const bool down = std::fmod (b, 1.0) < 1e-9;
                    if (last && pushNext)
                    {
                        out.push_back ({ b, clampLen (b, 0.95), next.root, 0.74f });
                        chordAt (voices[(i + 1) % count], b, clampLen (b, 0.9), 0.66f);
                        continue;
                    }
                    if (first && pushed) continue;   // already sounding from the push
                    if (down) out.push_back ({ b, 0.45, c.root, std::fmod (b, 4.0) < 1e-9 ? 0.76f : 0.64f });
                    chordAt (v, b, 0.4, down ? 0.58f : 0.48f);
                }
                break;
            }
            case Skank:
                // the bass on 1 and the "and" of 2, short chord stabs on 2 and 4
                onGrid ({ 0.0, 2.5 }, 4.0, [&] (double b, double q) { out.push_back ({ b, inChord (b, fcmp::isZero (q) ? 1.4 : 0.9), fcmp::isZero (q) ? c.root : fifth, fcmp::isZero (q) ? 0.76f : 0.64f }); });
                onGrid ({ 1.0, 3.0 }, 4.0, [&] (double b, double) { chordAt (v, b, inChord (b, 0.28), 0.64f); });
                if (std::fmod (c.beat, 4.0) > 1e-9 && fcmp::differs (std::fmod (c.beat, 4.0), 2.5))
                    out.push_back ({ c.beat, inChord (c.beat, 0.45), c.root, 0.7f });   // a change between the bass notes
                break;
            case Bossa:
                // the bass on 1 and 3 (root, then 5th), the chord in the two-bar bossa pattern
                onGrid ({ 0.0, 2.0 }, 4.0, [&] (double b, double q) { out.push_back ({ b, inChord (b, 1.4), fcmp::isZero (q) ? c.root : fifth, fcmp::isZero (q) ? 0.72f : 0.62f }); });
                onGrid ({ 1.5, 3.5 }, 4.0, [&] (double b, double q) { out.push_back ({ b, inChord (b, 0.45), fcmp::same (q, 1.5) ? fifth : c.root, 0.5f }); });
                onGrid ({ 0.0, 1.5, 3.0, 5.0, 6.5 }, 8.0, [&] (double b, double) { chordAt (v, b, inChord (b, std::min (0.7, end - b)), 0.56f); });
                if (std::fmod (c.beat, 2.0) > 1e-9)
                    out.push_back ({ c.beat, inChord (c.beat, 0.45), c.root, 0.66f });
                break;
            case Shuffle:
                // triplet swing: the bass on 1 and 3 with pickups, chords on every beat (backbeat loudest) and the swung "and"
                onGrid ({ 0.0, 2.0 }, 4.0, [&] (double b, double) { out.push_back ({ b, inChord (b, 0.9), c.root, 0.74f }); });
                onGrid ({ 5.0 / 3.0, 11.0 / 3.0 }, 4.0, [&] (double b, double) { out.push_back ({ b, inChord (b, 0.3), c.root, 0.5f }); });
                onGrid ({ 0.0, 1.0, 2.0, 3.0 }, 4.0, [&] (double b, double q)
                        { chordAt (v, b, inChord (b, 0.55), (fcmp::same (q, 1.0) || fcmp::same (q, 3.0)) ? 0.68f : 0.55f); });
                onGrid ({ 2.0 / 3.0, 5.0 / 3.0, 8.0 / 3.0, 11.0 / 3.0 }, 4.0, [&] (double b, double) { chordAt (v, b, inChord (b, 0.28), 0.42f); });
                if (std::fmod (c.beat, 2.0) > 1e-9)
                    out.push_back ({ c.beat, inChord (c.beat, 0.6), c.root, 0.7f });
                break;
            case kNumRhythms:
            default: break;
        }
    }
    std::sort (out.begin(), out.end(), [] (const Note& a, const Note& b) { return a.beat < b.beat || (fcmp::same (a.beat, b.beat) && a.note < b.note); });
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
                      { return a.time < b.time || (fcmp::same (a.time, b.time) && a.velocity < b.velocity); });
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
