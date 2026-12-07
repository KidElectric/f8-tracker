# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 F8 Tracker contributors
"""fw/core/snd/click.h: SETTINGS' PAD CLICK (kept in the tree, as samples.h), synthesized here so it is F8 Tracker's
own: a short high-passed noise tick with a damped 1.9 kHz body, 16-bit, read in place from the flash.

    python3 -I fw/tools/gen_click.py [OUT]      (from fm-8/; OUT defaults to fw/core/snd/click.h)

The same script gives the same bytes (a fixed seed).
"""
import math
import os
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def onepole_lp(x, fc, rate):
    a = math.exp(-2 * math.pi * fc / rate)
    y = np.empty_like(x)
    s = 0.0
    for i, v in enumerate(x):
        s = (1 - a) * v + a * s
        y[i] = s
    return y


def hp(x, fc, rate):
    return x - onepole_lp(x, fc, rate)


def main():
    dst = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "fw", "core", "snd", "click.h")
    rate = 44100
    n = 512
    rng = np.random.default_rng(20261125)
    t = np.arange(n) / rate
    noise = rng.standard_normal(n)
    noise = hp(noise, 2500, rate)
    noise *= np.exp(-t / 0.0020)
    body = np.sin(2 * np.pi * 1900 * np.cumsum(t)) * np.exp(-t / 0.0015)
    s = 0.6 * noise / np.max(np.abs(noise)) + 0.4 * body / np.max(np.abs(body))
    s[0] = 0
    s *= 16384 / np.max(np.abs(s))
    x = np.clip(np.round(s), -32768, 32767).astype(np.int16)
    x[np.abs(x) < 16] = 0
    L = ["/* SPDX-License-Identifier: GPL-3.0-only",
         " * Copyright (C) 2026 F8 Tracker contributors */",
         "/* SETTINGS' PAD CLICK: the pad key's click, made by fw/tools/gen_click.py (do not edit): 44.1 kHz,",
         " * 512 frames (~11.6 ms), int16, peak 16384 (half scale): a high-passed noise tick with a damped",
         " * 1.9 kHz body. The output stage (out.h) plays it after MASTER and LINE GAIN, through the soft",
         " * ceiling; USB audio never has it (the computer taps the mix before that stage). Read in place",
         " * from the flash. */",
         "#ifndef FM8_CLICK_H", "#define FM8_CLICK_H",
         "#include <stdint.h>", "#include \"../plat.h\"", "",
         "#define CLICK_N 512", "",
         "static const int16_t CLICK_SMP[CLICK_N] PLAT_C2_RO = {"]
    for i in range(0, n, 12):
        L.append("    " + ", ".join(str(int(v)) for v in x[i:i + 12]) + ",")
    L += ["};", "", "#endif", ""]
    with open(dst, "w") as f:
        f.write("\n".join(L))
    print("gen_click: %d B of click -> %s" % (n * 2, dst))


if __name__ == "__main__":
    main()