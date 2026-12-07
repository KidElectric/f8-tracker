/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* DRUMSYN: Felucca's drum voices (drum_lane.c, drum_voice.c), the same family F8 Tracker already uses for MACROSYN's
 * Braids: fixed point, integer throughout, no FPU. Twelve designed drum types, where the old engine had eight
 * hand-rolled models that clipped.
 *
 * The MODEL picks Felucca's type (DR_PUNCH .. DR_CYM); the four knobs are that type's own parameters (DECAY,
 * TONE and the type's fourth control, plus LEVEL). A note picks the pitch inside the type's designed range, so
 * a kit's pieces sit where the ear expects them; the velocity is the accent. */
#ifndef FM8_DRUM_H
#define FM8_DRUM_H
#include <stdint.h>
#include "drum_lane.h"

#define DRUM_MODES  DRUM_TYPE_COUNT     /* Felucca's 12 designed types (drum_lane.h) */

void drum_init(int voices);             /* every voice's engine (snd_init) */
/* a hit on voice v: model 0..DRUM_MODES-1, the note, the velocity, then the four knobs (0-255, 128 designed) */
void drum_strike(int v, int model, int note, int vel, int decay, int tone, int extra, int level);
int drum_done(int v);                   /* the hit has rung out */
/* its settings as modulated now, a block at a time: pitch (1/256 semitone over the note), DECAY TONE EXTRA LEVEL
 * (0..255) -- the instrument's MODS and its table's commands reach the drum through here */
void drum_mod(int v, int pit_q8, int decay, int tone, int extra, int level);
/* n (64) samples of voice v, added into out */
void drum_render(int v, int16_t *out, int n);
const char *drum_model_name(int model);

#endif
