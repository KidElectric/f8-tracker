# F8 Tracker

An M8-style tracker firmware for the M-VAVE FM-1 (developed as FM-8; the code's names still say so): song, chains, phrases, tables and instruments as on the
Dirtywave M8, on the FM-1's keys, knobs and 240 x 240 screen.

**Status: early.** The tracker core runs in the browser emulator (and renders on the host); the FM-1 build is next.

- `fw/core/` the app: `seq/` the project model and the player (the 24-PPQ clock, the eight tracks, the FX
  commands, the tables), `snd/` the voices (WAVSYNTH, FMSYNTH, SAMPLER, MIDI OUT, MACROSYN, DRUMSYN, four modulation slots, the filter), `ui/` the views.
  SAMPLER's built-in drum kit and break (`snd/samples.h`, about 127 KB of 8-bit mu-law in the flash) are made by
  `fw/tools/gen_samples.py`. MACROSYN is Mutable Instruments' Braids (MIT, `fw/core/third_party/`, see its
  README), its tables made for 44.1 kHz by `fw/tools/gen_braids.py`.
- `fw/device/`, `fw/hal/`, `fw/stub/`, `fw/loader/`, `emulator/`, `panel/`: the FM-1's platform layers and the
  browser emulator, taken from PT/FM (below).
- [QUICKSTART.md](QUICKSTART.md) is the one-page guide.
- `fw/tests/run_render.sh` builds the core natively and plays a small song; `fw/tests/run_sampler.sh` checks
  SAMPLER's play modes under the sanitizers; `python3 -I emulator/build.py` builds
  the emulator (clang with the wasm32 target), then open `emulator/index.html?dev` in Chrome.

## The controls

| Control | Does |
|---|---|
| SELECT / ALGORITHM | the cursor: rows / columns |
| K1-K4 | on the pages of settings (INST., MODS, PROJECT, MIDI, FX, EQ, SETTINGS, the mixer): K1 the setting at the cursor, K2-K4 the next three down; SEL held: bigger steps. The footer names them |
| K1 / K2 | in SONG, CHAIN, PHRASE, TABLE, GROOVE: the value at the cursor, small / big steps |
| K3 / K4 | there: the previous / next item (phrase in the chain, chain in the song, table, groove) / the tempo |
| PRESETS | the track, 1-8 |
| SEQ ARP EDIT FX ENV LFO GLO | SONG, CHAIN, PHRASE, TABLE, INSTRUMENT, MODS, PROJECT |
| HOME | to the song, from any page (from the song: PROJECT; SHIFT + arrows step a level at a time) |
| SEL | insert the last value (the M8's EDIT); twice: a new unused chain, phrase or instrument |
| REC | clear the value (an empty note becomes OFF) |
| PLAY | play / stop what the view shows; SEL + PLAY: queue what the view shows (SONG: the song from the row; CHAIN: the chain; else the phrase), taking over when the playing phrase ends |
| SEL + REC / SEL + HOME | mute / solo the track |
| OCT- / OCT+, the keys | the octave; the keys write notes in PHRASE and play the instrument |

## Licence and credits

GPL-3.0-only. The platform layers, the emulator, the drawing code and the build tools come from
[PT/FM](https://github.com/hitosu/ptfm) by Vasily Kazantsev (GPL-3.0-only), which builds on Felucca / SLOOP by
Leo Kuroshita and the second-core work of Charles Vestal, Kerem Kilic and zednaked; those files keep their
copyright lines. DRUMSYN's drum voices (`fw/core/snd/drum_voice.c`) are Felucca's, by the same author; see
`fw/core/third_party/README.md`. The M8 and its manual are Dirtywave's; FM-8 is not affiliated with Dirtywave
or M-VAVE.
