/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The main mix's 3-band parametric EQ (the M8's EQ Editor; slice A: the mix only, no banks yet). Called from
 * the player's master stage -- before the DJ filter and the limiter, so the limiter is the last word on the
 * level -- and read by the editor's page. A band is an RBJ cookbook biquad: LOWCUT, LOWSHELF, BELL, BANDPASS,
 * HISHELF, HICUT, ALLPASS, each in STEREO / MID / SIDE / LEFT / RIGHT. Settings are the song's (prj.eq_*); the
 * coefficients rebuild only when a setting changes, and their state is here. All integer (eq.c). */
#ifndef FM8_EQ_H
#define FM8_EQ_H
#include <stdint.h>
#include "../seq/model.h"
#include "voice.h"                       /* SND_BLOCK */

void eq_mix(int32_t *lr, int frames);   /* one block of stereo frames, in place (a 16-bit scale) */

/* The curve the editor plots: the three bands' combined gain at hertz, in centi-dB (600 is +6 dB), from the
 * settings as they are now. 20 hz up to just under half the rate; outside that, the nearest end. */
int eq_cdb(int hz);

/* The curve's log frequency axis, n points: point i's hertz (20 at 0, 20000 at n - 1), and the point nearest a
 * frequency (clamped to the axis). */
int eq_curve_hz(int i, int n);
int eq_curve_x(int hz, int n);

/* The whole curve at once, n points along that axis, centi-dB (the bands' coefficients worked out once). */
void eq_curve(int16_t *cdb, int n);

#endif
