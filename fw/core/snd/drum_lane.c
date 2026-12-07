/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The bridge between DRUMSYN and Felucca's drum voices (drum_lane.h).
 *
 * One voice, one lane: Felucca's engine is built for a kit of eight lanes struck together, but F8 Tracker's DRUMSYN
 * is one drum to a voice (a note plays its type at its own pitch), so each F8 Tracker voice carries one lane and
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
    uint8_t note;                       /* the struck note: drum_lane_mod's pitch is from it */
} lane_t;

static lane_t ln[SND_VOICES] PLAT_POOL;

void drum_lane_init(void)
{
    memset(ln, 0, sizeof ln);
}

/* the note's pitch inside the type's range: MIDI 60 is the designed pitch, and the range's own span bounds it.
 * q8: the note and its modulation, 1/256 semitone (a note is 256); the engine's own unit is 1/16 */
static int pitch_in_range(uint32_t type, int note_q8)
{
    int p16 = DV_DEF[type].p16 + (note_q8 - 60 * 256) / 16;
    int lo = DV_DEF[type].lo, hi = DV_DEF[type].hi;
    return p16 < lo ? lo : p16 > hi ? hi : p16;
}
/* the knobs, F8 Tracker's 0..255 to Felucca's 0..127 (128 the designed sound, Felucca's 64) */
static uint8_t knob(int x) { return (uint8_t)((x < 0 ? 0 : x > 255 ? 255 : x) >> 1); }
/* LEVEL is not one of them: Felucca's designed level is 100 of its 127 (dv_default), so halving put F8 Tracker's 80 at
 * 64, 4 dB under the design, and a drum sat 8-10 dB under the synths and the sampler's own KIT beside it
 * (2026-11-29: a DRUMSYN kick peaked at -13.7 dBFS on the keys, the KIT's at -5.3, a HYPERSYN chord's at -5).
 * So LEVEL goes over whole: 80 is 128, 6 dB up on what it was and 2 over the design; FF is 255, into dv_out's
 * soft knee, never past full scale. */
static uint8_t level_knob(int x) { return (uint8_t)(x < 0 ? 0 : x > 255 ? 255 : x); }

void drum_lane_strike(int v, int type, int note, int vel, int decay, int tone, int extra, int level)
{
    lane_t *L = &ln[v];
    if (type < 0 || type >= DRUM_TYPE_COUNT) type = 0;
    memset(L, 0, sizeof *L);
    L->type = (uint8_t)type;
    L->note = (uint8_t)(note < 0 ? 0 : note > 127 ? 127 : note);
    uint32_t t = TYPE_OF[type];

    dv_default(&L->p, t);
    L->p.decay = knob(decay);
    L->p.tone = knob(tone);
    L->p.extra = knob(extra);
    L->p.level = level_knob(level);
    L->p.accent = (uint8_t)(vel >= 0 ? (vel > 127 ? 127 : vel) : 0);
    L->p.tune = (int16_t)(pitch_in_range(t, L->note * 256) - DV_DEF[t].p16);
    dv_setup(&L->c, &L->p);
    if (dv_uses_metal(t)) dv_metal_tune(&L->mb, &L->c);
    dv_init(&L->v, (uint32_t)t);
    dv_trigger(&L->v);
    L->live = 1;
}

int drum_lane_done(int v) { return !ln[v].live; }

/* The hit's settings as modulated now (a block's): the coefficients are a function of the settings alone
 * (dv_setup) and the run reads them every block, while the hit's own state -- phases, envelopes, filters --
 * is the voice's, so a new set changes the sound from here on without striking it again. Worked out again only
 * when a value moved: a drum nothing modulates costs nothing. */
void drum_lane_mod(int v, int pit_q8, int decay, int tone, int extra, int level)
{
    lane_t *L = &ln[v];
    if (!L->live) return;
    const uint32_t t = TYPE_OF[L->type];
    dv_param_t p = L->p;
    p.decay = knob(decay);
    p.tone = knob(tone);
    p.extra = knob(extra);
    p.level = level_knob(level);
    p.tune = (int16_t)(pitch_in_range(t, L->note * 256 + pit_q8) - DV_DEF[t].p16);
    if (p.decay == L->p.decay && p.tone == L->p.tone && p.extra == L->p.extra && p.level == L->p.level &&
        p.tune == L->p.tune)
        return;
    L->p = p;
    dv_setup(&L->c, &L->p);
    if (dv_uses_metal(t)) dv_metal_tune(&L->mb, &L->c);
}

void drum_lane_render(int v, int16_t *out, int n)
{
    lane_t *L = &ln[v];
    if (!L->live) { for (int i = 0; i < n; i++) out[i] = 0; return; }
    int32_t raw[SND_BLOCK];
    int32_t lbuf[CTL];                  /* one engine block (the runs read a sample before they write it); on the
                                         * stack: the two cores render lanes at once (voice.c) */
    for (int off = 0; off < n; off += CTL) {
        int k = n - off < CTL ? n - off : CTL;
        if (dv_uses_metal(L->c.type)) dv_metal_run(&L->mb, lbuf, (uint32_t)CTL);
        dv_run(&L->c, &L->v, lbuf, lbuf, (uint32_t)CTL);
        for (int i = 0; i < k; i++) raw[off + i] = lbuf[i];
    }
    if (!L->v.live) L->live = 0;
    /* the engine's output is Q15 at the voice's level (already under full scale by its own soft knee); F8 Tracker's
     * engines hand snd_render an int16-scale buffer, so the Q15 is the sample */
    for (int i = 0; i < n; i++) {
        int32_t x = raw[i];
        out[i] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
    }
}
