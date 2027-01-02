<h1 align="center">F8 Tracker</h1>

<p align="center"><b>An eight-track music tracker for the M-VAVE FM-1.</b><br>
Free and open source (GPL-3.0). Inspired by the Dirtywave M8.</p>

<p align="center">
<a href="https://kidelectric.github.io/f8-tracker/#install"><b>Install from the browser</b></a> ·
<a href="https://kidelectric.github.io/f8-tracker/#emulator"><b>Try it in the browser</b></a> ·
<a href="QUICKSTART.md">Full guide</a> ·
<a href="CHANGELOG.md">Version history</a> ·
<a href="../../issues">Report a bug</a>
</p>

<p align="center"><img src="docs/img/screens.png" alt="Six F8 Tracker screens: the song, a phrase, the mixer, an FM instrument, its modulation slots and a macro oscillator instrument" width="900"></p>

F8 Tracker turns the FM-1 into a tracker: you write notes and effect commands in short phrases, chain the phrases,
and arrange the chains into a song on eight tracks. It has its own synths, a drum kit, your own samples, a mixer,
MIDI in and out, and a performance mode.

> **Lost? Hold HOME.** Hold it for half a second on any screen and F8 Tracker lists the shortcuts for that screen. The
> arrows scroll the list, **SHIFT + RIGHT** or **EDIT** explains the one you are on, **SHIFT + LEFT** goes back, and **HOME** closes it.

> **Inspired by the M8, not an M8.** F8 Tracker borrows the M8's way of working (songs, chains, phrases, tables, and
> moving between them), because it is a great one. It is not a clone or a port, and it is not based on the M8's
> firmware in any way: it contains no Dirtywave code, sounds or graphics. It is written for the FM-1, on open-source
> FM-1 work ([credits](#license-and-credits)), and it is not affiliated with Dirtywave. If you want an M8,
> [buy an M8](https://dirtywave.com).

> **Status: beta (0.1.7).** It runs on the FM-1. Install custom firmware at your own risk, and back up your work first.
> What each version adds and fixes is in the [version history](CHANGELOG.md).

## Install

1. Open **[the installer](https://kidelectric.github.io/f8-tracker/#install)** in **Chrome or Edge**, on a computer or
   an Android phone. Safari has no MIDI for web pages, so install from one of those, not from an iPhone.
2. Connect the FM-1 by USB with a data cable and switch it on.
3. Press **INSTALL FIRMWARE**, allow MIDI (SysEx included), and keep the cable in until the page says **Done**.
   For a fresh start, switch **CLEAN INSTALL** on first: it erases your projects, instruments, samples and settings.

Updating F8 Tracker keeps your songs, samples and settings.

**Coming from another firmware, back up your work there first.** F8 Tracker cannot open other firmwares' projects, and
saving in it can overwrite them. The same goes the other way: back up with the page's PROJECTS tab before you switch.

- **It does not start, or the install was cut off:** switch the FM-1 off, hold **OCT-** and switch it on. The screen
  says USB RESCUE. Press INSTALL FIRMWARE again.
- **Going back:** install another FM-1 firmware with its own installer, from USB RESCUE if need be.

The page is one file that works offline and sends nothing anywhere. Its other tabs are the **emulator** (this same
firmware, running in the browser), **projects** (back up and restore) and **samples** (load your own sounds).

## Samples and backups, by cable or Bluetooth

The page's **[SAMPLES](https://kidelectric.github.io/f8-tracker/#samples)** and
**[PROJECTS](https://kidelectric.github.io/f8-tracker/#projects)** tabs talk to the FM-1 while F8 Tracker runs on it.

| From | Over | Open the page in |
|---|---|---|
| A computer | USB or Bluetooth | Chrome or Edge |
| An Android phone | USB | Chrome |
| An iPhone | Bluetooth | the free [Web MIDI Browser](https://apps.apple.com/app/web-midi-browser/id953846217) app (Safari has no MIDI) |

**Connect over USB:** plug the FM-1 in, open the tab and press **CONNECT**. Allow MIDI, SysEx included.

**Connect over Bluetooth:**

1. On the FM-1, open **SETTINGS**, turn **BLUETOOTH** on, then switch the FM-1 off and on. The row says WAITING and shows
   the name to look for: F8 TRACKER and four characters.
2. Connect to that name from the music side, **not** from the system's Bluetooth settings. On a Mac: Audio MIDI Setup,
   MIDI Studio, the Bluetooth button. On an iPhone: in the app.
3. Open the tab and press **CONNECT**. Allow MIDI, SysEx included.

The FM-1 has one Bluetooth connection at a time, so disconnect it from other apps first. Bluetooth is slower than the
cable, and installing firmware always needs the cable.

**Load your own samples:** in **SAMPLES**, add sound files or record from the microphone, trim them and cut them into
slices, then stop the song and press **WRITE TO FM-1**. Later writes send only what changed. On the FM-1, open an
instrument, set TYPE to SAMPLER and pick yours under SAMPLE.

**Back up and restore:** **PROJECTS** downloads your songs, instruments and samples to files, one by one or all at once,
and puts them back.

**It will not connect?** The line under the buttons says what the page is waiting for, and which MIDI ports it tried.
Close other pages and apps that use the FM-1's MIDI port, then press CONNECT again.

## Quick start

A new FM-1 opens an empty song. **Hold HOME** for the shortcuts of the page you are on. To hear the demo song, hold
**SAVE** for the load list, move to **PROJECT_008** (F8-DEMO) with **SELECT**, and press **PLAY** to preview it or
**SEL** to load it. The slot is yours: save over it whenever you like.

Your first beat:

1. **SEQ** opens the SONG. The cursor is on track 1.
2. **EDIT** makes a chain and a phrase there and opens the PHRASE.
3. **Play the keys that are not lit.** Each writes a note and moves down a row. The last white key writes a rest.
4. **PLAY** loops the phrase. **PLAY** again stops it.
5. **ENV** opens the INSTRUMENT. **K2** turns TYPE to change the synth.
6. **SEQ**, then **PRESETS** to pick track 2, then **EDIT** again for the next part.
7. **SEQ**, then **PLAY** plays the song. **SAVE**, then **SEL**, keeps it.

## Perform it live

**Performance mode** turns the keys into effects you hold: filter sweeps, wobbles, chops, retrigs, reverse, echo throws.
Press a key and the sound changes; let go and the song carries on as if you had never touched it.

1. Play the song, and put the cursor on the track you want to play with (**PRESETS** picks it).
2. Hold **SEL**, or the pad's **SHIFT**, and press the **keys' switch** (the last black key). The top line says **PERF**.
3. **Hold the keys**, one or several. The bottom line names the effects you are holding.
4. Press the same pair again to leave.

| Keys | Hold for |
|---|---|
| G-3, G#-3, A-3 | delay, reverb, chorus: the track sent to it in full |
| A#-3, B-3 | two octaves down, up |
| C-4, C#-4, D-4 | bend down, bend up, the next scale |
| D#-4, E-4, F-4 | reverse, gate, mute |
| F#-4, G-4 | low-pass, high-pass: a one-bar sweep over the whole mix |
| G#-4, A-4, A#-4 | wobble on the track's filter: 1/4, 1/8, 1/16 |
| B-4 | chop: the track on and off in 1/16s |
| C-5 to F-5 | retrig: 1/32, 1/16, 1/8, 1/8 triplets, 1/4, 1/4 triplets |

The keyboard starts at F-3. **Hold HOME** in the mode for this list on the FM-1.

**Go wild, then go back.** Entering the mode saves a snapshot: the tempo, the mutes, the mixer and effects, the
instruments in use and the song's phrases. The first black key (**OP1**) brings it back. Hold the first white key for
half a second to save a new one.

**Record the performance:** press **SHIFT + REC** in the mode, and your moves are written into the phrases as effect
commands (all but the mute). They play back with the song, and you can edit them like any other. OP1 undoes a take you
do not like.

## Play it live, then rotate it into place

Record a phrase by ear without waiting for the downbeat. If it comes out in the wrong place, **rotate** the phrase until
its first note is on step 0. Nothing is lost: a step that leaves the top comes back in at the bottom.

1. In the PHRASE view, press **PLAY** and play the keys. Each note lands on the step you hear. (The REC light is on while
   recording is; **SHIFT + REC** switches it.)
2. Hold the pad's **SHIFT** and press **OPTION** three times: the whole phrase is selected, notes and effects together.
3. Turn **K1** left, or hold **EDIT** and press **UP**, once for each step the phrase is late. The other way moves it down.
   You can do it while the phrase plays.
4. **HOME** leaves the selection.

```
 recorded 3 steps late        rotated up 3
 0  ---                       0  C-4   <- the phrase starts here
 1  ---                       1  ---
 2  ---                       2  E-4
 3  C-4                       3  ---
 4  ---                       4  G-4
 5  E-4                       ...
 6  ---                       D  ---
 7  G-4                       E  ---
 ...                          F  ---
```

Press **OPTION** only twice, and only the column under the cursor rotates (move across to take in more): turn the notes
against their effects, or a drum part against the beat, for a new groove from the same phrase.

The [full guide](QUICKSTART.md) has the rest: chords, scales, MIDI and every shortcut.

## Take it to Ableton Live

Start a song on the FM-1, finish it on the computer. The page's PROJECTS tab turns a saved project into an
**Ableton Live Set**, with each F8 track in it twice: as sound, and as notes.

> **Coming in the next version.** The public page (0.1.7) does not have this button yet.

1. Save the song on the FM-1, open **[PROJECTS](https://kidelectric.github.io/f8-tracker/#projects)** and press **CONNECT**.
2. Press **ABLETON** beside the project. The page plays the song through by itself, in silence, and downloads a zip.
3. Unzip it, and open the `.als` in **Ableton Live 12.1 or later**. Live Intro is enough.

| In the Set | What it is |
|---|---|
| **Audio tracks** | each F8 track as the FM-1 plays it: its synth, effects, tables and grooves |
| **MIDI tracks** | the same notes, to edit. They start muted: unmute one and mute its audio track to hear it |
| Drums and sliced samples | a **Drum Rack**, each pad a recording of that F8 sound, without the reverb and delay |
| A sample played at several pitches | a **Simpler** with that sample |
| Synths, and a track that mixes a synth with drums | a plain synth of Live's, to replace with your own |
| **Arrangement view** | the whole song, a clip for each chain |
| **Session view** | a scene for each different row of the song |

A mix of the whole song, as it leaves the FM-1, comes beside the Set as a WAV. Your own samples are read from the FM-1 by
themselves. Live Intro and Lite save at most 16 scenes, so with more rows than that the page asks which Live you have; the
Arrangement has the whole song either way.

## Finding your way around

Hold the pad's **SHIFT** and press an **arrow** to step from view to view, or press a view's button to go straight
there. The small map at the bottom right of the screen shows where you are.

<p align="center"><img src="docs/img/map.png" alt="The view map. Across: SONG (SEQ), CHAIN (ARP), PHRASE (EDIT), INST. (ENV), TABLE (FX). Above them: PROJECT (GLO), GROOVE, MODS (LFO), then MIDI, SCALE and INST. POOL. Below them: the MIXER, then EFFECTS and EQ" width="860"></p>

## The controls

<p align="center"><img src="docs/img/panel.png" alt="The FM-1's controls in the emulator, with the pad's keys named: left, down, up, right, OPTION, SHIFT, EDIT, PLAY, the keys / pad switch and REST" width="760"></p>

| Control | Does |
|---|---|
| **HOME held** | **help: the shortcuts for the screen you are on** |
| SELECT / ALGORITHM | move the cursor: rows / columns |
| K1-K4 | on a page of settings: the setting at the cursor and the next three. In the song, chains and phrases: K1 / K2 change the value under the cursor, K3 the item, K4 the tempo |
| PRESETS | the track, 1 to 8 |
| SEL | insert; twice on an empty song or chain cell: the last chain or phrase again |
| REC | clear the cell; **SHIFT + REC**, or REC held in a phrase: recording on or off |
| PLAY | play what the view shows; **SEL + PLAY**: the song |
| SAVE / SAVE held | save / load a project |
| the last black key | the keys as pad, plain notes or chords; with **SHIFT** or **SEL** held: [performance mode](#perform-it-live) |

## What's in it

- **Live recording**: play the keys or a MIDI keyboard into a running phrase, then
  [rotate it into place](#play-it-live-then-rotate-it-into-place).
- **Songs**: eight tracks, chains of 16-step phrases, three effect commands a step, a table under every instrument,
  grooves.
- **Seven instrument types**: WAVSYNTH, FMSYNTH, HYPERSYN (chords of detuned oscillators), MACROSYN (Mutable
  Instruments' Braids, 47 models), DRUMSYN (twelve synthesized drums), SAMPLER (a drum kit
  built in), and MIDI OUT. Four modulation slots
  each.
- **Your samples**: up to sixteen, sliced by hand, evenly or at the hits, loaded from the page's SAMPLES tab.
- **Mixer**: real meters; chorus, delay and reverb sends; a three-band EQ, limiter, DJ filter and OTT.
- **Scales and chords**: sixteen editable scales, a chord bank, and a mode where each key plays a chord.
- **[Performance mode](#perform-it-live)**: held effect keys (filter sweeps and beat-locked wobbles, chops, retrigs,
  bends) that can be recorded into the phrase, and a snapshot one key recalls.
- **MIDI in and out**, over USB and Bluetooth: clock, transport, note recording, and any controller mapped to any setting.
- **Saves**: eight projects and 120 instruments on the FM-1, kept through updates; backups on the computer.
- **[Ableton Live export](#take-it-to-ableton-live)**: a song as a Live Set, with its sound, its notes and its drums
  (in the next version).

## Building

- `fw/build.sh` builds the firmware, the emulator and the one page of both, `build/fw/f8tracker.html`. It needs the
  JieLi toolchain and SDK (Docker on macOS): see [BUILD.md](BUILD.md). The build code on the page and in SETTINGS is
  the first 8 of the image's SHA-256, so an identical firmware always carries an identical code.
- The web page: GitHub Pages serves `docs/`, and it installs the released version. After `fw/build.sh --release` and
  `python3 emulator/build.py --release` (for the EMULATOR tab), `cp dist/f8tracker.html docs/index.html`, then commit
  and push. Not `build/fw/f8tracker.html`: that is the development build (its version says DEV).
- The pictures above: `tools/readme_screens.mjs` and `tools/readme_images.py`.
- Releases: write the version's section in [CHANGELOG.md](CHANGELOG.md), then push a `v*` tag; the workflow builds and
  publishes `dist/firmware/*.fwsc`, with that section as the release's notes (the hub's "what's new" opens them).
- `fw/tests/` holds the host test runners (`sh fw/tests/run_player.sh` and friends; 23 of them, the core
  compiled natively under the sanitizers where it matters). `fw/tools/` generates the sampler's sounds,
  Braids' tables, the pad click and the demo song (`fw/demo/`).

## Repository map

- `fw/core/` the app: `seq/` the project model and the player (the 24-PPQ clock, the eight tracks, the FX
  commands, the tables, scales, chords), `snd/` the voices, `ui/` the views, `store/` the saves and settings,
  `device/`+`hal/` the FM-1's board, `stub/`+`loader/` the OTA path.
- `emulator/`, `panel/`, `fw/web/`: the browser emulator, the panel code and the installer page, taken from
  PT/FM (below).
- `fw/core/third_party/`: Braids (MIT) and the drum voices' provenance. See its README.
- `fw/device/ble/`: the Bluetooth stack. See its README.

## License and credits

GPL-3.0-only. The platform layers, the emulator, the drawing code and the build tools come from
[PT/FM](https://github.com/hitosu/ptfm) by Vasily Kazantsev (GPL-3.0-only), which builds on Felucca / SLOOP by
Leo Kuroshita and the second-core work of Charles Vestal, Kerem Kilic and zednaked; those files keep their
copyright lines. DRUMSYN's drum voices (`fw/core/snd/drum_voice.c`) are Felucca's, by the same author; MACROSYN
is Mutable Instruments' Braids (MIT).

Bluetooth MIDI is [Optimist](https://github.com/w0ts/optimist)'s open Bluetooth LE stack and radio driver by Henri David,
as [Melodee](https://github.com/keremimo/melodee) by Kerem Kilic (Ellic Studio) and
[ChoralRoot](https://github.com/Quixotic7/ChoralRootFM1) carry it (GPL-3.0-only). The radio's calibration is JieLi's, in C by
Charles Vestal, and its start-up values are the stock firmware's, by JieLi and M-VAVE (both
[Apache-2.0](LICENSES/Apache-2.0.txt)). What came from where: [fw/device/ble/README.md](fw/device/ble/README.md).

M8 is Dirtywave's name and product. F8 Tracker is an independent project, not affiliated with or endorsed by
Dirtywave or M-VAVE.
