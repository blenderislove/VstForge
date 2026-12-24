# VstForge

Free audio plugins for **Windows, macOS and Linux** (VST3, AU, LV2 and standalone).

[![Support me on Ko-fi](https://img.shields.io/badge/Ko--fi-buy%20me%20a%20coffee-ff5e5b?logo=ko-fi&logoColor=white)](https://ko-fi.com/frogstomp__)

## PedalForge: guitar pedalboard

The pedals a NAM capture or an IR can't do: 22 pedals (modulation, delay, reverb, wah, harmonizer, bass, slicer,
step filter, arpeggiator, guitar synth, ring mod, bit crusher, freeze, ...) in any order,
parallel paths, 8 snapshot footswitches, a strum tuner and an FX Loop that hosts your amp plugin (e.g. TONE3000).
No latency of its own. It names the chord you play (in your tuning, power chords too), and the PLAYER screen has a
guitarist who plays along with you: your strums, your chord shapes, your solos. [More](PedalForge/README.md)

![PedalForge](docs/screenshots/pedalforge.jpg)

<p>
<img src="docs/screenshots/pedalforge-synth.jpg" width="24%" alt="PedalForge Synth and Lo-fi pedals: Guitar Synth, Ring Mod, Bit Crusher, Freeze">
<img src="docs/screenshots/pedalforge-rhythm.jpg" width="24%" alt="PedalForge rhythm pedals: Arpeggiator, Step Filter, Slicer">
<img src="docs/screenshots/pedalforge-harmonizer.jpg" width="24%" alt="PedalForge Harmonizer, playing chords">
<img src="docs/screenshots/pedalforge-tuner.jpg" width="24%" alt="PedalForge strum tuner">
</p>

PLAYER: a guitarist plays what you play, the chord and where it sits on the neck underneath:

![PedalForge PLAYER screen](docs/screenshots/pedalforge-player.jpg)

## VoxChain: vocal channel strip

Low cut, autotune, compressor and leveler, warmth, EQ, de-esser, harmony, doubler, delay, reverb. Plug and play.
[More](VoxChain/README.md)

![VoxChain](docs/screenshots/voxchain.jpg)

## MasterForge: mastering

EQ, 3-band dynamics and width, saturation, true-peak limiter, loudness meters. [More](MasterForge/README.md)

![MasterForge](docs/screenshots/masterforge.jpg)

## SynthForge: everyday instruments

Piano, organ, strings, choir, bass and pads, generated live (more packs coming). The piano rings like real strings
and the choir sings vowels. [More](SynthForge/README.md)

![SynthForge](docs/screenshots/synthforge.jpg)

CHORDS: about 240 chord progressions in 20 styles, smooth voicings, played in time or dragged to a track as MIDI:

![SynthForge chord progressions](docs/screenshots/synthforge-chords.jpg)

## PercForge: drums

Drums drawn as a real 3D kit with a drummer who plays along (the cymbals swing, the drums bounce) (32 pads with rimshots, chokes and more cymbals): generated kits, your own samples and
multi-hit recordings, a Drum page with attack / hold / decay, punch, EQ and compressor (with a picture of what they
do), a 6-bus mixer, and a Grooves page for your MIDI files. Jam: the drummer listens to your guitar, finds the tempo
and time signature and plays along (or counts you in). Konnakol: the spoken syllables of every stroke shown over the
kit and said out loud, for grooves, MIDI tracks and your e-drums. Turn the camera, or let a director follow the action.
[More](PercForge/README.md)

![PercForge](docs/screenshots/percforge.jpg)

Build kit: start from a ready kit or swap any piece from the free recorded packs (downloaded on first use):

![PercForge Build kit page](docs/screenshots/percforge-kits.jpg)

Grooves: the beat generator making a whole song (count-in, intro, verses, choruses, bridge, outro) to drag into your DAW;
the drummer shape sets how it plays (busy, ghost notes, fills, swing, cymbals, loud; push, loose, hats), polyrhythms,
undo, favourites, practice mode; here a konnakol groove with its syllables over the kit:

![PercForge Grooves page](docs/screenshots/percforge-grooves.jpg)

**Also:** [`reaper/`](reaper) has "keep odd / even notes" MIDI scripts (Lua). The drum humanizer is now built into PercForge.

## Download

Get the file for your system and plugin format from **[Releases](../../releases)**, one per format, e.g.
`VstForge-v1.7.0-Windows-VST3.zip` (most DAWs), `-LV2`, `-AU` (macOS: Logic, GarageBand), `-AAX-unsigned` (Pro Tools,
loads only once signed, see Licence), `-Standalone`, plus `VstForge-...-REAPER-scripts.zip`. Copy the plugins into
place, then rescan plugins in your DAW (REAPER: Options > Preferences > Plug-ins > VST > Re-scan).

| System | VST3 goes into | Also |
|---|---|---|
| Windows | `C:\Program Files\Common Files\VST3` | nothing else to install |
| macOS | `~/Library/Audio/Plug-Ins/VST3` | AU: `~/Library/Audio/Plug-Ins/Components` |
| Linux | `~/.vst3` | LV2: `~/.lv2` |

macOS blocks un-notarized plugins at first. After copying, run once in Terminal:
`xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins`

## Build it yourself

<details>
<summary><b>Linux, Windows, macOS</b></summary>

JUCE 8 / C++17 / CMake; JUCE downloads itself the first time.

**Linux** (Ubuntu/Debian):
```
sudo apt install build-essential cmake git libasound2-dev libjack-jackd2-dev ladspa-sdk libfreetype-dev \
  libfontconfig1-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev \
  libxrender-dev libglu1-mesa-dev mesa-common-dev libcurl4-openssl-dev
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```
The plugins are copied into `~/.vst3` and `~/.lv2`. Only one plugin: turn the others off, e.g. for PedalForge
`-DBUILD_VOXCHAIN=OFF -DBUILD_PERCFORGE=OFF -DBUILD_MASTERFORGE=OFF -DBUILD_SYNTHFORGE=OFF`.

**Windows** (Visual Studio 2022 with Desktop C++, CMake, Git):
```
cmake -B build -A x64
cmake --build build --config Release
```

**macOS** (Xcode command line tools, CMake):
```
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build -j
```

GitHub builds all three systems on every push (Actions > latest run > Artifacts); a tag like `v1.4.0` publishes a
release. Engine tests: `PedalForge/tests/run.sh`, `VoxChain/tests/run.sh`, `MasterForge/tests/run.sh`,
`SynthForge/tests/run.sh`.

</details>

## Why I made this

1. I recently switched to Linux and couldn't find replacements for the plugins I used on filthy Windows.
2. It's our duty to use the tools of our age to push forward the projects of ordinary people. Now is the time to
   share the goodies around.

## Licence

Free and open source under the [GNU AGPLv3](LICENSE): use it, share it, change it; if you share a changed version,
share its source too. Built with [JUCE](https://juce.com) (AGPLv3). The Pro Tools (AAX) builds also use the AAX SDK
that comes with JUCE, under its GPLv3 option, so those builds are shared under GPLv3 (version 3 only). Pro Tools loads
AAX plugins only after they are signed with PACE's free signing tools (Avid developer account + a USB iLok); the
GitHub builds are unsigned (folder `AAX-unsigned`). The Faces skin fonts have their own free
licences ([`PedalForge/skins/Faces/fonts`](PedalForge/skins/Faces/fonts)). The Faces drawings and the painting behind
VoxChain ([`VoxChain/art`](VoxChain/art)) are my own artwork.

Ideas welcome: open an issue. If it's useful to you, you can [buy me a coffee on Ko-fi](https://ko-fi.com/frogstomp__).
Go make good music, and vote in favour of basic income.
