/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The three send effects: MOD FX (chorus / flanger / phaser), DELAY (ping-pong) and REVERB (a feedback delay
 * network). The M8's three, and its routing: an instrument sends a share of what it plays (post pan and post its
 * track's volume) into whichever of the three it says, each effect works on the sum of its sends, and its return
 * comes back into the mix at the mixer's own return volume (prj.vol_cho / vol_del / vol_rev) before the master's
 * stage. MOD FX and DELAY can send their own wet on into the reverb, as the M8's screens can.
 *
 * Integer only, in blocks of SND_BLOCK frames, at the mix's 16-bit scale. Everything that must remember something
 * between blocks (the delay lines, the filters' state, the LFOs' phase) is here; nothing reads the song but the
 * settings (prj.fx_p) and the mixer's returns. */
#ifndef FM8_FX_H
#define FM8_FX_H
#include <stdint.h>
#include "../seq/model.h"
#include "../snd/voice.h"          /* SND_BLOCK */

/* A block's sends, at the 16-bit scale, stereo interleaved: the voices add into these (snd_render clears them
 * before it renders, and fx_run empties them as it works). An effect's send is what it hears. */
extern int32_t fx_send[FXE_COUNT][2 * SND_BLOCK];

void fx_init(void);                       /* silent, the settings read (a song's start, a new song) */
void fx_settings(void);                   /* prj.fx_p changed: re-derive what the parameters set (PLAT_COLD) */
void fx_freeze(int on);                   /* XRZ: 1 holds the reverb's tail as it is (nothing more goes in), 0 lets
                                           * it go on decaying; fx_init and the player's STOP let it go */
void fx_tempo(uint32_t tick_frames_q8);   /* a tick's length, Q8: TIME's beats are measured in it */
void fx_send_clear(void);                 /* a block's sends start empty */
void fx_run(int32_t *lr);                 /* one block: the returns, added into the mix (stereo, 16-bit scale) */

/* What a delay TIME value comes to: the frames it waits and the milliseconds that is, at the current tempo, after
 * the line's own ceiling (the page shows the milliseconds so the ceiling is not a silent surprise). `which` is 0 or
 * 1, the line's two sides. */
int fx_delay_frames(int e, int side);
int fx_delay_ms(int e, int side);
/* 1 when the ceiling cut this TIME short: the echo is the longest the RAM holds, not what the byte asks for. Read
 * it after fx_delay_frames or fx_delay_ms, which are what work it out. */
int fx_delay_cut(int e, int side);

/* 1 << FXE_COUNT bits: which effects have work to do (a send above zero, or a tail still running). For the
 * screens and the tests. */
uint32_t fx_active(void);

#endif
