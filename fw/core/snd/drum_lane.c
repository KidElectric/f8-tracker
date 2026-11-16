/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* The bridge between DRUMSYN and Felucca's drum voices (drum_lane.h).
 *
 * One voice, one lane: Felucca's engine is built for a kit of eight lanes struck together, but FM-8's DRUMSYN
 * is one drum to a voice (a note plays its type at its own pitch), so each FM-8 voice carries one lane and
 * renders it. The engine's own block is CTL (32) samples; SND_BLOCK is 64, so a render runs it twice. */

#include <string.h>
#include "drum_lane.h"
#include "voice.h"
#include "tables.h"
#include "../plat.h"
#include "drum_voice.c"

/* the type a MODEL value plays (Felucca's DVT_*, the order of DV_DEF) */
static const uint8_t TYPE_OF[DRUM_TYPE_COUNT] = {
    DVT_PUNCH, DVT_ROUND, DVT_SNARE, DVT_CLAP, DVT_HATC, DVT_HATO,
    DVT_TOM, DVT_CONGA, DVT_RIM, DVT_CLAVE, DVT_BELL, DVT_CYM,
};

typedef struct {
    dv_param_t p;                       /* what the coefficients were set up with */
    dv_coef_t c;
    dv_voice_t v;
    dv_metal_t mb;                      /* the metal source (the hats and the cymbal) */
    uint8_t live, type;
} lane_t;

static lane_t ln[SND_VOICES] PLAT_POOL;
static int32_t lbuf[CTL];               /* one engine block (the runs read a sample before they write it) */

void drum_lane_init(void)
{
    memset(ln, 0, sizeof ln);
}

/* the note's pitch inside the type's range: MIDI 60 is the designed pitch, and the range's own span bounds it */
static int pitch_in_range(uint32_t type, int note)
{
    int p16 = DV_DEF[type].p16 + (note - 60) * 16;
    int lo = DV_DEF[type].lo, hi = DV_DEF[type].hi;
    return p16 < lo ? lo : p16 > hi ? hi : p16;
}

void drum_lane_strike(int v, int type, int note, int vel, int decay, int tone, int extra, int level)
{
    lane_t *L = &ln[v];
    if (type < 0 || type >= DRUM_TYPE_COUNT) type = 0;
    memset(L, 0, sizeof *L);
    L->type = (uint8_t)type;
    uint32_t t = TYPE_OF[type];

    dv_default(&L->p, t);
    /* the knobs: 0..255 from FM-8, 0..127 from Felucca, 128 the designed sound (Felucca's 64) */
    L->p.decay = (uint8_t)(decay >> 1);
    L->p.tone = (uint8_t)(tone >> 1);
    L->p.extra = (uint8_t)(extra >> 1);
    L->p.level = (uint8_t)(level >> 1);
    L->p.accent = (uint8_t)(vel >= 0 ? (vel > 127 ? 127 : vel) : 0);
    L->p.tune = (int16_t)(pitch_in_range(t, note) - DV_DEF[t].p16);
    dv_setup(&L->c, &L->p);
    if (dv_uses_metal(t)) dv_metal_tune(&L->mb, &L->c);
    dv_init(&L->v, (uint32_t)t);
    dv_trigger(&L->v);
    L->live = 1;
}

int drum_lane_done(int v) { return !ln[v].live; }

void drum_lane_render(int v, int16_t *out, int n)
{
    lane_t *L = &ln[v];
    if (!L->live) { for (int i = 0; i < n; i++) out[i] = 0; return; }
    int32_t raw[SND_BLOCK];
    for (int off = 0; off < n; off += CTL) {
        int k = n - off < CTL ? n - off : CTL;
        if (dv_uses_metal(L->c.type)) dv_metal_run(&L->mb, lbuf, (uint32_t)CTL);
        dv_run(&L->c, &L->v, lbuf, lbuf, (uint32_t)CTL);
        for (int i = 0; i < k; i++) raw[off + i] = lbuf[i];
    }
    if (!L->v.live) L->live = 0;
    /* the engine's output is Q15 at the voice's level (already under full scale by its own soft knee); FM-8's
     * engines hand snd_render an int16-scale buffer, so the Q15 is the sample */
    for (int i = 0; i < n; i++) {
        int32_t x = raw[i];
        out[i] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
    }
}
