# PercForge: generated drum kits + sampler (VST3 / LV2)

A MIDI instrument with **16 pads** and no sample library: every sound, from a jazz ride to a metal kick
to a banshee scream, is generated live, so the whole plugin is a few MB.

## Kits (pick with the menu or the < > arrows, top right)
| Genre | Kits |
|---|---|
| Rock | Studio Rock, Arena Rock, 70s Dry Rock |
| Jazz | Jazz Bebop, Jazz Brushes |
| Metal | Metal, Doom Metal |
| Electronic | Hybrid Kit, Industrial Kit |
| Horror | Horror Kit |

Each kit also sets its own room (the Space section). Acoustic kits use the standard e-kit / General MIDI map,
so most drum modules and triggers work without setup:

| Pad | Note | Pad | Note |
|---|---|---|---|
| Kick | 36 | Tom 1 / 2 / 3 | 48 / 45 / 43 |
| Snare | 38 | Crash 1 / 2 | 49 / 57 |
| Rimshot | 40 | Ride / Ride bell | 51 / 53 |
| Cross-stick | 37 | China | 52 |
| Hi-hat closed / pedal / open | 42 / 44 / 46 | Splash | 55 |

**Articulations and extra pieces (pads 17-32)**, made from each kit's own drums and cymbals:

| Pad | Note | Pad | Note |
|---|---|---|---|
| Tom 1 / 2 rim | 50 / 47 | Ride edge (crash ride) | 59 |
| Floor tom rim | 58 | Crash 3 | 31 |
| Hi-hat half-open | 23 | Splash 2 / Stack | 32 / 34 |
| Hi-hat foot splash | 21 | Cowbell / Tambourine | 56 / 54 |
| Crash 1 / 2 choke | 28 / 29 | Kick 2 (double pedal) | 35 |
| Floor tom 2 / its rim | 41 / 33 | | |

A choke is a quiet grab that cuts its crash off (same choke group). Electronic and horror kits get the acoustic
articulations of Studio Rock on these pads, moved above note 72 where a note is already taken by the kit.

**Hi-hat pedal:** PercForge follows MIDI CC4 from your e-kit's hi-hat pedal. Pedal down shortens the hats,
half-pedal gives half-open, and pedal up rings fully.

## How the acoustic drums are made (Acoustic Body section)
A physical model rings at the real, inharmonic frequencies of a drum head, a wooden block, a cymbal or a bell,
excited by a stick or mallet:
- **Body / Material** (Drum Head, Wood, Cymbal, Bell) / **Body Tune** / **Body Decay**
- **Damping**: higher overtones die faster (tape or a pillow in the kick)
- **Strike**: centre (round, fundamental) to edge (bright, overtone-rich)
- **Hardness**: brush or felt mallet up to a hard stick tip
- **Wires**: snare wires that buzz along with the head
- **Hat Pedal**: how much CC4 shortens this pad
- **Vel Tone** (Output section): harder hits get brighter and bend slightly up in pitch, like real heads.
  Together with **Velocity** this gives real dynamics: ghost notes are soft and dark, accents loud and cutting.
- Acoustic hits overlap and ring on, like a real drum. They don't cut each other off.

Browse sounds for the selected pad with the **< >** arrows next to "Load sound into pad". Every step plays the new sound.
 Every pad runs the same deep "percussive shaper",
so any pad can become a kick, snare, hat, cymbal, sub boom, bell, scrape, swell, scream or glitch.
You can also load **your own sounds** into 4 velocity buckets per pad and run them through the same chain.

Built for layering electronics and horror textures on a real drum kit: feed it MIDI from drum triggers,
an e-kit module, a pad controller, or drum-to-MIDI conversion in your DAW.

## The kit
All 32 pads are drawn as a 3D drum kit: click a drum or cymbal to hear it and edit it. Hit nearer the middle for a
harder hit. Every tom's hoop is its rim pad; the snare's near rim is the rimshot and its far rim the cross-stick;
the hi-hat is closed in the middle, half-open on the ring, open at the edge; the ride is bell / bow / edge;
right-click a crash to choke it. Pads the model has no part for (splashes, china, stack, crash 3, cowbell,
tambourine, floor tom 2, the hi-hat pedal, foot splash and Kick 2) are the buttons under the kit.
Drag on empty space (or with the right or middle button) to turn the kit, use the wheel to zoom, and double-click
empty space to go back to the starting view. Pieces light up when
MIDI hits them. Hover over a piece to see its sound and note.
A drummer sits at the kit and plays every hit: MIDI from your track, the Grooves page and the beat generator, and your
clicks. Sticks land on the piece that sounds, the hand that is free takes the toms, the right foot works the kick
pedal, and the left foot holds the hi-hat closed (lets it open for open hats) or moves over to a second pedal for
Kick 2. Hide them with the **Drummer** button (top right of the kit); clicks pass through them to the drums. **Play groove** (top left of the kit) starts and stops the groove picked on
the Grooves page, so you can watch it played. **Names** and **Highlights** switch the drum names and the hit flashes / chosen-drum outline on and off.
The drummer feels the music: a little nod when it's quiet, a full headbang when it's loud and driving, the head spinning
round through double-kick runs, the mouth open shouting along, and a stick twirl when a hand has a moment free. The kit is drawn in flat colours, no light or shading. The picture behind the panels comes from
`PercForge/art/` (first picture, built in).

Snare and toms vary per stroke too (a little off centre is a little darker or brighter). Cymbals behave like cymbals: each one is a single plate, so a new stroke rides on the ring that is already there (the
older tails sink under it and fade out, the bell and bow of the ride share one ring) instead of piling up, and every
stroke lands a little differently (a touch brighter or darker, a touch left or right). The hi-hat closes with a short
natural fade when the pedal or a closed hit cuts an open one.

The kit is a model you can replace: export your own as `PercForge/model/drumkit.obj` + `drumkit.mtl` (from Blender:
Y up) and rebuild. Parts are matched to pads by object name: `Kick`, `Snare`, `Tom1`, `Tom2`, `Tom3` / `FloorTom`,
`FloorTom2` / `Tom4`, `HiHat`, `Ride`, `Crash1`, `Crash2`, `Crash3`, `Splash`, `Splash2`, `China`, `Stack`, `Cowbell`,
`Tambourine` (`Tom1.001` or `Tom1_Cylinder` work too). A part named like a cymbal is drawn as bronze, parts with no
material (stands) as chrome; stands and other parts don't play, and clicks go through them.

## Quick start
1. Load PercForge as an **instrument** on a MIDI track.
2. Pick a kit (top right), or step through kits with **< >**.
3. Click the drums to hear them. Select a pad, press **Learn**, then hit a drum: that drum now triggers the pad.
4. Turn knobs, or use **Load sound into pad...**, **Mutate** (small random nudge), **Random** (wild new sound),
   **Copy / Paste** (duplicate a pad, including its samples).

## Your own sounds: expression buckets
Each pad has 4 buckets chosen by how hard you hit:

| Bucket | Velocity | Typical use |
|---|---|---|
| Ghost | 1-40 | ghost notes, brushes, whispers |
| Soft | 41-80 | normal light hits |
| Hard | 81-110 | normal strong hits |
| Accent | 111-127 | rimshots, screams, the big moments |

- Drag audio files onto a bucket (or press **+ Add**). WAV, AIFF, FLAC, OGG and MP3 work; up to 30 s per file.
- Put several files in one bucket and PercForge rotates through them (never the same file twice in a row),
  so repeated hits sound natural.
- If a bucket is empty, the nearest bucket that has sounds is used.
- **Synth** blends the built-in synth with your sample. Turn it to 0 for pure sample.
- **Tune**, **Start** (skip into the file), **Length** (fade out sooner), **Reverse**.
- Samples go through the motion, resonator, character and space sections too. Reverse + Resonator + Space on a
  plain snare sample makes a ghostly swell.
- Sample file locations are saved with your project. If you move the files, reload them.
  Stereo files keep their stereo image; the pad's Pan knob moves it.

## Build a kit from real drums (free recorded packs)

![Build kit page](../docs/screenshots/percforge-kits.jpg)

Open the **Build kit** page (top right). Click a starting kit, then swap any piece:
- **Starting kits:** Jazz club, Jazz brushes, Rock, Metal, Funk, Indie, Punk brushes, Garage (lo-fi), Hand drums. One
  click fills every slot.
- **Slots:** kick (both pedals), snare (centre, rimshot, sidestick), hi-hat (closed, pedal, open, half-open, foot
  splash), 4 toms (centre and rim), 3 crashes (with chokes), ride (bow, bell, edge), china, 2 splashes, stack,
  cowbell, tambourine. Each slot lists every fitting piece of every pack; "PercForge's own sound" keeps the
  generated drum. A snare can also be picked as a tom (snares-off toms are a jazz/indie classic).
- **Packs**, all CC0 or public domain, so anything you make with them is yours:
  - **Virtuosity**: a Boston jazz club's house kit, played with sticks. Small kick, several snare techniques (buzz,
    flam, muted, snares off), flat ride, sizzle crash, cowbell, tambourine.
  - **Big Rusty** (Karoryfer): a huge 1980s rock kit. 24" kick, 14/15/18/22" toms, crashes, 22" and sizzle rides,
    china, stack.
  - **Unruly** (Karoryfer): a funky small kit with left/right overheads, and brushes on snare, hi-hat, crash and ride.
  - **SM Drums**: deeply sampled and punchy, for rock and metal. Four toms, four crashes, china, two rides.
  - **Frankensnare** (Karoryfer): sixteen snares from a 10" ash to a 22" mahogany.
  - **Swirly** (Karoryfer): a punk / indie kit played with brushes: a marching bass drum and a cajon as kicks, five
    toms, broken crash, cracked splash, china, cowbell, and djembe, darbouka and bongos (played from the tom slots).
    Full: close mics plus two ambience mics.
  - **Gogodze Phu II** (Karoryfer): a small kit heard through seven mics, from close to lo-fi rooms.
  - **VCSL percussion** (Versilian, CC0): cowbells (open, higher, muted) and tambourines (bright, dark, up/down strokes).
- **Lite or Full** (the SOUND switch on the Build kit page):
  - **Lite**: small downloads, every hit already mixed to stereo. Good for most songs.
  - **Full**: the mics kept apart: **close** mics, **overheads** and **room** (the room only where the library recorded
    one: Virtuosity, Swirly, Gogodze), and up to 16 velocity layers. Mix them per drum on the **Drum** page (Close / Overheads / Room Mic)
    and for the whole kit next to Space (Kit mics). Bigger downloads (roughly 1.5-3x). SM Drums exists only as Lite.
    Switching reloads the kit; both editions can be installed side by side.
- Packs are Ogg Vorbis (11 to 53 MB each, all five Lite packs about 170 MB); packs you already have as FLAC keep
  working and play at the same level.
- A pack downloads the first time one of its pieces is picked (the size is shown), into your user folder (Linux
  `~/.config/PercForge/Kits`, Windows `%APPDATA%\PercForge\Kits`), and works offline from then on.
- **Natural cymbals:** every hit is stereo (overheads and room blended the way the library was recorded, left/right
  overheads kept on their sides), tails are kept whole (crashes up to 14 s, rides 10 s, open hats 6 s), a new hit
  lets the previous one ring on instead of cutting it, and a right-click on a crash (or the choke pads) chokes it.
- Velocity: each hit plays at the velocity it was recorded at, with round robins; up to 32 hits per drum zone and 16
  per long cymbal zone are loaded (memory). The kit and the hits are saved with your project.
- The samples are not in git: the packs are zips on the GitHub release `kits-2`, built with
  `python3 PercForge/tools/make_packs.py <folder with the sfzinstruments clones> <lite folder>` (add `--full` with a
  second folder for the Full editions) and listed in the plugin by
  `python3 PercForge/tools/make_catalog.py <lite folder> <full folder>` (writes `Source/PackCatalog.h`).

## Drum page: shape each drum
Pick a pad, open **Drum**. A picture shows one real hit at the velocity you choose: grey = as recorded, teal = after
the shape and tone controls (what the compressor hears), orange = the result, red from the top = compressor gain
reduction, dashed = threshold, markers where Attack / Hold / Decay act. **Attack** zooms into the first 120 ms
(Punch, compressor attack), **Whole hit** shows the full ring (Hold, Decay, Sustain, compressor release).
- **Shape:** Tune, Start, Attack (fade in), Hold (full level before the fade), Decay (fade to silence; Whole = none),
  Punch (louder / softer attack), Sustain (longer / shorter ring).
- **Tone:** Low Cut, High Cut (12 dB/oct), Low / Mid / High EQ with a live curve.
- **Compressor:** Threshold, Ratio, Attack, Release, Makeup, with an in -> out curve and where this hit lands.
- **Out:** Volume, Pan, Room (send to Space), Velocity (how much softer hits get quieter), Bus.
- **Mics** (Full packs): Close, Overheads, Room Mic.

## Grooves: your MIDI files
Open **Grooves**, press **Open MIDI folder...** and pick a folder of drum grooves (.mid). Every MIDI file in it and its
subfolders is listed (type in the filter to narrow it: "jazz fill"). Click one to hear it on the current kit (Loop on
or off, Play / Stop), see its notes per drum, and grab **Drag to track** (or the picture) and drop it on a track to use
the file. **Save MIDI...** writes it anywhere instead (then in REAPER: Insert > Media file). General MIDI drum notes play
the matching pads. The folder is remembered for next time (it is a PercForge setting, not part of a project).

## Beat generator

![Grooves page with the beat generator](../docs/screenshots/percforge-grooves.jpg)

One panel: on top style, part, length and **Drummer** (start from a kind of drummer: Session, Jazz, Punk, Funk, Metal,
Reggae). Below it the song: with **Play the song** on, click a section and everything under it edits that section (the
orange line says which one; each section shows its own little drummer shape). Then the **drummer shape**: drag a corner
out for more of it, in for less: Busy, Ghost notes, Fills (how often), Swing, Cymbals, Loud (soft backbeats turn
cross-stick, loud ones rimshots); the dashed shape is the style as written. Sliders beside it, "as the style is written"
in the middle (double-click to go back there): laid back .. pushed, tight (a machine) .. loose, closed hats .. open and
washy; fill size as a row of choices. **More settings** (top right) shows every setting as rows.

The groove changes while you drag, and you hear it from the next loop.

On the Grooves page press **Beat generator** (next to "My MIDI files"). Pick a **Style** (rock, pop / dance, funk, shuffle /
jazz, latin / reggae, hip hop, punk, metal: double kick, gallop, thrash, breakdown and the blast beats: traditional,
hammer, bomb, euro; also Motown, train beat, open-hat chorus, floor-tom eighths, country two-beat, afrobeat, dembow,
drum and bass; and **Odd time**: waltz, rock and jazz waltz and a metal waltz in 3/4, 6/8 ballad and rock, 5/4,
7/8 counted 2+2+3 or 3+2+2 (also prog on the ride and djent), 9/8; plus Afro 12/8 with a bell; son clave, cascara,
songo, mozambique, the Purdie shuffle and gospel chops), then:
- **Length:** 1 to 32 bars. **Fills:** a fill at the end of every bar / 2 / 4 / 8 bars, then a crash. **Fill length:**
  1 beat, 2 beats, the whole bar, a **pickup** (just the last eighth, the "and of 4") or **one hit** (the last beat goes
  quiet but for one big snare, then the crash). **Fill feel:** Straight (sixteenths, eighths, accents, 3+3+2 groups, linear
  hand-hand-foot, build-ups, paradiddles: single, inverted, reverse, triple, double and paradiddle-diddle, on the snare
  with accents, accents round the toms, right hand on the toms, or each diddle pair on one drum), Triplets over the straight beat (eighth triplets down the toms, sixteenth triplets,
  snare-tom-kick triplets, quarter-note triplets, double paradiddles and paradiddle-diddles in triplets), or Auto (now and then a triplet
  fill). About half the fills add doubles: a quick second stroke on the same drum, on the same spot of each beat. The same fill never comes twice
  in a row.
- **Part:** the part of a song, played in the chosen style: **Intro** (cymbal and kick first, the snare comes in
  halfway, a fill into the song), **Verse** (closed hats, a little less variation, a fill only at the end), **Chorus**
  (open hats, a kick push, a crash every two bars), **Bridge** (half-time on the ride, snare on 3), **Breakdown**
  (half-time, crashes or china on every beat), **Outro** (a fill, then one last big hit), **Count-in** (sticks on every
  beat). **Make a whole song** builds count-in, intro, verse, chorus, verse, chorus, bridge, chorus and outro in the
  current style; then change any section.
- **Time signatures:** each style has its own (shown in its name). Fills, count-ins and variation follow its beats
  (7/8 clicks 1, 2, 3 on its 2+2+3 groups). A song may change meter from section to section; the dragged MIDI file
  carries the time signature changes, so the DAW's bars line up.
- **Edit steps:** opens the style's pattern as a grid, one row per drum. Click a step to add or remove a hit, drag to
  paint, right-click (or the mouse wheel) for softer / harder; **+ Drum** adds a row, the length box makes it 1, 2 or 4
  bars. You hear it while you edit, with the variation, fills and part on top. **Save as my style** keeps it under
  **Your styles** at the bottom of the Style list (saved on this computer, for every project); open one of yours again
  to change or **Delete** it. **Done** without saving goes back to the style you started from.
- **Stops / hits:** **Build-up at the end** (louder and louder, a snare build from eighths to sixteenths, a cymbal
  swell), **Stop at the end** (one hit with the crash grabbed, silence, a pickup), **Stop-time** (the band hits on every
  1, the hi-hat foot keeps time), **Band hits** (every 4th bar: 1, the "and" of 2 and 4 with the whole band), **Pushes**
  (the crash lands on the last "and" before every 4th bar instead of on 1). In a song, a section before a chorus builds
  up by itself. **Part dynamics** (on): the verse plays softer, intro and bridge a little, the chorus full.
- **Getting harder / softer:** over the groove, or each song section: gradually harder (starting up to 60 % softer and
  ending full) or gradually softer. "(a lot)" is the strong version.
- **Feel:** where the drums sit against the beat: **laid back** (the snare a little late, the hats a touch: hip hop,
  neo-soul, reggae, gospel do this by themselves), **pushed** (on top of the beat: punk, thrash, drum and bass, train
  beat), **on the grid**, or the style's own.
- **Kick follows the band:** the kick plays where your bass or guitar plays; snare and cymbals stay the style's. Take
  the rhythm **from a MIDI file** (its bass/guitar notes; drums on channel 10 are left out), or **Listen**: send the bass
  or guitar track into PercForge's Trigger input (as for drum replacement; lane 1's threshold is used), press Listen,
  play the song for a few bars, then **Stop listening**. The rhythm loops over the bars it covers and is kept for later.
- **Drag: one track per drum:** the dragged MIDI file has a track each for kick, snare, hi-hat, toms, cymbals, ride and
  percussion (REAPER asks how to import it: choose separate tracks).
- **Played by a person:** hi-hat and ride strokes are never alike (louder on the beats, a little loose in time and
  level, drifting over the bars), the crash after a fill comes harder, chorus hats open on the beats and half-open between,
  and the foot closes an open hat on the next beat. **Live drummer** (on) adds a drummer's habits: fills rush a touch,
  choruses push ahead, verses sit back, and the playing breathes louder and softer over a song. It also plays with two
  hands and two feet: fast runs (16th hats, fills, double kick) go hand to hand / foot to foot with the weaker side a touch
  softer and later, very fast strokes can't be hit as hard, and crashes and hats land a few milliseconds around the kick. In a chorus some big backbeats become rimshots,
  and the hi-hat foot loosens on some bars (a few offbeats sizzle half-open).
- **Cymbal touches** come with the variation: a half-open hi-hat on an offbeat, ride bell on the beats; stops grab
  (choke) the crash. These use PercForge's half-open and crash-choke pads (notes 23, 28, 29), so in another drum
  plugin they need mapping.
- **Cymbal:** what plays the time (hi-hat, open hat, ride, bell, crash, china; or the style's own).
- **Variation:** 0 = the plain pattern; more = extra kicks, ghost notes, open hats, hat rolls, jazz comping.
  **Same groove:** how long one roll of that dice lasts: for 2 / 4 / 8 bars or the whole groove the bars repeat (a groove
  that stays a groove), "New every bar" = every bar different. **Variation bar:** every 2nd / 4th / 8th bar adds a little
  extra on top, with its own dice (the end of a phrase). **Swing:** the off sixteenths (100 % = triplet feel).
- **New variation (dice):** same settings, new variation and fills. **Surprise me:** something really different: a style from
  anywhere (a third of the time from the same family), a song part (verse, chorus, bridge, breakdown, intro), a new
  drummer character (ghosts, cymbals, loudness, push, looseness, hats), length, fills, tempo, and now and then stops or
  a polyrhythm.
It plays at the song's tempo. **Drag to track** puts exactly what you hear on a track (General MIDI notes, so it also
works with other drum plugins); **Save MIDI...** writes it to a file.

## MIDI In: move notes, scale velocities

What you play in as MIDI (e-drums, MIDI items on the track) can be changed before it plays; the Grooves page's grooves
are never touched. On the **Build kit** page, **MIDI IN**: **Notes** moves every incoming note up or down (a kit or a
MIDI file an octave off; the MIDI map and Learn see the moved note), **Velocity** scales every velocity (a soft e-drum
kit: above 100 %, a hot one: below), **Velocity +** adds to it. Per drum, on the **Sound design** page next to MIDI
Note: **MIDI Vel %** and **MIDI Vel +** (on top of the kit-wide ones; a hot snare trigger, a quiet hi-hat pad).

## Polyrhythms

In the beat generator (next to Fill size, and under **More settings**) pick a **polyrhythm** and the drum that plays
it (**on:** ride bell, cowbell, hi-hat, ride, kick, cross-stick, toms, china). That drum's usual part makes way and it
plays against the style while the rest of the kit keeps time. Fills keep their place; a count-in has none.

- **Tuplets**: n even strokes over m beats, again and again: 3 over 2 (hemiola), 3 over 4, 4 over 3, 5 over 4,
  7 over 4, 2 over 3, 5 over 3. Exactly even, off the grid.
- **Groupings**: an accent every 3, 5 or 7 sixteenths (or 3 / 5 eighths: dotted quarters), running on across the
  bar lines until it comes back round to the 1 (on hats, ride or bell the steps between are played softly).
- **Polymeter**: the drum's own part from the style, looped in a shorter bar (3 or 5 beats, 7 eighths), so it slides
  against the others (the kick in 3 over a 4/4 groove).

Each song section has its own, saved with the song.

## Jam: the drummer plays along with you

On the Grooves page press **Jam**. Send the guitar into PercForge's input (in REAPER: a send from the guitar track to
the PercForge track, the guitar track armed with monitoring on; to keep the guitar out of the drum track, send it to
channels 3/4 and set PercForge's input pins to 3/4). Two ways to start:

- **Count me in** (the default): set the **Tempo** (or **Song tempo**) and the time signature (4/4, shuffle, 3/4, 6/8,
  5/4, 7/8 as 2+2+3 or 3+2+2, 9/8) and press **Count me in**. A bar of sticks, then you play 1, 2 or 4 bars alone (a
  soft hi-hat **Click** on the beats, or silence), and the drums join on the next 1 with what you played: the kick on
  your accents, as busy as you. Nothing has to be guessed, so it is right from the first bar.
- **Find my tempo by ear**: just play. The drummer listens for a couple of bars, works out the tempo, straight or
  triplet / shuffle, and the time signature, then comes in on your next 1, and follows you when you speed up or slow
  down.

The drums stop when you stop: **Stop 1 / 2 / 4 bars after I stop** (no new note for that long, then half a second of
silence; rests inside a riff and chords left ringing don't count), or **Never stop by itself**. Start again and they
come back: counted in, your first note is the 1 and they join on the next one.

- **Kick on accents**: the kick plays where you dig in (strong strums, chugs), always with the 1.
- **Busier with me**: more notes from you = more variation and ghost notes from the drums.
- **Live**: played like a person (fills rush a little, the weaker hand softer in fast runs); off = as written.
- **Drums early by**: your audio interface's delay (in and out). Drums late: move it right.
- **Keep this**: remembers the groove playing (style, variation, the kick it heard, the tempo) under **Kept**, and
  plays this style first the next time you play in this time signature. **Something else**: another style for what you
  play, from the next 1.
- **Kept**: **Open in beat generator** to shape it (the drummer shape, the grid below) and drag it into your song, or
  **Add to song** to put it in the generator's song after the selected section.

The jam keeps going with the PercForge window closed. While listening, the Trigger lanes are off.

## Undo, favourites

In the beat generator **Undo** / **Redo** step back and forth through the grooves you made (every Surprise me, dice
and change, the last 50). **Favourites**: **Keep this groove** remembers the groove you hear (style, part, the drummer,
fills, tempo, your grid changes); pick one from the same menu to bring it back, or **Forget** it.

## Practice on your e-drums

Switch on **Practice** (next to Keep playing when closed), play a groove (a MIDI file, the beat generator or the jam)
and play along on your drums. Every note you play is marked on the groove's lanes: green = on time (within 15 ms),
yellow = a bit off, red = off, a grey ring = a note the groove doesn't have there. Each lane shows how early or late you
are on that drum and how steady (+- ms); the top line gives the share of notes within 20 ms and your overall lean.
Your audio interface makes everything look a little late: while playing well, press **Zero it** to count your average
as on time. Mute (M) the lanes you play to hear only the rest of the kit.

## The 3D kit's camera

Drag on empty space to turn the kit, right-drag (or shift-drag, middle-drag) to move it, the wheel to come closer or go
further (right up to the drummer's face), double-click to go back. **Camera** gives cameras that move by themselves:
**Round the kit**, **On the face** (up close, following the head through a headbang, finding an angle no cymbal hides),
**Far away**, and **Director**, who cuts to the action: the feet in a double-kick run, the toms in a fill, the face when it
gets wild, the cymbal on a big crash, with a jolt on big hits (**Shake on big hits**). Touch the view with the mouse and
the camera is yours again, where it was. A moving camera draws the kit a little less smooth.

## Moving round the notes picture

Like a timeline in Blender: the **wheel** zooms in and out round the mouse, **ctrl- or shift-wheel** (or a sideways swipe)
scrolls, **middle-drag** (or alt-drag) moves, **ctrl + middle-drag** zooms. The bar under the lanes shows what you see:
drag it to scroll, drag its ends to zoom, double-click it (or press Home) for the whole groove. Zoomed in while
playing, the view turns the page when the playhead runs off.

## Konnakol on screen and out loud

With the 3D kit's **Konnakol** button on, the syllables run in a flat strip over the bottom of the 3D kit, past a "now" line, in
three rows so they're easy to tell apart: **Ta** on top, the k sounds (**Ka, Ki, Gi**) in the middle, the low ones
(**Di, Mi, Na, Thom, Jo, Nu**) below, joined by a thin line like a melody; the one being said lights up. The Say lane
under the notes uses the same three rows. **Out loud** (under it) adds a voice that says them with the groove. The first time, it downloads the recorded **Konnakol voice** (real spoken syllables, a plain and an accented take of each; the accented one on strong strokes) and uses the generated voice until then and for any syllable it lacks. It works for your MIDI files too: each stroke is counted inside its beat (Ta Ka Di Mi on 16ths, Ta Ki Ta on triplets, Ta Ka Di Mi Ta Ka Jo Nu on 32nds). It also counts the notes you send in, from a MIDI track or your e-drums, while no groove plays: with the song playing they are counted in its beat, with it stopped your first note after a pause is Ta.

**Your own konnakol voice.** No recorded voice is online yet. Record yourself saying the ten syllables with a short
pause between each, first plainly, then accented: `Ta Ka Ki Di Mi Gi Na Thom Jo Nu  Ta! Ka! Ki! Di! Mi! Gi! Na! Thom! Jo! Nu!`
(any format; the plain ten alone works too). Then run `PercForge/tools/make_voice_pack.py take.wav`, and in PercForge
use **Install from zip...** on the Build kit page with the `PercForge-konnakol-voice.zip` it made.


## Full screen notes

**Full screen** on the notes picture (top right) spreads the lanes over the whole window, for a long song or a busy
groove; **Back** or Esc returns. M / S, the grid and Practice all work there.

## Lanes: mute and solo

Every lane of the notes picture (My MIDI files, the beat generator, the jam) has **M** (mute) and **S** (solo): hear the
snare alone, or the groove without the hi-hat. Right-click (or alt-click) an M or S clears them all. Dragging the
groove into your song takes only the lanes you hear. Your own playing and the trigger lanes are never muted.

## The grid: add and take out hits by hand

In the beat generator the notes picture is a grid: click a lane where nothing plays to add a hit (shift-click: a soft
one), click a hit to take it out; click your own change again to undo it. A ring marks a hit you added, a cross one you
took out. Right-click: **Add a lane for** a drum the groove doesn't use yet (cowbell, a crash...), or undo your changes
(this section / the whole song). Changes belong to the groove or song section, stay through new variations and are
saved with the song. Click the line above the lanes to move the play cursor.

With **Say it (konnakol)** on, the drummer in the 3D view also says each syllable as he plays it.

## Humanize
The **HUMANIZE** row on top of the Grooves page makes programmed drums feel played, live: your MIDI items are never
changed, switch it off and they play exactly as written. It works on everything that plays the kit (MIDI items, live
playing, the groove preview).
- **Timing:** random spread (ms). **Feel:** the whole kit rushes (-) or lays back (+).
- **Snare / Hats:** drag (+) or push (-) just those (hats include the ride). Groups follow each pad's mixer bus.
- **Kick tight:** 1 keeps the kick on the grid. **Velocity:** random. **Drift:** slow ups and downs in energy.
- **Strength:** every hit harder or softer. **Repeats:** quick repeats of the same drum come out softer.
- **Lookahead:** notes can land early too: while Humanize is on, PercForge asks the DAW to send the MIDI this much
  earlier (reported as latency). Make it bigger than your biggest push. Playing live while the song plays, it is that
  much delay (set it to 0 for none: hits then only land late). With the song stopped only the velocity is humanized,
  so playing live has no delay.

## E-drums (MIDI map)
On the **Build kit** page, **E-DRUMS** picks your kit's note layout: General MIDI (default), Roland V-Drums (TD),
Alesis (Nitro, Surge, Strike), Yamaha DTX, EFNOTE. Rims, hi-hat and cymbal edges and bells then play the right drums,
and grabbing a cymbal chokes it (polyphonic aftertouch, as Roland and Alesis send). The map is saved with the project.
If one zone plays the wrong drum: select that drum on the **Sound design** page, press **Learn** and hit the zone. It is
added to the map ("Custom"); the drum keeps its own note, so grooves and the beat generator still play it.

## Presets and resets
- **Double-click any knob** to put it back to its default.
- **Drum page:** every section (Shape, Tone, Compressor, Out, Mics) has a **Presets** button: Reset (back to the drum
  as recorded: cuts off, EQ flat, no compression) or a starting point (Kick: deep, Snare: crack, Punchy, Gated...).
  It changes the selected drum only.
- **Mixer:** **Mixer presets** resets the whole mixer or starts from a mix (Rock punch, Metal tight, Jazz natural,
  Vintage warm, Big room, Lo-fi crushed, Metal: huge hall (symphonic: hard clicky kick, cracking snare, big dark
  hall, pumping glue), Metal: machine (dry, very compressed, clicky), Metal: huge, dynamic (the big hall with gentle compression, so soft
  verses stay soft and choruses hit hard); they also set Glue, and the metal ones the Space). Each bus has its own **Reset**.
- **Humanize:** **Presets** under the HUMANIZE switch (Subtle studio, Live rock, Laid back, Pushing, Jazz, Sloppy...).
All of these go through the DAW like knob moves, so undo and automation see them.

## Trigger from audio (drum replacement)
On the **Grooves** page: PercForge plays a pad on every hit of a recorded drum track, with the velocity of how hard it
was hit. Send the track into PercForge's input (in REAPER: a send from the snare track to the PercForge track, channels
1/2): the left channel (or a mono track) is **Lane 1**, the right channel **Lane 2**, so a kick and a snare can be
replaced at once. For each lane pick the **pad**, then set **Threshold** with the meter (the red mark: below your
softest real hit, above the bleed of the other drums), **Retrigger** (raise it if one hit plays twice, lower it for fast
rolls) and **Dynamics** (0 = every hit the same velocity). Hits come out at most about 3 ms after the original. Works
in the VST3 and LV2 PercForge (AU and AAX instruments have no audio input).

## Mixer: group busses
The **Mixer** page has six busses like a drummer's desk: Kick, Snare, Toms, Hats, Cymbals, Perc. Every pad goes to one
bus (the **Bus** knob on its channel strip; the usual one by default). Each bus has a 3-band EQ (low shelf, sweepable
mid, high shelf), a compressor (threshold, ratio, attack, release, makeup, gain reduction meter), a Room send into the
Space, pan and a level fader. Then everything goes through Glue (bus compressor) and Master.
Signal flow: pad -> its strip (EQ + compressor) -> bus (EQ, compressor, **plug-in**) -> Space / Glue -> Master.

**How hard it's played.** **Play harder** at the top makes every hit of the kit harder (+) or softer (-), up to 50 %;
each bus has its own **Harder** knob (snare harder, cymbals softer...). It changes the hit itself, not only the volume:
harder picks harder recorded takes (brighter, fuller), softer picks softer ones. Both are plugin parameters, so for a
crescendo over your own MIDI or e-drums, automate **Play Harder** in your DAW (REAPER: the track's envelope button).
For generated grooves there is also **Same level / Getting harder / Getting softer** in the beat generator.

**Snare buzz.** On a real kit the snare wires rattle a little whenever the kick or a tom is hit. **Snare buzz** at the
top of the Mixer adds that (0 = off): a short buzz that follows how hard the kick or tom was hit, played through the
snare bus. Picking a starting kit sets it to 0.35 if you never set it.

**Cymbal spots.** A drummer never hits a cymbal on exactly the same spot twice, and a struck cymbal wobbles on its
stand. **Cymbal spots** on the Mixer page (0 = off) moves every cymbal stroke a little from the spot it was recorded
at: a little more low wash toward the edge, thinner toward the bell, and a slightly different set of overtones each
time, which then sweep slowly as the cymbal swings (the soft "whoosh" of a real crash). Starting kits set it to 0.5.

**Death metal and drags.** The beat generator has a "Metal: death" group whose ride plays bow and bell as two voices
(skank with the bell on the snare, double kick with a bell pattern, blast with the bell on the beat, a gallop on the
bell, a slow half-time crush on the china). Styles with ghost notes now also throw in the odd drag (two soft grace
notes just before a backbeat). The Mixer preset **Death metal: pumping (squashed)** compresses every bus hard and
the whole kit with the glue, so it breathes with the kick and snare.

**My sounds.** The **My sounds** button at the top saves the whole sound under a name: the kit, every pad, the
mixer, the room and the bus plugins. Load it again from the same menu in any project (or delete it there). The
files live in your user folder under `PercForge/Sounds` ("Show the folder" opens it), so you can back them up or
share them.

**E-drum hi-hat.** Roland TD modules (and most others) send the open-hat note for every pedal position above
closed and put the real openness in the pedal controller. PercForge now listens to it: with the pedal half down an
open stroke plays the half-open hat, fully down the closed hat, and shutting the pedal closes a ringing open hat
even when the module sends no pedal note.

**Kit looks.** The 3D kit dresses for the kit you load: red lacquer for Rock, black with brilliant cymbals set higher
for Metal, natural maple and dark bronze for Jazz, orange for Funk, white for Punk, blue for Garage, green for Indie,
blue with silver cymbals for electronic kits (any other kit gets a finish of its own). No two cymbals are quite the same shade.

**Foot technique.** Drummers play the bass drum in different ways, and PercForge works out which from the timing
of the kicks: heel up (the usual stroke, the leg drives), heel down (soft, spaced kicks, ankle only), heel-toe slide
(two quick strokes with one foot, the foot sliding up the board) and swivel (runs too fast for the ankle: the foot
pivots on its ball, one stroke each way). The 3D drummer plays them that way, and the Grooves grid marks them on the
kick lane: sw = swivel, sl = heel-toe slide, hd = heel down, a dot = the left foot (double pedal).

**Kick punch.** **Kick punch** at the top of the Mixer (0 = off) lays a deep thump (a short sweep down to about
48 Hz) and a beater click (around 3.5 kHz) under every kick, before the kick bus EQ and compressor: the extra layer
metal mixes use so the kick cuts through loud guitars. The Death metal preset turns it up.

**Stereo width and mono bass.** Recorded hits play in stereo (the overheads and room hear where each drum sits).
**Width** in the Drum page's Mics section sets each drum's stereo width: 0 = mono (a solid kick or snare), 1 = as
recorded, 2 = wider (spread cymbals and toms). **Mono bass** on the Mixer keeps the kick's and toms' low end in the
middle below the frequency you set (about 100-150 Hz), so the bottom stays solid in mono and on club systems.

**Fills with colour.** Fills now sometimes turn a snare run into a press roll (each stroke buzzes) and play some tom
accents as rimshots on the tom.

**Konnakol.** Konnakol is South Indian spoken rhythm: every stroke has a syllable (Ta Ka Di Mi for four, Ta Ki Ta
for three, Ta Di Gi Na Thom for five...). With **Say it (konnakol)** ticked, the beat generator shows the syllables
under the notes and lights up the one being played, and Edit steps shows how each step is said, so you can speak
the groove along. The "Konnakol" styles also fill in konnakol: a tihai (one phrase played three times with equal
gaps, its last stroke landing on the 1 with the band) or groupings of 5s and 7s across the beat, each syllable on
its own drum (Ta = snare, Ka/Ki = high tom, Di/Gi = mid tom, Mi/Na = floor tom, Thom = kick). There are odd-meter
ones too: misra chapu (7/8) and khanda chapu (5/8). The "Konnakol snare" styles put the phrase on the snare: each group's
Ta an accent (a rimshot at the loudest), the other syllables ghost notes shaded by syllable, Thom on the kick; threes,
fives and sevens run across the barline (and are counted that way in the Say lane).

**Separate outputs (mix the drums in your DAW).** PercForge has 8 stereo outputs: 1 = main, 2 = Kick, 3 = Snare,
4 = Toms, 5 = Hats, 6 = Cymbals, 7 = Perc, 8 = Room (Space). The **Main / Out n** button under each bus name (and
**Room: ...** at the top) sends that bus to its own output instead of the main one. In REAPER: on the PercForge track
open the plugin's output pins (the "2 in 16 out" button), make the track 16 channels, then create a track per output
and send channels 3/4, 5/6 ... to them. An output the host doesn't use shows "(off)" and keeps playing on the main
output, so nothing goes silent. Glue works on the main output only; Master and the soft limit work on every output.

**A plugin on a bus.** Under each bus name, **+ Plug-in** puts any VST3 effect on that bus, after the bus's own EQ and
compressor, like an outboard insert on a desk: a compressor, a tape machine, TONE3000 with an outboard or tape capture.
The menu lists the VST3s in your plugin folders (**Other file...** for one elsewhere). Its window opens when it loads;
click the button again to open it, turn it off, swap or remove it. Which plugin and its settings are saved with the
project. If a plugin delays the sound (lookahead), the other busses wait for it and PercForge tells the host, so the
kit stays together. Plugins on busses work in the **VST3** PercForge, not the LV2 one (hosting plugins inside an LV2
can hang when the project closes, as with PedalForge's FX Loop).

## Multi-hit takes: one recording, a whole velocity-layered drum
Record one drum many times, soft to hard (10 to 100 hits, a little space between them), then press
**Import multi-hit take...** with that pad selected.
- PercForge finds every hit, cuts it cleanly (a soft hit that lands on a louder hit's ringing tail is still found)
  and measures how hard it was struck from the first 50 ms.
- Each hit gets a velocity (softest hit of the take = 15, hardest = 127) and goes into the bucket for that velocity.
- When you play, only the few hits recorded **closest to your velocity** take turns (never the same one twice in a
  row), and the level is nudged toward your exact velocity. So a velocity of 64 plays hits recorded around 64,
  not any hit from the Soft bucket.
- The pad is set to play the recording as it is: Synth 0, no drive, fold, crush or resonator. Turn them back up if
  you want to colour it.
- Replaces the pad's samples. The file and the cut points are saved with your project (the file is re-cut on load).
  WAV, AIFF, FLAC, OGG or MP3, up to 10 minutes. Stereo takes stay stereo (hits are found on the mono sum).

## Channel strip (per pad)
Every pad has its own strip, so the kick, snare, toms and overheads can each be shaped differently:
- **EQ**: Low (shelf at 100 Hz), Mid (bell, Mid Freq 200 Hz to 8 kHz), High (shelf at 8 kHz), each ±12 dB
- **Compressor**: Threshold, Ratio (1:1 = off), Attack, Release, Makeup, with a gain-reduction meter
- The pad's **Space** send comes after the strip, so the room hears the compressed drum.
- Loading a sound or a kit keeps the strip. Copy / Paste copies it. All at zero = no change.

**Glue** (next to Space and Master): one knob for a bus compressor on the whole kit, after the room.

## Sound design sections (per pad)
**Tone**: pitched oscillator
- Pitch; **Sweep** (+ falls into the pitch like a kick, - rises like a riser or drip) and Sweep Time
- Shape: sine up to squashed square
- **FM Ratio / FM Amount / FM Decay**: bells, clangs and metallic tones. Non-whole ratios like 3.47 sound haunted.
- Tone level and decay

**Noise / Metal**: snare wires, hats, cymbals, breath, crackle
- Noise level and decay; **Metal** (white noise to 808-style metal); **Grain** (smooth noise to sparse crackle)
- Filter and Resonance; **Filter Env** (+ starts bright and closes, - opens up) and its Env Time

**Motion**: things that move
- LFO Rate with LFO to Pitch (warble, vibrato), Amp (tremolo, stutter, growl at high rates) and Filter (wah, breath)
- **Repeats + Gap**: re-hits the sound (flam, clap, heartbeat, ratchet, chain rattle)
- **Chaos**: every hit varies a little in pitch, tone, length and timing

**Resonator**: a tuned ringing body. Res Pitch, Feedback (higher rings longer), Mix. Great for drones, ghosts and metal.

**Character**: Click (attack snap), **Swell** (fades in, and decays wait until it's done, so it sounds reversed),
Drive, **Fold** (aggressive wavefolding), Crush (lo-fi)

**Output**: Volume, Pan, **Space** (send to the global reverb), Velocity sensitivity

**Trigger**: MIDI Note (or **Learn**) and Choke group (pads in the same group cut each other off)

**Global**: Space Size / Dark / Level (one big shared reverb, up to ~12 s tails), Glue (kit bus compressor) and Master.

## Sound library (64 starting points)
- **Rock**: Rock Kick, Rock Snare, Rock Rimshot, Cross Stick, Rock Tom, Rock Floor Tom, Hat Closed, Hat Pedal,
  Hat Open, Crash, Ride, Ride Bell (acoustic), China, Splash, Tambourine
- **Jazz**: Jazz Kick, Jazz Snare, Jazz Tom, Jazz Floor Tom, Jazz Ride, Jazz Hat, Brush Tap, Brush Swirl
- **Metal**: Metal Kick, Metal Snare, Metal Tom, Metal Floor Tom, Trash Stack
- **Electronic Drums**: Kick, Punch Kick, Sub Boom, Snare, Fat Snare, Rimshot, Clap, Closed Hat, Open Hat, Cymbal, Ride Bell,
  Tom, Cowbell, Shaker
- **Electronic**: Zap, Laser, Blip, Glitch, Bit Noise, Ratchet
- **Horror**: Dread Boom, Heartbeat, Iron Bell, Ghost Swell, Bone Crack, Chain Rattle, Banshee, Metal Scrape,
  Hellgate Hit, Cave Drip, Creaking Door, Geiger Crackle, Whisper Breath, Doom Drone, Glass Shard, Tension Riser

## Build on Linux
1. Install the build tools (Ubuntu/Debian; see the VoxChain README for Fedora/Arch):
   ```
   sudo apt install build-essential cmake git pkg-config libasound2-dev libjack-jackd2-dev \
     libfreetype-dev libfontconfig1-dev libx11-dev libxcomposite-dev libxcursor-dev \
     libxext-dev libxinerama-dev libxrandr-dev libxrender-dev libglu1-mesa-dev mesa-common-dev libcurl4-openssl-dev
   ```
2. In this folder:
   ```
   cmake -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build -j$(nproc)
   ```
3. Installed to `~/.vst3/PercForge.vst3` and `~/.lv2/PercForge.lv2`. Rescan plugins in your DAW.

Standalone test app: `build/PercForge_artefacts/Release/Standalone/PercForge` (set MIDI input under Options).

## Code layout
- `Source/DrumEngine.h`: the sound engine, channel strips, reverb, glue and sample playback (plain C++, no JUCE)
- `Source/MultiHit.h`: finds and measures the hits in a multi-hit take (plain C++)
- `tests/run.sh`: engine tests (hit detection, EQ, compressor, velocity picking); `--full` adds sanitizers
- `Source/Sounds.h`: the 36 sound templates and 3 kits (easy to add your own)
- `Source/Params.h`: the table of per-pad controls
- `Source/PluginProcessor.*`: parameters, MIDI, kits, sample loading, saving
- `Source/PluginEditor.*`: the interface
