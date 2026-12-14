/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The output stage's own sounds (out.h): SETTINGS' PAD CLICK (click.h) and METRONOME (metro.h). Both join the
 * mix after MASTER and LINE GAIN, through the soft ceiling, and never reach USB audio (the computer taps the mix
 * before that stage), so a recording never has them.
 * Plain volatile data: the main loop (the click) and the player's tick (the metronome) arm them, the output stage
 * (core 2 on the device, out.h's OUT_C2) reads them, as out_gain and out_mono_half are shared. Each has its own
 * state, so a key pressed while the song plays (its click 0: none) never cuts a beat off. */
#ifndef F8_CLICKS_H
#define F8_CLICKS_H
#include <stdint.h>
#include "click.h"
#include "metro.h"

/* A level's gain, applied >> 9 to a 16-bit sample whose peak is 16384 (the output is 24-bit). Level 0 is none.
 * Five steps below 05 (the old scale's 1, 2048), then finer ones up to 0F (the old scale's 5, 10240): the old
 * scale went 2048 a step to 8 (16384), and past 5 was louder than anyone wanted (the user's, 2026-12-13). */
#define CLICK_LEVELS 16
static const uint16_t CLICK_GAIN[CLICK_LEVELS] = {
    0, 256, 512, 1024, 1536, 2048, 2560, 3072, 3584, 4096, 5120, 6144, 7168, 8192, 9216, 10240,
};
/* the old PAD CLICK (0-8, 2048 a step) to the level of the same loudness, or the loudest (settings.c) */
static inline uint8_t click_level_of_old(uint8_t old)
{
    static const uint8_t L[9] = { 0, 5, 9, 11, 13, 15, 15, 15, 15 };
    return old < 9 ? L[old] : 15;
}

static volatile int32_t click_i = -1;   /* the pad click: its next frame (-1: none) and its gain */
static volatile uint16_t click_g;
static volatile int32_t metro_i = -1;   /* the metronome: its next frame (-1: none), its gain, which hit */
static volatile uint16_t metro_g;
static volatile uint8_t metro_hi;

static inline void click_arm(uint8_t level)   /* 0: the click stopped (none while the song plays) */
{
    if (level >= CLICK_LEVELS) level = CLICK_LEVELS - 1;
    click_g = CLICK_GAIN[level];
    click_i = level ? 0 : -1;
}
static inline void metro_arm(uint8_t level, int accent)   /* a beat (accent: the bar's first); 0: stopped */
{
    if (level >= CLICK_LEVELS) level = CLICK_LEVELS - 1;
    metro_i = -1;                       /* (stopped while the two below change: the stage never mixes a half-set hit) */
    metro_g = CLICK_GAIN[level];
    metro_hi = (uint8_t)(accent != 0);
    metro_i = level ? 0 : -1;
}

#endif
