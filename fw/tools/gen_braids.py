# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 F8 Tracker contributors
"""Braids' tables for F8 Tracker's sample rate: fw/core/third_party/braids/resources.cc, resources.h and fm8_rate.h.

    python3 -I fw/tools/gen_braids.py [RATE]      (from fm-8/; RATE defaults to 44100)
    python3 -I fw/tools/gen_braids.py --check     the generator at 96000 gives upstream's files byte for byte

Braids (Mutable Instruments, MIT) runs at 96 kHz; its tables come from braids/resources/lookup_tables.py (Python 2).
Only the tables that depend on the rate are made here, by that file's formulas in Python 3, and written over the
upstream resources.cc / resources.h (kept in fw/tools/braids_upstream/); every other table is upstream's as it is.
fm8_rate.h holds the time constants digital_oscillator.cc counts in samples, rescaled: an excitation's decay
d / 4096 a sample becomes (d / 4096) ^ (96000 / RATE), a delay of n samples n * RATE / 96000, and the per-sample rate
lut_granular_envelope_rate gives is scaled there by BRAIDS_RATE_SCALE_Q12 (the table stays upstream's: scaled, it
would not fit its 16 bits).
"""
import math
import os
import re
import sys

import numpy

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
UP = os.path.join(ROOT, "fw", "tools", "braids_upstream")
OUT = os.path.join(ROOT, "fw", "core", "third_party", "braids")
BRAIDS_RATE = 96000
DECAYS = (3340, 3072, 4093, 1536, 1200)         # digital_oscillator.cc's set_decay() constants (KICK, SNARE)
DELAYS = (48, 192)                              # its set_delay() constants: 1e-3 * 48000, 4e-3 * 48000 samples


def tables(sample_rate):
    """{name: (c type, values)}: lookup_tables.py's rate-dependent tables at sample_rate"""
    t = {}
    excursion = 65536 * 65536.0
    a4_midi, a4_pitch, highest_octave = 69, 440.0, 128
    notes = numpy.arange(highest_octave * 128.0, (highest_octave + 12) * 128.0 + 16, 16)
    pitches = a4_pitch * 2 ** ((notes - a4_midi * 128) / (128 * 12))
    t["oscillator_increments"] = ("uint32_t", (excursion / sample_rate * pitches).astype(int))
    t["oscillator_delays"] = ("uint32_t", (sample_rate / pitches * 65536 * 4096).astype(int))

    cutoff = 440.0 * 2 ** ((numpy.arange(0, 129) - 69) / 12.0)
    f = cutoff / (sample_rate / 2)
    max_resonance = 0.99985
    f[f > 0.25] = 0.25
    bandpass_coeff_1 = -2 * numpy.cos(2 * numpy.pi * f)
    gains = []
    for ff in list(f):
        n = numpy.arange(2000)
        response = numpy.sin((n + 1) * 2 * numpy.pi * ff) / numpy.sin(2 * numpy.pi * ff)
        response *= max_resonance ** n
        response /= (2 * ff) ** 0.5
        gains.append(numpy.abs(response).max())
    gains = numpy.maximum(1, numpy.minimum(256, 16384.0 / numpy.array(gains)))
    t["resonator_coefficient"] = ("uint16_t", -bandpass_coeff_1 * 32768.0)
    t["resonator_scale"] = ("uint16_t", gains)

    cutoff = 440.0 * 2 ** ((numpy.arange(0, 257) - 69) / 12.0)
    f = cutoff / sample_rate
    f[f > 1 / 8.0] = 1 / 8.0
    f = 2 * numpy.sin(numpy.pi * f)
    resonance = numpy.arange(0, 257) / 260.0
    damp = numpy.minimum(2 * (1 - resonance ** 0.25), numpy.minimum(2, 2 / f - f * 0.5))
    t["svf_cutoff"] = ("uint16_t", f * 32767.0)
    t["svf_damp"] = ("uint16_t", damp * 32767.0)
    t["svf_scale"] = ("uint16_t", ((damp / 2) ** 0.5) * 32767.0)

    attack = numpy.linspace(0, 1, int(sample_rate * 0.025 / 4)) * 0.2 * 32768
    decay = numpy.linspace(1, 0.8, int(sample_rate * 0.005 / 4)) * 0.2 * 32768
    t["bowing_envelope"] = ("uint16_t", list(attack) + list(decay) + [decay[-1]] * 32)
    attack = numpy.linspace(0, 1, int(sample_rate * 0.005 / 4)) * 1.3 * 16384
    decay = numpy.linspace(1, 0.8, int(sample_rate * 0.01 / 4)) * 1.3 * 16384
    t["blowing_envelope"] = ("uint16_t", list(attack) + list(decay) + [decay[-1]] * 32)
    return t


def body(values):
    """stmlib's resources_compiler: four a line, %6d (truncating), UL from 2^31"""
    out = []
    for i in range(0, len(values), 4):
        out.append("  " + ", ".join(("%6d" % v if v < 1 << 31 else "%6dUL" % v) for v in values[i:i + 4]) + ",\n")
    return "".join(out)


def patch(cc, h, sample_rate):
    for name, (ctype, values) in tables(sample_rate).items():
        values = list(values)
        head = "const %s lut_%s[] = {\n" % (ctype, name)
        i = cc.index(head) + len(head)
        j = cc.index("};\n", i)
        cc = cc[:i] + body(values) + cc[j:]
        h, n = re.subn(r"(#define LUT_%s_SIZE )\d+" % name.upper(), r"\g<1>%d" % len(values), h)
        assert n == 1, name
    return cc, h


def rate_h(sample_rate):
    k = BRAIDS_RATE / sample_rate
    decay = lambda d: int(round(4096 * (d / 4096.0) ** k))
    L = ["// SPDX-License-Identifier: MIT",
         "// F8 Tracker: Braids' time constants counted in samples, for %d Hz (made by fw/tools/gen_braids.py)." % sample_rate,
         "#ifndef BRAIDS_FM8_RATE_H_", "#define BRAIDS_FM8_RATE_H_", "",
         "#define BRAIDS_SAMPLE_RATE %d" % sample_rate]
    for d in DECAYS:
        L.append("#define BRAIDS_DECAY_%d %d   // set_decay(%d) at 96 kHz" % (d, decay(d), d))
    for n in DELAYS:
        L.append("#define BRAIDS_DELAY_%d %d   // set_delay(%d) at 96 kHz" % (n, int(round(n / k)), n))
    L.append("#define BRAIDS_RATE_SCALE_Q12 %d   // 96000 / %d, Q12: a rate counted a sample" % (
        int(round(4096 * k)), sample_rate))
    L.append("// set_decay(4092 + (decay >> 14)): its four values")
    L.append("#define BRAIDS_DECAY_4092_4 { %s }" % ", ".join(str(decay(4092 + i)) for i in range(4)))
    L += ["", "#endif", ""]
    return "\n".join(L)


def main():
    up_cc = open(os.path.join(UP, "resources.cc")).read()
    up_h = open(os.path.join(UP, "resources.h")).read()
    if "--check" in sys.argv[1:]:
        cc, h = patch(up_cc, up_h, BRAIDS_RATE)
        ok = cc == up_cc and h == up_h
        print("gen_braids: at 96000 the tables are upstream's" if ok else "gen_braids: DIFFERENT from upstream at 96000")
        if not ok:
            for a, b in zip(cc.splitlines(), up_cc.splitlines()):
                if a != b:
                    print("  ours: " + a + "\n  upst: " + b)
                    break
        return 0 if ok else 1
    rate = int(sys.argv[1]) if len(sys.argv) > 1 else 44100
    cc, h = patch(up_cc, up_h, rate)
    note = "// F8 Tracker: the rate-dependent tables made for %d Hz by fw/tools/gen_braids.py (upstream: 96000).\n" % rate
    open(os.path.join(OUT, "resources.cc"), "w").write(note + cc)
    open(os.path.join(OUT, "resources.h"), "w").write(note + h)
    open(os.path.join(OUT, "fm8_rate.h"), "w").write(rate_h(rate))
    print("gen_braids: tables for %d Hz -> %s" % (rate, OUT))
    return 0


if __name__ == "__main__":
    sys.exit(main())
