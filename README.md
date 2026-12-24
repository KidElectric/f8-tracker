# F8 Tracker

An M8-style tracker for the M-VAVE FM-1 -- F8 TRACKER on the screen and the installer: songs, chains,
phrases, tables and instruments as on the Dirtywave M8, on the FM-1's keys, knobs and 240 x 240 screen — with
scales, chords, a mixer with real metering, MIDI in and out, and a performance mode with momentary effect keys
and a one-press snapshot.

**It runs on the hardware.** Flash it from the browser (the installer page speaks the FM-1's OTA protocol over
WebUSB and writes only the blocks that differ); the same core runs in a browser emulator.

## What's in it

- **The M8's model**: the song is a grid of chains (one column per track, eight tracks), chains are lists of
  phrases, phrases are 16 steps of note / velocity / instrument / three FX commands, and each instrument carries
  a 16-row table that runs under every note. Grooves set the step lengths; a phrase can be rotated to loop from
  any row.
- **Six engines**: WAVSYNTH, FMSYNTH, SAMPLER (the built-in drum kit, `fw/core/snd/samples.h`),
  MIDI OUT over USB-MIDI, MACROSYN (Mutable Instruments' Braids, MIT — 47 models), DRUMSYN (twelve synthesised
  drum voices). Four modulation slots an instrument, LFOs and envelopes; a three-band master EQ, limiter,
  bit crusher and OTT on the master; delay, reverb and chorus as sends with a mixer per track and per send.
- **Scales and chords**: sixteen editable scales (intervals, detune in cents, per-track SCA and song-wide SCG),
  note entry quantized at the write, and chord commands (CHD / ADD / CRD) that sound on MIDI OUT, with a bank of
  sixteen chords and a keys mode that plays each key as a chord root.
- **Performance mode**: a mode, not a page — held effect keys (sends to max, octave shifts, a gliding pitch
  bend, master filter sweeps, reverse, gate, freeze, rate-windowed retrigs, a scale jump), a RAM snapshot
  that one key recalls (including the rows a performance recording wrote), and **PERF REC**, which records the
  keys' presses and releases into the phrase as FX commands that play back through the same mechanism.
- **MIDI**: in and out — clock, transport and song position in; note recording; tracks as sound modules; knob
  mappings that bind any MIDI controller to any setting.
- **The M8's pad**: the lit keys' cluster (arrows, SHIFT, EDIT, OPTION, PLAY) with the M8's gestures —
  selection mode, copy / cut / paste / clone, the command help, mute and solo — plus a one-page shortcuts list.
- **Saves**: twenty-two projects and a 120-slot instrument library on the FM-1's flash, through firmware
  updates; boot reopens the last project opened.

## The controls, quickly

[QUICKSTART.md](QUICKSTART.md) is the guide — the full tables, the pad's map, performance mode, scales, chords,
saving. The shape of it: **SEQ / ARP / EDIT** open the song, chain and phrase views; **FX / ENV / LFO / GLO**
open the table, instrument, modulation slots and project; the cursor is **SELECT / ALGORITHM**, the values are
**K1-K4** (K1 the field at the cursor, the next three down); **SEL** inserts (twice: a new chain, phrase or
instrument), **REC** clears; **PLAY** plays what the view shows, **SEL + PLAY** queues it. The keys' switch (the
last black key) turns them into the M8's pad, plain notes, or chords — and with the pad's SHIFT held it turns
performance mode on.

## Building

- Device firmware and the installer: see [BUILD.md](BUILD.md) (JieLi toolchain + SDK; Docker on macOS).
  `python3 fw/tools/build.py` writes `build/fw/f8tracker.fwsc` and the one-file installer page; the build code
  shown on the page and in SETTINGS is the firmware's own name — the first 8 of the image's SHA-256, so an
  identical firmware always carries an identical code.
- Emulator: `fw/build.sh` builds it into the page's EMULATOR tab. By itself:
  `python3 -I emulator/build.py --debug`, then open `emulator/index.html?dev` in Chrome.
- Releases: push a `v*` tag — the workflow builds and publishes `dist/firmware/*.fwsc`.
- `fw/tests/` holds the host test runners (`sh fw/tests/run_player.sh` and friends; 21 of them, the core
  compiled natively under the sanitizers where it matters). `fw/tools/` generates the sampler's sounds,
  Braids' tables and the pad click.

## Repository map

- `fw/core/` the app: `seq/` the project model and the player (the 24-PPQ clock, the eight tracks, the FX
  commands, the tables, scales, chords), `snd/` the voices, `ui/` the views, `store/` the saves and settings,
  `device/`+`hal/` the FM-1's board, `stub/`+`loader/` the OTA path.
- `emulator/`, `panel/`, `fw/web/`: the browser emulator, the panel code and the installer page, taken from
  PT/FM (below).
- `fw/core/third_party/`: Braids (MIT) and the drum voices' provenance — see its README.

## License and credits

GPL-3.0-only. The platform layers, the emulator, the drawing code and the build tools come from
[PT/FM](https://github.com/hitosu/ptfm) by Vasily Kazantsev (GPL-3.0-only), which builds on Felucca / SLOOP by
Leo Kuroshita and the second-core work of Charles Vestal, Kerem Kilic and zednaked; those files keep their
copyright lines. DRUMSYN's drum voices (`fw/core/snd/drum_voice.c`) are Felucca's, by the same author; MACROSYN
is Mutable Instruments' Braids (MIT). The M8 and its manual are Dirtywave's; F8 Tracker is not affiliated with
Dirtywave or M-VAVE.