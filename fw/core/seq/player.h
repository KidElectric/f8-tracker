/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* The player: the transport, the 24-PPQ clock, the eight tracks walking song, chain and phrase, the FX commands,
 * the tables, the mix. The main loop asks (requests, applied at the next audio block); the audio context acts. */
#ifndef FM8_PLAYER_H
#define FM8_PLAYER_H
#include <stdint.h>
#include "model.h"

enum { PM_STOP, PM_SONG, PM_CHAIN, PM_PHRASE };

void player_init(void);
void player_audio(int16_t *lr, int frames);     /* the audio context */
extern void (*player_out)(const int32_t *lr, int at, int n);        /* a platform taking blocks (app_audio_out) */
extern void (*player_usb)(const int32_t *lr, const int16_t *click, int n);

/* requests (main loop) */
void player_play_song(int row);                 /* every track from song row */
void player_play_chain(int track, int chain);   /* the chain looping on the track */
void player_play_phrase(int track, int phrase); /* the phrase looping on the track */
void player_stop(void);
void player_preview(int inst, int note, int on);    /* the keys: inst at note on the keys' voice */
void player_audition(const fm8_inst_t *in, int note, int on);   /* the keys: an instrument not in the project (copied) */
void player_preview_on_track(int track, int inst, int note);   /* a key in the phrase view: on the track's voice */
void player_mute(int track, int on);
void player_solo(int track);                    /* solo it (or nothing if it is the solo already) */
int player_muted(int track);
int player_soloed(int track);

/* what the screens read (a copy made a half) */
typedef struct {
    uint8_t mode;
    uint8_t playing[FM8_TRACKS];
    uint8_t song_row[FM8_TRACKS], chain_pos[FM8_TRACKS], step[FM8_TRACKS];
    uint8_t chain[FM8_TRACKS], phrase[FM8_TRACKS];
    uint8_t note[FM8_TRACKS];           /* the note sounding, FM8_NONE none */
    uint8_t level[FM8_TRACKS];
    uint8_t table_pos[FM8_TRACKS];
    uint8_t tick_in_step[FM8_TRACKS], step_ticks[FM8_TRACKS];   /* where in the step (LIVE REC rounds by it) */
    uint8_t tick_frac;                  /* how far into the tick (0-255) */
    uint32_t tick_frames_q8;            /* frames a tick, Q8 */
    uint16_t tempo;
    uint32_t cpu_us;                    /* the last half's time */
} player_view_t;
void player_view(player_view_t *v);

#endif
