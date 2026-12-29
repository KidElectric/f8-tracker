<h1 align="center">F8 Tracker</h1>

<p align="center"><b>An eight-track music tracker for the M-VAVE FM-1.</b><br>
Free and open source (GPL-3.0). Inspired by the Dirtywave M8.</p>

<p align="center">
<a href="https://kidelectric.github.io/f8-tracker/#install"><b>Install from the browser</b></a> ·
<a href="https://kidelectric.github.io/f8-tracker/#emulator"><b>Try it in the browser</b></a> ·
<a href="QUICKSTART.md">Full guide</a> ·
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

> **Status: beta (0.1.6).** It runs on the FM-1. Install custom firmware at your own risk, and back up your work first.

## Install

1. Open **[the installer](https://kidelectric.github.io/f8-tracker/#install)** in **Chrome or Edge**, on a computer or
   an Android phone. Safari and iPhones have no MIDI for web pages.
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

The [full guide](QUICKSTART.md) has the rest: chords, scales, performance mode, MIDI and every shortcut.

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
| REC | clear the cell; held in a phrase: recording on or off |
| PLAY | play what the view shows; **SEL + PLAY**: the song |
| SAVE / SAVE held | save / load a project |
| the last black key | the keys as pad, plain notes or chords |

## What's in it

- **Songs**: eight tracks, chains of 16-step phrases, three effect commands a step, a table under every instrument,
  grooves.
- **Seven instrument types**: WAVSYNTH, FMSYNTH, HYPERSYN (chords of detuned oscillators), MACROSYN (Mutable
  Instruments' Braids, 47 models), DRUMSYN (twelve synthesized drums), SAMPLER (a drum kit
  built in), and MIDI OUT. Four modulation slots
  each.
- **Your samples**: up to sixteen, sliced by hand, evenly or at the hits, loaded from the page's SAMPLES tab.
- **Mixer**: real meters; chorus, delay and reverb sends; a three-band EQ, limiter, DJ filter and OTT.
- **Scales and chords**: sixteen editable scales, a chord bank, and a mode where each key plays a chord.
- **Performance mode**: held effect keys (filter sweeps and beat-locked wobbles, chops, retrigs, bends) that can be recorded into the
  phrase, and a snapshot one key recalls.
- **MIDI in and out**, over USB and Bluetooth: clock, transport, note recording, and any controller mapped to any setting.
- **Saves**: eight projects and 120 instruments on the FM-1, kept through updates; backups on the computer.

## Building

- `fw/build.sh` builds the firmware, the emulator and the one page of both, `build/fw/f8tracker.html`. It needs the
  JieLi toolchain and SDK (Docker on macOS): see [BUILD.md](BUILD.md). The build code on the page and in SETTINGS is
  the first 8 of the image's SHA-256, so an identical firmware always carries an identical code.
- The web page: GitHub Pages serves `docs/`, and it installs the released version. After `fw/build.sh --release` and
  `python3 emulator/build.py --release` (for the EMULATOR tab), `cp dist/f8tracker.html docs/index.html`, then commit
  and push. Not `build/fw/f8tracker.html`: that is the development build (its version says DEV).
- The pictures above: `tools/readme_screens.mjs` and `tools/readme_images.py`.
- Releases: push a `v*` tag; the workflow builds and publishes `dist/firmware/*.fwsc`.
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
