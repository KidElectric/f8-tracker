/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* MACROSYN's oscillators: Mutable Instruments Braids (third_party/braids, MIT), one a voice, behind a C API.
 * Braids' tables are made for 44.1 kHz (fw/tools/gen_braids.py). */
#ifndef FM8_MACRO_H
#define FM8_MACRO_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define MACRO_SHAPES 47                 /* Braids' models 0..46 (CSAW .. QPSK; its "?" and its spare left out) */

void macro_init(int voices);            /* every voice's oscillator (snd_init) */
void macro_strike(int v);               /* a note's start: the percussive models strike */
/* n (a multiple of 16, at most 64) samples of voice v: shape 0..MACRO_SHAPES-1, pitch a MIDI note in Q7 (Braids'),
 * timbre and color 0..32767 */
void macro_render(int v, int shape, int pitch_q7, int timbre, int color, int16_t *out, int n);
const char *macro_shape_name(int shape);

/* a voice's engine scratch (MACROSYN's oscillator memory, ~8.8 KB a voice): one engine owns it at a time. The
 * owner that takes it from another gets *fresh 1 (its state is the other's: start it over); MACROSYN's own
 * functions take it back the same way (its oscillator made again). */
enum { ENG_MACRO, ENG_HYPER };
void *snd_engine_mem(int v, int owner, int *fresh);

#ifdef __cplusplus
}
#endif
#endif
