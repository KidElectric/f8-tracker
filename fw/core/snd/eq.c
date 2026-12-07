/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The main mix's 3-band EQ (eq.h). All integer: the device has no FPU and links no float library, and the build
 * refuses a 64-bit divide in the sound's code, so the settings' math is fixed point too -- Q30 in an int64
 * (1.0 = 2^30), multiplies and shifts, a 32-bit divide where one is needed and Newton's for 1 / a0. */
#include <string.h>
#include <stdint.h>
#include "../seq/model.h"
#include "../plat.h"
#include "eq.h"

/* ---- Q30 ---- */
#define ONE ((int64_t)1 << 30)
#define PI_Q61 7244019458077122842LL       /* pi 2^61 */
#define PI_2 1686629713LL                  /* pi / 2 */
#define LN2 744261118LL                    /* ln 2 */
#define LOG2_10_4000 913124642LL           /* log2(10) / 4000, Q40: centi-dB / 40 -> a power of 2 */
#define LOG2_1000 10700679395LL            /* log2(1000): the curve's 20 hz .. 20 khz */
#define LOG2_1000_Q16 653118               /* the same, Q16 */
#define HALF_W ((PI_Q61 / PLAT_RATE) >> 15)   /* pi / rate, Q46: hertz to half the angle (folded by the compiler) */

/* a x b, Q30, for |a|, |b| < 2^38 (256.0): a split in two so neither partial product passes 2^62 */
static int64_t mul(int64_t a, int64_t b)
{
    return (((a >> 15) * b) >> 15) + (((a & 0x7FFF) * b) >> 30);
}

/* sin x, x in 0..pi/2: Horner's on the Taylor series to x^13 (the next term is under 1e-9) */
static int64_t sin_q(int64_t x)
{
    static const int32_t INV[6] = {         /* 1 / (2k (2k + 1)), k = 6 .. 1 */
        (int32_t)((ONE + 78) / 156), (int32_t)((ONE + 55) / 110), (int32_t)((ONE + 36) / 72),
        (int32_t)((ONE + 21) / 42), (int32_t)((ONE + 10) / 20), (int32_t)((ONE + 3) / 6) };
    const int64_t x2 = mul(x, x);
    int64_t t = ONE;
    for (int i = 0; i < 6; i++) t = ONE - mul(mul(x2, INV[i]), t);
    return mul(x, t);
}

/* 2^e, e Q30 in -30..30: its integer part a shift, its fraction e^(f ln 2) by Horner's to the 12th power */
static int64_t exp2_q(int64_t e)
{
    static const int32_t INV[12] = {
        (int32_t)(ONE / 12), (int32_t)(ONE / 11), (int32_t)(ONE / 10), (int32_t)(ONE / 9), (int32_t)(ONE / 8),
        (int32_t)(ONE / 7), (int32_t)(ONE / 6), (int32_t)(ONE / 5), (int32_t)(ONE / 4), (int32_t)(ONE / 3),
        (int32_t)(ONE / 2), (int32_t)ONE };
    const int n = (int)(e >> 30);                       /* (floor) */
    const int64_t y = mul(e - (int64_t)n * ONE, LN2);   /* 0 .. ln 2 */
    int64_t t = ONE;
    for (int i = 0; i < 12; i++) t = ONE + mul(mul(y, INV[i]), t);
    return n >= 0 ? t << n : t >> -n;
}

/* log2 x, x Q30 > 0, as Q16: the top bit's place, then 16 bits of the rest by squaring */
static int32_t log2_q16(int64_t x)
{
    if (x <= 0) return -64 * 65536;
    int p = 0;
    while ((x >> p) > 1) p++;                           /* x in [2^p, 2^(p+1)) */
    int64_t m = p >= 30 ? x >> (p - 30) : x << (30 - p);   /* 1.0 .. 2.0 */
    int32_t r = (p - 30) * 65536;
    for (int bit = 15; bit >= 0; bit--) {
        m = (m * m) >> 30;                              /* (m < 2^31: the square fits) */
        if (m >= 2 * ONE) { m >>= 1; r += 1 << bit; }
    }
    return r;
}

/* 1 / a, a Q30 >= 0.5, as r and k: 1 / a = r 2^-k (r in 1..2). a's top bits in [0.5, 1), Newton's from
 * 48/17 - 32/17 a: four steps, from a 1/17 error to well under Q30's. */
static int64_t recip(int64_t a, int *k)
{
    if (a < ONE / 2) a = ONE / 2;
    int s = 0;
    while ((a >> s) >= ONE) s++;
    const int64_t x = a >> s;                           /* [0.5, 1) */
    int64_t r = 3031741621LL - mul(2021161080LL, x);
    for (int i = 0; i < 4; i++) r = mul(r, 2 * ONE - mul(x, r));
    *k = s;
    return r;
}

/* ---- a band's coefficients ----
 * The RBJ cookbook's seven shapes, Q30, then over a0 into Q23 (b0, b1, b2, a1, a2). A = 10^(dB/40) (the bell's
 * and the shelves' own convention); K = A^2 = 10^(dB/20), the true amplitude the cuts, the bandpass and the
 * allpass are scaled by. The angle as half of itself, h = pi f / rate (so 0..pi/2): s = sin w = 2 sin h cos h,
 * and 1 - cos w = 2 sin^2 h, exact at a low corner where cos w is within 1e-5 of 1. */
static void coeffs(int b, int32_t k[5])
{
    uint32_t f = prj.eq_freq[b];
    if (f < 20) f = 20;
    if (f > PLAT_RATE / 2 - 1) f = PLAT_RATE / 2 - 1;
    const int64_t h = ((int64_t)f * HALF_W) >> 16;
    const int64_t sh = sin_q(h), ch = sin_q(PI_2 - h);
    const int64_t s = 2 * mul(sh, ch), omc = 2 * mul(sh, sh), c = ONE - omc, opc = 2 * ONE - omc;
    /* alpha = s / 2Q, Q = q / 32: 16 s / q, in 32 bits (s < 2^31), its remainder kept */
    const uint32_t q = prj.eq_q[b] ? prj.eq_q[b] : 1, s32 = (uint32_t)s;
    const int64_t al = (int64_t)(s32 / q) * 16 + ((s32 % q) * 16) / q;
    /* the gains, from centi-dB */
    const int64_t e = ((int64_t)prj.eq_gain[b] * LOG2_10_4000) >> 10;   /* log2 A */
    const int64_t A = exp2_q(e), sA = exp2_q(e >> 1), iA = exp2_q(-e), K = exp2_q(2 * e);
    int64_t b0, b1, b2, a0, a1, a2;

    switch (prj.eq_type[b]) {
    case EQT_LOWSHELF: {                                /* K below the corner, 1 above */
        const int64_t p = A + ONE, m = A - ONE, sa = 2 * mul(sA, al);
        b0 = mul(A, p - mul(m, c) + sa); b1 = 2 * mul(A, m - mul(p, c)); b2 = mul(A, p - mul(m, c) - sa);
        a0 = p + mul(m, c) + sa; a1 = -2 * (m + mul(p, c)); a2 = p + mul(m, c) - sa;
    } break;
    case EQT_HISHELF: {                                 /* 1 below the corner, K above */
        const int64_t p = A + ONE, m = A - ONE, sa = 2 * mul(sA, al);
        b0 = mul(A, p + mul(m, c) + sa); b1 = -2 * mul(A, m + mul(p, c)); b2 = mul(A, p + mul(m, c) - sa);
        a0 = p - mul(m, c) + sa; a1 = 2 * (m - mul(p, c)); a2 = p - mul(m, c) - sa;
    } break;
    case EQT_BELL:                                      /* K at the centre, 1 away from it */
        b0 = ONE + mul(al, A); b1 = -2 * c; b2 = ONE - mul(al, A);
        a0 = ONE + mul(al, iA); a1 = -2 * c; a2 = ONE - mul(al, iA);
        break;
    case EQT_LOWCUT:                                    /* a high-pass, its passband K */
        b0 = mul(K, opc) >> 1; b1 = -mul(K, opc); b2 = b0;
        a0 = ONE + al; a1 = -2 * c; a2 = ONE - al;
        break;
    case EQT_HICUT:                                     /* a low-pass, its passband K */
        b0 = mul(K, omc) >> 1; b1 = mul(K, omc); b2 = b0;
        a0 = ONE + al; a1 = -2 * c; a2 = ONE - al;
        break;
    case EQT_BANDPASS:                                  /* K at the centre (the cookbook's 0-dB peak form) */
        b0 = mul(K, al); b1 = 0; b2 = -b0;
        a0 = ONE + al; a1 = -2 * c; a2 = ONE - al;
        break;
    default:                                            /* ALLPASS: K everywhere, the phase turned at the corner */
        b0 = mul(K, ONE - al); b1 = mul(K, -2 * c); b2 = mul(K, ONE + al);
        a0 = ONE + al; a1 = -2 * c; a2 = ONE - al;
        break;
    }
    int sh_k;
    const int64_t r = recip(a0, &sh_k);
    const int n = sh_k + 7;                             /* Q30 b r 2^-k -> Q23, rounded */
    const int64_t half = (int64_t)1 << (n - 1);
    k[0] = (int32_t)((mul(b0, r) + half) >> n);
    k[1] = (int32_t)((mul(b1, r) + half) >> n);
    k[2] = (int32_t)((mul(b2, r) + half) >> n);
    k[3] = (int32_t)((mul(a1, r) + half) >> n);
    k[4] = (int32_t)((mul(a2, r) + half) >> n);
    /* stable: |a2| < 1 and |a1| < 1 + a2. The cookbook's poles are inside the circle; Q23's rounding could only
     * push one out at a corner and a Q no setting reaches, but if it ever did, the poles are pulled in */
    for (int i = 0; i < 8 && !(k[4] < 8388608 && k[4] > -8388608 && (k[3] < 0 ? -k[3] : k[3]) < 8388608 + k[4]); i++) {
        k[3] = k[3] / 64 * 63;
        k[4] = k[4] / 64 * 63;
    }
}

/* ---- the filter ---- */
/* A band's biquad, coefficients in Q23 (a0 = 1, implicit in the >> 23 below): b0, b1, b2, a1, a2.
 * The state per band and channel: x[n-1], x[n-2], y[n-1], y[n-2]. The channels are the mode's: STEREO,
 * LEFT and RIGHT the pair's own; MID and SIDE its mid and side. */
static int32_t cb[EQ_BANDS][5];
static int32_t st[EQ_BANDS][2][4];
static int16_t s_gain[EQ_BANDS];
static uint16_t s_freq[EQ_BANDS];
static uint8_t s_q[EQ_BANDS], s_type[EQ_BANDS], s_mode[EQ_BANDS];
static uint8_t built, flat[EQ_BANDS];   /* flat: the band passes its input exactly (b0 1, b1 a1, b2 a2: a 0-dB bell
                                         * or shelf), so the audio interrupt skips its five multiplies a channel */

static void rebuild(void)
{
    for (int b = 0; b < EQ_BANDS; b++) {
        if (!built || prj.eq_gain[b] != s_gain[b] || prj.eq_freq[b] != s_freq[b] || prj.eq_q[b] != s_q[b] ||
            prj.eq_type[b] != s_type[b] || prj.eq_mode[b] != s_mode[b]) {
            coeffs(b, cb[b]);
            memset(st[b], 0, sizeof st[b]);
            flat[b] = cb[b][0] == 8388608 && cb[b][1] == cb[b][3] && cb[b][2] == cb[b][4];
        }
        s_gain[b] = prj.eq_gain[b]; s_freq[b] = prj.eq_freq[b];
        s_q[b] = prj.eq_q[b]; s_type[b] = prj.eq_type[b]; s_mode[b] = prj.eq_mode[b];
    }
    built = 1;
}

/* Direct form I with the outputs' state kept to 8 fractional bits: a low corner's feedback has a DC gain of
 * 1 / (1 + a1 + a2) -- ~5000 at 100 hz -- and an output rounded to the sample before it is fed back makes
 * that much of its rounding error, a dB of wrong gain at the bottom of a low shelf. x[] are samples, y[] Q8.
 * The state is cut toward zero, not rounded: rounding to the nearest feeds a resonant band's silence back into
 * itself, a limit cycle that hums forever (+-38 at 50 hz, Q 2.5). */
#define EQ_YB 8
#define EQ_YMAX (262136 << EQ_YB)
static int32_t fil(int b, int ch, int32_t x)
{
    int32_t *k = &cb[b][0], *y = st[b][ch];
    int64_t o = ((int64_t)k[0] * x + (int64_t)k[1] * y[0] + (int64_t)k[2] * y[1]) * (1 << EQ_YB)
              - (int64_t)k[3] * y[2] - (int64_t)k[4] * y[3];
    o = o < 0 ? -((-o) >> 23) : o >> 23;                /* Q8 */
    if (o > EQ_YMAX) o = EQ_YMAX;
    if (o < -EQ_YMAX) o = -EQ_YMAX;
    y[1] = y[0]; y[0] = x; y[3] = y[2]; y[2] = (int32_t)o;
    return (int32_t)((o + (1 << (EQ_YB - 1))) >> EQ_YB);
}

void eq_mix(int32_t *lr, int frames)
{
    rebuild();
    for (int f = 0; f < frames; f++) {
        int32_t l = lr[2 * f], r = lr[2 * f + 1];
        for (int b = 0; b < EQ_BANDS; b++) {
            if (flat[b]) continue;
            switch (prj.eq_mode[b]) {
            case EQM_MID: {
                int32_t m = (l + r) >> 1, sd = (l - r) >> 1;
                int32_t m2 = fil(b, 0, m);
                l = m2 + sd; r = m2 - sd;
                break;
            }
            case EQM_SIDE: {
                int32_t m = (l + r) >> 1, sd = (l - r) >> 1;
                int32_t s2 = fil(b, 0, sd);
                l = m + s2; r = m - s2;
                break;
            }
            case EQM_LEFT: l = fil(b, 0, l); break;
            case EQM_RIGHT: r = fil(b, 1, r); break;
            default: l = fil(b, 0, l); r = fil(b, 1, r);
            }
        }
        lr[2 * f] = l; lr[2 * f + 1] = r;
    }
}

/* ---- the curve (the editor's page) ---- */
/* A band's gain at hertz, centi-dB, from its Q23 coefficients: |B(e^jw)|^2 / |A(e^jw)|^2 through log2.
 * The angles from h = w / 2 as above: cos w = 1 - 2 sin^2 h, sin w = 2 sin h cos h, and w's double the same way. */
static int band_cdb(const int32_t k[5], int64_t c1, int64_t s1, int64_t c2, int64_t s2)
{
    const int64_t b0 = (int64_t)k[0] * 128, b1 = (int64_t)k[1] * 128, b2 = (int64_t)k[2] * 128;
    const int64_t a1 = (int64_t)k[3] * 128, a2 = (int64_t)k[4] * 128;
    const int64_t nr = b0 + mul(b1, c1) + mul(b2, c2), ni = mul(b1, s1) + mul(b2, s2);
    const int64_t dr = ONE + mul(a1, c1) + mul(a2, c2), di = mul(a1, s1) + mul(a2, s2);
    const int32_t d = log2_q16(mul(nr, nr) + mul(ni, ni)) - log2_q16(mul(dr, dr) + mul(di, di));
    return (int)(((int64_t)d * 77064) >> 24);          /* 1000 log10(2) a power of 2, Q16 -> centi-dB */
}

static int combined_cdb(const int32_t k[EQ_BANDS][5], int hz)
{
    if (hz < 20) hz = 20;
    if (hz > PLAT_RATE / 2 - 1) hz = PLAT_RATE / 2 - 1;
    const int64_t h = ((int64_t)hz * HALF_W) >> 16;
    const int64_t sh = sin_q(h), ch = sin_q(PI_2 - h);
    const int64_t c1 = ONE - 2 * mul(sh, sh), s1 = 2 * mul(sh, ch);
    const int64_t c2 = ONE - 2 * mul(s1, s1), s2 = 2 * mul(s1, c1);
    int cdb = 0;
    for (int b = 0; b < EQ_BANDS; b++) cdb += band_cdb(k[b], c1, s1, c2, s2);
    return cdb;
}

int eq_cdb(int hz)
{
    int32_t k[EQ_BANDS][5];
    for (int b = 0; b < EQ_BANDS; b++) coeffs(b, k[b]);
    return combined_cdb(k, hz);
}

int eq_curve_hz(int i, int n)
{
    if (n < 2) return 20;
    const int32_t t = (int32_t)((i << 16) / (n - 1));  /* 0 .. 1, Q16 (32 bits: n is a screen's width) */
    return (int)((20 * exp2_q((LOG2_1000 * t) >> 16) + ONE / 2) >> 30);
}

int eq_curve_x(int hz, int n)
{
    if (hz < 20) hz = 20;
    const int32_t l = log2_q16((int64_t)hz * ONE) - log2_q16(20 * ONE);   /* log2(hz / 20), Q16 */
    const int x = (int)((l * (n - 1) + LOG2_1000_Q16 / 2) / LOG2_1000_Q16);   /* (32 bits: l < 2^20, n < 2^10) */
    return x < 0 ? 0 : x > n - 1 ? n - 1 : x;
}

void eq_curve(int16_t *cdb, int n)
{
    int32_t k[EQ_BANDS][5];
    for (int b = 0; b < EQ_BANDS; b++) coeffs(b, k[b]);
    for (int i = 0; i < n; i++) cdb[i] = (int16_t)combined_cdb(k, eq_curve_hz(i, n));
}
