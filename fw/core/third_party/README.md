# Third-party code

- `braids/`: Mutable Instruments Braids' oscillators, from <https://github.com/pichenettes/eurorack> commit
  `f4cfa7697095a28d292bff758beb51deb49b5a86` (2026-10-12). Copyright 2012 Emilie Gillet, MIT License (the
  notice is in each file). FM-8's changes are marked `FM-8:`: `resources.cc`, `resources.h` and `fm8_rate.h`
  are regenerated for 44.1 kHz by `fw/tools/gen_braids.py` (the upstream tables are in
  `fw/tools/braids_upstream/`), and the time constants counted in samples in `digital_oscillator.cc` are rescaled.
- `stmlib/`: the parts of <https://github.com/pichenettes/stmlib> Braids uses. Copyright Emilie Gillet, MIT
  License (`stmlib/LICENSE`).
- `compat/`: the C and C++ headers these need, for the FM-1 and the emulator (no C library there). `algorithm`,
  `cmath`, `inttypes.h`, `math.h`, `new` and `string.h` are Mutable Dreams' (`app/compat`, MIT); the rest are FM-8's.
- `plaits/`: Mutable Instruments Plaits' oscillators and drums, MIT. **Vendored but unused**: DRUMSYN plays
  `snd/drum_voice.c` instead (below), Plaits being float and FM-8 having no FPU enabled. Kept for reference.

## Felucca's drum voices (`snd/drum_voice.c`, not in this directory)

`fw/core/snd/drum_voice.c` is **Felucca's** (`firmware/src/drum_voice.c`), by Leo Kuroshita (@kurogedelic),
Hügelton Instruments, GPL-3.0-only -- the same author and licence FM-8's platform layers already come from
(`README.md`'s credits). DRUMSYN's models are its twelve designed drum types.

The file is Felucca's, unchanged apart from a prelude at the top that supplies the primitives its BSP normally
provides, and maps the table names onto FM-8's:

| Felucca's | FM-8 |
|---|---|
| `dsp.c`: `clamp`, `mulq15`, `mulq16`, `sine_i`, `softclip`, `tsvf_t`, `tsvf_coef_k`, `noise32` | the same, in the prelude |
| `SINE[1025]`, `SVF_G[128]`, `CTL` (generated) | `DRUM_SINE`, `DRUM_SVF_G`, `CTL` (in `tables.h`) |
| `pitch_inc` (generated) | `drum_pitch_inc` |
| `TANH_Q15[257]` (generated) | `DRUM_TANH_Q15` |

Felucca's `pitch_inc` rounds to 1 unit below FM-8's `NOTE_INC` at some notes (its own table's rounding): kept
as it is, so the engine stays its author's.
