# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 F8 Tracker contributors
"""fw/core/snd/hyper_waves.h: HYPERSYN's SHAPEs but the first (SAW is computed: hyper.c), a cycle each, 16-bit, read in
place from the flash. Three versions of each, with fewer harmonics the higher the note, so none aliases.

    python3 -I fw/tools/gen_hyper.py [OUT]      (from fm-8/; OUT defaults to fw/core/snd/hyper_waves.h)

The names and their order are the M8's (firmware 6.6.0's Hypersynth Shape); its waves are not published, so these are
F8 Tracker's own reading of the names. Each is brought to a saw's loudness (RMS), or to full scale where that is less.
"""
import os
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
N = 4096                                # the cycle worked in
LEVELS = [(512, 32), (256, 10), (256, 3)]   # a version's points and its highest harmonic
P = 2 * np.pi * np.arange(N) / N


def add(amps):
    """a sum of sines: {harmonic: amplitude}"""
    return sum(a * np.sin(n * P) for n, a in amps.items())


def shapes():
    H = range(1, 33)
    return [
        ("SOFT SAW", add({n: 1 / n / (1 + (n / 6) ** 2) for n in H})),
        ("DARK SAW", add({n: 1 / n / (1 + (n / 3) ** 3) for n in H})),
        ("SQUARE SOFT", add({n: 1 / n / (1 + (n / 7) ** 2) for n in H if n % 2})),
        ("TRIANGLE", add({n: (-1) ** (n // 2) / n ** 2 for n in H if n % 2})),
        ("SINE", np.sin(P)),
        ("SINE 3X", add({1: 1, 3: 0.7})),
        ("SINE FB", np.sin(P + 1.5 * np.sin(P))),
        ("SINE FOLD", np.sin(4.5 * np.sin(P))),
        ("SINE RING", np.sin(P) * (0.5 + np.sin(7 * P))),
        ("SINE HALF", np.maximum(np.sin(P), 0)),
        ("SINE ORGAN", add({1: 1, 2: 0.8, 3: 0.6, 4: 0.5, 6: 0.3, 8: 0.4})),
    ]


def version(w, points, top):
    f = np.fft.rfft(w)
    f[0] = 0
    f[top + 1:] = 0
    return np.fft.irfft(f, N)[:: N // points]


def main():
    dst = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "fw", "core", "snd", "hyper_waves.h")
    S = shapes()
    L = ["/* SPDX-License-Identifier: GPL-3.0-only",
         " * Copyright (C) 2026 F8 Tracker contributors */",
         "/* HYPERSYN's SHAPEs 1 on, made by fw/tools/gen_hyper.py (do not edit): a cycle each, its first point again at",
         " * the end; three versions, up to harmonic %s, for higher and higher notes. */" % ", ".join(str(t) for _, t in LEVELS),
         "#ifndef F8_HYPER_WAVES_H", "#define F8_HYPER_WAVES_H", "#include <stdint.h>", ""]
    size = 0
    for lv, (points, top) in enumerate(LEVELS):
        L.append("static const int16_t HYPER_W%d[%d][%d] = {" % (lv, len(S), points + 1))
        for name, w in S:
            full = version(w, *LEVELS[0])
            g = min(1 / np.sqrt(3) / np.sqrt(np.mean(full ** 2)), 0.999 / np.max(np.abs(full)))   # (one gain a shape)
            x = np.clip(np.round(version(w, points, top) * g * 32767), -32767, 32767).astype(int)
            x = np.append(x, x[0])
            size += 2 * len(x)
            L.append("    {   /* %s */" % name)
            L += ["        " + ", ".join(str(v) for v in x[i:i + 16]) + "," for i in range(0, len(x), 16)]
            L.append("    },")
        L += ["};", ""]
    L += ["#endif", ""]
    with open(dst, "w") as f:
        f.write("\n".join(L))
    print("gen_hyper: %d B of waves -> %s" % (size, dst))


if __name__ == "__main__":
    main()
