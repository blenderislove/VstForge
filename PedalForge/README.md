# PedalForge: modulation + time pedals (VST3 / LV2)

The pedals an amp capture (NAM) or a cab IR can't do: anything that moves, repeats or reacts.
**Zero latency**, so you can put as many instances as you like before, after and between
your TONE3000 / NAM / IR plugins.

## The pedals
| Pedal | What it is | Usually goes |
|---|---|---|
| Noise Gate | threshold, release, range (hysteresis + hold built in) | first, before the amp |
| **Wah** | Cry Baby / Vox / Wide voicings; **Pedal** (rock it), **Auto** (LFO) or **Envelope** mode | before the amp |
| Auto Swell | fades every new note in (violin swells) | before the amp |
| Envelope Filter | auto-wah, low-pass or band-pass, sweeps up or down | before the amp |
| **FX Loop** | hosts your amp plugin (TONE3000 etc.) inside the chain; send, return, mix, phase | where the amp goes |
| **Harmonizer** | tracks the note you play and adds 2 voices that stay in key, each with its own level and pan | either side (clean signal tracks best) |
| **Bass** | your guitar as a bass, an octave or two down, with a sine Sub, Tone, Squash (compressor) and the guitar blended in; single notes or the lowest string of a strum | first, before the amp (clean signal tracks best) |
| Uni-Vibe | lamp + photocells driving 4 staggered phase stages; chorus or vibrato | before a driven amp |
| Phaser | 4/6/8/12 stages, feedback, stereo spread | before the amp |
| Flanger | manual, through-to-jet feedback (+/-), stereo | either side |
| Chorus | BBD-style, 1-3 voices, tone, stereo width (100% mix = vibrato) | either side |
| Tremolo | sine, triangle, square, harmonic (Brownface), opto; tempo sync; stereo/auto-pan | after (or before) |
| Rotary | Leslie: horn + drum rotors with their own speed-up/slow-down, Doppler, mic spread, drive | after the amp |
| **Delay** | 8 types: **Digital, Analog, Tape, Reverse, Lo-Fi, Crystal** (repeats climb an octave), **Multi-Tap**, **Cloud** (smeared echoes); stereo modes; ducking; tempo sync | after the amp |
| **Reverb** | 13 types: **Spring, Plate, Room, Chamber, Hall, Cathedral, Shimmer, Gated, Reverse, Bloom, Cloud, Swell, Chorale**; studio-style engine (see below) | last |
| **Slicer** | chops the sound to a rhythm: 16 patterns (trance gates, gallops, off-beats, 3-3-2, build-up...), 1/4 to 1/32 and triplets, length, smoothness, swing, ping-pong | after the amp |
| **Step Filter** | a filter that jumps (or glides) to a new cutoff every step: 12 patterns (acid, wobble, funk, stairs...), low-pass / band-pass / high-pass, resonance, drive | either side |
| **Arpeggiator** | turns what you play into an arpeggio in time: chord shapes (major, minor, power, octaves, sus4, 7ths) or **In key** (follows your note in the key and scale), up / down / up-down / random / bounce, 1-3 octaves, glide | before the amp |

### Rhythm pedals: Slicer, Step Filter, Arpeggiator
They play in time with your song: while REAPER plays they lock to its beat and tempo (the steps land on the
grid), when it is stopped they keep their own time at the project tempo. The Rate is the length of one step;
each pattern is 16 steps.
- **Slicer:** Depth (how far the gaps close), Length (how much of each step sounds), Smooth (soft or choppy),
  Swing (every second step later), Ping-Pong (steps alternate left and right).
- **Step Filter:** each step sets the cutoff between Low and High; Glide slides between steps.
- **Arpeggiator:** the whole sound is pitch-shifted to the next note of the chord each step, so single notes and
  chords both work. With **In key: triad / 7th** it follows the note you play and picks the 3rd, 5th (and 7th)
  of that note in the Key and Scale, like the Harmonizer. Dry sets how much of your guitar stays underneath.

### Wah with an expression pedal
The Wah's **Pedal** knob is a normal plugin parameter. In REAPER, click the Pedal knob, then in the FX window
choose **Param > Learn** and move your expression pedal (or any MIDI controller). You can also draw automation for it.

### Bass
- **Octave**: -1 Oct (a bass doubling your line) or -2 Oct (synth-bass depth). **Bass** is the shifted guitar, **Sub** a
  pure sine on the same note, locked to it. **Guitar** blends your dry guitar back in (0 = bass only).
- **Tone** is the bass amp's top end, **Squash** a bass compressor that evens the notes out. Every note comes out about
  as loud as the guitar went in.
- **Playing: Single notes** follows single notes and bass lines. **Playing: Chords** plays the lowest string of each
  strum as the bass note (about 70-110 ms after the strum), so you can strum and get a bass line under it.

### Harmonizer
- **Key** and **Scale**: Major, Dorian, Phrygian, Lydian, Mixolydian, Minor, Locrian, Harmonic Minor, Melodic Minor,
  Major/Minor Pentatonic, Blues, or **Chromatic (fixed)** for parallel intervals that ignore the key.
- **Learn key**: press it and play for a few seconds:
  - play just the **root note** and it sets the Key (your Scale stays as it is);
  - play a **phrase** in your key and it guesses the key and whether it's major or minor.
  Press Stop to finish early.
- **Voice 1 / Voice 2**: -Oct up to +2 Oct, as diatonic intervals (a "3rd" is major or minor as the key requires),
  each with its own level and **pan**. Classic twin-guitar: Voice 1 = +3rd panned left, Voice 2 = +5th panned right.
- **Detune** thickens the voices (Voice 1 sharp, Voice 2 flat). With Unison it works as a doubler.
- The panel shows the note you're playing and the notes each voice is singing.
- **Playing: Single notes** follows single notes, like a real harmony pedal. Range: about 36 Hz (low B/A on 7/8-strings,
  drop tunings) up to the top frets.
- **Playing: Chords** harmonizes chords: every note of the chord moves by its own interval in the key (a 3rd above C
  is E, above E is G, above G is B), so a strummed C major with "+3rd" gives E minor, not a chord shifted out of key.
  Up to 6 notes. The harmony comes in about 85 ms after the strum (low chord notes need that long to be told apart),
  so it suits strummed and held chords more than fast riffs; Onset and Glide do nothing in this mode.
- At each pick attack the harmony voices duck out, and fade back in on the right note as soon as it's confirmed
  (about 40 ms for guitar notes, a little longer for the lowest strings). So you never hear the previous note's harmony
  or a warble while it decides. Very fast runs will have the harmony entering slightly behind each note.
- Vibrato, slow bends and long decays don't make the harmony flip notes; octave jumps on decaying notes are ignored.
- For the best tracking, put the Harmonizer before any drive/amp (clean signal).

### Reverb (studio-style engine)
Built the way modern algorithmic reverbs (Valhalla, Strymon) are: predelay, early reflections, input diffusion, then a
16-line feedback network where every line is slowly modulated and has its own diffuser. The result is a dense,
smooth tail with no metallic ringing and no "flutter" at the start.
- **Decay**, **Pre-delay**, **Tone** (high damping), **Mix**, **Width**, **Low Cut**, **Pan**, plus:
- **Size**: room size (line lengths); **Diffusion**: how fast the echoes smear into a wash;
  **Bass**: low-end decay multiplier (below 1 = tight lows, above 1 = big warm lows);
  **Mod** and **Mod Rate**: depth and speed of the tail's movement (chorused / lush tails at high settings).
- **Character** does something different per type: Shimmer = amount of the octave-up, Bloom = how much the tail
  feeds itself and swells, Cloud = how washed-out it gets, Swell = how slowly the reverb fades in on each note,
  Chorale = which vowel the tail sings (oo - ah - ee).
- New types: **Cloud** (huge, slowly building, smeared), **Swell** (each new note's reverb fades in; ambient
  "volume-swell" pads), **Chorale** (the tail sings through vowel formants: choir-like).
- Measured against the previous engine at equal loudness: ringing (how metallic) is lower on almost every type,
  and echo density builds up 30-60 ms faster on halls and cathedrals. `tests/run.sh --reverb` prints the table and
  renders before/after audio.

### Stereo
- Delay **Stereo** modes: **Stereo** (left stays left, right stays right), **Ping-Pong** (echoes bounce; Spread sets how far),
  **Wide** (right repeats slightly later than left: a wide image from a mono guitar; the default), **Mono**.
- Reverb is true stereo (left and right input feed the tank separately), with **Width** and **Low Cut**.
- Harmonizer voices have their own pan.
- **Every stereo effect has a Pan** (Phaser, Flanger, Chorus, Tremolo, Rotary, Delay, Reverb). It places the
  effect's own signal (the echoes, the reverb, the chorus voices) left or right while your dry guitar stays put;
  for Tremolo it places the whole output. Panning folds the far side in rather than throwing it away, so the
  level stays steady.
- Header: **Width** (0 = mono check, 1 = as is, 2 = extra wide), **Balance**, and L/R output meters.

### Mono or stereo, at a glance
Every pedal has a little **ST** (blue) / **M** badge in its top corner showing whether the signal *leaving* it is
stereo or mono right now (measured live, not guessed). Stereo connections are drawn as **double blue cables**,
mono as a single cable. IN and OUT on the board say what comes in and what goes out (MONO BUS = the track is mono).
Typical: M M M ... up to the chorus, ST from there on.

## Parallel paths (Helix-style routing)
Run two chains side by side, like Path A / Path B on a Helix:
- **Drag a pedal onto the lower row** of the board. The chain splits there: pedals to the left stay before the
  **SPLIT**, pedals to the right go after the **MERGE**, the dropped pedal goes on **Path B**, and the top row
  between SPLIT and MERGE is **Path A**. Drag more pedals into either path, or back out. Empty both paths and it's
  one plain chain again.
- Or select a pedal and use the **Position** menu next to < Move / Move >.
- Click **SPLIT** to choose how the signal is divided:
  - **Y Split**: both paths get the full signal;
  - **A/B Route**: send it to A, B or both (**Route To**, e.g. switch between two pedal chains);
  - **Crossover**: lows go to Path A, highs to Path B (**Crossover** frequency). E.g. shimmer or chorus only on the
    highs while the lows stay tight and dry. The two bands add back up perfectly flat.
- Click **MERGE** for each path's **Level** and **Pan**, and **B Polarity Flip**.
  With a Y split each path is mixed at half level, so two dry paths add up to exactly your dry signal.
- An empty path is a dry path ("PATH A: DRY" on the board), which is how you get parallel wet/dry effects.
- The FX Loop can sit on one path (e.g. amp on Path A, a clean DI path on Path B). Its latency is compensated on
  the other path, so both meet at the merge perfectly in time.
- Presets **Crossover Shimmer (tight lows)** and **Split Stereo Rig (rotary L, echoes R)** show it off.

## The pedalboard
Each pedal shows its real settings at a glance: the three main knobs sit where they are actually set (white arc =
value), knobs that do nothing in the current mode are greyed, the little display shows the mode
(e.g. TAPE 1/8., PLATE, CRY BABY, E min 3+5), the Wah shows its treadle position, the LED and footswitch show
on/off, and patch cables run between the pedals in chain order.

**Show CPU use** (under the board) puts a small reading on each pedal: how much of one processor core it takes
(an FX Loop includes the plugin inside it). Orange from 5 %, red from 15 %. The choice is remembered.

## Synth & Lo-fi pedals

- **Guitar Synth**: your guitar plays a synth. **Notes: One at a time** follows single notes (bends and slides too, Glide
  between notes); **Chords** hears every note of a chord and gives each its own oscillator. Wave (saw, square, sine, two
  saws), Octave, Sub, and a resonant Filter that each pick sweeps open (Sweep, Decay). Attack slows the start for swells.
  Dry mixes your guitar back in. Put it before your amp (NAM in the FX Loop) for synth-through-amp sounds.
- **Ring Mod**: the guitar times a sine. **Carrier: Fixed** = clangy and bell-like at any frequency; **Your note** = the
  carrier follows what you play at the chosen interval, so it stays in tune. LFO Rate / Depth wobble the carrier.
- **Bit Crusher**: fewer bits (grit) and a lower sample rate (aliasing), with Tone and Mix.
- **Freeze**: holds a sound forever. **Hold**: switch it on and it holds what's ringing (or the next note you play);
  switch it off and it fades over Fall. **Every note**: each new note replaces the held one. **Stack**: each note joins
  the drone (three at most). Rise fades it in; play over it with Dry up.

## PLAYER: a guitarist who plays along

![PLAYER screen](../docs/screenshots/pedalforge-player.jpg)

Press **PLAYER** in the header and a guitarist takes the stage over the board (the same long-haired guy as PercForge's
drummer). He listens to your guitar and plays what you play:
- every pick stroke moves his pick across the strings: whole strums for chords (down on the beat, up in between),
  one string at a time for single notes;
- the chord you strum shows as a real shape on his neck (an open chord, or a barre at the right fret, picked by the
  bass note you played) and in the chord box at the top left;
- solos: he stays in one position and reaches across the strings, moving up or down the neck only when a note is out of
  reach; hammer-ons, pull-offs and slides move the finger along the string without the pick; bends push the string
  across the fretboard as far as you bend it, vibrato wobbles it, and palm-muted notes put his hand on the bridge (the
  technique shows under the note name);
- he feels it: a nod when you play softly, a headbang when it gets loud, his head spinning round when you chug hard
  and fast, the neck up for solos, and an arm windmill after a big chord you let ring.

**Player** shows all of him, **Hand** zooms in on the hand on the neck. **Done** (or PLAYER again) goes back to the
board. He only reads the input, so the sound is never touched.

## Dimmed controls
A control that has no effect in the current setting is dimmed and locked, and hovering it tells you why
(for example Delay Time while Sync is on, Spread in plain Stereo mode, Pre-delay on the Spring reverb,
the Wah's Auto Rate in Pedal mode, a harmony voice's Level and Pan while that voice is Off).

## FX Loop: your amp plugin inside the pedalboard
The **LOOP** pedal hosts another plugin (VST3), e.g. TONE3000, right inside the chain, like the effects loop of a
real amp: everything left of LOOP goes into the amp, everything right of it comes after. One PedalForge instance,
no splitting the chain across tracks or instances.

1. Click the LOOP pedal and pick your plugin from the list (VST3 plugins in `~/.vst3`, `/usr/lib/vst3`,
   `/usr/local/lib/vst3`; on Windows `C:\Program Files\Common Files\VST3`), or **Browse for a .vst3...**.
   Its window opens. To bring it back later, click the pedal's display (or double-click the pedal), or use **Open plugin**.
   The pedal is double-wide: its screen shows the plugin and its preset, and the signal path inside it as blocks,
   IN -> AMP -> IR -> OUT, with the names of the loaded amp model and IR (two amp models, as in TONE3000's
   Left / Right chains, are two rows). This works for plugins that keep their files in their settings, as NAM-style
   amps such as TONE3000 do; for others the screen shows the plugin's name.
   **Use the VST3 version of PedalForge for the FX Loop.** In the LV2 version, closing a project with a JUCE-made
   plugin (such as TONE3000) in the loop can hang REAPER: the two plugins wait for each other on different threads.
2. Drag LOOP to where you want the amp: e.g. Gate, Wah, Vibe, Phaser, **LOOP**, Chorus, Delay, Reverb.
3. **Send** / **Return**: level into and out of the plugin. **Mix**: 100% = normal; lower blends the clean signal back in
   (it's delayed to stay in time with the plugin, so there's no phasing). **Flip Phase** inverts the plugin's output.
4. The plugin and its settings are saved with your project. Changing PedalForge presets never removes it.
5. **Amp presets** (the menu next to Open plugin): the plugin's own programs if it has any, plus snapshots you save
   here. **Save current settings as preset...** stores the plugin's complete state (for TONE3000: the model, the IR
   and every knob) under a name; pick it later to switch amps instantly. Also: update, delete, open the folder.
   Snapshots live in `~/.config/PedalForge/LoopPresets/<plugin>/` (Windows: `%APPDATA%\PedalForge\LoopPresets\`),
   one `.pfloop` file each, so you can back them up or share them.
6. If the plugin adds latency, PedalForge reports it to REAPER, which compensates. The amount is the same with the loop
   on or off, so nothing shifts when you stomp it.

The loop footswitch bypasses the amp (handy for a clean tone); with nothing loaded the loop just passes your signal.

The 8 snapshots remember the loop plugin's settings too (model, IR and knobs), so one snapshot can be a clean amp
and the next a high-gain one. A snapshot stored before the plugin was loaded leaves it as it is.

## Chaining
- **Inside one PedalForge:** drag pedals left and right on the board (or use < Move / Move >) to reorder,
  or down onto the lower row for parallel paths (above).
  Click the footswitch to turn a pedal on or off. Switching is click-free.
- **Around your amp plugin:** use two (or more) instances, for example:

  `Guitar -> PedalForge (Gate, Vibe, Phaser) -> TONE3000 amp/NAM -> IR -> PedalForge (Chorus, Delay, Reverb)`

  The presets say where they're meant to go ("Pre-amp: ...", "Post-amp: ...").
- **Mono or stereo:** mono in -> mono out, mono in -> stereo out, and stereo -> stereo all work. Before a mono amp
  capture, keep the track mono. After it, the stereo pedals (chorus, ping-pong, rotary, reverb) open up the image.
- **Trails** (top right): delay echoes and reverb tails keep ringing after you switch those pedals off.
- **Tempo sync:** Delay and Tremolo follow your DAW tempo when Sync isn't Off.

## Presets
Post-amp: Tape Delay + Plate - Pre-amp: Gate + Vibe - Hendrix Machine Gun Vibe - Gilmour Lead - Surf Spring + Trem -
Leslie Organ Rock - 80s Chorus + Digital Delay - Jet Flanger - Funk Envelope - Ambient Swells - Shoegaze Wall -
Harmonic Trem (Brownface) - Doom Trem + Hall - Classic Wah Lead - Funk Auto-Wah - Twin Guitar Harmony (3rds) -
Maiden Harmony (3rds + 5ths) - Octave Doubler (wide) - Crystal Echoes - Edge Dotted-8th - Cloud Delay + Cathedral -
80s Gated Verb - Cloud Pad - Swell Ambience - Choir Verb - Lush Plate - Crossover Shimmer (tight lows) -
Split Stereo Rig - Clean Slate.
Use the < > arrows next to the preset menu to step through them.

## Build
From this folder (or from the repo's top folder to build all plugins):
```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```
Linux installs to `~/.vst3/PedalForge.vst3` and `~/.lv2/PedalForge.lv2`. Rescan plugins in REAPER.
Windows builds: see the repo's top README (GitHub Actions builds them for you).

## Tests (no JUCE needed)
`tests/run.sh` (quick), `tests/run.sh --full` (+ the dimmed-controls scan and AddressSanitizer),
`tests/run.sh --reverb` (reverb metrics vs `tests/reference/reverb_v1` + before/after renders).

## Code layout
- `Source/PedalParams.h`: every control, its range and default, plus the presets
- `Source/PedalEngine.h`: all the effects and the chain (plain C++, no JUCE)
- `Source/PluginProcessor.*`: plugin, mono/stereo handling, presets, routing, FX loop hosting + amp presets
- `Source/BoardLayout.h`: pedalboard geometry (rows, split/merge, cables, drop targets), plain C++
- `Source/PluginEditor.*`: the pedalboard interface
- `tests/`: engine tests and measurements

## Skins

Click **SKIN** at the top. "Faces" (my drawings) is built in, and you can make your own: in the SKIN menu choose
**Open skins folder**, create a folder named after your skin, and put one picture per pedal in it:
`gate`, `swell`, `env`, `vibe`, `phase`, `flange`, `chorus`, `trem`, `rotary`, `delay`, `verb`, `wah`, `harm`, `loop`,
`bass`, `slice`, `step`, `arp`
(`.png` or `.jpg`, tall pictures fit best). An optional `colours.txt` sets each pedal's colour, switch style,
font and name:
```
delay = #a55b29
delay.switch = ring             // stomp, topper, soft, ring or pad
delay.font = Creepster-Regular.ttf
delay.label = ECHO
delay.title = #ffe36e           // colour of the name
```
[`skins/Faces`](skins/Faces) is a complete example.
