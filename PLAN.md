# FM-8 plan

State at 2026-11-12. `main` is at `1032dc4` (the FM-1 build passes `fw/build.sh`'s checks). The work below under
"Uncommitted" is in the working tree, built and host-tested, not committed.

## Uncommitted (commit next)

- **Own identity:** package `FM-1_7108` (PT/FM is `FM-1_7101`); USB names "FM-1 FM-8", manufacturer "FM-8",
  serial "FM8" (`fw/tools/build.py`, `fw/device/main.c`, `fw/device/usb.c`). The pinned update loader is unchanged.
- **MIDI OUT instrument** (`IT_MIDIOUT`): CHANNEL, BANK, PROGRAM (sent when changed), ten CC slots A-J (number +
  value, OFF = `0x80`), FX `CCA`-`CCJ` and `PGM`. Notes end at the track's next note, OFF, KIL, key release, STOP.
  No sound, no filter/mixer/mods. `inst.p` grew 16 -> 32 bytes. Tested in `fw/tests/player_test.c` (message order,
  no hanging notes, no audio); UI screenshot `inst-midi` in `ui_test.c`. Not yet heard from the emulator's MIDI out
  or the FM-1.
- `fw/core/snd/tables.h`: the FM-1 *does* have a single-precision FPU (`-mcpu=r3 -mfprev1`, as Mutable Dreams
  builds); FM-8 does not enable it.

## MIDI OUT (2026-11-13: fixed, tested on the host; not yet heard from real gear)

Done: solo and mute end the left-out tracks' notes (in the audio context); a message the platform's queue refuses
waits in a 128-message backlog in order and goes first at the next half (tested: eight MIDI OUT tracks, the queue
refusing every other half: nothing lost or out of turn); CC values a note sends go only when changed (reset at
each play); messages go at their block's frame (`plat_midi_tx_at`) instead of the half's start; REC on a CC number
field gives that slot's default; CLOCK OUT (PROJECT): F8 a tick (24 PPQ), FA at play, FC at stop.
Still open:
1. Note numbering: screen C-4 sends MIDI 48 (most gear calls it C3). Decide whether to keep.
2. No song position pointer; no clock or transport in (FM-8 cannot follow other gear).
3. Try it: emulator page with a MIDI output picked; then on the FM-1 with a synth or a DAW's MIDI monitor.

## Before more instruments

1. **Flash the FM-1 and measure** the audio interrupt's load. Nothing has run on hardware yet.
   `build/fw/install.html` in Chrome (MIDI + SysEx allowed); recovery: OCT- held at power-on (update mode),
   `../firmware-backups/`, the m-flasher `.deb`. Then PROJECT (GLO): the readout top right is CPU (the last half),
   MAX (the most since reset) and LATE (dropouts), against the 5.8 ms half. CPU TEST: K1 picks HARMONICS X8, MACRO
   HEAVY X8 (the eight costliest MACROSYN models) or ENGINES MIX (SAMPLER x3, FMSYNTH x2, WAVSYNTH x2, MACROSYN);
   SEL loads it (replaces the project), PLAY, read MAX after ~30 s (SEL on "-" resets MAX). Under ~70%: fine;
   70-90%: move voices to core 2; over 100% or LATE > 0: dropouts. (The emulator shows the browser's figures:
   a preview only.)
2. **Saving** (2026-11-13: SAVE's list and the newest at power-on; `fw/core/store/save.c`, 22 slots in 23 16-KB
   copies at 0x93000-0xD7000 and 0xE5000-0xFD000; the instrument library, 120, at 0xD7000-0xE0000, power-cut safe, tested in `save_test.c` and `flow_test.c`).
   SAVE held: the LOAD list. Next: NEW PROJECT; export/import as files. The first save on an FM-1 erases whatever PT/FM kept in
   that flash (its own saves).
3. Effects (chorus/delay/reverb): the sends exist, nothing processes them.

## MACROSYN (Braids): ported (2026-11-13), not yet measured on the FM-1

Done: `fw/core/third_party/` (Braids f4cfa76 + stmlib, MIT; README there), `fw/tools/gen_braids.py` (the
rate-dependent tables at 44.1 kHz; `--check` reproduces upstream's at 96 kHz byte for byte), `snd/macro.cc` (C API,
oscillators by placement new in the pool), instrument IT_MACROSYN (SHAPE 47 models, TIMBRE, COLOR, REDUX, DEGRADE;
mods to the last four; FX MSH TIM COL RDX DEG). Rescaled for 44.1 kHz: KICK/SNARE excitation decays and delays,
the granular grain rate (in code: the table would not fit 16 bits), the comb buffer halved (9 voices: 79 KB of RAM).
Fixed upstream: SAW SWARM's detune overflowed 32 bits at high notes. Braids is built with `-fwrapv` (its arithmetic
wraps, as on its ARM). Builds: device (image 285 KB of 578; no .init_array; the stack check follows Braids' member
tables through `stackdepth.py` patterns; worst interrupt stack 1136 B), emulator, host (`fw/tests/cxx.sh`).
Tests: A-4 is 440 Hz; all models at notes 0/127 with random settings under ASan; time constants kept.

**Measured on the FM-1 (2026-11-13), the CPU test's MAX (audio interrupt, one core, of the 5.8 ms half):
HARMONICS X8 56%, MACRO HEAVY X8 50%, ENGINES MIX 44%.** MACROSYN fits on all 8 tracks on one core; core 2 stays
free (for the effects, as PT/FM uses it). ENGINES MIX near the MACROSYN tests suggests the shared per-voice path
(the 2x oversampled filter, on in every test; the mods; the mix) is much of the cost: the place to optimize first.

Still open:
- Time constants not rescaled yet (may run ~2.2x slow): physical-model damping (PLUCKED, BOWED, BLOWN, FLUTED),
  FOF, particle density. Listen against Braids and fix where audible.
- Not heard on hardware or in the emulator yet.

### The evaluation (before the port)

Source: `pichenettes/eurorack` `braids/` (commit f4cfa76) + `pichenettes/stmlib`, both **MIT** (keep notices; fine
in GPL-3). The M8's MACROSYN is Braids. Measured by compiling `macro_oscillator`, `analog_oscillator`,
`digital_oscillator`, `resources` with the JieLi clang (-O2, C++11, no exceptions/RTTI):

- **Flash ~83 KB** (code 24.4 KB, tables 57.9 KB, data 0.9 KB). FM-8 has ~373 KB free.
- **RAM 17 KB a voice** (`MacroOscillator`; the 8192-sample comb buffer dominates). 9 voices = 153 KB of ~265 KB
  spare; halving `kCombDelayLength` at 44.1 kHz (same time span as at 96 kHz) gives ~9 KB a voice.
- **No C++ runtime needed:** no constructors in Braids' own objects, no RTTI/exceptions, no floats, no 64-bit
  divide helpers. Undefined: `memset` and `stmlib::Random::rng_state_` (stmlib's `random.cc`).
- **48 models** (M8 has ~45). Compiles for the device, the emulator (wasm clang, C++ mode) and the host (g++).
- Headers: the toolchain has no libc headers. Mutable Dreams' `app/compat` (MIT: `algorithm cmath inttypes.h math.h
  new string.h`) plus `cstring` (-> string.h) and empty `cstdio cstdlib cassert` were enough.

Port work:
1. Vendor `braids/` (the four files + headers) and the stmlib parts used, at a pinned commit, notices kept.
2. **Regenerate the tables at 44.1 kHz** (`braids/resources/lookup_tables.py`: `sample_rate = 96000`); scale the
   two `48000` drum delays in `digital_oscillator.cc`; halve the comb length. Then render all 48 models at the
   lowest and highest notes and check for wraparound/silence (phase increments grow 2.2x).
3. **Build support for `.cc`** in `fw/tools/build.py` (flags as Mutable Dreams: `-std=c++11 -fno-exceptions
   -fno-rtti -fno-threadsafe-statics`), `emulator/build.py` (`clang -x c++`), and the host test scripts (g++).
   FM-8's crt0 does not run `.init_array`: hold the voices so no constructor runs (Init() on zeroed storage, as
   Mutable Dreams' `dreams.cpp` does with Plaits) and have the build fail on `.init_array` / `__cxa_atexit`.
4. A C wrapper (`extern "C"`: init, shape, pitch, timbre/color, strike, render 24-sample blocks into FM-8's 64).
5. MACROSYN instrument: SHAPE, TIMBRE, COLOR, DEGRADE, REDUX (the last two are in `braids.cc`'s app layer, not
   `MacroOscillator`: reimplement), mod destinations TIMBRE/COLOR/DEGRADE/REDUX, FX commands, UI page, tests.
6. Check what `-DTEST` switches in braids/stmlib (the measurement used it) so the size matches what ships.

**The gate is CPU:** measure on the FM-1 first (heaviest models x 8 tracks). Rough bound: Braids fits one voice
at 96 kHz on a 72 MHz Cortex-M3 (< ~750 cycles a sample); the FM-1 has ~8,160 cycles a sample per core at 360 MHz
and 44.1 kHz, so 8 heavy voices could take most of a core. Core 2 is idle in FM-8 and can take voices.

Host ranking (x86, ns a sample at 96 kHz, relative to CSAW 4.9 ns): HARMONICS 3.4x, TRIPLE_SQUARE 3.0x,
SINE_TRIANGLE 2.7x, CYMBAL 2.5x, WAVE_PARAPHONIC and PLUCKED 2.4x; most models 1.5-2.1x; CLOCKED_NOISE 0.4x. No
outlier: the whole spread is ~8x. Estimate for 8 voices of the heaviest at 44.1 kHz: ~25% (host-scaled) to ~75%
(Braids' 750-cycle bound) of one 360 MHz core. **Device test: HARMONICS on all 8 tracks.**

## DRUMSYN (not on the M8): planned

Samples are FM-8's tightest limit (1 MiB flash; the kit is 127 KB), so a drum synthesizer is the best use of the
free flash. Plan:
- **Engines: Mutable Instruments Plaits' drums** (MIT, the same family as Braids): analog bass drum, synthetic bass
  drum, analog snare, synthetic snare, hi-hat. Already running on the FM-1 in `../mutable-dreams`
  (`app/third_party/plaits/dsp/drums`). Expect ~10-20 KB of flash, little RAM, light CPU.
- Our own additions: tom (the bass drum tuned up), clap, rim, cowbell (integer, as `gen_samples.py`'s recipes).
- **Instrument:** MODEL, DECAY, TONE, SNAP (attack / noise), SWEEP (pitch envelope / FM), DRIVE; the note tunes it;
  velocity is the accent; mods reach the fields. A **KIT** mode as SAMPLER's: a model a key from F-4, one instrument
  a kit (32 parameter bytes: 8 drums x 4 settings).
- **The catch: Plaits uses float.** The FM-1 has a single-precision FPU (`-mcpu=r3 -mfprev1`, as Mutable Dreams
  builds); FM-8 does not enable it. Enable it for those units only and keep floats out of every context but the
  audio's (no FPU state to save across interrupts); check Mutable Dreams' build for how it does both, and add a
  check that no soft-float or soft-double helper is linked.
- Order: after (or with) the CPU measurement; the drums are light.

## HYPERSYNTH (the M8's chord synth): planned (2026-11-17), after `INSTRUMENT_PLAN.md`

An M8 track is one note at a time; Hypersynth is how one track plays a chord: one note in, up to six out. It fits
the per-step instrument model as it is (the row's instrument a Hypersynth, its note the root), so it needs no
sequencer change. (FM-8 already has a chord source of a sort: MACROSYN's WAVE_PARAPHONIC, four voices whose chord
COLOR picks from a set, as the M8's Macrosynth has.)

**What the M8's is** (operation manual v20260421, p. 60): "a 6 note saw wave chord synthesizer". 16 chord banks of
up to 6 intervals; each interval two saws, detuned by SWARM and spread by WIDTH; a square sub-oscillator 1 or 2
octaves under the root. Parameters: SCALE (one of the song's scales, 00 the song/track's), CHORD (the bank, and
its intervals edited in place; copy/paste), SHIFT (cross-fade the first three intervals against the last three),
SWARM, WIDTH (00 mono to FF full stereo), SUBOSC (under 80: 2 octaves down, over: 1); then the usual filter,
AMP/LIM and the sends. The manual lists no Hypersynth FX commands.

**Three things decide it before any engine code:**

1. **CPU, measured first.** A voice is 12 band-limited saws and a square: ~13 oscillators a track, ~100 for eight
   tracks, where WAVSYNTH is one. The FM-1's MACROSYN measurements (above: HARMONICS X8 56%, one core) are the
   yardstick, and core 2 now has the send effects. Step 1 is a **HYPER X8** entry in PROJECT's CPU TEST: 8 tracks,
   each 13 polyBLEP saws (`stmlib/dsp/polyblep.h`, or Braids' saw from `analog_oscillator`) at a held chord, read
   MAX. Under ~70% with the effects on: build it as the M8 has it. Over: one saw an interval with SWARM as a fixed
   per-interval detune (6 + 1 oscillators), and/or a limit on how many Hypersynth voices sound at once (a ninth
   note steals the oldest), said on the INST. page.
2. **The chord banks do not fit in an instrument.** 16 banks x 6 intervals is 96 bytes; `inst.p` is 32. Make them
   the song's, as grooves are: `prj.chords[16][6]` (signed semitones above the root, `FM8_NONE` unused), 96 bytes
   once, with 16 designed defaults (major, minor, 7ths, sus2/4, add9, 6ths, power, octaves, ...: written down in
   the model with `model_new`). The instrument keeps the bank number and the knobs. This is a new part of the
   project save (`fw/core/store/save.c`): the header's layout changes, so `save_load` must take a save without
   the part (defaults) instead of listing it as another format.
3. **SCALE waits for scales** (`GAPS.md` gap 4). Ship with SCALE absent (chords chromatic, as written); add the
   field, at the same `inst.p` byte reserved now, when scales exist.

**The instrument** (`IT_HYPERSYN`; `inst.p` as every engine's, the four a modulation slot reaches first at
`p[1..4]`):
- `HP_CHORD` (bank 0-F), `HP_SHIFT`, `HP_SWARM`, `HP_WIDTH`, `HP_SUBOSC`; `HP_SCALE` reserved.
- The page: CHORD shows the bank's intervals beside it (`0 4 7 B -- --`), editable there (the cursor on an
  interval, K1 +/-1 semitone, REC clears it): the edit changes the song's bank, for every Hypersynth using it,
  as on the M8. Knobs: `KNOB_PAGES[IT_HYPERSYN] = { "SHIFT", "SWARM", "WIDTH", "SUBOSC" }`.
- Mod destinations: SHIFT, SWARM, WIDTH, SUBOSC.
- FX commands (FM-8's, the M8 documents none): one a knob, as MACROSYN's `MSH TIM COL ...`, plus one that picks
  the chord bank for the step (`CRD x`), so a phrase can change chord a row without changing instrument.
- Stereo: WIDTH needs the voice to render two channels, and today every engine renders one: the voice path takes
  one sample `s` and splits it by PAN into `l`/`r` (`fw/core/snd/voice.c:714`). So Hypersynth is the first stereo
  engine: the voice path needs a two-channel engine output (filter, AMP/LIM and the sends run twice, or once on
  the mid with the width added after) — likely the larger part of the work, and a CPU cost to include in the
  HYPER X8 measurement. Fallback: WIDTH 00 only (mono) at first.

**Later, if wanted: chord entry from the keys.** On a Hypersynth row's note column, a chord held on the keys writes
its lowest note as the root and sets a bank's intervals to the others (the first unused bank, or the row's): the
keyboard's polyphony used without making a track polyphonic.

**Order:** 1 (the CPU TEST entry and the measurement) decides the engine's shape; then the chord banks in the
model and the save (with `save_test.c`: an old save loads with default chords); then the engine, the page, the
mods and commands; tests as MACROSYN's (A-4 at 440 Hz for the root; all banks at notes 0/127 under ASan; the
CPU TEST entry kept as a regression).

## Later

- EXTERNAL INST (needs audio input; unclear on the FM-1).
- `--debug` builds no longer compile (no store/crc); output files are still named `ptfm.*`.
SELECTION cursor -> should light up corresponding note on keyboard when it is in keyboard mode

