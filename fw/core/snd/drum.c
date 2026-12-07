/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* DRUMSYN (drum.h): the thin face over Felucca's drum voices (drum_lane.c). */

#include <string.h>
#include "drum.h"
#include "voice.h"

void drum_init(int voices) { (void)voices; drum_lane_init(); }

void drum_strike(int v, int model, int note, int vel, int decay, int tone, int extra, int level)
{
    drum_lane_strike(v, model, note, vel, decay, tone, extra, level);
}

int drum_done(int v) { return drum_lane_done(v); }

void drum_mod(int v, int pit_q8, int decay, int tone, int extra, int level)
{
    drum_lane_mod(v, pit_q8, decay, tone, extra, level);
}

void drum_render(int v, int16_t *out, int n) { drum_lane_render(v, out, n); }

/* the models' names, in the order DR_* (drum_lane.h): Felucca's types */
static const char MODEL_NAMES[DRUM_MODES][12] = {
    "KICK", "KICK SOFT", "SNARE", "CLAP", "HAT CL", "HAT OP",
    "TOM", "CONGA", "RIM", "CLAVE", "BELL", "CYMBAL",
};

const char *drum_model_name(int model)
{
    return model >= 0 && model < DRUM_MODES ? MODEL_NAMES[model] : "?";
}
