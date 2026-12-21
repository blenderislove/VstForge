# SynthForge: everyday instruments, generated live (VST3 / AU / LV2)

A MIDI instrument with the sounds you reach for every day, like the instrument browser in GarageBand:
piano, organ, strings, choir, bass and pads, and more in later packs. Nothing is sampled. Every note is synthesised,
so the plugin stays a few MB and every sound can be shaped with a handful of knobs.

![SynthForge: the sound library on the left, the Rock Organ's knobs and a chord on the keyboard](../docs/screenshots/synthforge.jpg)

The look matches VoxChain and MasterForge. Put a picture in [`art/`](art) and rebuild to have it behind the panels.

## How it is organised

- **Instrument models**: the engine code that makes one family of sounds (Piano, Organ, Strings, Choir, Bass, Pad).
- **Packs**: groups of ready-made sounds (presets) built on those models. Pick a sound with the menu or the
  `<` `>` arrows. Each sound sets the model and its knobs.
- **Six knobs per model** with names that change with the instrument (Hardness on the piano, Drawbars on the
  organ), plus Attack, Release, Space (reverb) and Volume, which every sound has.

## Pack 1: Essentials (this release)

| Instrument | Sounds |
|---|---|
| Piano | Grand Piano, Bright Pop Piano, Soft Felt Piano, Honky-Tonk |
| Organ | Rock Organ, Jazz Organ, Gospel Full, Church Flutes |
| Strings | String Ensemble, Slow Strings, Chamber Strings, Synth Strings |
| Choir | Choir Aahs, Choir Oohs, Dark Choir, Airy Voices |

## Pack 2: Bass & Pads

| Instrument | Sounds |
|---|---|
| Bass | Finger Bass, Pick Bass, Sub Bass, Synth Bass, Acid Slide, Growl Bass |
| Pad | Warm Pad, Glass Pad, Slow Sweep, Dark Drone, Airy Pad |

**Glide** on the bass: above 0 it plays one note at a time. Play a new key while holding one and it slides there;
let go and it slides back to the key still held (Acid Slide and Growl Bass use it).

## CHORDS: chord progressions

Press **CHORDS** for about 240 progressions in 20 styles (pop, rock, jazz, soul, gospel, blues, film...). Pick a key and
a rhythm, press **Play** (in time with the song), or drag the MIDI onto a track; the chords come with smooth voicings
that move as little as possible from one chord to the next.

![CHORDS panel](../docs/screenshots/synthforge-chords.jpg)

## Your Samples (your own recordings)

Pick **Your Samples** in the library, then **Load samples...** on the instrument plate and choose a folder of audio
files (WAV, AIFF, FLAC, OGG, MP3) or one file. No setup file is needed:

- a **note name** in each file name says which key it was recorded at: `Aah_C4.wav`, `choir F#3 soft.wav`
  (middle C = C4 = MIDI 60), or a MIDI number (`aah_60.wav`); a file without one sits at C4;
- each sample plays the keys halfway to its neighbours, re-pitched;
- several files at the **same note** become soft and loud layers, ordered by how loud they are;
- **loop points** stored in a WAV are used; otherwise **Loop** loops the middle of each sample with a crossfade, so
  long notes keep sounding (Loop at 0 = play the sample once).

Knobs: Tone, Loop, Start (skip a breath or slow start), Ensemble (two extra copies, slightly out of tune and time:
one voice becomes a small section), Vibrato, Width. The set is levelled when it loads. The project remembers the
folder, not the audio: keep the files where they are (if they move, the screen says it can't find them).
"Your Samples: Choir" is a starting point for choir recordings (ensemble, vibrato, slower attack).

### The knobs of each instrument
| Instrument | Knobs |
|---|---|
| Piano | Hardness (felt to hard hammer: brighter, and more so the harder you play), Tone (lid closed to open), Decay, Detune (in tune to honky-tonk), Hammer (the knock of the hammer and the damper's thud), Width (low notes left, high right). One to three strings a key, stretched partials, a quick first decay then a long ring; the top keys have no dampers |
| Organ | Low / Body / Top (drawbar groups), Percussion, Drive, Rotor (off, slow, fast above 60 %) |
| Strings | Brightness, Ensemble (section spread), Vibrato, Bow noise, Octave (cellos underneath), Width |
| Choir | Vowel (Ooh > Oh > Aah > Eh > Ee), Breath, Ensemble, Vibrato, Brightness, Width. Six singers a note, each with its own voice (vocal cords + the vowel shaped by real bass/tenor/alto/soprano formants, by the note), coming in a little early or late, swelling in, sliding into the pitch, with its own drift and late vibrato |
| Bass | Tone, Envelope (finger-played to synth squelch), Decay, Sub (an octave below), Drive, Glide |
| Pad | Brightness, Motion (slow drifting of tone and pulse width), Detune, Air (breathy noise), Sweep (the filter opens slowly after each note), Width |

MIDI: velocity, sustain pedal (CC64), mod wheel (CC1: vibrato / rotor speed / opens the bass filter / more pad
motion), pitch bend (±2 semitones).

## Roadmap (one pack at a time)

| Step | Pack | Models it adds |
|---|---|---|
| 1 | Essentials | Piano, Organ, Strings, Choir |
| 2 | Keys & Mallets | Electric Piano (tine / reed), Clav, Vibraphone, Marimba, Celesta |
| 3 | Bass & Plucks | Upright / electric bass, nylon and steel guitar, harp |
| 4 | Brass & Winds | Brass section, solo trumpet, sax, flute |
| 2b | Bass & Pads (done) | Bass (electric to synth, glide), Pad |
| 5 | Synths | Leads, arps, more pads and basses |

Rules for later packs: append new models and parameters at the end only (saved sessions store model numbers),
and level-match every new sound to the existing ones (`tests/run.sh` checks it).

## Build
Built with the other plugins from the top folder (see the main README), or only this one:
```
cmake -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_VOXCHAIN=OFF -DBUILD_PERCFORGE=OFF -DBUILD_PEDALFORGE=OFF
cmake --build build -j$(nproc)
```

## Engine tests (no JUCE needed)
```
SynthForge/tests/run.sh            # every instrument + every sound's loudness
SynthForge/tests/run.sh --render   # also writes a demo of each sound to SynthForge/tests/renders
```

## Duck from the kick
SynthForge has a second input, **Kick (duck)**. Send your kick track to it (REAPER: a send from the kick track to
SynthForge's channels 3/4) and turn up **DUCK** on the Sound plate: every kick pushes the sound down for a moment
(fast down, back up in about 0.1 s; up to -15 dB at 100 %), so kick and bass don't fight. 0 % = off. Not in the AU and
AAX builds.
