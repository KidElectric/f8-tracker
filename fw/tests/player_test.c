/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The player on the host: what a step's commands do and when.   sh fw/tests/run_player.sh */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "plat.h"
#include "app.h"
#include "seq/model.h"
#include "seq/player.h"
#include "snd/voice.h"
#include "boot_blank.h"

static uint32_t now_ms;
uint32_t plat_ms(void) { return now_ms; }
uint32_t plat_us(void) { return now_ms * 1000u; }
void plat_input(plat_input_t *in) { memset(in, 0, sizeof *in); }
uint32_t plat_notes(void) { return 0; }
void plat_led(int id, uint8_t level) { (void)id; (void)level; }
void plat_lcd_rows(int y, int h, const uint16_t *px) { (void)y; (void)h; (void)px; }
int plat_screen_lost(void) { return 0; }
void plat_cpu(plat_cpu_t *c, int reset) { memset(c, 0, sizeof *c); (void)reset; }
void plat_output(int mono, int db) { (void)mono; (void)db; }
void plat_usb_gain(int db) { (void)db; }
const uint8_t *plat_flash_ptr(uint32_t a) { (void)a; return 0; }
int plat_flash_read(uint32_t a, void *d, uint32_t n) { (void)a; (void)d; (void)n; return -1; }
int plat_flash_erase(uint32_t a) { (void)a; return -1; }
int plat_flash_prog(uint32_t a, const void *s, uint32_t n) { (void)a; (void)s; (void)n; return -1; }
uint32_t plat_fw_end(void) { return 0x50000; }
int plat_sysex_send(const uint8_t *m, uint32_t n) { (void)m; (void)n; return 0; }
int plat_battery(void) { return -1; }
void plat_fault(const char *why) { fprintf(stderr, "FAULT: %s\n", why); exit(2); }

/* MIDI OUT: every message the firmware sends, in order */
static uint8_t mo[4096][3];
static int mo_n;
static int metro_n;
void plat_metro(uint8_t v, int accent) { (void)v; (void)accent; metro_n++; }
static int mo_full;                     /* 1: the queue takes nothing (as a full one) */
int plat_midi_tx(const uint8_t m[3]) { if (mo_full) return -1; if (mo_n < 4096) { memcpy(mo[mo_n], m, 3); mo_n++; } return 0; }
static int mo_count(int a) { int n = 0; for (int i = 0; i < mo_n; i++) n += mo[i][0] == a; return n; }
static int mo_find(int from, int a, int b, int c)  /* the first a b c (c < 0: any) at or after from, or -1 */
{
    for (int i = from; i < mo_n; i++)
        if (mo[i][0] == a && mo[i][1] == b && (c < 0 || mo[i][2] == c)) return i;
    return -1;
}

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- MIDI IN: a scripted queue the poll reads through plat_midi_rx (the platform's own is weak) ---- */
static plat_midi_t mi[512];
static uint32_t mi_n, mi_r;
int plat_midi_rx(plat_midi_t *e)
{
    if (mi_r >= mi_n) return 0;
    *e = mi[mi_r++];
    return 1;
}
static void mi_push(uint8_t a, uint8_t b, uint8_t c, uint32_t ms)
{
    if (mi_n >= sizeof mi / sizeof *mi) return;
    mi[mi_n].m[0] = a; mi[mi_n].m[1] = b; mi[mi_n].m[2] = c;
    mi[mi_n].src = PLAT_MIDI_JACK; mi[mi_n].ms = ms;
    mi_n++;
}
static void mi_clear(void) { mi_n = mi_r = 0; }

static int16_t buf[PLAT_HALF * 2];
static void frames(int n) { for (int f = 0; f < n; f += PLAT_HALF) { app_audio(buf, PLAT_HALF); now_ms += 6; } }

int32_t snd_pitch_q8(int vi);   /* (voice.c: the pitch a voice was last set, Q8) */

/* ---- the M8's scales (the plan's choice A): a written note plays as written; what is added to it snaps ---- */
static void scales(void)
{
    player_stop();
    /* the two MIDI OUT tracks (whole notes out, no sound to confuse the render): channels 6 and 7, TRANSP on */
    model_inst_default(&prj.insts[2], IT_MIDIOUT); prj.insts[2].p[MP_CHAN] = 7;
    model_inst_default(&prj.insts[3], IT_MIDIOUT); prj.insts[3].p[MP_CHAN] = 8;
    for (int ph = 5; ph < 7; ph++) {
        memset(&prj.phrases[ph], F8_NONE, sizeof prj.phrases[ph]);
        for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[ph].s[i].fx[k].cmd = FX_NONE;
    }
    prj.key = 0; prj.scale = 0; prj.transpose = 0;

    /* a written off-scale note with no offsets plays as written (the scale never touches a note nothing was
     * added to) -- MAJOR active, C#4 with no transpose: it stays C# */
    prj.phrases[5].s[0].fx[0].cmd = FX_SCA; prj.phrases[5].s[0].fx[0].val = 0x01;   /* (key C, MAJOR) */
    prj.phrases[5].s[1].note = 61; prj.phrases[5].s[1].inst = 2;
    mo_n = 0;
    player_play_phrase(0, 5);
    frames(40000);
    player_stop();
    CHECK(mo_find(0, 0x96, 61, -1) >= 0, "a written off-scale note with no offsets did not play as written");
    CHECK(mo_find(0, 0x96, 62, -1) < 0, "an untransposed note was snapped (62): choice A");

    /* the same note under a chain transpose comes out on the scale: C#4 + 2 = D#4, off major: E4 */
    memset(prj.chains[0].phrase, F8_NONE, 16); prj.chains[0].phrase[0] = 5;
    memset(prj.chains[0].tsp, 0, 16); prj.chains[0].tsp[0] = 2;
    mo_n = 0;
    player_play_chain(0, 0);
    frames(40000);
    player_stop();
    CHECK(mo_find(0, 0x96, 64, -1) >= 0, "the chain-transposed note did not come out on the scale (no 64)");
    CHECK(mo_find(0, 0x96, 63, -1) < 0, "the transposed note was not snapped (63)");

    /* ARP's notes on the scale: D4 (on major) with +4 and +2 -- +4 lands on F# (off): G; +2 on E: E.
     * (The ARP moves the pitch under the one note-on, so the pitch is what is read) */
    prj.phrases[5].s[1].note = 62;
    prj.phrases[5].s[1].fx[0].cmd = FX_ARP; prj.phrases[5].s[1].fx[0].val = 0x42;
    prj.phrases[5].s[1].fx[1].cmd = FX_ARC; prj.phrases[5].s[1].fx[1].val = 0x00;   /* (up, a note a tick: the mode and rate the stale ones out) */
    mo_n = 0;
    player_play_phrase(0, 5);
    int r67 = -1, r64 = -1, saw_off = 0;
    for (int f = 0; f < 100000; f += PLAT_HALF) {
        app_audio(buf, PLAT_HALF); now_ms += 6;
        if (mo_find(0, 0x96, 62, -1) < 0) continue;   /* (before the note, the pitch is the previous test's) */
        int p = (int)snd_pitch_q8(0);
        if (p == 67 * 256 && r67 < 0) r67 = f;
        if (p == 64 * 256 && r64 < 0) r64 = f;
        if (p == 66 * 256) saw_off = 1;
        if (r67 >= 0 && r64 >= 0) break;
    }
    player_stop();
    CHECK(mo_find(0, 0x96, 62, -1) >= 0, "ARP's base note (as written) was not sent");
    CHECK(r67 >= 0 && r64 >= 0, "ARP's notes did not come out on the scale (%d %d)", r67, r64);
    CHECK(!saw_off, "ARP's +4 was not snapped (66)");
    prj.phrases[5].s[1].fx[0].cmd = FX_NONE;

    /* SCA 01 for a track, the project's default for the other: D#4 + 1 = E4, on major and off min pent */
    prj.transpose = 1; prj.scale = 6;   /* (the project: C MIN PENT) */
    prj.phrases[5].s[1].note = 63;
    prj.phrases[6].s[1].note = 63; prj.phrases[6].s[1].inst = 3;
    memset(prj.chains[0].tsp, 0, 16); memset(prj.chains[1].phrase, F8_NONE, 16); prj.chains[1].phrase[0] = 6;
    memset(prj.chains[1].tsp, 0, 16);
    for (int t = 0; t < 8; t++) prj.song[0][t] = t == 0 ? 0 : t == 1 ? 1 : F8_NONE;
    for (int t = 0; t < 8; t++) prj.song[1][t] = F8_NONE;
    mo_n = 0;
    player_play_song(0);
    frames(40000);
    player_stop();
    CHECK(mo_find(0, 0x96, 64, -1) >= 0, "SCA 01 did not give the track major (no 64)");
    CHECK(mo_find(0, 0x97, 65, -1) >= 0, "the track without an SCA did not take the project's scale (no 65)");

    /* SCG for the song, not over a track's own SCA: F#4 + 1 = G#4 -- major A4, blues G# */
    prj.phrases[5].s[1].note = 65; prj.phrases[6].s[1].note = 65;
    prj.phrases[6].s[0].fx[0].cmd = FX_SCG;
    prj.phrases[6].s[0].fx[0].val = 0x07;   /* (key C, BLUES) */
    mo_n = 0;
    player_play_song(0);
    frames(40000);
    player_stop();
    CHECK(mo_find(0, 0x96, 67, -1) >= 0, "SCG overrode a track's own SCA");
    CHECK(mo_find(0, 0x96, 66, -1) < 0, "the track's own SCA did not stand over the song's SCG");
    CHECK(mo_find(0, 0x97, 66, -1) >= 0, "SCG did not reach the track without its own SCA");

    /* FF clears, to what is under: SCA FF to the song's SCG, SCG FF to the project's.
     * C4 + 1 = C#: major D, min pent and blues C. F#4 + 1 = G#: major and min pent A, blues G# */
    prj.phrases[5].s[0].fx[0] = (f8_fx_t){ FX_SCA, 0x01 };
    prj.phrases[5].s[1].note = 60; prj.phrases[5].s[2].fx[0] = (f8_fx_t){ FX_SCA, 0xFF };
    prj.phrases[5].s[4].note = 65;
    prj.phrases[6].s[0].fx[0] = (f8_fx_t){ FX_SCG, 0x07 };
    prj.phrases[6].s[1].note = 60;
    prj.phrases[6].s[6].fx[0] = (f8_fx_t){ FX_SCG, 0xFF };
    prj.phrases[6].s[8].note = 65;               /* (after the song's FF: the project's scale) */
    mo_n = 0;
    player_play_song(0);
    frames(60000);
    player_stop();
    int c1 = mo_find(0, 0x96, 62, -1);
    int c2 = c1 >= 0 ? mo_find(c1, 0x96, 66, -1) : -1;   /* SCA on: D, then SCA FF: the song's G# */
    CHECK(c1 >= 0 && c2 > c1, "SCA FF did not clear to the song's SCG (%d %d)", c1, c2);
    int d1 = mo_find(0, 0x97, 60, -1);
    int d2 = d1 >= 0 ? mo_find(d1, 0x97, 67, -1) : -1;   /* SCG on: C, then SCG FF: the project's A */
    CHECK(d1 >= 0 && d2 > d1, "SCG FF did not clear to the project's scale (%d %d)", d1, d2);

    /* a key nibble C-F (not a pitch class) leaves the key as it was: the project's 9 (A), only the scale taken */
    prj.key = 9; prj.transpose = 0;
    prj.phrases[6].s[0].fx[0].cmd = FX_NONE; prj.phrases[6].s[1].note = F8_NONE; prj.phrases[6].s[4].note = F8_NONE;
    prj.phrases[6].s[6].fx[0].cmd = FX_NONE; prj.phrases[6].s[8].note = F8_NONE;
    prj.phrases[5].s[0].fx[0] = (f8_fx_t){ FX_SCA, 0xC1 };   /* (key nibble C: keep A, scale MAJOR) */
    prj.phrases[5].s[1].note = 47; prj.phrases[5].s[1].fx[0] = (f8_fx_t){ FX_PIT, 0x01 };
    prj.phrases[5].s[2].fx[0].cmd = FX_NONE;
    prj.phrases[5].s[3].fx[0] = (f8_fx_t){ FX_SCA, 0x01 };   /* (key nibble 0: C) */
    prj.phrases[5].s[4].note = 47; prj.phrases[5].s[4].fx[0] = (f8_fx_t){ FX_PIT, 0x01 };
    player_play_song(0);
    int seen_a = -1, seen_b = -1;
    for (int f = 0; f < 200000; f += PLAT_HALF) {
        app_audio(buf, PLAT_HALF); now_ms += 6;
        int p = (int)snd_pitch_q8(0);
        if (p == 49 * 256 && seen_a < 0) seen_a = f;   /* (C3 against A major: D3, the key kept) */
        if (p == 48 * 256 && seen_b < 0) seen_b = f;   /* (C3 against C major: C3, the key taken) */
        if (seen_a >= 0 && seen_b >= 0) break;
    }
    player_stop();
    CHECK(seen_a >= 0, "SCA C1 did not keep the key as it was (A: 48 -> 49)");
    CHECK(seen_b >= 0 && seen_b > seen_a, "SCA 01 did not take key C (48 stays)");

    /* TRANSP off: no scale, and no transpose either (PIT still moves the pitch) */
    prj.key = 0; prj.scale = 0; prj.transpose = 1;
    prj.phrases[5].s[0].fx[0] = (f8_fx_t){ FX_SCA, 0x01 };
    prj.phrases[5].s[1].note = 47; prj.phrases[5].s[1].fx[0] = (f8_fx_t){ FX_PIT, 0x01 };
    prj.phrases[5].s[3].fx[0].cmd = FX_NONE; prj.phrases[5].s[4].note = F8_NONE;
    prj.phrases[5].s[4].fx[0].cmd = FX_NONE;
    prj.insts[2].transp = 0;
    mo_n = 0;
    player_play_song(0);
    int seen = -1, wrong = 0;
    for (int f = 0; f < 100000; f += PLAT_HALF) {
        app_audio(buf, PLAT_HALF); now_ms += 6;
        if (mo_find(0, 0x96, 47, -1) < 0) continue;   /* (before the note, the pitch is the previous test's) */
        int p = (int)snd_pitch_q8(0);
        if (p == 48 * 256 && seen < 0) seen = f;
        if (p == 50 * 256) wrong = 1;
        if (seen >= 0) break;
    }
    player_stop();
    CHECK(seen >= 0 && !wrong, "TRANSP off did not bypass the scale (48; not 50)");
    prj.insts[2].transp = 1;
    player_play_song(0);
    int seen_on = -1;
    for (int f = 0; f < 100000; f += PLAT_HALF) {
        app_audio(buf, PLAT_HALF); now_ms += 6;
        int p = (int)snd_pitch_q8(0);
        if (p == 50 * 256 && seen_on < 0) seen_on = f;   /* (47 + 1 + 1 = 49, off major: E4 -- the gate's two in) */
        if (seen_on >= 0) break;
    }
    player_stop();
    CHECK(seen_on >= 0, "TRANSP on did not take the project's transpose into the scale's sum (50)");

    /* a scale's detune heard once, not twice: E against C major (interval 4) with +0.50 detune. Fifty cents,
     * because at 100 the detune is indistinguishable from a semitone's snap. The two Es (PIT's, written) come
     * out at 52×256 + 128; the off-scale D# as written, no detune. One play, all three sounding: no 52×256
     * exactly (the written E undetuned) and no 53×256 (the detune twice) in between. */
    prj.transpose = 0;
    prj.scales[1].det[4] = 50;
    prj.phrases[5].s[0].fx[0].cmd = FX_SCA; prj.phrases[5].s[0].fx[0].val = 0x01;
    prj.phrases[5].s[1].note = 49; prj.phrases[5].s[1].fx[0] = (f8_fx_t){ FX_PIT, 0x03 };   /* (49 + 3 = E: E, detune in)
                                                                                                 * -> 52×256 + 128) */
    prj.phrases[5].s[4].inst = 2; prj.phrases[5].s[8].inst = 2;   /* (instrument numbers: PIT's 03 ends there -- without
                                                                    * them it holds, the M8's rule: param_hold) */
    prj.phrases[5].s[4].note = 52; prj.phrases[5].s[4].fx[0].cmd = FX_NONE;               /* (E written, o = 0: not moved,
                                                                                                 * its interval's detune) */
    prj.phrases[5].s[8].note = 51; prj.phrases[5].s[8].fx[0].cmd = FX_NONE;               /* (D# written: off major,
                                                                                                 * no interval) -> 51×256) */
    player_play_phrase(0, 5);
    int p_pit = -1, p_off = -1, undetuned = 0, det_twice = 0;
    for (int f = 0; f < 60000; f += PLAT_HALF) {
        app_audio(buf, PLAT_HALF); now_ms += 6;
        int p = (int)snd_pitch_q8(0);
        if (p_pit < 0) { if (p == 52 * 256 + 128) p_pit = f; continue; }   /* (PIT's E, step 1) */
        if (p == 52 * 256) undetuned = 1;       /* (the written E, step 4, with no detune) */
        if (p == 53 * 256) det_twice = 1;       /* (the detune applied twice) */
        if (p == 51 * 256) { p_off = f; break; }   /* (the D#, step 8) */
    }
    player_stop();
    prj.scales[1].det[4] = 0;
    prj.phrases[5].s[0].fx[0].cmd = FX_NONE;
    CHECK(p_pit >= 0, "PIT's E did not take its interval's detune (want 52×256 + 128)");
    CHECK(!undetuned, "the written E lost its interval's detune (52×256 exactly)");
    CHECK(!det_twice, "the detune was applied twice (53×256)");
    CHECK(p_off >= 0, "the off-scale written D# did not play as written (no 51×256)");

    /* TRANSP off: the written E with a detuned interval comes out plain (no scale, no detune), and PIT's note
     * as raw (the offsets, no snap). The previous play's D# (51×256) lingers in the voice's pitch until the
     * new play's first note sounds. */
    prj.scales[1].det[4] = 50;
    prj.phrases[5].s[1].fx[0] = (f8_fx_t){ FX_PIT, 0x03 };
    prj.insts[2].transp = 0;
    player_play_phrase(0, 5);
    int t_new = -1, t_off = -1, plain_off = 0;
    for (int f = 0; f < 60000; f += PLAT_HALF) {
        app_audio(buf, PLAT_HALF); now_ms += 6;
        int p = (int)snd_pitch_q8(0);
        if (t_new < 0) {                       /* (the new play's first note: PIT's E raw, 49 + 3 = exactly 52) */
            if (p != 51 * 256) { t_new = f; if (p != 52 * 256) plain_off = 1; }
            continue;
        }
        if (p == 52 * 256 + 128 || p == 53 * 256) plain_off = 1;   /* (a detune, or a snap, TRANSP off) */
        if (p == 51 * 256) { t_off = f; break; }   /* (the new play's D#) */
    }
    player_stop();
    prj.insts[2].transp = 1;
    prj.scales[1].det[4] = 0;
    CHECK(t_new >= 0 && t_off >= 0, "TRANSP off: the play's notes did not sound (%d %d)", t_new, t_off);
    CHECK(!plain_off, "TRANSP off: a detuned interval or a snap reached the pitch");

    /* back where the other tests left the project */
    prj.key = 0; prj.scale = 0; prj.transpose = 0;
    for (int t = 0; t < 8; t++) prj.song[0][t] = prj.song[1][t] = F8_NONE;
    memset(prj.chains[0].phrase, F8_NONE, 16); memset(prj.chains[1].phrase, F8_NONE, 16);
}

/* ---- snapshots (PLAN.md, Performance mode): the performance parameters, and the runtime scales ---- */
static void snapshots(void)
{
    player_stop();
    model_new();                       /* (a clean project: the parameters below are all the section sets) */
    /* the parameters: set a state, save it, change everything, load it back (the one snapshot: save, change,
     * recall -- and nothing else) */
    CHECK(!player_snap_has(), "a snapshot is saved before one was saved");
    prj.tempo = 132; prj.transpose = 3; prj.key = 2; prj.scale = 4;
    prj.djf = 0x40; prj.lim = 0x20; prj.ott = 0x30;
    player_all_on();
    player_mute(2, 1);
    player_solo(5);
    player_snap_save();
    CHECK(player_snap_has(), "a save did not make a snapshot");
    prj.tempo = 90; prj.transpose = -4; prj.key = 7; prj.scale = 0;
    prj.djf = 0x00; prj.lim = 0xFF; prj.ott = 0x80;
    player_all_on();
    player_solo(1);
    CHECK(player_snap_load() == 0, "loading the snapshot failed");
    CHECK(prj.tempo == 132 && prj.transpose == 3, "the tempo or transpose did not come back (%d %d)",
          prj.tempo, prj.transpose);
    CHECK(prj.key == 2 && prj.scale == 4, "the key or scale did not come back (%d %d)", prj.key, prj.scale);
    CHECK(prj.djf == 0x40 && prj.lim == 0x20 && prj.ott == 0x30, "the master stage did not come back (%02X %02X %02X)",
          prj.djf, prj.lim, prj.ott);
    CHECK(player_muted(2) && !player_muted(0) && !player_muted(3), "the mute did not come back");
    CHECK(player_soloed(5) && !player_soloed(1), "the solo did not come back");

    /* the runtime scales: saved while they are live (a stop clears them, as it clears SCA and SCG), loaded
     * stopped -- and what the screens read (the view's sc_key / sc_scale, from sc_active) is what a note would
     * snap against, so it is the proof the state came back */
    prj.key = 0;
    prj.phrases[5].s[0].fx[0] = (f8_fx_t){ FX_SCA, 0x01 };   /* (key C, MAJOR on the track) */
    prj.phrases[6].s[0].fx[0] = (f8_fx_t){ FX_SCG, 0x07 };   /* (key C, BLUES on the song) */
    memset(prj.chains[0].phrase, F8_NONE, 16); prj.chains[0].phrase[0] = 5;
    memset(prj.chains[1].phrase, F8_NONE, 16); prj.chains[1].phrase[0] = 6;
    for (int t = 0; t < 8; t++) prj.song[0][t] = t == 0 ? 0 : t == 1 ? 1 : F8_NONE;
    player_play_song(0);
    frames(8000);                       /* (step 0's first tick runs both commands; inside step 1 at 132) */
    player_snap_save();
    player_stop();
    player_view_t v;
    frames(PLAT_HALF);
    player_view(&v);
    CHECK(v.sc_scale[0] == prj.scale && v.sc_scale[1] == prj.scale,
          "the scales' state survived a stop, where it should clear to the project's (%d %d)",
          v.sc_scale[0], v.sc_scale[1]);
    CHECK(player_snap_load() == 0, "loading the scales' snapshot failed");
    frames(PLAT_HALF);
    player_view(&v);
    CHECK(v.sc_key[0] == 0 && v.sc_scale[0] == 1, "the SCA did not come back (%d %d)", v.sc_key[0], v.sc_scale[0]);
    CHECK(v.sc_key[1] == 0 && v.sc_scale[1] == 7, "the SCG did not come back (%d %d)", v.sc_key[1], v.sc_scale[1]);
    player_stop();

    /* the sound of the set: an instrument in use (its params and a mod slot), the mixer's volumes, the
     * effects' rows -- saved for the instruments the session names, and only those (100 is nobody's) */
    model_inst_default(&prj.insts[3], IT_WAVSYNTH);
    prj.insts[3].p[0] = 0x21; prj.insts[3].mod[1].amt = 0x33;
    prj.phrases[5].s[1].inst = 3;                  /* (phrase 5 names it: the scan finds it in use) */
    prj.vol_track[2] = 0x40; prj.vol_del = 0x22;
    prj.fx_p[FXE_DEL][FXP_FB] = 0x31;
    prj.eq_gain[0] = -100; prj.ott_time = 0x41;
    prj.insts[100].p[0] = 0x5A;                    /* (not in use: not saved, and the load must not touch it) */
    player_snap_save();
    prj.vol_track[2] = 0; prj.vol_del = 0; prj.fx_p[FXE_DEL][FXP_FB] = 0;
    prj.eq_gain[0] = 0; prj.ott_time = 0;
    prj.insts[3].p[0] = 0x7F; prj.insts[3].mod[1].amt = 0;
    prj.insts[100].p[0] = 0x11;
    CHECK(player_snap_load() == 0, "loading the sound's snapshot failed");
    CHECK(prj.vol_track[2] == 0x40 && prj.vol_del == 0x22, "the mixer's volumes did not come back (%d %d)",
          prj.vol_track[2], prj.vol_del);
    CHECK(prj.fx_p[FXE_DEL][FXP_FB] == 0x31 && prj.eq_gain[0] == -100 && prj.ott_time == 0x41,
          "the effects or the EQ did not come back (%d %d %d)",
          prj.fx_p[FXE_DEL][FXP_FB], prj.eq_gain[0], prj.ott_time);
    CHECK(prj.insts[3].p[0] == 0x21 && prj.insts[3].mod[1].amt == 0x33,
          "the instrument did not come back (%d %d)", prj.insts[3].p[0], prj.insts[3].mod[1].amt);
    CHECK(prj.insts[100].p[0] == 0x11, "a load reached an instrument the session does not use (%d)",
          prj.insts[100].p[0]);

    /* the live effects join the snapshot: recall undoes whatever is held and redoes what the save held -- the
     * send maxed again with its base safe, the octave's held shift and the sounding retrig back, and a save
     * taken with nothing held recalls to a clean performance */
    model_inst_default(&prj.insts[4], IT_WAVSYNTH);
    memset(&prj.phrases[6], F8_NONE, sizeof prj.phrases[6]);
    prj.phrases[6].s[0].note = 60; prj.phrases[6].s[0].inst = 4;
    player_all_on();
    mo_n = 0;
    player_play_phrase(0, 6);
    frames(2000);                       /* (row 0 played: the track's instrument is 4 now) */
    prj.insts[4].del = 0x40;
    player_perf(0, PERF_DEL, 1);
    frames(256);
    CHECK(snd_send_max_at(0) == 2 && prj.insts[4].del == 0x40, "the held send did not go to max (%d)", snd_send_max_at(0));
    player_perf(0, PERF_OCTUP, 1);
    player_perf_retrig(0, PERF_RT16, 1);
    CHECK(player_oct(0) == 24 && player_rt(0) == PERF_RT16, "the holds did not take (%d %d)",
          player_oct(0), player_rt(0));
    player_snap_save();
    player_perf(0, PERF_DEL | PERF_OCTUP, 0);      /* (everything let go, then recalled) */
    player_perf_retrig(0, PERF_RT16, 0);
    frames(256);
    CHECK(!snd_send_max_at(0) && player_oct(0) == 0 && player_rt(0) == 0, "the release did not undo the holds");
    CHECK(player_snap_load() == 0, "loading the effects' snapshot failed");
    frames(256);
    CHECK(snd_send_max_at(0) == 2, "the recalled send is not held at max (%d)", snd_send_max_at(0));
    CHECK(player_oct(0) == 24, "the recalled octave did not come back (%d)", player_oct(0));
    CHECK(player_rt(0) == PERF_RT16, "the recalled retrig is not sounding (%d)", player_rt(0));
    player_perf_off();                  /* (a clean save: nothing held) */
    prj.insts[4].del = 0x40;
    player_snap_save();
    player_perf(0, PERF_DEL, 1);
    player_perf(0, PERF_OCTUP, 1);
    player_perf_retrig(0, PERF_RT16, 1);
    CHECK(player_snap_load() == 0, "loading the clean snapshot failed");
    frames(256);
    CHECK(!snd_send_max_at(0) && player_oct(0) == 0 && player_rt(0) == 0,
          "a clean save did not recall to a clean performance (%d %d %d)", snd_send_max_at(0), player_oct(0),
          player_rt(0));
    player_stop();
    /* the retrig rates are indexes, the held keys a bit each: two held together, one let go, the other still sounds
     * (the indexes OR'd as bits made 1/8 + 1/8T read as rate 7, past the table), and a snapshot of two held recalls */
    player_perf_off();
    player_perf_retrig(0, PERF_RT8, 1);
    player_perf_retrig(0, PERF_RT8T, 1);
    CHECK(player_rt(0) == PERF_RT8T, "the last pressed rate does not sound (%d)", player_rt(0));
    player_snap_save();
    player_perf_retrig(0, PERF_RT8T, 0);
    CHECK(player_rt(0) == PERF_RT8, "the rate still held does not take over (%d)", player_rt(0));
    player_perf_retrig(0, PERF_RT16, 1);
    player_perf_retrig(0, PERF_RT16, 0);
    CHECK(player_rt(0) == PERF_RT8, "a rate pressed and let go changed the held one (%d)", player_rt(0));
    CHECK(player_snap_load() == 0, "loading the two-rate snapshot failed");
    CHECK(player_rt(0) == PERF_RT8T, "the recalled two-rate retrig is not the last pressed (%d)", player_rt(0));
    player_perf_retrig(0, PERF_RT8T, 0);
    player_perf_retrig(0, PERF_RT8, 0);
    CHECK(player_rt(0) == 0, "the retrigs did not all let go (%d)", player_rt(0));
    /* a send held across a row that changes the track's instrument is let go on the instrument it took */
    player_perf_off();
    memset(&prj.phrases[6], F8_NONE, sizeof prj.phrases[6]);
    prj.phrases[6].s[0].note = 60; prj.phrases[6].s[0].inst = 4;
    prj.phrases[6].s[1].note = 62; prj.phrases[6].s[1].inst = 5;
    prj.insts[4].del = 0x40; prj.insts[5].del = 0x20;
    player_play_phrase(0, 6);
    frames(2000);
    player_perf(0, PERF_DEL, 1);
    frames(24000);                     /* (row 1: the track's instrument is 5 now) */
    player_perf(0, PERF_DEL, 0);
    CHECK(prj.insts[4].del == 0x40, "the send stayed maxed on the instrument it took (%d)", prj.insts[4].del);
    player_stop();
    prj.insts[4].del = 0x40; prj.insts[5].del = 0x20;
    /* a glide cut by PSL 00 the same row the next note arrives: no divide by the zero glide time (the sanitizer
     * aborts the run on it) */
    memset(&prj.phrases[6], F8_NONE, sizeof prj.phrases[6]);
    prj.phrases[6].s[0].note = 64; prj.phrases[6].s[0].inst = 4;
    prj.phrases[6].s[0].fx[0].cmd = FX_PSL; prj.phrases[6].s[0].fx[0].val = 8;
    prj.phrases[6].s[1].note = 67; prj.phrases[6].s[1].inst = 4;
    prj.phrases[6].s[1].fx[0].cmd = FX_PSL; prj.phrases[6].s[1].fx[0].val = 0;
    player_play_phrase(0, 6);
    frames(40000);
    player_stop();
    /* a groove of zeros gives the default step, not a step of nothing (the player once skipped a phrase's rows) */
    {
        f8_groove_t keep = prj.grooves[0];
        memset(&prj.grooves[0], F8_NONE, sizeof prj.grooves[0]);
        prj.grooves[0].t[0] = 0;
        memset(&prj.phrases[6], F8_NONE, sizeof prj.phrases[6]);
        prj.phrases[6].s[0].note = 60; prj.phrases[6].s[0].inst = 4;
        player_play_phrase(0, 6);
        frames(6000);
        player_view_t gv; player_view(&gv);
        CHECK(gv.step[0] < 4, "a groove of zeros skipped the rows (step %d)", gv.step[0]);
        player_stop();
        prj.grooves[0] = keep;
    }
    /* the recorded commands are performance state too: the phrases that carry them are saved with their
     * rows, so a recall undoes a recording made after the save -- commands and added lines alike -- and
     * leaves one made before it standing */
    memset(&prj.phrases[7], F8_NONE, sizeof prj.phrases[7]);
    prj.phrases[7].s[3].fx[0].cmd = FX_OCT; prj.phrases[7].s[3].fx[0].val = 0x18;
    player_snap_save();
    prj.phrases[7].s[3].fx[0].cmd = FX_NONE;             /* (the recording, deleted after the save) */
    prj.phrases[7].s[5].note = 60;                       /* (a line added after the save) */
    CHECK(player_snap_load() == 0, "loading the rows' snapshot failed");
    CHECK(prj.phrases[7].s[3].fx[0].cmd == FX_OCT && prj.phrases[7].s[3].fx[0].val == 0x18,
          "the recalled rows did not restore the recorded command (%02X)", prj.phrases[7].s[3].fx[0].cmd);
    CHECK(prj.phrases[7].s[5].note == F8_NONE, "the recalled rows did not undo the line added after the save (%d)",
          prj.phrases[7].s[5].note);
    /* and the flow the user hit: the snapshot is taken BEFORE anything is recorded -- the song's phrases are
     * captured at the save whether they hold commands or not, so a command written after the save is undone
     * by the recall (the first cut scanned only for phrases already holding commands, and a recording made
     * after the save was never captured) */
    prj.chains[0].phrase[0] = 7; prj.song[0][0] = 0;
    prj.phrases[7].s[3].fx[0].cmd = FX_NONE; prj.phrases[7].s[3].fx[0].val = 0;   /* (clean at the save) */
    player_snap_save();
    prj.phrases[7].s[3].fx[0].cmd = FX_RVR; prj.phrases[7].s[3].fx[0].val = 1;    /* (recorded after it) */
    CHECK(player_snap_load() == 0, "loading the after-the-save snapshot failed");
    CHECK(prj.phrases[7].s[3].fx[0].cmd == FX_NONE,
          "the recall did not undo a command recorded after the save (%02X)", prj.phrases[7].s[3].fx[0].cmd);

    player_all_on();                     /* (the loads' mutes and solo are the state they came back as: cleared,
                                          * or the next test's tracks would be gated by them) */
}

/* ---- the phrase's rotation: the loop starts at the phrase's rot and wraps back to it, every pass ---- */
/* The M8's rule for the parameter commands: a note with an instrument number starts from the instrument; a note
 * without one keeps what the commands set (REV FF on row 0 still sends on row 2's note; row 4's instrument number
 * puts the instrument's REV back). PIT the same */
static void param_hold(void)
{
    player_stop();
    model_new();
    player_all_on();
    model_inst_default(&prj.insts[0], IT_WAVSYNTH); prj.insts[0].rev = 0x10;
    memset(&prj.phrases[3], F8_NONE, sizeof prj.phrases[3]);
    for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[3].s[i].fx[k] = (f8_fx_t){ FX_NONE, 0 };
    prj.phrases[3].s[0].note = 60; prj.phrases[3].s[0].inst = 0;
    prj.phrases[3].s[0].fx[0] = (f8_fx_t){ FX_REV, 0xFF };
    prj.phrases[3].s[0].fx[1] = (f8_fx_t){ FX_PIT, 0x02 };
    prj.phrases[3].s[2].note = 62;                           /* (no instrument number: held) */
    prj.phrases[3].s[4].note = 64; prj.phrases[3].s[4].inst = 0;   /* (one: the instrument's again) */
    player_play_phrase(0, 3);
    const int step = PLAT_RATE * 60 / (120 * 4);             /* (a step at 120, six ticks of 24 a beat) */
    frames(step * 2 + step / 2);                             /* (inside row 2) */
    CHECK(snd_active(0) && snd_voice_inst(0)->rev == 0xFF && snd_note(0) == 64,
          "a note with no instrument number: REV %02X (want FF, held), sounding %d (want 64: 62 + PIT 02)",
          snd_voice_inst(0)->rev, snd_note(0));
    frames(step * 2);                                        /* (inside row 4) */
    CHECK(snd_active(0) && snd_voice_inst(0)->rev == 0x10 && snd_note(0) == 64,
          "a note with an instrument number: REV %02X (want 10, the instrument's), sounding %d (want 64, no PIT)",
          snd_voice_inst(0)->rev, snd_note(0));
    player_stop();
}

static void phrase_rotation(void)
{
    player_stop();
    model_new();
    player_all_on();                     /* (the snapshots' loads leave their mutes and solo: this track must
                                          * sound, and the solo gate is trigger's) */
    model_inst_default(&prj.insts[2], IT_MIDIOUT); prj.insts[2].p[MP_CHAN] = 7;
    memset(&prj.phrases[3], F8_NONE, sizeof prj.phrases[3]);
    for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[3].s[i].fx[k].cmd = FX_NONE;
    prj.phrases[3].s[0].note = 60; prj.phrases[3].s[0].inst = 2;
    prj.phrases[3].s[5].note = 62; prj.phrases[3].s[5].inst = 2;
    prj.phrases[3].rot = 4;
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(200000);                      /* (two loops at the default tempo: 62, 60, then 62, 60 again) */
    player_stop();
    /* two loops: the first plays rows 4..15 (62 at 5) then 0..3 (60 at 0); a wrap to row 0 instead of the
     * rotation would make the second pass 60 first -- the order tells */
    int a = mo_find(0, 0x96, 62, -1);
    int b = a >= 0 ? mo_find(a, 0x96, 60, -1) : -1;
    int c = b >= 0 ? mo_find(b, 0x96, 62, -1) : -1;
    int d = c >= 0 ? mo_find(c, 0x96, 60, -1) : -1;
    CHECK(a >= 0 && b > a && c > b && d > c, "rot 4: the loop did not start at row 4 and wrap to it (%d %d %d %d)",
          a, b, c, d);

    /* the track's live ROT: a command sets it (00-0F: the row its phrase starts at; any other value: the
     * phrase's own), a snapshot carries it, and it is performance state -- it stands across the stops, so a
     * recalled rotation survives the stop every play start runs. The phrase's own rot goes back to 0:
     * everything below is the track's layer */
    prj.phrases[3].rot = 0;
    prj.phrases[3].s[0].note = F8_NONE;              /* (row 0 carries the command only) */
    prj.phrases[3].s[0].fx[0] = (f8_fx_t){ FX_ROT, 0x04 };
    prj.phrases[3].s[2].note = 60; prj.phrases[3].s[2].inst = 2;
    prj.phrases[3].s[8].note = 62; prj.phrases[3].s[8].inst = 2;
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(2000);                       /* (row 0's tick ran: the command set the track's ROT) */
    player_snap_save();
    player_stop();

    /* FX_ROT FF clears it: a short play runs the command (the start was already chosen), and the play after
     * starts at the phrase's own row 0 -- the first note tells */
    prj.phrases[3].s[0].fx[0] = (f8_fx_t){ FX_ROT, 0xFF };
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(200000);                      /* (the loop starts at 4 -- row 0, where the command is, comes at its
                                          * end: a whole loop's worth of frames to reach it) */
    player_stop();
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(200000);
    player_stop();
    int first = -1;
    for (int i = 0; i < mo_n; i++) if (mo[i][0] == 0x96) { first = mo[i][1]; break; }
    CHECK(first == 60, "with the ROT cleared the loop did not start at row 0 (first note %d)", first);

    /* the recall: the snapshot's rotation stands across the stops in between, and every loop starts there --
     * each pass is 62 (row 8), 60 (row 2), starting at row 4 like the live track it came from */
    CHECK(player_snap_load() == 0, "loading the ROT's snapshot failed");
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(200000);                      /* (two loops: each starts at the recalled row 4) */
    player_stop();
    int e = mo_find(0, 0x96, 62, -1), f = e >= 0 ? mo_find(e, 0x96, 60, -1) : -1;
    int g = f >= 0 ? mo_find(f, 0x96, 62, -1) : -1, h = g >= 0 ? mo_find(g, 0x96, 60, -1) : -1;
    CHECK(e >= 0 && f > e && g > f && h > g,
          "the recalled ROT did not start the loops at row 4 (%d %d %d %d)", e, f, g, h);
}

/* ---- the performance effects: momentary while held, independent (more than one at a time) ---- */
static void perf(void)
{
    player_stop();
    model_new();
    player_all_on();
    model_inst_default(&prj.insts[2], IT_MIDIOUT); prj.insts[2].p[MP_CHAN] = 7;
    prj.insts[2].del = 0x20;
    memset(&prj.phrases[3], F8_NONE, sizeof prj.phrases[3]);
    for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[3].s[i].fx[k].cmd = FX_NONE;
    prj.phrases[3].s[0].note = 60; prj.phrases[3].s[0].inst = 2;

    /* the octaves: the note plays transposed while held, as written once let go */
    mo_n = 0;
    player_perf(0, PERF_OCTUP, 1);
    player_play_phrase(0, 3);
    frames(2000);
    player_stop();
    CHECK(mo_find(0, 0x96, 84, -1) >= 0, "PERF_OCTUP: the note did not play two octaves up");
    player_perf(0, PERF_OCTUP, 0);
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(2000);
    player_stop();
    CHECK(mo_find(0, 0x96, 60, -1) >= 0, "the release did not put the octave back");
    mo_n = 0;
    player_perf(0, PERF_OCTDN, 1);
    player_play_phrase(0, 3);
    frames(2000);
    player_stop();
    CHECK(mo_find(0, 0x96, 36, -1) >= 0, "PERF_OCTDN: the note did not play two octaves down");
    /* both octaves at once: they cancel -- the note as written */
    player_perf(0, PERF_OCTUP, 1);
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(2000);
    player_stop();
    CHECK(mo_find(0, 0x96, 60, -1) >= 0, "both octaves held: the note is %d, not 60", 60);
    player_perf(0, PERF_OCTUP | PERF_OCTDN, 0);

    /* the sends: held at max on the track alone, the instrument not touched (two tracks share it here) */
    prj.chains[0].phrase[0] = 3;
    prj.song[0][0] = prj.song[0][1] = 0;
    mo_n = 0;
    player_play_song(0);
    frames(2000);                       /* (both tracks on phrase 3: their instrument is 2) */
    player_perf(0, PERF_DEL, 1); player_perf(1, PERF_REV, 1); frames(512);
    CHECK(snd_send_max_at(0) == 2 && snd_send_max_at(1) == 4 && prj.insts[2].del == 0x20,
          "the held sends: %d %d, the instrument's DELAY %02X", snd_send_max_at(0), snd_send_max_at(1), prj.insts[2].del);
    player_perf(0, PERF_DEL, 0); player_perf(1, PERF_REV, 0); frames(512);
    CHECK(!snd_send_max_at(0) && !snd_send_max_at(1), "a send let go is still held");
    /* and off clears everything held (the mode turning off mid-hold) */
    player_perf(0, PERF_CHO | PERF_DEL, 1);
    player_perf(1, PERF_OCTUP, 1);
    player_perf_off(); frames(512);
    CHECK(!snd_send_max_at(0) && !player_oct(1), "perf_off left a send or the octave");
    /* the stop clears what is held too: a reverse latched by a command whose off was deleted, a send a command
     * maxed -- nothing outlives the stop, and the next start runs the commands' state fresh (the user's reverse
     * that kept looping in reverse after the row's command was deleted) */
    player_perf(0, PERF_REVR | PERF_DEL, 1);
    CHECK(player_perf_bits(0) == (PERF_REVR | PERF_DEL), "the hold did not take (%02X)", player_perf_bits(0));
    player_stop();
    frames(512);                         /* (the stop is a request: let it run before reading the state) */
    CHECK(player_perf_bits(0) == 0 && !snd_send_max_at(0), "the stop left effects held (%02X)", player_perf_bits(0));
    /* the master filter: held, it closes low or opens high over the mix; the first holder saves what was
     * there and the last lets it back -- as the sends' bases do */
    prj.djf = 0x80;
    player_perf(0, PERF_LPF, 1);
    CHECK(prj.djf == 0x7F, "the held LPF did not start the sweep open (%02X)", prj.djf);
    player_perf(1, PERF_LPF, 1);
    player_perf(0, PERF_LPF, 0);        /* (track 1 still holds it) */
    CHECK(prj.djf == 0x7F, "the filter came back while a second track still holds it (%02X)", prj.djf);
    player_perf(1, PERF_LPF, 0);
    CHECK(prj.djf == 0x80, "the last holder did not put the filter back (%02X)", prj.djf);
    player_perf(0, PERF_HPF, 1);
    CHECK(prj.djf == 0x81, "the held HPF did not start the sweep open (%02X)", prj.djf);
    player_perf(0, PERF_HPF, 0);
    CHECK(prj.djf == 0x80, "the HPF's release did not put the filter back (%02X)", prj.djf);
    /* the sweep: on the song's clock a held filter runs from open to its setting in a bar (96 ticks) and
     * stays there; the release puts it back */
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(500);
    player_perf(0, PERF_LPF, 1);
    frames(48000);
    CHECK(prj.djf < 0x7F && prj.djf > PERF_DJF_LPF, "the LPF is not mid-sweep half a bar in (%02X)", prj.djf);
    frames(60000);
    CHECK(prj.djf == PERF_DJF_LPF, "the LPF's sweep did not end at its setting (%02X)", prj.djf);
    player_perf(0, PERF_LPF, 0);
    CHECK(prj.djf == 0x80, "the swept LPF's release did not put the filter back (%02X)", prj.djf);
    player_perf(0, PERF_HPF, 1);
    frames(110000);
    CHECK(prj.djf == PERF_DJF_HPF, "the HPF's sweep did not end at its setting (%02X)", prj.djf);
    player_perf(0, PERF_HPF, 0);
    player_stop();
    frames(2000);
    /* a recorded FLS replays the same sweep: 01 low-pass on its row, 00 lets go */
    prj.phrases[3].s[0].fx[0] = (f8_fx_t){ FX_FLS, 1 };
    prj.phrases[3].s[2].fx[0] = (f8_fx_t){ FX_FLS, 0 };
    player_play_phrase(0, 3);
    frames(9000);                       /* (row 1: the sweep is on) */
    CHECK((player_perf_bits(0) & PERF_LPF) && prj.djf < 0x7F, "the recorded FLS did not start the sweep (%04X, %02X)",
          player_perf_bits(0), prj.djf);
    frames(6000);                       /* (row 2: let go) */
    CHECK(!(player_perf_bits(0) & PERF_LPF) && prj.djf == 0x80, "the recorded FLS 00 did not let go (%04X, %02X)",
          player_perf_bits(0), prj.djf);
    player_stop();
    frames(2000);
    prj.phrases[3].s[0].fx[0].cmd = FX_NONE; prj.phrases[3].s[2].fx[0].cmd = FX_NONE;
    /* the wobble, the track's own filter's: on the transport's beat, not the press; a cycle a 1/4, 1/8, 1/16; the
     * mix's filter not touched, and the HPF's sweep beside it running on. (A quarter at 120 is 22050 frames) */
    {
        static const uint32_t WB[3] = { PERF_WOB4, PERF_WOB8, PERF_WOB16 };
        static const uint8_t code[3] = { 0x10, 0x20, 0x32 };
        for (int r = 0; r < 3; r++) for (int late = 0; late < 2; late++) {
            prj.djf = 0x80;
            player_play_phrase(0, 3);
            int at = 0;
            for (; at < (late ? 9984 : 1024); at += PLAT_HALF) frames(PLAT_HALF);    /* (pressed late, off the beat) */
            CHECK(snd_wob_at(0) == -1, "a wobble with none held (%d)", snd_wob_at(0));
            player_perf(0, WB[r], 1);
            int opens = 0, off = 0, top = 0, was = 0;
            const double per = 22050.0 / (1 << r);
            while (at < 88200) {
                frames(PLAT_HALF); at += PLAT_HALF;
                int d = snd_wob_at(0);
                if (d > top) top = d;
                if (was > 160 && d < 64) {              /* (it opened: in the audio half the beat is in) */
                    double ph = at / per; ph -= (int)ph; if (ph > .5) ph -= 1;
                    opens++; if (ph * per > PLAT_HALF + 64 || ph * per < -64) off++;
                }
                was = d;
            }
            CHECK(opens >= (4 << r) - 3 && opens <= (4 << r) && !off && top > 235 && top <= 256,
                  "wobble %d late %d: opened %d times in a bar, %d off the beat, closed to %d", r, late, opens, off, top);
            CHECK(prj.djf == 0x80 && snd_wob_at(1) == -1, "the wobble moved the mix's filter or another track's (%02X %d)", prj.djf, snd_wob_at(1));
            player_perf(0, PERF_HPF, 1); frames(40000);
            CHECK(prj.djf > 0x90 && snd_wob_at(0) >= 0, "the HPF's sweep beside the wobble: %02X, wobble %d", prj.djf, snd_wob_at(0));
            player_perf(0, WB[r], 0);
            const int swept = prj.djf; frames(3000);
            CHECK(prj.djf >= swept && snd_wob_at(0) == -1, "the wobble's release disturbed the sweep (%02X, was %02X)", prj.djf, swept);
            player_perf(0, PERF_HPF, 0);
            player_stop(); frames(500);
        }
        /* held over a stop: let go; pressed stopped, it stands open; another project in: let go */
        player_play_phrase(0, 3); frames(20000);
        player_perf(0, PERF_WOB8, 1); frames(5000);
        player_stop(); frames(500);
        CHECK(player_perf_bits(0) == 0 && snd_wob_at(0) == -1, "the stop left the wobble (%x, %d)", player_perf_bits(0), snd_wob_at(0));
        player_perf(0, PERF_WOB8 | PERF_CHOP, 1); frames(5000);
        CHECK(snd_wob_at(0) == 0, "stopped, the held wobble does not stand open (%d)", snd_wob_at(0));
        player_snap_clear(); frames(500);
        CHECK(snd_wob_at(0) == -1 && player_perf_bits(0) == 0, "a held wobble outlived the project (%d)", snd_wob_at(0));
        /* the snapshot keeps every bit, the chop's (past 16) too */
        player_perf(0, PERF_CHOP | PERF_WOB16, 1); player_snap_save(); player_perf_off();
        CHECK(player_perf_bits(0) == 0, "perf_off left the wobble or the chop");
        player_snap_load();
        CHECK(player_perf_bits(0) == (int)(PERF_CHOP | PERF_WOB16), "the snapshot lost the chop or the wobble (%x)", player_perf_bits(0));
        player_perf_off();
        /* recorded: FLS 1x-3x (x 2 the high-pass), GTG 02 the chop, 03 both, off again */
        for (int r = 0; r < 3; r++) {
            prj.phrases[3].s[0].fx[0] = (f8_fx_t){ FX_FLS, code[r] };
            prj.phrases[3].s[0].fx[1] = (f8_fx_t){ FX_GTG, (uint8_t)(r + 1) };
            prj.phrases[3].s[2].fx[0] = (f8_fx_t){ FX_FLS, 0 };
            prj.phrases[3].s[2].fx[1] = (f8_fx_t){ FX_GTG, 0xFF };
            player_play_phrase(0, 3); frames(9000);
            int want = (int)(WB[r] | (r == 2 ? PERF_HPF : 0) | (r != 1 ? PERF_GATE : 0) | (r ? PERF_CHOP : 0));
            CHECK(player_perf_bits(0) == want, "recorded FLS %02X GTG %02X: %x, not %x", code[r], r + 1, player_perf_bits(0), want);
            frames(6000);
            CHECK(player_perf_bits(0) == 0 && prj.djf == 0x80, "the recorded wobble and chop did not let go (%x, %02X)", player_perf_bits(0), prj.djf);
            player_stop(); frames(2000);
        }
        for (int k = 0; k < 2; k++) prj.phrases[3].s[0].fx[k].cmd = prj.phrases[3].s[2].fx[k].cmd = FX_NONE;
        /* the chop heard: two tracks ring one long note; the chopped one is silent about half the time, eight times
         * a half bar, the other never; let go, it is back without a new note */
        const f8_inst_t was = prj.insts[2];
        const uint8_t s0 = prj.song[0][0], s1 = prj.song[0][1], c0 = prj.chains[0].phrase[0], c1 = prj.chains[0].phrase[1];
        model_inst_default(&prj.insts[2], IT_WAVSYNTH);
        for (int k = 1; k < 4; k++) prj.insts[2].mod[k].type = MT_OFF;
        prj.insts[2].mod[0].type = MT_ADSR; prj.insts[2].mod[0].dest = MD_VOL; prj.insts[2].mod[0].amt = 0xFF;   /* (sustained) */
        prj.insts[2].mod[0].a = 0; prj.insts[2].mod[0].b = 0; prj.insts[2].mod[0].c = 0xFF; prj.insts[2].mod[0].d = 0;
        prj.chains[0].phrase[0] = 3; prj.chains[0].phrase[1] = F8_NONE;
        prj.song[0][0] = prj.song[0][1] = 0;
        player_play_song(0); frames(4000);
        player_perf(0, PERF_CHOP, 1);
        int mute0 = 0, mute1 = 0, cuts = 0, n = 0, z = 0;
        for (int at = 0; at < 44100; at += PLAT_HALF, n++) {
            uint8_t l, rr;
            frames(PLAT_HALF);
            snd_meter(1, &l, &rr); mute1 += !l && !rr;
            snd_meter(0, &l, &rr); mute0 += !l && !rr;
            if (!l && !z) cuts++;
            z = !l;
        }
        CHECK(!mute1, "the chop silenced another track (%d of %d)", mute1, n);
        CHECK(mute0 > n * 2 / 5 && mute0 < n * 3 / 5 && cuts >= 7 && cuts <= 9, "the chop: silent %d of %d, %d cuts", mute0, n, cuts);
        player_perf(0, PERF_CHOP, 0); mute0 = 0;
        for (int at = 0; at < 10000; at += PLAT_HALF) { uint8_t l, rr; frames(PLAT_HALF); snd_meter(0, &l, &rr); mute0 += !l; }
        CHECK(!mute0, "the note did not come back after the chop (%d)", mute0);
        player_stop(); frames(4000);
        /* the wobble heard, on an instrument with no filter: the end of each beat duller than its start; held on
         * another track, or let go, not */
        for (int k = 0; k < 3; k++) {
            player_play_phrase(0, 3); frames(2 * PLAT_HALF);
            player_perf(k == 1, PERF_WOB4, 1);
            if (k == 2) { frames(12000); player_perf(0, PERF_WOB4, 0); }
            double open = 0, shut = 0;
            for (int at = k == 2 ? 14 * 1024 : 512; at < 88200; at += PLAT_HALF) {
                frames(PLAT_HALF);
                double e = 0;
                for (int i = 2; i < PLAT_HALF * 2; i += 2) { double d = buf[i] - buf[i - 2]; e += d * d; }
                int ph = at % 22050;
                if (ph > 1000 && ph < 5000) open += e; else if (ph > 17000 && ph < 21000) shut += e;
            }
            if (k == 0) CHECK(open > 4 * shut && shut > 0, "the wobble is not heard (open %g, shut %g)", open, shut);
            else CHECK(open < 1.5 * shut && shut < 1.5 * open, "a wobble %s is heard (%g, %g)", k == 1 ? "on another track" : "let go", open, shut);
            player_perf(k == 1, PERF_WOB4, 0);
            player_stop(); frames(4000);
        }
        player_stop(); frames(4000);
        prj.insts[2] = was;
        prj.song[0][0] = s0; prj.song[0][1] = s1; prj.chains[0].phrase[0] = c0; prj.chains[0].phrase[1] = c1;
        /* the recorded retrig: RTG 02 on row 4 strikes its note every 1/16 until the FF on row 8, whose own note is
         * heard, once; every pass over the phrase the same. An FF and a new rate on one row: a new slice from it.
         * A recorded reverse hands back the same way */
        const f8_phrase_t ph0 = prj.phrases[3];
        f8_step_t *st = prj.phrases[3].s;
        st[0].note = F8_NONE;
        st[4].note = 70; st[4].inst = 2; st[6].note = 72; st[6].inst = 2; st[8].note = 71; st[8].inst = 2;
        for (int k = 0; k < 3; k++) {
            st[4].fx[0] = (f8_fx_t){ k == 2 ? FX_RVR : FX_RTG, k == 2 ? 1 : 2 };
            st[8].fx[0] = (f8_fx_t){ k == 2 ? FX_RVR : FX_RTG, 0xFF };
            if (k == 1) { st[8].fx[1] = (f8_fx_t){ FX_RTG, 3 }; st[12].fx[0] = (f8_fx_t){ FX_RTG, 0xFF }; }
            else { st[8].fx[1].cmd = FX_NONE; st[12].fx[0].cmd = FX_NONE; }
            mo_n = 0;
            player_play_phrase(0, 3);
            frames(88200 * 2 - 2000);
            int c70 = 0, c71 = 0, c72 = 0;
            for (int q = 0; q < mo_n; q++) if (mo[q][0] == 0x96) { c70 += mo[q][1] == 70; c71 += mo[q][1] == 71; c72 += mo[q][1] == 72; }
            CHECK(c70 == (k == 2 ? 2 : 8) && c71 == (k == 1 ? 4 : 2) && c72 == 0,
                  "recorded %s %d: over two passes 70 struck %d, 72 %d, 71 %d", k == 2 ? "reverse" : "retrig", k, c70, c72, c71);
            CHECK(!player_rt(0) && !player_perf_bits(0), "the recorded %d did not let go", k);
            player_stop(); frames(2000);
        }
        prj.phrases[3] = ph0;
    }
    /* the bend and the scale take their bits like any held effect (the glide itself is tick()'s pbn) */
    player_perf(0, (uint16_t)(PERF_BENDUP | PERF_SCALE), 1);
    CHECK(player_perf_bits(0) == (int)(PERF_BENDUP | PERF_SCALE), "the bend/scale bits did not take (%04X)",
          player_perf_bits(0));
    player_perf(0, (uint16_t)(PERF_BENDUP | PERF_SCALE), 0);
    CHECK(player_perf_bits(0) == 0, "the bend/scale release left bits (%04X)", player_perf_bits(0));

    /* reverse: the rows go back while held -- from row 0 the wrap is 15, then 14, and that row sounds */
    prj.phrases[3].s[2].note = 64; prj.phrases[3].s[2].inst = 2;
    prj.phrases[3].s[14].note = 62; prj.phrases[3].s[14].inst = 2;
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(500);
    player_perf(0, PERF_REVR, 1);
    frames(30000);
    player_perf(0, PERF_REVR, 0);
    player_stop();
    CHECK(mo_find(0, 0x96, 62, -1) >= 0, "reverse did not walk the rows back to 14");

    /* reverse takes the retrig's resume: held from row 2 for 60 ticks, the notes walk back (row 0's note
     * sounds), the cursor runs on forward beneath them, and the release lands on it -- row 14 comes about
     * 11 ticks after the release (tick 84), not 36 ticks later from a cursor that had gone back */
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(13000);
    mo_n = 0;
    player_perf(0, PERF_REVR, 1);
    frames(60000);
    int rv0 = 0;
    for (int i = 0; i < mo_n; i++) rv0 += mo[i][0] == 0x96 && mo[i][1] == 60;
    CHECK(rv0 >= 1, "the held reverse did not walk the notes back to row 0 (%d)", rv0);
    player_perf(0, PERF_REVR, 0);
    mo_n = 0;
    frames(15000);
    player_stop();
    CHECK(mo_find(0, 0x96, 62, -1) >= 0, "the reverse's release did not land on the cursor's row (row 14 silent)");
    /* the momentary mute: nothing sounds while held, the cursor runs on -- the release lands on the row it
     * reached (row 14 comes), not on row 0 again */
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(1000);
    player_perf(0, PERF_MUTE, 1);
    mo_n = 0;
    frames(30000);
    int fz = 0;
    for (int i = 0; i < mo_n; i++) fz += mo[i][0] == 0x96;
    CHECK(fz == 0, "muted: %d notes struck, not 0", fz);
    player_perf(0, PERF_MUTE, 0);
    frames(60000);
    player_stop();
    CHECK(mo_find(0, 0x96, 62, -1) >= 0, "the release did not land on the cursor's row (row 14 silent)");

    /* the rows and the metronome keep one time from the first beat on: a note every fourth row is struck in the audio
     * half its click is (the first row was a tick short, so every beat after it came a tick before its click) */
    {
        const f8_phrase_t keep = prj.phrases[3];
        for (int r = 0; r < 16; r++) { prj.phrases[3].s[r].note = r % 4 ? F8_NONE : 60; prj.phrases[3].s[r].inst = 2; for (int k = 0; k < 3; k++) prj.phrases[3].s[r].fx[k].cmd = FX_NONE; }
        player_metronome(5);
        player_play_phrase(0, 3);
        int beats = 0, apart = 0;
        for (int i = 0; i < 700; i++) {
            mo_n = metro_n = 0;
            frames(PLAT_HALF);
            beats += metro_n; apart += metro_n != mo_count(0x96);
        }
        CHECK(beats >= 8 && !apart, "the metronome and the notes: %d clicks, %d halves with one and not the other", beats, apart);
        player_metronome(0);
        player_stop(); frames(1000);
        prj.phrases[3] = keep;
    }

    /* gate: the row's note struck again at a short rate with a hard cut -- several strikes inside one row */
    mo_n = 0;
    player_perf(0, PERF_GATE, 1);
    player_play_phrase(0, 3);
    frames(10000);
    player_perf(0, PERF_GATE, 0);
    player_stop();
    int gs = 0;
    for (int i = 0; i < mo_n; i++) gs += mo[i][0] == 0x96 && mo[i][1] == 60;
    CHECK(gs == 2, "the gate struck the row %d times, not 2 (every 1/32 of a 1/16)", gs);
    /* pressed late, still on the row's own grid: the strike three ticks in, not three after the key */
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(1500);                        /* (a tick and a half in) */
    player_perf(0, PERF_GATE, 1);
    frames(1000);                        /* (before the third) */
    CHECK(mo_count(0x96) == 1, "the late gate struck early (%d)", mo_count(0x96));
    frames(1000);
    CHECK(mo_count(0x96) == 2, "the late gate did not strike on the grid (%d)", mo_count(0x96));
    player_perf(0, PERF_GATE, 0);
    player_stop(); frames(500);

    /* the retrigs (the user's correction: "entire phrase should retrig at that point, not progress" -- the
     * point in the phrase the key was pressed at): pressed inside row 2, the held 1/32 re-strikes row 2 every
     * three ticks and the phrase never moves past that slice -- and a plain play is one note */
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(13000);                      /* (about 13 ticks: inside row 2's span, ticks 12-17) */
    mo_n = 0;
    player_perf_retrig(0, PERF_RT32, 1);
    frames(6000);                       /* (about six ticks: row 2 struck again every three) */
    player_stop();
    int held_n = 0, held_row0 = 0, held_row14 = 0;
    for (int i = 0; i < mo_n; i++) {
        if (mo[i][0] != 0x96) continue;
        if (mo[i][1] == 64) held_n++;
        else if (mo[i][1] == 60) held_row0++;
        else if (mo[i][1] == 62) held_row14++;
    }
    CHECK(held_n >= 2, "the held 1/32 retrig did not re-trigger the phrase at the press point (%d note%s)",
          held_n, held_n == 1 ? "" : "s");
    CHECK(held_row0 == 0, "the held retrig wound the phrase past its press point (row 0's note %d time(s))",
          held_row0);
    CHECK(held_row14 == 0, "the held retrig let the phrase progress past the slice (row 14's note %d time(s))",
          held_row14);
    player_perf_retrig(0, PERF_RT32, 0);
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(5000);
    player_stop();
    int plain_n = 0;
    for (int i = 0; i < mo_n; i++) plain_n += mo[i][0] == 0x96 && mo[i][1] == 60;
    CHECK(plain_n == 1, "the retrig sounded without the key held (%d notes)", plain_n);
    player_stop();
    /* the 1/4's window: the phrase loops a quarter note's worth of rows -- four steps at the default step
     * length -- from the pressed row. From row 2: rows 2 to 5 repeat, and the slice's neighbors stay
     * silent (the user's: "it just retrigs a single step even when the retrig is 1/4 -- it should be
     * playing four steps") */
    prj.phrases[3].s[5].note = 65; prj.phrases[3].s[5].inst = 2;
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(13000);                      /* (about 13 ticks: inside row 2) */
    mo_n = 0;
    player_perf_retrig(0, PERF_RT4, 1);
    frames(60000);                      /* (about sixty ticks: two windows and more) */
    player_perf_retrig(0, PERF_RT4, 0);
    player_stop();
    int w64 = 0, w65 = 0, w60 = 0, w62 = 0;
    for (int i = 0; i < mo_n; i++) {
        if (mo[i][0] != 0x96) continue;
        if (mo[i][1] == 64) w64++;
        else if (mo[i][1] == 65) w65++;
        else if (mo[i][1] == 60) w60++;
        else if (mo[i][1] == 62) w62++;
    }
    CHECK(w64 >= 2 && w65 >= 2, "the 1/4 window did not loop its four rows (%d %d)", w64, w65);
    CHECK(w60 == 0 && w62 == 0, "the 1/4 window left its slice (row 0's note %d, row 14's %d)", w60, w62);
    /* the press makes no attack of its own: the row is sounding from its start, the retrig's first hit lands
     * on the rate's grid counted from the row's first tick (a second attack on the sounding note was the
     * partial overlap) */
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(13000);                      /* (tick 13: one tick into row 2, which began at 12) */
    mo_n = 0;
    player_perf_retrig(0, PERF_RT8, 1);
    frames(600);                        /* (under a tick: nothing yet) */
    int pn = 0;
    for (int i = 0; i < mo_n; i++) pn += mo[i][0] == 0x96;
    CHECK(pn == 0, "the retrig press struck at once (%d notes)", pn);
    frames(12000);                      /* (the 1/8's window, 12 ticks from the row's start: its hit at tick 24) */
    player_perf_retrig(0, PERF_RT8, 0);
    player_stop();
    pn = 0;
    for (int i = 0; i < mo_n; i++) pn += mo[i][0] == 0x96 && mo[i][1] == 64;
    CHECK(pn == 1, "the 1/8 did not hit once on the row's grid (%d)", pn);
    /* pressed on a row with no note, the retrig waits: the cursor plays on, heard, and the first row with a
     * note starts the slice (the user's: "while it is held on a blank area the cursor should just proceed
     * until it hits a note"). From row 3 (blank, ticks 18-23) a 1/16 arms; row 5's note (tick 30) sounds and
     * repeats every six ticks; row 2's note never comes back */
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(20000);                      /* (about tick 20: inside row 3) */
    mo_n = 0;
    player_perf_retrig(0, PERF_RT16, 1);
    frames(5000);                       /* (row 4, blank: nothing yet) */
    int wn = 0;
    for (int i = 0; i < mo_n; i++) wn += mo[i][0] == 0x96;
    CHECK(wn == 0, "the armed retrig sounded before a note (%d)", wn);
    frames(25000);                      /* (row 5 at tick 30, then hits at 36, 42) */
    player_perf_retrig(0, PERF_RT16, 0);
    player_stop();
    int a65 = 0, a64 = 0;
    for (int i = 0; i < mo_n; i++) {
        if (mo[i][0] != 0x96) continue;
        a65 += mo[i][1] == 65; a64 += mo[i][1] == 64;
    }
    CHECK(a65 >= 3, "the armed retrig did not start on the next note and repeat it (%d)", a65);
    CHECK(a64 == 0, "the armed retrig looped back to an earlier row (%d)", a64);
    /* a second rate over a sounding retrig keeps its slice: 1/4 from row 2, then 1/32 added -- row 2's note
     * stutters, it does not jump to the cursor's row */
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(13000);
    player_perf_retrig(0, PERF_RT4, 1);
    frames(15000);                      /* (the cursor, silent, in row 4) */
    mo_n = 0;
    player_perf_retrig(0, PERF_RT32, 1);
    frames(10000);
    player_perf_retrig(0, PERF_RT32, 0);
    player_perf_retrig(0, PERF_RT4, 0);
    player_stop();
    int s64 = 0;
    for (int i = 0; i < mo_n; i++) s64 += mo[i][0] == 0x96 && mo[i][1] == 64;
    CHECK(s64 >= 2, "the second rate left the sounding slice (row 2's note %d)", s64);
    /* the retrig under which the cursor runs on, silent: held from row 2 for about 25 ticks, the rows the
     * cursor passes (row 5's note) stay silent, and the release lands where the cursor is -- row 14 comes
     * about 70 ticks after the press, not 72 ticks after the release */
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(13000);
    player_perf_retrig(0, PERF_RT32, 1);
    frames(25000);
    player_perf_retrig(0, PERF_RT32, 0);
    mo_n = 0;
    frames(50000);                      /* (cursor ticks 38 .. 88: row 14 starts at 84) */
    player_stop();
    int r62 = 0, r65 = 0;
    for (int i = 0; i < mo_n; i++) {
        if (mo[i][0] != 0x96) continue;
        r62 += mo[i][1] == 62; r65 += mo[i][1] == 65;
    }
    CHECK(r62 >= 1, "the release did not land on the cursor's own row (row 14 never came: %d)", r62);
    CHECK(r65 == 0, "the cursor under the held retrig sounded its own rows (row 5's note %d)", r65);
    /* the recorded gestures replay: BND, SCU through the state the keys set, the mute has none */
    prj.phrases[3].s[0].fx[0] = (f8_fx_t){ FX_BND, 1 };
    prj.phrases[3].s[1].fx[0] = (f8_fx_t){ FX_SCU, 1 };
    player_play_phrase(0, 3);
    frames(9000);                       /* (row 1's span: ticks 6-11) */
    CHECK((player_perf_bits(0) & (PERF_BENDUP | PERF_SCALE)) == (PERF_BENDUP | PERF_SCALE),
          "the recorded bend and scale did not take (%x)", player_perf_bits(0));
    player_stop();
    frames(2000);
    CHECK(player_perf_bits(0) == 0, "the stop left the recorded bend held");
    prj.phrases[3].s[0].fx[0].cmd = FX_NONE; prj.phrases[3].s[1].fx[0].cmd = FX_NONE;
    /* SYNC: the phrase is NOT snapped -- it plays its row out and starts again from its top in time, the
     * same cell, the chain unbroken (a mid-phrase snap would leave the track out of phase with the song row
     * it is meant to rejoin). And SYNC ends what held the track: a stuck slice can never reach its end */
    mo_n = 0;
    player_play_phrase(0, 3);
    frames(13000);                      /* (about 13 ticks: inside row 2) */
    mo_n = 0;
    player_sync(0);
    frames(2000);                       /* (no snap: the row under the cursor keeps playing) */
    int snap_n = 0;
    for (int i = 0; i < mo_n; i++) snap_n += mo[i][0] == 0x96 && mo[i][1] == 60;
    CHECK(snap_n == 0, "SYNC snapped the phrase to the top instead of queueing it (%d row-0 notes)", snap_n);
    frames(90000);                      /* (the phrase plays out -- row 14's note sounds -- and the queued
                                         * restart strikes row 0 from the top, on the beat its end fell on) */
    int rs14 = 0, rs_n = 0;
    for (int i = 0; i < mo_n; i++) {
        if (mo[i][0] != 0x96) continue;
        if (mo[i][1] == 62) rs14++;
        else if (mo[i][1] == 60) rs_n++;
    }
    CHECK(rs14 >= 1, "the phrase did not play out before the restart (row 14 silent)");
    CHECK(rs_n >= 1, "the queued restart never struck row 0 (%d notes)", rs_n);
    frames(20000);                      /* (row 2 comes round again: the restarted phrase plays on) */
    int rs2 = 0;
    for (int i = 0; i < mo_n; i++) rs2 += mo[i][0] == 0x96 && mo[i][1] == 64;
    CHECK(rs2 >= 1, "the restarted phrase did not play on (row 2 never came round)");
    /* and the holds end: the reverse that latched the track can never reach the end to restart from */
    player_perf(0, PERF_REVR, 1);
    CHECK(player_perf_bits(0) == PERF_REVR, "the reverse did not take (%02X)", player_perf_bits(0));
    player_sync(0);
    CHECK(player_perf_bits(0) == 0, "SYNC did not end the hold (%02X)", player_perf_bits(0));
    player_stop();
}

/* A REP live at the stop does not carry into the next song's start (step 2 dropped the memset from
 * track_start_song while merging lines): a ramp running at the stop, its commands removed, the song replayed
 * -- the note comes out plain. The ramp is read from the voice's pitch (a PIT's ramp moves the pitch under
 * the held note; MIDI OUT re-sends only on the note, which is not the point here) */
static void rep_carry(void)
{
    player_stop();
    model_new();
    model_inst_default(&prj.insts[2], IT_MIDIOUT); prj.insts[2].p[MP_CHAN] = 7;
    prj.song[0][0] = 0; prj.chains[0].phrase[0] = 5;
    prj.phrases[5].s[1].note = 60; prj.phrases[5].s[1].inst = 2;
    prj.phrases[5].s[2].fx[0] = (f8_fx_t){ FX_PIT, 0x02 };   /* (the PIT the REP takes up) */
    prj.phrases[5].s[3].fx[0] = (f8_fx_t){ FX_REP, 0x01 };
    player_play_song(0);
    int ramped = 0;
    for (int f = 0; f < 100000; f += PLAT_HALF) {
        app_audio(buf, PLAT_HALF); now_ms += 6;
        if ((int)snd_pitch_q8(0) == 64 * 256) { ramped = 1; break; }   /* (60 + 2 + 1: the ramp's third value) */
    }
    player_stop();
    prj.phrases[5].s[2].fx[0].cmd = FX_NONE;
    prj.phrases[5].s[3].fx[0].cmd = FX_NONE;
    player_play_song(0);
    int leaked = 0, saw_note = 0;
    for (int f = 0; f < 100000; f += PLAT_HALF) {
        app_audio(buf, PLAT_HALF); now_ms += 6;
        int p = (int)snd_pitch_q8(0);
        if (p == 60 * 256) saw_note = 1;      /* (the phrase's note: from here the old ramp would re-fire) */
        if (saw_note && p != 60 * 256) { leaked = 1; break; }
        if (saw_note && f > 40000) break;     /* (seven steps past the start: well past the ramp's second step) */
    }
    player_stop();
    CHECK(ramped, "the REP did not ramp before the stop (no 64×256)");
    CHECK(saw_note, "the replayed song's note did not sound (no 60×256)");
    CHECK(!leaked, "a REP live at the stop carried into the next song's start (a pitch but 60×256)");
}

/* ---- the chords (the plan's step 2): CHD and ADD on MIDI OUT, and every way a note ends ending them all ---- */

/* What a channel heard, in order: a note-on over a note still held, and an end for a note not held, are both
 * faults -- the first opens a voice that one end cannot close (a stuck note), the second is the fault the M8 had
 * to bug-fix. By the ending nothing may be left held. */
static void chord_balance(int ch, const char *what, int line)
{
    int held[128] = { 0 }, dup = 0, stray = 0, left = 0;
    for (int i = 0; i < mo_n; i++) {
        int st = mo[i][0] & 0xF0, c = mo[i][0] & 15, note = mo[i][1];
        if (c != ch || (st != 0x80 && st != 0x90) || note > 127) continue;
        if (st == 0x90 && mo[i][2]) { if (held[note]) dup++; held[note] = 1; }
        else { if (!held[note]) stray++; held[note] = 0; }
    }
    for (int i = 0; i < 128; i++) left += held[i];
    CHECK(!dup && !stray, "%s: %d note-on(s) over a held note, %d end(s) with nothing sounding (line %d)",
          what, dup, stray, line);
    CHECK(!left, "%s: %d note(s) left sounding on channel %d (line %d)", what, left, ch, line);
}
#define BAL(ch, what) chord_balance(ch, what, __LINE__)

/* the note messages from `from` on (a row that sends nothing must send no note at all, clocks aside) */
static int ch_notes(int from)
{
    int n = 0;
    for (int i = from; i < mo_n; i++) { int st = mo[i][0] & 0xF0; if (st == 0x80 || st == 0x90) n++; }
    return n;
}

/* phrase 8, written a row at a time (note < 0: no note; cmd 0: no command there) */
static void ch_clear(void)
{
    memset(&prj.phrases[8], F8_NONE, sizeof prj.phrases[8]);
    for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[8].s[i].fx[k].cmd = FX_NONE;
}
static void ch_row(int r, int note, int inst, int c1, int v1, int c2, int v2, int c3, int v3)
{
    f8_step_t *st = &prj.phrases[8].s[r];
    st->note = note < 0 ? F8_NONE : (uint8_t)note;
    st->inst = (uint8_t)inst; st->vel = 0x60;
    st->fx[0].cmd = (uint8_t)c1; st->fx[0].val = (uint8_t)v1;
    st->fx[1].cmd = (uint8_t)c2; st->fx[1].val = (uint8_t)v2;
    st->fx[2].cmd = (uint8_t)c3; st->fx[2].val = (uint8_t)v3;
}

static void chords(void)
{
    player_stop(); frames(PLAT_HALF);
    /* two MIDI OUT instruments, so the notes are readable in the messages rather than in the render: channel 10
     * counts the chord in the scale (TRANSP on), channel 11 in semitones (TRANSP off). Their own tables are
     * emptied -- every trigger runs the instrument's table row 0. */
    model_inst_default(&prj.insts[4], IT_MIDIOUT); prj.insts[4].p[MP_CHAN] = 11;    /* 0x9A on / 0x8A off */
    model_inst_default(&prj.insts[5], IT_MIDIOUT); prj.insts[5].p[MP_CHAN] = 12;    /* 0x9B / 0x8B */
    prj.insts[5].transp = 0;
    prj.insts[4].tic = prj.insts[5].tic = 0;
    prj.insts[4].p[MP_SCALE] = prj.insts[5].p[MP_SCALE] = HP_SCALE_TRACK;   /* (their chords in the track's scale:
                                                     * what these check -- C major's steps, CHROMATIC's semitones) */
    for (int i = 0; i < 2; i++) {
        memset(&prj.tables[4 + i], 0, sizeof prj.tables[4 + i]);
        for (int r = 0; r < 16; r++) prj.tables[4 + i].s[r].vel = F8_NONE;
    }
    prj.key = 0; prj.scale = 1; prj.transpose = 0;      /* key C, MAJOR active */
    prj.tempo = 120;
    prj.clock_out = 0;                                  /* (the chord's own messages, not 24 clocks a beat) */
    player_all_on();
    memset(prj.song, F8_NONE, sizeof prj.song);
    memset(prj.chains[8].tsp, 0, sizeof prj.chains[8].tsp);
    for (int i = 0; i < 16; i++) prj.chains[8].phrase[i] = F8_NONE;
    prj.chains[8].phrase[0] = 8; prj.song[0][0] = 8;
    ch_clear();
    memset(&prj.tables[0x82], 0, sizeof prj.tables[0x82]);
    for (int r = 0; r < 16; r++) prj.tables[0x82].s[r].vel = F8_NONE;

    /* C major, CHD 24 on C: C E G -- the root first (the voice's own note), the added voices after it, and the
     * whole chord gone when the track stops */
    ch_row(0, 60, 4, FX_CHD, 0x24, 0, 0, 0, 0);
    mo_n = 0;
    player_play_phrase(0, 8);
    frames(8000);
    player_stop(); frames(PLAT_HALF * 4);
    int r60 = mo_find(0, 0x9A, 60, 0x60), r64 = -1, r67 = -1;
    for (int i = r60 < 0 ? 0 : r60; i < mo_n; i++) {
        if (mo[i][0] == 0x9A && mo[i][1] == 64 && r64 < 0) r64 = i;
        if (mo[i][0] == 0x9A && mo[i][1] == 67 && r67 < 0) r67 = i;
    }
    CHECK(r60 >= 0 && r64 > r60 && r67 > r64, "CHD 24 did not sound C E G after the root (%d %d %d)", r60, r64, r67);
    CHECK(mo_find(0, 0x9A, 62, -1) < 0, "CHD 24 counted semitones, not the scale's steps (62)");
    BAL(10, "CHD 24, then stop");

    /* the steps are counted from the note as written: C major, CHD 24 on D is D F A (62 65 69) */
    ch_clear(); ch_row(0, 62, 4, FX_CHD, 0x24, 0, 0, 0, 0);
    mo_n = 0;
    player_play_phrase(0, 8);
    frames(8000);
    player_stop(); frames(PLAT_HALF * 4);
    CHECK(mo_find(0, 0x9A, 62, 0x60) >= 0 && mo_find(0, 0x9A, 65, 0x60) >= 0 && mo_find(0, 0x9A, 69, 0x60) >= 0,
          "CHD 24 on D did not sound D F A");
    BAL(10, "CHD 24 on D, then stop");

    /* TRANSP off: the same chord counts semitones instead (C D E), as every other scale use is gated by it */
    ch_clear(); ch_row(0, 60, 5, FX_CHD, 0x24, 0, 0, 0, 0);
    mo_n = 0;
    player_play_phrase(0, 8);
    frames(8000);
    player_stop(); frames(PLAT_HALF * 4);
    CHECK(mo_find(0, 0x9B, 62, 0x60) >= 0 && mo_find(0, 0x9B, 64, 0x60) >= 0,
          "TRANSP off did not count the chord in semitones (62 64)");
    CHECK(mo_find(0, 0x9B, 64, 0x60) >= 0 && mo_find(0, 0x9B, 67, 0x60) < 0, "TRANSP off still used the scale (67)");
    BAL(11, "CHD 24 with TRANSP off, then stop");

    /* ADD's one byte is signed: 00-7F up, 80-FF down (FF = one step down). Chromatic, so a step is a semitone:
     * 18 = +24 (an octave up) and F9 = -7 -- seven steps down on chromatic is a fifth's octave below... a
     * seventh of them: the C an octave and a fifth? No: 60 - 7 = 53, the F below. (seq/chord.h's note: on a
     * scale, -7 would be the octave below, since a scale step is not a semitone.) */
    prj.scale = 0;                                      /* CHROMATIC */
    ch_clear(); ch_row(0, 60, 4, FX_ADD, 0x18, FX_ADD, 0xF9, 0, 0);
    mo_n = 0;
    player_play_phrase(0, 8);
    frames(8000);
    player_stop(); frames(PLAT_HALF * 4);
    CHECK(mo_find(0, 0x9A, 84, 0x60) >= 0, "ADD 18 did not sound a tone 24 steps up (84)");
    CHECK(mo_find(0, 0x9A, 53, 0x60) >= 0, "ADD F9 did not sound a tone 7 steps down (53)");
    CHECK(mo_find(0, 0x9A, 67, -1) < 0, "ADD F9 went up instead of down (67)");
    BAL(10, "ADD up and down, then stop");

    /* a tone already sounding is not sent twice -- a note-on over a held note opens a second voice that one end
     * cannot close. CHD 11 is the same step twice, and three CHD columns are the 7 tones the track will hold. */
    ch_clear(); ch_row(0, 60, 4, FX_CHD, 0x11, 0, 0, 0, 0);
    mo_n = 0;
    player_play_phrase(0, 8);
    frames(8000);
    player_stop(); frames(PLAT_HALF * 4);
    CHECK(mo_count(0x9A) == 2, "a chord tone repeated sent %d note-on(s), not 2", mo_count(0x9A));
    CHECK(mo_find(0, 0x9A, 61, 0x60) >= 0, "the doubled tone did not sound at all (61)");
    BAL(10, "CHD 11 (the same step twice), then stop");

    ch_clear(); ch_row(0, 60, 4, FX_CHD, 0x24, FX_CHD, 0x46, FX_CHD, 0x68);
    mo_n = 0;
    player_play_phrase(0, 8);
    frames(8000);
    player_stop(); frames(PLAT_HALF * 4);
    CHECK(mo_count(0x9A) == 5, "three CHD columns sent %d note-on(s), not the 5 distinct tones", mo_count(0x9A));
    CHECK(mo_find(0, 0x9A, 68, 0x60) >= 0, "the last CHD column's tone was not sent (68)");
    BAL(10, "three CHD columns, then stop");

    /* a row with CHD and no note starts no chord and ends nothing: the chord before it keeps ringing (the keys
     * read it, which is how a chord is chosen without writing a note -- step 3) */
    prj.scale = 1;
    ch_clear(); ch_row(0, 60, 4, FX_CHD, 0x24, 0, 0, 0, 0); ch_row(1, -1, 4, FX_CHD, 0x47, 0, 0, 0, 0);
    mo_n = 0;
    player_play_phrase(0, 8);
    frames(6000);
    int after_note = mo_n, notes_at = ch_notes(0);
    frames(8000);                                       /* (row 1: the CHD row with no note) */
    int passed = ch_notes(after_note);
    int offs = mo_find(after_note, 0x8A, 64, 0) >= 0 || mo_find(after_note, 0x8A, 67, 0) >= 0;
    player_stop(); frames(PLAT_HALF * 4);
    CHECK(notes_at == 3, "the chord row sent %d note-on(s), not 3", notes_at);
    CHECK(!passed, "a CHD row with no note sent %d note message(s)", passed);
    CHECK(!offs, "a CHD row with no note ended the chord still sounding");
    BAL(10, "CHD on a row with no note, then stop");

    /* ---- every way a note ends ends the whole chord ---- */

    /* a new note: the added voices are released as the new note starts, before its own root */
    ch_clear(); ch_row(0, 60, 4, FX_CHD, 0x24, 0, 0, 0, 0); ch_row(3, 62, 4, 0, 0, 0, 0, 0, 0);
    mo_n = 0;
    player_play_phrase(0, 8);
    frames(22000);
    int n62 = mo_find(0, 0x9A, 62, 0x60);
    int o64 = mo_find(0, 0x8A, 64, 0), o67 = mo_find(0, 0x8A, 67, 0);
    CHECK(n62 >= 0 && o64 >= 0 && o67 >= 0 && o64 < n62 && o67 < n62,
          "a new note did not release the chord it replaces (%d %d %d)", n62, o64, o67);
    player_stop(); frames(PLAT_HALF * 4);
    BAL(10, "a new note over a chord, then stop");

    /* the OFF row */
    ch_clear(); ch_row(0, 60, 4, FX_CHD, 0x24, 0, 0, 0, 0); ch_row(3, F8_NOTE_OFF, 4, 0, 0, 0, 0, 0, 0);
    mo_n = 0;
    player_play_phrase(0, 8);
    frames(22000);
    BAL(10, "an OFF row");                             /* (before any stop: only the row could have ended them) */
    player_stop(); frames(PLAT_HALF * 4);
    BAL(10, "an OFF row, then stop");

    /* OFF as a command, a number of ticks after the note */
    ch_clear(); ch_row(0, 60, 4, FX_CHD, 0x24, FX_OFF, 4, 0, 0);
    mo_n = 0;
    player_play_phrase(0, 8);
    frames(22000);
    CHECK(mo_find(0, 0x8A, 64, 0) >= 0 && mo_find(0, 0x8A, 67, 0) >= 0, "OFF did not end the chord's voices");
    BAL(10, "OFF after 4 ticks");
    player_stop(); frames(PLAT_HALF * 4);
    BAL(10, "OFF after 4 ticks, then stop");

    /* KILL */
    ch_clear(); ch_row(0, 60, 4, FX_CHD, 0x24, FX_KIL, 4, 0, 0);
    mo_n = 0;
    player_play_phrase(0, 8);
    frames(22000);
    CHECK(mo_find(0, 0x8A, 64, 0) >= 0 && mo_find(0, 0x8A, 67, 0) >= 0, "KILL did not end the chord's voices");
    BAL(10, "KILL after 4 ticks");
    player_stop(); frames(PLAT_HALF * 4);
    BAL(10, "KILL after 4 ticks, then stop");

    /* a retrigger: each voice is ended and struck again -- never struck over itself */
    ch_clear(); ch_row(0, 60, 4, FX_CHD, 0x24, FX_RET, 0x82, FX_OFF, 20);
    mo_n = 0;
    player_play_phrase(0, 8);
    frames(22000);
    int struck = 0;
    for (int i = 0; i + 1 < mo_n; i++)
        if (mo[i][0] == 0x8A && mo[i][1] == 64 && mo[i + 1][0] == 0x9A && mo[i + 1][1] == 64) struck = 1;
    CHECK(struck, "RET did not strike the chord's voice again (no end-then-on for 64)");
    BAL(10, "RET re-striking a chord");
    player_stop(); frames(PLAT_HALF * 4);
    BAL(10, "RET re-striking a chord, then stop");

    /* a table running over the chord: its pitch moves cannot be sent per voice (MIDI OUT sends no bend), so the
     * tones stay where they were and nothing else is sent for them */
    prj.insts[4].tic = 2;
    prj.tables[0x82].s[0].fx[0].cmd = FX_TBL; prj.tables[0x82].s[0].fx[0].val = 0x83;
    memset(&prj.tables[0x83], 0, sizeof prj.tables[0x83]);
    for (int r = 0; r < 16; r++) prj.tables[0x83].s[r].vel = F8_NONE;
    prj.tables[0x83].s[0].fx[0].cmd = FX_PIT; prj.tables[0x83].s[0].fx[0].val = 0x41;
    ch_clear(); ch_row(0, 60, 4, FX_CHD, 0x24, FX_TBL, 0x82, FX_OFF, 20);
    mo_n = 0;
    player_play_phrase(0, 8);
    frames(22000);
    CHECK(mo_count(0x9A) == 3, "a table over a chord sent %d note-on(s), not the chord's 3", mo_count(0x9A));
    BAL(10, "a table over a chord");
    player_stop(); frames(PLAT_HALF * 4);
    BAL(10, "a table over a chord, then stop");
    prj.insts[4].tic = 0;

    /* mute, then solo, then a restart: three ways the transport takes a track back */
    ch_clear(); ch_row(0, 60, 4, FX_CHD, 0x24, 0, 0, 0, 0);
    mo_n = 0;
    player_play_phrase(0, 8);
    frames(8000);
    player_mute(0, 1); frames(PLAT_HALF * 4);
    CHECK(mo_find(0, 0x9A, 64, 0x60) >= 0, "the chord never sounded (nothing to mute)");
    BAL(10, "mute");
    /* and while it is muted, a note taken up again stays in: the added voices go through the same gate the
     * track's own note does (the same holds for a solo, which leaves every other track out) */
    int quiet_from = mo_n;
    player_play_phrase(0, 8); frames(8000);
    CHECK(!ch_notes(quiet_from), "a muted track's chord went out anyway (%d note messages)", ch_notes(quiet_from));
    BAL(10, "a chord taken up while muted");
    player_mute(0, 0); frames(PLAT_HALF * 4);
    player_solo(1); frames(PLAT_HALF * 4);
    BAL(10, "another track's solo");
    player_solo(1); player_stop(); frames(PLAT_HALF * 4);

    /* a restart: the song taken up again ends what the track was sounding before anything new starts (phrase 9
     * is empty, so what follows is the ends alone) */
    memset(&prj.phrases[9], F8_NONE, sizeof prj.phrases[9]);
    for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[9].s[i].fx[k].cmd = FX_NONE;
    mo_n = 0;
    player_play_phrase(0, 8);
    frames(8000);
    CHECK(mo_find(0, 0x9A, 64, 0x60) >= 0, "the chord never sounded (nothing to restart over)");
    prj.chains[8].phrase[0] = 9;
    player_play_song(0); frames(PLAT_HALF * 8);
    BAL(10, "restarting the song");
    player_stop(); frames(PLAT_HALF * 4);
    BAL(10, "restarting the song, then stop");

    /* the heaviest step the feature can ask for: eight tracks, each sounding the seven tones three CHD columns
     * fill, and the row after them doing it again -- so a step's burst is the whole chord ending and a new one
     * starting, near a hundred and fifty messages at one instant. What waits has to fit the backlog, because a
     * dropped end is a stuck note on the receiver; the port is held busy for one audio half at a time, which is
     * as long as a real one can be blocked before voice.c empties it again. */
    prj.scale = 0;                                      /* (CHROMATIC: seven steps are seven distinct tones) */
    ch_clear();
    for (int t = 0; t < 8; t++) {
        model_inst_default(&prj.insts[4 + t], IT_MIDIOUT);
        prj.insts[4 + t].p[MP_CHAN] = (uint8_t)(t + 1);
        memset(&prj.phrases[8 + t], F8_NONE, sizeof prj.phrases[8 + t]);
        for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[8 + t].s[i].fx[k].cmd = FX_NONE;
        for (int r = 0; r < 2; r++) {
            f8_step_t *st = &prj.phrases[8 + t].s[r];
            st->note = (uint8_t)(60 + t); st->inst = (uint8_t)(4 + t); st->vel = 0x60;
            /* the six steps that are all different: the seven tones a row can hold, every one sounding */
            st->fx[0].cmd = FX_CHD; st->fx[0].val = 0x12;
            st->fx[1].cmd = FX_CHD; st->fx[1].val = 0x34;
            st->fx[2].cmd = FX_CHD; st->fx[2].val = 0x56;
        }
        /* a chain each, from its own row 0: every track starts at its chain's row 0, so one chain shared by the
         * eight would have them all on one instrument, and one channel -- which is a collision, not a chord */
        memset(&prj.chains[8 + t], F8_NONE, sizeof prj.chains[8 + t]);
        memset(prj.chains[8 + t].tsp, 0, sizeof prj.chains[8 + t].tsp);
        prj.chains[8 + t].phrase[0] = (uint8_t)(8 + t);
        prj.song[0][t] = (uint8_t)(8 + t);
    }
    int lost_before = (int)snd_midi_lost();
    mo_n = 0;
    player_play_song(0);
    int peak = 0;
    for (int half = 0; half < 400; half++) {
        mo_full = 1;                          /* (the port not accepting, every half: what a step sends must wait) */
        frames(PLAT_HALF);
        int before = mo_n;
        mo_full = 0;
        snd_midi_flush();                     /* (the port frees, no audio time past: what waited is that half's) */
        if (mo_n - before > peak) peak = mo_n - before;
    }
    int lost = (int)snd_midi_lost() - lost_before;
    player_stop(); frames(PLAT_HALF * 4);
    CHECK(!lost, "%d MIDI message(s) dropped by a full backlog under eight tracks' chords", lost);
    /* the burst measured: 112 messages -- eight tracks' seven tones ending and seven more starting in their
     * place, all in the one audio half that ran the step. The rest of that half's traffic (a table's sends, a
     * program change) shares the backlog with it, which is why the count is checked: voice.c sizes the ring at
     * twice this burst, and a message dropped there can be a note's end -- a stuck note on the receiver. */
    CHECK(peak >= 100, "the stress never happened: the heaviest burst was %d messages, not a full chord's", peak);
    CHECK(peak < 192, "a chord step's burst reached %d messages, three quarters of what voice.c measured room for",
          peak);
    for (int t = 0; t < 8; t++) {
        CHECK(mo_count(0x90 | t) >= 7, "track %d's chord sent %d note-on(s), not 7", t + 1, mo_count(0x90 | t));
        BAL(t, "eight tracks of chords over a busy port, then stop");
    }

    for (int t = 0; t < 8; t++) {
        memset(&prj.song[0][t], F8_NONE, 1);
        memset(&prj.chains[8 + t], F8_NONE, sizeof prj.chains[8 + t]);
        memset(&prj.phrases[8 + t], F8_NONE, sizeof prj.phrases[8 + t]);
        model_inst_default(&prj.insts[4 + t], IT_MACROSYN);
    }
    player_all_on();
    player_stop(); frames(PLAT_HALF * 4);
    prj.clock_out = 1; prj.scale = 0; prj.key = 0;
}

/* ---- KEYS: CHORD (PLAN's CHORDS, step 3): each key a root, the keys' chord (player_keys_chord) on top ----
 * The keys pass the chord in force on the cursor's track (ui.c picks it: the row's, else the track's last); the
 * player plays it on a key's preview -- on the track's own voice when stopped, on the keys' voice while the song
 * plays (or from a view with no track) -- and on a MIDI IN note that sounds that track. Only MIDI OUT sounds it. */
/* MIDI IN as app.c's poll hands it on (channel 3) -- not through app_poll, whose UI pushes its own keys' chord
 * every poll (none: its keys are the pad) over the one this test set */
static void kc_midi(int note, int on) { player_midi_note(3, note, on ? 0x64 : 0, on); frames(PLAT_HALF * 10); }
static void keys_chords(void)
{
    player_stop(); frames(PLAT_HALF * 4);
    model_inst_default(&prj.insts[4], IT_MIDIOUT); prj.insts[4].p[MP_CHAN] = 11;    /* 0x9A / 0x8A */
    prj.insts[4].tic = 0;
    memset(&prj.tables[4], 0, sizeof prj.tables[4]);
    for (int r = 0; r < 16; r++) prj.tables[4].s[r].vel = F8_NONE;
    model_inst_default(&prj.insts[6], IT_WAVSYNTH);
    prj.key = 0; prj.scale = 1; prj.transpose = 0;      /* C major */
    prj.clock_out = 0;
    player_all_on();
    const f8_fx_t triad[3] = { { FX_CHD, 0x24 }, { 0, 0 }, { 0, 0 } };

    /* stopped, on the track's voice: C major's triad from each root -- D plays D F A, G plays G B D */
    player_keys_chord(0, triad);
    mo_n = 0;
    player_preview_on_track(0, 4, 62); frames(PLAT_HALF * 4);
    CHECK(mo_find(0, 0x9A, 62, -1) >= 0 && mo_find(0, 0x9A, 65, -1) >= 0 && mo_find(0, 0x9A, 69, -1) >= 0,
          "a key on D with the triad did not sound D F A");
    player_preview(4, 62, 0); frames(PLAT_HALF * 4);
    BAL(10, "a key's chord on the track, released");
    mo_n = 0;
    player_preview_on_track(0, 4, 67); frames(PLAT_HALF * 4);
    CHECK(mo_find(0, 0x9A, 71, -1) >= 0 && mo_find(0, 0x9A, 74, -1) >= 0, "a key on G did not sound G B D");
    player_preview(4, 67, 0); frames(PLAT_HALF * 4);
    BAL(10, "G's chord, released");

    /* a second key while the first is held: the first chord ends before the second starts (no overlap) */
    mo_n = 0;
    player_preview_on_track(0, 4, 60); frames(PLAT_HALF * 4);
    player_preview_on_track(0, 4, 62); frames(PLAT_HALF * 4);
    int off64 = mo_find(0, 0x8A, 64, -1), on65 = mo_find(0, 0x9A, 65, -1);
    CHECK(off64 >= 0 && on65 > off64, "the second key's chord started before the first one's ended (%d %d)", off64, on65);
    player_preview(4, 62, 0); frames(PLAT_HALF * 4);
    BAL(10, "two keys, legato, released");

    /* the keys' own voice (a view with no track, or the song playing): the same chord, the same ending */
    mo_n = 0;
    player_preview(4, 60, 1); frames(PLAT_HALF * 4);
    CHECK(mo_find(0, 0x9A, 60, -1) >= 0 && mo_find(0, 0x9A, 64, -1) >= 0 && mo_find(0, 0x9A, 67, -1) >= 0,
          "the keys' voice did not sound C E G");
    {
        player_view_t v; player_view(&v);
        CHECK((v.chord_lit[64 >> 3] >> (64 & 7) & 1) && (v.chord_lit[67 >> 3] >> (67 & 7) & 1),
              "the chord's tones are not in the view for the keys' LEDs");
    }
    player_preview(4, 60, 1); frames(PLAT_HALF * 4);   /* (the same key again, still held: no double note-on) */
    player_preview(4, 60, 0); frames(PLAT_HALF * 4);
    BAL(10, "the keys' voice's chord, released");
    {
        player_view_t v; player_view(&v);
        int any = 0;
        for (int i = 0; i < 16; i++) any |= v.chord_lit[i];
        CHECK(!any, "a released chord is still lit");
    }

    /* none in force, or the keys on another track: single notes */
    player_keys_chord(0, NULL);
    mo_n = 0;
    player_preview_on_track(0, 4, 60); frames(PLAT_HALF * 4);
    player_preview(4, 60, 0); frames(PLAT_HALF * 4);
    CHECK(mo_count(0x9A) == 1, "with no chord a key sent %d note-on(s), not 1", mo_count(0x9A));
    player_keys_chord(1, triad);
    mo_n = 0;
    player_preview_on_track(0, 4, 60); frames(PLAT_HALF * 4);
    player_preview(4, 60, 0); frames(PLAT_HALF * 4);
    CHECK(mo_count(0x9A) == 1, "the keys' chord for track 2 sounded on track 1 (%d note-ons)", mo_count(0x9A));

    /* a mono engine: the root only (nothing sent out at all) */
    player_keys_chord(0, triad);
    mo_n = 0;
    player_preview_on_track(0, 6, 60); frames(PLAT_HALF * 4);
    CHECK(ch_notes(0) == 0, "a WAVSYNTH key in KEYS: CHORD sent %d MIDI note message(s)", ch_notes(0));
    player_preview(6, 60, 0); frames(PLAT_HALF * 40);

    /* the track's last chord, for the keys when the cursor's row has none: what a row last played */
    ch_clear(); ch_row(0, 60, 4, FX_ADD, 0x07, FX_CHD, 0x24, 0, 0);
    memset(prj.song, F8_NONE, sizeof prj.song);
    for (int i = 0; i < 16; i++) prj.chains[8].phrase[i] = F8_NONE;
    prj.chains[8].phrase[0] = 8;
    player_play_phrase(0, 8); frames(4000);
    ch_clear(); ch_row(0, 62, 4, 0, 0, 0, 0, 0, 0);           /* (a plain note after it: the last chord stays) */
    frames(16000);
    player_stop(); frames(PLAT_HALF * 4);
    {
        player_view_t v; player_view(&v);
        CHECK(v.last_chd[0][0].cmd == FX_ADD && v.last_chd[0][0].val == 0x07 && v.last_chd[0][1].cmd == FX_CHD
              && v.last_chd[0][1].val == 0x24 && v.last_chd[0][2].cmd == FX_NONE,
              "the track's last chord is %s %02X %s %02X, not ADD 07 CHD 24",
              f8_cmd_name(v.last_chd[0][0].cmd), v.last_chd[0][0].val, f8_cmd_name(v.last_chd[0][1].cmd),
              v.last_chd[0][1].val);
    }

    /* MIDI IN: a note that sounds the keys' track is a root too; one on another track is a single note */
    for (int t = 0; t < F8_TRACKS; t++) {
        prj.midi_ch[t] = 0; prj.midi_tpg[t] = 0; prj.midi_tinst[t] = F8_NONE; prj.midi_tmode[t] = MM_MONO;
    }
    prj.midi_ch[0] = 3; prj.midi_tinst[0] = 4;
    player_keys_chord(0, triad);
    mo_n = 0;
    kc_midi(62, 1);
    CHECK(mo_find(0, 0x9A, 65, -1) >= 0 && mo_find(0, 0x9A, 69, -1) >= 0, "MIDI IN's D did not sound D F A");
    kc_midi(62, 0);
    BAL(10, "MIDI IN's chord, let go");
    prj.midi_tmode[0] = MM_LEGATO;                    /* (LEGATO: a chord's tones are struck again, never slid) */
    mo_n = 0;
    kc_midi(60, 1);
    kc_midi(62, 1);
    kc_midi(60, 0);
    kc_midi(62, 0);
    CHECK(mo_find(0, 0x9A, 65, -1) >= 0, "LEGATO MIDI IN did not sound the second root's chord");
    BAL(10, "LEGATO MIDI IN chords, let go");
    player_keys_chord(-1, NULL);
    mo_n = 0;
    kc_midi(62, 1);
    kc_midi(62, 0);
    CHECK(mo_count(0x9A) == 1, "MIDI IN with no keys' chord sent %d note-on(s), not 1", mo_count(0x9A));
    for (int t = 0; t < F8_TRACKS; t++) { prj.midi_ch[t] = 0; prj.midi_tinst[t] = F8_NONE; prj.midi_tmode[t] = MM_MONO; }

    ch_clear();
    memset(prj.song, F8_NONE, sizeof prj.song);
    model_inst_default(&prj.insts[4], IT_MACROSYN);
    model_inst_default(&prj.insts[6], IT_MACROSYN);
    player_stop(); frames(PLAT_HALF * 4);
    prj.clock_out = 1; prj.scale = 0; prj.key = 0;
}

/* ---- the bank chords and CRD (PLAN's CHORDS, step 4): prj.chords, picked per track, until the next CRD ---- */
static int bc_count(int a) { return mo_count(a); }
static void bc_play(int ms_frames) { mo_n = 0; player_play_phrase(0, 8); frames(ms_frames); player_stop(); frames(PLAT_HALF * 4); }
static void bank_chords(void)
{
    player_stop(); frames(PLAT_HALF * 4);
    model_inst_default(&prj.insts[4], IT_MIDIOUT); prj.insts[4].p[MP_CHAN] = 11;    /* 0x9A / 0x8A */
    prj.insts[4].tic = 0;
    memset(&prj.tables[4], 0, sizeof prj.tables[4]);
    for (int r = 0; r < 16; r++) prj.tables[4].s[r].vel = F8_NONE;
    prj.key = 0; prj.scale = 1; prj.transpose = 0;      /* C major */
    prj.tempo = 120; prj.clock_out = 0;
    player_all_on();
    player_keys_chord(-1, NULL);
    model_chords();
    memset(prj.song, F8_NONE, sizeof prj.song);
    for (int i = 0; i < 16; i++) prj.chains[8].phrase[i] = F8_NONE;
    memset(prj.chains[8].tsp, 0, sizeof prj.chains[8].tsp);
    prj.chains[8].phrase[0] = 8;

    /* CRD 00 (the factory triad, scale steps 2 4) on C: C E G */
    ch_clear(); ch_row(0, 60, 4, FX_CRD, 0x00, 0, 0, 0, 0);
    bc_play(8000);
    CHECK(mo_find(0, 0x9A, 64, -1) >= 0 && mo_find(0, 0x9A, 67, -1) >= 0 && bc_count(0x9A) == 3,
          "CRD 00 on C: %d note-on(s), not C E G", bc_count(0x9A));
    BAL(10, "CRD 00, then stop");

    /* sticky: the next row's plain D plays the same bank chord from D (D F A); CRD FF ends it (a plain E) */
    ch_clear();
    ch_row(0, 60, 4, FX_CRD, 0x00, 0, 0, 0, 0);
    ch_row(1, 62, 4, 0, 0, 0, 0, 0, 0);
    ch_row(2, 64, 4, FX_CRD, 0xFF, 0, 0, 0, 0);
    bc_play(17000);
    CHECK(mo_find(0, 0x9A, 65, -1) >= 0 && mo_find(0, 0x9A, 69, -1) >= 0, "a plain note after CRD 00 was not D F A");
    CHECK(bc_count(0x9A) == 7, "C E G, D F A, then CRD FF's E alone: %d note-on(s), not 7", bc_count(0x9A));
    BAL(10, "CRD sticky, then CRD FF, then stop");
    {   /* (CRD FF's row alone: its E plays single) */
        ch_clear(); ch_row(0, 64, 4, FX_CRD, 0xFF, 0, 0, 0, 0);
        bc_play(8000);
        CHECK(bc_count(0x9A) == 1, "CRD FF still added notes (%d note-ons)", bc_count(0x9A));
    }

    /* a stop ends it: the track's start plays a plain note plain */
    ch_clear(); ch_row(0, 60, 4, FX_CRD, 0x00, 0, 0, 0, 0);
    bc_play(8000);
    ch_clear(); ch_row(0, 60, 4, 0, 0, 0, 0, 0, 0);
    bc_play(8000);
    CHECK(bc_count(0x9A) == 1, "the CRD outlived the track's stop (%d note-ons)", bc_count(0x9A));

    /* the bank is the song's: an edited chord plays as edited (01: down a step and up five -- B and A on C) */
    prj.chords[1][0] = -1; prj.chords[1][1] = 5;
    for (int i = 2; i < F8_CHORD_N; i++) prj.chords[1][i] = F8_CHORD_OFF;
    ch_clear(); ch_row(0, 60, 4, FX_CRD, 0x01, 0, 0, 0, 0);
    bc_play(8000);
    CHECK(mo_find(0, 0x9A, 59, -1) >= 0 && mo_find(0, 0x9A, 69, -1) >= 0 && bc_count(0x9A) == 3,
          "an edited bank chord did not play as edited (%d note-ons)", bc_count(0x9A));
    BAL(10, "an edited bank chord, then stop");
    model_chord_at(1);

    /* six offsets and the root: seven tones (08, the thirteenth), every one sent and every one ended */
    ch_clear(); ch_row(0, 60, 4, FX_CRD, 0x08, 0, 0, 0, 0);
    bc_play(8000);
    CHECK(bc_count(0x9A) == 7, "CRD 08 (six offsets) sent %d note-on(s), not 7", bc_count(0x9A));
    BAL(10, "seven tones, then stop");

    /* with CHD: the row's columns first, then the bank's, a tone already in the chord not sent again */
    ch_clear(); ch_row(0, 60, 4, FX_CHD, 0x24, FX_CRD, 0x0B, 0, 0);   /* (0B: 2 4 7 -- C E G C) */
    bc_play(8000);
    CHECK(bc_count(0x9A) == 4 && mo_find(0, 0x9A, 72, -1) >= 0, "CHD 24 + CRD 0B: %d note-on(s), not C E G C",
          bc_count(0x9A));
    BAL(10, "CHD with CRD, then stop");

    /* the track's last chord holds the sticky CRD, so the keys play what the track last played */
    ch_clear();
    ch_row(0, 60, 4, FX_CRD, 0x03, 0, 0, 0, 0);
    ch_row(1, 62, 4, 0, 0, 0, 0, 0, 0);
    bc_play(17000);
    {
        player_view_t v; player_view(&v);
        CHECK(v.last_chd[0][0].cmd == FX_CRD && v.last_chd[0][0].val == 0x03 && v.last_chd[0][1].cmd == FX_NONE,
              "the track's last chord is %s %02X, not CRD 03", f8_cmd_name(v.last_chd[0][0].cmd),
              v.last_chd[0][0].val);
    }

    ch_clear();
    memset(prj.song, F8_NONE, sizeof prj.song);
    model_inst_default(&prj.insts[4], IT_MACROSYN);
    player_stop(); frames(PLAT_HALF * 4);
    prj.clock_out = 1; prj.scale = 0; prj.key = 0;
}

int main(void)
{
    boot_blank();
    param_hold();
    boot_blank();
    model_inst_default(&prj.insts[0], IT_WAVSYNTH);
    /* TBL in a phrase: the table's first row on the same step, after the row's other commands */
    f8_table_t *tb = &prj.tables[0x80];
    tb->s[0].fx[0].cmd = FX_VMV; tb->s[0].fx[0].val = 0x33;
    f8_step_t *st = &prj.phrases[0].s[0];
    st->note = 48; st->inst = 0;
    st->fx[0].cmd = FX_TBL; st->fx[0].val = 0x80;
    st->fx[1].cmd = FX_VMV; st->fx[1].val = 0x77;   /* (before the table's row: the table's 33 stands) */
    prj.vol_main = 0xFF;
    player_play_phrase(0, 0);
    frames(PLAT_HALF);                  /* the first step's first tick, well inside the step */
    CHECK(prj.vol_main == 0x33, "TBL's first row did not run on its step after the row's VMV: vol_main %02X",
          prj.vol_main);
    /* TBL from inside a table: the new table from its row 0 at the table's next tick (row 0 was once skipped) */
    player_stop();
    memset(&prj.tables[0x80], 0, sizeof prj.tables[0x80]);
    for (int i = 0; i < 16; i++) prj.tables[0x80].s[i].vel = F8_NONE, prj.tables[0x81].s[i].vel = F8_NONE;
    prj.tables[0x80].s[0].fx[0].cmd = FX_TBL; prj.tables[0x80].s[0].fx[0].val = 0x81;
    prj.tables[0x81].s[0].fx[0].cmd = FX_VMV; prj.tables[0x81].s[0].fx[0].val = 0x44;
    st->fx[1].cmd = FX_NONE;
    prj.vol_main = 0xFF;
    player_play_phrase(0, 0);
    frames(PLAT_RATE / 4);              /* a few table ticks on (rows 1.. of table 81 are empty) */
    CHECK(prj.vol_main == 0x44, "the new table's row 0 never ran: vol_main %02X", prj.vol_main);
    /* MIDI OUT on channel 3: program 05 and CC A (1) 40 before the first note; the next note ends it first; a
     * CCB command after its note; OFF ends the last; no sound */
    player_stop();
    frames(PLAT_HALF);
    model_inst_default(&prj.insts[1], IT_MIDIOUT);
    prj.insts[1].p[MP_CHAN] = 3; prj.insts[1].p[MP_PROG] = 0x05; prj.insts[1].p[MP_CCV + 0] = 0x40;
    memset(&prj.phrases[1], F8_NONE, sizeof prj.phrases[1]);
    for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[1].s[i].fx[k].cmd = FX_NONE;
    f8_step_t *m = prj.phrases[1].s;
    m[0].note = 48; m[0].inst = 1; m[0].vel = 0x64;
    m[1].note = 50; m[1].fx[0].cmd = FX_CCB; m[1].fx[0].val = 0x10;
    m[2].note = F8_NOTE_OFF;
    m[3].fx[0].cmd = FX_PGM; m[3].fx[0].val = 0x07;
    mo_n = 0;
    player_play_phrase(1, 1);
    int32_t peak = 0;
    for (int f = 0; f < 6 * 919 * 4 + 2000; f += PLAT_HALF) {
        app_audio(buf, PLAT_HALF); now_ms += 6;
        for (int i = 0; i < PLAT_HALF * 2; i++) if (abs(buf[i]) > peak) peak = abs(buf[i]);
    }
    player_stop();
    frames(PLAT_HALF);
    int pc = mo_find(0, 0xC2, 0x05, -1), cc = mo_find(0, 0xB2, 0x01, 0x40), n1 = mo_find(0, 0x92, 48, 0x64);
    CHECK(pc >= 0 && cc > pc && n1 > cc, "program, CC A, then the note: %d %d %d", pc, cc, n1);
    int o1 = mo_find(n1, 0x82, 48, 0), n2 = mo_find(n1, 0x92, 50, -1), ccb = mo_find(n1, 0xB2, 0x02, 0x10);
    CHECK(o1 > n1 && n2 > o1 && ccb > n2, "note 1 off, note 2, then CC B: %d %d %d", o1, n2, ccb);
    CHECK(mo_find(n1 + 1, 0xC2, 0x05, -1) < 0, "the program sent again with an unchanged program");
    int o2 = mo_find(n2, 0x82, 50, 0);
    CHECK(o2 > n2, "OFF did not end note 2");
    CHECK(mo_find(o2, 0xC2, 0x07, -1) > o2, "PGM 07 not sent");
    int ons = 0, offs = 0;
    for (int i = 0; i < mo_n; i++) { if ((mo[i][0] & 0xF0) == 0x90) ons++; if ((mo[i][0] & 0xF0) == 0x80) offs++; }
    CHECK(ons == offs, "%d notes on, %d off: a note left hanging", ons, offs);
    CHECK(peak == 0, "a MIDI OUT track made sound: peak %d", peak);
    CHECK(mo_find(n1 + 1, 0xB2, 0x01, 0x40) < 0, "CC A 40 sent again unchanged");
    CHECK(mo_count(0xFA) == 1 && mo_find(0, 0xFA, 0, 0) < pc, "START not sent once, before the notes");
    int f8 = mo_count(0xF8);
    CHECK(f8 >= 4 * 6 && f8 <= 4 * 6 + 8, "%d clocks for 4 steps (24 a quarter: 6 a step)", f8);
    CHECK(mo_count(0xFC) == 1 && mo[mo_n - 1][0] == 0xFC, "STOP not sent once, last");
    int total = mo_n;

    /* CLOCK OUT off: no clock, start or stop */
    prj.clock_out = 0; mo_n = 0;
    player_play_phrase(1, 1); frames(PLAT_RATE / 2); player_stop(); frames(PLAT_HALF);
    CHECK(!mo_count(0xF8) && !mo_count(0xFA) && !mo_count(0xFC), "CLOCK OUT OFF sent the clock");
    prj.clock_out = 1;

    /* solo: another track soloed ends the MIDI note this one holds */
    memset(&prj.phrases[2], F8_NONE, sizeof prj.phrases[2]);
    for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[2].s[i].fx[k].cmd = FX_NONE;
    prj.phrases[2].s[0].note = 60; prj.phrases[2].s[0].inst = 1;
    memset(prj.song, F8_NONE, sizeof prj.song);
    for (int c = 0; c < 2; c++) memset(prj.chains[c].phrase, F8_NONE, 16);
    prj.song[0][0] = 0; prj.chains[0].phrase[0] = 2;
    prj.song[0][1] = 1; prj.chains[1].phrase[0] = 0;   /* (track 2: the WAVSYNTH phrase) */
    mo_n = 0;
    player_play_song(0); frames(PLAT_RATE / 10);
    player_solo(1); frames(PLAT_HALF * 2);
    CHECK(mo_find(0, 0x92, 60, -1) >= 0 && mo_find(0, 0x82, 60, 0) >= 0, "solo on track 2 left track 1's MIDI note on");
    player_solo(1); player_stop(); frames(PLAT_HALF);

    /* a full queue: eight MIDI OUT tracks, a note each a step, the queue refusing every other half: nothing lost,
     * each channel's notes on and off in turn */
    for (int t = 0; t < 8; t++) {
        model_inst_default(&prj.insts[0x10 + t], IT_MIDIOUT);
        prj.insts[0x10 + t].p[MP_CHAN] = (uint8_t)(t + 1);
        for (int i = 0; i < 4; i++) prj.insts[0x10 + t].p[MP_CCV + i] = (uint8_t)(0x10 + i);
        f8_phrase_t *ph = &prj.phrases[0x10 + t];
        memset(ph, F8_NONE, sizeof *ph);
        for (int i = 0; i < 16; i++) { for (int k = 0; k < 3; k++) ph->s[i].fx[k].cmd = FX_NONE; ph->s[i].note = (uint8_t)(48 + i); }
        ph->s[0].inst = (uint8_t)(0x10 + t);
        memset(prj.chains[0x10 + t].phrase, F8_NONE, 16); prj.chains[0x10 + t].phrase[0] = (uint8_t)(0x10 + t);
        prj.song[0][t] = (uint8_t)(0x10 + t);
    }
    mo_n = 0;
    player_play_song(0);
    for (int h = 0; h < 200; h++) { mo_full = h & 1; app_audio(buf, PLAT_HALF); now_ms += 6; }
    mo_full = 0; player_stop(); frames(PLAT_HALF * 4);
    int bad = 0, held[16] = { 0 }, on2 = 0, off2 = 0;
    for (int i = 0; i < mo_n; i++) {
        int st = mo[i][0] & 0xF0, ch = mo[i][0] & 15;
        if (st == 0x90) { if (held[ch]) bad++; held[ch] = 1; on2++; }
        if (st == 0x80) { if (!held[ch]) bad++; held[ch] = 0; off2++; }
    }
    CHECK(!bad && on2 == off2 && on2 >= 8 * 8, "full queue: %d out of turn, %d on, %d off", bad, on2, off2);
    CHECK(snd_midi_lost() == 0, "full queue: %u dropped", (unsigned)snd_midi_lost());

    /* ---- the M8's sequencer commands: RTO, RND/RNL, RMX, ARC, TBX ---- */
    player_stop();
    model_inst_default(&prj.insts[0], IT_WAVSYNTH);
    const int STEP = PLAT_HALF * 24;    /* (a step is 6 ticks; a tick ~980 frames at 120 BPM: 24 halves is enough) */
    /* RTO: a REP ramping up holds at the value RTO names (and the REP is not stopped by it) */
    {
        for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[0].s[i].fx[k].cmd = FX_NONE;
        st = &prj.phrases[0].s[0];
        st->note = 48; st->inst = 0;
        st->fx[0].cmd = FX_VMV; st->fx[0].val = 0x10;      /* the command REP will repeat */
        prj.phrases[0].s[1].fx[0].cmd = FX_REP; prj.phrases[0].s[1].fx[0].val = 0x10;   /* +10 a step */
        prj.phrases[0].s[2].fx[0].cmd = FX_RTO; prj.phrases[0].s[2].fx[0].val = 0x25;   /* stop at 25 */
        prj.vol_main = 0;
        player_play_phrase(0, 0);
        int hi = 0;
        for (int r = 3; r < 12; r++) {                     /* let the ramp run well past the target */
            frames(STEP);
            if (prj.vol_main > hi) hi = prj.vol_main;
        }
        player_stop();
        CHECK(hi == 0x25, "RTO did not hold the REP ramp at 25 (it reached %02X)", hi);
    }
    /* RND: it reruns the command that last ran, with the value inside the X/Y range it names */
    {
        for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[0].s[i].fx[k].cmd = FX_NONE;
        st = &prj.phrases[0].s[0];
        st->note = 48; st->inst = 0;
        st->fx[0].cmd = FX_VMV; st->fx[0].val = 0x40;
        st->fx[1].cmd = FX_RND; st->fx[1].val = 0x11;      /* (X 1 = 16 down, Y 1 = 16 up) */
        int low = 999, high = -1;
        prj.vol_main = 0;
        player_play_phrase(0, 0);
        for (int r = 0; r < 20; r++) {
            frames(STEP);
            if (prj.vol_main < low) low = prj.vol_main;
            if (prj.vol_main > high) high = prj.vol_main;
        }
        player_stop();
        CHECK(low >= 0x40 - 16 && high <= 0x40 + 16, "RND rolled outside its range: %02X..%02X", low, high);
        CHECK(high > low, "RND never moved the value (%02X)", low);
    }
    /* RNL: it reruns the FX column to its left, rolled the same way */
    {
        for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[0].s[i].fx[k].cmd = FX_NONE;
        st = &prj.phrases[0].s[0];
        st->note = 48; st->inst = 0;
        st->fx[0].cmd = FX_VDE; st->fx[0].val = 0x40;      /* the delay send, to the left of the RNL */
        st->fx[1].cmd = FX_RNL; st->fx[1].val = 0x11;
        int low = 999, high = -1;
        prj.vol_del = 0;
        player_play_phrase(0, 0);
        for (int r = 0; r < 20; r++) {
            frames(STEP);
            if (prj.vol_del < low) low = prj.vol_del;
            if (prj.vol_del > high) high = prj.vol_del;
        }
        player_stop();
        CHECK(low >= 0x40 - 16 && high <= 0x40 + 16 && high > low, "RNL rolled the left column: %02X..%02X", low, high);
    }
    /* RMX: the tracks to its left turn to row Y; this one does not */
    {
        for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[0].s[i].fx[k].cmd = FX_NONE;
        for (int i = 0; i < 16; i++) { prj.phrases[0].s[i].note = 48; prj.phrases[0].s[i].inst = 0; }
        for (int t = 0; t < 3; t++) {
            memset(prj.chains[0x20 + t].phrase, F8_NONE, 16);
            prj.chains[0x20 + t].phrase[0] = 0;
            prj.song[0][t] = (uint8_t)(0x20 + t);
        }
        prj.phrases[0].s[4].fx[0].cmd = FX_RMX;             /* track 2 sends the ones to its left to row 6 */
        prj.phrases[0].s[4].fx[0].val = 0x06;
        player_play_song(0);
        int seen_left = 0, self_row6 = 0;
        for (int h = 0; h < 600; h++) {
            app_audio(buf, PLAT_HALF); now_ms += 6;
            player_view_t v; player_view(&v);
            if (v.step[0] == 6 && v.step[1] == 6) seen_left = 1;
            if (v.step[2] == 6) self_row6++;                 /* (track 2 reaches row 6 in its own time) */
        }
        player_stop();
        CHECK(seen_left, "RMX did not turn the tracks to its left to row 6");
        CHECK(self_row6 > 0, "RMX: the track itself never played row 6");
    }
    /* ARC: its mode picks the direction, so an octave or two up is audibly higher than the plain arpeggio */
    {
        static int16_t abuf[PLAT_HALF * 2];
        for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[0].s[i].fx[k].cmd = FX_NONE;
        st = &prj.phrases[0].s[0];
        st->note = 48; st->inst = 0;
        st->fx[0].cmd = FX_ARP; st->fx[0].val = 0x40;       /* +4, +0 */
        st->fx[1].cmd = FX_ARC; st->fx[1].val = 0x00;       /* mode 0: up, no octaves */
        prj.vol_main = 0xFF;
        player_play_phrase(0, 0);
        int sc_plain = 0;
        for (int h = 0; h < 40; h++) {
            app_audio(abuf, PLAT_HALF); now_ms += 6;
            for (int i = 1; i < PLAT_HALF * 2; i++) if ((abuf[i] >> 8 != abuf[i - 1] >> 8)) sc_plain++;
        }
        player_stop();
        for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[0].s[i].fx[k].cmd = FX_NONE;
        st = &prj.phrases[0].s[0];
        st->note = 48; st->inst = 0;
        st->fx[0].cmd = FX_ARP; st->fx[0].val = 0x40;
        st->fx[1].cmd = FX_ARC; st->fx[1].val = 0x60;       /* mode 6: up, two octaves */
        player_play_phrase(0, 0);
        int sc_oct = 0;
        for (int h = 0; h < 40; h++) {
            app_audio(abuf, PLAT_HALF); now_ms += 6;
            for (int i = 1; i < PLAT_HALF * 2; i++) if ((abuf[i] >> 8 != abuf[i - 1] >> 8)) sc_oct++;
        }
        player_stop();
        CHECK(sc_oct > sc_plain, "ARC's two octaves were not higher than the plain arpeggio (%d vs %d)",
              sc_oct, sc_plain);
    }
    /* TBX: an aux table runs alongside the instrument's, and TBX00 stops it */
    {
        for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[0].s[i].fx[k].cmd = FX_NONE;
        memset(&prj.tables[0x81], 0, sizeof prj.tables[0x81]);
        prj.tables[0x81].s[0].fx[0].cmd = FX_VMX;           /* (a send: readable in the project) */
        prj.tables[0x81].s[0].fx[0].val = 0x11;
        st = &prj.phrases[0].s[0];
        st->note = 48; st->inst = 0;
        st->fx[0].cmd = FX_TBX; st->fx[0].val = 0x81;
        st->fx[1].cmd = FX_TIC; st->fx[1].val = 0x01;       /* (on TBX's row: the aux table's own rate) */
        prj.vol_cho = 0;
        player_play_phrase(0, 0);
        frames(PLAT_HALF * 2);
        CHECK(prj.vol_cho == 0x11, "TBX's aux table row 0 did not run (chorus %02X)", prj.vol_cho);
        player_stop();
        prj.phrases[0].s[0].fx[0].val = 0x00;               /* TBX00 stops it */
        prj.vol_cho = 0;
        player_play_phrase(0, 0);
        frames(PLAT_HALF * 2);
        player_stop();
        CHECK(prj.vol_cho == 0, "TBX00 did not stop the aux table (chorus %02X)", prj.vol_cho);
    }
    /* HOP: the row it names is the one the next phrase opens on (its flag was read after it was cleared) */
    {
        for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[0].s[i].fx[k].cmd = FX_NONE;
        for (int i = 0; i < 16; i++) { prj.phrases[0].s[i].note = 48; prj.phrases[0].s[i].inst = 0; }
        prj.phrases[0].s[0].fx[0].cmd = FX_HOP; prj.phrases[0].s[0].fx[0].val = 0x05;   /* row 5 next phrase */
        memset(&prj.phrases[1], 0, sizeof prj.phrases[1]);
        for (int i = 0; i < 16; i++) { prj.phrases[1].s[i].note = 48; prj.phrases[1].s[i].inst = 0; }
        memset(prj.chains[0x30].phrase, F8_NONE, 16);
        prj.chains[0x30].phrase[0] = 0; prj.chains[0x30].phrase[1] = 1;
        prj.song[0][0] = 0x30;
        prj.song[1][0] = 0x30;
        player_play_song(0);
        int landed = -1;
        for (int h = 0; h < 900; h++) {
            app_audio(buf, PLAT_HALF); now_ms += 6;
            player_view_t v; player_view(&v);
            if (v.phrase[0] == 1) { landed = v.step[0]; break; }
        }
        player_stop();
        CHECK(landed == 5, "HOP landed on row %d of the next phrase, not 5", landed);
    }
    /* ---- MIDI IN: the clock, the transport and the song position (app.c's midi_poll) ---- */
    player_stop();
    model_inst_default(&prj.insts[0], IT_WAVSYNTH);
    {
        /* one track playing a 16-step phrase, looping in a chain */
        for (int i = 0; i < 16; i++) {
            for (int k = 0; k < 3; k++) prj.phrases[0].s[i].fx[k].cmd = FX_NONE;
            prj.phrases[0].s[i].note = (uint8_t)(48 + (i % 4));
            prj.phrases[0].s[i].inst = 0;
            prj.phrases[0].s[i].vel = 0x50;
        }
        memset(prj.chains[0x30].phrase, F8_NONE, 16);
        prj.chains[0x30].phrase[0] = 0;
        for (int t = 0; t < F8_TRACKS; t++) prj.song[0][t] = F8_NONE;
        prj.song[0][0] = 0x30;
        prj.tempo = 120;
        prj.clock_out = 0;
        /* The clock runs at 250 BPM (a clock every 10 ms) while the song's own tempo is 120. Following it, the
         * track takes about twice the steps it would on its own -- which is the whole point of sync in. */
        mi_clear();
        prj.midi_sync_in = MS_CLOCK;
        player_play_song(0);
        int steps = 0, prev = -1;
        uint32_t next_clk = 0;
        for (int i = 0; i < 2000; i += 6) {
            if (now_ms >= next_clk) { mi_push(0xF8, 0, 0, now_ms); next_clk += 10u; }
            app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6;
            player_view_t v; player_view(&v);
            if (v.step[0] != prev) { if (prev >= 0) steps++; prev = v.step[0]; }
        }
        player_stop();
        const int own = 2000 / 125;      /* (a step is 6 ticks: 125 ms at the song's own 120 BPM) */
        CHECK(steps > own * 3 / 2, "sync in: %d steps in 2 s on a 250 BPM clock (own 120 BPM gives about %d)",
              steps, own);

        /* the transport: START plays, STOP pauses, CONTINUE goes on FROM WHERE IT STOPPED (the position is what
         * a pause must keep, and stop_all() is what used to throw it away) */
        mi_clear();
        prj.midi_sync_in = MS_TRANSPORT;
        mi_push(0xFA, 0, 0, now_ms);
        for (int i = 0; i < 400; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        player_view_t v; player_view(&v);
        CHECK(v.mode == PM_SONG && v.step[0] > 0, "START did not play (mode %d step %d)", v.mode, v.step[0]);
        mi_push(0xFC, 0, 0, now_ms);
        for (int i = 0; i < 60; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        player_view(&v);
        int paused = v.step[0];
        CHECK(v.mode == PM_STOP, "STOP did not pause (mode %d)", v.mode);
        for (int i = 0; i < 300; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        player_view(&v);
        CHECK(v.step[0] == paused, "a paused song moved on its own (%d -> %d)", paused, v.step[0]);
        mi_push(0xFB, 0, 0, now_ms);
        for (int i = 0; i < 120; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        player_view(&v);
        CHECK(v.mode == PM_SONG && v.step[0] != paused, "CONTINUE did not go on (mode %d step %d, was %d)",
              v.mode, v.step[0], paused);
        player_stop();
        for (int i = 0; i < 60; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }

        /* a rest chain (an empty one) holds its row a phrase's length of silence, then the track goes on: the row
         * below it plays (it once stopped the track, the chain under it never sounded) */
        {
            uint8_t s8 = prj.song[8][0], s9 = prj.song[9][0];
            int e = model_free_chain();
            prj.song[8][0] = (uint8_t)e;
            prj.song[9][0] = 0;
            player_play_song(8);
            for (int i = 0; i < 300; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
            player_view(&v);
            CHECK(v.playing[0] && v.song_row[0] == 8, "the rest chain did not hold its row (playing %d, row %d)", v.playing[0], v.song_row[0]);
            for (int i = 0; i < 6000 && v.song_row[0] != 9; i += 6) {
                app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; player_view(&v);
            }
            CHECK(v.song_row[0] == 9 && v.playing[0], "the track did not go on past the rest chain (row %d, playing %d)", v.song_row[0], v.playing[0]);
            player_stop();
            for (int i = 0; i < 60; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
            prj.song[8][0] = s8; prj.song[9][0] = s9;
        }

        /* the song position: SPP is in 1/16 notes, and 16 of them are one song row */
        mi_clear();
        prj.midi_sync_in = MS_TRANSPORT | MS_SPP;
        prj.song[4][0] = 0x30;
#define SPP(n) mi_push(0xF2, (uint8_t)((n) & 0x7F), (uint8_t)(((n) >> 7) & 0x7F), now_ms)   /* (the wire's order: low bits first) */
#define RUN(ms) do { for (int i = 0; i < (ms); i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; } player_view(&v); } while (0)
        {
            uint8_t s1 = prj.song[1][0], s9 = prj.song[9][0];
            prj.song[1][0] = prj.song[9][0] = 0x30;
            SPP(16);                            /* bar 2, stopped: silent until CONTINUE, then row 1 */
            RUN(200);
            CHECK(v.mode == PM_STOP, "the song position started a stopped song (mode %d)", v.mode);
            mi_push(0xFB, 0, 0, now_ms); RUN(60);
            CHECK(v.mode == PM_SONG && v.song_row[0] == 1, "SPP 16, CONTINUE: mode %d row %d, not row 1", v.mode, v.song_row[0]);
            SPP(144); RUN(60);                  /* playing: there at once; and over 127, both bytes count */
            CHECK(v.mode == PM_SONG && v.song_row[0] == 9, "SPP 144 while playing: mode %d row %d, not row 9", v.mode, v.song_row[0]);
            mi_push(0xFC, 0, 0, now_ms); SPP(64); mi_push(0xFB, 0, 0, now_ms); RUN(60);   /* (a DAW's jump, all at once) */
            CHECK(v.mode == PM_SONG && v.song_row[0] == 4, "STOP, SPP 64, CONTINUE: mode %d row %d, not row 4", v.mode, v.song_row[0]);
            mi_push(0xFC, 0, 0, now_ms); SPP(16); RUN(60);
            CHECK(v.mode == PM_STOP, "STOP, SPP: still playing (mode %d)", v.mode);
            mi_push(0xFA, 0, 0, now_ms); RUN(60);   /* START: the start, whatever the position said */
            CHECK(v.mode == PM_SONG && v.song_row[0] == 0, "START after SPP: mode %d row %d, not row 0", v.mode, v.song_row[0]);
            prj.song[1][0] = s1; prj.song[9][0] = s9;
        }
        prj.midi_sync_in = 0;
        player_stop();
        for (int i = 0; i < 60; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }

        /* SONGROW CUE CH: a note on it cues the song row of its number -- stopped, at once; playing, queued till
         * the phrase ends -- and the channel is the cue's alone: a track answering on it does not sound */
        mi_clear();
        prj.midi_cue_chan = 7;
        prj.midi_ch[2] = 7;                 /* (a track on the same channel: the cue takes the note) */
        mi_push(0x96, 4, 0x40, now_ms);     /* note 4, channel 7: row 4 */
        for (int i = 0; i < 60; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        player_view(&v);
        CHECK(v.mode == PM_SONG && v.song_row[0] == 4, "the cue, stopped, did not play row 4 (mode %d row %d)",
              v.mode, v.song_row[0]);
        CHECK(v.note[2] == F8_NONE, "a track on the cue's channel sounded the cue's note");
        mi_push(0x96, 0, 0x40, now_ms);     /* playing: row 0, queued */
        for (int i = 0; i < 60; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        player_view(&v);
        CHECK(v.song_row[0] == 4 && v.q_kind == PM_SONG && v.q_id == 0,
              "the cue, playing, was not queued (row %d, queue %d/%d)", v.song_row[0], v.q_kind, v.q_id);
        for (int i = 0; i < 2600 && v.song_row[0] != 0; i += 6) {
            app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; player_view(&v);
        }
        CHECK(v.song_row[0] == 0, "the queued cue never took over (row %d)", v.song_row[0]);
        mi_push(0x86, 0, 0, now_ms);        /* a note off on the channel: nothing */
        mi_push(0x96, 0x7F, 0, now_ms);     /* (a note on at velocity 0 is a note off: nothing either) */
        for (int i = 0; i < 60; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        player_view(&v);
        CHECK(v.q_kind == PM_STOP, "a note off on the cue's channel queued something (%d)", v.q_kind);
        prj.midi_cue_chan = 0; prj.midi_ch[2] = 0;
        player_stop();
        for (int i = 0; i < 60; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        prj.song[4][0] = F8_NONE;
    }

    /* ---- MIDI IN: F8 Tracker as a sound module (per-track note input) ---- */
    {
        for (int t = 0; t < F8_TRACKS; t++) {
            prj.midi_ch[t] = 0; prj.midi_tpg[t] = 0; prj.midi_tinst[t] = F8_NONE; prj.midi_tmode[t] = MM_MONO;
        }
        prj.midi_sync_in = 0;
        player_stop();
        for (int i = 0; i < 60; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        model_inst_default(&prj.insts[2], IT_WAVSYNTH);
        prj.midi_ch[1] = 3;                 /* track 2 answers on channel 3 */
        prj.midi_tinst[1] = 2;              /* and plays instrument 2 */
        mi_clear();
        mi_push(0x92, 60, 0x7F, now_ms);    /* (0x92: note on, channel 3) */
        for (int i = 0; i < 60; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        player_view_t v; player_view(&v);
        CHECK(v.note[1] == 60 && snd_active(1), "the sound module did not play track 2 (note %d active %d)",
              v.note[1], snd_active(1));
        CHECK(v.note[0] == F8_NONE && !snd_active(0), "a track not on that channel sounded too (note %d)",
              v.note[0]);
        mi_push(0x82, 60, 0x00, now_ms);    /* note off */
        for (int i = 0; i < 300; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        CHECK(!snd_active(1), "the sound module's note did not let go");

        /* POLY: two tracks on one channel become a pool, one note each -- and each note off releases its own. (The
         * instrument holds its notes, an ADSR at full sustain, so the one kept is still sounding when the other
         * is let go: an AHD's own end would end it too -- a voice its envelopes end is done) */
        prj.insts[2].mod[0].type = MT_ADSR; prj.insts[2].mod[0].dest = MD_VOL; prj.insts[2].mod[0].amt = 0xFF;
        prj.insts[2].mod[0].a = 0; prj.insts[2].mod[0].b = 0; prj.insts[2].mod[0].c = 0xFF; prj.insts[2].mod[0].d = 0;
        prj.midi_tinst[0] = 2;
        prj.midi_ch[0] = 5; prj.midi_ch[1] = 5;
        prj.midi_tmode[0] = prj.midi_tmode[1] = MM_POLY;
        mi_clear();
        mi_push(0x94, 60, 0x7F, now_ms);    /* channel 5 (0x94) */
        mi_push(0x94, 64, 0x7F, now_ms);    /* a second note at once */
        for (int i = 0; i < 60; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        player_view(&v);
        CHECK(snd_active(0) && snd_active(1), "POLY did not spread the chord over the channel's tracks (%d %d)",
              snd_active(0), snd_active(1));
        CHECK(v.note[0] != v.note[1] && (v.note[0] == 60 || v.note[0] == 64) && (v.note[1] == 60 || v.note[1] == 64),
              "POLY played the wrong notes (%d %d)", v.note[0], v.note[1]);
        int lo = v.note[0] == 60 ? 0 : 1, hi2 = 1 - lo;
        mi_push(0x84, 60, 0x00, now_ms);    /* release the first of them */
        for (int i = 0; i < 300; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        player_view(&v);
        CHECK(!snd_active(lo) && snd_active(hi2), "POLY released the wrong track (released %d, kept %d)",
              lo, hi2);
        mi_push(0x84, 64, 0x00, now_ms);
        for (int i = 0; i < 300; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }

        /* LEGATO. A silent track MUST retrigger on the first note: `midi_hold` is an array of notes, and a plain
         * zeroed one reads as a HELD NOTE 0, so the legato check would find the track already playing and
         * nothing would ever sound on it. (That is why player_init memsets it to F8_NONE.) */
        prj.midi_ch[0] = 9; prj.midi_tmode[0] = MM_LEGATO;
        prj.midi_ch[1] = 0;
        mi_clear();
        mi_push(0x98, 55, 0x7F, now_ms);        /* channel 9 */
        for (int i = 0; i < 60; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        player_view(&v);
        CHECK(v.note[0] == 55 && snd_active(0), "LEGATO did not retrigger a silent track (note %d, active %d)",
              v.note[0], snd_active(0));
        mi_push(0x98, 62, 0x7F, now_ms);        /* overlapping: the pitch moves under the note, no retrigger */
        for (int i = 0; i < 60; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        player_view(&v);
        CHECK(v.note[0] == 62 && snd_active(0), "LEGATO did not take the overlapping note (note %d)", v.note[0]);
        mi_push(0x88, 62, 0x00, now_ms);
        for (int i = 0; i < 200; i += 6) { app_audio(buf, PLAT_HALF); app_poll(); now_ms += 6; }
        CHECK(!snd_active(0), "LEGATO's note did not let go");
        for (int t = 0; t < F8_TRACKS; t++) prj.midi_ch[t] = 0;
    }

    /* player_play_row: the transport stopped, one phrase row on its track -- its note on the instrument and velocity
     * it was handed, its commands run (VMV here), for a step; then the note released and nothing more. The mode
     * stays STOP and no clock goes out. While the song plays it is ignored. */
    {
        player_stop(); frames(PLAT_HALF * 4);
        model_inst_default(&prj.insts[5], IT_WAVSYNTH);
        prj.insts[5].mod[0].dest = MD_OFF;      /* (no envelope: only the row's end stops the note) */
        f8_phrase_t *ph = &prj.phrases[0x30];
        memset(ph, F8_NONE, sizeof *ph);
        for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) ph->s[i].fx[k].cmd = FX_NONE, ph->s[i].fx[k].val = 0;
        ph->s[3].note = 57; ph->s[3].fx[0].cmd = FX_VMV; ph->s[3].fx[0].val = 0x5A;
        prj.vol_main = 0xFF;
        mo_n = 0;
        player_play_row(2, 0x30, 3, 5, 0x60);
        frames(PLAT_HALF * 2);
        player_view_t rv; player_view(&rv);
        CHECK(snd_active(2) && rv.note[2] == 57, "the row's note did not sound on track 3 (active %d, note %d)",
              snd_active(2), rv.note[2]);
        CHECK(rv.mode == PM_STOP && !rv.playing[2], "a row played as the transport: mode %d", rv.mode);
        CHECK(prj.vol_main == 0x5A, "the row's VMV did not run: vol_main %02X", prj.vol_main);
        frames(PLAT_RATE / 2);                  /* a step at 120 BPM is 125 ms; the release's fade after it */
        CHECK(!snd_active(2), "the row's note did not end after its step");
        CHECK(!mo_count(0xFA) && !mo_count(0xF8) && !mo_count(0xFC), "a row sent the clock (%d FA, %d F8, %d FC)",
              mo_count(0xFA), mo_count(0xF8), mo_count(0xFC));
        /* while the song plays: nothing */
        memset(prj.song, F8_NONE, sizeof prj.song);
        prj.song[0][0] = 0; memset(prj.chains[0].phrase, F8_NONE, 16); prj.chains[0].phrase[0] = 0x30;
        player_play_song(0); frames(PLAT_HALF * 4);
        player_play_row(2, 0x30, 3, 5, 0x60); frames(PLAT_HALF * 2);
        CHECK(!snd_active(2), "a row played on another track while the song played");
        player_stop(); frames(PLAT_HALF * 4);
        prj.vol_main = 0xFF;
    }

    /* player_queue_song: a phrase playing on track 1; the song from row 2 queued a quarter of the way in. The phrase
     * plays on to its end (16 steps: 2 s at 120 BPM), then every track starts the song from row 2 on the tick its
     * next step would have taken -- no second START, no STOP. Stopped, it starts at once; a stop forgets it. */
    {
        player_stop(); frames(PLAT_HALF * 4);
        prj.tempo = 120;
        model_inst_default(&prj.insts[0], IT_WAVSYNTH);
        for (int q = 0x40; q <= 0x42; q++) {
            memset(&prj.phrases[q], F8_NONE, sizeof prj.phrases[q]);
            for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[q].s[i].fx[k].cmd = FX_NONE;
            prj.phrases[q].s[0].note = (uint8_t)(48 + q - 0x40); prj.phrases[q].s[0].inst = 0;
        }
        memset(prj.song, F8_NONE, sizeof prj.song);
        for (int c = 0x40; c <= 0x41; c++) memset(prj.chains[c].phrase, F8_NONE, 16);
        prj.chains[0x40].phrase[0] = 0x41; prj.chains[0x41].phrase[0] = 0x42;
        prj.song[2][0] = 0x40; prj.song[2][1] = 0x41;
        prj.clock_out = 1; player_ext_sync(0); mo_full = 0;   /* (the clock ours, out: its START counted) */
        mo_n = 0;
        player_play_phrase(0, 0x40);
        frames(PLAT_RATE / 2);                  /* a quarter of the phrase */
        player_queue_song(2);
        frames(PLAT_HALF * 2);
        player_view_t qv; player_view(&qv);
        CHECK(qv.mode == PM_PHRASE && qv.song_q == 2, "the queue changed what plays at once (mode %d, queued %d)",
              qv.mode, qv.song_q);
        frames(PLAT_RATE * 13 / 10);            /* to 1.8 s: still the phrase */
        player_view(&qv);
        CHECK(qv.mode == PM_PHRASE && qv.phrase[0] == 0x40 && qv.step[0] >= 13,
              "before the phrase ended: mode %d phrase %02X step %d", qv.mode, qv.phrase[0], qv.step[0]);
        frames(PLAT_RATE * 3 / 10);             /* to 2.1 s: past its end */
        player_view(&qv);
        CHECK(qv.mode == PM_SONG && qv.song_q == F8_NONE, "the song did not start at the phrase's end (mode %d)", qv.mode);
        CHECK(qv.song_row[0] == 2 && qv.phrase[0] == 0x41 && qv.step[0] <= 1 && qv.playing[1] && qv.phrase[1] == 0x42,
              "the song not from row 2 on every track: row %d phrase %02X step %d; track 2 %d %02X", qv.song_row[0],
              qv.phrase[0], qv.step[0], qv.playing[1], qv.phrase[1]);
        CHECK(mo_count(0xFA) == 1 && mo_count(0xFC) == 0, "the switch restarted the clock (%d FA, %d FC)",
              mo_count(0xFA), mo_count(0xFC));
        /* a stop forgets it */
        player_play_phrase(0, 0x40); frames(PLAT_HALF * 4);
        player_queue_song(2); frames(PLAT_HALF * 2);
        player_stop(); frames(PLAT_HALF * 2);
        player_view(&qv);
        CHECK(qv.song_q == F8_NONE, "a stop kept the queue (%d)", qv.song_q);
        /* stopped: at once */
        player_queue_song(2); frames(PLAT_HALF * 2);
        player_view(&qv);
        CHECK(qv.mode == PM_SONG && qv.song_row[0] == 2, "queued while stopped: not the song at once (mode %d)", qv.mode);
        player_stop(); frames(PLAT_HALF * 4);
    }
    /* LIVE QUANTIZE: where the queue takes over. 04: the next multiple of four steps; 00: the chain's end -- a
     * chain of two phrases plays both before the song comes in, not the first alone */
    {
        player_view_t qv;
        prj.quantize = 4;
        player_play_phrase(0, 0x40); frames(PLAT_RATE * 3 / 10);   /* (into step 2 or so) */
        player_view(&qv);
        const int st0 = qv.step[0];
        player_queue_song(2); frames(PLAT_HALF * 2);
        int took = -1;
        for (int i = 0; i < 400 && took < 0; i++) { frames(PLAT_HALF); player_view(&qv); if (qv.mode == PM_SONG) took = i; }
        CHECK(st0 < 4 && took >= 0 && took * PLAT_HALF < PLAT_RATE * 6 / 10,
              "LIVE QUANTIZE 04: from step %d the song took %d halves (more than four steps)", st0, took);
        player_stop(); frames(PLAT_HALF * 4);
        prj.quantize = 0;
        prj.chains[0x40].phrase[1] = 0x40;     /* (chain 40: phrases 41, 40 -- 4 s) */
        player_play_chain(0, 0x40); frames(PLAT_RATE / 2);
        player_queue_song(2); frames(PLAT_RATE * 2);           /* (2.5 s: past the first phrase's end) */
        player_view(&qv);
        CHECK(qv.mode == PM_CHAIN && qv.chain_pos[0] == 1, "LIVE QUANTIZE 00: the song came in before the chain's end (mode %d, row %d)",
              qv.mode, qv.chain_pos[0]);
        frames(PLAT_RATE * 18 / 10);                            /* (4.3 s: past the chain's end) */
        player_view(&qv);
        CHECK(qv.mode == PM_SONG, "LIVE QUANTIZE 00: the song did not come in at the chain's end (mode %d)", qv.mode);
        prj.chains[0x40].phrase[1] = F8_NONE;
        player_stop(); frames(PLAT_HALF * 4);
    }
    /* player_queue a phrase, then a chain: the song from row 2 playing on tracks 1 and 2; phrase 40 queued on track
     * 2 takes over at the phrase's end, that track alone (the others ended, as PLAY in the phrase view); then chain
     * 40 queued on track 1, the same from the phrase */
    {
        player_queue_song(2); frames(PLAT_HALF * 2);   /* (stopped: the song at once) */
        frames(PLAT_RATE / 2);
        player_queue(PM_PHRASE, 1, 0x40); frames(PLAT_HALF * 2);
        player_view_t qv; player_view(&qv);
        CHECK(qv.mode == PM_SONG && qv.q_kind == PM_PHRASE && qv.q_track == 1 && qv.q_id == 0x40 && qv.song_q == F8_NONE,
              "a phrase queued: mode %d, kind %d track %d id %02X", qv.mode, qv.q_kind, qv.q_track, qv.q_id);
        frames(PLAT_RATE * 18 / 10);                    /* (past the song's phrases' end, at 2 s) */
        player_view(&qv);
        CHECK(qv.mode == PM_PHRASE && qv.playing[1] && qv.phrase[1] == 0x40 && !qv.playing[0] && qv.q_kind == PM_STOP,
              "the queued phrase did not take over alone: mode %d, track 2 %d %02X, track 1 %d", qv.mode, qv.playing[1],
              qv.phrase[1], qv.playing[0]);
        player_queue(PM_CHAIN, 0, 0x41); frames(PLAT_HALF * 2);
        player_view(&qv);
        CHECK(qv.mode == PM_PHRASE && qv.q_kind == PM_CHAIN, "a chain queued changed what plays at once (mode %d)", qv.mode);
        frames(PLAT_RATE * 21 / 10);
        player_view(&qv);
        CHECK(qv.mode == PM_CHAIN && qv.playing[0] && qv.chain[0] == 0x41 && qv.phrase[0] == 0x42 && !qv.playing[1],
              "the queued chain did not take over: mode %d, track 1 %d chain %02X phrase %02X, track 2 %d", qv.mode,
              qv.playing[0], qv.chain[0], qv.phrase[0], qv.playing[1]);
        player_stop(); frames(PLAT_HALF * 4);
    }

    /* a voice whose volume envelopes end is done, on every engine (it waited for a sample's end, which only the
     * sampler and the drum have): an ADSR released, an AHD decayed. RET and ET (the envelope again) bring it
     * back; a voice with no volume envelope holds */
    {
        player_stop(); frames(PLAT_HALF * 4);
        static const int T[] = { IT_MACROSYN, IT_WAVSYNTH, IT_FMSYNTH };
        for (int k = 0; k < 3; k++) {
            f8_inst_t in;
            model_inst_default(&in, T[k]);
            in.mod[0].type = MT_ADSR; in.mod[0].dest = MD_VOL; in.mod[0].amt = 0xFF;
            in.mod[0].a = 0; in.mod[0].b = 0x40; in.mod[0].c = 0xFF; in.mod[0].d = 0x40;
            snd_note_on(3, &in, 0, 60, 100);
            frames(PLAT_RATE / 2);
            CHECK(snd_active(3), "%s: an ADSR at full sustain did not hold", f8_inst_type_name(T[k]));
            snd_note_off(3);
            frames(PLAT_RATE);
            CHECK(!snd_active(3), "%s: the ADSR's voice went on after its release", f8_inst_type_name(T[k]));
            in.mod[0].type = MT_AHD; in.mod[0].a = 0; in.mod[0].b = 0; in.mod[0].c = 0x40;
            snd_note_on(3, &in, 0, 60, 100);
            frames(PLAT_RATE);
            CHECK(!snd_active(3), "%s: the AHD's voice went on after its decay", f8_inst_type_name(T[k]));
            snd_retrig(3, 100);
            frames(PLAT_HALF * 2);
            CHECK(snd_active(3), "%s: RET did not bring back a voice its envelope ended", f8_inst_type_name(T[k]));
            frames(PLAT_RATE);
            snd_param(3, FX_MOD0 + FX_MOD_RETRIG, 1);   /* (ET1) */
            frames(PLAT_HALF * 2);
            CHECK(snd_active(3), "%s: ET1 did not bring back a voice its envelope ended", f8_inst_type_name(T[k]));
            in.mod[0].dest = MD_OFF;
            snd_note_on(3, &in, 0, 60, 100);
            frames(PLAT_RATE);
            CHECK(snd_active(3), "%s: a voice with no volume envelope stopped", f8_inst_type_name(T[k]));
            snd_kill(3); frames(PLAT_HALF * 8);
        }
    }

    /* The instrument's mixer: PAN, DRY and the sends, and edits reaching a note as it sounds. A steady WAVSYNTH
     * note (no envelope) on track 1, quiet enough that nothing reaches the ceiling */
    {
        player_stop(); frames(PLAT_HALF * 8);
        prj.vol_main = 0xFF; prj.vol_cho = prj.vol_del = prj.vol_rev = 0xFF; prj.vol_track[0] = 0xFF;
        double ml, mr, md; int32_t mpk;
#define MEAS(ms) do { double l2 = 0, r2 = 0; long n = 0; int32_t p1 = 0, p2 = 0; md = 0; mpk = 0;            \
            for (int f_ = 0; f_ < PLAT_RATE * (ms) / 1000; f_ += PLAT_HALF) {                                  \
                app_audio(buf, PLAT_HALF); now_ms += 6;                                                        \
                for (int i_ = 0; i_ < PLAT_HALF; i_++) { int32_t l_ = buf[2*i_], r_ = buf[2*i_+1];             \
                    l2 += (double)l_ * l_; r2 += (double)r_ * r_; n++;                                         \
                    int32_t d2 = l_ - 2 * p1 + p2; p2 = p1; p1 = l_; if (abs(d2) > md) md = abs(d2);           \
                    if (abs(l_) > mpk) mpk = abs(l_); } }                                                      \
            ml = sqrt(l2 / n); mr = sqrt(r2 / n); } while (0)
        model_inst_default(&prj.insts[5], IT_WAVSYNTH);
        f8_inst_t *mi = &prj.insts[5];
        mi->mod[0].dest = MD_OFF;
        /* PAN: 00 all left, 80 even, FF all right, 40 the right at half (it went negative past the middle) */
        static const uint8_t PANS[4] = { 0x00, 0x40, 0x80, 0xFF };
        double pl_[4], pr_[4];
        for (int k = 0; k < 4; k++) {
            mi->pan = PANS[k];
            snd_note_on(0, mi, 5, 57, 30); MEAS(60); MEAS(200);
            pl_[k] = ml; pr_[k] = mr;
            snd_kill(0); MEAS(60);
        }
        CHECK(pl_[0] > 1000 && pr_[0] < 10, "PAN 00: L %.0f R %.0f, not all left", pl_[0], pr_[0]);
        CHECK(pl_[3] < 10 && pr_[3] > 1000, "PAN FF: L %.0f R %.0f, not all right", pl_[3], pr_[3]);
        CHECK(fabs(pl_[2] - pr_[2]) < pl_[2] * 0.02, "PAN 80: L %.0f R %.0f, not even", pl_[2], pr_[2]);
        CHECK(fabs(pr_[1] * 2 - pl_[1]) < pl_[1] * 0.05, "PAN 40: L %.0f R %.0f, the right not at half", pl_[1], pr_[1]);
        mi->pan = 0x80;
        /* the sends are taken before DRY: DRY 00 and a send is the effect alone (it was silent). The ruler for
         * the chorus's smoothness is the note at DRY FF -- the level a send at FF hears (DRY's default C0 is 2.5 dB
         * under it, so a chorus that only passed the edges through as they are read 1.33x "sharper") */
        mi->dry = 0xFF;
        snd_note_on(0, mi, 5, 57, 30); MEAS(60); MEAS(300);
        const double dry_d2 = md;
        snd_kill(0); MEAS(1500);
        for (int e = 0; e < 3; e++) {
            mi->dry = 0; mi->cho = e == 0 ? 0xFF : 0; mi->del = e == 1 ? 0xFF : 0; mi->rev = e == 2 ? 0xFF : 0;
            snd_note_on(0, mi, 5, 57, 30); MEAS(400);
            if (e != 1)                 /* (the delay answers a beat later: its echo is checked after the note) */
                CHECK(ml > 500 && mr > 500, "DRY 00, send %d at FF: silent (L %.0f R %.0f)", e, ml, mr);
            if (e == 0) CHECK(md < dry_d2 * 1.3, "the chorus clicks: its sharpest change %.0f, the note's own %.0f", md, dry_d2);
            snd_kill(0); MEAS(40);
            if (e == 1) { MEAS(700); CHECK(ml > 500, "the delay left no echo after the note (%.0f)", ml); }
            MEAS(3000);
        }
        /* the reverb: as loud on both sides for a held note, whatever its pitch (its sides had their own modes,
         * and a note leaned the tail up to 12 dB one way) */
        {
            double worst = 0;
            mi->dry = 0; mi->cho = mi->del = 0; mi->rev = 0xFF;
            for (int note = 48; note < 72; note += 2) {
                snd_note_on(0, mi, 5, note, 30); MEAS(300); MEAS(800);
                double db = 20 * log10(ml / mr);
                if (fabs(db) > worst) worst = fabs(db);
                snd_kill(0); MEAS(2500);
            }
            CHECK(worst < 1.0, "the reverb leans: %.2f dB at worst over two octaves", worst);
        }
        mi->dry = 0xC0; mi->rev = 0;
        /* an edit reaches the note sounding (player_inst_changed: the INST. page's): PAN, then LIM WRAP with AMP,
         * then a send turned up under a held note */
        snd_note_on(0, mi, 5, 57, 30); MEAS(200);
        const double r0 = mr;
        mi->pan = 0x00; player_inst_changed(5); MEAS(60); MEAS(100);
        CHECK(r0 > 1000 && mr < r0 * 0.01, "PAN turned under a held note: R %.0f, was %.0f", mr, r0);
        mi->pan = 0x80; player_inst_changed(5); MEAS(60); MEAS(100);
        /* (a sine, and the loudness: a pulse at full scale comes out of CLIP, WRAP and FOLD the same square) */
        mi->p[WP_SHAPE] = WS_SINE; player_inst_changed(5); MEAS(60); MEAS(100);
        const double rm0 = ml, sh0 = md;
        mi->lim = LIM_WRAP; mi->amp = 0xC0; player_inst_changed(5); MEAS(60); MEAS(100);
        const double rm1 = ml, sh1 = md;
        mi->lim = LIM_FOLD; player_inst_changed(5); MEAS(60); MEAS(100);
        const double sh2 = md;
        /* AMP + WRAP: louder or quieter than the plain sine, and wrapping jumps; FOLD bends where WRAP jumped */
        CHECK(fabs(rm1 - rm0) > rm0 * 0.05 && sh1 > sh0 * 2 && sh2 < sh1 / 2,
              "LIM / AMP under a held note did nothing (loudness %.0f -> WRAP %.0f; sharpest change %.0f, WRAP %.0f, "
              "FOLD %.0f)", rm0, rm1, sh0, sh1, sh2);
        mi->lim = LIM_CLIP; mi->p[WP_SHAPE] = WS_PULSE50;
        mi->amp = 0; mi->del = 0xFF; player_inst_changed(5); MEAS(300);
        snd_kill(0); MEAS(40); MEAS(700);
        CHECK(ml > 300, "DEL turned up under a held note: no echo (%.0f)", ml);
        mi->del = 0; MEAS(3000);
#undef MEAS
        prj.vol_cho = prj.vol_del = prj.vol_rev = 0xFF;
    }

    scales();
    snapshots();
    phrase_rotation();
    perf();
    rep_carry();
    chords();
    keys_chords();
    bank_chords();

    prj.vol_cho = prj.vol_del = 0;
    printf("player: %d + %d MIDI messages; %s\n", total, mo_n, fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
