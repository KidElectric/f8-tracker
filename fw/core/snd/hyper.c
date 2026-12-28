/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* HYPERSYN's oscillators (hyper.h). Integer only, no 64-bit divide: the saws are Braids' (analog_oscillator.cc's
 * RenderSaw: a ramp with a two-sample polynomial step at the wrap), the sub its RenderSquare's two steps. */
#include <string.h>
#include "hyper.h"
#include "macro.h"
#include "voice.h"
#include "hyper_waves.h"

const char *hyper_shape_name(int s)
{
    static const char *N[HYPER_SHAPES] = { "SAW", "SOFT SAW", "DARK SAW", "SQUARE SOFT", "TRIANGLE", "SINE", "SINE 3X",
                                           "SINE FB", "SINE FOLD", "SINE RING", "SINE HALF", "SINE ORGAN" };
    return s >= 0 && s < HYPER_SHAPES ? N[s] : "?";
}
_Static_assert(sizeof HYPER_W0 / sizeof *HYPER_W0 == HYPER_SHAPES - 1, "hyper_waves.h: a wave a SHAPE but SAW");

/* the polynomial band-limited step's two halves (Braids' ThisBlepSample / NextBlepSample), t the step's place
 * between the samples, 0..65535; for a step of the ramp's full 0..32767 */
static inline int32_t blep_this(uint32_t t) { if (t > 65535) t = 65535; return (int32_t)(t * t >> 18); }
static inline int32_t blep_next(uint32_t t)
{
    if (t > 65535) t = 65535;
    t = 65535 - t;
    return -(int32_t)(t * t >> 18);
}

static hyper_t *state(int v, int *fresh) { return (hyper_t *)snd_engine_mem(v, ENG_HYPER, fresh); }

static void hyper_init(hyper_t *h, int v) /* the state, taken from another engine: started over */
{
    memset(h, 0, sizeof *h);
    /* the saws' phases spread (all at 0 the fourteen start in step: a click, then a sweep as they drift apart) */
    uint32_t x = 0x9E3779B9u * (uint32_t)(v + 1);
    for (int k = 0; k < HYPER_TONES; k++)
        for (int j = 0; j < 2; j++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; h->ph[k][j] = x; }
}

void hyper_start(int v)
{
    int fresh;
    hyper_t *h = state(v, &fresh);
    if (fresh) hyper_init(h, v);        /* (else the saws run free from note to note, as an analog's) */
    h->n = 1;
    h->delta[0] = 0;
    h->src_n = 0;
}

void hyper_chord(int v, const int16_t *delta_q8, int n)
{
    int fresh;
    hyper_t *h = state(v, &fresh);
    if (fresh) hyper_init(h, v);
    if (n < 1) n = 1;
    if (n > HYPER_TONES) n = HYPER_TONES;
    h->delta[0] = 0;
    for (int k = 1; k < n; k++) h->delta[k] = delta_q8[k];
    h->n = (uint8_t)n;
}

void hyper_keep(int v, const int8_t *steps, int n, int crd, int t)
{
    int fresh;
    hyper_t *h = state(v, &fresh);
    if (fresh) { hyper_init(h, v); h->n = 1; h->delta[0] = 0; }
    if (n > HYPER_TONES) n = HYPER_TONES;
    for (int k = 0; k < n; k++) h->src[k] = steps[k];
    h->src_n = (uint8_t)(n < 0 ? 0 : n); h->src_crd = (uint8_t)(crd != 0); h->src_t = (uint8_t)t;
}
int hyper_kept(int v, int8_t *steps, int *crd, int *t)
{
    int fresh;
    hyper_t *h = state(v, &fresh);
    if (fresh) return 0;
    for (int k = 0; k < h->src_n; k++) steps[k] = h->src[k];
    *crd = h->src_crd; *t = h->src_t;
    return h->src_n;
}

/* one band-limited saw's next sample (the step, split over this sample and the next) */
static inline int32_t saw_next(uint32_t *ph, int32_t *nx, uint32_t inc, uint32_t d)
{
    int32_t s = *nx, n = 0;
    uint32_t p = *ph + inc;
    if (p < inc) {                      /* it wrapped between the samples */
        uint32_t t = p / d;
        s -= blep_this(t);
        n -= blep_next(t);
    }
    *nx = n + (int32_t)(p >> 17);
    *ph = p;
    return (s - 16384) * 2;             /* -32768 .. 32766 */
}
/* a tone's two saws' block, mono into l at c (Q14) each */
static void pair_mono(uint32_t *ph, int32_t *nx, uint32_t ia, uint32_t ib, int32_t c, int32_t *l)
{
    uint32_t da = ia >> 16, db = ib >> 16;
    if (!da) da = 1;
    if (!db) db = 1;
    for (int i = 0; i < SND_BLOCK; i++)
        l[i] += ((saw_next(&ph[0], &nx[0], ia, da) + saw_next(&ph[1], &nx[1], ib, db)) * c) >> 14;
}

/* one band-limited saw's block into l and r, weighted cl and cr (Q14) */
static void saw_block(uint32_t *php, int32_t *nxp, uint32_t inc, int32_t cl, int32_t cr, int32_t *l, int32_t *r)
{
    uint32_t ph = *php, d = inc >> 16;
    int32_t nx = *nxp;
    if (!d) d = 1;
    for (int i = 0; i < SND_BLOCK; i++) {
        int32_t s = nx;
        nx = 0;
        ph += inc;
        if (ph < inc) {                 /* it wrapped between the samples: the step, split over the two */
            uint32_t t = ph / d;
            s -= blep_this(t);
            nx -= blep_next(t);
        }
        nx += (int32_t)(ph >> 17);
        s = (s - 16384) * 2;            /* -32768 .. 32766 */
        l[i] += (s * cl) >> 14;
        r[i] += (s * cr) >> 14;
    }
    *php = ph; *nxp = nx;
}

/* a tone's two oscillators' block of a SHAPE's wave (a cycle read between its points) into l and r: the first weighted
 * ca to the left and cb to the right, the second the other way round (Q14); r null: l alone, both at ca. One loop for the
 * two, as their sum and their difference: a multiply a channel fewer each and half the mix's reads and writes (HYPER X8
 * with a wave went past the FM-1's half, 2026-12-28). The version with the most harmonics that fit under half the
 * rate, or fold back only just under it, by the higher of the two. The phase is the saw's, and the saw's next sample is
 * kept with it: SHAPE turned on a held note runs on */
static inline __attribute__((always_inline)) void wave_loop(uint32_t *ph, uint32_t ia, uint32_t ib, const int16_t *w, const int bits,
                                                            const int st, int32_t cm, int32_t cd, int32_t *l, int32_t *r)
{                                       /* (bits and st, stereo, known at each call: the shifts constants, no test a
                                         * sample; the FM-1's registers run out otherwise) */
    uint32_t pa = ph[0], pb = ph[1];
    const int si = 32 - bits, sf = si - 15;
    const int32_t *end = l + SND_BLOCK;
    while (l != end) {
        const int16_t *q;
        pa += ia;
        q = w + (pa >> si);
        int32_t x = q[0] + (((q[1] - q[0]) * (int32_t)((pa >> sf) & 0x7FFF)) >> 15);
        pb += ib;
        q = w + (pb >> si);
        int32_t y = q[0] + (((q[1] - q[0]) * (int32_t)((pb >> sf) & 0x7FFF)) >> 15);
        int32_t m = (x + y) * cm;
        if (st) {
            int32_t d = (x - y) * cd;
            *l++ += (m + d) >> 14;
            *r++ += (m - d) >> 14;
        } else
            *l++ += m >> 14;
    }
    ph[0] = pa; ph[1] = pb;
}
static void wave_pair(uint32_t *ph, int32_t *nx, uint32_t ia, uint32_t ib, int shape, int32_t ca, int32_t cb, int32_t *l, int32_t *r)
{
    const uint32_t top = 0x80000000u / 4 * 5;           /* (half the rate, and a quarter over) */
    const uint32_t hi = ia > ib ? ia : ib;
    const int32_t cm = r ? (ca + cb) / 2 : ca, cd = (ca - cb) / 2;
    if (hi < top / 32) {
        if (r) wave_loop(ph, ia, ib, HYPER_W0[shape - 1], 9, 1, cm, cd, l, r);
        else wave_loop(ph, ia, ib, HYPER_W0[shape - 1], 9, 0, cm, 0, l, 0);
    } else {
        const int16_t *w = hi < top / 10 ? HYPER_W1[shape - 1] : HYPER_W2[shape - 1];
        if (r) wave_loop(ph, ia, ib, w, 8, 1, cm, cd, l, r);
        else wave_loop(ph, ia, ib, w, 8, 0, cm, 0, l, 0);
    }
    nx[0] = (int32_t)(ph[0] >> 17); nx[1] = (int32_t)(ph[1] >> 17);
}

void hyper_render(int v, int32_t pq, int shape, int shift, int swarm, int width, int sub, int32_t *l, int32_t *r)
{
    int fresh;
    hyper_t *h = state(v, &fresh);
    if (fresh) { hyper_init(h, v); h->n = 1; h->delta[0] = 0; }
    if (shape < 0 || shape >= HYPER_SHAPES) shape = 0;
    int n = h->n < 1 ? 1 : h->n > HYPER_TONES ? HYPER_TONES : h->n;
    const int16_t *delta_q8 = h->delta;
    memset(l, 0, SND_BLOCK * sizeof *l);
    if (r) memset(r, 0, SND_BLOCK * sizeof *r);
    /* a tone's level, Q14: the chord's sum kept near full scale (the pairs' phases apart, they rarely peak
     * together; the voice's AMP takes it further) */
    const int32_t base = 16384 * 2 / (n + 1);
    for (int k = 0; k < n; k++) {
        /* SHIFT: offsets 1-3 at 255 - SHIFT, 4-6 at SHIFT; the root at full */
        int32_t g = k == 0 ? base : k <= 3 ? base * (255 - shift) / 255 : base * shift / 255;
        /* WIDTH: the pair's first saw to the left, the second to the right, by width/255 of the way */
        int32_t ca = g * (255 + width) / 510, cb = g * (255 - width) / 510;
        int32_t p = pq + delta_q8[k];
        uint32_t inc = snd_note_inc(p);
        /* SWARM: the two a little apart, about +-27 cents at FF, each tone's spread a little wider than the one
         * before (so the pairs do not beat together) */
        int32_t dq = swarm * 4 * (8 + k) / 8;
        uint32_t det = ((inc >> 12) * (uint32_t)dq) >> 4;
        if (shape) {
            /* SWARM 00: the second drawn into step with the first, a quarter of the way a block (two sines at one
             * pitch, their phases wherever they started, could cancel for good; a jump would click where a
             * modulation takes SWARM to 0 on a held note) */
            int32_t pull = det ? 0 : (int32_t)(h->ph[k][1] - h->ph[k][0]) / (4 * SND_BLOCK);
            wave_pair(h->ph[k], h->nx[k], inc - det, inc + det - (uint32_t)pull, shape, r ? ca : g / 2, cb, l, r);
        } else if (r) {
            saw_block(&h->ph[k][0], &h->nx[k][0], inc - det, ca, cb, l, r);
            saw_block(&h->ph[k][1], &h->nx[k][1], inc + det, cb, ca, l, r);
        } else {                        /* (WIDTH 00: both saws at g/2 on the one channel) */
            pair_mono(h->ph[k], h->nx[k], inc - det, inc + det, g / 2, l);
        }
    }
    /* the sub: a square an octave (SUBOSC 80 and up) or two (under 80) under the root, its level the value's
     * distance into its half (00 and 80 silent; provisional until checked against the M8) */
    {
        uint32_t inc = snd_note_inc(pq) >> (sub >= 0x80 ? 1 : 2), d = inc >> 16;
        int32_t g = base * ((sub & 0x7F) * 2) / 254;
        uint32_t ph = h->sph;
        int32_t nx = h->snx;
        int hi = h->shi;
        if (!d) d = 1;
        for (int i = 0; i < SND_BLOCK; i++) {
            int32_t s = nx;
            nx = 0;
            ph += inc;
            if (!hi && ph >= 0x80000000u) {        /* up, halfway through the cycle */
                uint32_t t = (ph - 0x80000000u) / d;
                s += blep_this(t);
                nx += blep_next(t);
                hi = 1;
            }
            if (ph < inc) {                        /* down, at the wrap */
                uint32_t t = ph / d;
                s -= blep_this(t);
                nx -= blep_next(t);
                hi = 0;
            }
            nx += hi ? 32767 : 0;
            s = (s - 16384) * 2;
            int32_t x = (s * g) >> 14;
            l[i] += x;
            if (r) r[i] += x;
        }
        h->sph = ph; h->snx = nx; h->shi = (uint8_t)hi;
    }
    for (int i = 0; i < SND_BLOCK; i++) l[i] = l[i] > 32767 ? 32767 : l[i] < -32768 ? -32768 : l[i];
    if (r)
        for (int i = 0; i < SND_BLOCK; i++) r[i] = r[i] > 32767 ? 32767 : r[i] < -32768 ? -32768 : r[i];
}
