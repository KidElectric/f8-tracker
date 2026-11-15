/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* DRUMSYN's drum engines (drum.h): integer-based drum synthesizer models.
 * A simpler alternative to Plaits' float-based drums. */
#ifndef FM8_DRUM_H
#define FM8_DRUM_H
#include <stdint.h>

#define DRUM_MODES 8                  /* bass_drum, snare_drum, hi_hat, tom, clap, rim, cowbell, open_hat */

void drum_init(int voices);             /* every voice's engine (snd_init) */
void drum_strike(int v, int model, int pitch, int decay, int tone, int snap, int sweep);   /* a note's start */
int drum_done(int v);                   /* the hit's envelope ended (the voice's done) */
/* n (64) samples of voice v: model 0..DRUM_MODES-1, pitch MIDI note, params as below */
/* params: decay (0-255), tone (0-255), snap (0-255), sweep (0-255) */
void drum_render(int v, int model, int pitch, int decay, int tone, int snap, int sweep, int16_t *out, int n);
const char *drum_model_name(int model);

#endif