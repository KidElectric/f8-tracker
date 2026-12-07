/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The bridge between DRUMSYN and Felucca's drum voices (drum_voice.c).
 *
 * DRUMSYN's MODEL picks one of Felucca's designed drum types (DVT_*: PUNCH ROUND SNARE CLAP HATC HATO TOM
 * CONGA RIM CLAVE BELL CYM), and the note picks its pitch inside the type's designed range (DV_DEF's lo..hi),
 * so a kit's pieces sit where the ear expects them. The four knobs are Felucca's own per-type parameters:
 * DECAY, TONE, EXTRA (the type's fourth control: the kick's drive, the snare's snappiness, the clap's spread,
 * the hats' noise, the tom's bend, the rim's drive, the bell's strike) and LEVEL. Felucca's accent is the
 * velocity, so a hard note is a brighter hit. */
#ifndef FM8_DRUM_LANE_H
#define FM8_DRUM_LANE_H
#include <stdint.h>

#define DRUM_TYPE_COUNT 12              /* Felucca's DVT_* (drum_voice.c) */

/* Felucca's key names per type (its DRUM_GM lanes): the order is DV_DEF's */
enum { DR_PUNCH, DR_ROUND, DR_SNARE, DR_CLAP, DR_HATC, DR_HATO,
       DR_TOM, DR_CONGA, DR_RIM, DR_CLAVE, DR_BELL, DR_CYM };

void drum_lane_init(void);              /* every voice's engine (snd_init) */
/* a hit on voice v: type 0..DRUM_TYPE_COUNT-1, the note (picks the pitch in the type's range), the velocity
 * (the accent) and the four knobs, 0..255 each, 128 the type's designed sound (Felucca's 64) */
void drum_lane_strike(int v, int type, int note, int vel, int decay, int tone, int extra, int level);
int drum_lane_done(int v);              /* the hit has rung out */
/* the hit's settings as modulated now (pit_q8: 1/256 semitone over the struck note; the four 0..255, as at the
 * strike): the sound follows from the next block, the hit not struck again */
void drum_lane_mod(int v, int pit_q8, int decay, int tone, int extra, int level);
/* n samples of voice v into out (n <= SND_BLOCK), added in, as snd_render does */
void drum_lane_render(int v, int16_t *out, int n);

#endif
