/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* HYPERSYN's oscillators (the M8's Hypersynth, PLAN.md): a chord of up to HYPER_TONES tones, each two band-limited
 * saws (polyBLEP, integer: Braids' fixed-point step) or two of SHAPE's other waves (hyper_waves.h), detuned by
 * SWARM and spread left / right by WIDTH, and a square sub-oscillator under the root. Stereo. Its state lives in MACROSYN's per-voice scratch (macro.h:
 * snd_engine_mem): a voice runs one engine at a time.
 * The chord: the player works it out (seq/player.c: the chord layer, scale steps) and hands the voice its tones
 * as pitch deltas from the root (snd_chord), so whatever moves the root's pitch moves the whole chord. */
#ifndef F8_HYPER_H
#define F8_HYPER_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define HYPER_TONES 7                   /* the root and six offsets (the chord layer's CHORD_MAX) */

typedef struct {
    uint32_t ph[HYPER_TONES][2];        /* each tone's two saws: phase, 2^32 a cycle */
    int32_t nx[HYPER_TONES][2];         /* ... and the next sample's start (the step's second half, polyBLEP) */
    uint32_t sph;                       /* the sub's phase */
    int32_t snx;
    uint8_t shi;                        /* the sub's half: 1 high */
    uint8_t n;                          /* the chord's tones (1: the root alone) */
    int16_t delta[HYPER_TONES];         /* each tone's pitch from the root's, Q8 semitones (delta[0] 0) */
    int8_t src[HYPER_TONES];            /* what the player made the chord from (snd_chord_keep): its steps, */
    uint8_t src_n, src_crd, src_t;      /* how many, a CRD among them, the track whose scale counted */
} hyper_t;

void hyper_start(int v);                /* a note on voice v: its state taken from another engine if it had it; the
                                         * chord the root alone until hyper_chord */
void hyper_chord(int v, const int16_t *delta_q8, int n);   /* the note's chord: n tones' deltas (delta[0] 0) */
void hyper_keep(int v, const int8_t *steps, int n, int crd, int t);   /* (voice.h: snd_chord_keep) */
int hyper_kept(int v, int8_t *steps, int *crd, int *t);
#define HYPER_SHAPES 12                 /* the M8's twelve, in its order: SAW, SOFT SAW .. SINE ORGAN */
const char *hyper_shape_name(int s);
/* SND_BLOCK frames of voice v into l and r (16-bit scale), its chord on the root's pitch pq (MIDI note, Q8);
 * shape 0 .. HYPER_SHAPES - 1 (else SAW), shift, swarm, width, sub 0-255. r null: mono into l (WIDTH 00:
 * the two channels would be the same) */
void hyper_render(int v, int32_t pq, int shape, int shift, int swarm, int width, int sub, int32_t *l, int32_t *r);

uint32_t snd_note_inc(int32_t pq);      /* (voice.c) a MIDI note in Q8 -> a phase increment, 2^32 a cycle */

#ifdef __cplusplus
}
#endif
#endif
