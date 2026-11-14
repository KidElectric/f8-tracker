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
