# CLAUDE.md

Five JUCE audio plugins plus REAPER scripts, in one repo. The owner uses Linux + REAPER, builds locally,
and shares Windows builds made by GitHub Actions. Keep explanations to the user short; give exact commands.

## Layout
- `CMakeLists.txt` top level: fetches JUCE 8.0.4 once, `add_subdirectory` for each plugin (`BUILD_<NAME>` options).
  Each plugin's own `CMakeLists.txt` also works standalone (its FetchContent is a no-op when the top level ran first).
- `PLUGINS_INSTALL_AFTER_BUILD` (ON) copies results into ~/.vst3, ~/.lv2. CI sets it OFF.
- Ninja job pools cap parallel work (`FORGE_COMPILE_JOBS`=8, `FORGE_LINK_JOBS`=2): `-j$(nproc)` on 32 threads ran out of RAM.
- `CMAKE_MSVC_RUNTIME_LIBRARY` = static, so Windows builds need no redistributable. Keep it.
- `.github/workflows/build.yml`: engine tests + Windows/Linux/macOS builds, uploads `plugins-<OS>` artifacts; a pushed
  `v*` tag publishes a release with one archive per OS and format (`.github/pack.sh`: VST3, LV2, AU, AAX-unsigned,
  Standalone; macOS packs tarballs in its build job) + one REAPER-scripts zip.
- Formats: VST3 LV2 AU AAX Standalone. AAX uses the SDK bundled in JUCE 8.0.4 (GPLv3 option; AAX builds are GPLv3),
  is built on Windows/macOS only (JUCE skips it on Linux) and lands unsigned in `AAX-unsigned/`: Pro Tools needs a
  PACE wraptool signature (owner's Avid/PACE account + iLok). The AAX manufacturer id = each plugin's
  PLUGIN_MANUFACTURER_CODE until a registered id is chosen; never change those codes (VST3 ids, saved sessions).
- `VoxChain/Source`: `VoxEngine.h` (all DSP, plain C++, real-time safe; reuses PedalForge's `pedal::Reverb`,
  `DelayLine`, `SmoothRandom` via the include path, so changing those changes VoxChain too), processor (parameters, presets in the plugin's own menu, not host programs: REAPER sent the program number back and undid them; mono fold-down; sidechain bus "Follow" for Tune), editor
  (hardware-look modules, meters; the first picture in `VoxChain/art/` is built in as the backdrop, none = a
  drawn night sky). Tests: `VoxChain/tests/run.sh` (`--full` adds ASan). Never rename its parameter ids
  (saved sessions/automation); new ones default to "no change" so old sessions sound the same.
- `PercForge/Source`: `Params.h` (parameters), `Sounds.h` (sound library / kits), `DrumEngine.h` (synthesis, modal
  body model, sample buckets, per-pad `PadStrip` EQ + compressor before the Space send, glue compressor; plain C++),
  `MultiHit.h` (multi-hit take detection + velocities; plain C++), `KitView.h` (all pads as a 3D drum kit: the model
  `PercForge/model/drumkit.obj` + `.mtl` is built in (generated: `tools/add_kit_parts.py` takes the Blender export `model/drumkit_core.obj`, moves Tom3 and the ride (`MOVES`) and adds FloorTom2, Crash3, China, Splash, Splash2, Stack(+Bottom), Cowbell, Tambourine with stands; after a new export save it as drumkit_core.obj and re-run; `tools/check_kit_overlaps.py` (in run.sh when scipy is there) must report 0 overlaps), objects matched to pads by name (kPieces), rendered by `common/Kit3D.h`
  (plain C++ software renderer, shared with PedalForge's guitarist: OBJ/MTL loader, orbit camera, banded multi-threaded rasteriser, ray pick; test
  `tests/kit3dtest.cpp`) into a cached image; zones are projected rings on each part's head; pads with no part = buttons
  under the kit; `Drummer.h` = the drummer who plays every hit (procedural figure + IK, plain C++; sits ~13 degrees back on two glutes
  on a flat cushion (`cylinder`), elbows swing out until the upper arm clears the chest, head on a visible neck (chest capsule kept below it) with jaw/nose/ears, big plain white eyeballs, thick eyebrows, a droopy moustache and a tuft under the lip; hair = 36 Verlet locks of 10 points (to the waist; each drawn as one tapered tube, `strand()`) over the whole scalp (`hair()`, crown 8 / upper ring 15 / low ring 13, parted away from the face, each point kept its own thickness off the cap, skull and face (`keepOffHead`), gravity + own shape (weaker toward the ends) + kept out of
  head/shoulders/back (torso capsule); keeps `update` drawing up to 6 s after the last hit while it swings); the hair steps last in `pose` (after arms/legs) and is kept out of torso, shoulders, both arms and hips (`hairInBody` test); knees turn about the hip-ankle line out of the snare/tom shells (`legObstacles`, `kneeTurn`, `legOverlap` test); drawn into the kit
  image with its depth, `tests/drummertest.cpp`; shown/hidden is the state property `showDrummer`; double kick: fast kick runs alternate feet, the left foot hops back to the hi-hat after 0.45 s or at once for a hat-pedal stroke, foot technique per stroke
  (`FootTech.h`: heel up / heel down / heel-toe slide / swivel from this foot's stroke gaps, `kSwivelGap` etc.; the drummer reads it
  as kicks come (`footStroke`): heel lift, slide up the board, swivel = heel turning around the ball of the foot (`yaw`);
  `classifyKicks` does the same for a whole groove, GroovesView marks it on the kick lane (sw / sl / hd, dot = left foot)), `expectKicks` = upcoming kicks from the Grooves preview so a run starts on its first kick); kit looks: `DrumKitView::setLook(key)` (key from the editor's `kitLookKey()`: the matching starting kit's name, else the
  kick's pack, else the built-in kit's category) recolours the view's own copy of the model (`model`, from `baseMesh()`:
  materials Base = shell, Skin.-tama = heads, cymbals, Material = hardware) and lifts the cymbals (not the hi-hat) with
  their stands stretched (`Mesh::transformObject` + `updateBounds`, then `aimDrummer`); "Multicam" = 4 fixed close-ups (`Drummer::closeUps`), state prop `kitMulticam`; camera = `CamState` (target, dist, yaw, pitch, f; `home` = the fitted start view as a centred camera, `mine` = the mouse one: drag turns, right/middle/shift drag moves the target, wheel = dist), `CamMode` free/orbit/face/far/director (state props `kitCam` / `kitShake`; a moving camera re-renders the kit every frame at draft quality, `drafting()`), `clearShot` tries angles until no kit part blocks the target (`Mesh::pick`), the director (`direct`, `heardStrike`) cuts by recent hits; drawn in flat colours (`render(..., unlit = true)`, no light or shading, no button); hit parts move like a cartoon (`KitMotion.h`, plain C++: damped springs per part, a hit adds speed; cymbals rock + wobble about the disk centre, near edge down first, hat a little, cowbell/tambourine shake from their top, drums squash and bounce; `still` = kit without them goes into the cached image, `layer` + the drummer are drawn together each frame only in the boxes that moved (`renderLayer`, `View::layer`); tested in drummertest "motion"); each cymbal gets its own shade of the cymbal colour (`setLook`, hash of its name); a "Play groove" button on the kit (`onPlay` -> `GroovesView::togglePlay`); "Names" / "Highlights" toggles (`setOverlays`, state props `kitNames` / `kitHits`; hover outline stays); a "3D" toggle (`set3dShown`, state prop `kit3d`): off = flat pads (`drawFlat`, all 32), images freed, no timer, Camera button hidden, `strike`/`say`/`expectKicks` do nothing; the animation timer stops while not `isShowing()`; the drummer feels it (`Drummer::feel`: energy from recent hits, a damped head spring kicked by kicks/loud backbeats = nod..headbang (`headBang`), a full-energy double-kick run spins the head round once per two beats (`headSpin`), the head drawn in its own frame `P.headUp`, mouth opens with energy, a stick twirl when it fits before that hand's next stroke (`Hand::gap`, `twirls`); tested in drummertest "feel")). `RealKits.h` (downloadable packs, kit builder slots ->
  pads, starting kits), `PackCatalog.h` (generated by `tools/make_catalog.py` from built packs: don't edit),
  `KitBuilder.h` / `MixerView.h` (bus plugins: `HostedBus` in the processor = `perc::BusInsert`, after the bus EQ/comp;
  latency compensated by `engine.busDelay`/`sendDelay` in `updateLatency()`; state child `BUSPLUGS`; VST3 build only,
  JUCE_PLUGINHOST_VST3 is a directory-level define in PercForge/CMakeLists.txt) + separate outputs: 8 stereo outs
  (main, 6 busses, room = `Engine::Outs`, index kNumBuses = room), the Mixer's Out buttons set `ownOutput` (state prop
  `busOut` "0100000"), used only while the host has that output enabled (`outLive`), else main. Drum replacement:
  `Trigger.h` (`TriggerLane`, onset + peak scan, plain C++, tested in perctest), input bus "Trigger" (not in AU/AAX),
  params `trig1Pad`.. appended last, event type 3 = play a pad, `TriggerView.h` on the Grooves page / `DrumView.h` / `GroovesView.h` (editor pages: Drum, Sound design, Build kit, Mixer, Grooves;
  `Grooves.h` = `GroovePlayer`, MIDI file preview on the audio thread (`queue()` = next pass, swapped in at the loop point: "Each loop" variation / surprise), sequences owned by the processor's `grooveKeep`; generator songs = sections (`generateSong`, saved as text in the user setting `genSong`); `BeatGen.h` = beat generator (styles as step strings, 12/16/24/32 steps a bar, short lines repeat; each style has a
time signature `num/den` (+ `groups` "223" for odd /8): `barQuarters`, `pulseSteps`, `lengthBeats`, `barStarts`, `meters`
(MIDI time-signature events); never assume 4 beats a bar; `GrooveSeq::barStarts` holds bar times; your own styles (`StepEditor.h`, "Edit steps"):
`userStyles()` numbered from `kUserStyleBase` (1000; `kEditStyle` 999 = being edited), look styles up with `styleOf(id)`,
never `styles()[id]`; saved as text in the user setting `userStyles`, a deleted one leaves an empty place; append styles only: the user setting `genStyle` stores the index; groups "Family: sub" (familyOf); fills (straight kinds 0-9 + triplet kinds 100-105 over a straight beat; 8/9 and 104/105 = rudiments via
`playRudiment` (sticking + accent group, 4 orchestrations), `addDoubles` = 32nd diddles on one spot per beat;
`forcedFill()` forces a kind for tests/demos; `fillFeel`, `pickFill` never repeats), variation
  rolled per `diceEvery` bars + extra on every `varyEvery`-th bar; `Settings::stops` (Stops: build-up, stop at end, stop-time,
  band hits, pushes; `buildUp` set by generateSong before a chorus), `dynamics` (part levels), fillLength 3 = pickup /
  4 = one hit, cymbal touches with their own Rng (half-open 23, chokes 28/29); `Style::feel` / `styleFeel()` + `Settings::feel` (laid back /
  pushed timing at the output), `Settings::follow` + `followPattern()` (kick from a MIDI file or heard: processor
  `setListening`/`heardHits`, Trigger input, host ppq; user setting `genFollow`), per-drum MIDI (`writeMidi(..., true)`,
  `*_per_drum.mid`, toggle `genPerDrum`); output stage: time-keeping cymbals get velocity pulse / jitter / drift from their own `human` Rng, `Settings::live`
  (fills rush via `StepHit::fillPos`, chorus pushes, verse sits back, breathing); loose chorus hats (kHalfOpen), the foot
  (kPedal) closes an open hat with nothing after it; live chorus rimshots (kRim, `human` Rng), `hatOpen` random walk per bar (`pedalRng`) turns offbeat hats half-open;
  drags = two soft grace notes (sub 0.5 / 0.75 of the step before) on some backbeats in ghost styles or loose playing, own `grace` Rng; fills: a `colour` Rng (rudiment fills excluded) turns some snare runs into press rolls (two bounces per stroke) and
  some tom accents into tom rimshots (kTomHiRim 50 / kTomMidRim 47 / kFloorRim 58 = the tom rim pads); styles "Metal: death" use explicit kRide + kBell lines (bow and bell as two voices); konnakol: `Hit::say` / `StepHit::say` / `GrooveSeq::Event::say` = static syllable text,
  `konnakolWord(n, i)` (groups 1-9) and `konnakolAt(pulses, steps, step)` (counted in each beat / odd group; long groups in
  eighths); konnakol styles (`Style::konnakol`, group "Konnakol") fill with `playKonnakol`: a tihai (3P + 2G = n + 1, the
  last stroke = the band's 1) or 5/7/3 groupings, each syllable on its own drum (`syllableDrum`); `Style::konnakolVoice` 1 = fills on the snare (accent/rimshot + graded ghosts, Thom = kick); `Style::sayGroup` n > 0 =
  syllables count in n-step groups running across bars, and short lines run across bars too (5s over 4); GroovesView draws a
  "Say" lane (toggle `sayButton`, user setting `showKonnakol`), StepEditor a "Say" row; `playWithLimbs` (live only, after the output stage: weaker hand/foot on every other stroke of fast runs, speed caps
  velocity, hands flam around the kick; tests of written patterns set `live = false`); `Settings::crescendo` (-1..1 over the section); song text has 19 fields (older: live off, no crescendo); `Settings::part` (Part: Intro, Verse, Chorus, Bridge =
  half-time, Breakdown, Outro = last hit, Count-in = sticks) changes how any style plays; character (`Settings::loud` -1..1 levels + cross-stick/rimshot backbeats, `ghosts` / `cymbals` < 0 = the style's own else 0..1, `push`
  -1 laid back..1 pushed over `feel`, `loose` -1 machine..1 loose wobble, `hats` -1 closed..1 washy; defaults = as written, song text 25 fields
  (older read with defaults), tested in perctest `testCharacter`); GroovesView: one panel (user setting `genView` 0; 2 = "More settings" = the old rows, `layoutGenerator`, button `moreButton` in the top
  row; `inView` decides what shows): top row style / part / length / `drummerBox` (start shapes `kDrummers`) / tempo, then the song rows
  (`layoutSongRows`; click a section = the shape edits it, `editingText()` says which; each section box draws its own small shape, `shapeOf`), then
  `GrooveCharacter.h`: `Radar` (drummer shape: busy = variation, ghosts, fills, swing, cymbals, loud; dashed = the style), `AxisSlider`s
  push / loose / hats, `StepChoice` fill size (the groove map was removed: the owner prefers the shape); GroovesView "Make a whole song" (9-, 12- and
  13-field song texts still read; older ones play without part dynamics); grid edits: `Settings::edits` (`GridEdit` beat/note/vel,
  vel 0 = take out, `applyEdits` after everything in `generate`), `Settings::kickBeats`/`kickLen` = the section's own follow
  pattern (else the shared `followPattern()`); song text 28 fields (26 = "k<len>:<beats>" or "-", 27 = "e<beat>:<note>:<vel>,..." or
  "-", 28 = "p<poly>:<voice>" or "-"; older read without); polyrhythms: `Settings::poly` (index into `polyrhythms()`, append
  only: tuplets n over m beats, groupings of n steps across bar lines, polymeter = the voice's own line looped in n steps)
  + `polyVoice` (`polyVoiceName`), `addPolyrhythm` after `playWithLimbs` (the voice's own hits outside fills make way;
  no count-in), GroovesView `polyBox` / `polyVoiceBox` in both views; perctest `testPolyrhythms`; exact float compares go
  through `common/FloatCmp.h` (`fcmp::isZero/same/differs`: the builds use JUCE's -Wfloat-equal); generator undo/redo (`history` of `GenState`, `remember` in regenerate: changes within 0.7 s join, `stepHistory`), Favourites menu (user setting `genFavs`: "bpm or host|name|groove text" lines); Practice (processor `practiceOn` + `practiceRing`: each incoming note-on with the groove time at its sample, read by `readPractice`; GroovesView matches it to the nearest groove note of its family (`practiceFamily`) in the last few seqs, marks + per-lane `laneMs`, `practiceZeroMs` = user setting `practiceZero`); full-screen notes picture (`setBigRoll`, the editor gives the page the whole window, `onBigRoll`); lane M/S in the notes picture (`laneButtonAt`; processor `laneMute`/`laneSolo` -> `laneSilent` filters groove-preview notes only; `heardOnly` = the dragged file without them); GroovesView: a click in the notes lanes (generator only, `gridSpotAt` / `editGrid`, snapped to the
  section style's steps) adds / takes out / undoes, right-click `gridMenu` (add a lane: `extraLanes`, undo), the header row
  moves the cursor; tested in perctest `testGridEdits`; Jam tab (`JamView.h`, `jamMode`): the processor's `jam::Session`
  (`JamSession.h`, ticked by the processor's 20 Hz timer, so it runs with the window closed): `Jam.h` = `Ear` (audio
  thread: 10 ms hops of onset strength, low onsets, level from the Trigger input; trigger lanes and "follow by ear" are
  skipped while listening), `analyse` (tempo by autocorrelation + prior, tatum, straight / triplet by how tatum strengths
  group, bar by tatum-strength correlation incl. two-bar repeats: 4/4, 3/4, 6/8, 5/4, 7/8 223/322, 9/8, 5/8, shuffle; the
  1 = the first note after a silence, else kept, else strongest; the grid from the last ~3.5 s), `Conductor` (comes in
  after 2 bars and 3.5 s of a steady reading, follows drift, stops on 0.3 s of silence or no new note for 1.5 bars,
  changes bar after 1.5 s of a new reading), `Drive` + `Lock` (audio thread: starts the queued pass on the next 1 with a
  negative start time; `countSeq` = counted in: starts the intro now and writes the grid, its 1 = now + early, `countStart`, keeps the groove's quarters on the heard grid via `GroovePlayer::setRate` (+ seek on big errors),
  `early` = latency); Session: style per meter (`stylesFor`: liked for that meter, the generator's style, then the
  list), 4-bar passes queued each loop (busy -> variation/ghosts, accents -> `kickBeats`), "Keep this" (`Kept`, user
  settings `jamKept` / `jamLiked` / `jamKick` / `jamBusy` / `jamLive` / `jamEarly`), "Something else"; counted in (`Session::countIn`, default; `meters()` append only, `readingFor`, user settings `jamCount/jamBpm/jamMeter/jamAlone/jamClick/jamStop`): `makeIntro` = count-in bar + `aloneBars` bars (soft hats), the first pass queued 0.2 s before they end from `feelOnGrid` (accents/busy on the known grid), passes re-read the last 2 bars; stopping (both modes) = no note for `stopBars` bars + 0.5 s silence (0 = never); after a pause the first note is the new 1 (`lastNoteHop`); `tests/jamtest.cpp`
  (`testCountIn`; Karplus-Strong riffs in every meter, play-along timing, drift, pause/resume, the session); konnakol for MIDI files: `loadGroove` gives each stroke `konnakolWord(grid, step)` counted inside its beat (grid 4 / 3 / 8 / 6 picked per beat, the simplest that fits); konnakol strip: the editor
  passes the syllables around now (`GroovesView::sayShown`) to `DrumKitView::setSayLine` (`drawSayStrip`: flat, time past a now line, three rows by `konnakol::rowOf`: Ta / k-g / the rest, also in the Say lane `kSayH`); `Konnakol.h` = formant speech synth (`Voice`, `Speaker`, `shapeOf`), `GroovePlayer::Hit::say` -> processor `speaker` on the main out at `speakLevel` (the kit view's `konnakolButton` / `speakButton` "Out loud" -> `onKonnakol` -> `GroovesView::setKonnakol`; GroovesView's own say/speak toggles stay hidden as the state, user settings `showKonnakol` / `speakKonnakol`), perctest `testKonnakolVoice`; live konnakol for incoming MIDI (a host track, e-drums) while no groove previews: `beatgen::LiveCounter` (grid per stroke, the beat's earlier grid first; song ppq while playing, else the first note after 2 quarters of rest = Ta at the host tempo), processor `liveSayRing` -> the editor's strip, said through `speaker` (perctest `testLiveKonnakol`); the recorded voice zip `PercForge-konnakol-voice.zip` (the owner's voice) is on `kits-2` since 2026-12-24 (uploaded by a one-off workflow on a throwaway branch, so no audio in git; a 404 still gets its own message): `tools/make_voice_pack.py take.wav` cuts one recording (10 plain + 10 accented syllables, split by pauses) into `<syllable>.wav` / `<syllable>_loud.wav` + pack.json; the recorded voice = pack `konnakol-voice` (`PercForgeProcessor::kVoicePack`, `PercForge-konnakol-voice.zip` on `kits-2`, uploaded by hand: Ta.wav .. Nu.wav + `_loud` accents + pack.json; also via Install from zip): `wantVoice` loads it or downloads it with the kit job, `loadVoice` -> `konnakol::Recorded` (kept in `voiceSets`), `Speaker::setRecorded`; a take plays for its syllable (`TakeVoice`, cut at 1.6 x the gap, accent take when velocity > 0.8), the synth for missing ones; perctest `testRecordedVoice`; the notes picture's time view (`viewFrom/viewTo`, `xAt`/`secAt`, wheel zoom round the mouse, ctrl/shift/sideways wheel scroll, middle/alt drag pan, ctrl+middle zoom, the scroll bar `scrollBarRect` with zoom ends, Home / double-click = all, `followPlayhead`); deterministic
  per seed; GM notes), `Presets.h` = Drum page section / Mixer / Humanize presets as
  "id=value" strings (applied over the section's reset by `applyValues`) and e-drum `midiMaps()` (incoming note -> pad note,
  processor `noteMap`, state props `midiMap`/`midiMapName`; Learn adds an entry instead of changing the pad's note; poly aftertouch chokes; e-drum hi-hat: once CC4 is
  heard (`hatPedalSeen`), a live open-hat note plays pad 6 / 19 (half) / 4 by the pedal (`livePadForOpenHat`, event type
  3), and `Engine::setHatPedal` closes ringing open hats when the pedal shuts (`kHatShut` 0.88); groove hits unaffected), `Humanizer.h` = live
  timing/velocity humanize of all incoming MIDI + previews (params `humOn`, `kHumanSpecs`; its lookahead is reported as latency only while on; song stopped or host recording = live: no timing delay); DrumView draws
  `perc::HitPreview`, an offline render of one hit). Cymbals: `Engine::plateOf(pad)` groups pads per cymbal (pad indices, hats = kHatPlate);
  a new stroke `duck`s tails on the same plate, steals fade 150 ms, hat chokes 35 ms, `setStroke` = per-stroke tone tilt +
  pan (`strokeVariation`; snare/tom busses get a smaller version); `realCymbals = false` / `strokeVariation = 0` give the old behaviour for A/B renders. "Play harder": params `harder` and
  `bus<b>_harder` (appended last, -50..50 %, 0 = as played) -> `Engine::harder` / `busHarder`, scale the velocity in
  `triggerPad` (so harder takes are picked); Mixer page knobs. `snareBuzz` (appended, 0 = off): kick/tom hits feed
  `Engine::renderBuzz` (band-passed noise shaken at ~190 Hz into the snare bus); `loadRecipe` sets 0.35 if still 0. `cymbalSpots` (appended, 0 = off; `loadRecipe` sets 0.5 if still 0): `Voice::setSpot` per cymbal/hat stroke = a
  short comb (0.1-0.5 ms, +-0.45) + low shelf by spot (edge/bell), the comb delay swept by a decaying 3-6 Hz wobble (hats
  barely), level-normalised; tested in perctest `testCymbalSpots`. `kickPunch` (appended, 0 = off; the death metal Mixer preset sets 0.75): `Engine::renderPunch` = per kick-bus hit a
  sine swept ~160 -> 48 Hz (tau 16 ms, decay 110 ms) + a 3 ms band-passed click at 3.5 kHz into the kick bus before its
  EQ/comp, two alternating layers. MIDI In: globals `inNoteShift` (int, -48..48), `inVelScale` (%), `inVelOffset` + per-pad specs `inVelScale` / `inVelOffset`
  (appended last, gTrigger, so `kNumShapeSpecs` = 11 = the specs after the strip) applied in processBlock to incoming note-ons
  only (`shiftedNote` before Learn / noteMap / aftertouch, `inVelocity(pad, v)` = v x kit % x pad % + offsets; never the
  groove preview or trigger hits); UI: Build kit page row MIDI IN, Sound design toolbar steppers. Per-pad spec `width` (appended, gShape; 0 = mono, 1 = as recorded, 2 = wider) scales
  `gainS` (the hit's side); global `monoBass` (Hz, appended, 0 = off; death preset 120) = a 2nd-order TPT high-pass on
  the side of the kick (0) and toms (2) busses after their inserts (`monoBassState`). Mixer: the five kit-wide sliders
  have their own row. Packs come as Lite (premixed stereo) and Full (`make_packs.py --full`:
  per-mic-group files close/oh/room -> `Sample::mics`, mixed by the pad's `micClose/micOH/micRoom` + global `micClose/...`). Packs are built
  outside git by `tools/make_packs.py` (FLAC), then `tools/pack_to_ogg.py SRC OUT --q 4` makes the Ogg Vorbis packs that
  ship (`rr_for`: hi-hat closed/pedal and ride bow keep up to 8 takes; the processor's `maxHits` loads 64 / 32 of them;
  ~3x smaller, same level: each hit's original `peak` is in pack.json -> `Sample::sourcePeak`, used for kit levelling;
  re-run `make_catalog.py` on the Ogg dirs for the sizes) and live on the GitHub release `kits-2` (pack `vcsl` = cowbells/tambourines from github.com/sgossner/VCSL, CC0, Lite only; a pack that fails to download leaves its slots on the generated sound, the rest of the kit still loads), built and uploaded by
  `.github/workflows/packs.yml` (the owner approved it; runs when `PercForge/tools/packs-release.txt` changes); the kit choice is saved under `KIT`. 32 pads: 0-15 = kit slots (`kNumBasePads`), 16-31 =
  articulations/extra pieces derived per kit (`extraPad()` in Sounds.h). Their params come after `glue` in the host order, "My sounds" (editor header, `showSoundsMenu`): the whole state (`getStateInformation`) saved as
  `<user app data>/PercForge/Sounds/<name>.pfsound`, loaded with `setStateInformation` + `selectPad`/`setPage`; `HardwareLook.h` (a copy of MasterForge's
  plus PercForge's section colours: keep in step), backdrop = first picture in `PercForge/art/`, processor (`importTake`: slices saved as
  file + start/end/vel in `SAMPLES`), editor. Host parameter order: original per-pad specs, globals, then specs from
  `kFirstStripSpec` and `glue` (version hint 2). Append new specs at the end of `kSpecs` only.
  Tests: `PercForge/tests/run.sh` (`--full` adds ASan).
- `PedalForge/Source` (most active):
  - `PedalParams.h`: modules (pedal types), the per-type parameter table `kParams` + `ParamIndex` enum,
    `inactiveReason()` rules, presets, the library `kCategories`, slot knob mapping (`typeKnobs`, `toNorm`/`fromNorm`).
  - `BoardModel.h`: the board tree (`board::Chain` of pedals and splits; splits nest), its text form
    (`"0 3 [1: 4 5 | 7] 2"` = slots, `[split: path A | path B]`) and edits. Plain C++.
  - `PedalEngine.h`: every effect + the `Engine` (compiles the board into a flat program; snapshots swapped
    lock-free). Plain C++, no JUCE, real-time safe. Also `TunerFeed` (decimated input ring for the tuner).
  - `Snapshots.h`: MIDI assignment of the 8 snapshot footswitches (lock-free match for the audio thread). Plain C++.
  - `PolyTuner.h`: strum tuner analysis (all strings at once, or single note) and the tunings list. UI thread only.
  - `Chords.h`: chord names from the tuner feed (notes by partial salience, then pitch-class sets matched to shapes;
    UI thread; `Detector::Options`: note range from the tuner's tuning, `powerChords` drops faint 3rds). Shown by the header's
    `ChordView` (click = `ChordPanel` call-out: the chord on the neck via `placeOnNeck` in the tuner's tuning, user settings
    `showChords` / `chordPower`) and on the tuner screen;
    the processor keeps the feed on while either listens (`setTunerListening` / `setChordListening`).
    `tests/chordnametest.cpp` (strummed Karplus-Strong shapes, >= 90 % over other plucks). `tests/chordtest.cpp` is the Harmonizer's.
  - PLAYER screen (`PlayerView` in PluginEditor.*, header button PLAYER, user settings `playerShown` / `playerHand`;
    over the library + board strip, under the tuner): `GuitarEar.h` reads the tuner feed as it comes
    (`TunerFeed::readNew`, processor `setPlayerListening` / `tunerReadNew`): pick strokes (HF attack 2.2x its recent
    level, re-armed when it falls back, velocity 15 ms on), single notes (`PitchTracker` on the 8 kHz feed, >= 38),
    chords (Chords.h on the ring 0.2 s and 0.55 s after a stroke; >= 3 notes = Chord, else NotChord = solo mode).
    Techniques from the exact pitch (`followPitch`, `midiExact` every ~8 ms, reference = the picked note): a new semitone
    reached within 45 ms of leaving the note and held 2 readings = `Legato` (hammer-on / pull-off / slide step; quick
    steps = slide in the view), else a glide above it = `Bend` (semitones; vibrato = a small wobbling one, 0 = let go);
    `Muted` = the stroke fell > 80 dB/s (palm mute). Picked `Note`s only within 0.25 s of an attack. Guitarist: `bend()`
    pushes the lead finger (highest fretted string, solos only) across the board (high strings toward the low E) and kinks
    its string, `fret(.., legato)` moves faster, `palmMute()` rests the hand at the bridge. Solos stay in position
    (`forNote`: 4 frets + stretch, moving the hand costs more than changing strings; `forNoteOnString` for legato).
    `Fingering.h`: chord -> shape (E/A movable shapes per `Kind` + open chords, scored by the bass heard), note ->
    string/fret near the hand (`forNote`); both in the tuner's tuning (`fingering::Tuning`, top six strings: shapes
    found in standard shifted by the high string, then `retune`; power chords = `forPower`: root on the heard bass, 6th/5th string, low frets;
    with "Prefer power chords" (user setting `chordPower`) major/minor chords use it too). A fretboard strip under the
    3D view shows what is pressed (`drawNeck`, shared with the CHORD panel); the view is opaque (background baked
    into the frame); fps in the corner (`perc3d::FpsMeter` in common/Kit3D.h, also on PercForge's kit view). `Guitarist.h` (plain C++, renders with `common/Kit3D.h`): guitar frame
    (`frameAt`: leans with the body, neck raised for solos/energy), fretting hand solved per shape in guitar-local
    coords (3-bone fingers by grid search, barre, thumb behind the neck), blended 85 ms with a lift; pick strokes;
    the drummer's feel (energy, head spring, spin on fast chugging, mouth) + hair (keep in step with Drummer.h);
    windmill after an accented chord left ringing 0.7 s; hidden = no timer, no listening; minimised or under the tuner screen (`coveredBySibling`) = listens but draws nothing; `setCloseUp` drops the hair for the Hand camera. Drawn flat
    like the drum kit, no outlines (`PlayerView::render`); mouse: drag = turn, right/middle/shift drag = move, wheel =
    zoom, double-click = reset (`viewYaw/viewPitch/viewZoom/viewPan`). Hand: knuckles ~2 cm apart (`kKnuckleGap`), joint creases
    + nails (materials Nail, Knuckle); guitar body / guard / headstock are smoothed outlines (`extrude`, `smooth`). `tests/guitartest.cpp` (+ `guitartest_player.inc`).
  - `BoardLayout.h`: pedalboard geometry for any split tree (rows, cables, drop targets, scrolling). Plain C++.
  - `PedalGraphics.h`: drawing helpers (enclosures, skinned enclosures, knobs, cables, footswitch).
  - `PedalFace.h`: what each pedal shows and where (every control on the pedal: big knobs, minis, toggles, selectors),
    each type's width (`widthUnits`, fed to `BoardLayout::slotWidth`) and engage switch style. Plain C++, `tests/facetest.cpp`.
  - `Skins.h`: pedal skins = folders of pictures in `<user app data>/PedalForge/Skins/<name>/` (`delay.png`, ...: the
    module's shortName lower-cased; `pedal.png` fallback; `colours.txt` settings: colour, `.switch`, `.font` (TTF in the skin), `.label`, `.title` colour; `<pedal>.title.png`). The chosen skin is a user
    setting (`PropertiesFile`), not plugin state. `PedalForge/skins/Faces` is the owner's skin.
  - `PluginProcessor.*`: parameters (APVTS), board edits, state + old-session migration, presets, FX-loop
    hosting (one per FX Loop slot), amp presets, tuner settings.
  - `PluginEditor.*`: the pedalboard UI (library panel, drag and drop, tuner screen).
  - Rhythm pedals (Slicer, Step Filter, Arpeggiator): `BeatClock` + `stepAt` follow `Context::ppq` (host song position
    while playing, -1 = own time); 16-step patterns; tests in `tests/rhythmtest.cpp`.
  - Synth & Lo-fi pedals (PedalEngine.h, shared `AttackDetect`, `polyBlep`, `Osc`): `BitCrusher` (bits as a float,
    sample-and-hold rate, tone LP, mix, volume), `RingMod` (carrier fixed or the tracked note x interval, LFO in octaves,
    level kept at any mix), `Freeze` (`alwaysRun`: records while off so switching on grabs what rings, else arms for the
    next note; 0.4 s captures played as 4 random-start Hann grains per side; Hold / Every note / Stack (3 layers, older
    ones sink x0.7 with Fall); Fall in Hold = only at switch-off), `GuitarSynth` (One at a time: PitchTracker -> osc +
    sub, glide in pitch, amp follows the input; each pick restarts the tracker (`setHop` 3 ms readings, `setFastStart`) and the
    synth stays quiet until the new pitch is read (<= 60 ms) instead of playing the old note; synthfxtest checks how soon;
    Chords: 49 semitone band-passes (Q `kBandQ` 13) E2..E6 at ~12 kHz, local peaks not
    explained as overtones of a lower note, up to 6 voices, sub under the lowest; shared resonant LP swept by each pick).
    `tests/synthfxtest.cpp` measures each (levels, tones by Goertzel, chords found).
  - `tests/`: engine tests (g++ only), `tests/reference/reverb_v1` = previous reverb for A/B measurements.
- `SynthForge/Source` (MIDI instrument, GarageBand-style sounds; see SynthForge/README.md for the pack roadmap):
  - `Models.h`: `ModelId` (Piano, Organ, Strings, Choir, Bass, Pad) and `kModels` (each model's 6 knob names + defaults).
  - `Dsp.h`: oscillators (rotating sine, polyBLEP saw), SVF, one-pole, noise, `ScopedFlushDenormals`.
  - `Piano.h`, `Organ.h` (+ `OrganBus`: drive, rotating speaker), `Strings.h`, `Choir.h`, `Bass.h`, `Pad.h`: one voice
    struct per model. Piano = modal: per partial (stretched, B by register) a fast "prompt" mode + one per string
    (1/2/3 strings by register, detuned) = two-stage decay + beats; hammer corner fc rises with velocity/Hardness
    (velocity -> brightness), strike-point comb, soundboard response `board()`, sigma = s0 + b3 f^2; knock = pulse +
    felt noise through 8 body resonators; dead high modes dropped per block. `Voice::release(.., force)`: piano damper
    (`damperSeconds`, keys >= 89 undamped, felt thud); all-notes-off / re-strike pass force. Choir = 6 singers, each a
    Rosenberg glottal pulse (polyBLEP closure) + flow-gated breath into a 5-formant cascade (bass/tenor/alto/soprano
    vowel tables by note, per-singer tract length), `tractPower` evens vowel loudness. Bass with Glide > 0 is mono (`Engine::mono()`, held-key stack, `BassVoice::glideTo`); the level
    and engine tests play basses as one note (C3), everything else as a chord. `Sampler.h` = Your Samples (model
    kSampler): `SampleSet::build` from RawSamples (note from file name, C4 = 60; same note = velocity layers; WAV loops
    or a crossfade loop; levelled on load), `SamplerVoice`; the processor reads files on a ThreadPool, swaps
    `engine.samples` (atomic pointer) and keeps old sets alive a minute; state prop `samplesPath` (no audio in the
    project); leveltest skips kSampler sounds, enginetest uses a generated set.
  - `SynthEngine.h`: voices, shared envelope, sustain pedal, `modelGain`, reverb, `Engine`. Plain C++, real-time safe.
  - `Packs.h`: packs of sounds (model + knobs + attack/release/space + `trimDb`); `allSounds()` order = host programs.
  - `PluginProcessor.*` (params `model`, `m1..m6`, `attack`, `release`, `space`, `volume`, `duck` appended: side input
    "Kick (duck)" (`makeBuses`, off by default, not in AU/AAX) ducks the output), `PluginEditor.*`
    (plates over the artwork: first picture in `SynthForge/art/`, none = night sky). `HardwareLook.h` is a copy of
    MasterForge's (knobs, LED buttons, LCDs) plus one colour per instrument (`Colours::forModel`): keep them in step.
  - `Progressions.h`: ~240 chord progressions in 20 style `groups()`, written as Roman-numeral text in `entries()`
    (parsed once: `bVII7`, `ii7b5`, `#ivo7`, `V_3` = slash bass, `IV_V` = key-degree bass, `:8` beats, `=2` default,
    `!` = a form that keeps its bars); progIndex/progRhythm are saved: append progressions and rhythms only. `qualities()`
    marks notes a voicing may drop (`?`). `voicings`: candidates per chord (E3..G5, root/5th may go, no low clusters,
    spread) chosen for the whole loop by dynamic programming (least movement, top voice weighted); rhythms,
    `ProgressionPlayer` (audio thread, loops, releases held notes on stop; notes join the incoming MIDI in processBlock).
    `ChordsPanel.h`: the CHORDS button's panel over the knob plates (progressions in one sub-menu per group, preview,
    drag MIDI with chord-name markers; state props `progIndex/progKey/progRhythm/progLength`). Tempo = host BPM, else 110.
  - `tests/`: `enginetest.cpp` (every model), `leveltest.cpp` (every sound at -23 dB), `progtest.cpp`, `render.cpp` (`run.sh --render`).
- `MasterForge/Source`: `MasterParams.h` (parameter table `kSpecs` + enum `P`, presets; plain C++), `MasterEngine.h`
  (EQ, 3-band LR4 dynamics + width, 4x oversampled saturation/air, true-peak look-ahead limiter, BS.1770 loudness,
  spectrum feeds; plain C++, real-time safe, constant latency reported to the host), processor, editor.
  `HardwareLook.h` = a copy of VoxChain's `VoxLook` (keep the two looks in step); backdrop from `MasterForge/art/`.
  Param ids are stored in sessions: never rename/remove, append at the end of `P`/`kSpecs`.
  `MasterForge/tests/run.sh` (engine tests, `--full` + sanitizers, `--render [mix.wav]` presets/clicks/aliasing).
- `common/PluginSlot.h`: one hosted VST3 (load/unload, window, menu, save/restore as a `PLUGIN` state child, before/after
  choice, latency report via `onChange`); used by VoxChain and MasterForge (`plug`, the header's **+ Plug-in** button).
  Their CMakeLists have the directory-level JUCE_PLUGINHOST_VST3=1 too; LV2 builds refuse to host (`canHost`).
- `tools/screenshots/` (`-DFORGE_SCREENSHOTS=ON`, targets `<Plugin>_Shot`): opens a plugin's editor in memory (no screen) and runs steps
  `size:WxH click:TEXT choose:ITEM wait:MS input:FILE.wav state:FILE shot:FILE.jpg` (audio runs on a thread); makes `docs/screenshots/`.
- `reaper/`: `Keep odd/even notes in MIDI selection.lua`. (The old humanizer JSFX now lives inside PercForge.)

## Build / test
```
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j$(nproc)    # all plugins (needs network once for JUCE)
cmake -B build -DBUILD_VOXCHAIN=OFF -DBUILD_PERCFORGE=OFF -DBUILD_MASTERFORGE=OFF -DBUILD_SYNTHFORGE=OFF  # just PedalForge
PedalForge/tests/run.sh            # quick engine tests (~1 min)
PedalForge/tests/run.sh --full     # + dimmed-controls scan (~4 min) + ASan
PedalForge/tests/run.sh --reverb   # reverb metrics new vs reference + before/after renders
VoxChain/tests/run.sh              # VoxChain engine tests (seconds)
SynthForge/tests/run.sh            # SynthForge engine + level tests (seconds)
MasterForge/tests/run.sh           # MasterForge engine tests (--full: sanitizers, --render: presets on a mix)
PercForge/tests/run.sh             # PercForge engine tests: multi-hit detection, strip, glue (seconds)
```
Show compile errors compactly: `cmake --build build 2>&1 | grep -E "error" -A3 | head -80`.
Linux build deps are listed in README.md. If JUCE can't be downloaded in a sandbox, the engine tests still run.

## PedalForge rules (things that break silently)
- The board is **generic slots**: up to 24 slots (`kMaxSlots`), each holds any pedal type, and 8 splits
  (`kMaxSplits`, nesting depth 3 in the UI). Host parameters are `s{n}on`, `s{n}k{k}` (14 knobs per slot,
  normalised 0..1, `SlotParam`: name/text follow the slot's type, e.g. "P3 Delay Time") and `j{n}_<splitParamId>`.
  Never rename or remove these ids or the global ones (`inGain`, `outGain`, `width`, `balance`, `trails`, `tuner`).
- The state stores `board` (text form) and `types` (one module number per slot). `kParams` order must match
  `ParamIndex` (static_assert); its ids are still used inside presets and for migrating old sessions
  (`migrateOldSession`: the old one-pedal-per-type sessions with `order`/`lanes`), so never rename them.
  A knob's position in `typeKnobs()` is its slot knob number: append new params of a type at the end of that type.
- `ModuleId`: append new pedal types **at the end only** (saved `types` store module numbers). Then update
  `kModules`, `kOnParam`, `kCategories`, `face::kMain` and `face::kDefaultSwitch` (PedalFace.h), the editor's
  `displayText`, `makeModule()`. A type has at
  most 14 knobs (`kSlotKnobs`). Split/merge params belong to pseudo-modules `kSplitBlock` (-2) / `kMergeBlock` (-3).
- All board edits go through `applyBoard()` (processor) -> `Engine::setBoard()`. The old `setLayout`/`setOrder`/
  `setLanes` API remains for the old tests only.
- Tuner: the `tuner` parameter mutes the output (if "Mute while tuning") and the editor analyses `TunerFeed`.
  `tests/tunertest.cpp` checks every string of several tunings within about 1 cent; keep it passing.
- Every control that has no effect in some setting needs a rule in `inactiveReason()`; the UI dims it and shows
  the reason. `tests/verify.cpp` (in `--full`) proves the rules: it must report 0 mismatches.
- Audio thread (`Engine::process`, module `process`): no allocation, no locks, no logging. UI -> audio via atomics;
  the board via immutable snapshots (`Engine::setBoard`: atomic pointer swap, the UI frees old ones after the audio
  thread acknowledges them, `collectGarbage`).
- Zero added latency except the hosted plugin in the FX Loop. Its latency is reported to the host, applied to the
  loop's own dry path, and compensated on the other path when the loop sits on Path A/B.
- FX Loop in the LV2 build: JUCE runs its own message thread there, so deleting a hosted JUCE plugin (TONE3000)
  deadlocks on project close (our thread waits for its MessageManagerLock, which waits for REAPER's main thread,
  which waits for us). Users must use the VST3 PedalForge for the loop (README says so). The loop pedal is double-wide
  (`widthUnits`), its screen is `gfx::drawLoopScreen` fed by `loopHead` / `loopChains` (PluginEditor.cpp).
- Building in Claude's sandbox can't write `~/.vst3` / `~/.lv2`: the install step fails silently. Tell the user to copy
  `build/<P>/<P>_artefacts/Release/{VST3,LV2}/*` there.
- FX Loop hosting: `JUCE_PLUGINHOST_VST3=1` must stay a directory-level `add_compile_definitions` in
  PedalForge/CMakeLists.txt (a target-level define wasn't enough). The audio thread only `tryLock`s the hosted
  plugin; close a slot's loop window before destroying its instance. Amp presets call `setStateInformation` without the
  lock on purpose (VST3 allows it; locking would blast the clean signal during the swap).
- Levels: effects are calibrated to unity / matched wet levels (`tests/unity.cpp`). Keep new types level-matched
  to existing ones (the reverb types were matched to the previous engine with `rvmetrics`).
- Snapshots (8): stored in the state under `SNAPSHOTS` (normalised values per param id + `t<slot>` = pedal type;
  a slot whose type changed is skipped on recall). Host parameter `snapshot` is appended last in `createLayout()`
  (keep it last). MIDI/automation only set atomics; switching happens on the message thread (processor `Timer`).
  New pedals/splits are written into every stored snapshot (`snapshotsAdopt`), duplicates copy theirs.
- Keep presets' `settings` strings using real param ids; `pathA=` / `pathB=` list module numbers for routing.

## SynthForge rules
- Append only: new `ModelId`s, sounds (`allSounds()` index = saved program number), packs and parameters go at
  the end. Never rename the param ids. A new model: `kModels` entry, a voice struct, the two `switch`es in `Voice`.
- Every new sound must pass `tests/leveltest.cpp` (within 1.5 dB of -23 dB): run `./bin/leveltest --suggest` and
  copy the trim into `Packs.h`. Retune `modelGain` only when a whole model is off.
- Before finishing: `SynthForge/tests/run.sh` (also checks CPU: 8 notes under 25 % of a core).

## Style
JUCE style: 4 spaces, a space before `(` in calls, `juce::` qualified, braces on their own lines for functions.
Comments explain *why*, briefly. UI text: plain language for a guitarist, no jargon.
Before finishing a change: run `PedalForge/tests/run.sh` (and `--full` if params/rules changed); if UI or
processor code changed, build the plugin.
