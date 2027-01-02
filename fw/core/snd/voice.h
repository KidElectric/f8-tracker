/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The sound: one voice a track (and one for the keys), each playing a copy of its instrument with the four
 * modulation slots, rendered in blocks of SND_BLOCK frames into a stereo int32 mix at the 16-bit scale.
 * Integer only. The player (seq/player.c) drives it from the audio context. */
#ifndef F8_VOICE_H
#define F8_VOICE_H
#include <stdint.h>
#include "../seq/model.h"

#define SND_BLOCK   64
#define SND_VOICES  (F8_TRACKS + 1)    /* the tracks, then the keys' preview voice */
#define SND_KEYS    F8_TRACKS

void snd_init(void);
void snd_tick_frames(uint32_t frames_q8);       /* a tick's length now (Q8 frames): the modulators' time base */
/* a note on voice v: the instrument copied (commands then change the copy until the next trigger), note MIDI, vel
 * 0-7F. Fires the TRIG envelopes listening to inst or track v. */
/* an instrument edited while its notes sound (the audio context: player_inst_changed's): every voice playing
 * instrument inst takes its new settings at once -- the M8's: a knob turned on INST. is heard on the note held. A
 * voice of another type than the new one (TYPE changed) is let go. */
void snd_inst_refresh(int inst, const f8_inst_t *in);
void snd_note_on(int v, const f8_inst_t *in, int inst, int note, int vel);
void snd_note_off(int v);               /* the ADSR envelopes release; a voice without one stops (a short fade), but
                                         * a SAMPLER one-shot plays to its end; snd_kill cuts anything */
void snd_kill(int v);                   /* silence now (a short fade) */
void snd_retrig(int v, int vel);        /* RET: the note again from its start, at vel */
void snd_pitch(int v, int32_t note_q8); /* the pitch to play: MIDI note in Q8 (transposes, bends, the arp in it) */
/* a chord-playing voice's (HYPERSYN's) chord, set after snd_note_on: n tones as pitch deltas from the root, Q8
 * semitones (delta[0] 0, the root); whatever moves the root's pitch (snd_pitch) moves them all. Other engines:
 * nothing */
void snd_chord(int v, const int16_t *delta_q8, int n);
int snd_inst(int v);                    /* the instrument it plays (00-7F; F8_INSTS an audition), or -1 */
/* what the player worked a HYPERSYN note's chord out from (its steps, whether a CRD was among them, the track whose
 * scale counted), kept with the voice so an edit to the instrument's CHORD or SCALE re-chords the held note;
 * snd_chord_kept: how many steps (0: none kept) */
void snd_chord_keep(int v, const int8_t *steps, int n, int crd, int t);
int snd_chord_kept(int v, int8_t *steps, int *crd, int *t);
void snd_note_set(int v, int note);     /* the note it is playing, moved under it (MIDI IN's LEGATO: the pitch
                                         * moves and the voice is not re-struck, but the screens still read the note) */
void snd_vol_track(int v, int track);   /* the track whose mixer volume voice v takes: snd_note_on sets a track's
                                        * voice its own and the keys' none (0 dB); the player then gives the keys
                                        * the track they play for */
void snd_wob(int track, int depth);     /* the performance wobble on the track's own filter: how far closed, 0 (open) - 256; -1 none */
int snd_wob_at(int track);              /* (the tests: the depth set) */
void snd_send_max(int track, int sends);   /* the track's sends held at max: 1 MOD FX, 2 DELAY, 4 REVERB (its instrument is not touched) */
int snd_send_max_at(int track);         /* (the tests) */
void snd_chop(uint8_t tracks);          /* the tracks silent now, a bit each (the performance chop): their voices run on */
void snd_vol(int v, int vel, int tvel); /* the phrase's velocity (0-7F) and the table's (0-FF, FF = as is) */
int snd_param(int v, int cmd, int val); /* an instrument / modulation / engine command on the copy: 1 taken */
const f8_inst_t *snd_voice_inst(int vi);   /* (tests) the instrument as voice vi plays it: commands applied */
int snd_active(int v);                  /* it sounds */
int snd_note(int v);                    /* the note it plays (MIDI), or -1 */
void snd_render(int32_t *lr, int frames);   /* frames (a multiple of SND_BLOCK) added into lr, stereo interleaved */
/* which tracks core 2 renders, a bit each, by what each costs (cost[track]; any unit, keys and lag in the same): on, the
 * tracks sounding; keys, the keys' voice, always core 1's; lag, how much later core 2 starts; was, the split now, kept
 * unless another ends clearly sooner */
uint32_t snd_split(const uint32_t *cost, uint32_t on, uint32_t keys, uint32_t lag, uint32_t was);
extern int snd_split_test;              /* (the tests) the split to use, 00-FF; -1: its own */
extern uint32_t snd_us_voices, snd_us_fx;   /* (the CPU readout's split) the voices' and the send effects' time
                                         * (plat_us), added up by snd_render; the player clears them each half */
/* MIDI out (the audio context only): a message at the frame snd_midi_frame set (kept and sent later if the
 * platform's queue is full: snd_midi_flush, at each half's start, sends what waits); snd_midi_reset forgets the
 * bank, program and CC values sent (sent again at the next notes); snd_midi_lost: messages dropped (backlog full) */
void snd_midi_send(int status, int d1, int d2);
void snd_midi_frame(int frame);
void snd_midi_flush(void);
void snd_midi_reset(void);
uint32_t snd_midi_lost(void);
uint8_t snd_level(int v);               /* 0-255: how loud it is now (the screens' meters) */
void snd_meter(int v, uint8_t *l, uint8_t *r);   /* the channels' meters, each 0-255 of the 16-bit scale (the
                                                 * voice's own, after pan and its track's volume: the mixer's bars) */
int snd_voice_track(int v);             /* the track whose fader a sounding voice answers to (snd_vol_track), or -1 */
/* a level's meter value, 0-255, by the ear's scale: 0 at -60 dBFS, 255 at full scale (the M8's bars sit high for
 * what is loud, and a mixer's usual output well up the bar). Integer only: the sample's log2, Q8, scaled */
static inline uint8_t snd_meter_map(uint32_t a)
{
    if (!a) return 0;
    int n = 0;
    uint32_t v = a;
    while (v >>= 1) n++;                /* the highest bit set: log2's whole part */
    uint32_t frac = (a - (1u << n)) << 8;   /* the bits under it: log2's fraction, Q8 */
    frac = frac / (1u << n);
    int32_t t = ((n << 8) + (int32_t)frac) - (5 << 8);   /* (the 16-bit scale's 0 dB is 2^15; -60 dB is 2^5) */
    if (t <= 0) return 0;
    int32_t r = t * 255 / (10 << 8);    /* (-60 .. 0 dB as 0 .. 255) */
    return r > 255 ? 255 : (uint8_t)r;
}
const int16_t *snd_sin_tab(void);       /* sin, 1024 entries a cycle, Q15 (the player's vibrato) */
/* SAMPLER's samples: the built-in fourteen (samples.h), a number no longer used (SMP_GONE), then the bank's sixteen
 * slots (model.h's SMP_BANK_FIRST) */
#ifdef F8_STEMS
const f8_inst_t *snd_tap(int vi, int *slice, int *vel, int *again);    /* what voice vi plays, the commands' word on it in: its
                                         * instrument, the slice (-1: none, -2: none, and the note is
                                         * not its pitch) and the velocity; again: struck since the last call */
#endif
int snd_sample_builtin(int i);         /* 1: sample i is one of the built-ins (all drums: KICK .. KIT) */
int snd_sample_count(void);             /* 31, always (an empty slot is a name, U03 ----, and plays nothing) */
const char *snd_sample_name(int i);     /* (a bank slot's: U01 NAME, in one of two buffers) */
int snd_sample_slices(int i);           /* its slice markers, 0 none */
uint16_t snd_sample_id(int i);          /* a bank slot's sample's id (SP_SID's), 0 empty or a built-in */
int snd_sample_missing(const f8_inst_t *in);   /* 1: a SAMPLER on a bank slot not holding the sample it was set to */
/* the sample bank the sound plays (main loop; store/bank.h's, read in place: app.c passes bank_on_change's), null
 * none. A voice on a bank sample whose slot now holds another (its id) plays nothing from its next block */
struct bank_hdr_s;
void snd_bank_set(const struct bank_hdr_s *h);
void snd_bank_bench(int on);            /* the CPU TEST's stand-in bank in its place (1) or not */

#endif
