/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The player (player.h): the clock in ticks, the tracks, the commands, the tables, the mix. */
#include <string.h>
#include "player.h"
#include "chord.h"
#include "../snd/voice.h"
#include "../snd/tables.h"
#include "../fx/fx.h"
#include "../store/settings.h"
#include "../plat.h"
#include "../snd/eq.h"

void (*player_out)(const int32_t *lr, int at, int n);
void (*player_usb)(const int32_t *lr, const int16_t *click, int n);

/* a chord sounding on MIDI OUT: the root (the voice's own note) then the extra voices sent out, with the channel
 * they went out on (an instrument's channel may change while they ring: their end has to reach the channel they
 * started on). A track has one; so has the keys' voice (SND_KEYS), which plays while the song does. */
typedef struct { uint8_t note[CHORD_MAX], n, ch; } chord_out_t;
#define TRK_OVR 12                      /* the parameter commands a track holds across notes (the M8's rule, trigger) */

typedef struct {
    uint8_t playing;
    uint8_t song_row, chain_pos, step;
    uint8_t song_top;                   /* the row the track loops back to */
    uint8_t chain, phrase;
    uint8_t inst, vel;                  /* the last instrument and velocity on the track */
    int8_t tsp;                         /* the chain row's transpose */
    uint8_t note;                       /* the note triggered, F8_NONE none */
    uint8_t tick_in_step, step_ticks;
    uint8_t groove, gpos;
    uint8_t grow;                       /* the groove row the step in hand took its ticks from */
    uint16_t loops;                     /* phrase loops (NTH) */
    uint32_t seed;
    /* commands */
    uint8_t arp_on, arp_x, arp_y, arp_i;
    uint8_t pend_on, pend_ticks; f8_step_t pend;
    uint8_t kill_on, kill_ticks, off_on, off_ticks;
    uint8_t ret_period, ret_count, ret_x, ret_single;
    uint8_t psl; int32_t glide_from_q8, glide_left;
    int8_t pbn; int32_t bend_q8;
    uint8_t vib_speed, vib_depth; uint32_t vib_ph;
    int8_t pit; int32_t fine_q8;
    /* the instrument's parameters as the phrase's commands left them (REV, CUT, PAN ...: snd_param's), held for a
     * note with no instrument number -- the M8's rule: a row with one retriggers the instrument and every parameter
     * goes back to the instrument's; a row without one keeps what the commands set (trigger, inst_trig) */
    uint8_t ovr_n, ovr_cmd[TRK_OVR], ovr_val[TRK_OVR];
    uint8_t inst_trig;                  /* the note in hand comes with an instrument number (play_step sets it) */
    uint8_t hop_on, hop_row;
    int8_t sng_on; int8_t sng_rows;
    uint8_t rep_on[3], rep_cmd[3], rep_val[3], rep_inc[3];
    uint8_t last_cmd[3], last_val[3];
    uint8_t last_any_cmd, last_any_val;  /* the command this track last ran, whichever column (RND rolls it) */
    uint8_t rto_on[3], rto_val[3];      /* RTO: the value the column's REP stops at (0: none set) */
    uint8_t rmx_on, rmx_row;            /* RMX: a playhead move this track was told to make (at its next step) */
    uint8_t arc_mode, arc_ticks, arc_tick;   /* ARC: the ARP's mode (direction and octaves) and its rate */
    uint8_t sca_on, sca_key, sca_scale;      /* SCA: the track's scale and key (else the song's SCG, else the
                                              * project's: sc_active) -- runtime, like GRV */
    uint8_t rot;                           /* ROT: the track's live rotation (00-0F: the row its phrase starts
                                              * at; F8_NONE: the phrase's own). Performance state, like the
                                              * transpose: it stands across stops, changed only by a command
                                              * or a snapshot's recall */
    int8_t perf_oct;                       /* performance mode: the held octave shift (-24, +24; 0: none),
                                              * added in track_pitch -- live on the sounding note */
    uint8_t perf_rt, perf_rt_held;         /* the retrig sounding (PERF_RT*, 0 none) and the keys still held
                                              * (a bit each, PERF_RT32..): a release picks the next held */
    uint8_t rt_acc;                        /* ticks since the last retrigger */
    uint8_t rt_row;                        /* the row the cursor was on when the retrig key went down: the slice
                                              * re-triggers from there (in rt_phrase, under rt_tsp) while the
                                              * cursor itself runs on, silent, underneath */
    uint8_t rt_phrase; int8_t rt_tsp;      /* the slice's phrase and the chain's transpose for it */
    uint8_t rt_srow, rt_stick;             /* the slice's own playhead: its row and the ticks it has played */
    uint8_t rt_wait;                       /* the retrig held on a row with no note: armed, not sounding -- the
                                              * cursor plays on, heard, and the first row with a note it reaches
                                              * starts the slice (a press needs no aim at the note) */
    uint8_t rv_row, rv_phrase; int8_t rv_tsp;   /* REVERSE's own playhead: its row, and the phrase and the transpose
                                              * it was pressed under (the cursor runs forward, silent, beside it) */
    int8_t perf_dir;                       /* performance mode: -1 while REVERSE is held -- the rows go back */
    uint8_t perf_mute, perf_gate;          /* MUTE: held, the track is silent, its cursor runs on. GATE: the row's note
                                              * struck again at a short rate with a hard cut -- the stutter */
    uint8_t sync_req;                      /* SYNC asked: at the phrase's end it starts again from its top, in
                                              * time -- the same cell, the chain unbroken (a queued restart) */
    chord_out_t co;                     /* the chord sounding (empty: not a MIDI OUT track sounding a chord) */
    f8_fx_t last_chd[3];               /* the CHD / ADD / CRD columns of the last row that played a chord
                                         * (compacted, the track's CRD among them; kept past plain notes and
                                         * stops): the keys' chord when the cursor's row has none */
    uint8_t crd;                        /* CRD: the bank chord on the track's notes (F8_NONE none) -- runtime,
                                         * like SCA, until the next CRD or the track's start */
    /* the table */
    uint8_t table, tpos, ttic, tcount, thop_left, tbl_vel;
    uint8_t tbl_now;                    /* a phrase's TBL: the new table's first row at the end of the step */
    int8_t tbl_tsp;
    /* the aux table TBX runs alongside the instrument's (its own position, rate and transpose) */
    uint8_t aux, aux_pos, aux_tic, aux_cnt, aux_now;
    int8_t aux_tsp;
    uint8_t mute;
    uint8_t row_only;                   /* player_play_row's: this one row, then its note released */
} track_t;

static track_t tr[F8_TRACKS];
static uint8_t mode, solo = F8_NONE;
static uint8_t scg_on, scg_key, scg_scale;   /* SCG: the song's scale and key (SCA per track sits over it;
                                              * stop_all clears it) */
static uint8_t row_t = F8_NONE;       /* the track player_play_row is sounding a row on (the transport stopped) */
/* player_queue (the first of the M8's Live Mode): what starts when the next phrase ends, on whichever playing
 * track ends one first -- q_kind PM_SONG (q_id: the row), PM_CHAIN or PM_PHRASE (q_id: it, on track q_t); PM_STOP:
 * nothing queued. q_fire: that track's phrase just ended this tick */
static uint8_t q_kind = PM_STOP, q_t, q_id, q_fire;
static uint32_t tick_frames_q8;         /* a tick's frames, Q8 */
static int32_t tick_acc_q8;             /* frames until the next tick, Q8 */
static uint32_t rng = 0x1234567u;
static player_view_t view;

#define meter_map(a) snd_meter_map(a)   /* (voice.h: the meters' scale, by the ear) */
/* ---- the master's stage (the M8's mixer and its Limiter & Mix Scope view: the DJ filter, the limiter, OTT) ----
 * The DJ filter: DJF is the cutoff, 80 off; TYPE says what each half is (LP/HP: a low-pass below 80, a high-pass
 * above; LP/BS and BS/HP: one of the halves a band-stop instead), RES its resonance. One state-variable filter a
 * channel, the trapezoidal kind (Zavalishin's / Simper's "zero-delay feedback" SVF): stable at any cutoff and
 * resonance, and its coefficients may change every block without a click. Each half sweeps 20 Hz .. 20 kHz on
 * a log scale (DJ_G), so both ends of the knob are near 80 open: the low-pass at 7F is at 20 kHz, the high-pass
 * at 81 at 21 Hz, a band-stop's notch at the end of the range where nothing is heard.
 * (It was a Chamberlin filter whose cutoff constants were a hundred times too small, 2026-11-25: the low-pass cut
 * everything 24-50 dB at any setting and the high-pass did nothing. vol_test now measures the response.)
 * The limiter: above its amount's level the mix is pressed toward that level, from a peak envelope that follows
 * the louder channel with ATK's attack and REL's release; REL 00 is AUTO, longer the harder it presses. */
static const int32_t DJ_G[128] = {      /* tan(pi fc / 44100), Q16, fc = 20 Hz x 1000^(i/127) */
    93, 99, 104, 110, 116, 123, 129, 137, 144, 152,
    161, 170, 179, 189, 200, 211, 223, 235, 249, 262,
    277, 293, 309, 326, 344, 364, 384, 406, 428, 452,
    477, 504, 532, 562, 593, 627, 662, 699, 738, 779,
    822, 868, 917, 968, 1022, 1080, 1140, 1204, 1271, 1342,
    1417, 1496, 1580, 1668, 1762, 1860, 1964, 2074, 2190, 2313,
    2442, 2579, 2723, 2875, 3036, 3206, 3386, 3575, 3776, 3987,
    4211, 4447, 4696, 4960, 5238, 5532, 5843, 6172, 6519, 6886,
    7274, 7684, 8118, 8577, 9062, 9575, 10119, 10694, 11304, 11949,
    12633, 13358, 14127, 14943, 15809, 16730, 17709, 18750, 19860, 21043,
    22305, 23655, 25099, 26648, 28312, 30102, 32034, 34124, 36392, 38861,
    41560, 44523, 47793, 51424, 55482, 60055, 65255, 71233, 78197, 86437,
    96375, 108650, 124272, 144953, 173823, 217317, 291069, 445566,
};
static int32_t dj_s1[2], dj_s2[2];      /* the filter's two integrators' state, a channel (the input's scale << 4) */
static int32_t lim_env;                 /* the limiter's peak envelope, Q8 of the sample scale */

static inline int32_t clamp_s(int32_t v) { return v > (1 << 27) ? (1 << 27) : v < -(1 << 27) ? -(1 << 27) : v; }

static void dj_filter(int32_t *b)
{
    int32_t djf = prj.djf;
    if (djf == 0x80) { dj_s1[0] = dj_s1[1] = dj_s2[0] = dj_s2[1] = 0; return; }   /* (off: it starts clean) */
    int hi = djf > 0x80, type = prj.dj_type < DJT_COUNT ? prj.dj_type : DJT_LPHP;
    /* what this half is: 0 low-pass, 1 high-pass, 2 band-stop */
    int kind = hi ? (type == DJT_LPBS ? 2 : 1) : (type == DJT_BSHP ? 2 : 0);
    int32_t g = DJ_G[hi ? djf - 0x80 : djf];
    /* RES: the damping k from 2 (no peak, Q 0.5) at 00 to 0.06 (a sharp one) at FF, Q16 */
    int32_t k = 131072 - (int32_t)prj.dj_res * 498;
    /* 1 / (1 + g (g + k)), Q16. A 32-bit divide (the device's 64-bit one is a bit at a time): den is at most
     * about 3.9e6, at g's top (445,566) and k's (131,072) */
    uint32_t den = 65536u + (uint32_t)(((int64_t)g * (g + k)) >> 16);
    int32_t a1 = (int32_t)(0xFFFFFFFFu / den);
    int32_t a2 = (int32_t)(((int64_t)g * a1) >> 16), a3 = (int32_t)(((int64_t)g * a2) >> 16);
    for (int i = 0; i < SND_BLOCK * 2; i++) {
        int ch = i & 1;
        int32_t x = b[i] * 16, s1 = dj_s1[ch], s2 = dj_s2[ch];
        int32_t v3 = x - s2;
        int32_t v1 = (int32_t)(((int64_t)a1 * s1 + (int64_t)a2 * v3) >> 16);         /* band-pass */
        int32_t v2 = s2 + (int32_t)(((int64_t)a2 * s1 + (int64_t)a3 * v3) >> 16);    /* low-pass */
        dj_s1[ch] = clamp_s(2 * v1 - s1);
        dj_s2[ch] = clamp_s(2 * v2 - s2);
        int32_t kb = (int32_t)(((int64_t)k * v1) >> 16);
        int32_t y = kind == 0 ? v2 : kind == 1 ? x - kb - v2 : x - kb;   /* (the band-stop: low + high) */
        b[i] = clamp_s(y) >> 4;
    }
}

static void limiter(int32_t *b)
{
    int32_t lim = prj.lim;
    if (!lim) { lim_env = 0; return; }
    /* the level it holds the mix under (00 off, 01 the hardest, FF the softest: about -12 dBFS .. full scale) */
    int32_t ceil = 8192 + lim * 64;
    /* ATK: 0-100 ms; the envelope sees both channels, 88,200 readings a second. Q16, the share of the way an
     * envelope goes a reading (00: all of it, so a peak is caught where it lands) */
    int32_t ca = (int32_t)(65536 / (1 + (int32_t)prj.lim_atk * 346 / 10));
    /* REL: 4-1000 ms (01-FF); 00 AUTO, 100 ms pressing lightly to 900 ms pressing at twice the level or more.
     * Q24: the share it falls a reading (a second's release is under one Q16 count) */
    int32_t ms;
    if (prj.lim_rel) ms = 4 + ((int32_t)prj.lim_rel - 1) * 996 / 254;
    else {
        int32_t over = (lim_env >> 8) - ceil, p = over <= 0 ? 0 : over >= ceil ? 256 : over * 256 / ceil;
        ms = 100 + p * 800 / 256;
    }
    int32_t cr = (int32_t)((1 << 24) / (ms * 88));
    const uint32_t cq = (uint32_t)ceil << 16;                   /* (at most 24,512 << 16: 32 bits) */
    for (int i = 0; i < SND_BLOCK * 2; i++) {
        int32_t x = b[i], a = (x < 0 ? -x : x) << 8;
        if (a > lim_env) lim_env += (int32_t)(((int64_t)(a - lim_env) * ca) >> 16);
        else lim_env -= (int32_t)(((int64_t)lim_env * cr) >> 24);
        if ((lim_env >> 8) > ceil) {
            int32_t g = (int32_t)(cq / (uint32_t)(lim_env >> 8));  /* (Q16; a 32-bit divide) */
            b[i] = (int32_t)(((int64_t)x * g) >> 16);
        }
    }
}

static void master_stage(int32_t *b)
{
    dj_filter(b);
    limiter(b);
}
void player_master_block(int32_t *b) { master_stage(b); }

/* SOFT CLIP: a cubic, x - 4/27 x^3 on the full scale, so a small signal passes at unity and the curve meets full
 * scale flat at 1.5 times it (its knee is the whole range: a gentle saturation that MIX, turned up, pushes into) */
static inline int32_t soft_clip(int32_t x)
{
    if (x >= 49152) return 32767;
    if (x <= -49152) return -32768;
    int64_t x3 = ((int64_t)x * x >> 15) * x >> 15;              /* (x^3 on the full scale, Q15) */
    int32_t y = x - (int32_t)(x3 * 4 / 27);
    return y > 32767 ? 32767 : y < -32768 ? -32768 : y;
}

/* OTT's parallel path: the mix split in two bands at a one-pole crossover, each compressed on its own (a soft
 * knee above -18 dBFS, 3:1, so what is loud is pressed down) and lifted back up, so mixed in under the dry signal it
 * thickens what is quiet and tames what is loud. TIME scales the envelopes (10 % .. 1000 %), COLOR moves the
 * crossover (about 50 Hz .. 1.2 kHz) and tilts the bands' gains toward the bass (below 80) or the treble (above).
 * (It was one band, its envelopes fixed: TIME 80 and COLOR 80 are those envelopes, now on two bands.) */
static int32_t ott_lp[2];               /* the crossover's low band, a channel */
static int32_t ott_env[2];              /* the bands' envelopes (low, high), Q8 of the sample scale */
static const uint16_t OTT_TIME_Q8[17] = { 26, 34, 46, 61, 81, 108, 144, 192, 256, 341, 455, 607, 810, 1080, 1440,
                                          1920, 2560 };   /* 10^((v - 128) / 128), Q8, v = 0, 16 .. 256 */
static inline int32_t ott_band(int32_t x, int32_t *env, int32_t ca, int32_t cr)
{
    int32_t a = (x < 0 ? -x : x) << 8;
    if (a > *env) *env += (int32_t)(((int64_t)(a - *env) * ca) >> 16);
    else *env -= (int32_t)(((int64_t)*env * cr) >> 16);
    int32_t e = *env >> 8;
    const int32_t knee = 4096;          /* (-18 dBFS) */
    if (e <= knee) return x * 2;        /* (under the knee: the parallel path's gain makes it up) */
    uint32_t g = ((uint32_t)(knee + ((e - knee) >> 2)) << 12) / (uint32_t)e;   /* (3:1 above the knee; Q12, 32 bits) */
    return (int32_t)(((int64_t)x * g) >> 12) * 2;
}
static struct { int32_t ca, cr, ax, glo, ghi; } ott_k;   /* a block's: attack, release (Q16), crossover (Q16), gains (Q8) */
static void ott_block(void)
{
    int t = prj.ott_time, i = t >> 4;
    int32_t m = OTT_TIME_Q8[i] + ((OTT_TIME_Q8[i + 1] - OTT_TIME_Q8[i]) * (t & 15)) / 16;   /* Q8 */
    ott_k.ca = (int32_t)((16384u * 256u) / (uint32_t)m); if (ott_k.ca > 65536) ott_k.ca = 65536;
    ott_k.cr = (int32_t)((64u * 256u) / (uint32_t)m); if (ott_k.cr < 1) ott_k.cr = 1;
    int c = prj.ott_color;
    int idx = 87 + (c - 0x80) / 2;      /* (CUTOFF's curve: 87 is about 200 Hz) */
    ott_k.ax = CUTOFF_F[idx < 0 ? 0 : idx > 255 ? 255 : idx] * 2;
    ott_k.glo = 256 + (0x80 - c); ott_k.ghi = 256 + (c - 0x80);   /* (+-50 %: a full tilt clipped at FF) */
}
static inline int32_t ott_wet(int32_t x, int ch)
{
    int32_t lo = ott_lp[ch] += (int32_t)(((int64_t)(x - ott_lp[ch]) * ott_k.ax) >> 16);
    int32_t hi = x - lo;
    return (ott_band(lo, &ott_env[0], ott_k.ca, ott_k.cr) * ott_k.glo + ott_band(hi, &ott_env[1], ott_k.ca, ott_k.cr) * ott_k.ghi) >> 8;
}

static int32_t mix[PLAT_HALF * 2];

/* requests from the main loop */
enum { RQ_NONE, RQ_SONG, RQ_CHAIN, RQ_PHRASE, RQ_STOP, RQ_PAUSE, RQ_CONT, RQ_ROW, RQ_QUEUE };
static volatile uint8_t rq, rq_a, rq_b;
static volatile uint8_t rq_row, rq_inst, rq_vel;   /* RQ_ROW's: the row, and the instrument and velocity it inherits */
static volatile uint8_t prev_on, prev_inst, prev_note, prev_track, prev_seq;
static volatile uint8_t prev_vel = F8_VEL_DEFAULT;   /* a preview note's velocity (the settings') */
static f8_inst_t aud_buf[2];           /* player_audition's instrument: two, so a new one is copied while the last
                                         * may still be read */
static volatile uint8_t aud_k, prev_aud;   /* the one to play; 1: the keys play it (not prj's) */
static uint8_t prev_seen;
/* The keys' chord (player_keys_chord): which track the keys play for, and the CHD / ADD columns they add to a
 * root -- the cursor's row's, else the track's last, in KEYS: CHORD (ui.c decides). Two, as aud_buf: the main
 * loop fills the one not being read, then flips kc_k. A track F8_NONE: the keys play single notes. */
typedef struct { f8_fx_t fx[3]; uint8_t track; } keys_chord_t;
static keys_chord_t kc_buf[2] = { { .track = F8_NONE }, { .track = F8_NONE } };
static volatile uint8_t kc_k;
static volatile uint8_t keys_vt = F8_NONE;   /* the cursor's track (player_keys_chord): the fader the keys' voice takes */
static chord_out_t keys_co;             /* the chord the keys' voice (SND_KEYS) is sounding, while the song plays */
/* the keys' chord as offsets for track t (1: none, or the keys are not on t) */
static int keys_steps(int t, int8_t *steps, int *crd)   /* crd: 1 when a bank chord (CRD) is among them */
{
    const keys_chord_t *c = &kc_buf[kc_k];
    *crd = 0;
    if (c->track != t) { steps[0] = 0; return 1; }
    for (int k = 0; k < 3; k++) *crd |= c->fx[k].cmd == FX_CRD && c->fx[k].val < F8_CHORDS;
    return chord_steps(c->fx, steps);
}

/* ---- MIDI IN: the incoming clock (app.c's poll feeds it, the audio context reads it) ----
 * The main loop writes several fields, the audio context reads them a block at a time, and the audio context is
 * an interrupt on the same core -- so it can preempt a write. A seqlock: the writer makes seq odd, writes, makes
 * it even; the reader takes the values only if seq did not change and is even. This is F8 Tracker's handoff
 * (fw/core/play/player.c's player_ext_clock), and its clock lock is what the correction below ports. */
static volatile struct { uint32_t seq, n, at_ms, per_us; } ext;
static volatile uint8_t ext_on;         /* 1: the song follows the outside clock */
static uint32_t ext_tick_q8;            /* a tick at the clock's tempo, Q8 (the last whole read) */
static uint32_t play_tick_n;            /* ticks since the transport started: the player's own place */
static uint8_t tick_start;              /* the next tick is the start's own: the clock and the metronome have it, the rows
                                         * began with it. (They were moved on by it, so the first row was a tick short, and
                                         * every beat after it a tick before the metronome's and the clock's) */
static volatile uint8_t spos_on, spos_row;   /* a song position just in (player_song_pos), and its row */
static int cue_row = -1;                /* the one RQ_CONT starts at: it came with the song stopped */
static uint8_t pm_back;                 /* what RQ_PAUSE stopped: the mode RQ_CONT goes back to */

void player_ext_sync(int on)
{
    ext_on = (uint8_t)(on != 0);
    if (!on) { ext.seq = 0; ext.n = 0; ext.per_us = 0; ext_tick_q8 = 0; }
}
/* the incoming clock, counted since START or CONTINUE, its arrival, and the time between the last two */
void player_ext_clock(uint32_t n, uint32_t at_ms, uint32_t per_us)
{
    uint32_t s = ext.seq;
    ext.seq = s + 1;                    /* odd: part-written */
    ext.n = n; ext.at_ms = at_ms; ext.per_us = per_us;
    ext.seq = s + 2;                    /* even: whole */
}

static int32_t ext_tick_step(void);     /* (the lock: below, with the rest of the clock) */
/* the sound module's bookkeeping (see midi_note): which MIDI note a track is sounding, and its place in POLY's
 * pick. F8_NONE is "no note" -- a zeroed array would read as a held note 0. */
static uint8_t midi_hold[F8_TRACKS];
static uint8_t midi_age[F8_TRACKS];
static uint8_t midi_seq;

static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

/* a value the randomisers move: lo down to hi up (the M8's RND/RNL take the two as nibbles, 0 none to F wide,
 * so fn RND reads X as the down range and Y as the up one). Clamped to the byte it came from. */
static uint8_t rnd_around(int v, int lo, int hi)
{
    int span = lo + hi + 1;
    int w = (int)(rnd() % (unsigned)span) - lo;
    int r = v + w;
    if (r < 0) r = 0;
    if (r > 255) r = 255;
    return (uint8_t)r;
}

#ifdef F8_STEMS
void (*player_tap)(int what, uint32_t tick, int track, int a, int b);
void (*player_stem_out)(const int32_t *lr, int n);
int player_stem = -1;
uint32_t player_end_tick;
static uint8_t tap_on[F8_TRACKS], tap_note[F8_TRACKS], tap_new[F8_TRACKS];   /* the track's note is out; the note it is on; struck in this tick */
static int8_t tap_pit[F8_TRACKS];       /* the PIT that is in that note already (one kept from an earlier step) */
#define TAP(what, t, a, b) do { if (player_tap) player_tap(what, play_tick_n, t, a, b); } while (0)
static void tap_off(int t) { if (tap_on[t]) { tap_on[t] = 0; TAP(PT_OFF, t, 0, 0); } }
#else
#define TAP(what, t, a, b) ((void)0)
#define tap_off(t) ((void)0)
#endif

static void set_tempo(int bpm)
{
    if (bpm < 20) bpm = 20;
    if (bpm > 400) bpm = 400;
    prj.tempo = (uint16_t)bpm;
    TAP(PT_TEMPO, 0, bpm, 0);
    tick_frames_q8 = (uint32_t)(((uint64_t)PLAT_RATE * 60 * 256) / ((uint32_t)bpm * F8_PPQ));
    snd_tick_frames(tick_frames_q8);
    fx_tempo(tick_frames_q8);       /* the delay's TIME is beats, so its frames move with the tempo */
}

void player_init(void)
{
    memset(tr, 0, sizeof tr);
    for (int t = 0; t < F8_TRACKS; t++) {
        tr[t].note = F8_NONE; tr[t].vel = F8_VEL_DEFAULT; tr[t].inst = 0;
        tr[t].crd = F8_NONE;           /* (0 is a chord: bank chord 00) */
        tr[t].rot = F8_NONE;           /* (0 is a rotation: no rotation is F8_NONE) */
    }
    /* MIDI IN's bookkeeping: F8_NONE is "no note", and a plain zero would read as a held note 0 -- the first
     * LEGATO note would then not retrigger, and a note off for 0 would release a track that never played */
    memset(midi_hold, F8_NONE, sizeof midi_hold);
    memset(midi_age, 0, sizeof midi_age);
    spos_on = 0; cue_row = -1;
    mode = PM_STOP;
    set_tempo(prj.tempo ? prj.tempo : 120);
    tick_acc_q8 = 0;
}

/* ---- the chords a track sounds (seq/chord.h) ----
 * CHD XY and ADD XX add voices to the step's own note. MIDI OUT is the only instrument that sounds more than one
 * note at a time -- every engine beside it is one voice a track -- so the extra voices are sent out here as
 * their own messages, and what is out is kept in the track: the root (which the voice itself holds and ends)
 * then the voices sent, on the channel they went out on.
 *
 * Every way a note ends goes through track_note_off or track_note_kill below, which is what keeps a chord from
 * leaving a voice ringing after its track stopped -- the one fault the M8 had to be bug-fixed for. */
static void co_silence(chord_out_t *co)
{
    for (int i = 1; i < co->n; i++)           /* (from 1: the root is the voice's own note, its end is snd_note_off's) */
        snd_midi_send(0x80 | co->ch, co->note[i], 0);
    co->n = 0;
}
static void chord_silence(int t) { co_silence(&tr[t].co); }

static void track_note_off(int t)  { tap_off(t); chord_silence(t); snd_note_off(t); }
static void track_note_kill(int t) { tap_off(t); chord_silence(t); snd_kill(t); }

/* ---- the tracks ---- */
static void track_silence(int t)
{
    track_note_kill(t);
    tr[t].note = F8_NONE;
    tr[t].arp_on = 0; tr[t].pend_on = 0; tr[t].kill_on = tr[t].off_on = 0; tr[t].ret_period = tr[t].ret_single = 0;
    tr[t].vib_depth = 0; tr[t].pbn = 0; tr[t].bend_q8 = 0; tr[t].glide_left = 0;
    tr[t].rmx_on = 0; tr[t].aux = 0; tr[t].aux_tic = 0; tr[t].aux_cnt = 0; tr[t].aux_tsp = 0;
    tr[t].ovr_n = 0; tr[t].pit = 0; tr[t].fine_q8 = 0;   /* (a start is the instrument's own again) */
    midi_hold[t] = F8_NONE;            /* (the sequencer took the track back: nothing of MIDI's is sounding) */
}

static int step_ticks_of(track_t *s)
{
    const f8_groove_t *g = &prj.grooves[s->groove < F8_GROOVES ? s->groove : 0];
    int any = 0;                        /* (a groove of zeros has no step to give: the default, not a step of nothing) */
    for (int i = 0; i < F8_STEPS && g->t[i] != F8_NONE; i++) if (g->t[i]) { any = 1; break; }
    if (!any) return 6;
    for (;;) {
        if (s->gpos >= F8_STEPS || g->t[s->gpos] == F8_NONE) s->gpos = 0;
        int v = g->t[s->gpos];
        if (v == F8_NONE) return 6;
        s->grow = s->gpos;
        s->gpos++;
        if (v) return v;
        return 0;                       /* a 0 skips the step: the caller advances again */
    }
}

/* the arpeggio's offset for the note it is on. ARC picks the shape: its low digit the direction (0 up,
 * 1 down, 2 up and down) and its high one whole octaves on top. F8 Tracker's reading of ARC's X -- the M8 does not
 * publish the table -- and a note a tick until ARC says otherwise. */
static int32_t arp_offset(const track_t *s)
{
    if (!s->arp_on) return 0;
    int dir = s->arc_mode % 3, oct = s->arc_mode / 3;
    int32_t o;
    switch (dir) {
    case 1: o = s->arp_i == 1 ? -(int32_t)s->arp_x : s->arp_i == 2 ? -(int32_t)s->arp_y : 0; break;
    case 2: o = s->arp_i == 0 ? s->arp_x : s->arp_i == 2 ? -(int32_t)s->arp_x : 0; break;
    default: o = s->arp_i == 1 ? s->arp_x : s->arp_i == 2 ? s->arp_y : 0; break;
    }
    return o + (int32_t)oct * 12;
}

/* a track's active scale and key: its SCA, else the song's SCG, else the project's (p. 28: the key is global,
 * overridable per track by SCA; 00 the chromatic is the project's default scale) */
static void sc_active(int t, uint8_t *key, uint8_t *scale)
{
    track_t *s = &tr[t];
    if (s->sca_on) { *key = s->sca_key; *scale = s->sca_scale; }
    else if (scg_on) { *key = scg_key; *scale = scg_scale; }
    else { *key = prj.key; *scale = prj.scale; }
}

/* The track's pitch (the M8's scales, the plan's choice A): the written note plus the offsets the scale
 * governs -- the chain's transpose and the project's (the TRANSP gate's own), the table's, the aux table's,
 * ARP's and PIT's -- summed to o. With o 0 and TRANSP on, the written note is not moved, only detuned: it
 * plays where it was written, with its own interval's detune (the M8's behavior: the scale quantizes what
 * is written, not just what is added). With o != 0 and TRANSP on, the sum snaps to the active scale and the
 * matched interval's detune comes out with it (in centi-semitones). TRANSP off: no scale, no detune, no
 * transpose. `trigger` takes the whole note (MIDI OUT sends whole notes, and the keys' LEDs and the view read
 * it); `apply_pitch` the full value, the detune in. Bend, fine, vibrato and glide stay continuous, added on
 * in apply_pitch. */
static int track_pitch(int t, int *det)
{
    track_t *s = &tr[t];
    const f8_inst_t *in = &prj.insts[s->inst];
    *det = 0;
    int o = (int)s->tbl_tsp + (int)s->aux_tsp + (int)arp_offset(s) + (int)s->pit
          + (in->transp ? (int)s->tsp + prj.transpose : 0)
          + (int)s->perf_oct;              /* (the held octave, performance mode: a held shift, live) */
    if (in->transp && o != 0) {
        uint8_t key, scale;
        int n, d;
        sc_active(t, &key, &scale);
        scale_note((int)s->note + o, key, &prj.scales[scale], &n, &d);
        *det = d;
        return n;
    } else if (in->transp && o == 0) {
        /* written notes (no offsets added): the note stays as written, but its own interval's detune
         * applies (the M8 quantizes written notes to the scale, not only the offsets). CHROMATIC's
         * detunes are all 0: a default song is untouched. */
        uint8_t key, scale;
        sc_active(t, &key, &scale);
        int r = floormod((int)s->note - key, 12);
        if (r < 0) r += 12;
        *det = prj.scales[scale].en[r] ? prj.scales[scale].det[r] : 0;
        return (int)s->note;
    }
    return (int)s->note + o;
}

static void apply_pitch(int t)
{
    track_t *s = &tr[t];
    if (s->note == F8_NONE) return;
    int det;
    int32_t p = (int32_t)track_pitch(t, &det) * 256 + s->fine_q8 + s->bend_q8;
    p += (int32_t)det * 256 / 100;   /* the interval's detune (centi-semitones), the fraction */
    if (s->vib_depth) {
        int32_t sv = (int32_t)(s->vib_ph >> 22);       /* 0..1023 */
        p += (snd_sin_tab()[sv] * s->vib_depth * 8) >> 15;   /* depth F: ~ +-0.5 semitone */
    }
    if (s->glide_left > 0 && s->psl > 0) {      /* (a PSL 00 mid-glide leaves glide_left running: no divide by it) */
        int gl = s->glide_left > s->psl ? s->psl : s->glide_left;
        p = s->glide_from_q8 + (p - s->glide_from_q8) * (s->psl - gl) / s->psl;
    }
    snd_pitch(t, p);
}

static void exec_cmd(int t, int cmd, int val, int in_table);

static void table_row(int t)
{
    track_t *s = &tr[t];
    const f8_tstep_t *r = &prj.tables[s->table].s[s->tpos & 15];
    s->tbl_tsp = (int8_t)r->n;
    if (r->vel != F8_NONE) { s->tbl_vel = r->vel; snd_vol(t, s->vel, s->tbl_vel); }
    for (int k = 0; k < 3; k++)
        if (r->fx[k].cmd) exec_cmd(t, r->fx[k].cmd, r->fx[k].val, 1);
    apply_pitch(t);
}

static void table_advance(int t)
{
    track_t *s = &tr[t];
    s->tpos = (uint8_t)((s->tpos + 1) & 15);
    table_row(t);
}

/* the aux table TBX runs: the row's commands only, and its transpose through its own field, so it cannot
 * disturb the instrument table's row (a table's velocity is the instrument's to set, so it is not applied). */
static void aux_row(int t)
{
    track_t *s = &tr[t];
    const f8_tstep_t *r = &prj.tables[s->aux].s[s->aux_pos & 15];
    s->aux_tsp = (int8_t)r->n;
    for (int k = 0; k < 3; k++)
        if (r->fx[k].cmd) exec_cmd(t, r->fx[k].cmd, r->fx[k].val, 1);
    apply_pitch(t);
}

static void aux_advance(int t)
{
    track_t *s = &tr[t];
    s->aux_pos = (uint8_t)((s->aux_pos + 1) & 15);
    aux_row(t);
}

/* every semitone on, nothing detuned: what the offsets count in when the instrument's TRANSP is off, as every
 * other scale use is gated by it. (The project's chromatic slot is the user's to edit, so it cannot stand for
 * "no scale" here.) */
static const f8_scale_t SCALE_PLAIN = { { 0 }, { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 }, { 0 } };

/* the chord's extra voices, out as their own notes and kept so whatever ends the note ends them with it. A tone
 * already sounding is not sent twice: a note-on on a note already held opens a second one on some receivers and
 * a single note-off cannot end both, which is how a stuck note is made. */
/* MIDI OUT's chord, as HYPERSYN's (hyper_chord_on): counted in its SCALE (MP_SCALE: a song scale, or the track's)
 * from `shape` -- the note its shape is the written note's, or the one sounding (hyper_root) -- and moved whole to
 * `root`, the note sounding. So a phrase plays the same chords on either instrument. (It counted in the track's
 * scale from the note sounding: a CHROMATIC song's CRD 00 was C D E here and C E G on HYPERSYN, and a transpose
 * re-voiced it.) */
static void chord_play(chord_out_t *co, int t, const f8_inst_t *in, int root, int shape, const int8_t *steps, int n, int vel)
{
    uint8_t note[CHORD_MAX];
    uint8_t key, scale;
    if (t < F8_TRACKS) sc_active(t, &key, &scale);
    else { key = prj.key; scale = prj.scale; }
    if (in->p[MP_SCALE] >= 1 && in->p[MP_SCALE] <= HP_SCALE_SLOTS) scale = (uint8_t)(in->p[MP_SCALE] - 1);
    int got = chord_tones(shape, steps, n, key, in->transp ? &prj.scales[scale] : &SCALE_PLAIN,
                          note, NULL);
    for (int i = 0; i < got; i++) {     /* (moved whole: the shape's notes, at the root sounding) */
        int x = note[i] + (root - shape);
        note[i] = (uint8_t)(x < 0 ? 0 : x > 127 ? 127 : x);
    }
    int ch = (in->p[MP_CHAN] - 1) & 15;       /* (the instrument's channel, exactly as the voice takes it: voice.c) */
    int v = vel < 1 ? 1 : vel > 127 ? 127 : vel;
    co->note[0] = (uint8_t)root;
    co->ch = (uint8_t)ch;
    co->n = 1;
    for (int i = 1; i < got; i++) {
        int seen = 0;
        for (int k = 0; k < co->n; k++) if (co->note[k] == note[i]) { seen = 1; break; }
        if (seen) continue;                   /* (a chord's third and fifth can be the same tone: an offset of 0,
                                               * two columns agreeing, a scale that steps onto the root again) */
        co->note[co->n++] = note[i];
        if (t < F8_TRACKS && co == &tr[t].co) TAP(PT_CHORD, t, note[i] - root, v);
        snd_midi_send(0x90 | ch, note[i], v);
    }
}

/* the extra voices again (the root is the voice's own to restrike): the end and the start, as snd_retrig does
 * its one note, so a receiver is never told the same note is on twice */
static void chord_retrig(int t, int vel)
{
    chord_out_t *co = &tr[t].co;
    if (co->n < 2) return;
    int v = vel < 1 ? 1 : vel > 127 ? 127 : vel;
    for (int i = 1; i < co->n; i++) {
        snd_midi_send(0x80 | co->ch, co->note[i], 0);
        snd_midi_send(0x90 | co->ch, co->note[i], v);
    }
}

/* HYPERSYN's chord (PLAN.md's decisions 1-3), handed to voice vi after its snd_note_on: the root, the steps the
 * caller read (the row's or the keys' CHD / ADD / CRD columns), and -- when no bank chord (CRD) was among them --
 * the instrument's own CHORD's: a Hypersynth always plays a chord. Counted in the track's scale (or HP_SCALE's
 * slot) under the TRANSP gate, as MIDI OUT's; each tone with its interval's detune, so a scale's microtuning
 * reaches every voice; a tone already in it not doubled. t: the track whose scale counts (F8_NONE: the
 * project's). */
static void hyper_chord_on(int vi, int t, const f8_inst_t *in, int root, const int8_t *steps, int n, int crd)
{
    int8_t st[CHORD_MAX];
    int m = 0;
    for (; steps && m < n && m < CHORD_MAX; m++) st[m] = steps[m];
    if (!m) st[m++] = 0;
    if (!crd) {
        const int8_t *bank = prj.chords[in->p[HP_CHORD] % F8_CHORDS];
        for (int i = 0; i < F8_CHORD_N && m < CHORD_MAX; i++) if (bank[i] != F8_CHORD_OFF) st[m++] = bank[i];
    }
    uint8_t key, scale;
    if (t < F8_TRACKS) sc_active(t, &key, &scale);
    else { key = prj.key; scale = prj.scale; }
    if (in->p[HP_SCALE] >= 1 && in->p[HP_SCALE] <= HP_SCALE_SLOTS) scale = (uint8_t)(in->p[HP_SCALE] - 1);   /* (01-10 the song's 16; 00: the
                                                         * track's) */
    uint8_t note[CHORD_MAX];
    int16_t det[CHORD_MAX];
    int got = chord_tones(root, st, m, key, in->transp ? &prj.scales[scale] : &SCALE_PLAIN, note, det);
    int16_t d[CHORD_MAX];
    uint8_t kept[CHORD_MAX];
    int k = 1;
    d[0] = 0; kept[0] = note[0];
    for (int i = 1; i < got; i++) {
        int seen = 0;
        for (int j = 0; j < k; j++) if (kept[j] == note[i]) { seen = 1; break; }
        if (seen) continue;
        kept[k] = note[i];
        if (vi == t) TAP(PT_CHORD, t, (int)note[i] - note[0], 0);
        /* (from the root as it sounds: its own detune is the voice's pitch already) */
        d[k++] = (int16_t)(((int)note[i] - note[0]) * 256 + ((int)det[i] - det[0]) * 256 / 100);
    }
    snd_chord(vi, d, k);
    snd_chord_keep(vi, steps ? steps : st, steps ? n : 1, crd, t);   /* (an edit to CHORD or SCALE: again, below) */
}
/* The note a HYPERSYN's chord is counted from, on track t sounding the note `sounding`. A transpose moves the chord
 * whole, as it moves the root. Where the track's scale snaps it (SCALE+TRP on, a scale of fewer than twelve) the
 * transpose is the scale's, and so is the chord: counted from the note sounding (+2 in C major: D F A). Anywhere
 * else it is chromatic, and the chord keeps the shape the written note has, moved in parallel (+1: C# F G#). It
 * was counted from the note sounding everywhere: a transpose off the instrument's scale's notes re-voiced the
 * chord there (+1 under MAJOR: C# E G; +3: D# F A), which is what a chain's TSP from 01 to 0B sounded like. */
static int hyper_root(int t, int sounding)
{
    if (t >= F8_TRACKS || tr[t].note == F8_NONE || tr[t].note == F8_NOTE_OFF) return sounding;
    const track_t *s = &tr[t];
    if (prj.insts[s->inst].transp) {
        uint8_t key, scale;
        sc_active(t, &key, &scale);
        int n = 0;
        for (int i = 0; i < 12; i++) n += prj.scales[scale].en[i] != 0;
        if (n > 0 && n < 12) return sounding;    /* (the transpose snapped: the scale's own) */
    }
    return s->note;                             /* (chromatic: the written note's shape, moved whole) */
}
/* an edited HYPERSYN's held notes: their chords worked out again from what they were made of (CHORD or SCALE
 * turned is heard on the note held, as any knob) */
static void hyper_rechord(int inst)
{
    for (int vi = 0; vi < SND_VOICES; vi++) {
        if (snd_inst(vi) != inst || prj.insts[inst].type != IT_HYPERSYN) continue;
        int8_t st[CHORD_MAX];
        int crd, t, n = snd_chord_kept(vi, st, &crd, &t);
        if (n > 0) hyper_chord_on(vi, t, &prj.insts[inst], hyper_root(t < F8_TRACKS && vi == t ? t : F8_NONE, snd_note(vi)), st, n, crd);
    }
}

/* a key on the keys' own voice (the song playing, or a view with no track to play on): the note, and on MIDI OUT
 * the keys' chord with it, counted in the scale of the track the keys play for; HYPERSYN its chord */
static void keys_note_on(int i)
{
    const f8_inst_t *in = &prj.insts[i];
    snd_note_on(SND_KEYS, in, i, prev_note, prev_vel);
    snd_vol_track(SND_KEYS, keys_vt);
    int t = kc_buf[kc_k].track;
    int8_t st[CHORD_MAX];
    int crd = 0, sn = t < F8_TRACKS ? keys_steps(t, st, &crd) : 1;
    if (t >= F8_TRACKS) st[0] = 0;
    if (in->type == IT_HYPERSYN) { hyper_chord_on(SND_KEYS, t, in, prev_note, st, sn, crd); return; }
    if (in->type != IT_MIDIOUT || t >= F8_TRACKS) return;
    if (sn > 1) chord_play(&keys_co, t, in, prev_note, prev_note, st, sn, prev_vel);
}

/* chd / chd_n: the chord this step sounds (the root as written plus the row's CHD and ADD offsets, in order), or
 * null for a plain note. The keys and MIDI IN pass the keys' chord (player_keys_chord) in KEYS: CHORD. crd: a
 * bank chord (CRD) is among them (else HYPERSYN adds its own CHORD's) */
static void trigger(int t, int note, int vel, const int8_t *chd, int chd_n, int crd)
{
    track_t *s = &tr[t];
    const f8_inst_t *in = &prj.insts[s->inst];
    if (s->psl && s->note != F8_NONE) {  /* (from the track's last note, as it was sounding: the scale's word
                                           * on it, or as written -- a voice its envelope ended still glides
                                           * the next one in) */
        int det;
        s->glide_from_q8 = (int32_t)track_pitch(t, &det) * 256 + s->fine_q8 + s->bend_q8
                         + (int32_t)det * 256 / 100;
        s->glide_left = s->psl;
    }
    s->note = (uint8_t)note;
    /* The M8's rule (its manual: commands "stay relative until a note is triggered either with a RET command or
     * with an instrument number present in the I column. At which point all parameters are reset to the
     * instrument's assigned values"): a note with its instrument number starts from the instrument, PIT and FIN
     * included; one without keeps what the commands set -- a REV FF a few rows up still sends, as PERF REC's
     * held pairs need (every note used to start from the instrument: a command lasted until the next note) */
    const int keep = !s->inst_trig;
    s->inst_trig = 1;                   /* (the next trigger: an instrument's, unless play_step says otherwise) */
    if (!keep) { s->ovr_n = 0; s->fine_q8 = 0; s->pit = 0; }
    s->bend_q8 = 0; s->tbl_tsp = 0; s->aux_tsp = 0; s->tbl_vel = 0xFF;
    s->arp_i = 0; s->arc_tick = 0;
    s->kill_on = s->off_on = 0;
    int det;
    int n = track_pitch(t, &det);        /* (the whole note: MIDI OUT, the keys' LEDs and the view read it;
                                          * the detune itself, the fraction, apply_pitch sets) */
    if (n < 0) n = 0;
    if (n > 127) n = 127;
    chord_silence(t);                     /* (the chord this track was sounding, bar its root: the note taking its
                                           * place is a new chord or none, and the old voices cannot be left out) */
    if (!(s->mute || s->perf_mute || (solo != F8_NONE && solo != t))) {
        snd_note_on(t, in, s->inst, n, vel);
#ifdef F8_STEMS
        tap_off(t);
        if (in->type != IT_NONE) { tap_on[t] = tap_new[t] = 1; tap_note[t] = (uint8_t)n; tap_pit[t] = s->pit; TAP(PT_ON, t, n, vel | s->inst << 8); }
#endif
        for (int k = 0; k < s->ovr_n; k++) snd_param(t, s->ovr_cmd[k], s->ovr_val[k]);   /* (the held parameters) */
        if (in->type == IT_MIDIOUT && chd_n > 1) chord_play(&s->co, t, in, n, hyper_root(t, n), chd, chd_n, vel);
        if (in->type == IT_HYPERSYN) hyper_chord_on(t, t, in, hyper_root(t, n), chd, chd_n, crd);
    }
    /* the instrument's own table starts */
    s->table = s->inst; s->tpos = 0; s->ttic = in->tic; s->tcount = 0; s->thop_left = 0;
    table_row(t);
    apply_pitch(t);
}

/* ---- MIDI IN: the tracks as a sound module (app.c's poll queues, this acts) ----
 * A note on a track's channel plays that track's instrument. The M8's MODE decides how the tracks that share a
 * channel share the notes: MONO plays them all in unison, LEGATO the same but an overlapping note does not
 * retrigger, POLY uses them as a pool, a note a track. `midi_hold` is which MIDI note a track is sounding, so a
 * note off releases the right one (POLY especially), and `midi_age` is its place in POLY's pick. They are
 * declared with the other file state above: player_init resets them. */
static void midi_use_inst(int t)
{
    int i = prj.midi_tinst[t];
    if (i != F8_NONE && i < F8_INSTS) tr[t].inst = (uint8_t)i;   /* INST#: what this track answers with */
}

static void midi_note(int chan, int note, int vel, int on)
{
    int poly = 0, held = 0;
    for (int t = 0; t < F8_TRACKS; t++) {
        if (prj.midi_ch[t] != chan) continue;
        if (prj.midi_tmode[t] == MM_POLY) poly = 1;
        if (midi_hold[t] != F8_NONE) held = 1;
    }
    if (!poly) {
        for (int t = 0; t < F8_TRACKS; t++) {
            if (prj.midi_ch[t] != chan) continue;
            if (on) {
                midi_use_inst(t);
                int8_t st[CHORD_MAX];
                int crd;
                int sn = keys_steps(t, st, &crd);   /* (KEYS: CHORD on the keys' track: a note in is a root, as a key) */
                if (prj.midi_tmode[t] == MM_LEGATO && held && sn < 2) {   /* (a chord has no legato: its tones
                                                                            * are the root's, struck again) */
                    tr[t].note = (uint8_t)note;     /* (no retrigger: the pitch moves under the note) */
                    apply_pitch(t);
                    snd_note_set(t, note);          /* (and what the note monitor shows follows it) */
                } else {
                    trigger(t, note, vel, st, sn, crd);
                }
                midi_hold[t] = (uint8_t)note;
                midi_age[t] = ++midi_seq;
            } else if (midi_hold[t] == (uint8_t)note) {
                track_note_off(t);
                midi_hold[t] = F8_NONE;
            }
        }
        return;
    }
    if (on) {                               /* POLY: a free track of the channel, the least recently used */
        int best = -1;
        for (int t = 0; t < F8_TRACKS; t++) {
            if (prj.midi_ch[t] != chan) continue;
            if (midi_hold[t] == F8_NONE && (best < 0 || midi_age[t] < midi_age[best])) best = t;
        }
        if (best < 0)                       /* (all of them busy: steal the one that has waited longest) */
            for (int t = 0; t < F8_TRACKS; t++) {
                if (prj.midi_ch[t] != chan) continue;
                if (best < 0 || midi_age[t] < midi_age[best]) best = t;
            }
        if (best >= 0) {
            midi_use_inst(best);
            int8_t st[CHORD_MAX];
            int crd;
            int sn = keys_steps(best, st, &crd);
            trigger(best, note, vel, st, sn, crd);
            midi_hold[best] = (uint8_t)note;
            midi_age[best] = ++midi_seq;
        }
    } else {
        for (int t = 0; t < F8_TRACKS; t++)
            if (prj.midi_ch[t] == chan && midi_hold[t] == (uint8_t)note) {
                track_note_off(t);
                midi_hold[t] = F8_NONE;
            }
    }
}

static void midi_program(int chan, int prog)
{
    for (int t = 0; t < F8_TRACKS; t++)
        if (prj.midi_ch[t] == chan && prj.midi_tpg[t] && prog < F8_INSTS) {
            tr[t].inst = (uint8_t)prog;
            if (!tr[t].playing) track_note_off(t);
        }
}

/* what the main loop queues for the audio context: a small ring, written by app.c's poll, drained here. The
 * audio context is an interrupt on the same core, so the writer publishes its index last and the reader takes
 * its own first: a half-written event is one the reader has not been told about yet. */
static volatile struct { uint8_t kind, chan, a, b; } me_ring[32];
static volatile uint32_t me_w, me_r;
enum { ME_NOTE, ME_PGM };

static void me_put(int kind, int chan, int a, int b)
{
    uint32_t w = me_w;
    if (w - me_r >= 32u) return;            /* (full: dropping the newest is better than losing the order) */
    me_ring[w & 31u].kind = (uint8_t)kind;
    me_ring[w & 31u].chan = (uint8_t)chan;
    me_ring[w & 31u].a = (uint8_t)a;
    me_ring[w & 31u].b = (uint8_t)b;
    me_w = w + 1;
}
void player_midi_note(int chan, int note, int vel, int on)
{
    me_put(ME_NOTE, chan, note, on ? (vel | 0x80) : 0);
}
void player_midi_program(int chan, int prog) { me_put(ME_PGM, chan, prog, 0); }

/* what a play_step does: PM_NOTE the row's note, PM_FX its commands. A held retrig splits the track in two --
 * the slice plays the notes (PM_NOTE), the cursor underneath keeps its commands and chain (PM_FX), silent --
 * so a release picks up where the cursor would have been had the retrig never been held */
enum { PM_NOTE = 1, PM_FX = 2 };
static uint8_t play_what = PM_NOTE | PM_FX;
static void play_step(int t, const f8_step_t *st, int from_pending);
static void play_cursor(int t, const f8_step_t *st, int from_pending)
{
    /* a recorded retrig or reverse let go on this row: before the row plays, so the row's own note is heard -- the
     * hand-back the key's release makes (a row a DEL holds back: when it plays) */
    int del = 0;
    for (int k = 0; k < 3; k++) del |= st->fx[k].cmd == FX_DEL && st->fx[k].val;
    if (!del || from_pending)
        for (int k = 0; k < 3; k++) {
            const int c = st->fx[k].cmd, v = st->fx[k].val;
            if (c == FX_RTG && !(v >= 1 && v <= 6)) player_perf_retrig(t, PERF_RT_ALL, 0);
            if (c == FX_RVR && v != 1) player_perf(t, PERF_REVR, 0);
        }
    play_what = (tr[t].perf_rt && !tr[t].rt_wait) || tr[t].perf_dir ? PM_FX : (PM_NOTE | PM_FX);   /* (a held retrig or reverse sounds the
                                                                   * track: the cursor under it is silent) */
    play_step(t, st, from_pending);
    play_what = PM_NOTE | PM_FX;
}
static void play_slice(int t, int phrase, int8_t tsp_of, int row)
{
    track_t *s = &tr[t];
    if (phrase == F8_NONE) return;
    int8_t tsp = s->tsp;
    s->tsp = tsp_of;
    track_note_kill(t);                    /* (the last hit's voice ends first: no overlapping double-hits) */
    play_what = PM_NOTE;
    play_step(t, &prj.phrases[phrase].s[row], 0);
    play_what = PM_NOTE | PM_FX;
    s->tsp = tsp;
}

static void play_step(int t, const f8_step_t *st, int from_pending)
{
    track_t *s = &tr[t];
    int cha_note = 16, cha_fx = 16, nth_note = 0, nth_fx = 0;
    if (!from_pending)
        for (int k = 0; k < 3; k++) {
            if (st->fx[k].cmd == FX_DEL && st->fx[k].val) {
                s->pend = *st; s->pend_on = 1; s->pend_ticks = st->fx[k].val;
                s->pend.fx[k].cmd = FX_NONE;
                return;
            }
        }
    /* RNL rewrites this row before anything reads it, so what it changes is what plays: the FX column to its
     * left, or -- in the first column, the manual's own rule -- the note and the instrument number. (a copy:
     * the phrases are the model, not this row's.) RND is not here: it rolls whatever has most recently RUN,
     * which includes this row's earlier columns, so it belongs in the loop below. */
    f8_step_t eff = *st;
    for (int k = 0; k < 3; k++) {
        if (eff.fx[k].cmd != FX_RNL) continue;
        int lo = (eff.fx[k].val >> 4) * 16, hi = (eff.fx[k].val & 15) * 16;
        if (k > 0) {
            if (eff.fx[k - 1].cmd) eff.fx[k - 1].val = rnd_around(eff.fx[k - 1].val, lo, hi);
        } else {
            if (eff.note != F8_NONE) eff.note = rnd_around(eff.note, lo, hi);
            if (eff.inst != F8_NONE) eff.inst = rnd_around(eff.inst, lo, hi);
        }
        eff.fx[k].cmd = FX_NONE;
    }
    /* a TIC on the same row as a TBX is the aux table's rate, not the instrument table's (the manual: TBX's
     * own TIC). Set here, as the aux table's is the one that would otherwise never be told. */
    for (int k = 0; k < 3; k++)
        if (eff.fx[k].cmd == FX_TBX) {
            for (int j = 0; j < 3; j++)
                if (eff.fx[j].cmd == FX_TIC) { s->aux_tic = eff.fx[j].val; eff.fx[j].cmd = FX_NONE; }
            break;
        }
    for (int k = 0; k < 3; k++) {
        if (eff.fx[k].cmd == FX_CHA) { cha_note = eff.fx[k].val >> 4; cha_fx = eff.fx[k].val & 15; }
        if (eff.fx[k].cmd == FX_NTH) { nth_note = eff.fx[k].val >> 4; nth_fx = eff.fx[k].val & 15; }
    }
    int do_note = 1, do_fx = 1;
    if (cha_note < 16 && (int)(rnd() & 15) >= cha_note) do_note = 0;
    if (cha_fx < 16 && (int)(rnd() & 15) >= cha_fx) do_fx = 0;
    if (nth_note && (s->loops % nth_note) != (unsigned)(nth_note - 1)) do_note = 0;
    if (nth_fx && (s->loops % nth_fx) != (unsigned)(nth_fx - 1)) do_fx = 0;
    if (!(play_what & PM_NOTE)) do_note = 0;

    if (eff.inst != F8_NONE) s->inst = eff.inst & 0x7F;
    if (eff.vel != F8_NONE) s->vel = eff.vel & 0x7F;
    if (do_note) {
        /* the row's chord, read before the note it belongs to: CHD's two digits count upward, ADD's one signed
         * byte goes either way, CRD's bank chord its offsets, taken in column order (the first CHD's X, its Y,
         * then the first ADD ...). A row with no CRD of its own takes the track's (the last CRD's, until the
         * track starts again), after its own columns. A row with no note starts no chord -- what is sounding
         * keeps ringing -- but the keys still read the row (ui.c), which is how a chord is chosen without
         * writing a note. */
        int8_t chd[CHORD_MAX] = { 0 };
        int chd_n = 0, chd_crd = 0;     /* (chd_crd: a bank chord in it, the row's or the track's) */
        if (eff.note != F8_NONE && eff.note != F8_NOTE_OFF) {
            f8_fx_t cmds[3];
            int nc = chord_cmds(eff.fx, cmds);
            int own_crd = 0;            /* (any CRD of the row's: FF too, which stops the track's) */
            for (int k = 0; k < nc; k++)
                if (cmds[k].cmd == FX_CRD) { own_crd = 1; chd_crd |= cmds[k].val < F8_CHORDS; }
            if (!own_crd && s->crd < F8_CHORDS && nc < 3) { cmds[nc].cmd = FX_CRD; cmds[nc].val = s->crd; nc++; chd_crd = 1; }
            chd_n = chord_steps(cmds, chd);
            if (chd_n > 1) memcpy(s->last_chd, cmds, sizeof cmds);   /* (what the keys play when the cursor's row
                                                                      * has no chord of its own) */
        }
        if (eff.note == F8_NOTE_OFF) { track_note_off(t); s->arp_on = 0; }
        else if (eff.note != F8_NONE) {
            int n = eff.note;   /* (the chain's and the project's transpose are the scale's to add: track_pitch)
                                 *  if (prj.insts[s->inst].transp) n += s->tsp + prj.transpose; */
            if (n < 0) n = 0;
            if (n > 127) n = 127;
            s->inst_trig = eff.inst != F8_NONE;   /* (no instrument number: the parameters held, trigger) */
            trigger(t, n, s->vel, chd, chd_n, chd_crd);
        }
    }
    for (int k = 0; k < 3 && (play_what & PM_FX); k++) {
        int cmd = eff.fx[k].cmd, val = eff.fx[k].val;
        if (cmd == FX_REP) {
            if (val) { s->rep_on[k] = 1; s->rep_inc[k] = (uint8_t)val; s->rep_cmd[k] = s->last_cmd[k]; s->rep_val[k] = s->last_val[k]; s->rto_on[k] = 0; }
            else { s->rep_on[k] = 0; s->rto_on[k] = 0; }
            continue;
        }
        if (cmd == FX_RTO) {            /* the value this column's REP stops at (it does not stop the REP) */
            s->rto_on[k] = 1; s->rto_val[k] = (uint8_t)val;
            continue;
        }
        if (cmd == FX_RND) {            /* rerun what last ran, its value rolled inside X down / Y up */
            if (s->last_any_cmd) {
                int lo = (val >> 4) * 16, hi = (val & 15) * 16;
                int v2 = rnd_around(s->last_any_val, lo, hi);
                if (do_fx) exec_cmd(t, s->last_any_cmd, v2, 0);
                s->last_any_val = (uint8_t)v2;
            }
            continue;
        }
        if (!cmd && s->rep_on[k] && s->rep_cmd[k]) {
            int inc = (int8_t)s->rep_inc[k], v = s->rep_val[k] + inc;
            if (s->rto_on[k]) {         /* the ramp holds at the value RTO named, from either side */
                if (inc > 0 && v > s->rto_val[k]) v = s->rto_val[k];
                if (inc < 0 && v < s->rto_val[k]) v = s->rto_val[k];
            }
            s->rep_val[k] = (uint8_t)v;
            cmd = s->rep_cmd[k]; val = s->rep_val[k];
        } else if (cmd) {
            s->rep_on[k] = 0;
            s->last_cmd[k] = (uint8_t)cmd; s->last_val[k] = (uint8_t)val;
        }
        if (cmd) { s->last_any_cmd = (uint8_t)cmd; s->last_any_val = (uint8_t)val; }
        if (cmd && do_fx && cmd != FX_DEL && cmd != FX_CHA && cmd != FX_NTH
            && cmd != FX_CHD && cmd != FX_ADD) exec_cmd(t, cmd, val, 0);   /* (CHD and ADD belong to the step's
                                                                           * note, which ran above: a column of
                                                                           * its own has nothing to run) */
    }
    /* (here, not in exec_cmd: a table row runs commands, so exec_cmd never runs one, and no stack's tree recurses) */
    if (s->tbl_now) { s->tbl_now = 0; table_row(t); }
    if (s->aux_now) { s->aux_now = 0; aux_row(t); }
}

/* a phrase's parameter command, held for the track's notes without an instrument number (trigger). Not the ones
 * that are an act rather than a setting: a MIDI CC or program sent again, a slice cued again, a drum struck again.
 * The same command again replaces its value; a full list drops its oldest */
static void ovr_put(track_t *s, int cmd, int val)
{
    if ((cmd >= FX_CCA && cmd <= FX_CCJ) || cmd == FX_PGM || cmd == FX_SLI || cmd == FX_STA || cmd == FX_DMD) return;
    for (int k = 0; k < s->ovr_n; k++)
        if (s->ovr_cmd[k] == cmd) {
            memmove(&s->ovr_cmd[k], &s->ovr_cmd[k + 1], (size_t)(s->ovr_n - k - 1));
            memmove(&s->ovr_val[k], &s->ovr_val[k + 1], (size_t)(s->ovr_n - k - 1));
            s->ovr_n--;
            break;
        }
    if (s->ovr_n == TRK_OVR) {
        memmove(&s->ovr_cmd[0], &s->ovr_cmd[1], TRK_OVR - 1);
        memmove(&s->ovr_val[0], &s->ovr_val[1], TRK_OVR - 1);
        s->ovr_n--;
    }
    s->ovr_cmd[s->ovr_n] = (uint8_t)cmd; s->ovr_val[s->ovr_n] = (uint8_t)val; s->ovr_n++;
}

/* a command's holds: of the effects `of`, exactly `want` held -- one held already is left as it runs (a sweep half way
 * stays there when the wobble joins it) */
static void perf_to(int t, uint32_t of, uint32_t want)
{
    const uint32_t has = (uint32_t)player_perf_bits(t) & of;
    if (has & ~want) player_perf(t, has & ~want, 0);
    if (want & ~has) player_perf(t, want & ~has, 1);
}
static void exec_cmd(int t, int cmd, int val, int in_table)
{
    track_t *s = &tr[t];
    switch (cmd) {
    case FX_ARP: s->arp_on = val != 0; s->arp_x = val >> 4; s->arp_y = val & 15; s->arp_i = 0; apply_pitch(t); break;
    case FX_GRV: if (val < F8_GROOVES) { s->groove = (uint8_t)val; s->gpos = 0; } break;
    case FX_HOP:
        if (in_table) { if (s->thop_left == 0) s->thop_left = (uint8_t)((val >> 4) + 1); if (--s->thop_left) s->tpos = (uint8_t)((val & 15) - 1); }
        else if (val == 0xFF) { s->playing = 0; track_note_off(t); }
        else { s->hop_on = 1; s->hop_row = val & 15; }
        break;
    case FX_KIL: s->kill_on = 1; s->kill_ticks = (uint8_t)val; break;
    case FX_OFF: s->off_on = 1; s->off_ticks = (uint8_t)val; break;
    case FX_RET:
        if (val & 15) { s->ret_period = val & 15; s->ret_count = s->ret_period; s->ret_x = val >> 4; s->ret_single = 0; }
        else { s->ret_single = (uint8_t)((val >> 4) + 1); s->ret_period = 0; }
        break;
    case FX_PSL: s->psl = (uint8_t)val; break;
    case FX_PBN: s->pbn = (int8_t)val; break;
    case FX_PVB: s->vib_speed = val >> 4; s->vib_depth = val & 15; break;
    case FX_PVX: s->vib_speed = (val >> 4) * 2; s->vib_depth = (val & 15) * 4; break;
    case FX_SNG: s->sng_on = 1; s->sng_rows = (int8_t)val; break;
    case FX_SED: s->seed = (uint32_t)val * 2654435761u; rng = s->seed ? s->seed : 1; break;
    case FX_TBL:                        /* from a phrase: its row 0 at the step's end; from a table: at the next
                                         * advance (one back, as THO's) */
        s->table = (uint8_t)val; s->tcount = 0;
        if (in_table) s->tpos = 0xFF; else { s->tpos = 0; s->tbl_now = 1; }
        break;
    case FX_THO: s->tpos = (uint8_t)((val & 15) - 1); break;
    case FX_TIC: s->ttic = (uint8_t)val; break;
    case FX_TBX:                        /* the aux table, alongside the instrument's; 00 stops it. Its row 0
                                         * runs at the end of this step, as a table's does at a trigger. */
        s->aux = (uint8_t)val; s->aux_pos = 0; s->aux_cnt = 0; s->aux_now = val ? 1 : 0;
        if (!val) { s->aux_tic = 0; s->aux_tsp = 0; }   /* (00 stops it: table 00 is the first instrument's own, not run here) */
        break;
    case FX_TPO: set_tempo(val ? val : 1); break;
    case FX_TSP: prj.transpose = (int8_t)val; break;
    /* the M8's own sequencer commands (GGR is global groove) */
    case FX_GGR: if (val < F8_GROOVES) { for (int t = 0; t < F8_TRACKS; t++) tr[t].groove = (uint8_t)val; } break;
    case FX_RMX:                        /* the tracks to the left turn to row Y of their phrase, at their own
                                         * next step. X picks them: 00 every track to the left, 01-07 that many
                                         * of the nearest. (The M8 does not publish X's encoding.) */
        {
            int want = val >> 4, row = val & 15, n = 0;
            for (int j = t - 1; j >= 0; j--) {
                if (want && ++n > want) break;
                tr[j].rmx_on = 1; tr[j].rmx_row = (uint8_t)row;
            }
        }
        break;
    case FX_ARC:                        /* how the ARP arpeggiates: X its mode, Y a note every Y ticks */
        s->arc_mode = val >> 4; s->arc_ticks = (uint8_t)(val & 15);
        break;
    case FX_CRD:   /* a bank chord on the track's notes from here on (a row's own CRD is its note's already: the
                    * step read it before the note); 00-0F the chord, any other value none */
        s->crd = (uint8_t)(val < F8_CHORDS ? val : F8_NONE);
        break;
    case FX_SCA:   /* key signature (X) and scale number (Y) for the track; FF clears it (the M8's p. 78). A key
                    * nibble C-F is not a pitch class: it leaves the key as it was (the track's, else the song's,
                    * else the project's) and takes only the scale */
        if (val == 0xFF) s->sca_on = 0;
        else {
            uint8_t key, scale;
            sc_active(t, &key, &scale);
            if (val >> 4 <= 11) key = (uint8_t)(val >> 4);
            s->sca_key = key; s->sca_scale = (uint8_t)(val & 15); s->sca_on = 1;
        }
        break;
    case FX_SCG:   /* the same for the song: every track without its own SCA plays it; FF clears it. The key
                    * nibble C-F leaves the song's key as it was (its own, else the project's) */
        if (val == 0xFF) scg_on = 0;
        else {
            uint8_t key = scg_on ? scg_key : prj.key;
            if (val >> 4 <= 11) key = (uint8_t)(val >> 4);
            scg_key = key; scg_scale = (uint8_t)(val & 15); scg_on = 1;
        }
        break;
    case FX_ROT:   /* the track's live rotation: 00-0F the row its phrase starts at from the loop's end; any
                    * other value (FF: clear) the phrase's own. Performance state: it stands across stops and
                    * the track's starts, changed only by a command or a snapshot's recall -- so a recalled
                    * rotation survives the stop every play start runs. A snapshot carries it per track */
        s->rot = val < F8_STEPS ? (uint8_t)val : F8_NONE;
        break;
    /* the recorded performance (2026-12-04): the same player state the performance keys set, so what ui.c's
     * recorder writes into the row replays through the very mechanism live playing uses. The sent keys need
     * none of these: FX_CHO / FX_DEL_SEND / FX_REV already set the instrument's sends, and the recorder
     * writes those pairs (max on the press, the value back on the release). */
    case FX_RTG:   /* retrig: 01-06 the rate (1/32 .. 1/4t). FF turns every retrig on the track off -- the
                    * recorded pair's off need not know which rate sounded */
        if (val >= 1 && val <= 6) player_perf_retrig(t, (uint8_t)val, 1);
        else player_perf_retrig(t, PERF_RT_ALL, 0);
        break;
    case FX_RVR:
        player_perf(t, PERF_REVR, val == 1);
        break;
    case FX_GTG:   /* 01 the gate, 02 the chop, 03 both, else off */
        perf_to(t, PERF_GATE | PERF_CHOP, val > 3 ? 0u : (val & 1 ? PERF_GATE : 0u) | (val & 2 ? PERF_CHOP : 0u));
        break;
    case FX_BND:   /* the bend keys' gesture: 01 up, 02 down, anything else lets go (the snap back) */
        perf_to(t, PERF_BENDUP | PERF_BENDDN, val == 1 ? PERF_BENDUP : val == 2 ? PERF_BENDDN : 0u);
        break;
    case FX_FLS:   /* the filter keys' gesture: 01 the low-pass sweep, 02 the high-pass, else it lets go -- the master
                    * filter's, one bar from open to the key's setting (the keys' own state, so a replay sweeps
                    * as the live key did, on the song's clock). The high digit the wobble, on the track's own filter:
                    * 1x every 1/4, 2x 1/8, 3x 1/16 */
        {
            static const uint32_t SWEEP[3] = { 0, PERF_LPF, PERF_HPF }, WOB[4] = { 0, PERF_WOB4, PERF_WOB8, PERF_WOB16 };
            perf_to(t, PERF_LPF | PERF_HPF | PERF_WOB,
                    val <= 0x32 && (val & 15) <= 2 ? SWEEP[val & 15] | WOB[val >> 4] : 0u);
        }
        break;
    case FX_SMX:   /* the send keys: held at max, 01 chorus, 02 delay, 04 reverb, added up; 00 lets go */
        perf_to(t, PERF_CHO | PERF_DEL | PERF_REV, val < 8 ? (uint32_t)val : 0u);
        break;
    case FX_SCU:   /* the scale key: 01 holds the scale above, else it lets go */
        player_perf(t, PERF_SCALE, val == 1);
        break;
    case FX_OCT:   /* semitones, signed as a byte: 18 the octave keys' two up, E8 two down, 00 none */
        tr[t].perf_oct = (int8_t)val;
        break;
    case FX_VT1: case FX_VT2: case FX_VT3: case FX_VT4: case FX_VT5: case FX_VT6: case FX_VT7: case FX_VT8:
        prj.vol_track[cmd - FX_VT1] = (uint8_t)val; break;
    case FX_VMV: prj.vol_main = (uint8_t)val; break;
    case FX_VMX: prj.vol_cho = (uint8_t)val; break;
    case FX_VDE: prj.vol_del = (uint8_t)val; break;
    case FX_VRE: prj.vol_rev = (uint8_t)val; break;
    /* the send effects' settings, as their page's: the byte in the song changes (fx.c sees it at its next block) */
    case FX_XMT: prj.fx_p[FXE_MOD][FXP_TYPE] = (uint8_t)(val < MX_COUNT ? val : MX_COUNT - 1); break;
    case FX_XMM: prj.fx_p[FXE_MOD][FXP_DEPTH] = (uint8_t)val; break;
    case FX_XMF: prj.fx_p[FXE_MOD][FXP_FREQ] = (uint8_t)val; break;
    case FX_XMW: prj.fx_p[FXE_MOD][FXP_WIDTH] = (uint8_t)val; break;
    case FX_XMR: prj.fx_p[FXE_MOD][FXP_RSEND] = (uint8_t)val; break;
    case FX_XDT:                        /* (the M8's "large increments": X and Y whole beats, L and R) */
        prj.fx_p[FXE_DEL][FXP_TIME_L] = (uint8_t)(val & 0xF0);
        prj.fx_p[FXE_DEL][FXP_TIME_R] = (uint8_t)((val & 0x0F) << 4);
        break;
    case FX_XDF: prj.fx_p[FXE_DEL][FXP_FB] = (uint8_t)val; break;
    case FX_XDW: prj.fx_p[FXE_DEL][FXP_WIDTH] = (uint8_t)val; break;
    case FX_XDR: prj.fx_p[FXE_DEL][FXP_RSEND] = (uint8_t)val; break;
    case FX_XRS: prj.fx_p[FXE_REV][FXP_SIZE] = (uint8_t)val; break;
    case FX_XRD: prj.fx_p[FXE_REV][FXP_DECAY] = (uint8_t)val; break;
    case FX_XRM: prj.fx_p[FXE_REV][FXP_DEPTH] = (uint8_t)val; break;
    case FX_XRF: prj.fx_p[FXE_REV][FXP_FREQ] = (uint8_t)val; break;
    case FX_XRW: prj.fx_p[FXE_REV][FXP_WIDTH] = (uint8_t)val; break;
    case FX_XRZ: fx_freeze(val != 0); break;   /* (the playing's, not the song's: STOP lets it go) */
    case FX_DJC: prj.djf = (uint8_t)val; break;
    case FX_DJR: prj.dj_res = (uint8_t)val; break;
    case FX_DJT: prj.dj_type = (uint8_t)(val < DJT_COUNT ? val : DJT_COUNT - 1); break;
    case FX_PIT: s->pit = (int8_t)val; apply_pitch(t); break;
    case FX_FIN: s->fine_q8 = (int8_t)val * 2; apply_pitch(t); break;
    /* (RND and RNL never reach here: play_step rewrites the row with what they rolled) */
    default:
        if (snd_param(t, cmd, val) && !in_table) ovr_put(s, cmd, val);   /* (held for the notes after it with no
                                                                         * instrument number: trigger) */
    }
}

/* the next row to play on the track: into its phrase, chain, song */
static int next_phrase_row(int t);
/* LIVE QUANTIZE (prj.quantize, the M8's): where a queued song, chain or phrase takes over -- 00 the end of the
 * chain playing (a phrase played alone: its end), else the next multiple of that many steps in the phrase (and
 * its end, which is one too). q_due_at_end: at a phrase's end, is it time? */
static int q_due_at_end(int t)
{
    if (prj.quantize) return 1;
    const track_t *s = &tr[t];
    if (mode == PM_PHRASE || s->chain == F8_NONE) return 1;
    int pos = s->chain_pos + 1;         /* (the chain's last phrase: no next row, or an empty one) */
    return pos >= F8_STEPS || prj.chains[s->chain].phrase[pos] == F8_NONE;
}

/* a phrase's start row: its rotation (recorded by the selection's whole-column turn, ui.c's sel_shift). The
 * field is 0-15; anything else (an F8_NONE-filled phrase, a bad save's byte) reads as no rotation */
static uint8_t phrase_rot(uint8_t p)
{
    if (p == F8_NONE || p >= F8_PHRASES) return 0;
    uint8_t r = prj.phrases[p].rot;
    return r < F8_STEPS ? r : 0;
}

/* the row a track's phrase starts at: its live ROT when one is set, else the phrase's own */
static uint8_t eff_rot(const track_t *s) { return s->rot != F8_NONE ? s->rot : phrase_rot(s->phrase); }

static void advance_step(int t)
{
    track_t *s = &tr[t];
    /* RMX turned this track's playhead: take the row it named, in the phrase it is already in */
    if (s->rmx_on) { s->rmx_on = 0; s->step = s->rmx_row; s->tick_in_step = 0; s->tcount = 0; return; }
    int step = s->step + 1;
    /* HOP: the row it names is in the NEXT phrase, so it ends this one first. (The flag is read before it is
     * cleared -- it used to be cleared first, which made hop_row dead and every HOP land on row 0.) */
    int hop = s->hop_on;
    if (hop) { s->hop_on = 0; step = F8_STEPS; }
    /* The loop's end: past row 15 with no rotation, or -- a rotation -- the row before it (the phrase plays
     * rot..15 then 0..rot-1, and row 15's next is row 0 mid-loop, not the end) */
    int rot = eff_rot(s);
    int end = hop ? 1 : rot ? step == rot : step >= F8_STEPS;
    if (end) {
        if (q_kind != PM_STOP && q_due_at_end(t)) { q_fire = 1; return; }   /* queued: it starts here (tick()) */
        if (s->sync_req) {                     /* SYNC: one more pass of THIS phrase from its top, in time --
                                                * the same cell, the chain unbroken; the phrase plays its row
                                                * out and starts again on the beat the end fell on */
            s->sync_req = 0;
            s->step = eff_rot(s);
            s->loops++;
            return;                            /* (start_step strikes it) */
        }
        s->step = hop ? s->hop_row : 0;
        if (!next_phrase_row(t)) return;
        if (!hop) s->step = eff_rot(s);        /* (the next phrase's own rotation, under this track's ROT) */
        s->loops++;
    } else if (step >= F8_STEPS)
        s->step = 0;                                /* (row 15's next is row 0, mid-rotation) */
    else
        s->step = (uint8_t)step;
}

/* the chain's next row, then the song's; 0: the track stopped */
static int next_phrase_row(int t)
{
    track_t *s = &tr[t];
    if (mode == PM_PHRASE) return 1;
    int pos = s->chain_pos + 1;
    if (pos < F8_STEPS && s->chain != F8_NONE && prj.chains[s->chain].phrase[pos] != F8_NONE) {
        s->chain_pos = (uint8_t)pos;
        s->phrase = prj.chains[s->chain].phrase[pos];
        s->tsp = prj.chains[s->chain].tsp[pos];
        return 1;
    }
    if (mode == PM_CHAIN) {
        s->chain_pos = 0;
        s->phrase = prj.chains[s->chain].phrase[0];
        s->tsp = prj.chains[s->chain].tsp[0];
        return s->phrase != F8_NONE;
    }
    /* the song's next row */
    int row = s->song_row + 1;
    if (s->sng_on) { s->sng_on = 0; row = s->song_row + s->sng_rows; if (row < 0 || row >= F8_SONG_ROWS) row = s->song_row + 1; }
    if (row >= F8_SONG_ROWS || prj.song[row][t] == F8_NONE) row = s->song_top;
    if (row <= s->song_row) TAP(PT_WRAP, t, row, 0);
    s->song_row = (uint8_t)row;
    s->chain = prj.song[row][t];
    TAP(PT_CHAIN, t, row, s->chain);
    if (s->chain == F8_NONE) { s->playing = 0; TAP(PT_END, t, 0, 0); track_note_off(t); return 0; }
    s->chain_pos = 0;
    s->phrase = prj.chains[s->chain].phrase[0];
    s->tsp = prj.chains[s->chain].tsp[0];
    if (s->phrase == F8_NONE) {          /* an empty chain: a rest -- a phrase's length of silence, the track going
                                          * on to the song's next row after it (it stopped the track here, and the
                                          * row below was never played) */
        track_note_off(t); s->tsp = 0; return 1;
    }
    return 1;
}

static int row_has_note(int phrase, int row)
{
    uint8_t n = prj.phrases[phrase].s[row].note;
    return n != F8_NONE && n != F8_NOTE_OFF;
}

static void start_step(int t)
{
    track_t *s = &tr[t];
    s->tick_in_step = 0;
    int n;
    for (int guard = 0; guard < 32; guard++) {
        n = step_ticks_of(s);
        if (n) break;
        advance_step(t);                /* a groove 0: the step is skipped */
        if (!s->playing || q_fire) return;
    }
    s->step_ticks = (uint8_t)n;
    if (s->phrase != F8_NONE) {
        play_cursor(t, &prj.phrases[s->phrase].s[s->step], 0);
        if (s->perf_rt && s->rt_wait && row_has_note(s->phrase, s->step)) {
            /* the armed retrig's note: the cursor has just struck it, so the slice starts with this row, at
             * its first tick -- as a press on the row's own start would */
            s->rt_wait = 0;
            s->rt_row = s->step; s->rt_phrase = s->phrase; s->rt_tsp = s->tsp;
            s->rt_srow = s->rt_row; s->rt_stick = 0; s->rt_acc = 0;
        }
    }
}

/* ---- the retrigs: the live row's note re-articulated at the held key's rate, the sequence under it ---- */
static const uint8_t RT_TICKS[] = { 0, 3, 6, 12, 8, 24, 16 };   /* the index PERF_RT*: 1/32, 1/16, 1/8,
                                                                  * 1/8t, 1/4, 1/4t -- ticks a quarter is 24 */

/* the step ends on this tick and the next row lets the recorded retrig go: its note is due now, so the slice does not
 * strike too (a note on and off at once: nothing here, a stray note on MIDI OUT). Within the phrase, and round a phrase
 * looping alone */
static int rt_off_next(int t)
{
    const track_t *s = &tr[t];
    if (s->tick_in_step + 1 < s->step_ticks || s->hop_on || s->rmx_on) return 0;
    int row = s->step + 1;
    if (row >= F8_STEPS) { if (mode != PM_PHRASE) return 0; row = eff_rot(s); }
    const f8_fx_t *fx = prj.phrases[s->phrase].s[row].fx;
    int off = 0;
    for (int k = 0; k < 3; k++) {
        if (fx[k].cmd == FX_DEL && fx[k].val) return 0;
        off |= fx[k].cmd == FX_RTG && !(fx[k].val >= 1 && fx[k].val <= 6);
    }
    return off;
}

static void tick_track(int t)
{
    track_t *s = &tr[t];
    if (!s->playing) return;
    /* a delayed row */
    if (s->pend_on) { if (--s->pend_ticks == 0) { s->pend_on = 0; play_cursor(t, &s->pend, 1); } }
    /* the arpeggio: a note a tick, or one every ARC's Y ticks */
    if (s->arp_on) {
        int rate = s->arc_ticks ? s->arc_ticks : 1;
        if (++s->arc_tick >= rate) { s->arc_tick = 0; s->arp_i = (uint8_t)((s->arp_i + 1) % 3); }
    }
    /* retrigs */
    if (s->ret_period) {
        if (--s->ret_count == 0) {
            s->ret_count = s->ret_period;
            int v = s->vel + (s->ret_x < 8 ? -(8 - s->ret_x) * 4 : (s->ret_x - 8) * 4);
            s->vel = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
            snd_retrig(t, s->vel);
            if (snd_active(t)) chord_retrig(t, s->vel);
#ifdef F8_STEMS
            if (snd_active(t)) { tap_on[t] = tap_new[t] = 1; TAP(PT_AGAIN, t, tap_note[t], s->vel | s->inst << 8); }
#endif
        }
    } else if (s->ret_single) {
        if (--s->ret_single == 0) {
            snd_retrig(t, s->vel); if (snd_active(t)) chord_retrig(t, s->vel);
#ifdef F8_STEMS
            if (snd_active(t)) { tap_on[t] = tap_new[t] = 1; TAP(PT_AGAIN, t, tap_note[t], s->vel | s->inst << 8); }
#endif
        }
    }
    /* kill and off */
    if (s->kill_on) { if (s->kill_ticks == 0) { s->kill_on = 0; track_note_kill(t); s->arp_on = 0; } else s->kill_ticks--; }
    if (s->off_on) { if (s->off_ticks == 0) { s->off_on = 0; track_note_off(t); s->arp_on = 0; } else s->off_ticks--; }
    /* bends, vibrato, glides */
    if (s->pbn) s->bend_q8 += s->pbn * 2;
    if (s->vib_depth) s->vib_ph += (uint32_t)(s->vib_speed + 1) * 0x02800000u;   /* (the /4 folded in: speeds up to 30 overflowed 32 bits
                                                                                    * as a product of 0x0A000000) */
    if (s->glide_left > 0) s->glide_left--;
    /* the table */
    if (s->ttic && s->note != F8_NONE && snd_active(t)) {
        if (++s->tcount >= s->ttic) { s->tcount = 0; table_advance(t); }
    }
    /* the aux table TBX runs, at its own rate */
    if (s->aux && s->aux_tic && s->note != F8_NONE && snd_active(t)) {
        if (++s->aux_cnt >= s->aux_tic) { s->aux_cnt = 0; aux_advance(t); }
    }
    apply_pitch(t);
    /* the performance retrig: at the held key's rate the slice -- the phrase from the row the key went down
     * on, under a time-window of the rate's length -- is struck again: a 1/4 retrig plays a quarter note's
     * worth of rows, an 1/8 two, a 1/16 one, a 1/32 re-hits the row every three ticks, the triplets their own
     * windows. Every window's end strikes the slice's first row again, the last hit's voice ended first (no
     * overlapping double-hits); the last row wraps it early. The slice has its own playhead and plays only
     * notes; the cursor runs on underneath as if no key were held -- its commands, its chain, its song --
     * silent, so the release lands where the cursor would have been */
    if (s->perf_rt && !s->rt_wait && s->phrase != F8_NONE && !rt_off_next(t)) {
        s->rt_stick++;
        if (++s->rt_acc >= RT_TICKS[s->perf_rt]) {         /* (the window is up: the slice from its first row) */
            s->rt_acc = 0; s->rt_srow = s->rt_row; s->rt_stick = 0;
            play_slice(t, s->rt_phrase, s->rt_tsp, s->rt_srow);
        } else if (s->rt_stick >= s->step_ticks) {         /* (the slice's row is played: its next) */
            s->rt_stick = 0;
            s->rt_srow = (uint8_t)(s->rt_srow + 1 < F8_STEPS ? s->rt_srow + 1 : s->rt_row);
            play_slice(t, s->rt_phrase, s->rt_tsp, s->rt_srow);
        }
        /* (the cursor's own clock runs on below, silent) */
    } else s->rt_acc = 0;
    /* the performance gate: the live row's note struck again at a short rate, hard-cut each time -- the
     * stutter (1/32's three ticks: struck, cut, struck) */
    if (s->perf_gate && s->phrase != F8_NONE && s->note != F8_NONE) {
        /* (counted from the row's start, not the key's press, so it is on the grid however late the key is; not at the
         * row's end, where the next row's note is due) */
        if ((s->tick_in_step + 1) % 3 == 0 && s->tick_in_step + 1 < s->step_ticks) {
            const f8_step_t *st = &prj.phrases[s->phrase].s[s->step];
            if (st->note != F8_NONE && st->note != F8_NOTE_OFF) {
                int n = st->note;           /* (the row's written note: trigger() adds the offsets itself -- struck from
                                             * the sounding pitch they were added twice, and again at every strike) */
                if (n > 127) n = 127;
                track_note_kill(t);
                int8_t no_chd[1] = { 0 };
                s->inst_trig = 0;           /* (a stutter of the note sounding: what the commands set holds) */
                trigger(t, n, s->vel, no_chd, 0, 0);
            }
        }
    }
    /* the step clock */
    if (++s->tick_in_step >= s->step_ticks) {
        if (s->row_only) {              /* player_play_row's row has had its step: its note ends, nothing follows */
            s->row_only = 0; s->playing = 0; s->arp_on = 0; s->pend_on = 0;
            track_note_off(t);
            row_t = F8_NONE;
            return;
        }
        if (q_kind != PM_STOP && prj.quantize && s->step + 1 < F8_STEPS && (s->step + 1) % prj.quantize == 0) {
            q_fire = 1; return;         /* (LIVE QUANTIZE's step: what was queued takes over, tick()) */
        }
        if (s->perf_dir) {              /* REVERSE: the notes' own playhead goes back a row, wrapping 0 to 15 in the
                                         * phrase it was pressed in; the cursor goes on forward underneath, silent
                                         * (as under a retrig, which wins when both are held), so the release
                                         * lands where the cursor would have been */
            s->rv_row = (uint8_t)((s->rv_row + F8_STEPS - 1) & 15);
            if (!s->perf_rt || s->rt_wait) play_slice(t, s->rv_phrase, s->rv_tsp, s->rv_row);
        }
        advance_step(t);
        if (q_fire) return;             /* (what was queued takes over: tick()) */
        if (s->playing) start_step(t);
    }
}

/* one track, the chain (m PM_CHAIN) or the phrase (PM_PHRASE) id looping on it, from its first step: PLAY's in
 * the chain and phrase views, and the queue's. 1: it plays (the chain or phrase had something) */
static int track_start_one(int t, int m, int id)
{
    track_t *s = &tr[t];
    track_silence(t);
    s->groove = 0; s->gpos = 0; s->loops = 0; s->hop_on = 0; s->sca_on = 0; s->crd = F8_NONE;   /* (the SCA: the start's own commands
                                                                               * set it; across the start's phrases it carries, as the other state does) */
    memset(s->rep_on, 0, 3);
    s->sync_req = 0;
    if (m == PM_CHAIN) {
        s->chain = (uint8_t)id; s->chain_pos = 0;
        s->phrase = prj.chains[s->chain].phrase[0]; s->tsp = prj.chains[s->chain].tsp[0];
    } else {
        s->chain = F8_NONE; s->chain_pos = 0; s->phrase = (uint8_t)id; s->tsp = 0;
    }
    s->step = eff_rot(s);
    s->playing = s->phrase != F8_NONE;
    if (s->playing) start_step(t);
    return s->playing;
}

static void track_start_song(int t, int row);
static void clock_msg(int st);
static void filt_tick(void);
static void beat_block(void);
static void tick(void)
{
    filt_tick();                        /* (a held filter sweeps on the song's own clock) */
    for (int t = 0; t < F8_TRACKS; t++) {
        tick_track(t);
        if (q_fire) break;
    }
    if (q_fire) {                       /* a phrase ended with something queued: it starts on this tick, the one
                                         * the next step would have started on, so the time runs on unbroken (no
                                         * clock START: the clock never stopped). The song: every track from its
                                         * row. A chain or a phrase: that track alone, the others ended (as PLAY
                                         * in its view) */
        int k0 = q_kind, t0 = q_t, id = q_id;
        q_kind = PM_STOP; q_fire = 0;
        for (int k = 0; k < F8_TRACKS; k++) { tr[k].playing = 0; tr[k].arp_on = 0; tr[k].pend_on = 0; tr[k].row_only = 0; }
        row_t = F8_NONE;
        mode = (uint8_t)k0;
        if (k0 == PM_SONG) for (int k = 0; k < F8_TRACKS; k++) track_start_song(k, id);
        else {
            for (int k = 0; k < F8_TRACKS; k++) if (k != t0) track_note_off(k);
            if (!track_start_one(t0, k0, id)) { mode = PM_STOP; clock_msg(0xFC); }
        }
    }
}

/* ---- starting and stopping ---- */
/* The row track t starts on when the song starts from row: that one, or, its cell there empty, the top of its
 * nearest run of chains above -- the run it would be looping had the song come down to this row (next_phrase_row:
 * a track whose chains end goes back to its run's top). It used to stay silent for good: the song started from row
 * 01 left out every track with one chain, on row 00. Not past a row empty on every track: that ends a section of
 * the song, and the one above it is other music. Nothing above: row itself (the track does not play). */
static int song_start_row(int t, int row)
{
    int r = row;
    while (prj.song[r][t] == F8_NONE) {
        int any = 0;
        for (int k = 0; k < F8_TRACKS; k++) any |= prj.song[r][k] != F8_NONE;
        if (!any || r == 0) return row;
        r--;
    }
    if (r != row) while (r > 0 && prj.song[r - 1][t] != F8_NONE) r--;
    return r;
}
static void track_start_song(int t, int row)
{
    row = song_start_row(t, row);
    track_t *s = &tr[t];
    track_silence(t);
    s->groove = 0; s->gpos = 0; s->loops = 0; s->hop_on = 0; s->sng_on = 0; s->sca_on = 0; s->crd = F8_NONE;   /* (the SCA: the start's own commands set it) */
    memset(s->rep_on, 0, 3);            /* (a REP live at the stop: the new song's steps set it) */
    s->sync_req = 0;
    s->song_row = (uint8_t)row;
    int top = row;
    while (top > 0 && prj.song[top - 1][t] != F8_NONE) top--;
    s->song_top = (uint8_t)top;
    s->chain = prj.song[row][t];
    s->chain_pos = 0;
    s->phrase = s->chain == F8_NONE ? F8_NONE : prj.chains[s->chain].phrase[0];
    s->tsp = s->chain == F8_NONE ? 0 : prj.chains[s->chain].tsp[0];
    s->step = eff_rot(s);
    s->playing = s->phrase != F8_NONE || s->chain != F8_NONE;   /* (an empty chain is a rest, still playing) */
    TAP(s->playing ? PT_CHAIN : PT_END, t, row, s->chain);
    if (s->playing) start_step(t);
}

static volatile uint8_t cut_req;        /* tracks whose notes mute or solo end (in the audio context) */
static volatile uint32_t inst_edits[(F8_INSTS + 31) / 32];   /* instruments edited since the last block: a bit each */
static void clock_msg(int st)
{
    /* F8 clock, FA start, FC stop. Never while the song follows an outside clock: echoing a clock back at the
     * master that sent it is how two devices end up chasing each other (PT/FM's own rule). */
    if (prj.clock_out && !ext_on) snd_midi_send(st, 0, 0);
}
static void transport_start(void)
{
    snd_midi_reset();                   /* (the bank, program and CC values again at the first notes) */
    tick_start = 1;
    play_tick_n = 0;                    /* (the place the outside clock is counted from) */
    clock_msg(0xFA);
}
static void stop_all(void)
{
    for (int t = 0; t < F8_TRACKS; t++) { tr[t].playing = 0; track_note_off(t); tr[t].arp_on = 0; tr[t].pend_on = 0; tr[t].row_only = 0; tr[t].sca_on = 0; tr[t].crd = F8_NONE; tr[t].sync_req = 0; }
    /* (the tracks' ROT is not here: it is performance state, like the transpose and a snapshot's parameters --
     * it stands until a command or a snapshot changes it, and a recalled snapshot's rotation has to survive
     * the stop_all every play start runs) */
    row_t = F8_NONE;
    q_kind = PM_STOP; q_fire = 0;
    mode = PM_STOP;
    fx_freeze(0);   /* (XRZ's: a frozen reverb does not outlive the playing) */
    scg_on = 0;   /* (the scales' state, as a track's SCA: a note entered stopped takes the project's scale, not
                   * the last phrase's; the commands that set them run again from their own phrases) */
}

static void song_start(int row)         /* the song from row, now */
{
    stop_all();
    transport_start();
    mode = PM_SONG;
    tick_acc_q8 = 0;
    cue_row = -1;
    for (int t = 0; t < F8_TRACKS; t++) track_start_song(t, row);
}

static void apply_requests(void)
{
    int r = rq;
    /* MIDI IN's notes and program changes, queued by the main loop */
    for (;;) {
        uint32_t q = me_r;
        uint8_t k, ch, a, b;
        if (q == me_w) break;
        k = me_ring[q & 31u].kind; ch = me_ring[q & 31u].chan;
        a = me_ring[q & 31u].a; b = me_ring[q & 31u].b;
        me_r = q + 1;
        if (k == ME_NOTE) midi_note(ch, a, b & 0x7Fu, (b & 0x80u) != 0);
        else midi_program(ch, a);
    }
    if (spos_on) {                      /* the song position, before the request: a STOP or CONTINUE with it in one block
                                         * then pauses or goes on from the new place */
        spos_on = 0;
        if (mode == PM_STOP) cue_row = spos_row; else song_start(spos_row);
    }
    if (r) {
        rq = RQ_NONE;
        if (r == RQ_CONT && mode == PM_STOP && cue_row >= 0) { r = RQ_SONG; rq_a = (uint8_t)cue_row; }
        if (r == RQ_QUEUE && mode == PM_STOP) {   /* stopped: what was queued at once, as PLAY in its view */
            r = rq_row == PM_SONG ? RQ_SONG : rq_row == PM_CHAIN ? RQ_CHAIN : RQ_PHRASE;
            if (r == RQ_SONG) rq_a = rq_b;  /* (the song's row) */
        }
        if (r == RQ_STOP) {
            int was = mode != PM_STOP;
            if (was) clock_msg(0xFC);
            stop_all();
            /* (the performance effects end with a real stop: a reverse latched by a recorded command whose off
             * was deleted, a send a command maxed, a retrig -- nothing outlives the playing, and the next start
             * runs its commands' state fresh, as the SCA's do. A hold set before the start stands (the key is
             * physically held), a pause keeps its state, and a queued start runs on without a break) */
            if (was) player_perf_off();
        }
        else if (r == RQ_PAUSE) {
            /* an outside transport's STOP: pause where the song is. It must NOT go through stop_all, which
             * clears every track's `playing` -- the positions are what a CONTINUE resumes from. Nothing
             * advances anyway, because the tick loop gates on mode != PM_STOP. */
            if (mode != PM_STOP) { pm_back = mode; mode = PM_STOP; for (int t = 0; t < F8_TRACKS; t++) track_note_off(t); }
            q_kind = PM_STOP;
        }
        else if (r == RQ_QUEUE && mode != PM_STOP) {   /* (at the next phrase's end: tick()) */
            q_kind = rq_row; q_t = rq_a < F8_TRACKS ? rq_a : 0; q_id = rq_b;
        }
        else if (r == RQ_ROW) {
            /* one phrase row on its track, the transport stopped: its note, velocity, instrument and commands, as
             * the row plays in the song (its instrument and velocity the ones it inherits, the UI's to say), for
             * one step -- the commands that take ticks (the table, DEL, RET, ARP, slides) running through it --
             * then its note released. No clock out and no mode: the song is not playing. Ignored while it is. */
            if (mode == PM_STOP && rq_a < F8_TRACKS && rq_b < F8_PHRASES) {
                int t = rq_a;
                track_t *s = &tr[t];
                if (row_t != F8_NONE && row_t != t) { tr[row_t].playing = 0; tr[row_t].row_only = 0; track_note_off(row_t); }
                track_silence(t);
                s->groove = 0; s->gpos = (uint8_t)(rq_row & 15); s->loops = 0; s->hop_on = 0; s->sca_on = 0; s->crd = F8_NONE;
                memset(s->rep_on, 0, 3);
                s->chain = F8_NONE; s->chain_pos = 0; s->phrase = rq_b; s->tsp = 0; s->step = (uint8_t)(rq_row & 15);
                s->inst = (uint8_t)(rq_inst & 0x7F); s->vel = (uint8_t)(rq_vel & 0x7F);
                s->playing = 1; s->row_only = 1; row_t = (uint8_t)t;
                s->tick_in_step = 0;
                int n = step_ticks_of(s);
                s->step_ticks = (uint8_t)(n ? n : 6);
                tick_acc_q8 = 0;
                play_step(t, &prj.phrases[s->phrase].s[s->step], 0);
            }
        }
        else if (r == RQ_CONT) {
            if (mode == PM_STOP && pm_back) { mode = pm_back; tick_acc_q8 = 0; play_tick_n = 0; }
        }
        else if (r == RQ_SONG) song_start(rq_a);
        else if (r == RQ_CHAIN || r == RQ_PHRASE) {
            cue_row = -1;
            stop_all();
            transport_start();
            mode = r == RQ_CHAIN ? PM_CHAIN : PM_PHRASE;
            tick_acc_q8 = 0;
            if (!track_start_one(rq_a, mode, rq_b)) { mode = PM_STOP; clock_msg(0xFC); }
        }
    }
    for (int w = 0; w < (F8_INSTS + 31) / 32; w++) {   /* instruments edited: their sounding notes take the edit */
        uint32_t b = inst_edits[w];
        if (!b) continue;
        inst_edits[w] = 0;
        for (int i = 0; i < 32; i++)
            if (b & (1u << i) && w * 32 + i < F8_INSTS) {
                snd_inst_refresh(w * 32 + i, &prj.insts[w * 32 + i]);
                hyper_rechord(w * 32 + i);
            }
    }
    if (cut_req) {                      /* mute, solo: the tracks left out end their notes (MIDI OUT's too) */
        uint8_t c = cut_req;
        cut_req = 0;
        for (int t = 0; t < F8_TRACKS; t++) if (c & (1u << t)) track_note_off(t);
    }
    if (prev_seq != prev_seen) {
        prev_seen = prev_seq;
        if (prev_on) {
            co_silence(&keys_co);         /* (a second key while one is held: the first chord ends, no overlap) */
            if (prev_track < F8_TRACKS) {
                track_t *s = &tr[prev_track];
                if (!s->playing) {
                    int8_t st[CHORD_MAX];
                    int crd;
                    int sn = keys_steps(prev_track, st, &crd);
                    s->inst = prev_inst;
                    trigger(prev_track, prev_note, prev_vel, st, sn, crd);
                }
                else keys_note_on(prev_inst);
            } else if (prev_aud) {          /* (an instrument heard from the library: a HYPERSYN its own chord) */
                snd_note_on(SND_KEYS, &aud_buf[aud_k], F8_INSTS, prev_note, prev_vel);
                snd_vol_track(SND_KEYS, keys_vt);
                if (aud_buf[aud_k].type == IT_HYPERSYN)
                    hyper_chord_on(SND_KEYS, F8_NONE, &aud_buf[aud_k], prev_note, 0, 0, 0);
            }
            else
                keys_note_on(prev_inst);
        } else {
            snd_note_off(SND_KEYS);
            co_silence(&keys_co);
            if (prev_track < F8_TRACKS && !tr[prev_track].playing) track_note_off(prev_track);
        }
    }
    if (prj.tempo && tick_frames_q8 != (uint32_t)(((uint64_t)PLAT_RATE * 60 * 256) / ((uint32_t)prj.tempo * F8_PPQ)))
        set_tempo(prj.tempo);
}

void player_play_song(int row) { rq_a = (uint8_t)row; rq = RQ_SONG; }
void player_play_chain(int track, int chain) { rq_a = (uint8_t)track; rq_b = (uint8_t)chain; rq = RQ_CHAIN; }
void player_play_phrase(int track, int phrase) { rq_a = (uint8_t)track; rq_b = (uint8_t)phrase; rq = RQ_PHRASE; }
void player_play_row(int track, int phrase, int row, int inst, int vel)
{
    rq_a = (uint8_t)track; rq_b = (uint8_t)phrase; rq_row = (uint8_t)row; rq_inst = (uint8_t)inst; rq_vel = (uint8_t)vel;
    rq = RQ_ROW;
}
void player_queue(int kind, int track, int id)
{
    rq_row = (uint8_t)kind; rq_a = (uint8_t)track; rq_b = (uint8_t)id;
    rq = RQ_QUEUE;
}
void player_queue_song(int row) { player_queue(PM_SONG, 0, row); }
void player_stop(void) { rq = RQ_STOP; }
void player_pause(void) { rq = RQ_PAUSE; }
void player_continue(void) { rq = RQ_CONT; }
void player_song_pos(int row) { spos_row = (uint8_t)row; spos_on = 1; }
void player_preview(int inst, int note, int on)
{
    if (on && !settings.keys_on) return;   /* (the settings': the keys make no sound; a release still ends the note) */
    prev_aud = 0;
    /* a release keeps the track the note was played on (player_preview_on_track's): its voice is the one to end.
     * It used to be cleared here, so a key released in the phrase view, the song stopped, ended only the keys'
     * voice -- the track's note held on at its sustain, and its release never ran */
    if (on) prev_track = F8_NONE;
    prev_inst = (uint8_t)inst; prev_note = (uint8_t)note; prev_on = (uint8_t)on; prev_seq++;
}
void player_keys_chord(int track, const f8_fx_t *fx)
{
    keys_vt = (uint8_t)(track >= 0 && track < F8_TRACKS ? track : F8_NONE);   /* (a chord or none: the fader) */
    uint8_t k = (uint8_t)(kc_k ^ 1);
    keys_chord_t *c = &kc_buf[k];
    if (fx && track >= 0 && track < F8_TRACKS && chord_cmds(fx, c->fx) > 0) c->track = (uint8_t)track;
    else { memset(c->fx, 0, sizeof c->fx); c->track = F8_NONE; }
    if (c->track == kc_buf[kc_k].track && !memcmp(c->fx, kc_buf[kc_k].fx, sizeof c->fx)) return;   /* (the same:
                                                                                                  * no flip) */
    kc_k = k;
}
void player_preview_vol(uint8_t v) { prev_vel = v ? v : F8_VEL_DEFAULT; }
/* SETTINGS' METRONOME: its level (0: off), set from the main loop; the tick sounds it on the beat (player_audio) */
static volatile uint8_t metro_lv;
void player_metronome(uint8_t level) { metro_lv = level; }
void player_preview_on_track(int track, int inst, int note)
{
    if (!settings.keys_on) return;
    prev_aud = 0;
    prev_inst = (uint8_t)inst; prev_note = (uint8_t)note; prev_on = 1; prev_track = (uint8_t)track; prev_seq++;
}
void player_audition(const f8_inst_t *in, int note, int on)
{
    if (!settings.keys_on) return;
    if (on && in) { uint8_t k = (uint8_t)(aud_k ^ 1); aud_buf[k] = *in; aud_k = k; }
    prev_aud = 1;
    prev_note = (uint8_t)note; prev_on = (uint8_t)on; prev_track = F8_NONE; prev_seq++;
}
void player_inst_changed(int inst)
{
    if (inst >= 0 && inst < F8_INSTS) inst_edits[inst >> 5] |= 1u << (inst & 31);
}
void player_mute(int track, int on) { tr[track].mute = (uint8_t)on; if (on) cut_req |= (uint8_t)(1u << track); }
void player_solo(int track)
{
    solo = solo == track ? F8_NONE : (uint8_t)track;
    if (solo != F8_NONE) cut_req |= (uint8_t)~(1u << solo);
}
int player_muted(int track) { return tr[track].mute; }
int player_soloed(int track) { return solo == track; }

void player_all_on(void)
{
    for (int t = 0; t < F8_TRACKS; t++) tr[t].mute = 0;
    solo = F8_NONE;
}

/* ---- snapshots (player.h): the performance parameters, in RAM ----
 * Save reads the state where it lives -- prj's fields and the player's own runtime (the mutes, the solo, the
 * SCA and SCG) -- and load writes it back the same way the commands and player_mute/player_solo do (cut_req for
 * the notes a mute or a solo ends). The scales' runtime is what a stop clears, so a snapshot of a live set is
 * saved while it plays; loading one brings the state back whenever. */
static f8_snap_t snap;                      /* the one snapshot */
static uint8_t snap_has;                     /* 1: one is saved */

/* the instruments a session uses: each track's own, then the ones the project's phrases name, in the order
 * found, each once; the count (up to the array's length), F8_PHRASES x F8_STEPS is a fast scan and a slot is
 * saved on a button, not per block */
/* a command PERF REC writes: the row carries a recorded effect, so the snapshot carries the row */
static int snap_rec_cmd(uint8_t cmd)
{
    return cmd == FX_CHO || cmd == FX_DEL_SEND || cmd == FX_REV || cmd == FX_OCT ||
           cmd == FX_RVR || cmd == FX_GTG || cmd == FX_BND || cmd == FX_SCU ||
           cmd == FX_FLS || cmd == FX_RTG || cmd == FX_SMX;
}

static int snap_inst_scan(uint8_t *id, int max)
{
    int n = 0;
    for (int pass = 0; pass < 2 && n < max; pass++) {
        for (int i = 0; i < F8_INSTS && n < max; i++) {
            int use = 0;
            if (pass == 0) {
                for (int t = 0; t < F8_TRACKS && !use; t++) use = tr[t].inst == i;
            } else {
                for (int p = 0; p < F8_PHRASES && !use; p++)
                    for (int s = 0; s < F8_STEPS; s++)
                        if (prj.phrases[p].s[s].inst == i) { use = 1; break; }
            }
            if (!use) continue;
            int seen = 0;
            for (int k = 0; k < n; k++) seen |= id[k] == i;
            if (!seen) id[n++] = (uint8_t)i;
        }
    }
    return n;
}

/* ---- the performance effects: held per track, the sends held per instrument's send ---- */
static uint32_t perf_bits[F8_TRACKS];        /* the PERF_* bits each track holds */
static void filt_sync(void);                 /* (the master filter's holders, below player_perf) */

void player_snap_save(void)
{
    f8_snap_t *s = &snap;
    s->tempo = prj.tempo;
    s->transpose = prj.transpose;
    s->mute = 0;
    for (int t = 0; t < F8_TRACKS; t++) {
        if (tr[t].mute) s->mute |= (uint8_t)(1u << t);
        s->sca_on[t] = tr[t].sca_on; s->sca_key[t] = tr[t].sca_key; s->sca_scale[t] = tr[t].sca_scale;
        s->rot[t] = tr[t].rot;
        s->perf[t] = perf_bits[t];
        s->rt_held[t] = tr[t].perf_rt_held; s->rt[t] = tr[t].perf_rt; s->rt_row[t] = tr[t].rt_row;
    }
    s->solo = solo;
    s->key = prj.key; s->scale = prj.scale;
    s->djf = prj.djf; s->lim = prj.lim; s->ott = prj.ott;
    s->scg_on = scg_on; s->scg_key = scg_key; s->scg_scale = scg_scale;
    s->vol_main = prj.vol_main;
    for (int t = 0; t < F8_TRACKS; t++) s->vol_track[t] = prj.vol_track[t];
    s->vol_cho = prj.vol_cho; s->vol_del = prj.vol_del; s->vol_rev = prj.vol_rev;
    s->soft_clip = prj.soft_clip; s->lim_atk = prj.lim_atk; s->lim_rel = prj.lim_rel;
    s->dj_res = prj.dj_res; s->dj_type = prj.dj_type; s->ott_time = prj.ott_time; s->ott_color = prj.ott_color;
    for (int b = 0; b < EQ_BANDS; b++) {
        s->eq_gain[b] = prj.eq_gain[b]; s->eq_freq[b] = prj.eq_freq[b];
        s->eq_q[b] = prj.eq_q[b]; s->eq_type[b] = prj.eq_type[b]; s->eq_mode[b] = prj.eq_mode[b];
    }
    memcpy(s->fx_p, prj.fx_p, sizeof s->fx_p);
    uint8_t id[SNAP_INSTS];
    int n = snap_inst_scan(id, SNAP_INSTS);
    s->n_insts = (uint8_t)n;
    for (int k = 0; k < n; k++) { s->insts[k].id = id[k]; s->insts[k].in = prj.insts[id[k]]; }
    /* the rows of the phrases the song can reach -- its rows' chains name them -- and of any holding a
     * recorded performance command. PERF REC's output is performance state as much as a held effect is, and
     * the mode's own entry snapshot takes the song's phrases BEFORE anything is recorded: a recall then undoes
     * a recording session whole -- the commands and the lines added after the save alike */
    s->n_phr = 0;
    for (int r = 0; r < F8_SONG_ROWS && s->n_phr < SNAP_PHRS; r++)   /* (the song's: its rows' chains name
                                                                      * the phrases it can reach) */
        for (int t = 0; t < F8_TRACKS && s->n_phr < SNAP_PHRS; t++) {
            uint8_t c = prj.song[r][t];
            if (c == F8_NONE || c >= F8_CHAINS) continue;
            for (int k = 0; k < F8_STEPS; k++) {
                uint8_t p = prj.chains[c].phrase[k];
                if (p == F8_NONE || p >= F8_PHRASES) continue;
                int seen = 0;
                for (int q = 0; q < s->n_phr; q++) if (s->phr_id[q] == p) seen = 1;
                if (seen) continue;
                s->phr_id[s->n_phr] = p;
                memcpy(s->phr_rows[s->n_phr], prj.phrases[p].s, sizeof s->phr_rows[0]);
                s->n_phr++;
                if (s->n_phr >= SNAP_PHRS) break;
            }
        }
    for (int p = 0; p < F8_PHRASES && s->n_phr < SNAP_PHRS; p++) {   /* (and any phrase already holding a
                                                                      * recorded command: a recording made
                                                                      * before the save stands and comes back) */
        int seen = 0, hit = 0;
        for (int q = 0; q < s->n_phr; q++) if (s->phr_id[q] == p) seen = 1;
        if (seen) continue;
        for (int r = 0; r < F8_STEPS && !hit; r++)
            for (int k = 0; k < 3; k++)
                if (snap_rec_cmd(prj.phrases[p].s[r].fx[k].cmd)) { hit = 1; break; }
        if (!hit) continue;
        s->phr_id[s->n_phr] = (uint8_t)p;
        memcpy(s->phr_rows[s->n_phr], prj.phrases[p].s, sizeof s->phr_rows[0]);
        s->n_phr++;
    }
    snap_has = 1;
}

int player_snap_has(void) { return snap_has; }

void player_perf(int track, uint32_t bits, int on)
{
    if (track < 0 || track >= F8_TRACKS) return;
    track_t *s = &tr[track];
    uint32_t old = perf_bits[track];
    perf_bits[track] = on ? old | bits : old & ~bits;
    /* the octaves: the shift from the bits' state (both held: none), through track_pitch's sum */
    if (bits & (PERF_OCTUP | PERF_OCTDN)) {
        int oct = 0;
        if (perf_bits[track] & PERF_OCTUP) oct += 24;
        if (perf_bits[track] & PERF_OCTDN) oct -= 24;
        s->perf_oct = (int8_t)oct;
    }
    /* the bend: the same recompute -- held, the track's pitch glides at the rate tick() adds; let go, it
     * snaps back where it was (the M8 wheel's spring). pbn is MIDI bend's own lane: the keys drive it while
     * they are held */
    if (bits & (PERF_BENDUP | PERF_BENDDN)) {
        int dir = 0;
        if (perf_bits[track] & PERF_BENDUP) dir += 32;
        if (perf_bits[track] & PERF_BENDDN) dir -= 32;
        s->pbn = (int8_t)dir;
        if (!dir) s->bend_q8 = 0;                 /* (both gone: the snap back) */
    }
    /* the scale: held, the track plays the scale above the one active; let go, its SCA clears (the project's
     * or the song's takes over again, as a command's FF does) */
    if (bits & PERF_SCALE) {
        if (on) {
            uint8_t key, scale;
            sc_active(track, &key, &scale);
            s->sca_key = key; s->sca_scale = (uint8_t)((scale + 1) & 15); s->sca_on = 1;
        } else s->sca_on = 0;
    }
    if (bits & PERF_REVR) {
        s->perf_dir = on ? -1 : 0;
        if (on) { s->rv_row = s->step; s->rv_phrase = s->phrase; s->rv_tsp = s->tsp; }   /* (the row sounding now is
                                                  * left to ring: the first step back is at the next boundary) */
    }
    if (bits & PERF_MUTE) {                       /* the momentary mute: the cursor runs on, nothing sounds; the
                                                   * sounding notes end at the press, the release lets the next
                                                   * note in (the rows are never held back) */
        s->perf_mute = on;
        if (on) cut_req |= (uint8_t)(1u << track);
    }
    if (bits & PERF_GATE) s->perf_gate = on;
    /* (the sends, the wobble and the chop are the bits alone: beat_block tells the voices) */
    /* the master filter: held, the DJ filter closes low or opens high over the whole mix; the first holder
     * saves what was there and the last lets it back -- as the sends' bases do. (The filter is the master's,
     * not the track's: two tracks holding it together still leave one filter.) */
    if (bits & (PERF_LPF | PERF_HPF)) filt_sync();
}

static uint8_t filt_on;                    /* a filter hold is live (the saved base is meaningful) */
static uint8_t filt_saved;                 /* prj.djf as it was before the first hold */
static uint8_t filt_kind;                  /* 1 low-pass, 2 high-pass held now (0 none) */
static uint16_t filt_pos;                  /* ticks into the held sweep */
/* the held filter's cutoff, pos ticks in: it starts open (7F low-pass, 81 high-pass) and runs to its setting
 * over PERF_SWEEP_TICKS -- one bar of the song's own clock, so the sweep follows the tempo -- and stays there
 * while held. The cutoff scale is the DJ filter's own log one: a linear run here is a musical sweep. (The
 * song's clock: stopped, a held filter stands at its start) */
static uint8_t filt_djf(int kind, int pos)
{
    if (pos > PERF_SWEEP_TICKS) pos = PERF_SWEEP_TICKS;
    if (kind == 1) return (uint8_t)(0x7F - (0x7F - PERF_DJF_LPF) * pos / PERF_SWEEP_TICKS);
    return (uint8_t)(0x81 + (PERF_DJF_HPF - 0x81) * pos / PERF_SWEEP_TICKS);
}
static void filt_tick(void)
{
    if (!filt_kind || filt_pos >= PERF_SWEEP_TICKS) return;
    filt_pos++;
    prj.djf = filt_djf(filt_kind, filt_pos);
}
/* What follows the beat within a tick, a block at a time (1.5 ms): the wobble and the chop. Both are read off the
 * transport's own place, not the key's press, so they fall on the metronome's beat however late the key is.
 *   The wobble: the track's own filter open on each 1/4, 1/8 or 1/16 and closing by the next (voice.c). The fastest
 * held is the one heard.
 *   The chop: the track's voices silent for the second half of each 1/16. The effects' tails ring on.
 *   Stopped, there is no beat: the filter stands open and nothing is chopped. */
static void beat_block(void)
{
    uint32_t pos = 0;                      /* ticks into the bar, Q8 */
    if (mode != PM_STOP) {
        uint32_t tf = tick_frames_q8 ? tick_frames_q8 : 1, left = tick_acc_q8 < 0 ? 0 : (uint32_t)tick_acc_q8;
        if (left > tf) left = tf;
        /* (play_tick_n is the tick to come, `left` frames away) */
        pos = (((play_tick_n % 96u) + 96u) << 8) - (uint32_t)(((uint64_t)left << 8) / tf);
    }
    uint8_t chop = 0;
    const int shut = pos % (6u << 8) >= 3u << 8;
    for (int t = 0; t < F8_TRACKS; t++) {
        const uint32_t b = perf_bits[t], w = b & PERF_WOB16 ? 6u << 8 : b & PERF_WOB8 ? 12u << 8 : b & PERF_WOB4 ? 24u << 8 : 0;
        snd_send_max(t, (int)(b & (PERF_CHO | PERF_DEL | PERF_REV)));
        snd_wob(t, w ? (int)(pos % w * 256u / w) : -1);
        if (shut && b & PERF_CHOP) chop |= (uint8_t)(1u << t);
    }
    snd_chop(chop);
}
static void filt_sync(void)
{
    int lpf = 0, hpf = 0;
    for (int t = 0; t < F8_TRACKS; t++) {
        if (perf_bits[t] & PERF_LPF) lpf = 1;
        if (perf_bits[t] & PERF_HPF) hpf = 1;
    }
    if ((lpf || hpf) && !filt_on) { filt_on = 1; filt_saved = prj.djf; }
    if (!filt_on) return;
    /* the master's own scale: 00-7F low-pass (the lower, the tighter), 80 off, 80-FF high-pass */
    int kind = lpf ? 1 : hpf ? 2 : 0;
    if (kind != filt_kind) { filt_kind = (uint8_t)kind; filt_pos = 0; }   /* (a new hold: its sweep from the top) */
    prj.djf = kind ? filt_djf(kind, filt_pos) : filt_saved;
    if (!kind) filt_on = 0;
}

void player_perf_off(void)
{
    for (int t = 0; t < F8_TRACKS; t++) {
        uint32_t b = perf_bits[t];
        if (b) {
            player_perf(t, b, 0);                      /* (restores the sends, the octave, the bend, the scale
                                                        * and the filter the bits hold) */
            perf_bits[t] = 0;
        }
        tr[t].perf_oct = 0;
        tr[t].pbn = 0; tr[t].bend_q8 = 0;
        player_perf_retrig(t, PERF_RT_ALL, 0);
    }
    filt_sync();
}

/* ---- the retrigs: held per track, the rate the last key pressed sounding ---- */
void player_perf_retrig(int track, uint8_t divs, int on)
{
    if (track < 0 || track >= F8_TRACKS) return;
    track_t *s = &tr[track];
    if (divs != PERF_RT_ALL && (divs < PERF_RT32 || divs > PERF_RT4T)) return;
    uint8_t bit = divs == PERF_RT_ALL ? 0x3F : (uint8_t)(1u << (divs - 1));   /* (the held mask is a bit a rate; the
                                                                              * sounding rate an index into RT_TICKS) */
    if (on) {
        if (divs == PERF_RT_ALL) return;
        s->perf_rt_held |= bit;
        if (s->perf_rt && !s->rt_wait) {
            /* a rate over one sounding: the slice stays where it is, the new rate's window counted from the
             * same start, so the change lands on the grid it already plays */
            s->perf_rt = divs;
            s->rt_acc = (uint8_t)(s->rt_acc % RT_TICKS[s->perf_rt]);
            return;
        }
        s->perf_rt = divs;                           /* (the last key pressed sounds) */
        /* a row with no note: armed, the cursor plays on (heard) to the next row with one, which starts the
         * slice (start_step) -- a press on the gap before a note needs no precise timing */
        s->rt_wait = s->phrase == F8_NONE || !row_has_note(s->phrase, s->step);
        s->rt_row = s->step;                         /* (the row the cursor is on now: the slice starts there) */
        s->rt_phrase = s->phrase; s->rt_tsp = s->tsp;
        /* No strike at the press: the row is already sounding from its own start, so the slice begins as if
         * it had started WITH the row -- its window and its playhead counted from the row's first tick -- and
         * the first retrig lands on the grid the rate makes from there, never a second attack on top of the
         * one sounding (a partial overlap), never off the row's own clock */
        s->rt_stick = s->tick_in_step; s->rt_srow = s->rt_row;
        s->rt_acc = (uint8_t)(s->tick_in_step % RT_TICKS[s->perf_rt]);
    } else {
        s->perf_rt_held &= (uint8_t)~bit;
        if (divs == PERF_RT_ALL || s->perf_rt == divs) {   /* (the sounding one let go: the next still held, or none) */
            uint8_t next = s->perf_rt_held;
            uint8_t r = 0;
            while (next && !(next & 1)) { next >>= 1; r++; }   /* (the lowest held rate) */
            s->perf_rt = next ? (uint8_t)(r + 1) : 0;
            if (s->perf_rt && !s->rt_wait) s->rt_acc = (uint8_t)(s->rt_acc % RT_TICKS[s->perf_rt]);   /* (the slice
                                                       * plays on at the held rate, on its grid) */
            else s->rt_acc = 0;
            if (!s->perf_rt) s->rt_wait = 0;
        }
    }
}

int player_rt(int track) { return track >= 0 && track < F8_TRACKS ? tr[track].perf_rt : 0; }

int player_perf_bits(int track) { return track >= 0 && track < F8_TRACKS ? perf_bits[track] : 0; }

int player_oct(int track) { return track >= 0 && track < F8_TRACKS ? tr[track].perf_oct : 0; }

void player_snap_clear(void)             /* another project in (a load, a new song) */
{
    snap_has = 0;                       /* (the snapshot is the old one's rows and instruments) */
    /* and the holds: they restore bases of the old project's instruments and filter. What a held key would put back
     * is not in this project; what acts on the track (gate, reverse, mute, octave, bend) is let go, the filter
     * is only forgotten */
    for (int t = 0; t < F8_TRACKS; t++) {
        uint32_t keep = PERF_LPF | PERF_HPF;
        if (perf_bits[t] & ~keep) player_perf(t, perf_bits[t] & ~keep, 0);
        perf_bits[t] = 0;
        tr[t].perf_oct = 0;
        player_perf_retrig(t, PERF_RT_ALL, 0);
    }
    filt_on = 0; filt_kind = 0; filt_pos = 0;
}

void player_sync(int track)
{
    if (track < 0 || track >= F8_TRACKS) return;
    track_t *s = &tr[track];
    /* what held the track ends first: the reverse, gate, freeze, the octaves, the retrigs -- a track stuck
     * in a slice can never reach its phrase's end, and the end is where the restart lands */
    uint32_t b = perf_bits[track];
    if (b) player_perf(track, b, 0);
    player_perf_retrig(track, PERF_RT_ALL, 0);
    if (!s->playing || s->phrase == F8_NONE) return;
    /* the phrase plays its row out and starts again from its top, in time: the same cell, the chain unbroken,
     * the restart landing on the beat the phrase's end falls on -- a snap mid-phrase would leave the track
     * out of phase with the song row it is meant to rejoin */
    s->sync_req = 1;
}

int player_snap_load(void)
{
    if (!snap_has) return -1;
    const f8_snap_t *s = &snap;
    /* the live effects first: recall undoes whatever is held now and redoes what the save held. The sends'
     * bases come back through player_perf_off's restores, and the re-applied bits save them afresh; a save
     * taken with nothing held recalls to a clean performance. */
    player_perf_off();
    for (int t = 0; t < F8_TRACKS; t++) {
        if (s->perf[t]) player_perf(t, s->perf[t], 1);
        if (s->rt[t]) {
            for (int r = PERF_RT32; r <= PERF_RT4T; r++)      /* (the keys held, then the one sounding as the last pressed) */
                if (s->rt_held[t] >> (r - 1) & 1) player_perf_retrig(t, (uint8_t)r, 1);
            player_perf_retrig(t, (uint8_t)s->rt[t], 1);
            tr[t].rt_row = s->rt_row[t];               /* (the row it was re-triggering from, not the one now) */
            tr[t].rt_srow = tr[t].rt_row; tr[t].rt_stick = 0; tr[t].rt_wait = 0;
            tr[t].rt_phrase = tr[t].phrase; tr[t].rt_tsp = tr[t].tsp;
        }
    }
    prj.tempo = s->tempo;
    prj.transpose = s->transpose;
    prj.key = s->key; prj.scale = s->scale;
    prj.djf = s->djf; prj.lim = s->lim; prj.ott = s->ott;
    filt_sync();                               /* (a filter held over the recall keeps its hold: the re-applied
                                                * bits' value goes back over the snapshot's djf) */
    for (int t = 0; t < F8_TRACKS; t++) {
        tr[t].mute = (uint8_t)(s->mute >> t & 1);
        if (tr[t].mute) cut_req |= (uint8_t)(1u << t);   /* (as player_mute: the sounding notes end) */
        tr[t].sca_on = s->sca_on[t]; tr[t].sca_key = s->sca_key[t]; tr[t].sca_scale = s->sca_scale[t];
        tr[t].rot = s->rot[t];
    }
    solo = s->solo;
    if (solo != F8_NONE) cut_req |= (uint8_t)~(1u << solo);   /* (as player_solo) */
    scg_on = s->scg_on; scg_key = s->scg_key; scg_scale = s->scg_scale;
    prj.vol_main = s->vol_main;
    for (int t = 0; t < F8_TRACKS; t++) prj.vol_track[t] = s->vol_track[t];
    prj.vol_cho = s->vol_cho; prj.vol_del = s->vol_del; prj.vol_rev = s->vol_rev;
    prj.soft_clip = s->soft_clip; prj.lim_atk = s->lim_atk; prj.lim_rel = s->lim_rel;
    prj.dj_res = s->dj_res; prj.dj_type = s->dj_type; prj.ott_time = s->ott_time; prj.ott_color = s->ott_color;
    for (int b = 0; b < EQ_BANDS; b++) {
        prj.eq_gain[b] = s->eq_gain[b]; prj.eq_freq[b] = s->eq_freq[b];
        prj.eq_q[b] = s->eq_q[b]; prj.eq_type[b] = s->eq_type[b]; prj.eq_mode[b] = s->eq_mode[b];
    }
    memcpy(prj.fx_p, s->fx_p, sizeof prj.fx_p);
    for (int k = 0; k < s->n_insts && k < SNAP_INSTS; k++) {
        uint8_t id = s->insts[k].id;
        if (id >= F8_INSTS) continue;
        prj.insts[id] = s->insts[k].in;
        player_inst_changed(id);               /* (a sounding note takes the recalled sound) */
    }
    for (int k = 0; k < s->n_phr && k < SNAP_PHRS; k++)   /* (the recorded commands go back as they were: a
                                                         * recording made after the save is undone, one before
                                                         * it stands -- the rows come back either way) */
        if (s->phr_id[k] < F8_PHRASES)
            memcpy(prj.phrases[s->phr_id[k]].s, s->phr_rows[k], sizeof s->phr_rows[k]);
    return 0;
}

void player_view(player_view_t *v) { *v = view; }
void player_peak_clear(void) { view.mix_peak = 0; view.clip = 0; memset(view.scope, 0, sizeof view.scope); view.scope_n = 0; }

/* ---- the audio ---- */
/* The tick while an outside clock drives the song: its length, and the lock onto the clock. The clock's own
 * place is its count since START/CONTINUE (one clock is one tick: the M8's PPQ and F8_PPQ are both 24) plus
 * the time since its last one; the player's is the ticks it has played plus the part of the one in hand. Their
 * difference shortens or lengthens the next ticks a little -- about 4% a tick apart, 5% at most -- which is what
 * holds the rows ON the clock over minutes instead of drifting from it: F8 Tracker measured 2 ms after 90 s against
 * 30 ms for a follower that only matches the tempo, and this smooths the clock's own jitter besides. A beat or
 * more apart is a jump, not drift, so the clock's place is simply taken. */
static int32_t ext_tick_step(void)
{
    uint32_t s1 = ext.seq, n, at_ms, per_us;
    if (s1 & 1u) return (int32_t)ext_tick_q8;
    n = ext.n; at_ms = ext.at_ms; per_us = ext.per_us;
    if (ext.seq != s1) return (int32_t)ext_tick_q8;         /* (written under us: the next block has it) */
    if (per_us < 500u) return (int32_t)ext_tick_q8;         /* (no clock measured yet: the last one stands) */
    uint32_t t = (uint32_t)(((uint64_t)per_us * PLAT_RATE * 256u) / 1000000u);
    if (t < 512u) t = 512u;
    if (t != ext_tick_q8) { ext_tick_q8 = t; snd_tick_frames(t); }   /* (the modulators follow the clock too) */
    uint32_t per_ms = per_us / 1000u;
    int32_t clk_q8 = (int32_t)((n << 8) + (per_ms ? (((plat_ms() - at_ms) << 8) / per_ms) : 0u));
    uint32_t tf = ext_tick_q8;
    int32_t acc = tick_acc_q8 > 0 ? tick_acc_q8 : 0;
    if ((uint32_t)acc > tf) acc = (int32_t)tf;         /* (a lengthened tick: the fraction does not go negative) */
    int32_t me_q8 = (int32_t)((play_tick_n << 8) + (((tf - (uint32_t)acc) << 8) / tf));
    int32_t err = clk_q8 - me_q8;
    if (err > 24 * 256 || err < -24 * 256) {                /* a beat or more: a jump, not drift */
        play_tick_n = n;
        tick_acc_q8 = (int32_t)tf;                          /* (take the clock's place) */
        err = 0;
    }
    int32_t c = err * 10;                                   /* ~4% a tick of error: 256 (Q8) x 10 = 3.9% */
    if (c > 3277) c = 3277;                                 /* 5% at most */
    if (c < -3277) c = -3277;
    return (int32_t)(((uint64_t)ext_tick_q8 * (uint32_t)(65536 - c)) >> 16);
}

#ifdef F8_STEMS
/* after a tick: the notes whose voices have ended, and the ones an arpeggio, a table or PIT has moved (the whole note: no
 * bend, no vibrato, no glide). A drum's or a sample's pitch is part of its sound: one hit stays one note */
static void tap_poll(void)
{
    for (int t = 0; t < F8_TRACKS; t++) {
        int det, again, ty = prj.insts[tr[t].inst].type, fresh = tap_new[t];
        tap_new[t] = 0;
        if (snd_active(t) && (ty == IT_DRUMSYN || ty == IT_SAMPLER)) {
            int slice, vel;
            snd_tap(t, &slice, &vel, &again);
            if (again && !fresh) { fresh = tap_on[t] = 1; TAP(PT_AGAIN, t, tap_note[t], vel | tr[t].inst << 8); }   /* (a SLI, a STA, a DMD with no note) */
            if (fresh && tap_on[t]) TAP(PT_SOUND, t, slice, ((tr[t].pit - tap_pit[t]) & 255) | (tr[t].fine_q8 / 2 & 255) << 8 | (vel & 127) << 16 | tr[t].inst << 23);
        }
        if (!tap_on[t]) continue;
        if (!snd_active(t)) { tap_off(t); continue; }
        if (ty == IT_DRUMSYN || ty == IT_SAMPLER) continue;
        int n = track_pitch(t, &det);
        n = n < 0 ? 0 : n > 127 ? 127 : n;
        if (n != tap_note[t]) { tap_note[t] = (uint8_t)n; TAP(PT_MOVE, t, n, 0); }
    }
}
#endif

static uint32_t st_max[5], st_worst;
static volatile uint8_t st_reset;
void player_cpu_reset(void) { st_reset = 1; }   /* (the audio context clears them, at its next half) */
void player_audio(int16_t *lr, int frames)
{
    uint32_t t0 = plat_us(), us_eq = 0, us_master = 0;
    snd_us_voices = snd_us_fx = 0;
    plat_c2_half();                     /* (this half's reverb blocks to core 2, when it is running: fx.c) */
    snd_midi_frame(0);
    snd_midi_flush();                   /* (what waited, before anything new) */
    apply_requests();
    memset(mix, 0, sizeof(int32_t) * 2 * (uint32_t)frames);
    for (int at = 0; at < frames; at += SND_BLOCK) {
        snd_midi_frame(at);
        if (mode != PM_STOP) {
            int32_t tq8 = ext_on ? ext_tick_step() : (int32_t)tick_frames_q8;
            if (tq8 < 64) tq8 = 64;
            tick_acc_q8 -= SND_BLOCK << 8;
            while (tick_acc_q8 <= 0) {
                clock_msg(0xF8);
                /* the metronome: every quarter (24 ticks, F8_PPQ) from the transport's start, the bar's first
                 * (every fourth) higher; into the analog out alone, never USB audio (plat_metro) */
                if (metro_lv && play_tick_n % 24u == 0) plat_metro(metro_lv, play_tick_n % 96u == 0);
#ifdef F8_STEMS
                if (player_end_tick && play_tick_n >= player_end_tick) { TAP(PT_STOP, 0, 0, 0); stop_all(); player_perf_off(); break; }
#endif
                if (tick_start) tick_start = 0; else tick();
#ifdef F8_STEMS
                tap_poll();
#endif
                play_tick_n++; tick_acc_q8 += tq8;
            }
            int any = 0;
            for (int t = 0; t < F8_TRACKS; t++) any |= tr[t].playing;
            if (!any) { mode = PM_STOP; clock_msg(0xFC); }
        } else if (row_t != F8_NONE) {  /* player_play_row's row: its track's ticks alone, at the tempo */
            tick_acc_q8 -= SND_BLOCK << 8;
            while (tick_acc_q8 <= 0 && row_t != F8_NONE) { tick_track(row_t); tick_acc_q8 += (int32_t)tick_frames_q8; }
        }
        beat_block();
        snd_render(mix + 2 * at, SND_BLOCK);
        /* the master's stage, then MIX: the DJ filter (a low-pass below its center, a high-pass above), the
         * limiter (a soft knee: above its amount's level the mix is pressed down), then MIX and a soft ceiling; and
         * the meter's and the scope's reading of what came out */
        int32_t *b = mix + 2 * at;
        uint32_t te = plat_us();
        eq_mix(b, SND_BLOCK);           /* (the main mix's EQ: before the limiter, so its boosts stay under the ceiling) */
        uint32_t tm = plat_us();
        us_eq += tm - te;
#ifdef F8_STEMS
        if (player_stem >= 0) {         /* (one track's: MIX, and out, none of what answers to the whole) */
            const int32_t sg = (int32_t)(VOL_DB_Q16[prj.vol_main] >> 8);
            dj_filter(b);
            for (int i = 0; i < SND_BLOCK * 2; i++) b[i] = (b[i] * sg) >> 8;
            if (player_stem_out) player_stem_out(b, SND_BLOCK);
            continue;
        }
#endif
        master_stage(b);                /* (the DJ filter and the limiter, in place) */
        int32_t g = (int32_t)(VOL_DB_Q16[prj.vol_main] >> 8);   /* (the fader's taper, Q8 now: 0 dB at FF) */
        int32_t ott = prj.ott;
        if (ott > 0x80) g = g * (0x100 - ott) / 0x80;   /* (above 80: MIX fades the OTT's own up to nothing) */
        uint32_t pl = 0, pr = 0;
        int clip_now = 0, sclip = prj.soft_clip;
        if (ott) ott_block();
        for (int i = 0; i < SND_BLOCK * 2; i++) {
            int32_t x = (b[i] * g) >> 8;
            if (ott) {                             /* (OTT, in parallel: its amount mixes the wet path in) */
                int32_t wet = ott_wet(b[i], i & 1);
                x += ((wet - x) * ott) >> 8;
            }
            if (sclip) x = soft_clip(x);
            else {                             /* (no SOFT CLIP: a 4:1 ceiling above -2.5 dBFS, then the clamp) */
                if (x > 24576) x = 24576 + ((x - 24576) >> 2);
                if (x < -24576) x = -24576 + ((x + 24576) >> 2);
                x = x > 32767 ? 32767 : x < -32768 ? -32768 : x;
            }
            b[i] = x;
            if (x > 32767 - 256 || x < -32768 + 256) clip_now = 1;
            uint32_t a = (uint32_t)(x < 0 ? -x : x);
            if (i & 1) { if (a > pr) pr = a; } else if (a > pl) pl = a;
        }
        /* the meters: a block's level, but held and falling (the M8's): a block's block is 1.45 ms, and the fall
         * takes about a second to empty a full bar */
        {   uint8_t ml = meter_map(pl), mr = meter_map(pr);
            view.mix_l = ml > view.mix_l ? ml : (uint8_t)(view.mix_l ? view.mix_l - (view.mix_l >> 5) - 1 : 0);
            view.mix_r = mr > view.mix_r ? mr : (uint8_t)(view.mix_r ? view.mix_r - (view.mix_r >> 5) - 1 : 0);
        }
        if (view.mix_l > view.mix_peak) view.mix_peak = view.mix_l;
        if (view.mix_r > view.mix_peak) view.mix_peak = view.mix_r;
        if (clip_now) view.clip = 1;
        {   /* the scope: the block's mean sample, its channels together (a decimator: the mixer's waveform), in a
             * ring of F8_SCOPE */
            int32_t sum = 0;
            for (int i = 0; i < SND_BLOCK * 2; i += 2) sum += b[i] + b[i + 1];
            int32_t mean = sum / (SND_BLOCK * 2) >> 8;          /* (the 16-bit scale's top 8 bits) */
            for (int k = 0; k + 1 < F8_SCOPE; k++) view.scope[k] = view.scope[k + 1];
            view.scope[F8_SCOPE - 1] = (int8_t)(mean > 127 ? 127 : mean < -128 ? -128 : mean);
            if (view.scope_n < F8_SCOPE) view.scope_n++;
        }
        if (player_out) player_out(b, at, SND_BLOCK);
        if (player_usb) player_usb(b, 0, SND_BLOCK);
        us_master += plat_us() - tm;
    }
    if (lr)
        for (int i = 0; i < frames * 2; i++) lr[i] = (int16_t)mix[i];
    /* the view */
    view.mode = mode;
    view.song_q = q_kind == PM_SONG ? q_id : F8_NONE;
    view.q_kind = q_kind; view.q_track = q_t; view.q_id = q_id;
    view.tick_frames_q8 = tick_frames_q8;
    {   /* (tick_acc_q8: frames to the next tick; 32-bit: tick_frames_q8 < 2^24) */
        uint32_t tf = tick_frames_q8 ? tick_frames_q8 : 1, left = tick_acc_q8 < 0 ? 0 : (uint32_t)tick_acc_q8;
        if (left > tf) left = tf;
        view.tick_frac = (uint8_t)(((tf - left) >> 8) * 255u / ((tf >> 8) ? (tf >> 8) : 1));
    }
    view.tempo = prj.tempo;
    const int kt = snd_voice_track(SND_KEYS);   /* the track the keys' voice plays for: it shows on that one */
    for (int t = 0; t < F8_TRACKS; t++) {
        /* a track's `playing` survives an outside transport's STOP (that is what CONTINUE resumes from), so
         * what the screens are told is whether it is playing NOW */
        view.playing[t] = (uint8_t)(tr[t].playing && mode != PM_STOP);
        view.song_row[t] = tr[t].song_row; view.chain_pos[t] = tr[t].chain_pos; view.step[t] = tr[t].step;
        view.chain[t] = tr[t].chain; view.phrase[t] = tr[t].phrase;
        int n = snd_note(t);
        if (n < 0 && t == kt) n = snd_note(SND_KEYS);
        view.note[t] = n < 0 ? F8_NONE : (uint8_t)n;
        view.level[t] = snd_level(t);
        if (t == kt && snd_level(SND_KEYS) > view.level[t]) view.level[t] = snd_level(SND_KEYS);
        {   /* the tracks' meters, held and falling as the mix's (snd_meter reads the voice's last block) */
            uint8_t l, r;
            snd_meter(t, &l, &r);
            if (t == kt) {              /* (a key on INST., or over the song: heard through the track's fader) */
                uint8_t kl, kr;
                snd_meter(SND_KEYS, &kl, &kr);
                if (kl > l) l = kl;
                if (kr > r) r = kr;
            }
            view.levl[t] = l > view.levl[t] ? l : (uint8_t)(view.levl[t] ? view.levl[t] - (view.levl[t] >> 5) - 1 : 0);
            view.levr[t] = r > view.levr[t] ? r : (uint8_t)(view.levr[t] ? view.levr[t] - (view.levr[t] >> 5) - 1 : 0);
        }
        view.table_pos[t] = tr[t].tpos;
        view.groove[t] = tr[t].groove; view.groove_row[t] = tr[t].grow;
        {
            uint8_t key, scale;
            sc_active(t, &key, &scale);
            view.sc_key[t] = key; view.sc_scale[t] = scale;
        }
        view.tick_in_step[t] = tr[t].tick_in_step; view.step_ticks[t] = tr[t].step_ticks;
        memcpy(view.last_chd[t], tr[t].last_chd, sizeof view.last_chd[t]);
    }
    memset(view.chord_lit, 0, sizeof view.chord_lit);   /* (every chord tone out: the tracks' and the keys') */
    for (int t = 0; t <= F8_TRACKS; t++) {
        const chord_out_t *co = t < F8_TRACKS ? &tr[t].co : &keys_co;
        for (int i = 1; i < co->n; i++) view.chord_lit[co->note[i] >> 3] |= (uint8_t)(1u << (co->note[i] & 7));
    }
    view.cpu_us = plat_us() - t0;
    {   /* the split: the stages of the costliest half since the reset, so they add up to its time (each stage's
         * own worst, from different halves, added up past MAX and told nothing about the half that mattered) */
        uint32_t st[5] = { snd_us_voices, snd_us_fx, us_eq, us_master, 0 };
        uint32_t known = st[0] + st[1] + st[2] + st[3];
        st[4] = view.cpu_us > known ? view.cpu_us - known : 0;
        if (st_reset) { memset(st_max, 0, sizeof st_max); st_worst = 0; st_reset = 0; }
        if (view.cpu_us >= st_worst) { st_worst = view.cpu_us; memcpy(st_max, st, sizeof st_max); }
        memcpy(view.st_max, st_max, sizeof st_max);
    }
}
