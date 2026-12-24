# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 F8 Tracker contributors
"""fw/core/snd/samples.h: SAMPLER's built-in samples (kept in the tree, as tables.h), synthesized here so they are
F8 Tracker's own: a drum kit. And one loop that is not: AMEN, the three bars of Dmitriy "Cyberworm" Vasilyev's
cw_amen_classic (fw/samples/, offered royalty free: its .txt). 8-bit mu-law, read in place from the flash.

    python3 -I fw/tools/gen_samples.py [OUT]      (from fm-8/; OUT defaults to fw/core/snd/samples.h)

The hits lie one after another in one run of bytes; each hit is a sample of its own and KIT is the whole run, a
slice a hit. AMEN is a slice a drum hit, each at full level by its own peak. The same script gives the same bytes (a fixed seed).
"""
import math
import os
import re
import sys
import wave

import numpy as np

KIT_RATE = 24000
AMEN_RATE, AMEN_BPM = 22050, 160
# the 16ths of each bar where the break has a hit: its cuts. (A cut on every 16th chopped the kicks and snares in half
# and brought what was left of their ring up to full level as slices of its own)
AMEN_HITS = ((0, 1, 2, 4, 6, 7, 8, 9, 10, 11, 12, 14, 15),
             (0, 1, 2, 4, 6, 7, 8, 9, 10, 11, 12, 14),
             (0, 1, 2, 3, 4, 6, 7, 8, 9, 10, 14))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def t_axis(sec, rate):
    return np.arange(int(sec * rate)) / rate


def env(t, decay):
    return np.exp(-t / decay)


def sweep(t, f0, f1, k):
    """a sine whose frequency falls from f0 to f1, exp with time constant k"""
    f = f1 + (f0 - f1) * np.exp(-t / k)
    return np.sin(2 * np.pi * np.cumsum(f) / RATE[0])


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


def bp(x, f, q, rate):
    """an RBJ band-pass"""
    w = 2 * math.pi * f / rate
    al = math.sin(w) / (2 * q)
    b0, b2, a0, a1, a2 = al, -al, 1 + al, -2 * math.cos(w), 1 - al
    y = np.zeros_like(x)
    x1 = x2 = y1 = y2 = 0.0
    for i, v in enumerate(x):
        o = (b0 * v + b2 * x2 - a1 * y1 - a2 * y2) / a0
        x2, x1, y2, y1 = x1, v, y1, o
        y[i] = o
    return y


def square(t, f):
    return np.sign(np.sin(2 * np.pi * f * t))


RATE = [KIT_RATE]
METAL = (205.3, 304.4, 369.6, 522.7, 540.0, 800.0)   # the 808's six oscillators


def metal(t, mul, rate):
    x = sum(square(t, f * mul) for f in METAL)
    return hp(bp(x, 7500 if rate > 20000 else 6000, 0.9, rate), 4000, rate)


def hits(rate, rng):
    RATE[0] = rate
    noise = lambda n: rng.uniform(-1, 1, n)
    out = []

    t = t_axis(0.45, rate)
    k = sweep(t, 160, 48, 0.03) * env(t, 0.16)
    k[:int(0.003 * rate)] += noise(int(0.003 * rate)) * 0.5
    out.append(("KICK", np.tanh(k * 1.8)))

    t = t_axis(0.7, rate)
    out.append(("KICK 808", np.tanh(sweep(t, 90, 47, 0.05) * env(t, 0.3) * 1.3)))

    t = t_axis(0.28, rate)
    body = (np.sin(2 * np.pi * 185 * t) + 0.6 * np.sin(2 * np.pi * 330 * t)) * env(t, 0.05)
    sn = hp(noise(len(t)), 1500, rate) * env(t, 0.08)
    out.append(("SNARE", body * 0.7 + sn))

    t = t_axis(0.32, rate)
    e = np.zeros(len(t))
    for d in (0.0, 0.011, 0.022):
        i = int(d * rate)
        e[i:] += env(t[:len(t) - i], 0.007)
    e[int(0.033 * rate):] += env(t[:len(t) - int(0.033 * rate)], 0.09)
    out.append(("CLAP", bp(noise(len(t)), 1200, 1.2, rate) * e))

    t = t_axis(0.07, rate)
    out.append(("RIM", (np.sin(2 * np.pi * 1700 * t) + 0.7 * np.sin(2 * np.pi * 460 * t)) * env(t, 0.012)))

    t = t_axis(0.08, rate)
    out.append(("CL HAT", (metal(t, 1.0, rate) + 0.3 * hp(noise(len(t)), 6000, rate)) * env(t, 0.018)))

    t = t_axis(0.38, rate)
    out.append(("OP HAT", (metal(t, 1.0, rate) + 0.3 * hp(noise(len(t)), 6000, rate)) * env(t, 0.12)))

    t = t_axis(0.4, rate)
    out.append(("TOM LO", np.tanh(sweep(t, 125, 85, 0.06) * env(t, 0.13) * 1.4)))

    t = t_axis(0.3, rate)
    out.append(("TOM HI", np.tanh(sweep(t, 200, 145, 0.05) * env(t, 0.1) * 1.4)))

    t = t_axis(0.7, rate)
    out.append(("CRASH", (metal(t, 1.37, rate) * 0.7 + hp(noise(len(t)), 3000, rate)) * env(t, 0.25)))

    t = t_axis(0.22, rate)
    cb = bp(square(t, 540) + square(t, 800), 900, 2.5, rate)
    out.append(("COWBELL", cb * (0.3 * env(t, 0.008) + env(t, 0.07))))

    t = t_axis(0.12, rate)
    out.append(("SHAKER", hp(noise(len(t)), 5000, rate) * (1 - env(t, 0.012)) * env(t, 0.03)))

    t = t_axis(0.05, rate)
    out.append(("CLAVE", np.sin(2 * np.pi * 2500 * t) * env(t, 0.012)))

    res = []
    for name, x in out:
        fade = int(0.004 * rate)                            # every hit ends at 0
        x[-fade:] *= np.linspace(1, 0, fade)
        res.append((name, x / np.max(np.abs(x)) * 0.97))
    return res


def amen():
    """AMEN: the loop's three bars at half its rate, mono, and its slices: one a hit (AMEN_HITS), from the hit's first
    sound to the next one's, so each keeps its ring; each at full level (at most 24 dB up), its last 3 ms leading into
    the next one's level: as the SAMPLES page's PER CUT (fw/web/bank.js levelCuts)"""
    w = wave.open(os.path.join(ROOT, "fw", "samples", "cw_amen_classic.wav"))
    assert (w.getframerate(), w.getnchannels(), w.getsampwidth()) == (2 * AMEN_RATE, 1, 2)
    x = np.frombuffer(w.readframes(w.getnframes()), "<i2") / 32768.0
    k = np.arange(-31, 32)                                  # (a half-band low-pass, then every other frame)
    h = np.sinc(k * 0.46) * np.hamming(63)
    x = np.convolve(x, h / h.sum(), "same")[::2]
    step = AMEN_RATE * 60 / AMEN_BPM / 4
    n = int(round(step * 16 * len(AMEN_HITS)))
    x = x[:n]
    win = int(0.003 * AMEN_RATE)
    c = np.concatenate([[0.0], np.cumsum(x * x)])
    lev = lambda a, b: math.sqrt(max(c[min(b, n)] - c[max(a, 0)], 0) / (b - a))
    marks = []
    for s in (16 * b + s for b, bar in enumerate(AMEN_HITS) for s in bar):
        if not s:
            marks.append(0)
            continue
        g = int(round(s * step))                            # the hit: the sharpest and loudest rise by its 16th (the
        rise = lambda i: lev(i, i + 110) / (lev(i - 220, i) + 0.006) * math.sqrt(lev(i, i + 440))   # loop lags it)
        i = at = max(range(g - 350, g + 700, 4), key=rise)
        quiet = lev(at - 600, at - 300)                     # and back over its pick-up, to the level before it
        while i > at - 280 and lev(i - 33, i) > 1.8 * quiet + 0.004:
            i -= 4
        marks.append(i - 8)
    ends = marks[1:] + [n]
    top = np.max(np.abs(x))
    g = [min(0.97 / max(np.max(np.abs(x[a:b])), 1e-9), 16 * 0.97 / top) for a, b in zip(marks, ends)]
    y = np.empty(n)
    for i, (a, b) in enumerate(zip(marks, ends)):
        ramp = np.zeros(b - a)
        ramp[-win:] = np.arange(1, win + 1) / (win + 1)
        y[a:b] = x[a:b] * (g[i] + (g[(i + 1) % len(g)] - g[i]) * ramp)
    y[-win:] *= np.linspace(1, 0, win)
    return np.clip(y, -0.97, 0.97), marks


def ulaw(x):
    y = np.sign(x) * np.log1p(255 * np.abs(x)) / math.log(256)
    return (np.round(y * 127).astype(int) & 0xFF).tolist()


def ulaw_table():
    out = []
    for b in range(256):
        q = max(b - 256 if b >= 128 else b, -127)        # (-128 is never written: as -127)
        m = (256 ** (abs(q) / 127) - 1) / 255
        out.append(int(round(math.copysign(m, q) * 32767)) if q else 0)
    return out


def root_inc():
    """NOTE_INC[SMP_ROOT] (C-4, 48) from tables.h and PLAT_RATE from plat.h: the playback steps' constants are
    made from them, so the sound's code multiplies where it would divide 64-bit numbers"""
    t = open(os.path.join(ROOT, "fw", "core", "snd", "tables.h")).read()
    inc = [int(v) for v in re.search(r"NOTE_INC\[128\] = \{(.*?)\};", t, re.S).group(1).replace("\n", " ").split(",")
           if v.strip()]
    rate = int(re.search(r"#define PLAT_RATE\s+(\d+)", open(os.path.join(ROOT, "fw", "core", "plat.h")).read()).group(1))
    return inc[48], rate


def main():
    dst = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "fw", "core", "snd", "samples.h")
    c4, out_rate = root_inc()
    rng = np.random.default_rng(0x808)
    kit = hits(KIT_RATE, rng)
    data, samples, slices = [], [], []
    kit_off, kit_slices = 0, []
    for name, x in kit:
        b = ulaw(x)
        kit_slices.append(len(data))
        samples.append((name, len(data), len(b), KIT_RATE, 0, 0))
        data += b
    kit_len = len(data)
    slices += kit_slices
    samples.append(("KIT", kit_off, kit_len, KIT_RATE, 0, len(kit_slices)))
    bar, marks = amen()
    b = ulaw(bar)
    samples.append(("AMEN", len(data), len(b), AMEN_RATE, len(slices), len(marks)))
    slices += marks
    data += b
    for name, *_ in samples:
        assert len(name) <= 9, name
    # a frame's step in the sample, Q16, is (note_inc * kstep) >> 32: rate / PLAT_RATE at C-4, the note's ratio to it
    kstep = {rate: (rate << 48) // (c4 * out_rate) for rate in {s[3] for s in samples}}
    assert all(0 < k < 1 << 32 for k in kstep.values())

    L = ["/* SPDX-License-Identifier: GPL-3.0-only",
         " * Copyright (C) 2026 F8 Tracker contributors */",
         "/* SAMPLER's built-in samples, made by fw/tools/gen_samples.py (do not edit): 8-bit mu-law (SMP_ULAW decodes),",
         " * read in place. A sample: its name, its first byte in SMP_DATA, its length, its rate (Hz at C-4), its slices'",
         " * first marker in SMP_SLICES and their number (markers: offsets into the sample). %d B of audio. */" % len(data),
         "#ifndef F8_SAMPLES_H", "#define F8_SAMPLES_H", "#include <stdint.h>", "",
         "typedef struct { char name[10]; uint32_t off, len; uint16_t rate; uint8_t slice0, nslices; uint32_t kstep; }",
         "    smp_info_t;                       /* kstep: a frame's step (Q16) is (note_inc * kstep) >> 32 */",
         "#define SMP_ROOT_RECIP %du          /* 2^48 / NOTE_INC[C-4]: a note's ratio to C-4, Q16, is "
         "(note_inc * this) >> 32 */" % ((1 << 48) // c4),
         "#define SMP_COUNT %d" % len(samples),
         "static const smp_info_t SMP_INFO[SMP_COUNT] = {"]
    for name, off, n, rate, s0, ns in samples:
        L.append('    { "%s", %d, %d, %d, %d, %d, %du },' % (name, off, n, rate, s0, ns, kstep[rate]))
    L += ["};", "static const uint32_t SMP_SLICES[%d] = {" % len(slices)]
    for i in range(0, len(slices), 12):
        L.append("    " + ", ".join(str(v) for v in slices[i:i + 12]) + ",")
    L += ["};", "static const int16_t SMP_ULAW[256] = {"]
    tab = ulaw_table()
    for i in range(0, 256, 12):
        L.append("    " + ", ".join(str(v) for v in tab[i:i + 12]) + ",")
    L += ["};", "static const uint8_t SMP_DATA[%d] = {" % len(data)]
    for i in range(0, len(data), 32):
        L.append(",".join(str(v) for v in data[i:i + 32]) + ",")
    L += ["};", "", "#endif", ""]
    with open(dst, "w") as f:
        f.write("\n".join(L))
    print("gen_samples: %d samples, %d B of audio -> %s" % (len(samples), len(data), dst))


if __name__ == "__main__":
    main()
