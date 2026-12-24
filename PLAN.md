# F8 Tracker plan

State at 2026-11-12. `main` is at `1032dc4` (the FM-1 build passes `fw/build.sh`'s checks). The work below under
"Uncommitted" is in the working tree, built and host-tested, not committed.

## Saves: they outlive firmware changes (2026-11-25)

From FORMAT 15 / IFORMAT 12 a save is a stream of tagged records (`fw/core/store/save.c`): a setting added, an array
grown or a field dropped no longer retires anybody's songs or instruments, and an older firmware loads a newer save
less what it does not know. The rules every change keeps: a new setting a new `PRJ_F` id; a new instrument field
at the END of its record; a new FX command at the END of `CMD_OF_ID`; the saved enums append-only (`model.h`'s
header lists them); a byte whose meaning changes moves `REVISION` and gets a converter in the load. The older
plans below that say "bump FORMAT, retire old saves" are history: that is not done any more.
`fw/tests/save_golden.bin` (2026-11-25) must load to `save_test`'s golden project in every build.

## PAD CLICK (the M8's pad key click, in SETTINGS): done (2026-12-03)

Every press of a pad key in the M8 pad mode plays a short click into the **analog** out (speaker and jack)
-- and only while the song is stopped (a click inside the music would be a metronome; pause is PM_STOP, so it
clicks there). Never in the USB audio the computer hears (that taps the mix before the stage). Its level is a
SETTINGS field, **PAD CLICK** 0-8, 0 none, default 2. The M8's pad clicks are the feature this implements.

**Where it plays** -- the output stage (`fw/device/out.h`), after MASTER and LINE GAIN and before the soft
ceiling, so its level never scales with either and the ceiling rounds it off as it rounds the music.
`click_arm(level)` (plain, the main loop / core 1) sets the gain -- `level * 2048` Q16, applied `>> 9`, so
level 8 ~6.25% of full scale (-24 dB), level 2 ~1.6% (-36 dB) -- and starts the sample; `click_frame()`
(`OUT_C2`: the block's job runs it in core 2's room) adds the next frame of the click to every channel (mono:
once) in `out_convert` and `out_convert_block`, then the ceiling.

**The sample** -- `fw/core/snd/click.h`, made by `fw/tools/gen_click.py` (fixed seed, like `samples.h`; kept in
the tree, no build integration): 512 frames (~11.6 ms) of 44.1 kHz int16, peak 16384 (half scale): a
high-passed (one-pole 2.5 kHz) white-noise tick with a 2 ms decay and a damped 1.9 kHz body (1.5 ms), values
below -60 dB zeroed. The table is marked `PLAT_C2_RO` -- core 2's code reads it, so it lies in the `.c2_rodata`
region (1024 B there in the device image, verified in the map; the emulator's host build leaves it in
`.rodata`).

**The state, shared between the cores** -- `click.h` (included by `out.h`; one TU per build) holds the state as
plain `volatile` data, no section mark: the main loop writes it, the output stage reads it, exactly as `out_gain`
and `out_mono_half` already are (plain shared SRAM; core 2's reads are established). `plat_pad_click(level)` is
the platform call (plat.h; plat_weak.c's no-op for the host tests, which have no output stage): the device
(`main.c`) and the emulator (`plat_web.c`) both define it as `click_arm`; the OTA branch arms 0, so a click cut
short by the update's silence is not resumed.

**The settings** -- `f8_settings_t` gains `click` (uint8, 0-8); **SET_FORMAT 1 -> 2** (a record of the previous
build is a first power-on again: the settings' record is the user's own, not a project's save, and small; the
clamps take a too-big value to 8, as a too-big theme goes to 0); default 2. The page's rows: THEME 2, KEYS 3,
KEYS VEL 4, KEYS OCT 5, **PAD CLICK 6** (FK_HEX 0-8; 0 reads OFF, 1-8 their hex), ERASE DATA 8, ABOUT 9.
The *field order* (not the rows) is what the tests' `turn(K_SELECT, n)` counts: CLICK is between OCT and ERASE,
so ERASE is the 6th field and ABOUT the 7th (ui_test and flow_test updated).

**The keys** -- `ui.c`'s `pad_act` (every pad function: the four arrows, EDIT, SHIFT, OPTION, PLAY): on its
press, `plat_pad_click(pv.mode == PM_STOP ? settings.click : 0)`. The two button keys do the same in `key()`:
the keyboard's switch (the last black key) and the rest key (the last white key) -- the keys the user presses
as buttons, so they click in every keys mode. That one path covers the FM-1's key-matrix pad (the eight keys
7-12 in KM_PAD) and the emulator's keyboard pad (`in.pad`) alike.

Files: `fw/tools/gen_click.py` (new), `fw/core/snd/click.h` (new, generated), `fw/device/out.h`,
`fw/core/plat.h`, `fw/core/plat_weak.c`, `fw/core/store/settings.{h,c}`, `fw/core/ui/ui.c` (the field, the
press, the ABOUT screen's line), `fw/device/main.c` (the definition, the OTA arm(0)), `emulator/plat_web.c`,
`fw/tests/settings_test.c` (format 2, the defaults, a round-trip, 0 stays 0, 9 clamps to 8),
`fw/tests/ui_test.c` + `fw/tests/flow_test.c` (the turn counts), QUICKSTART.md (the pad table, Good to know).

## CHAIN REC's follow: only a start from the SONG or CHAIN page (done 2026-12-04)

The phrase page's record-across-phrases follow (REC on, the song or chain playing on the cursor's track,
PHRASE open: the page follows the playing phrase down the chain, and the song down its rows) keyed on the
player's mode alone -- so a play started *from the phrase page* (SEL + PLAY starts the song from the song
row) dragged the page after the song while the user was working in one phrase. `play_tap` now records the
view the play command came from (`play_from`); the follow runs only for a start from the SONG or CHAIN
page. A play from the phrase page leaves the page on the phrase entered: while the song happens to play
that phrase, live recording into it still works (the live-row is a separate gate); once the song moves on,
keys write at the cursor, as stopped.

## The theme page, PAD LAYOUT, PREVIEW and the resource budget (done 2026-12-07 / 08)

**Theme page** (`V_THEME`, SEL on SETTINGS' THEME; the M8's Theme View as the FM-1 can give it). The sixteen presets,
a live 4x4 swatch of the sixteen color roles in the palette as it is now, ROLE and its RED / GREEN / BLUE (K1 the
field at the cursor, K2/K3 the next two). Editing a color while a preset shows copies that preset into **CUSTOM**
(preset 16, `G_THEME_CUSTOM`) and switches to it; choosing a preset again leaves CUSTOM alone. No hue shift. CUSTOM is
in the settings record (`custom_set`, `custom[16][3]`; SET_FORMAT 4, then 5 with `pad_layout`). The record
goes to the flash a moment after a change, so editing during playback can dip the audio.
**Transfer**: slot `0x82` (`xfer.h`), a 60-byte file ("F8TH", 1, 16, two zero bytes, 16 x RGB, CRC-32), READ from the settings, BEGIN / CHUNK /
END to load it, LISTED ends with a theme block (an older firmware has none: the page says "update it"). It touches
no flash, so unlike a project it is **not refused while the player runs**; a good file is the CUSTOM theme at once
(`settings_theme_loaded`, the screen picks it up). Page: `readTheme` / `writeTheme` / `checkTheme` in `xfer.js`, a
DOWNLOAD / UPLOAD row on the Projects page, and a THEME section (type 5) in the `.f8bak` backup, restored when it
differs. Tests: `xfer_test`, `xfer_web_test.mjs`, flow/settings tests.
**Off-map pages** (THEME, LIMITER, MIDI MAPS, CHORDS): SHIFT + LEFT goes back out, as HOME does (`nav_view`).

**PAD LAYOUT** (SETTINGS, `settings.pad_layout`, `pad_role` / `pad_of` in `ui.c`). Keys are numbered 0-26 from F-4; the
FM-1's black keys are labelled 1/3/5 OP1-OP3, 8/10 OP4-OP5, 13/15/17 OP6, PIT, GLO, 20/22 MONO, POLY. **DEFAULT**: LEFT 7,
DOWN 9, UP 10, RIGHT 11, OPTION 13 (OP6), SHIFT 14, EDIT 15 (PIT), PLAY 16 (OPTION and EDIT moved one black key left of
PIT / GLO). **WIDE** (small hands): LEFT 2, DOWN 4, UP 5 (OP3), RIGHT 6; OPTION 20 (MONO), SHIFT 21, EDIT 22 (POLY), PLAY 23.
The instrument column's sixteen keys in WIDE are every key the pad leaves (0, 1, 3, 7-19), no OCT window; the SAVE
list's places follow the layout. A pad key is **let go as what it was pressed as** (`down_as`): changing the layout
under a held EDIT no longer leaves it held. The SETTINGS page rows moved (PAD LAYOUT row 7, TOOLS 8, the CPU stage split
to row 14) after the first version drew over the CPU readout: **look at a screenshot** (`flow_test`'s `shot`) when a row is added.

**PREVIEW in the LOAD list** (PLAY or the pad's PLAY). Loads and plays the highlighted project (`< HEARD`) while the open song waits:
with unsaved edits in a **held song** -- the flash's free copy under header slot `SAVE_SLOTS_ALL` (never listed, never
sent to the page, never booted as a slot, counted as used by the free-copy search) -- else in its own slot (or as a new
song). HOME restores it byte for byte (`save_hold_restore`, `save_load`), SEL loads the one heard (`save_hold_drop`). A power cut under
a preview: `save_boot` finds the hold and gives it back as unsaved (`save_recovered`, "RECOVERED YOUR UNSAVED SONG"). Needs the
spare copy (with the bank claimed, 9 copies for 8 slots: only the one free); with none, PLAY says to save first. A bank claim
that erases a hold sitting in its region loses it (only when the bank is unclaimed and the other copies are full): left as is.
Tests: `save_test` (hold, preview, restore, recovery), `flow_test` (the whole flow, the no-edits case, SEL, an empty slot).

**Resource budget (build E76A4B07, 2026-12-08).** Code image 444,980 B of 577,724: **132,744 B left**. RAM 424,740 of
449,536 B (the pool 365,670, variables 59,070): 24,796 B left, **16,288 B** of it past the 8 KB the spare zone must keep. Core 2's
room 23,384 B (code and tables of the second core only). Stacks: interrupts 2,924 of 12,032 B, core 2's jobs 1,800 of 5,888 B,
the main loop's 16,128 B. The big RAM users: the project 93,878 B, the oscillators 79,308, the delay lines 114,688, the reverb
27,176, the mixer strips 28,800. So screens, pages and settings are cheap (the theme, PAD LAYOUT and PREVIEW together cost
about 1.5 KB of image); a second project in RAM (94 KB), or another per-project table, is not -- which is why PREVIEW uses the flash. A feature
needing over ~10 KB of RAM means trimming the delay lines first. Flash for saves: 23 copies of 16 KB; the sample bank's region
(copies 0-13) leaves 9 for projects once claimed. Re-measure with `fw/build.sh` (the "RAM by object" and "image ... left" lines).

**Also done 2026-12-07** (earlier in the day): REST on SONG writes a chain of blank phrases (as many as the neighboring
chains on the row, 4 if none; one rest chain reused) and on CHAIN clears the phrase and steps down; an empty chain plays a phrase of
silence then the next row; clone is the M8's (SHIFT + OPTION then EDIT = chain only, a double tap = deep clone), and every held
button acts when its time passes, not on release; PERFORMANCE: no SYNC key, the bottom-left key saves a snapshot when held, help
under the keys' mode shows what a key does without doing it; the splash is the cursor writing F8 TRACKER down a phrase.

## Uncommitted (commit next)

- **PAD CLICK** (SETTINGS): the pad keys' click -- and the keyboard's switch key and the rest key's -- 0-8,
  the output stage's own, never in the USB audio, only while stopped (its section above). `f8_settings_t`
  gained a byte; SET_FORMAT 2.

- **Own identity:** package `FM-1_7108` (PT/FM is `FM-1_7101`); USB names "FM-1 FM-8", manufacturer "FM-8",
  serial "FM8" (`fw/tools/build.py`, `fw/device/main.c`, `fw/device/usb.c`). The pinned update loader is unchanged.
- **MIDI OUT instrument** (`IT_MIDIOUT`): CHANNEL, BANK, PROGRAM (sent when changed), ten CC slots A-J (number +
  value, OFF = `0x80`), FX `CCA`-`CCJ` and `PGM`. Notes end at the track's next note, OFF, KIL, key release, STOP.
  No sound, no filter/mixer/mods. `inst.p` grew 16 -> 32 bytes. Tested in `fw/tests/player_test.c` (message order,
  no hanging notes, no audio); UI screenshot `inst-midi` in `ui_test.c`. Not yet heard from the emulator's MIDI out
  or the FM-1.
- `fw/core/snd/tables.h`: the FM-1 *does* have a single-precision FPU (`-mcpu=r3 -mfprev1`, as Mutable Dreams
  builds); F8 Tracker does not enable it.

## MIDI OUT (2026-11-13: fixed, tested on the host; not yet heard from real gear)

Done: solo and mute end the left-out tracks' notes (in the audio context); a message the platform's queue refuses
waits in a 128-message backlog in order and goes first at the next half (tested: eight MIDI OUT tracks, the queue
refusing every other half: nothing lost or out of turn); CC values a note sends go only when changed (reset at
each play); messages go at their block's frame (`plat_midi_tx_at`) instead of the half's start; REC on a CC number
field gives that slot's default; CLOCK OUT (PROJECT): F8 a tick (24 PPQ), FA at play, FC at stop.
Still open:
1. Note numbering: screen C-4 sends MIDI 48 (most gear calls it C3). Decide whether to keep.
2. No song position pointer; no clock or transport in (F8 Tracker cannot follow other gear).
3. Try it: emulator page with a MIDI output picked; then on the FM-1 with a synth or a DAW's MIDI monitor.

## Before more instruments

1. **Flash the FM-1 and measure** the audio interrupt's load. (Done for MACROSYN, 2026-11-13: see its section; HYPER X8 waits, HYPERSYN step 1.)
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

- **Flash ~83 KB** (code 24.4 KB, tables 57.9 KB, data 0.9 KB). F8 Tracker has ~373 KB free.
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
   F8 Tracker's crt0 does not run `.init_array`: hold the voices so no constructor runs (Init() on zeroed storage, as
   Mutable Dreams' `dreams.cpp` does with Plaits) and have the build fail on `.init_array` / `__cxa_atexit`.
4. A C wrapper (`extern "C"`: init, shape, pitch, timbre/color, strike, render 24-sample blocks into F8 Tracker's 64).
5. MACROSYN instrument: SHAPE, TIMBRE, COLOR, DEGRADE, REDUX (the last two are in `braids.cc`'s app layer, not
   `MacroOscillator`: reimplement), mod destinations TIMBRE/COLOR/DEGRADE/REDUX, FX commands, UI page, tests.
6. Check what `-DTEST` switches in braids/stmlib (the measurement used it) so the size matches what ships.

**The gate is CPU:** measure on the FM-1 first (heaviest models x 8 tracks). Rough bound: Braids fits one voice
at 96 kHz on a 72 MHz Cortex-M3 (< ~750 cycles a sample); the FM-1 has ~8,160 cycles a sample per core at 360 MHz
and 44.1 kHz, so 8 heavy voices could take most of a core. Core 2 is idle in F8 Tracker and can take voices.

Host ranking (x86, ns a sample at 96 kHz, relative to CSAW 4.9 ns): HARMONICS 3.4x, TRIPLE_SQUARE 3.0x,
SINE_TRIANGLE 2.7x, CYMBAL 2.5x, WAVE_PARAPHONIC and PLUCKED 2.4x; most models 1.5-2.1x; CLOCKED_NOISE 0.4x. No
outlier: the whole spread is ~8x. Estimate for 8 voices of the heaviest at 44.1 kHz: ~25% (host-scaled) to ~75%
(Braids' 750-cycle bound) of one 360 MHz core. **Device test: HARMONICS on all 8 tracks.**

## DRUMSYN (not on the M8): planned

Samples are F8 Tracker's tightest limit (1 MiB flash; the kit is 127 KB), so a drum synthesizer is the best use of the
free flash. Plan:
- **Engines: Mutable Instruments Plaits' drums** (MIT, the same family as Braids): analog bass drum, synthetic bass
  drum, analog snare, synthetic snare, hi-hat. Already running on the FM-1 in `../mutable-dreams`
  (`app/third_party/plaits/dsp/drums`). Expect ~10-20 KB of flash, little RAM, light CPU.
- Our own additions: tom (the bass drum tuned up), clap, rim, cowbell (integer, as `gen_samples.py`'s recipes).
- **Instrument:** MODEL, DECAY, TONE, SNAP (attack / noise), SWEEP (pitch envelope / FM), DRIVE; the note tunes it;
  velocity is the accent; mods reach the fields. A **KIT** mode as SAMPLER's: a model a key from F-4, one instrument
  a kit (32 parameter bytes: 8 drums x 4 settings).
- **The catch: Plaits uses float.** The FM-1 has a single-precision FPU (`-mcpu=r3 -mfprev1`, as Mutable Dreams
  builds); F8 Tracker does not enable it. Enable it for those units only and keep floats out of every context but the
  audio's (no FPU state to save across interrupts); check Mutable Dreams' build for how it does both, and add a
  check that no soft-float or soft-double helper is linked.
- Order: after (or with) the CPU measurement; the drums are light.

## SCALES (the M8's Scale view): planned (2026-11-23, revised after review), GAPS.md gap 4

What the M8's is (operation manual v20260421, read from the PDF this time, not from memory):

- **p. 28** — "Scales allow defining and quantizing note related events": **project transpose, chain
  transpose, note entry, the ARP command, the PIT FX command, the PIT modulation modifier in FMSynth**, and
  MIDIOUT's CHD/ADD (the last two are not in F8 Tracker's MIDIOUT: N/A). Up to **16 user scales per project**; scale
  "00" is the default for all 8 tracks; each track can use a different one; **SCA** assigns a scale + key
  signature to a track, **SCG** globally; **the instrument's TRANSP option enables/disables the scale**
  (F8 Tracker's `inst.transp`, which today only gates transposition). **The Key is a global setting** (the root of
  the default scale), overridable per track by SCA. Each of the **12 intervals** of a scale is enabled ("EN")
  with an optional **detune of -24.00 to +24.00 semitones**. Scales can be named and loaded/saved per project
  (SD card: out of reach here), and on power-up the M8 preloads 92 factory scales from `/Scales/Factory`.
- **p. 29** — the view's shortcuts: DIRECTION moves the cursor, **OPTION+LEFT/RIGHT the previous/next scale,
  OPTION+UP/DOWN the first/last**.
- **p. 78** — **SCA XY: key signature (X) and scale number (Y) for the track; SCG XY the same for the song.**
- **p. 38** — the Project view has a **SCALE** field ("default scale to be used on song playback").
- **p. 60** — Hypersynth's SCALE parameter consumes the song's scales (the dependent consumer; gap 5's "SCALE
  waits for scales" is this).

**Revised 2026-11-23 after review** (the decisions are the user's; the reasons are below each). What changed from the
first draft: old saves and the instrument library keep loading (a migration, not a retirement); playback snaps
only what is *added* to a written note, never the note itself (choice **A**); one pitch function instead of two
snapping hooks; detune as a 16-bit field shown in semitones; no mini-map place; PRESETS steps the scale; undo
watches one scale, not the block; the RAM figure corrected; the factory set made sixteen; FMSynth's per-sample
PIT modifier and the ARP-in-degrees question deferred and named.

**The data** (`fw/core/seq/model.h`):

```c
typedef struct { char name[F8_NAME]; uint8_t en[12]; int16_t det[12]; } f8_scale_t;   /* 48 B */
/* f8_project_t gains, before `song`: uint8_t key, scale;  f8_scale_t scales[16];   (770 B) */
```

`det` is in **centi-semitones** (-2400..2400), shown as **+SS.CC semitones** (the manual's own notation), on a
new 16-bit signed field kind -- `FK_SHEX` is one byte (-128..127) and cannot hold it, and ±0x960 in hex would be
unreadable. `model_new` fills the 16 slots from a compiled-in factory set (the M8's SD preload, the FM-1's way);
ERASE DATA resets them with everything else. **Sixteen**: 00 CHROMATIC (all twelve on, no detune: snapping
against it moves nothing, so the default is a no-op), MAJOR, MINOR, HARM MIN, MELODIC MIN, MAJ PENT, MIN PENT,
BLUES, DORIAN, PHRYGIAN, LYDIAN, MIXOLYDIAN, LOCRIAN, WHOLE TONE, HALFWHOLE DIM, **HARM MAJ** (the draft listed
fifteen).

**Saves: a migration, not a retirement.** The draft bumped `FORMAT` 7 -> 8 and let old saves go unloadable, as
5, 6 and 7 did. That is no longer acceptable: there are songs on the device now, and the **instrument library
checks the same `FORMAT`** (`save.c`: `ih.format != FORMAT`), so every saved instrument would go too although
instruments do not change. So:

- `FORMAT` 8 for projects, and **`save_load` accepts a format-7 save**: its header and data are read with the
  format-7 layout (the old part sizes are known: everything before `song` minus the new 770 B), and the scale
  block is filled from `model_new`'s defaults (key 0, scale 00, the factory sixteen). `layout()` gains the old
  layout's hash as a second accepted value for format 7 only.
- **The instrument library gets its own format number** (`IFORMAT`, starting at today's 7), so a project
  change never again retires the instruments. It moves only when `f8_inst_t` or the table does.
- Tests (`save_test`): a format-7 project written by the old code path loads with its song intact and the
  default scales; an instrument saved before the change still loads.

**RAM** (corrected: the draft said ~28 KB spare). After undo the device's spare zone keeps its 8 KB **with
2,144 B over**; the 770 B leave about 1.4 KB. It fits -- but **run `fw/build.sh` after each step**: the host
tests cannot see the RAM check, and it is the device build that fails.

**The core** (a small unit in `fw/core/seq/`, integer only): for a scale and an offset, the **nearest enabled
interval** (ties: up, said and tested); `scale_note` (a MIDI note against a key -> the snapped note plus the
matched interval's detune as a fraction) and `scale_off` (a semitone offset -> the snapped offset, its octave
kept). Two conventions the manual does not state, both pinned in the tests: a scale with **no interval enabled
passes its notes through**, and **SCA/SCG `FF` clears** the track's or the song's override (falls back to the
project's default). SCA/SCG with a key nibble of **C-F** (not a pitch class) leave the key as it was and take
only the scale nibble.

**What is snapped, and when -- choice A (the M8's list, literally).** The manual lists the quantized events: note
entry, project transpose, chain transpose, ARP, PIT (and FMSynth's PIT modifier). It does **not** list notes
already written in a phrase, so **a written note plays as written**: a note deliberately off the scale stays
off it, and choosing a scale does not change a song that has no transposes. What the scale shapes is what is
*added* to a note:

1. **Note entry** (`ui.c`, the phrase view's keys and MIDI note recording): the key's note is snapped against
   the cursor's track's active scale *as it is written*. What is stored is on the scale; nothing later rewrites
   it.
2. **At playback, one pitch function** (`player.c`, new `track_pitch(t)`): the written note `n` plus the offsets
   the scale governs -- chain TSP, project TRANSPOSE, table transpose, aux table, ARP, PIT -- summed to `o`.
   **If `o` is 0 the result is `n`, exactly as written** (A, by construction: no scale moves an untransposed
   note) -- **but it takes its interval's detune** when that interval is enabled (step 2.5: the detune is how a
   microtonal scale is made, so it must reach an ordinary written phrase; an off-scale written note has no
   interval and plays with no detune); **otherwise it is `snap(n + o)`** against the track's active scale, so a transposed or arpeggiated
   note lands on the scale. (Snapping `n + o` rather than adding a snapped `o` to `n` is what keeps a
   transposed melody in the key: a step that falls between scale notes is moved, not carried.) Bend, fine, vibrato and glide stay continuous, added after. The draft snapped in both
   `trigger()` and `apply_pitch()`, which would add an interval's detune twice; here both call
   `track_pitch`: `trigger` takes its whole-note part (MIDI OUT sends whole notes, and the keys' LEDs and the
   view read it), `apply_pitch` its full value with the detune. The active (key, scale) per track: its SCA, else
   the song's SCG, else the project's -- audio-context state, runtime like GRV. All of it inside the existing
   `inst.transp` gate (TRANSP OFF: no scale, as no transpose).
3. **Stored values are never rewritten.** No edit-time snapping of TRANSPOSE, TSP, ARP or PIT (the draft's
   step 3): playback snaps their *effect*, so a value set under one scale stays itself when the scale changes,
   and undo has nothing to unpick.

**Open, named so it is not decided by accident:** does ARP step the scale by *degrees* (ARP 37 = third and
seventh degree up) or by *semitones snapped* (+3 and +7 semitones, each to its nearest scale note)? In a
pentatonic they give different notes. First pass: **semitones snapped** (the simple reading, and what PIT
does); the question goes in GAPS for checking on an M8.

**Deferred: FMSynth's PIT modifier** (`voice.c:408`, applied per sample inside the voice). Snapping it there
costs CPU in the voice for a stepped glide few will want; it waits until someone asks.

**The view** (`ui.c`, `V_SCALE`, the fifteenth). **No mini-map place**: the map is laid out for five columns
(`MM_X` = 240 - 5 cells) and LEFT of PROJECT would be a sixth. It is reached the way FX is from the mixer: **SEL
on the PROJECT page's new SCALE field** opens it, HOME (or GLO) comes back. `VIEW_NAMES`, the nav arrays (all
-1 for it) and the `V_COUNT` asserts follow. The page is one scale a screen: its number and name up top with
**KEY** (the global, its home per p. 28), then the twelve intervals a row -- the note name against the current
key, EN on/off, and DET (+SS.CC) -- and a hint row.

- **Stepping the scales:** **PRESETS** steps the sixteen on this page (SEL held: to the first/last), as it steps
  the instrument on the INST. pages -- it works with the pad off. The pad's **OPTION+LEFT/RIGHT** (previous /
  next, wrapping) and **OPTION+UP/DOWN** (first / last) are the manual's p. 29 and do the same.
- **Knobs:** the page is added to `knob_page`, so K1 is the field at the cursor and K2-K4 the next three down,
  as on every page of settings.
- **EDIT+OPTION** resets the slot to its factory scale (`model.c` exposes the factory set).
- **Undo** watches **the scale shown (48 B) and the `key` / `scale` bytes**, not the 770 B block: in a 6 KB
  history the block would leave room for about seven edits.
- The PROJECT view gains **SCALE** (the default scale number; SEL on it opens the page). The instrument's
  TRANSP help line gains the scale's half of its job. (Optional, not in the first pass: the phrase page's
  footer showing the cursor's track's active key/scale.)

**The commands**: `FX_SCA` and `FX_SCG`, **appended at the end of the command ids (just before `FX_COUNT`)**,
with their names and one-line descriptions at the end of the engine tables (the asserts on the tables catch a
missing one); `SEQ_CMDS` still lists them with the sequencer's, so the help shows them there. (Step 2 put them in
the sequencer block beside GGR/RTO/RMX/ARC, which moved every later id by 2: ids are stored raw in phrases and
tables, so format-7 songs and the library's instruments would load with the wrong commands. Step 2.5 undoes it.) `cmds_test` sweeps every
offered command, so its song gets a TRANSP-on instrument, a non-chromatic scale and a **chain transpose** (under
A a scale only moves what is added to a note, so the test needs something added), and SCA/SCG must move the
render.

**Not in this:** loading/saving scales between projects (no card slot: the storage tier, gap 2), the 92-card
factory set (the 16 compiled in take its place), Hypersynth's SCALE parameter (gap 5, the consumer), MIDIOUT's
CHD/ADD, FMSynth's PIT modifier (above). Flash cost is small (~1 KB: the factory table and the page).

**Order** (each step: its tests, then `fw/build.sh` for the RAM check, then commit):

1. **Model, factory set, saves**: the struct, the factory sixteen, `FORMAT` 8 **with the format-7 load path**,
   `IFORMAT` for the library. `scale_test.c` / `run_scale.sh` (the factory scales' identities, the chromatic's
   no-op, nearest-neighbor: ties up, octave wrap, the detune range, the all-off pass-through) and `save_test`
   (a format-7 project loads with default scales; an old instrument still loads). Pure data, no behavior.
2. **Playback and entry**: `track_pitch`, SCA/SCG, note entry's snap. `player_test`: a written off-scale note
   with no offsets **plays as written** (A's defining case); the same note under a chain transpose comes out on
   the scale; ARP's notes on the scale; SCA 01 for a track, SCG for the song, FF clears, key nibble C-F keeps the
   key; TRANSP OFF bypasses; a scale's detune heard once, not twice. `cmds_test` extended. `ui_test`: a key
   written in the phrase lands on the scale.
2.5. **Fixes to step 2** (from its review; one commit, before step 3):
   - **Command ids back where they were (blocker).** Move `FX_SCA`/`FX_SCG` to just before `FX_COUNT`, their
     names/full names/descriptions to the end of the engine tables; keep them in `SEQ_CMDS`. Every id from
     `FX_VMV` on returns to its step-1 value. A comment above the enum: ids are stored in saves, new commands
     go at the end only. `save_test`: a format-7 save (`save_write_test7`) with a VOL in a phrase step and a
     PIT in a table step loads as `FX_VOL`/`FX_PIT` with their values; an instrument with a table command
     written to the library reads back as the same command. `flow_test`'s name sweep still passes.
   - **The detune reaches written notes (the M8's behavior).** In `track_pitch`'s TRANSP-on, `o` 0 branch:
     r = (note - key) mod 12 against the active scale; enabled -> the note unchanged, `det = scale.det[r]`;
     not enabled -> unchanged, det 0. TRANSP off: still no scale, no detune. (CHROMATIC's detunes are all 0,
     so a default song is untouched.) `player_test`: flip "a written on-scale note with no offsets undetuned"
     to detuned by its interval; add an off-scale written note (no detune, no snap), a transposed note's
     detune heard once, TRANSP off no detune. `track_pitch`'s comment says the same.
   - **A track's SCA cleared on stop.** `stop_all` clears every track's `sca_on` as it does SCG (entry while
     stopped would otherwise snap against a stale SCA). SCA resets when a track starts and carries across the
     phrases of a chain (step 2's commit said "at phrase start": the code is right, the words were not).
     `ui_test`: after a phrase with an SCA plays and stops, an entered note snaps to the project's scale.
   - **Recorded, not changed:** since step 2 the transposes are applied continuously, not at note start, so
     a TSP or a new chain row's transpose retunes a note still ringing. Into GAPS, to check on an M8.
3. **The page**: V_SCALE, PROJECT's SCALE field (SEL opens), PRESETS / OPTION stepping, the knobs, the reset,
   undo of an EN/DET edit. `ui_test` and `flow_test` (the user's pass); `ui_minimap_ok` unchanged (no map place).
3b. **The page, redone** (step 3's `17235d3` was reviewed and does not work: the page cannot be opened, its
   knobs cannot edit a scale, KEY has no field, and it has no tests. Keep its view plumbing -- the enum entry,
   `VIEW_NAMES`, the nav and mini-map `-1`s, HOME -> PROJECT, the undo case -- and rebuild the rest. One commit,
   or two if the tests come apart cleanly; each with tests, all host runners, `fw/build.sh`.)
   - **Fields, not hand-drawn rows.** `scale_fields()` makes real fields: row 0 the scale number (FK_HEX
     0-0F, its name from `prj.scales[i].name`, not the factory table) and **KEY** (an enum C..B, `prj.key`);
     then a row per interval, **EN** (FK_ONOFF) and **DET** (a new 16-bit signed kind, `FK_CENTS`: -2400..2400,
     drawn `+SS.CC` / `-SS.CC`, always a sign and two semitone digits; a knob step 1 cent, SEL held 100). With
     real fields the page's K1-K4 follow the rule every page has (`knob_field`: K1 the cursor's field, K2-K4
     the next three SELECT reaches), SELECT moves the cursor, and the footer names the four -- so **delete**
     the V_SCALE block in `knob()` (its K1-K4, its OPTION+knob cases, its SELECT/ALG overrides) and
     `scale_row`. `field_cursor_of` gains V_SCALE's own cursor (`scale_field`; today the page would share
     PROJECT's). `field_edit` handles `FK_CENTS` (and REC's default, 0); undo needs nothing more.
   - **The rows' names are against the key**: interval i is drawn as the note `key + i` (KEY D: the first row
     reads D, then D#, ...). Fit the page in 40 columns and above the footer (rows 1-12 the intervals, two
     columns of six if twelve rows do not fit with the header). The hint fits 40 columns.
   - **PROJECT's SCALE field**: its own place (row 14 is NEW's: put SCALE at row 14 column 14, or wherever is
     free -- check every field's width, the mini-map's columns 35-39 at rows 15-17), and **SEL on it opens
     V_SCALE** (`insert_value`'s V_PROJECT branch: `go(V_SCALE)`). HOME or GLO comes back to PROJECT.
   - **Stepping**: PRESETS on V_SCALE steps the scale number by one (SEL held: to the first / last, by the
     turn's sign); the pad's OPTION+LEFT/RIGHT previous/next (wrapping), OPTION+UP/DOWN first/last (the
     `pad_arrow` block is fine). SEL on V_SCALE does what SEL does on other field pages; no scale-stepping
     of its own (step 3's tested `B_SEL` held during its own press, so it always jumped to the last).
   - **EDIT+OPTION resets the slot** (`model_scale_at`) -- keep; it should say so (`say("SCALE RESET")`).
   - **Undo, the other pages**: the default case's watch (PROJECT, MIXER, MIDI, FX, EQ) stops at `&prj.key`,
     not at `prj.song`, so the 770 B of scales are not copied by every mixer or project edit (V_SCALE's own
     case watches its one scale and the two bytes).
   - **Tidy**: drop `hex_nibble`, `g_scale_name`/the exported `SCALE_NAMES` if unused after the field's name
     reads `prj.scales`, the dead OPTION+knob code, and the `big` -> `coarse` rename's churn if it is not
     wanted.
   - **Tests** (`ui_test`, and `flow_test` for the user's pass): SEL on PROJECT's SCALE opens V_SCALE, HOME
     returns; SCALE and NEW both reachable by SELECT on PROJECT; on V_SCALE K1 at an EN row toggles it once
     per detent (on, off) and K2 turns the DET below it; a DET edited +1 cent and -1 cent; the DET drawn
     `+01.50` for 150 and `-24.00` for -2400; KEY edited moves the rows' names; PRESETS and OPTION+arrows step
     and wrap; EDIT+OPTION restores a changed slot; an EN edit undone and redone; a mixer edit's undo entry is
     no bigger than before the scales.
   - **Step 2.5's leftovers**: `track_start_song` gets its `memset(s->rep_on, 0, 3)` back (step 2 dropped it
     while merging lines; a REP live at the stop carried into the next song start) with a `player_test`; the
     detune test uses **50 cents** (expect `52 * 256 + 128`: 100 cents is indistinguishable from a semitone's
     snap) and its "twice" check plays a phrase where a detuned note still sounds; a TRANSP-off-no-detune
     check; `track_pitch`'s comment says written notes are *not* moved, only detuned.
   - **The docs, corrected** (`89ff7b2` said more than was true): QUICKSTART -- the track's SCA wins over the
     song's SCG (not the reverse); FF clears to what is under (not "no scaling"); no "Step Command A/G"; the
     knobs as the page now has them. GAPS -- gap 4 stays **open** until 3b passes, then closed; gap 5 is
     *unblocked* (Hypersynth does not exist, nothing references `prj.scale` there); add the held-note retune
     (since step 2 a TSP or a chain row's transpose retunes a ringing note -- check on an M8) and the
     ARP-degrees question. M8_FEATURES -- the Scale View and PROJECT's SCALE as they are after 3b.
4. **The docs**: QUICKSTART (the page, PRESETS / the pad's shortcuts, SCA/SCG, *what a scale snaps and what it
   leaves alone*), M8_FEATURES (SCA, SCG, the Scale View, PROJECT's SCALE), GAPS (gap 4 closed, gap 5's SCALE
   unblocked, the ARP-degrees question), and MEMD.

**Still open after review:** the tie direction (chosen: up); ARP by degrees or by snapped semitones (chosen for
now: semitones); where, if anywhere, the M8 shows a track's active key/scale on the phrase page.

## CHORDS: one chord layer under MIDI OUT, Hypersynth and the keys (planned 2026-11-23)

Chords sit on scales, and more than one thing plays them, so they are one layer of their own -- not Hypersynth's
private banks (its plan below now builds on this).

**What the M8 does** (the manual names CHD/ADD only on p. 28 -- scales quantize them -- and documents neither;
the rest is from P. Ragde's M8 tutorial, sections 6.5 and 8.4):
- **CHD XY** (MIDIOUT, External Instrument): adds **two** notes to the step's note; "the two digits indicate an
  offset using the scale in effect". Under the default chromatic scale `CHD 37` is root, +3, +7: a minor triad.
- **ADD XX**: adds one note. CHD/ADD in all three FX lanes: up to **seven** notes a step; tables for more.
- **Hypersynth**: six offsets a chord, "the note choices are relative to the scale": under C chromatic E-4 is
  `04`, under C major it is `02` ("two notes up, C - D - E"). Sixteen chords **per instrument**, picked per step
  by the **CRD** command.
- So the M8 counts chord offsets in **steps of the active scale** (= semitones under chromatic). By analogy ARP
  probably does too -- recorded in GAPS as evidence, not proof; ARP stays on semitones until checked.
- A firmware changelog fixed "hanging note issue with CHD command for MIDIOUT" -- the note-offs are the trap.

**The layer** (`fw/core/seq/chord.c`, no state):
- `int chord_tones(int root, const int8_t *steps, int n, int key, const f8_scale_t *sc, uint8_t *note,
  int16_t *det)`: the root as given (choice A: a written note is not moved), each offset counted in the scale's
  enabled intervals from the root's place (an off-scale root counts from its nearest enabled interval below), each
  tone with its interval's detune; an all-off scale counts semitones; clamped to 0-127. Host-tested exhaustively
  (every factory scale x 12 keys x every offset; chromatic == semitones; C major `CHD 24` on D gives D F A).
- The track's chord: the step's CHD/ADD tones (that row's note only) plus the CRD chord (sticky until the next
  CRD or the track's start). Built after the transposes, from `track_pitch`'s note, under `sc_active` and the
  TRANSP gate as every scale use -- so a chain TSP moves a progression *diatonically*.
- **Chord banks**: the M8's are per instrument; F8 Tracker's `inst.p` is 32 B, so they are the **song's**
  (`prj.chords[16][6]`, offsets in scale steps, `F8_NONE` unused, 96 B, sixteen defaults: triad, 7th, sus2/4,
  add9, 6th, 9th, power, octaves, ...). A deviation, written in M8_FEATURES. In the part before song, wherever
  it reads best; **no load path for saves without it** -- before a release a layout change retires old saves
  (FORMAT 9 dropped the format-7 conversion; see save.c). RAM: 96 B of the spare.
- **Commands** at the enum's tail (after SCA/SCG, room to 255): `CHD XY`, `ADD XX`, `CRD 0X`. CHD/ADD on
  MIDI OUT (and later any polyphonic path); CRD on Hypersynth and on MIDI OUT (an F8 Tracker extension: a bank chord
  sent out). On a mono internal engine they do nothing, and the help says so.

**MIDI OUT chords:**
- Up to seven note-ons a step, at the step's frame, in order root first; the track remembers the sounding notes
  (7 B x 8 tracks) and every way a note ends ends all of them: a new note, OFF, the phrase/song stop, mute,
  solo, a track's restart, a table's retrigger, a CHD row with no note (the ones still ringing keep ringing).
- `player_test`: each of those endings leaves nothing sounding (a sweep of note-on/note-off counts per channel),
  the backlog's order with eight tracks of seven notes. **Measured after the fact (step 2): 112 messages, not 56**
  -- the step's own burst is the old chord ending *and* the new one starting (8 x 7 ends + 8 x 7 ons), all inside
  the one audio half that ran the step, with a table's sends sharing it. The backlog held 128, so it went to 256
  (voice.c's `MBL`, 512 B); a dropped message can be a note's end, and the drop is silent.

**Step 2 done** (`CHD`/`ADD` at the enum's tail, 128/129, so no old song's step renumbers; the track keeps its
sounding chord (`chord[7]`, `chord_n`, `chord_ch`); `chord_silence` / `track_note_off` / `track_note_kill` route
every ending; `chords()` in `player_test` covers the pitch counting (scale steps, TRANSP off as semitones, ADD
both ways), the no-note `CHD` row, the dedup, mute, and every ending's per-channel balance; the heaviest step's
burst measured as above).

**The keys** (the ask: the keyboard plays chords from different roots):
- When the cursor's track has a chord in force, **each key is a root**: the key's note plus the chord's offsets,
  in the track's scale. C major and a triad (`CHD 24`): C plays C E G, D plays D F A, G plays G B D -- the
  keyboard plays the key's diatonic chords. Chromatic: the same chord shape on every key.
- Which chord: the cursor's row's CHD/ADD/CRD if it has one, else the track's last (what it played last), else
  none (single notes). **KEYS: NOTE / CHORD** -- a toggle (the footer says which), so plain notes are always one
  press away.
- **The sound**: on MIDI OUT the chord goes out live, stopped or playing -- the FM-1 is then a chord controller
  for outside gear. On Hypersynth it is the engine's own. On a mono engine the preview is the root only.
- **Writing**: the key writes the root; with KEYS: CHORD and a row with no chord, the chord command goes in the
  first free FX lane (CHD on MIDI OUT, CRD on Hypersynth), so the step plays what was heard. With the lanes full,
  the root only, and it says NO FREE FX.
- Key up ends the chord's notes; a second key while one is held ends the first chord (legato, no overlap). The
  keys' LEDs light the chord's tones.
- **MIDI IN** on the record channel is the same as a key: a note in is a root, so an outside keyboard plays the
  scale's chords through F8 Tracker out of MIDI OUT.
- Later, not the M8's: an inversion / spread (CHD's two digits are both offsets, so it needs a field or a
  command of its own); a chord held on the keys written as a bank (the Hypersynth plan's "chord entry").

**Step 3 done** (CRD and Hypersynth wait for steps 4-5; what is written below is what a key does today):
- **The toggle is the keys' existing switch, one stop more** (the user's call): the last black key or OCT- + OCT+
  goes M8 PAD -> NOTES -> CHORD -> M8 PAD. CHORD's keys are notes, as NOTES', so the pad is off in it. The footer
  says `CHORD` and the chord a key plays now (its first two commands, or `NONE`).
- **The chord in force** is ui.c's `keys_chord_of`: the row's CHD/ADD (the phrase view; the row the key writes to,
  LIVE REC's included), else the track's last -- `last_chd`, the CHD/ADD columns of the last row the track played
  a chord from, kept past plain notes and stops (in `player_view_t`) -- else none. ui.c pushes it every poll
  (`player_keys_chord(track, fx)`, double-buffered as the audition instrument is); the player reads it.
- **The sound**: stopped, the key plays on the track's own voice (`trigger` with the chord); playing, or from a
  view with no track, on the keys' voice, whose added tones are kept in a `chord_out_t` of their own (`keys_co`)
  and ended by the key's release or the next key. A track's and the keys' chord share `chord_play` /
  `co_silence`.
- **MIDI IN**: a note that sounds the cursor's track is a root (any MIDI IN channel the track answers, not only
  REC NOTE CH -- the sound module, not the recorder, is what makes the sound); other tracks stay single notes.
  A LEGATO track does not slide a chord: its root is struck again with the chord. A note recorded on REC NOTE CH
  takes the chord into the row as a key's does.
- **Writing** is all or nothing: a chord of two commands needs two free lanes; with fewer, the root alone and
  `NO FREE FX`. A row with a chord of its own is never added to.
- **LEDs**: the player publishes every added tone sounding (`chord_lit`, a bit a note: the tracks' and the keys')
  and the keys light them as they light a track's note.
- Tests: `player_test`'s `keys_chords()` (each root's diatonic chord, two keys legato, the keys' voice, none in
  force, another track's chord, a mono engine, the track's last chord, MIDI IN in MONO and LEGATO, every case's
  per-channel balance); `ui_test` (the written chord, the full lanes, a row's own chord, the LEDs lit and dark);
  `flow_test` and `ui_test` walk the switch's three stops.

**Step 4 done** (FORMAT 10, IFORMAT 9: old saves retired, no load path):
- **The bank**: `prj.chords[16][6]` (int8, scale steps) after the scales in the part before song -- outside the
  default undo watch's span, so a mixer edit does not copy it; the CHORDS page watches the chord shown. Unused
  is `F8_CHORD_OFF` (-128), **not** `F8_NONE`: 0xFF is -1, a real offset. Sixteen factory chords in scale steps
  (`model_chords`; triad, 7th, sus2, sus4, add9, 6th, 9th, 11th, 13th, power, octaves, triad + octave, open,
  quartal, triad below, triad over the octave below), so under a seven-note scale they are the key's own chords;
  under 00 CHROMATIC they count semitones (CHD 47 is the major triad there).
- **CRD** in the sequencer's block, after ADD. A row's own CRD is read with its note (`chord_steps` takes the bank
  chord's used offsets after the row's CHD/ADD columns, up to seven tones); `exec_cmd` makes it the track's
  (`crd`), which every later note without a CRD of its own takes, until the next CRD or the track's start (reset
  where SCA's is). Values past `0F` stop it. `last_chd` carries the sticky CRD, so the keys play what the track
  last played. On a one-voice engine it does nothing, as CHD and ADD (`cmds_test` says why).
- **The CHORDS page** (`V_CHORDS`): SEL on PROJECT's CHORDS field, HOME back (no place on the map, as SCALE). One
  chord a screen: the KEY and the cursor track's scale, the root row, six offset rows (signed hex, `---` unused)
  each with the note it makes, and the chord's tones. K3 the chord, SELECT the offset, K1 a step, K2 seven, REC
  clears, SEL starts an empty one at 00, REC held the factory chord. The keys play the chord shown (NOTES or
  CHORD; never written).
- Tests: `player_test`'s `bank_chords()` (CRD on C, sticky to a plain D, CRD FF, a stop ending it, an edited bank
  chord, seven tones, CHD + CRD with the shared tone sent once, `last_chd` holding the sticky CRD, each with its
  per-channel balance); `save_test`'s projects move a chord (the byte-for-byte round trips cover it); `ui_test`
  (the page: in, K3, K1, K2, undo, REC, SEL, REC held, the keys' tones lit, HOME out).

**Order:** 1 `chord_tones` and its tests -> 2 CHD/ADD on MIDI OUT, the note-off list and its tests -> 3 the keys
(KEYS: CHORD, the preview, writing, MIDI IN) -> 4 the banks and CRD (model, save part, a CHORDS page as GROOVE's:
one chord a screen, its offsets, the notes they make in the current key) -> 5 Hypersynth on top. Steps 1-3 need no
DSP and are checked by ear on any synth or a MIDI monitor.

## HYPERSYNTH (the M8's chord synth): planned 2026-11-17, revised 2026-11-24 (CHORDS step 5; ready to hand over)

An M8 track is one note at a time; Hypersynth is how one track plays a chord: one note in, up to seven out (the
root and six offsets: the chord layer's `CHORD_MAX`). It fits
the per-step instrument model as it is (the row's instrument a Hypersynth, its note the root), so it needs no
sequencer change. (F8 Tracker already has a chord source of a sort: MACROSYN's WAVE_PARAPHONIC, four voices whose chord
COLOR picks from a set, as the M8's Macrosynth has.)

**What the M8's is** (operation manual v20260421, p. 60): "a 6 note saw wave chord synthesizer". 16 chord banks of
up to 6 intervals; each interval two saws, detuned by SWARM and spread by WIDTH; a square sub-oscillator 1 or 2
octaves under the root. Parameters: SCALE (one of the song's scales, 00 the song/track's), CHORD (the bank, and
its intervals edited in place; copy/paste), SHIFT (cross-fade the first three intervals against the last three),
SWARM, WIDTH (00 mono to FF full stereo), SUBOSC (under 80: 2 octaves down, over: 1); then the usual filter,
AMP/LIM and the sends. The manual lists no Hypersynth FX commands.

**State going in (revised 2026-11-24, after CHORDS steps 1-4 landed):** the chord layer exists and is what
Hypersynth plays -- `chord_tones` (root + scale-step offsets -> notes, each with its interval's detune),
`chord_steps` / `chord_cmds` (a row's CHD / ADD / CRD columns -> offsets), the song's bank `prj.chords[16][6]`
(int8 scale steps, `F8_CHORD_OFF` = -128 unused), `CRD` (sticky per track: `track_t.crd`), the CHORDS page that
edits the bank, and KEYS: CHORD. **None of that is rebuilt here**: Hypersynth is the second consumer, after MIDI
OUT. Saves follow the pre-release rule: a new instrument type, parameters or commands bump `FORMAT` / `IFORMAT`
in `save.c` and retire old saves -- **no conversion code, no load path**.

**Decided (do not reopen):**
1. **Which chord a note plays** (one rule for a row, a key and MIDI IN): the root, then the row's CHD / ADD
   columns, then a bank chord -- the row's own CRD, else the track's sticky CRD, else **the instrument's
   `HP_CHORD`** (the one thing MIDI OUT does not have: a Hypersynth always plays a chord). Up to `CHORD_MAX` (7)
   tones, a tone already in the chord not doubled (`chord_play`'s rule). In `play_step` that is today's `cmds`
   list plus the HP_CHORD fallback when no CRD is in it; `last_chd` stays as is.
2. **Counting**: `chord_tones` with the track's scale under the instrument's TRANSP gate, as MIDI OUT's
   (`SCALE_PLAIN` when TRANSP is off). `HP_SCALE`: **FF (the default) = the track's active scale**
   (`sc_active`), 00-0F = that song scale -- FF, not 00, because 00 is a real slot (CHROMATIC). Unlike MIDI OUT,
   **each tone takes its interval's detune** (`chord_tones`' `det`): a scale's microtuning reaches every voice.
3. **The voice gets the chord as pitch deltas from the root** (Q8 semitones, detune included), set at note-on by a
   new `snd_chord(vi, const int16_t *delta_q8, int n)`; everything that moves the root's pitch afterwards (PIT,
   glide, vibrato, ARP, table transposes) moves the whole chord. `trigger()` computes it for `IT_HYPERSYN` beside
   the existing MIDI OUT `chord_play`; `keys_note_on` (the keys' voice, the song playing) does the same for
   `SND_KEYS`. Every way a note ends already ends the voice -- no note-off list, unlike MIDI OUT.
4. **RAM: no new static memory for oscillator state.** The data region's spare zone is **320 B over its 8 KB
   minimum** (`./build.sh` prints it; pool and variables share the region), and nine voices of ~15 oscillators
   do not fit. A voice runs one engine at a time, so Hypersynth's per-voice state lives in **MACROSYN's per-voice
   scratch** (`osc_mem[SND_VOICES][sizeof(MacroOscillator)]` in `snd/macro.cc`, PLAT_POOL, ~8.8 KB a voice): give
   it a neutral home (e.g. `macro.cc` exporting `void *engine_mem(int v, int owner)`), with **an owner tag per
   voice** -- whichever engine finds the slot owned by another re-initializes it (MACROSYN must placement-new its
   `MacroOscillator` again; it currently constructs only at `macro_init`, so a voice that went MACROSYN ->
   HYPERSYN -> MACROSYN would run on clobbered state). `voice_t` may grow by a few bytes at most (the owner tag,
   the tone count); a `_Static_assert` on the state's size against the scratch's.
5. **Stereo: two channels through the voice, the filter run twice.** WIDTH spreads each tone's saw pair left /
   right, so the engine renders L and R. The voice path today renders one `buf` and splits it by PAN at
   `fw/core/snd/voice.c:785` (`int32_t s = buf[i]; ... l = s * cl, r = s * cr`). Add a second buffer used only
   by a stereo engine: filter, AMP and LIM run per channel with their own state (a second filter state in the
   voice or in the engine scratch), PAN then balances the two, the sends take each side. **Every mono engine must
   render bit-identically to today** (a host test compares a render before / after). WIDTH 00 may skip the second
   channel (mono cost).
6. **SHIFT** cross-fades offsets 1-3 against 4-6; the root always sounds at full. SUBOSC: a square under the root,
   under 80 two octaves down, from 80 one.

**Step 1 -- measure, then STOP.** The engine's shape (two saws a tone, or one) depends on the FM-1's CPU, which
only the device reads:
- Build the oscillator core alone: `hyper_render(v, pitch, deltas, n, swarm, width, L, R)` with polyBLEP saws
  (`third_party/stmlib/dsp/polyblep.h`), the worst case **7 tones x 2 saws + the sub = 15 oscillators**, stereo,
  plus the second filter pass. Enough of `IT_HYPERSYN` for it to sound (a fixed triad is fine at this point).
- Add **HYPER X8** to PROJECT's CPU TEST (`ui.c`: `CT_*`, `cpu_test_name`, `cpu_test_load`): 8 tracks of it, a
  held seven-tone chord, the send effects on. Keep it afterwards as the regression.
- Host estimate: time a render of HYPER X8 against HARMONICS X8 (FM-1: 56% of a core) and scale -- an estimate
  only, written into this section.
- **Stop and hand back**: the user flashes the build and reads CPU TEST's MAX for HYPER X8. Rule: **at or under
  70% with the effects on, build it as the M8 has it (two saws a tone)**; over, one saw a tone with SWARM as a
  fixed per-tone detune (8 oscillators), and if that is still over, a limit on sounding Hypersynth voices (said on
  the INST. page). Record the reading here before going on.

**Step 1 built (2026-11-24), waiting for the FM-1's reading:**
- `snd/hyper.c`: integer polyBLEP (Braids' fixed-point step: the FPU stays off, so stmlib's float `polyblep.h`
  is not used), per tone two saws (SWARM: up to about +-27 cents, each tone's spread a little wider), WIDTH as
  each pair's left / right weights (00: L == R exactly), SHIFT as decision 6, the sub a band-limited square
  (SUBOSC's level is provisional: the value's distance into its half, 00 and 80 silent). The voice plays a
  **fixed seven-tone chord** (0 4 7 11 14 17 21, `HYPER_FIXED` in `voice.c`) until step 3.
- State in MACROSYN's scratch with the **owner tag** (decision 4, brought forward from step 3: without it HYPER
  X8 then HARMONICS X8 in one session would have measured MACROSYN on clobbered state): `snd_engine_mem` in
  `macro.cc`, the `static_assert` there; MACROSYN makes its oscillator again when it takes the scratch back.
- The stereo path, in its minimal form (most of step 2): `voice_block`'s AMP / LIM / filter loops became
  `amp_pre` / `filter_block` / `amp_post`, run a second time on the right channel (`lp2` / `bp2` in `voice_t`)
  for a stereo engine; the mix takes `rbuf[i]` for the right. **Mono renders bit-identical** (`run_render.sh`'s
  WAV before / after: `cmp` equal). Left for step 2: the permanent before / after test, WIDTH 00 skipping the
  second channel.
- `IT_HYPERSYN` (type 7, "HYPERSYN"), the `HP_*` layout of decision 3's step 3, defaults; no page fields, mod
  names or commands yet (step 4). **Saves made with a HYPERSYN on this build are retired at step 3** (FORMAT /
  IFORMAT bump as the rule says).
- PROJECT's CPU TEST **HYPER X8**: 8 tracks, seven tones each, SHIFT 80 (all heard), SWARM 80, WIDTH FF, SUBOSC
  40, filter LP, the three sends at 40.
- Tests: `fw/tests/run_hyper.sh` (ASan / UBSan: it sounds; WIDTH 00 L == R, 80 not; each of the four knobs
  changes the render; notes 0 / 127 with the knobs at 00 / FF in range; MACROSYN CSAW and HARMONICS after
  HYPERSYN on one voice render as fresh -- the CSAW case fails with the owner check taken out).
  `run_player.sh` / `run_vol.sh` lacked `-lm` (failing at HEAD before this); added.
- Device build: all checks pass; RAM's spare zone 224 B over its minimum (was 320); interrupts' stack worst case
  2584 B of 12032.
- **Host estimate** (`run_hyper.sh bench`, -O2, 20 s of each test, scaled by HARMONICS X8's measured 56%; the
  same scaling gives MACRO HEAVY 51-52% against 50% measured and ENGINES MIX 41% against 44%): **HYPER X8
  ~78-82% with the sends, ~77% without** -- over the 70% line, so expect the device to say one saw a tone
  unless the FM-1 does better than the host's ratio. An estimate only: the device's MAX decides.
  Where it goes (host, same scaling): the sends ~3 points; **the filter, run twice, ~19** (HYPER X8 with sends
  and filter off ~56%; HARMONICS X8's one filter ~10). So the shared 2x-oversampled filter is as much a lever as
  the saws: before cutting to one saw a tone, a cheaper filter (or the right channel's only when WIDTH > 0, step
  2) may bring it under 70%.
- **The FM-1's reading (2026-11-24, build f56375d): HYPER X8 MAX 149%, HARMONICS X8 MAX 106%, LATE climbing
  on both (500+).** The ratio, 1.41, is the host's 1.40: HYPERSYN costs what was estimated against MACROSYN.
  What moved is the baseline: HARMONICS X8 was 56% on 11-13. Since then every block runs work that does not
  depend on the voices -- the send effects (`fx_run` runs MOD / DELAY / REVERB whether or not anything is
  sent), the main EQ, the master stage (DJ filter, limiter, OTT), the meters -- all on core 1 (nothing in
  `core/` posts to core 2). Host: that fixed part is ~29% of HARMONICS X8's time today; on the device it is
  unmeasured. **Next: separate the two** -- HARMONICS X8 on the pre-HYPERSYN build (3ba5819) to rule out this
  step's refactor, and MAX stopped (no voices) for the fixed part. Hypersynth's shape is not decided until the
  baseline is back: as things stand nothing, MACROSYN included, fits eight tracks.
- **The split** (PROJECT shows each stage's worst % of a half since MAX's reset: VO FX EQ MS ETC), FM-1:
  stopped 0 / 33 / 0 / 2 / 0 (MAX 37); HARMONICS X8 64 / 33 / 0 / 2 / 5 (MAX 106). The effects ran every block
  with nothing sent. **Fixed:** an effect runs only while sent to or for a line's length after its wet last
  passed -66 dB (its LFO keeps time meanwhile) -- stopped now MAX 7 (FX 3). Moving the effects' block code
  into core 2's room (RAM, `fx_blocks`) changed nothing: HYPER X8 FX 32, VO 110, MAX 149. So the effects cost
  a third of a core whenever they are in use, and code fetch from the flash is not why; the host's ratios have
  matched the device each time (FX / HARMONICS 0.32 on both). Next: DELAY and REVERB onto core 2 (MOD FX stays
  on core 1: a block's lag would move the flanger and comb the phaser against the dry). That frees at most ~30
  points on core 1 while something is sent; it does not make HYPER X8 fit (VO alone 110%): the voices are the
  larger term (the platform has a voice-job path for core 2, `PLAT_C2_VOICE_JOB`), and HYPERSYN's shape is
  still open.
- **The reverb on core 2** (2026-11-24): `pl_c2_job` in core 2's room, a block behind (its return mixed into
  the next block; its input and return in `.c2_bss`, a NOLOAD section in the room above core 1's write limit);
  MOD FX and DELAY stay on core 1 in their own block (a block's lag would move the flanger and comb the phaser).
  Its LFO a parabola (core 2 reads no flash). PROJECT shows C2 (core 2's MAX) or why it is not running. FM-1,
  new CPU TEST **HARM+FX X8** (HARMONICS X8, three sends at 40): **MAX 119 -> 94, C2 24**; HARMONICS X8 (no
  sends) 75. Core 2 had been held (a crash ban, likely from the 149% runs) until a power cycle: after an
  overload, power-cycle before reading C2. The split's figures are each stage's own worst half, so they add up
  past MAX (VO 76 + FX 25 > 94): read MAX for the total.
- Seen in the split: **the sends cost the voices ~12 points** (VO 64 without, 76 with, HARMONICS X8): each
  voice's send loop (six products a sample, 64-bit gains). The next cheap lever, before HYPERSYN's shape.
- **The voices split across the cores** (2026-11-25): each block core 2 renders tracks 5-8 (`pl_v2_job`, the
  platform's voice job, run from the image) into its own mix and sends while core 1 renders 1-4 and the keys;
  DRUMSYN's scratch moved to the stack. Renders bit-identical on the host. PROJECT's split is now the costliest
  half's stages (they add up to it). CPU TEST **RUN ALL**: stopped and the five tests, 8 s each, one table.
  **FM-1: every test under 100% on both cores, LATE 0 -- HYPER X8 included. Decision (step 1's rule, read
  per core): HYPERSYN is built as the M8 has it, two saws a tone.** Step 1 is done; step 2 next.

**Step 2 -- the stereo voice path** (decision 5), with the mono bit-identity test, before the engine needs it.
**Done 2026-11-25:** the path landed in step 1; now WIDTH 00 (as modulated) renders mono (one channel, one filter
pass: `hyper_render`'s r null, `pair_mono`), and `run_hyper.sh` pins the five mono engines' renders (filter, AMP,
both LIM kinds, no sends) to 3ba5819's, from before the stereo path -- built against that tree and this one, the
same.

**Step 3 -- the engine and the chord hand-off:** `IT_HYPERSYN` at the end of the instrument types; `inst.p`
(`HP_CHORD` 0-F, `HP_SHIFT`, `HP_SWARM`, `HP_WIDTH`, `HP_SUBOSC`, `HP_SCALE` -- the four a modulation slot reaches
at `p[1..4]`: SHIFT SWARM WIDTH SUBOSC); `snd_chord`; decisions 1-3 in `trigger()` and `keys_note_on`. MACROSYN's
re-initialization on a voice's change of engine (decision 4) lands here, with a test that plays MACROSYN, then
HYPERSYN, then MACROSYN on one track and compares MACROSYN's render with a fresh one.
**Done 2026-11-25:** `hyper_chord_on` in `player.c` (decisions 1-3): the caller's steps (the row's CHD / ADD /
CRD, the track's sticky CRD, or the keys'), then `HP_CHORD`'s bank chord when no CRD was among them (`trigger`
and `keys_steps` say so); `HP_SCALE` FF the track's active scale, 00-0F a song scale; TRANSP off: semitones;
each tone its interval's detune; doubles dropped; handed to the voice by `snd_chord` (the deltas live in
HYPERSYN's scratch, not `voice_t`: the data region has 144 B to spare). From `trigger` (rows, MIDI IN, a key
on a stopped track), `keys_note_on` (the keys' voice, the song playing) and the library's audition. The fixed
chord is gone; HYPER X8 plays bank chord 0F made six offsets. FORMAT 11 / IFORMAT 10 (old saves retired).
Tests (`run_hyper.sh`): A-4's root 440 Hz; CHORD 00 under CHROMATIC (0 +2 +4) and MAJOR (C E G); a row's CRD
over it; CHD with it (a doubled tone dropped); HP_SCALE; TRANSP off; an interval's detune reaching its tone;
every bank chord at notes 0 and 127 (ASan); a key stopped (the track's voice) and playing (the keys' voice).
MACROSYN after HYPERSYN: step 1's test. Next: step 4 (the page, the mods, the commands).

**FM-1 reading, 2026-11-25 (after the master stage's rewrite: the DJ filter's ZDF SVF, the limiter's ATK / REL,
SOFT CLIP; screen in four bands):** RUN ALL, HYPER x8: MAX 89 %, C2 77 %, LATE 0, VO 71, FX 8. The GUI felt
responsive with the frame drawn four times.
After tier two (two-band OTT, the ZDF filters, LFO T shapes), RUN ALL: HYPER x8 MAX 90 %, the rest well under; a song
saved before save REVISION 2 (its LFOs converted to T shapes) loaded sounding the same.

**Step 4 done 2026-11-25:** INST. fields CHORD (its bank chord's offsets beside it; SEL opens CHORDS at it, HOME
back to INST.), SHIFT SWARM WIDTH SUBOSC (K1-K4 from SHIFT), SCALE (00-0F a song scale; **`HP_SCALE_TRACK` 10**,
one past them as MIDI OUT's OFF is, the track's -- not FF, which a field cannot reach cleanly). **A new HYPERSYN's
SCALE is 01 MAJOR** (the user's call): CHORD 00 is C E G on any song, a CHROMATIC one too, where the track's
scale would make the triad's steps 2 4 a C D E cluster. Mod destinations SHIFT SWARM WIDTH SUBOSC; FX `SHF SWM
WID SUB` after DRUMSYN's. An edit to CHORD or SCALE re-chords the held note (`hyper_rechord`, from what the chord
was made of, kept in HYPERSYN's scratch). `cmds_test` hears CHD / ADD / CRD change HYPERSYN's render (574
commands, none dead); `mods_test` its four. **KEYS: CHORD only where it sounds** (the user's ask): the keys'
switch skips CHORD unless the instrument in hand is MIDI OUT or HYPERSYN, and the cursor moving to another drops
the keys to NOTES (`keys_chord_ok`).

**Step 4 -- the page, the mods, the commands:** INST. page fields (CHORD shows the bank's offsets beside it, e.g.
`+02 +04 --` -- **not editable there**: SEL on it opens the CHORDS page at that chord, which already edits the
bank, scale steps; it opens on `ch_num`); the page's fields as the other engines' (`ui.c`'s instrument fields,
the per-type branch beside `IT_MACROSYN`'s), K1-K4 on SHIFT SWARM WIDTH SUBOSC; mod destinations the same four
(`model.c`'s `f8_mod_dest_name`, a table as MACROSYN's `X[]`); FX commands one a knob in the engines' block after DRUMSYN's (`model.h` + the three name tables in
`model.c` + `SEQ_CMDS`' engine list + `snd_param`), F8 Tracker's own (the M8 documents none). CHD / ADD / CRD stop being
"silent by design" on this engine: `cmds_test` must hear them change the render on IT_HYPERSYN.

**Tests** (as MACROSYN's): the root at A-4 is 440 Hz; each tone's pitch is the chord layer's (`chord_tones` +
detune) under MAJOR and CHROMATIC; every bank chord at notes 0 and 127 under ASan; SHIFT / SWARM / WIDTH / SUBOSC
each change the render; WIDTH 00 renders L == R; KEYS: CHORD on a Hypersynth track sounds the chord on the track
(stopped) and on the keys' voice (playing); the mono engines' renders unchanged; `./build.sh`'s RAM check passes.

**Later, if wanted: chord entry from the keys.** On a Hypersynth row's note column, a chord held on the keys writes
its lowest note as the root and its other notes into a bank chord (the first unused, or the row's CRD's), as
scale steps: the keyboard's polyphony used without making a track polyphonic.

## F8 TRACKER: one page, user samples, the name (planned 2026-11-23; the name F8 Tracker 2026-11-30)

The user's ask: one HTML that is both the install page (`fw/web/install.html`, built by
`fw/tools/make_installer.py`) and the emulator (`emulator/index.html` + `main.js`, its one-file form built by
`emulator/build.py --page`), that can also **replace the SAMPLER's samples**; and the project stops calling
itself PT/FM -- it is **F8 Tracker** (first planned as Dirtyvave F8 Tracker).

**Revised 2026-11-23 after looking at the other FM-1 firmwares** (`../Felucca`, `../sloop-fm1`, `../fm1-loom`,
ferluht's fm1-lofi): every one keeps its factory samples in the image and puts **user samples in a bank of
their own in the writable data area**, uploaded over USB **while the device runs** (no reinstall; an install
keeps them), played in place through the plain XIP window -- Felucca 240 KB of slots at `0xA0000`, LOOM-8 216 KB
of IMA ADPCM (`fm1-loom/app/dsp/sample.h`), SLOOP four ~7.4 s slots, fm1-lofi a 520 KB pack of 2-bit ADPCM. The
room comes from project storage. The first draft's idea (re-packing the firmware with the samples in it) is
dropped: heavy, and a reinstall for every sample change.

**Found while checking: F8 Tracker has no transfer at all yet.** `app_sysex` is a stub ("project transfer over SysEx:
later", `fw/core/app.c`) and `seed_active()` returns 0: the install page's UPLOAD/DOWNLOAD DISK and `seed.js`'s
backup speak PT/FM's record protocol and PT/FM's disk (songs, patterns, cartridges), which F8 Tracker's firmware does
not answer. So the first thing to build is the transfer; with it, projects live on the computer too, and the
FM-1 needs **fewer save slots** (the user's condition: "if we have a way to also save out projects through this
html then we can have fewer save slots").

1. **The transfer** -- **done 2026-11-30 for the project slots** (`store/xfer.h` the protocol: LIST, READ,
   BEGIN/CHUNK/END, ERASE, ABORT on commands 50-5F; `save_file_*` in save.c; `fw/web/xfer.js` the page's client;
   `run_xfer.sh`: the firmware on the host, then xfer.js against the emulator's). Not yet: the library and the bank
   (the bank is step 2's). The plan: (`fw/core/store/xfer.c`, new; `app_sysex` calls it; the device's SysEx framing and its
   7-bit packing as the update path has them): LIST (each project slot: used, name, format, length, CRC; the
   instrument library's slots; the sample bank's header), READ a slot's save (its bytes as `save.c` wrote them,
   header and CRC included: the file *is* the save, so any format the firmware loads, the file loads), WRITE a
   slot (into a free copy, the same commit order as `save_write`: data, read back, header last), ERASE a slot;
   the same for the library and the sample bank. Writes refused while the player runs or a save is unsaved
   (as the update's request waits). Main loop only; the flash's own erase/program silence the audio as now.
   Tests: host `xfer_test` (a round trip of a project, a refused write, a torn write leaving the old copy), the
   emulator's `plat_web` through the same path.
2. **Fewer slots, a sample bank** -- **2a done 2026-11-30**: `SAVE_SLOTS` 8 (`SAVE_SLOTS_ALL` 22: slots 9-22
   are OLD -- they load, delete and download, the LOAD list shows them as OLD_0xx, SAVE and uploads refuse them);
   every copy still read and written, a save going past the bank's region (copies 0-13) first. **2b done
   2026-11-30**: `store/bank.h` (the format: a header block of 16 entries of 32 B, the data IMA ADPCM in blocks of
   128 samples from 0x94000), CLAIM (a slot's project in the region moved out, FULL if no room, then the region
   erased and an empty bank), the bank as slot 80 in READ / BEGIN-CHUNK-END / ERASE, LIST's bank fields and each
   slot's in-region bit; xfer.js claim/readBank/writeBank/eraseBank. **2c done 2026-12-01**: the SAMPLER plays it -- SAMPLE 0F-1E the bank's slots (`U01 NAME`, `U03 ----` empty), `SP_SID` p[9..10] (set when SAMPLE is turned; another sample in the slot plays nothing and INST. says MISSING), a voice's 33-frame ADPCM window in WAVSYNTH's `wave` (a union: no RAM), the bank published to the sound by `bank_on_change` (null before any write to the region: xfer_test watches every write), a bank sample's step capped at 8 frames a frame (16 cost ~2.3x HARMONICS on the host), CPU TEST `USER SMP X8` (in RUN ALL) on a stand-in bank over the built-ins' bytes (**the FM-1, 2026-12-01: MAX 89, C2 81, LATE 0, VO 74, FX 6**: in budget, no dropouts; VO as the host's ~75%; CLAIM, a full bank's WRITE and the boot's CRC not noticeable); the block format fixed: 128 frames, the header the decoder's state *before* the block (not WAV's 129). (`save.c`, `settings.c`'s map comment). Decided: **8 project
   slots** in 9 copies (the 6 at `0xE5000-0xFD000` and 3 at `0xCB000-0xD7000`), freeing **`0x93000-0xCB000`,
   224 KB, contiguous**, for the bank. In **4-bit IMA ADPCM** (LOOM-8's, its checkpoints for random access): ~20 s
   at 22 kHz, ~28 s at 16 kHz; 2-bit (fm1-lofi's) would double that, rougher. The bank: a header (`"FM8S"`, a
   version, the CRC, up to 16 entries: name, offset, length, rate, slices), then the data. The SAMPLER's list:
   the fifteen built-in samples, then the bank's (an absent or bad bank: none, never a crash). `FORMAT` is not
   touched (a save's layout does not change); slot numbers 9-22 go.
   **Existing saves:** the old firmware has no transfer, so nothing can back them up before the update. The bank
   is therefore **claimed only at the first sample upload**: until then the new firmware still reads copies in
   `0x93000-0xCB000` (old saves appear, loadable, in a list of "old slots" that can be loaded and saved into one of
   the 8, or downloaded by the page). The page's first sample upload lists what is still there and offers to
   download it, then erases the region.
2b. **How the SAMPLER sees them -- no filesystem.** The M8 browses files on its card; F8 Tracker has no card and needs
   none: the bank is a flat table (up to 16 entries) at a fixed flash address, and the *page* is the file
   browser (the WAVs live on the computer; the bank is what was written). What changes, by where it is:
   - **One index space** (LOOM-8's): `SP_SAMPLE` 0-14 the built-in fifteen exactly as now (old songs unchanged),
     15-30 the bank's sixteen slots. `snd_sample_count()` = 15 + 16 always, so the field's range never moves;
     `snd_sample_name()` gives a bank slot as `U01 NAME`, an empty one `U03 ----` (it plays nothing, as an empty
     Felucca slot plays its sine: silence here). `snd_sample_slices()` reads the entry's markers, so SLICE and
     SLI work on user samples as on KIT. (BREAK, 14, removed 2026-12-23: its number stays empty.)
   - **A sample's identity**: each bank entry carries a 16-bit id (the CRC of its audio). The instrument keeps
     it in a spare byte pair of its 32 (`SP_SID`, after `SP_STEPS`: `f8_inst_t` does not change size, so no
     `FORMAT`/`IFORMAT` move; 0 = a built-in or not set). When the bank is rewritten and a slot now holds other
     audio, the INST. page shows `SAMPLE MISSING` rather than silently playing the wrong sound, and a later step
     can look the id up in another slot (a reordered bank). Songs and library instruments moved between devices
     behave the same way.
   - **Reading**: in place, through `plat_flash_ptr` (the plain XIP window over the user area, as the debug part is
     read; the emulator's `plat_web.c` gives its flash array). The bank's header is read once at boot and again
     after each upload, in the main loop, and published to the audio as one pointer.
   - **Decoding**: `render_smp` keeps its mu-law path for the fifteen; a user sample takes an **IMA ADPCM** path.
     ADPCM decodes forward only, but the SAMPLER plays backwards, ping-pongs, loops, starts mid-sample (STA) and
     jumps to slices, so the bank stores a **checkpoint every 128 samples** (the decoder's state; LOOM-8's
     scheme, about 2 % of the bytes) and each voice keeps a small window cache (~80 B: a 32-sample decoded window
     and its state). Forward playback decodes 1 step a sample; a jump or reverse decodes up to 129 from the nearest
     checkpoint. **Costs to measure:** RAM 9 voices x ~80 B = ~720 B of the ~1.4 KB left after the scales (the
     device build is the check), and CPU on the worst case (9 voices in reverse ping-pong: the CPU TEST gets a
     USER SAMPLE entry).
   - **Rewriting the bank while it plays**: an upload first **drops** the bank (the audio's pointer to NULL: every
     voice on a user sample stops, as LOOM-8's `smp_user_drop`), then erases and writes, then reads the new header.
     The transfer refuses while the transport runs, so this is a held key's tail at most.
   - **Tests**: `sampler_test` (a bank of known tones: every play mode forward/back/ping-pong on a user sample
     matches the same audio as a built-in within the codec's error; slices; START mid-sample; an empty slot is
     silent; a bad bank header gives no user samples, no crash; `SAMPLE MISSING` after a slot is rewritten), and
     the emulator plays an uploaded bank.
3. **The page's PROJECTS part** -- **done 2026-12-01**: `fw/web/projects.html` (the PROJECTS tab): the 8 slots (name,
   size, OPEN / EDITED / OTHER FORMAT), the old slots when any hold a save, the bank and the library; per slot DOWNLOAD
   (`.f8prj`), UPLOAD (or a file dropped on the slot; asks before replacing, warns on the open slot), ERASE (asks,
   offers DOWNLOAD FIRST); the bank downloaded as `.f8smp`; BACK UP EVERYTHING (one `.f8bak`: every slot with a file,
   old ones too, the bank, the library -- `xfer.js` packBackup / unpackBackup, tagged sections, unknown types
   skipped) and RESTORE (its plan shown first: WRITE / EMPTY / SAME / SKIP, "empty the slots empty in the backup"
   ticked; old slots never written; an unclaimed FM-1's room asked for as SAMPLES asks, declined: the bank skipped).
   The library went over the transfer for it: **slot 81** (`xfer.h`), its file the 8 groups' blocks (32 KB), each
   group written as a save of its own (`save.c` inst_lib_file_*; xfer_test cuts the power at every write), LISTED
   gaining the library's entries and the CRC of its entry pages (the headers' sequence numbers are the device's).
   `fw/web/link.js` is now the SAMPLES and PROJECTS tabs' one way to the FM-1 or the emulator, every request through
   `F8_page.serial` (two tabs on one port took each other's answers). Tests: xfer_test (the library: read, write
   with retries, damaged, out of order, busy, cuts), xfer_web_test (library, backup, restore, a new FM-1's claim),
   `projects_chrome.cjs` (optional). Not yet run against the FM-1 itself. **RENAME** (2026-12-01): a slot's project
   read, its NAME changed in the header and in its NAME record (`xfer.js` renamed(): 11 of the FM-1's characters,
   padded with "-" as the FM-1 pads), written back; names shown without the padding. xfer_test loads a project the
   page renamed and finds the new NAME.
4. **The page's SAMPLES part** -- **done 2026-12-01**: `fw/web/samples.html` (the SAMPLES tab; `make_page.py` writes xfer.js and `bank.js` in): sounds dropped on slots U01-U16 (any the browser decodes; mono, resampled, normalized, encoded by `bank.js` as the FM-1 decodes), slots swapped by dragging, a name, a rate per slot, trim, slices by hand (shift-click, drag, right-click), EVEN N or the hits found; heard as encoded; the room's meter; WRITE / LOAD to the FM-1 (Web MIDI, the port that answers LIST) or the emulator tab (page.html's `F8_page.emulator()`), the CLAIM asked once (old slots listed, each downloadable as `.f8prj`); a bank file `.f8smp`; the work kept in IndexedDB. An unchanged sample keeps its bytes and id. Tests: `bank_web_test.mjs`, the C/JS encoders byte for byte, xfer_web_test's page-built bank, `samples_chrome.cjs` (optional, headless Chrome). Not yet run against the FM-1 itself. The plan was:  drop WAVs (mono-mixed, resampled, normalized, ADPCM-encoded in the page),
   name, slices (even N or the WAV's cue markers), a meter of the 224 KB, playback *after* the encoding (what the
   FM-1 will play), WRITE to the FM-1 or the emulator, save/load the bank as a file (`.fm8smp`).
5. **One page** -- **the shell done 2026-11-30**: `fw/tools/make_page.py` writes `build/fw/f8tracker.html` (dev) /
   `dist/f8tracker.html` (release), `fw/web/page.html` with tabs INSTALL (the install page as it is built), EMULATOR
   (`emulator.html`, every emulator build writes it now) and SAMPLES (a note until 1-4 exist); each page in a srcdoc
   frame made the first time its tab opens (its origin the page's: IndexedDB and Web MIDI as alone; no style or id
   shared). Both builds call it last. Still to do, as below: one shared look and one MIDI connection instead of two
   pages framed. The plan: `fw/tools/make_page.py` (replacing `make_installer.py` and `emulator/build.py --page`'s page
   output) builds `dist/f8tracker.html`, one file, offline: a header (F8 Tracker, the build, the connected FM-1),
   then three parts -- **DEVICE** (install firmware, clean install, demo/custom disk, the official-firmware
   return), **SAMPLES** (above), **EMULATOR** (the virtual FM-1 of `panel/`, its disk upload/download, record,
   MIDI). One USB/MIDI connection serves DEVICE and the emulator's MIDI controller; the emulator's flash stays in
   IndexedDB. The debug page (`debug.html`) stays a separate dev tool. Tests: `run_web.sh` and the installer's
   tests on the new page; the page works from `file://`.
6. **The name** -- **done 2026-11-30, as F8 Tracker** (the plan below said Dirtyvave F8 Tracker; what was done: the
   screens -- a splash, ABOUT, the crash screen --, the pages' titles and logos, the USB strings "F8 Tracker" /
   "FM-1 F8 Tracker" (the serial kept), `f8tracker.*` builds, `.f8dsk` disks (`.ptfmdsk` still opens), `F8_*`
   macros, `F8*` JS globals, `tools/f8_records.py`; the emulator's IndexedDB and the pages' keys read their old
   names when the new are empty. Kept: every magic and the SysEx id's bytes; the update loader's screen, pinned by
   its hash, still says PT/FM until the loader is changed on purpose). The original plan: everything user-visible says **Dirtyvave
   F8 Tracker** / F8 Tracker: titles, headings, the start screen's letters, the README/BUILD/QUICKSTART. Code names follow:
   `PTFM_*` macros -> `F8_*` (`PTFM_DEBUG`, `PTFM_VERSION`, `PTFM_BUILD`, ...), `ptfm.wasm.js`/`ptfm.bin`/
   `ptfm.fwsc`/`ptfm.map` -> `fm8.*`, the JS globals (`PTFM`, `PTFM_seed`, ...) -> `FM8*`, `ptfm_records.py`.
   **Compatibility kept:** a disk is written `.fm8dsk` but `.ptfmdsk` still opens; magic bytes already in flash
   or in files (`PTDP`, `PTFMDISK`, disk/record magics) keep their values (only the names in code change), as do
   the SysEx ids the installer and the device share; the emulator's IndexedDB keeps its old store name or
   migrates it once. **The GPL notices stay**: every `Copyright (C) 2026 Vasily Kazantsev` and the SLOOP
   scripts' `Leo Kuroshita, Hügelton Instruments` lines remain, and the page and README credit "based on PT/FM
   by Vasily Kazantsev". Done as one mechanical commit, *first*, with every runner and `fw/build.sh` green, so the
   later steps are not mixed with renames.

**Order:** 6 (rename) -> 1 (transfer) -> 3 (projects on the page: worth having by itself) -> 2 (slots and bank) -> 4 (samples) -> 5 (the one page) ->
docs. Each: tests, `fw/build.sh`, commit. **Decided (the user, 2026-11-23):** 8 project slots; 4-bit IMA ADPCM;
the 15 built-in drum samples stay beside the bank for now.

## Later

- EXTERNAL INST (needs audio input; unclear on the FM-1).
- `--debug` builds no longer compile (no store/crc); output files are still named `ptfm.*`.
SELECTION cursor -> should light up corresponding note on keyboard when it is in keyboard mode

## Key shortcuts list screen

A single screen that lists every key shortcut, in one place, so the user never has to memorise them or
leave the instrument to look them up. Reached from the SYSTEM SETTINGS view (or a held HOME), one screen
per category (song/chain/phrase/table editing, instrument/mods, mixer/effects, pad/keyboard, global),
scrollable with K3/K4, PRESETS steps categories. Each line: the key/chord, what it does, and the view it
applies in. Printed from the same help strings the UI already uses (`f8_cmd_name`, the view's field
labels, the pad map), so it stays in sync as commands are added. A test (`shortcuts_test`) sweeps every
listed combination and asserts the corresponding handler exists.

## Performance mode (snapshots + live key effects)

A performance/play mode where the keyboard keys do something musical *while held*, beyond writing notes.
Snapshots are part of it: a snapshot is the saved performance state (below) that can be recalled instantly.

**The mode and the keys (user's calls, 2026-12-04):** performance mode is **a mode, not a page** -- the
user navigates to the phrase or track they want to perform on and the effects act where the cursor is.
Its own shortcut: **the pad's SHIFT + the keys' switch (KEY_MODE), outside PHRASE** (there the pair is
REC's); the header shows `PERF` while it is on. On, the keypad's keys map to performance effects (in
keyboard terms the keys are the keyboard, not the pad); the pad keeps navigating. Two keys are wired:
**F#3 (key 1, the left black key) saves the snapshot, F-3 (key 0, the left white key) recalls it**, at the
press. The other keys are the effects as each is built.

**The effects (user's list, 2026-12-04):** while the phrase plays you see which row is playing -- the
retrigs act on **that** row, not the cursor's:
- **Retrig / repeat the playing row** at a fixed subdivision while a key is held: one key each for
  **1/32, 1/16, 1/8, 1/8 triplet, 1/4 and 1/4 triplet** (the user's additions, same day: 1/8t above 1/8,
  1/4t above 1/4, 1/32 above 1/16). The note re-triggers at that rate, velocity unchanged, until release.
- **Momentary max send to DELAY**, and the same for **REVERB** and **CHORUS** -- the active instrument's
  send goes to max while held, back where it was on release.
- **Two octaves up / two octaves down while held** (transient transpose; the plan's octave pair, doubled).
- **Reverse direction** while a key is held: the phrase steps backward; releasing resumes forward.
- **Gate / stutter while held**; **freeze / hold the current row** while held.
- **More than one effect held at a time** (retrig + a reverb send, say): the effects are independent
  momentary flags per track, set on the key's press and cleared on its release -- not a mode each.

Each effect is a momentary override (cleared on release), not a saved setting, so performance is
reversible in real time. Snapshots let the performer save and recall the full state between songs or
sections. Order: the snapshot done (2026-12-04), then the mode + its two snapshot keys (done 2026-12-04),
then each key effect one at a time with its own test.

### Recording performance mode -- BUILT 2026-12-04 (the user's three calls: shared lanes, no snapshot
command, a new recording replaces)

The goal: what the performer does live -- effects held and released -- is recorded and plays back with the
song, saved with the project, and editable like any other part of it.

**The shape the machine already has: commands.** Everything else live in F8 Tracker is a command -- sends
(FX_CHO/DEL_SEND/REV), track volumes (FX_VT1-8), scales (FX_SCA/SCG), rotation (FX_ROT). A recorded
performance is the same grammar: the keys' presses and releases become commands in the phrase's FX lanes,
on the rows the performer played over (playing: the live row of the phrase the track is on; stopped: the
cursor's row). Playback needed no new path at all: exec_cmd drives the same player_perf bits the keys do,
so recorded and live performance are the same mechanism by construction.

What was built:
1. **The sends needed no new commands** -- their own (FX_CHO / FX_DEL_SEND / FX_REV): max on the press,
   the instrument's value back on the release (player_perf's release has already restored it). Five new
   commands for the rest, at the enum's tail and CMD_OF_ID's end: `FX_RTG` (retrig 01-06 the rates, FF
   off -- the off need not know which rate sounded), `FX_RVR` reverse, `FX_GTG` gate, `FX_FZG` freeze
   (01 on, FF off), `FX_OCT` (signed semitones: 18 two up, E8 two down, 00 none). No FX_SNP -- the
   snapshot stays live-only (the user's call).
2. **The gesture:** REC held in the mode toggles PERF REC (the REC LED shows it; the footer says
   `PERF REC: EFFECTS WRITE TO THE ROW`, and the held effects' names take a `REC ` prefix). Every
   press/release writes its pair into the row's FX lanes -- the shared lanes (the user's call): the first
   free one, the row's written commands untouched; a full row says `ROW FULL` and drops it. A new
   recording over the same rows replaces (the pairs overwrite as written; no takes).
3. **The FX help grid** took ten a row from column 0 (the five commands had taken it past the screen;
   the last three-letter name ends at column 38). After this, a scroll.
4. **What is NOT recorded:** the snapshot's own save (OCT- OCT+ is a state save between takes), the mode
   toggle, navigation. The recording is the playing.
5. **Tests:** player_test's perf() plays the retrig's new semantics (see the Changelog's correction
   below); ui_test records an octave hold through REC and finds FX_OCT in a row's lane; flow_test's keys'
   preview check resets the master -- the help walk's last command had gone into a phrase the song later
   played, and with the new grid it was VMV, silencing every preview after it (the test's fragility, not
   the firmware's).

The event-stream design (tick-precise takes, separate storage) stays on the shelf unless 16-row
granularity ever proves too small.
