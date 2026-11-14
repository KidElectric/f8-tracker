/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* The sound: one voice a track (and one for the keys), each playing a copy of its instrument with the four
 * modulation slots, rendered in blocks of SND_BLOCK frames into a stereo int32 mix at the 16-bit scale.
 * Integer only. The player (seq/player.c) drives it from the audio context. */
#ifndef FM8_VOICE_H
#define FM8_VOICE_H
#include <stdint.h>
#include "../seq/model.h"

#define SND_BLOCK   64
#define SND_VOICES  (FM8_TRACKS + 1)    /* the tracks, then the keys' preview voice */
#define SND_KEYS    FM8_TRACKS

void snd_init(void);
void snd_tick_frames(uint32_t frames_q8);       /* a tick's length now (Q8 frames): the modulators' time base */
/* a note on voice v: the instrument copied (commands then change the copy until the next trigger), note MIDI, vel
 * 0-7F. Fires the TRIG envelopes listening to inst or track v. */
void snd_note_on(int v, const fm8_inst_t *in, int inst, int note, int vel);
void snd_note_off(int v);               /* the ADSR envelopes release; a voice without one stops (a short fade), but
                                         * a SAMPLER one-shot plays to its end; snd_kill cuts anything */
void snd_kill(int v);                   /* silence now (a short fade) */
void snd_retrig(int v, int vel);        /* RET: the note again from its start, at vel */
void snd_pitch(int v, int32_t note_q8); /* the pitch to play: MIDI note in Q8 (transposes, bends, the arp in it) */
void snd_vol(int v, int vel, int tvel); /* the phrase's velocity (0-7F) and the table's (0-FF, FF = as is) */
int snd_param(int v, int cmd, int val); /* an instrument / modulation / engine command on the copy: 1 taken */
int snd_active(int v);                  /* it sounds */
int snd_note(int v);                    /* the note it plays (MIDI), or -1 */
void snd_render(int32_t *lr, int frames);   /* frames (a multiple of SND_BLOCK) added into lr, stereo interleaved */
/* MIDI out (the audio context only): a message at the frame snd_midi_frame set (kept and sent later if the
 * platform's queue is full: snd_midi_flush, at each half's start, sends what waits); snd_midi_reset forgets the
 * bank, program and CC values sent (sent again at the next notes); snd_midi_lost: messages dropped (backlog full) */
void snd_midi_send(int status, int d1, int d2);
void snd_midi_frame(int frame);
void snd_midi_flush(void);
void snd_midi_reset(void);
uint32_t snd_midi_lost(void);
uint8_t snd_level(int v);               /* 0-255: how loud it is now (the screens' meters) */
const int16_t *snd_sin_tab(void);       /* sin, 1024 entries a cycle, Q15 (the player's vibrato) */
int snd_sample_count(void);             /* SAMPLER's built-in samples (samples.h) */
const char *snd_sample_name(int i);
int snd_sample_slices(int i);           /* its slice markers, 0 none */

#endif
