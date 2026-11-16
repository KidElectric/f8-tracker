/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* The player (player.h): the clock in ticks, the tracks, the commands, the tables, the mix. */
#include <string.h>
#include "player.h"
#include "../snd/voice.h"
#include "../snd/tables.h"
#include "../plat.h"

void (*player_out)(const int32_t *lr, int at, int n);
void (*player_usb)(const int32_t *lr, const int16_t *click, int n);

typedef struct {
    uint8_t playing;
    uint8_t song_row, chain_pos, step;
    uint8_t song_top;                   /* the row the track loops back to */
    uint8_t chain, phrase;
    uint8_t inst, vel;                  /* the last instrument and velocity on the track */
    int8_t tsp;                         /* the chain row's transpose */
    uint8_t note;                       /* the note triggered, FM8_NONE none */
    uint8_t tick_in_step, step_ticks;
    uint8_t groove, gpos;
    uint16_t loops;                     /* phrase loops (NTH) */
    uint32_t seed;
    /* commands */
    uint8_t arp_on, arp_x, arp_y, arp_i;
    uint8_t arc_mode, arc_ticks;       /* M8: ARC arpeggio config */
    uint8_t pend_on, pend_ticks; fm8_step_t pend;
    uint8_t kill_on, kill_ticks, off_on, off_ticks;
    uint8_t ret_period, ret_count, ret_x, ret_single;
    uint8_t psl; int32_t glide_from_q8, glide_left;
    int8_t pbn; int32_t bend_q8;
    uint8_t vib_speed, vib_depth; uint32_t vib_ph;
    int8_t pit; int32_t fine_q8;
    uint8_t hop_on, hop_row;
    int8_t sng_on; int8_t sng_rows;
    uint8_t rep_on[3], rep_cmd[3], rep_val[3], rep_inc[3];
    uint8_t last_cmd[3], last_val[3];
    /* the table */
    uint8_t table, tpos, ttic, tcount, thop_left, tbl_vel;
    uint8_t tbl_now;                    /* a phrase's TBL: the new table's first row at the end of the step */
    int8_t tbl_tsp;
    uint8_t mute;
} track_t;

static track_t tr[FM8_TRACKS];
static uint8_t mode, solo = FM8_NONE;
static uint32_t tick_frames_q8;         /* a tick's frames, Q8 */
static int32_t tick_acc_q8;             /* frames until the next tick, Q8 */
static uint32_t rng = 0x1234567u;
static player_view_t view;

#define meter_map(a) snd_meter_map(a)   /* (voice.h: the meters' scale, by the ear) */
/* ---- the master's stage (the M8's mixer: the DJ filter, the limiter, OTT) ----
 * The DJ filter: its value is the cutoff (below 80 a low-pass, above it a high-pass, 80 off), one state-variable
 * filter a channel, integer only. The limiter: above its amount's level the mix is pressed toward that level with
 * a soft knee, a sample at a time from the peak's envelope. OTT: a parallel upward-then-downward squeeze, so what
 * is quiet comes up and what is loud is pressed, mixed in by its amount (the M8's band split is not here: one
 * band, but the same ear). */
static int32_t dj_lp[2], dj_bp[2];
static int32_t lim_env;                 /* the limiter's peak envelope */

static void master_stage(int32_t *b)
{
    int32_t djf = prj.djf, lim = prj.lim;
    if (djf != 0x80) {
        /* 80 is off; below it the low-pass, above it the high-pass, its cutoff from about 60 Hz to 16 kHz: a
         * state-variable filter, a channel, its k a Q16 fraction of the sample rate's half */
        int32_t q = djf < 0x80 ? 0x5000 : 0x6800;              /* (a little resonance; the high-pass's more) */
        for (int i = 0; i < SND_BLOCK * 2; i++) {
            int ch = i & 1;
            int32_t f = djf < 0x80 ? 0x08 + djf : 0x120 - djf;  /* (Q16: a low-pass's k, or a high-pass's, so 80 is
                                                                 * about 1 kHz and the ends 60 Hz and 16 kHz) */
            int32_t x = b[i] << 4, lp = dj_lp[ch], bp = dj_bp[ch];
            lp += (int32_t)(((int64_t)f * bp) >> 16);
            int32_t hp = x - lp - (int32_t)(((int64_t)q * bp) >> 16);
            bp += (int32_t)(((int64_t)f * hp) >> 16);
            if (lp > (1 << 26)) lp = 1 << 26;
            if (lp < -(1 << 26)) lp = -(1 << 26);
            if (bp > (1 << 26)) bp = 1 << 26;
            if (bp < -(1 << 26)) bp = -(1 << 26);
            dj_lp[ch] = lp; dj_bp[ch] = bp;
            b[i] = (djf < 0x80 ? lp : (x - lp)) >> 4;
        }
    }
    if (lim) {
        /* the limiter: the mix held under a level its amount sets (00 off, FF the softest, 01 the hardest: about
         * -12 dBFS .. full scale), a sample's peak envelope with a fast attack and a slow release */
        int32_t ceil = 8192 + (int32_t)lim * 64;              /* (0x01: about 8.2k, 0xFF: about 24.5k) */
        for (int i = 0; i < SND_BLOCK * 2; i++) {
            int32_t x = b[i], a = x < 0 ? -x : x;
            if (a > lim_env) lim_env += (a - lim_env) >> 2;   /* (about 5 samples up) */
            else lim_env -= lim_env >> 9;                     /* (about 12 ms down) */
            if (lim_env > ceil) {
                int32_t g = (int32_t)(((int64_t)ceil << 16) / lim_env);
                b[i] = (int32_t)(((int64_t)x * g) >> 16);
            }
        }
    }
}

/* OTT's parallel path: the mix compressed (a soft knee above -18 dBFS, so what is loud is pressed down) and lifted
 * back up, so mixed in under the dry signal it thickens what is quiet and tames what is loud (the M8's, in one band:
 * its band split is not here, but its ear is) */
static int32_t ott_env;
static int32_t ott_makeup(int32_t x)
{
    int32_t a = x < 0 ? -x : x;
    if (a > ott_env) ott_env += (a - ott_env) >> 2;
    else ott_env -= ott_env >> 10;
    const int32_t knee = 4096;           /* (-18 dBFS) */
    if (ott_env <= knee) return x * 2;   /* (under the knee: the parallel path's gain makes it up) */
    int32_t g = (int32_t)(((int64_t)(knee + ((ott_env - knee) >> 2)) << 16) / ott_env);   /* (3:1 above the knee) */
    return (int32_t)(((int64_t)x * g) >> 16) * 2;
}

static int32_t mix[PLAT_HALF * 2];

/* requests from the main loop */
enum { RQ_NONE, RQ_SONG, RQ_CHAIN, RQ_PHRASE, RQ_STOP };
static volatile uint8_t rq, rq_a, rq_b;
static volatile uint8_t prev_on, prev_inst, prev_note, prev_track, prev_seq;
static fm8_inst_t aud_buf[2];           /* player_audition's instrument: two, so a new one is copied while the last
                                         * may still be read */
static volatile uint8_t aud_k, prev_aud;   /* the one to play; 1: the keys play it (not prj's) */
static uint8_t prev_seen;

static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

static void set_tempo(int bpm)
{
    if (bpm < 20) bpm = 20;
    if (bpm > 400) bpm = 400;
    prj.tempo = (uint16_t)bpm;
    tick_frames_q8 = (uint32_t)(((uint64_t)PLAT_RATE * 60 * 256) / ((uint32_t)bpm * FM8_PPQ));
    snd_tick_frames(tick_frames_q8);
}

void player_init(void)
{
    memset(tr, 0, sizeof tr);
    for (int t = 0; t < FM8_TRACKS; t++) { tr[t].note = FM8_NONE; tr[t].vel = FM8_VEL_DEFAULT; tr[t].inst = 0; }
    mode = PM_STOP;
    set_tempo(prj.tempo ? prj.tempo : 120);
    tick_acc_q8 = 0;
}

/* ---- the tracks ---- */
static void track_silence(int t)
{
    snd_kill(t);
    tr[t].note = FM8_NONE;
    tr[t].arp_on = 0; tr[t].pend_on = 0; tr[t].kill_on = tr[t].off_on = 0; tr[t].ret_period = tr[t].ret_single = 0;
    tr[t].vib_depth = 0; tr[t].pbn = 0; tr[t].bend_q8 = 0; tr[t].glide_left = 0;
}

static int step_ticks_of(track_t *s)
{
    const fm8_groove_t *g = &prj.grooves[s->groove < FM8_GROOVES ? s->groove : 0];
    int tries = 0;
    for (;;) {
        if (s->gpos >= FM8_STEPS || g->t[s->gpos] == FM8_NONE) s->gpos = 0;
        int v = g->t[s->gpos];
        if (v == FM8_NONE) return 6;
        s->gpos++;
        if (v) return v;
        if (++tries > 16) return 6;     /* (a groove of zeros) */
        return 0;                       /* a 0 skips the step: the caller advances again */
    }
}

static void apply_pitch(int t)
{
    track_t *s = &tr[t];
    if (s->note == FM8_NONE) return;
    int32_t arp = 0;
    if (s->arp_on) arp = s->arp_i == 1 ? s->arp_x : s->arp_i == 2 ? s->arp_y : 0;
    int32_t p = ((int32_t)s->note + s->tbl_tsp + arp + s->pit) * 256 + s->fine_q8 + s->bend_q8;
    if (s->vib_depth) {
        int32_t sv = (int32_t)(s->vib_ph >> 22);       /* 0..1023 */
        p += (snd_sin_tab()[sv] * s->vib_depth * 8) >> 15;   /* depth F: ~ +-0.5 semitone */
    }
    if (s->glide_left > 0) p = s->glide_from_q8 + (p - s->glide_from_q8) * (s->psl - s->glide_left) / s->psl;
    snd_pitch(t, p);
}

static void exec_cmd(int t, int cmd, int val, int in_table);

static void table_row(int t)
{
    track_t *s = &tr[t];
    const fm8_tstep_t *r = &prj.tables[s->table].s[s->tpos & 15];
    s->tbl_tsp = (int8_t)r->n;
    if (r->vel != FM8_NONE) { s->tbl_vel = r->vel; snd_vol(t, s->vel, s->tbl_vel); }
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

static void trigger(int t, int note, int vel)
{
    track_t *s = &tr[t];
    const fm8_inst_t *in = &prj.insts[s->inst];
    if (s->psl && s->note != FM8_NONE && snd_active(t)) {
        s->glide_from_q8 = ((int32_t)s->note + s->tbl_tsp + s->pit) * 256 + s->fine_q8 + s->bend_q8;
        s->glide_left = s->psl;
    }
    s->note = (uint8_t)note;
    s->bend_q8 = 0; s->fine_q8 = 0; s->pit = 0; s->tbl_tsp = 0; s->tbl_vel = 0xFF;
    s->arp_i = 0;
    s->kill_on = s->off_on = 0;
    if (!(s->mute || (solo != FM8_NONE && solo != t)))
        snd_note_on(t, in, s->inst, note, vel);
    /* the instrument's own table starts */
    s->table = s->inst; s->tpos = 0; s->ttic = in->tic; s->tcount = 0; s->thop_left = 0;
    table_row(t);
    apply_pitch(t);
}

static void play_step(int t, const fm8_step_t *st, int from_pending)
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
    for (int k = 0; k < 3; k++) {
        if (st->fx[k].cmd == FX_CHA) { cha_note = st->fx[k].val >> 4; cha_fx = st->fx[k].val & 15; }
        if (st->fx[k].cmd == FX_NTH) { nth_note = st->fx[k].val >> 4; nth_fx = st->fx[k].val & 15; }
    }
    int do_note = 1, do_fx = 1;
    if (cha_note < 16 && (int)(rnd() & 15) >= cha_note) do_note = 0;
    if (cha_fx < 16 && (int)(rnd() & 15) >= cha_fx) do_fx = 0;
    if (nth_note && (s->loops % nth_note) != (unsigned)(nth_note - 1)) do_note = 0;
    if (nth_fx && (s->loops % nth_fx) != (unsigned)(nth_fx - 1)) do_fx = 0;

    if (st->inst != FM8_NONE) s->inst = st->inst & 0x7F;
    if (st->vel != FM8_NONE) s->vel = st->vel & 0x7F;
    if (do_note) {
        if (st->note == FM8_NOTE_OFF) { snd_note_off(t); s->arp_on = 0; }
        else if (st->note != FM8_NONE) {
            int n = st->note;
            if (prj.insts[s->inst].transp) n += s->tsp + prj.transpose;
            if (n < 0) n = 0;
            if (n > 127) n = 127;
            trigger(t, n, s->vel);
        }
    }
    for (int k = 0; k < 3; k++) {
        int cmd = st->fx[k].cmd, val = st->fx[k].val;
        if (cmd == FX_REP) {
            if (val) { s->rep_on[k] = 1; s->rep_inc[k] = (uint8_t)val; s->rep_cmd[k] = s->last_cmd[k]; s->rep_val[k] = s->last_val[k]; }
            else s->rep_on[k] = 0;
            continue;
        }
        if (!cmd && s->rep_on[k] && s->rep_cmd[k]) {
            s->rep_val[k] = (uint8_t)(s->rep_val[k] + s->rep_inc[k]);
            cmd = s->rep_cmd[k]; val = s->rep_val[k];
        } else if (cmd) {
            s->rep_on[k] = 0;
            s->last_cmd[k] = (uint8_t)cmd; s->last_val[k] = (uint8_t)val;
        }
        if (cmd && do_fx && cmd != FX_DEL && cmd != FX_CHA && cmd != FX_NTH) exec_cmd(t, cmd, val, 0);
    }
    /* (here, not in exec_cmd: a table row runs commands, so exec_cmd never runs one, and no stack's tree recurses) */
    if (s->tbl_now) { s->tbl_now = 0; table_row(t); }
}

static void exec_cmd(int t, int cmd, int val, int in_table)
{
    track_t *s = &tr[t];
    switch (cmd) {
    case FX_ARP: s->arp_on = val != 0; s->arp_x = val >> 4; s->arp_y = val & 15; s->arp_i = 0; apply_pitch(t); break;
    case FX_GRV: if (val < FM8_GROOVES) { s->groove = (uint8_t)val; s->gpos = 0; } break;
    case FX_HOP:
        if (in_table) { if (s->thop_left == 0) s->thop_left = (uint8_t)((val >> 4) + 1); if (--s->thop_left) s->tpos = (uint8_t)((val & 15) - 1); }
        else if (val == 0xFF) { s->playing = 0; snd_note_off(t); }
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
    case FX_TBX: break;                 /* (aux tables: later) */
    case FX_TPO: set_tempo(val ? val : 1); break;
    case FX_TSP: prj.transpose = (int8_t)val; break;
    /* M8-specific commands */
    case FX_GGR: if (val < FM8_GROOVES) { for (int t = 0; t < FM8_TRACKS; t++) tr[t].groove = (uint8_t)val; } break;
    case FX_RTO: break;                 /* (repeat min/max: later) */
    case FX_RMX: break;                 /* (remix: later) */
    case FX_TBC: break;                 /* (aux table commands: later) */
    case FX_SNI: break;                 /* (snip: later) */
    case FX_ARC: s->arc_mode = val >> 4; s->arc_ticks = val & 15; break;   /* arpeggio config */
    case FX_VT1: case FX_VT2: case FX_VT3: case FX_VT4: case FX_VT5: case FX_VT6: case FX_VT7: case FX_VT8:
        prj.vol_track[cmd - FX_VT1] = (uint8_t)val; break;
    case FX_VMV: prj.vol_main = (uint8_t)val; break;
    case FX_VCH: prj.vol_cho = (uint8_t)val; break;
    case FX_VDE: prj.vol_del = (uint8_t)val; break;
    case FX_VRE: prj.vol_rev = (uint8_t)val; break;
    case FX_PIT: s->pit = (int8_t)val; apply_pitch(t); break;
    case FX_FIN: s->fine_q8 = (int8_t)val * 2; apply_pitch(t); break;
    case FX_RND: case FX_RNL: break;    /* (randomisers: later) */
    default:
        snd_param(t, cmd, val);
    }
}

/* the next row to play on the track: into its phrase, chain, song */
static int next_phrase_row(int t);
static void advance_step(int t)
{
    track_t *s = &tr[t];
    int step = s->step + 1;
    if (s->hop_on) { s->hop_on = 0; step = 16; }
    if (step >= FM8_STEPS) {
        s->step = s->hop_on ? s->hop_row : 0;
        if (!next_phrase_row(t)) return;
        s->loops++;
    } else
        s->step = (uint8_t)step;
}

/* the chain's next row, then the song's; 0: the track stopped */
static int next_phrase_row(int t)
{
    track_t *s = &tr[t];
    if (mode == PM_PHRASE) return 1;
    int pos = s->chain_pos + 1;
    if (pos < FM8_STEPS && s->chain != FM8_NONE && prj.chains[s->chain].phrase[pos] != FM8_NONE) {
        s->chain_pos = (uint8_t)pos;
        s->phrase = prj.chains[s->chain].phrase[pos];
        s->tsp = prj.chains[s->chain].tsp[pos];
        return 1;
    }
    if (mode == PM_CHAIN) {
        s->chain_pos = 0;
        s->phrase = prj.chains[s->chain].phrase[0];
        s->tsp = prj.chains[s->chain].tsp[0];
        return s->phrase != FM8_NONE;
    }
    /* the song's next row */
    int row = s->song_row + 1;
    if (s->sng_on) { s->sng_on = 0; row = s->song_row + s->sng_rows; if (row < 0 || row >= FM8_SONG_ROWS) row = s->song_row + 1; }
    if (row >= FM8_SONG_ROWS || prj.song[row][t] == FM8_NONE) row = s->song_top;
    s->song_row = (uint8_t)row;
    s->chain = prj.song[row][t];
    if (s->chain == FM8_NONE) { s->playing = 0; snd_note_off(t); return 0; }
    s->chain_pos = 0;
    s->phrase = prj.chains[s->chain].phrase[0];
    s->tsp = prj.chains[s->chain].tsp[0];
    if (s->phrase == FM8_NONE) { s->playing = 0; snd_note_off(t); return 0; }
    return 1;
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
        if (!s->playing) return;
    }
    s->step_ticks = (uint8_t)n;
    if (s->phrase != FM8_NONE) play_step(t, &prj.phrases[s->phrase].s[s->step], 0);
}

static void tick_track(int t)
{
    track_t *s = &tr[t];
    if (!s->playing) return;
    /* a delayed row */
    if (s->pend_on) { if (--s->pend_ticks == 0) { s->pend_on = 0; play_step(t, &s->pend, 1); } }
    /* the arpeggio: a note a tick */
    if (s->arp_on) { s->arp_i = (uint8_t)((s->arp_i + 1) % 3); }
    /* retrigs */
    if (s->ret_period) {
        if (--s->ret_count == 0) {
            s->ret_count = s->ret_period;
            int v = s->vel + (s->ret_x < 8 ? -(8 - s->ret_x) * 4 : (s->ret_x - 8) * 4);
            s->vel = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
            snd_retrig(t, s->vel);
        }
    } else if (s->ret_single) {
        if (--s->ret_single == 0) snd_retrig(t, s->vel);
    }
    /* kill and off */
    if (s->kill_on) { if (s->kill_ticks == 0) { s->kill_on = 0; snd_kill(t); s->arp_on = 0; } else s->kill_ticks--; }
    if (s->off_on) { if (s->off_ticks == 0) { s->off_on = 0; snd_note_off(t); s->arp_on = 0; } else s->off_ticks--; }
    /* bends, vibrato, glides */
    if (s->pbn) s->bend_q8 += s->pbn * 2;
    if (s->vib_depth) s->vib_ph += (uint32_t)(s->vib_speed + 1) * 0x0A000000u / 4;
    if (s->glide_left > 0) s->glide_left--;
    /* the table */
    if (s->ttic && s->note != FM8_NONE && snd_active(t)) {
        if (++s->tcount >= s->ttic) { s->tcount = 0; table_advance(t); }
    }
    apply_pitch(t);
    /* the step clock */
    if (++s->tick_in_step >= s->step_ticks) {
        advance_step(t);
        if (s->playing) start_step(t);
    }
}

static void tick(void)
{
    for (int t = 0; t < FM8_TRACKS; t++) tick_track(t);
}

/* ---- starting and stopping ---- */
static void track_start_song(int t, int row)
{
    track_t *s = &tr[t];
    track_silence(t);
    s->groove = 0; s->gpos = 0; s->loops = 0;
    s->hop_on = 0; s->sng_on = 0;
    memset(s->rep_on, 0, 3);
    s->song_row = (uint8_t)row;
    int top = row;
    while (top > 0 && prj.song[top - 1][t] != FM8_NONE) top--;
    s->song_top = (uint8_t)top;
    s->chain = prj.song[row][t];
    s->chain_pos = 0;
    s->phrase = s->chain == FM8_NONE ? FM8_NONE : prj.chains[s->chain].phrase[0];
    s->tsp = s->chain == FM8_NONE ? 0 : prj.chains[s->chain].tsp[0];
    s->step = 0;
    s->playing = s->phrase != FM8_NONE;
    if (s->playing) start_step(t);
}

static volatile uint8_t cut_req;        /* tracks whose notes mute or solo end (in the audio context) */
static void clock_msg(int st) { if (prj.clock_out) snd_midi_send(st, 0, 0); }   /* F8 clock, FA start, FC stop */
static void transport_start(void)
{
    snd_midi_reset();                   /* (the bank, program and CC values again at the first notes) */
    clock_msg(0xFA);
}
static void stop_all(void)
{
    for (int t = 0; t < FM8_TRACKS; t++) { tr[t].playing = 0; snd_note_off(t); tr[t].arp_on = 0; tr[t].pend_on = 0; }
    mode = PM_STOP;
}

static void apply_requests(void)
{
    int r = rq;
    if (r) {
        rq = RQ_NONE;
        if (r == RQ_STOP) { if (mode != PM_STOP) clock_msg(0xFC); stop_all(); }
        else if (r == RQ_SONG) {
            stop_all();
            transport_start();
            mode = PM_SONG;
            tick_acc_q8 = 0;
            for (int t = 0; t < FM8_TRACKS; t++) track_start_song(t, rq_a);
        } else if (r == RQ_CHAIN || r == RQ_PHRASE) {
            stop_all();
            transport_start();
            mode = r == RQ_CHAIN ? PM_CHAIN : PM_PHRASE;
            tick_acc_q8 = 0;
            int t = rq_a;
            track_t *s = &tr[t];
            track_silence(t);
            s->groove = 0; s->gpos = 0; s->loops = 0; s->hop_on = 0;
            memset(s->rep_on, 0, 3);
            if (mode == PM_CHAIN) {
                s->chain = rq_b; s->chain_pos = 0;
                s->phrase = prj.chains[s->chain].phrase[0]; s->tsp = prj.chains[s->chain].tsp[0];
            } else {
                s->chain = FM8_NONE; s->chain_pos = 0; s->phrase = rq_b; s->tsp = 0;
            }
            s->step = 0;
            s->playing = s->phrase != FM8_NONE;
            if (s->playing) start_step(t);
            else { mode = PM_STOP; clock_msg(0xFC); }
        }
    }
    if (cut_req) {                      /* mute, solo: the tracks left out end their notes (MIDI OUT's too) */
        uint8_t c = cut_req;
        cut_req = 0;
        for (int t = 0; t < FM8_TRACKS; t++) if (c & (1u << t)) snd_note_off(t);
    }
    if (prev_seq != prev_seen) {
        prev_seen = prev_seq;
        if (prev_on) {
            if (prev_track < FM8_TRACKS) {
                track_t *s = &tr[prev_track];
                if (!s->playing) { s->inst = prev_inst; trigger(prev_track, prev_note, s->vel); }
                else snd_note_on(SND_KEYS, &prj.insts[prev_inst], prev_inst, prev_note, FM8_VEL_DEFAULT);
            } else if (prev_aud)
                snd_note_on(SND_KEYS, &aud_buf[aud_k], FM8_INSTS, prev_note, FM8_VEL_DEFAULT);
            else
                snd_note_on(SND_KEYS, &prj.insts[prev_inst], prev_inst, prev_note, FM8_VEL_DEFAULT);
        } else {
            snd_note_off(SND_KEYS);
            if (prev_track < FM8_TRACKS && !tr[prev_track].playing) snd_note_off(prev_track);
        }
    }
    if (prj.tempo && tick_frames_q8 != (uint32_t)(((uint64_t)PLAT_RATE * 60 * 256) / ((uint32_t)prj.tempo * FM8_PPQ)))
        set_tempo(prj.tempo);
}

void player_play_song(int row) { rq_a = (uint8_t)row; rq = RQ_SONG; }
void player_play_chain(int track, int chain) { rq_a = (uint8_t)track; rq_b = (uint8_t)chain; rq = RQ_CHAIN; }
void player_play_phrase(int track, int phrase) { rq_a = (uint8_t)track; rq_b = (uint8_t)phrase; rq = RQ_PHRASE; }
void player_stop(void) { rq = RQ_STOP; }
void player_preview(int inst, int note, int on)
{
    prev_aud = 0;
    prev_inst = (uint8_t)inst; prev_note = (uint8_t)note; prev_on = (uint8_t)on; prev_track = FM8_NONE; prev_seq++;
}
void player_preview_on_track(int track, int inst, int note)
{
    prev_aud = 0;
    prev_inst = (uint8_t)inst; prev_note = (uint8_t)note; prev_on = 1; prev_track = (uint8_t)track; prev_seq++;
}
void player_audition(const fm8_inst_t *in, int note, int on)
{
    if (on && in) { uint8_t k = (uint8_t)(aud_k ^ 1); aud_buf[k] = *in; aud_k = k; }
    prev_aud = 1;
    prev_note = (uint8_t)note; prev_on = (uint8_t)on; prev_track = FM8_NONE; prev_seq++;
}
void player_mute(int track, int on) { tr[track].mute = (uint8_t)on; if (on) cut_req |= (uint8_t)(1u << track); }
void player_solo(int track)
{
    solo = solo == track ? FM8_NONE : (uint8_t)track;
    if (solo != FM8_NONE) cut_req |= (uint8_t)~(1u << solo);
}
int player_muted(int track) { return tr[track].mute; }
int player_soloed(int track) { return solo == track; }

void player_view(player_view_t *v) { *v = view; }
void player_peak_clear(void) { view.mix_peak = 0; view.clip = 0; memset(view.scope, 0, sizeof view.scope); view.scope_n = 0; }

/* ---- the audio ---- */
void player_audio(int16_t *lr, int frames)
{
    uint32_t t0 = plat_us();
    snd_midi_frame(0);
    snd_midi_flush();                   /* (what waited, before anything new) */
    apply_requests();
    memset(mix, 0, sizeof(int32_t) * 2 * (uint32_t)frames);
    for (int at = 0; at < frames; at += SND_BLOCK) {
        snd_midi_frame(at);
        if (mode != PM_STOP) {
            tick_acc_q8 -= SND_BLOCK << 8;
            while (tick_acc_q8 <= 0) { clock_msg(0xF8); tick(); tick_acc_q8 += (int32_t)tick_frames_q8; }
            int any = 0;
            for (int t = 0; t < FM8_TRACKS; t++) any |= tr[t].playing;
            if (!any) { mode = PM_STOP; clock_msg(0xFC); }
        }
        snd_render(mix + 2 * at, SND_BLOCK);
        /* the master's stage, then MIX: the DJ filter (a low-pass below its center, a high-pass above), the
         * limiter (a soft knee: above its amount's level the mix is pressed down), then MIX and a soft ceiling; and
         * the meter's and the scope's reading of what came out */
        int32_t *b = mix + 2 * at;
        master_stage(b);                /* (the DJ filter and the limiter, in place) */
        int32_t g = (int32_t)(VOL_DB_Q16[prj.vol_main] >> 8);   /* (the fader's taper, Q8 now: 0 dB at FF) */
        int32_t ott = prj.ott;
        if (ott > 0x80) g = g * (0x100 - ott) / 0x80;   /* (above 80: MIX fades the OTT's own up to nothing) */
        uint32_t pl = 0, pr = 0;
        int clip_now = 0;
        for (int i = 0; i < SND_BLOCK * 2; i++) {
            int32_t x = (b[i] * g) >> 8;
            if (ott) {                             /* (OTT, in parallel: its amount mixes the wet path in) */
                int32_t wet = ott_makeup(b[i]);
                x += ((wet - x) * ott) >> 8;
            }
            if (x > 24576) x = 24576 + ((x - 24576) >> 2);
            if (x < -24576) x = -24576 + ((x + 24576) >> 2);
            x = x > 32767 ? 32767 : x < -32768 ? -32768 : x;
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
             * ring of FM8_SCOPE */
            int32_t sum = 0;
            for (int i = 0; i < SND_BLOCK * 2; i += 2) sum += b[i] + b[i + 1];
            int32_t mean = sum / (SND_BLOCK * 2) >> 8;          /* (the 16-bit scale's top 8 bits) */
            for (int k = 0; k + 1 < FM8_SCOPE; k++) view.scope[k] = view.scope[k + 1];
            view.scope[FM8_SCOPE - 1] = (int8_t)(mean > 127 ? 127 : mean < -128 ? -128 : mean);
            if (view.scope_n < FM8_SCOPE) view.scope_n++;
        }
        if (player_out) player_out(b, at, SND_BLOCK);
        if (player_usb) player_usb(b, 0, SND_BLOCK);
    }
    if (lr)
        for (int i = 0; i < frames * 2; i++) lr[i] = (int16_t)mix[i];
    /* the view */
    view.mode = mode;
    view.tick_frames_q8 = tick_frames_q8;
    {   /* (tick_acc_q8: frames to the next tick; 32-bit: tick_frames_q8 < 2^24) */
        uint32_t tf = tick_frames_q8 ? tick_frames_q8 : 1, left = tick_acc_q8 < 0 ? 0 : (uint32_t)tick_acc_q8;
        if (left > tf) left = tf;
        view.tick_frac = (uint8_t)(((tf - left) >> 8) * 255u / ((tf >> 8) ? (tf >> 8) : 1));
    }
    view.tempo = prj.tempo;
    for (int t = 0; t < FM8_TRACKS; t++) {
        view.playing[t] = tr[t].playing;
        view.song_row[t] = tr[t].song_row; view.chain_pos[t] = tr[t].chain_pos; view.step[t] = tr[t].step;
        view.chain[t] = tr[t].chain; view.phrase[t] = tr[t].phrase;
        int n = snd_note(t);
        view.note[t] = n < 0 ? FM8_NONE : (uint8_t)n;
        view.level[t] = snd_level(t);
        {   /* the tracks' meters, held and falling as the mix's (snd_meter reads the voice's last block) */
            uint8_t l, r;
            snd_meter(t, &l, &r);
            view.levl[t] = l > view.levl[t] ? l : (uint8_t)(view.levl[t] ? view.levl[t] - (view.levl[t] >> 5) - 1 : 0);
            view.levr[t] = r > view.levr[t] ? r : (uint8_t)(view.levr[t] ? view.levr[t] - (view.levr[t] >> 5) - 1 : 0);
        }
        view.table_pos[t] = tr[t].tpos;
        view.tick_in_step[t] = tr[t].tick_in_step; view.step_ticks[t] = tr[t].step_ticks;
    }
    view.cpu_us = plat_us() - t0;
}
