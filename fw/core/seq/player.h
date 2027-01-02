/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The player: the transport, the 24-PPQ clock, the eight tracks walking song, chain and phrase, the FX commands,
 * the tables, the mix. The main loop asks (requests, applied at the next audio block); the audio context acts. */
#ifndef F8_PLAYER_H
#define F8_PLAYER_H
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
void player_play_row(int track, int phrase, int row, int inst, int vel);   /* the transport stopped: that row
                                                * alone on the track, for a step, then its note released (inst and
                                                * vel: the ones the row inherits); ignored while playing */
void player_queue(int kind, int track, int id);   /* when the playing phrase ends, in time (the first of the M8's
                                                * Live Mode): kind PM_SONG the song from row id, PM_CHAIN / PM_PHRASE
                                                * chain / phrase id looping on track; stopped: at once */
void player_queue_song(int row);                /* player_queue(PM_SONG, 0, row) */
void player_stop(void);
void player_pause(void);                        /* an outside transport's STOP: pause where it is (CONTINUE resumes) */
void player_continue(void);                     /* an outside transport's CONTINUE: go on from the pause */

/* MIDI IN (app.c's midi_poll feeds these; the player reads them in the audio context).
 * player_ext_clock: the incoming clock, counted since START or CONTINUE, its arrival (ms) and the time between
 * the last two (us). Call it with the sync on; player_ext_sync(0) stops following and forgets the clock. */
void player_ext_sync(int on);
void player_ext_clock(uint32_t n, uint32_t at_ms, uint32_t per_us);
/* the sound module: a note or program change on a channel, queued for the audio context (which tracks answer,
 * and how they share the notes, is the song's per-track MIDI settings). */
void player_midi_note(int chan, int note, int vel, int on);
void player_midi_program(int chan, int prog);
void player_song_pos(int row);          /* MIDI's song position: playing, the song jumps to row at once; stopped, the
                                         * next player_continue starts there (any other start forgets it) */
void player_preview(int inst, int note, int on);
void player_master_block(int32_t *b);   /* (tests: the DJ filter and the limiter on one block of SND_BLOCK frames,
                                         * stereo interleaved, in place, from the song's settings) */    /* the keys: inst at note on the keys' voice */
/* the keys' chord (KEYS: CHORD): the CHD / ADD columns fx (null or none: single notes) the keys add to a root
 * when they play for track -- a key's preview, and a MIDI IN note that sounds that track. Kept until changed.
 * The track is also the fader the keys' voice takes, chord or none (the cursor's: ui.c sends it every poll). */
void player_keys_chord(int track, const f8_fx_t *fx);
void player_preview_vol(uint8_t vel);               /* a preview note's velocity (the settings'; 0: the default) */
void player_metronome(uint8_t level);               /* SETTINGS' METRONOME: 0 off, 1-0F its level (a hit every beat while playing) */
void player_audition(const f8_inst_t *in, int note, int on);   /* the keys: an instrument not in the project (copied) */
void player_preview_on_track(int track, int inst, int note);   /* a key in the phrase view: on the track's voice */
void player_inst_changed(int inst);             /* an instrument edited: the notes it is sounding take the edit
                                                * at the next block (snd_inst_refresh, in the audio context) */
void player_mute(int track, int on);
void player_solo(int track);                    /* solo it (or nothing if it is the solo already) */
int player_muted(int track);
int player_soloed(int track);
void player_all_on(void);                     /* every track on: all mutes off, the solo off (the M8's clear) */

/* Snapshots (PLAN.md, Performance mode): the performance parameters as the M8's play state -- the tempo, the
 * transpose, the tracks' mutes and the solo, the project's key and scale, the master stage (DJ filter, limiter,
 * OTT), the song's SCG, each track's SCA, each track's rotation (ROT), the mixer and the effects, and the
 * instruments in use (params and modulation slots alike -- the sound of the set, not the bank's 128).
 * One snapshot, in RAM: you save it, change things, recall it (the user's call -- there is nothing else).
 * The scales are runtime state like the commands that set them (a loaded SCA stands until its track's next
 * start, a loaded SCG until the next stop); the rotation is performance state and stands across stops -- a
 * recalled rotation has to survive the stop every play start runs. */
#define SNAP_INSTS 16                          /* the most instruments a snapshot carries: a live set's own,
                                               * the tracks' and the ones the project's phrases name, as found */
#define SNAP_PHRS 32                          /* the most phrases a snapshot carries: the ones the song can
                                               * reach through its chains, and any holding a recorded
                                               * performance command, as found -- the entry snapshot takes the
                                               * song's phrases BEFORE anything is recorded, so a recall undoes
                                               * a recording session whole */
typedef struct {
    uint8_t id;                                /* F8_NONE: the entry unused */
    f8_inst_t in;
} f8_snap_inst_t;
typedef struct {
    uint16_t tempo;
    int8_t transpose;
    uint8_t mute;                           /* a bit a track, 1: muted */
    uint8_t solo;                           /* the soloed track, F8_NONE: none */
    uint8_t key, scale;                     /* the project's key and scale */
    uint8_t djf, lim, ott;                  /* the master stage */
    uint8_t scg_on, scg_key, scg_scale;     /* the song's scale (SCG) */
    uint8_t sca_on[F8_TRACKS], sca_key[F8_TRACKS], sca_scale[F8_TRACKS];   /* each track's (SCA) */
    uint8_t rot[F8_TRACKS];                    /* each track's live rotation (ROT; F8_NONE: the phrase's own) */
    /* the live performance effects: each track's held effect bits, the retrigs' held masks, the rate sounding
     * and the row it re-triggers from. Recall undoes whatever is held now and redoes what was held at the
     * save -- a snapshot taken with nothing held recalls to a clean performance */
    uint32_t perf[F8_TRACKS];
    uint16_t rt_held[F8_TRACKS], rt[F8_TRACKS], rt_row[F8_TRACKS];
    /* the mixer and the effects: the volumes, the limiter's and the DJ filter's and OTT's own settings, the
     * main EQ's bands, and the three send effects' rows */
    uint8_t vol_main, vol_track[F8_TRACKS], vol_cho, vol_del, vol_rev;
    uint8_t soft_clip, lim_atk, lim_rel, dj_res, dj_type, ott_time, ott_color;
    int16_t eq_gain[EQ_BANDS];
    uint16_t eq_freq[EQ_BANDS];
    uint8_t eq_q[EQ_BANDS], eq_type[EQ_BANDS], eq_mode[EQ_BANDS];
    uint8_t fx_p[FXE_COUNT][FXP_COUNT];
    /* the instruments in use, params and modulation slots alike (the sound of the set, not the bank) */
    uint8_t n_insts;
    f8_snap_inst_t insts[SNAP_INSTS];
    /* the rows of the phrases that carry a recorded performance command: PERF REC's output is performance
     * state as much as a held effect is, so a recall puts those rows back as they were at the save -- the
     * mode's own entry snapshot then undoes a recording session whole, commands and all */
    uint8_t n_phr;
    uint8_t phr_id[SNAP_PHRS];
    f8_step_t phr_rows[SNAP_PHRS][F8_STEPS];
} f8_snap_t;
void player_snap_save(void);                 /* the state into the snapshot */
int player_snap_load(void);                  /* the snapshot into the state: 0, or -1 (none saved) */
void player_snap_clear(void);                /* another project in (a load, a new song): the snapshot no longer applies */
int player_snap_has(void);                   /* 1: a snapshot is saved */

/* Performance effects (PLAN.md, Performance mode): momentary overrides while a key is held, set on the
 * press and cleared on its release -- independent bits, so more than one can be held at a time (a retrig
 * and a send, say). The sends are the track's instrument's (max while held, back as they were on release,
 * shared instruments safe: a holder mask per send, restored when the last holder lets go); the octaves are
 * the track's (transposed while held, through track_pitch, live on the sounding note). */
enum { PERF_CHO = 1, PERF_DEL = 2, PERF_REV = 4, PERF_OCTDN = 8, PERF_OCTUP = 16,
       PERF_REVR = 32, PERF_GATE = 64, PERF_MUTE = 128,     /* reverse, gate/stutter, momentary mute */
       PERF_BENDUP = 256, PERF_BENDDN = 512,                    /* the pitch bend: held, it glides up or down */
       PERF_LPF = 1024, PERF_HPF = 2048,                        /* the master filter: held, it closes low or opens high */
       PERF_SCALE = 4096,                                        /* held: the track plays the next scale up */
       PERF_WOB4 = 8192, PERF_WOB8 = 16384, PERF_WOB16 = 32768,  /* the track's own filter closing over every 1/4, 1/8, 1/16 */
       PERF_CHOP = 65536 };                                      /* the track on and off in time, 1/16 */
#define PERF_WOB (PERF_WOB4 | PERF_WOB8 | PERF_WOB16)
void player_perf(int track, uint32_t bits, int on);
/* the master filter's held settings (prj.djf's scale): LPF about 250 Hz, HPF about 1.4 kHz -- a log mirror of
 * each other around the middle, both well short of silence (LPF 10 was 47 Hz: a mute) */
#define PERF_SWEEP_TICKS 96      /* the held filter's sweep: one bar (a quarter note is 24 ticks) from open to its setting */
#define PERF_DJF_LPF 0x30
#define PERF_DJF_HPF 0xD0
void player_perf_off(void);                  /* every track's held effects cleared (the mode turning off) */

/* The retrigs: while a key is held, the phrase loops under a time-window of the rate's length, from the row
 * the key was pressed on -- a 1/4 retrig plays a quarter note's worth of rows (4 steps at the default step
 * length), a 1/32 re-hits the row every three ticks. Every wrap strikes the slice's first row again (the
 * last hit's voice ended first); the phrase never leaves the slice, and on release it carries on from where
 * the window left it. (The rate is the note's own length, in ticks -- F8_PPQ 24 a quarter: 1/32 three,
 * 1/16 six, 1/8-twelve, 1/8-triplet eight, 1/4-twenty-four, 1/4-triplet sixteen.) One rate sounds a track
 * at a time: a second key's press takes over, and its release picks the next one still held. */
enum { PERF_RT32 = 1, PERF_RT16, PERF_RT8, PERF_RT8T, PERF_RT4, PERF_RT4T };
#define PERF_RT_ALL 0x7F        /* (player_perf_retrig, a release: every rate let go) */
void player_perf_retrig(int track, uint8_t div, int on);
int player_rt(int track);                  /* (the tests: the retrig sounding now -- 0 none) */
int player_oct(int track);                 /* (the tests: the track's held octave shift in semitones -- 24, -24,
                                            * 0 none -- what a snapshot's perf bits hold) */
int player_perf_bits(int track);           /* (the tests: the PERF_* bits the track holds -- what a stop clears) */
void player_sync(int track);              /* SYNC: the track unstuck and its phrase started again from its top,
                                            * IN TIME -- the hold ends (reverse, gate, freeze, octaves, retrigs)
                                            * and the phrase plays its row out, restarting on the beat its end
                                            * falls on: the same cell, the chain unbroken. A snap mid-phrase
                                            * would leave the track out of phase with the song row it rejoins */

/* what the screens read (a copy made a half) */
#define F8_SCOPE 128                   /* the mix's scope: a point a block, 128 of them (about the last 186 ms) */
typedef struct {
    uint8_t mode;
    uint8_t song_q;                     /* a queued song's row, waiting for the phrase to end; F8_NONE none */
    uint8_t q_kind, q_track, q_id;      /* what player_queue holds: PM_SONG / CHAIN / PHRASE (PM_STOP: none), its
                                         * track and its row, chain or phrase */
    uint8_t playing[F8_TRACKS];
    uint8_t song_row[F8_TRACKS], chain_pos[F8_TRACKS], step[F8_TRACKS];
    uint8_t chain[F8_TRACKS], phrase[F8_TRACKS];
    uint8_t note[F8_TRACKS];           /* the note sounding, F8_NONE none */
    uint8_t level[F8_TRACKS];
    uint8_t levl[F8_TRACKS], levr[F8_TRACKS];   /* the channels' meters, 0-255 (full scale 0x80) */
    uint8_t table_pos[F8_TRACKS];
    uint8_t groove[F8_TRACKS], groove_row[F8_TRACKS];   /* the groove a track plays (GRV) and its row now */
    uint8_t sc_key[F8_TRACKS], sc_scale[F8_TRACKS];   /* a track's active scale: its SCA, else the song's SCG,
                                                        * else the project's (the note entry snaps against it) */
    uint8_t tick_in_step[F8_TRACKS], step_ticks[F8_TRACKS];   /* where in the step (LIVE REC rounds by it) */
    f8_fx_t last_chd[F8_TRACKS][3];   /* the CHD / ADD columns of the last row each track played a chord from
                                         * (compacted; empty: none yet) -- the keys' chord when the row has none */
    uint8_t chord_lit[16];              /* the notes sounding as a chord's added tones (a bit a note, 0-127) */
    uint8_t tick_frac;                  /* how far into the tick (0-255) */
    uint32_t tick_frames_q8;            /* frames a tick, Q8 */
    uint16_t tempo;
    uint32_t cpu_us;                    /* the last half's time */
    /* the stages of the costliest half since player_cpu_reset (us; they add up to that half's time): the voices,
     * the send effects on core 1, the main EQ, the master stage (DJ filter, limiter, OTT, MIX, meters, scope, the
     * output's hand-off), the rest (the ticks, the view) -- PROJECT's split of the CPU readout */
    uint32_t st_max[5];
    /* the mix (the master meter, the scope) */
    uint8_t mix_l, mix_r;               /* the main output's peak, 0-255 (full scale 0x80; over it, the hump) */
    uint8_t mix_peak;                   /* the peak held: the loudest since it was cleared */
    uint8_t clip;                       /* 1: the output went over full scale since the last read */
    int8_t scope[F8_SCOPE];            /* the mix's waveform: a block's mean sample each, -128 .. 127, the
                                         * oldest first and the newest last (the mixer's scope) */
    uint8_t scope_n;                    /* the entries filled so far (up to F8_SCOPE) */
} player_view_t;
void player_view(player_view_t *v);
void player_cpu_reset(void);            /* the split's maxima, cleared (with plat_cpu's MAX) */
void player_peak_clear(void);           /* the meters' peak: the mixer's, started again */

#ifdef F8_STEMS
/* The Ableton export's (fw/web/stems.js; the emulator's build alone: the FM-1's has none of it). What the player does,
 * told as it does it, each with its tick from the start, and a track on its own: every voice runs in every pass (so
 * what one does to another stays, and a random song's takes are one), and only player_stem's reaches the mix and the
 * sends. It is taken after the EQ, the DJ filter and MIX, which treat each track alike, and before the limiter, OTT
 * and the ceiling, which answer to the whole mix. */
/* ON and AGAIN: the note, its velocity and (from bit 8) its instrument; CHORD: another note of the same tick's ON, from
 * its root; MOVE: the note it is now; CHAIN: the song's row, the chain; WRAP: back at that row; END: no chain there;
 * SOUND: after an ON or an AGAIN of a SAMPLER or a DRUMSYN, once the row's commands are in: the slice (-1, -2: the
 * whole sample, as snd_tap has it), then PIT's byte (what of it the note has not in it yet), FIN's, from bit 16 the
 * velocity and from bit 23 the instrument's number (snd_tap has the instrument as they left it) */
enum { PT_ON, PT_CHORD, PT_AGAIN, PT_MOVE, PT_OFF, PT_CHAIN, PT_WRAP, PT_END, PT_TEMPO, PT_STOP, PT_SOUND };
extern void (*player_tap)(int what, uint32_t tick, int track, int a, int b);
extern void (*player_stem_out)(const int32_t *lr, int n);
extern int player_stem;                 /* the track alone, 0-7; 8: all, taken where one is; -1: all, as ever */
extern uint32_t player_end_tick;        /* the song stops as this tick would play; 0: it does not */
#endif

#endif
