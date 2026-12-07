/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The chord layer (the M8's CHD/ADD, and the keys' and Hypersynth's chords): a root plus offsets counted in
 * the steps of the active scale. No state: the caller gives the root, the offsets, the key and the scale,
 * and gets the tones back. CHD's two digits are upward nibbles; ADD's is a signed byte (00-7F up, 80-FF
 * down, FF = -1); the keys' and the banks' offsets are the same signed scale steps. */
#ifndef FM8_CHORD_H
#define FM8_CHORD_H
#include <stdint.h>
#include "model.h"

/* The most a single step can sound: the root, then CHD's two digits in each of the three FX columns. */
#define CHORD_MAX 7

/* The root as written (a written note is not moved), each offset counted in the scale's enabled intervals
 * from the root's place (an off-scale root counts from the nearest enabled interval below it; a scale with
 * no enabled intervals counts semitones), each tone carrying its interval's detune (the root's, when the
 * root is on the scale; none otherwise), clamped to notes 0-127. steps[0] is 0 (the root); the rest are
 * signed scale steps (negative: below the root), each an int8. det may be null (a caller that cannot use a
 * fraction: MIDI OUT, which has no way to detune one note of a chord). Returns the number written (n). */
int chord_tones(int root, const int8_t *steps, int n, int key, const fm8_scale_t *sc,
                uint8_t *note, int16_t *det);

/* A row's chord as offsets: steps[0] the root (0), then its CHD, ADD and CRD columns in column order -- CHD's two
 * upward nibbles, ADD's one signed byte, CRD's bank chord's used offsets (prj.chords) -- up to CHORD_MAX. The
 * player sounds a step from it and the keys play a root from it, so the two never read a row differently.
 * Returns how many (1: the row has no chord). */
int chord_steps(const fm8_fx_t *fx, int8_t *steps);
int chord_is_cmd(int cmd);              /* 1: CHD, ADD or CRD (a command that adds notes to the step's own) */
/* the row's CHD / ADD / CRD columns, compacted to the front of out (the rest emptied); how many */
int chord_cmds(const fm8_fx_t *fx, fm8_fx_t *out);

#endif
