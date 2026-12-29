/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* Two tracks built through the controls as a user does (SEQ, SEL, chain, phrase, keys, ENV): each gets its own
 * chain, phrase and instrument, and both play.   sh fw/tests/run_flow.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "app.h"
#include "seq/model.h"
#include "seq/player.h"
#include "snd/voice.h"
#include "snd/drum.h"
#include "fx/fx.h"

static uint32_t now_ms;
static uint16_t fb[240 * 240];
static plat_input_t next_in;
static const char *outdir = ".";
static int shot_n;

uint32_t plat_ms(void) { return now_ms; }
uint32_t plat_us(void) { return now_ms * 1000u; }
void plat_input(plat_input_t *in) { *in = next_in; memset(next_in.knob, 0, sizeof next_in.knob); }
uint32_t plat_notes(void) { return next_in.notes; }
void plat_led(int id, uint8_t level) { (void)id; (void)level; }
void plat_lcd_rows(int y, int h, const uint16_t *px) { memcpy(fb + y * 240, px, (size_t)h * 240 * 2); }
int plat_screen_lost(void) { return 0; }
void plat_cpu(plat_cpu_t *c, int reset) { memset(c, 0, sizeof *c); (void)reset; }
void plat_output(int mono, int db) { (void)mono; (void)db; }
void plat_usb_gain(int db) { (void)db; }
#include "fake_flash.h"
#include "store/save.h"
#include "store/settings.h"
#include "store/bank.h"
#include <stddef.h>
#include "ui/ui.h"
uint32_t plat_fw_end(void) { return 0x50000; }
int plat_sysex_send(const uint8_t *m, uint32_t n) { (void)m; (void)n; return 0; }
int plat_battery(void) { return -1; }
void plat_fault(const char *why) { fprintf(stderr, "FAULT: %s\n", why); exit(2); }

static int clicks;                      /* the pad clicks heard */
void plat_pad_click(uint8_t level) { clicks += level != 0; }

/* Bluetooth (plat.h), scripted: none of it until a test says so */
static struct { plat_bt_t s; int runs, boots, on, forgets, due; uint8_t keep[PLAT_BT_KEEP]; } fbt;
void plat_bt_boot(int on, const uint8_t kept[PLAT_BT_KEEP]) { fbt.boots++; fbt.on = on; memcpy(fbt.keep, kept, PLAT_BT_KEEP); }
int plat_bt_kept(uint8_t kept[PLAT_BT_KEEP])
{
    if (!fbt.due) return 0;
    fbt.due = 0;
    memcpy(kept, fbt.keep, PLAT_BT_KEEP);
    return 1;
}
void plat_bt_set(int on)
{
    fbt.on = on;
    if (fbt.s.state != PLAT_BT_NONE) fbt.s.state = !on ? PLAT_BT_OFF : fbt.runs ? PLAT_BT_VISIBLE : PLAT_BT_NEXT;
}
void plat_bt_forget(void) { fbt.forgets++; fbt.s.paired = 0; memset(fbt.keep + 8, 0, 28); fbt.due = fbt.s.state != PLAT_BT_NONE; }
void plat_bt(plat_bt_t *s) { *s = fbt.s; }

static int16_t audio[PLAT_HALF * 2];
static void run(int ms)
{
    for (int i = 0; i < ms; i += 6) {
        app_audio(audio, PLAT_HALF);
        now_ms += 6;
        app_poll();
    }
}
static void shot(const char *name)
{
    char path[256];
    snprintf(path, sizeof path, "%s/%02d-%s.ppm", outdir, shot_n++, name);
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6\n240 240\n255\n");
    for (int i = 0; i < 240 * 240; i++) {
        uint16_t p = fb[i];
        unsigned char rgb[3] = { (unsigned char)((p >> 11) << 3), (unsigned char)(((p >> 5) & 63) << 2), (unsigned char)((p & 31) << 3) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}
static void press(int b) { next_in.buttons |= 1u << b; run(30); }
static void release(int b) { next_in.buttons &= ~(1u << b); run(30); }
static void tap(int b) { press(b); release(b); run(120); }
static void turn(int k, int n) { next_in.knob[k] = (int16_t)n; run(30); }
static void khold(int n) { next_in.notes |= 1u << n; run(60); }
static void krel(int n) { next_in.notes &= ~(1u << n); run(60); }
enum { P_LEFT = 7, P_UP = 10, P_DOWN = 9, P_RIGHT = 11, P_OPTION = 13, P_SHIFT = 14, P_EDIT = 15, P_PLAY = 16 };   /* (F-5, 12: a note) */
static int key_note_of_test(int n) { return 53 + n; }   /* (OCT 3) */
static void key(int n) { next_in.notes |= 1u << n; run(60); next_in.notes &= ~(1u << n); run(60); }


#include "snd/voice.h"
#include "boot_blank.h"
static void dump(const char *what)
{
    player_view_t v; player_view(&v);
    printf("%-34s", what);
    for (int t = 0; t < 2; t++) {
        int c = prj.song[0][t], ph = c == F8_NONE ? -1 : prj.chains[c].phrase[0];
        int in = -1;
        for (int k = 0; ph >= 0 && k < 16 && in < 0; k++) if (prj.phrases[ph].s[k].inst != F8_NONE) in = prj.phrases[ph].s[k].inst;
        printf(" | T%d chain %02X phrase %02X inst %02X %-8s step %2d", t + 1, c, ph & 0xFF, in & 0xFF,
               in >= 0 && in < 128 ? f8_inst_type_name(prj.insts[in].type) : "-", v.step[t]);
    }
    printf("\n");
}
int main(void)
{
    ff_reset(0xFF);                     /* (an empty flash: app_init loads nothing) */
    boot_blank(); run(SPLASH_MS + 50);   /* (the splash: a press would only close it) */
    int fails = 0;
#define WANT(c, ...) do { if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
    /* REC off on a phrase that names no instrument: the one the note would be written with (the last written: 00, a
     * fresh session's), not the one the track names elsewhere (10) -- two SAMPLERs, two sounds */
    {
        static f8_project_t keep;
        keep = prj;
        model_inst_default(&prj.insts[0], IT_SAMPLER);
        model_inst_default(&prj.insts[0x10], IT_SAMPLER);
        prj.insts[0].p[SP_SAMPLE] = 0; prj.insts[0x10].p[SP_SAMPLE] = 2;
        prj.song[0][0] = 0x70; prj.song[1][0] = 0x71;
        prj.chains[0x70].phrase[0] = 0x70; prj.chains[0x71].phrase[0] = 0x71;
        prj.phrases[0x71].s[0].note = 60; prj.phrases[0x71].s[0].inst = 0x10;
        tap(B_EDIT);
        WANT(ui_view() == 2, "REC off, no instrument named: not in PHRASE (view %d)", ui_view());
        int got[2][2];
        for (int on = 0; on < 2; on++) {
            if (!on) { press(B_REC); run(600); release(B_REC); }
            khold(0);
            int v = snd_active(0) ? 0 : SND_KEYS;       /* (whichever voice it is on) */
            got[on][0] = snd_inst(v); got[on][1] = snd_note(v);
            krel(0);
            if (!on) { press(B_REC); run(600); release(B_REC); }
            run(3000);                                  /* (its tail over) */
        }
        WANT(prj.phrases[0x70].s[0].inst == 0, "REC on, no instrument named: wrote %02X, want 00", prj.phrases[0x70].s[0].inst);
        WANT(got[0][0] == got[1][0] && got[0][1] == got[1][1], "no instrument named: REC off plays inst %02X note %d, REC on inst %02X note %d",
             got[0][0], got[0][1], got[1][0], got[1][1]);
        tap(B_SEQ);
        prj = keep;
    }
    /* track 1: SEL (chain), ARP (chain view), SEL (phrase), EDIT (phrase view), four notes */
    tap(B_SEL); tap(B_ARP); tap(B_SEL); tap(B_EDIT);
    key(0); key(4); key(13); key(14);           /* four notes written on instrument 00 (a new song's INIT): keys the pad does not own */
    tap(B_SEQ);
    /* track 2: one slot right, the same, then make its instrument a SAMPLER (drums) */
    turn(K_ALG, 1);
    tap(B_SEL); tap(B_ARP); tap(B_SEL); tap(B_EDIT);
    key(0); key(2); key(5);
    dump("after writing both phrases:");
    tap(B_ENV); turn(K_SELECT, -20); turn(K_SELECT, 1); turn(K_K1, 2);    /* (the top is INST now) TYPE: WAVSYNTH -> SAMPLER */
    dump("after track 2's inst -> SAMPLER:");
    tap(B_SEQ);
    press(B_PLAY); release(B_PLAY); run(800);
    dump("playing the song:");
    int c0 = prj.song[0][0], c1 = prj.song[0][1];
    WANT(c0 != F8_NONE && c1 != F8_NONE && c0 != c1, "the tracks share chain %02X", c0);
    int p0 = prj.chains[c0].phrase[0], p1 = prj.chains[c1].phrase[0];
    WANT(p0 != F8_NONE && p1 != F8_NONE && p0 != p1, "the tracks share phrase %02X", p0);
    /* no instrument is made for a note: both tracks' notes take the one there is (00), as the M8's; track 2's TYPE
     * change is 00's, so both play the SAMPLER (a track's own is made on purpose: SEL SEL, or ENV then TYPE) */
    int i0 = model_track_inst(0), i1 = model_track_inst(1);
    int made = 0; for (int i = 0; i < F8_INSTS; i++) made += prj.insts[i].type != IT_NONE;
    WANT(i0 == 0 && i1 == 0 && made == 1, "notes made instruments: tracks on %02X and %02X, %d instruments", i0, i1, made);
    WANT(prj.insts[0].type == IT_SAMPLER, "instrument 00 is %s, not the SAMPLER track 2 made it", f8_inst_type_name(prj.insts[0].type));
    player_view_t v; player_view(&v);
    WANT(v.mode == PM_SONG && v.step[0] > 0 && v.step[1] > 0, "not both tracks play (steps %d %d)", v.step[0], v.step[1]);
    /* SEL SEL in the song view: the last chain (reuse on purpose) */
    turn(K_ALG, 1);
    tap(B_SEL); next_in.buttons |= 1u << B_SEL; run(30); next_in.buttons &= ~(1u << B_SEL); run(30);
    WANT(prj.song[0][2] == c1, "SEL SEL put chain %02X, not the last (%02X)", prj.song[0][2], c1);
    /* all eight: tracks 3-8 built the same way (track 3's SEL SEL cell cleared first), the song played: eight
     * chains and eight phrases, each track on its own and playing -- on the one instrument (none made) */
    tap(B_PLAY); run(100);
    turn(K_ALG, -20);
    turn(K_ALG, 2);
    tap(B_REC);                         /* (clear the cell SEL SEL filled) */
    for (int t = 2; t < F8_TRACKS; t++) {
        run(500);                       /* (no double taps between tracks) */
        tap(B_SEL); tap(B_ARP); tap(B_SEL); tap(B_EDIT);
        static const int nk[8][2] = { { 0, 1 }, { 2, 3 }, { 4, 5 }, { 6, 8 }, { 17, 18 }, { 19, 20 }, { 21, 22 },
                                      { 23, 24 } };   /* key pairs the pad does not own: 7, 9 to 11, 13 to 16 are
                                                         its arrows and its cluster (12: a note) */
        key(nk[t][0]); key(nk[t][1]);
        tap(B_SEQ);
        turn(K_ALG, 1);
    }
    press(B_PLAY); release(B_PLAY); run(800);
    player_view(&v);
    for (int a = 0; a < F8_TRACKS; a++) {
        int ca = prj.song[0][a], pa = ca == F8_NONE ? F8_NONE : prj.chains[ca].phrase[0], ia = model_track_inst(a);
        WANT(ca != F8_NONE && pa != F8_NONE && ia >= 0, "track %d: chain %02X phrase %02X inst %02X", a + 1, ca, pa, ia & 0xFF);
        WANT(v.step[a] > 0, "track %d does not play (step %d)", a + 1, v.step[a]);
        for (int b = 0; b < a; b++) {
            WANT(prj.song[0][b] != ca, "tracks %d and %d share chain %02X", b + 1, a + 1, ca);
            WANT(prj.chains[prj.song[0][b]].phrase[0] != pa, "tracks %d and %d share phrase %02X", b + 1, a + 1, pa);
        }
    }
    {   int made = 0; for (int i = 0; i < F8_INSTS; i++) made += prj.insts[i].type != IT_NONE;
        WANT(made == 1, "eight tracks' notes made instruments: %d exist, want the one (00)", made); }
    printf("eight tracks:");
    for (int a = 0; a < F8_TRACKS; a++)
        printf(" %d:%02X/%02X/%02X", a + 1, prj.song[0][a], prj.chains[prj.song[0][a]].phrase[0], model_track_inst(a));
    printf("  (chain/phrase/instrument)\n");

    /* as reported: K1 (not SEL) fills the cells, ENV before any note. Track 1 an FMSYNTH, track 2's new phrase:
     * ENV must open a free instrument (cursor on TYPE), not track 1's, and K1 must not reuse track 1's chain or
     * phrase */
    tap(B_PLAY); run(100);
    boot_blank(); run(SPLASH_MS + 600);
    tap(B_SEQ); turn(K_ALG, -20); turn(K_SELECT, -20);
    turn(K_K1, 1);                      /* chain */
    tap(B_ARP); turn(K_K1, 1);          /* phrase */
    tap(B_EDIT); tap(B_ENV);
    turn(K_SELECT, -20); turn(K_SELECT, 1);            /* (the top is INST now: one down, TYPE) */
    turn(K_K1, -10); turn(K_K1, IT_FMSYNTH);    /* TYPE: down to NONE, up to FMSYNTH */
    tap(B_EDIT); key(0); key(13);
    tap(B_SEQ); turn(K_ALG, 1);
    turn(K_K1, 1);
    tap(B_ARP); turn(K_K1, 1);
    tap(B_EDIT); tap(B_ENV);
    turn(K_SELECT, -20); turn(K_SELECT, 1);            /* (the top is INST now: one down, TYPE) */
    turn(K_K1, IT_SAMPLER);             /* from NONE (a free one), at TYPE */
    tap(B_EDIT); key(0); key(2);
    c0 = prj.song[0][0]; c1 = prj.song[0][1];
    WANT(c0 != F8_NONE && c1 != F8_NONE && c0 != c1, "K1: the tracks share chain %02X", c0);
    p0 = c0 == F8_NONE ? F8_NONE : prj.chains[c0].phrase[0];
    p1 = c1 == F8_NONE ? F8_NONE : prj.chains[c1].phrase[0];
    WANT(p0 != F8_NONE && p1 != F8_NONE && p0 != p1, "K1: the tracks share phrase %02X", p0);
    i0 = model_track_inst(0); i1 = model_track_inst(1);
    WANT(i0 >= 0 && i1 >= 0 && i0 != i1, "ENV first: the tracks share instrument %02X", i0);
    WANT(i0 >= 0 && prj.insts[i0].type == IT_FMSYNTH, "ENV first: track 1's instrument became %s",
         i0 < 0 ? "-" : f8_inst_type_name(prj.insts[i0].type));
    WANT(i1 >= 0 && prj.insts[i1].type == IT_SAMPLER, "ENV first: track 2's instrument is %s",
         i1 < 0 ? "-" : f8_inst_type_name(prj.insts[i1].type));
    /* a rest typed: key, the rest key (the last white: the step cleared, skipped), key */
    p1 = prj.chains[prj.song[0][1]].phrase[0];
    for (int r = 0; r < 3; r++) prj.phrases[p1].s[r].note = 60;
    turn(K_SELECT, -20);
    key(0); key(26); key(4);
    WANT(prj.phrases[p1].s[0].note == 53 && prj.phrases[p1].s[1].note == F8_NONE && prj.phrases[p1].s[2].note == 57,
         "key REST key: %02X %02X %02X", prj.phrases[p1].s[0].note, prj.phrases[p1].s[1].note, prj.phrases[p1].s[2].note);
    /* the field cursor is a row/column one: PROJECT, TRACK 1, right (TRACK 5), down (TRACK 6), down to CHORUS (a
     * shorter row: the left) and up: the field above CHORUS (TRACK 4), not the one it came from */
    tap(B_GLO); turn(K_SELECT, -30);
    for (int i = 0; i < 7; i++) turn(K_SELECT, 1);      /* NAME (row 2), down seven rows (CPU TEST moved to the
                                                    * settings' page): TRACK 1 (row 10) */
    turn(K_ALG, 1); turn(K_SELECT, 1);
    uint8_t v6 = prj.vol_track[5], v1 = prj.vol_track[1];
    turn(K_K1, -1);
    WANT(prj.vol_track[5] == (uint8_t)(v6 - 1) && prj.vol_track[1] == v1, "right then down: not TRACK 6 (T2 %02X T6 %02X)",
         prj.vol_track[1], prj.vol_track[5]);
    turn(K_SELECT, 3); turn(K_SELECT, -1);              /* TRACK 7, TRACK 8, CHORUS (col 0); up: TRACK 4, above it */
    uint8_t v4 = prj.vol_track[3];
    turn(K_K1, -1);
    WANT(prj.vol_track[3] == (uint8_t)(v4 - 1), "down to CHORUS and up: not TRACK 4, above it (%02X)", prj.vol_track[3]);
    /* the same with the arrow keys (outside the phrase view): up to NAME, D-5 down eight, E-5 right, D-5 down:
     * TRACK 6; C-5 left: TRACK 2 */
    for (int i = 0; i < 12; i++) key(P_UP);              /* D#-5: up to NAME */
    for (int i = 0; i < 7; i++) key(P_DOWN);
    key(P_RIGHT); key(P_DOWN);
    v6 = prj.vol_track[5];
    turn(K_K1, -1);
    WANT(prj.vol_track[5] == (uint8_t)(v6 - 1), "arrows: not TRACK 6 (%02X)", prj.vol_track[5]);
    key(P_LEFT);
    v1 = prj.vol_track[1];
    turn(K_K1, -1);
    WANT(prj.vol_track[1] == (uint8_t)(v1 - 1), "arrow left: not TRACK 2 (%02X)", prj.vol_track[1]);
    /* the scale page: down to REVERB's row, right to the SCALE field, SEL opens it; PRESETS is the track (the
     * scale is the page's own field), the pad's OPTION + arrows walk the sixteen wrapping; HOME comes back */
    for (int i = 0; i < 15; i++) turn(K_SELECT, 1);
    turn(K_ALG, 1);
    run(400); tap(B_SEL);
    WANT(ui_view() == 14, "SEL on the SCALE field: view %d, not the scale page (14)", ui_view());
    shot("scale");
    uint8_t sc = prj.scale;
    int trk0 = ui_track();
    turn(K_PRESETS, -200);
    WANT(ui_track() == 0, "PRESETS past the start: track %d, want 0", ui_track());
    turn(K_PRESETS, 1);
    WANT(ui_track() == 1, "PRESETS: track %d, not 1", ui_track());
    WANT(prj.scale == sc, "PRESETS touched the scale: %d, not %d", prj.scale, sc);
    turn(K_PRESETS, -1);
    WANT(ui_track() == 0, "PRESETS back: track %d, not 0", ui_track());
    turn(K_PRESETS, trk0);                /* (the track as it was) */
    khold(P_OPTION); key(P_LEFT); key(P_RIGHT); krel(P_OPTION);
    WANT(prj.scale == sc, "OPTION + left, right: %d, not %d (wrapping the sixteen)", prj.scale, sc);
    tap(B_HOME);
    WANT(ui_view() == 7, "HOME from the scale page: view %d, not PROJECT (7)", ui_view());
    /* the M8 pad: SHIFT + up from SONG is PROJECT; arrows to TRACK 1; EDIT + left -1, EDIT + down -16;
     * SHIFT + down: SONG, SHIFT + right twice: PHRASE */
    tap(B_SEQ);
    khold(P_SHIFT); key(P_UP); krel(P_SHIFT);
    for (int i = 0; i < 12; i++) key(P_UP);
    for (int i = 0; i < 7; i++) key(P_DOWN);
    prj.vol_track[0] = 0x80;
    khold(P_EDIT); key(P_LEFT); key(P_DOWN); krel(P_EDIT);
    WANT(prj.vol_track[0] == 0x80 - 1 - 16, "EDIT + arrows: TRACK 1 %02X, not 6F", prj.vol_track[0]);
    /* EDIT + the knobs, as EDIT + the arrows: ALG the small step, SELECT the big one -- and the cursor stays */
    khold(P_EDIT); turn(K_ALG, -2); turn(K_SELECT, 1); krel(P_EDIT);
    WANT(prj.vol_track[0] == 0x6F - 2 + 16, "EDIT + ALG -2, EDIT + SELECT +1: TRACK 1 %02X, not 7D", prj.vol_track[0]);
    turn(K_K1, 1);
    WANT(prj.vol_track[0] == 0x7E, "after EDIT + the knobs the cursor moved: K1 did not turn TRACK 1 (%02X)", prj.vol_track[0]);
    khold(P_SHIFT); key(P_DOWN); key(P_RIGHT); key(P_RIGHT); krel(P_SHIFT);
    /* in the phrase view: notes (key 0 writes); OCT- + OCT+: the pad (D-5 moves down, key 0 does not write);
     * again: notes */
    int pp = prj.song[0][1] == F8_NONE ? F8_NONE : prj.chains[prj.song[0][1]].phrase[0];   /* (the cursor: track 2, row 0) */
    WANT(pp != F8_NONE, "SHIFT + arrows did not reach a phrase");
    if (pp != F8_NONE) {
        for (int r = 0; r < 16; r++) prj.phrases[pp].s[r].note = F8_NONE;
        /* The pad is on here as in every view. The keys it does not own still write notes; its own keys move the
         * cursor instead of writing. Writing a note walks the cursor down a row, so the rows below read as the row
         * the cursor reached. */
        turn(K_SELECT, -20);
        key(0);
        WANT(prj.phrases[pp].s[0].note < F8_NOTE_OFF, "phrase view, pad on: a plain key wrote no note");
        key(P_DOWN); key(0);
        WANT(prj.phrases[pp].s[2].note < F8_NOTE_OFF && prj.phrases[pp].s[1].note == F8_NONE,
             "the pad's DOWN did not move the cursor (row 1 %02X, row 2 %02X)",
             prj.phrases[pp].s[1].note, prj.phrases[pp].s[2].note);
        int had = 0, now = 0;
        for (int r = 0; r < 16; r++) if (prj.phrases[pp].s[r].note < F8_NOTE_OFF) had++;
        key(P_LEFT); key(P_UP); key(P_DOWN); key(P_RIGHT);            /* the four arrows: none writes */
        for (int r = 0; r < 16; r++) if (prj.phrases[pp].s[r].note < F8_NOTE_OFF) now++;
        WANT(now == had, "a pad key wrote a note in the phrase view (%d notes, was %d)", now, had);
        {   /* WIDE: the arrows left (LEFT 2, DOWN 4, UP 5, RIGHT 6), OPTION 20, SHIFT 21, EDIT 22, PLAY 23: none writes, and the
             * default's pad keys are notes again; the drums' sixteen keys avoid it */
            settings.pad_layout = 1;
            int w0 = 0, w1 = 0;
            for (int r = 0; r < 16; r++) if (prj.phrases[pp].s[r].note < F8_NOTE_OFF) w0++;
            key(4); key(5); key(6); key(2);   /* (the arrows, each pair back where it was; the cluster on 20-23 taps SEL, PLAY: left out) */
            for (int r = 0; r < 16; r++) if (prj.phrases[pp].s[r].note < F8_NOTE_OFF) w1++;
            WANT(w1 == w0, "WIDE: a pad key wrote a note (%d notes, was %d)", w1, w0);
            int seen[16] = { 0 }, ok = 1;
            for (int n = 0; n < 27; n++) {
                int d = ui_key16(n);
                if (d >= 0 && d < 16) seen[d]++;
                if (d >= 0 && (n == 2 || n == 4 || n == 5 || n == 6 || (n >= 20 && n <= 23))) ok = 0;
            }
            for (int d = 0; d < 16; d++) if (seen[d] != 1) ok = 0;
            WANT(ok, "WIDE: the instrument keys are not sixteen free keys (pad mode)");
            settings.pad_layout = 0;
            /* a layout changed under a held key (EDIT held, K1 on PAD LAYOUT): the key is let go as what it was, so
             * EDIT is not left held -- the arrow after it only moves */
            khold(P_EDIT); settings.pad_layout = 1; krel(P_EDIT); settings.pad_layout = 0;
            f8_phrase_t keep = prj.phrases[pp];       /* (EDIT's tap as SEL may have written the cell: the arrow's test starts here) */
            key(P_DOWN);
            WANT(!memcmp(&keep, &prj.phrases[pp], sizeof keep), "EDIT left held after PAD LAYOUT changed under it: DOWN edited the cell");
            key(P_UP);
        }
        uint8_t fwas = prj.phrases[pp].s[3].note;                    /* the cursor's row after the arrows' up, down */
        key(12);                                                     /* F-5: freed -- a plain key again, it writes */
        WANT(prj.phrases[pp].s[3].note < F8_NOTE_OFF && prj.phrases[pp].s[3].note != fwas,
             "F-5 with the pad on wrote nothing (or the same note): %02X, was %02X",
             prj.phrases[pp].s[3].note, fwas);
        turn(K_SELECT, -20); key(0);                      /* the rest key clears a step with the pad on too (it used
                                                             to be a notes-mode key only) */
        turn(K_SELECT, -20); key(26);
        WANT(prj.phrases[pp].s[0].note == F8_NONE, "the rest key did not clear the step with the pad on (%02X)",
             prj.phrases[pp].s[0].note);
        /* The keys as notes in the phrase view: C-5 writes. Out of the phrase (SEQ) the pad comes back on, and
         * stays on back in the phrase (2026-12-01: notes are for writing a phrase; elsewhere the keys move about) */
        press(B_OCTM); press(B_OCTP); release(B_OCTP); release(B_OCTM);
        for (int r = 0; r < 16; r++) prj.phrases[pp].s[r].note = F8_NONE;
        turn(K_SELECT, -20); key(P_LEFT);
        now = 0; for (int r = 0; r < 16; r++) if (prj.phrases[pp].s[r].note < F8_NOTE_OFF) now++;
        WANT(now == 1, "the keys as notes: C-5 wrote no note (%d notes, want 1)", now);
        tap(B_SEQ); tap(B_EDIT);
        for (int r = 0; r < 16; r++) prj.phrases[pp].s[r].note = F8_NONE;
        turn(K_SELECT, -20); key(P_LEFT);
        now = 0; for (int r = 0; r < 16; r++) if (prj.phrases[pp].s[r].note < F8_NOTE_OFF) now++;
        WANT(now == 0, "out of the phrase and back: the pad not back on (%d notes, want 0)", now);
        /* the switch's third stop, KEYS: CHORD, only where a chord sounds (MIDI OUT, HYPERSYN): this instrument
         * cannot, so the stop is skipped -- notes, then the pad again */
        press(B_OCTM); press(B_OCTP); release(B_OCTP); release(B_OCTM);
        press(B_OCTM); press(B_OCTP); release(B_OCTP); release(B_OCTM);
        for (int r = 0; r < 16; r++) prj.phrases[pp].s[r].note = F8_NONE;
        turn(K_SELECT, -20); key(P_LEFT);
        now = 0; for (int r = 0; r < 16; r++) if (prj.phrases[pp].s[r].note < F8_NOTE_OFF) now++;
        WANT(now == 0, "the pad came back on but C-5 wrote a note anyway (%d)", now);

        /* The FX command help. The encoders move its cursor -- SELECT the rows, ALGORITHM the columns, as on
         *  every field page -- and SEL, EDIT and SHIFT + LEFT all take the highlighted command and go back to the
         *  page it covered. A turn of any other knob does nothing: the help covers the page, and a turn that fell
         *  through used to edit the field hidden under it. */
        uint8_t *cell = &prj.phrases[pp].s[0].fx[0].cmd;
        turn(K_SELECT, -20);                            /* row 0: writing a note above walked the cursor down */
        turn(K_ALG, -20); turn(K_ALG, 3);               /* column 0, then the first FX column */
        tap(B_OPTION);
        WANT(ui_fx_help_open(), "OPTION on an FX column did not open the command help");
        int base = ui_fx_help_cmd();
        tap(B_SEL);
        WANT(!ui_fx_help_open(), "SEL left the command help up");
        WANT(*cell == base, "SEL wrote %02X, not the highlighted %d", *cell, base);
        tap(B_OPTION);
        WANT(ui_fx_help_cmd() == base,
             "the help did not open on the row's own command (%d, the row holds %02X)", ui_fx_help_cmd(), *cell);
        turn(K_ALG, 4);
        int c1 = ui_fx_help_cmd();
        WANT(c1 != base, "ALGORITHM did not move the cursor (still %d)", c1);
        turn(K_SELECT, 2);
        int c2 = ui_fx_help_cmd();
        WANT(c2 != c1, "SELECT did not move the cursor (still %d)", c2);
        int tempo_before = prj.tempo;
        turn(K_K1, 9); turn(K_K4, 3);
        WANT(ui_fx_help_cmd() == c2, "a knob moved the help's cursor through (%d, was %d)", ui_fx_help_cmd(), c2);
        WANT(*cell == base, "a knob fell through the help and wrote the cell (%02X, was %02X)", *cell, base);
        WANT(prj.tempo == tempo_before, "K4 turned the tempo through the help (%d -> %d)", tempo_before, prj.tempo);
        tap(B_EDIT);
        WANT(!ui_fx_help_open() && *cell == c2, "EDIT did not take the command (open %d, cell %02X, want %d)",
             ui_fx_help_open(), *cell, c2);
        /* The pad's own arrows, and the help over them */
        tap(B_OPTION); turn(K_ALG, 2);
        int c4 = ui_fx_help_cmd();
        WANT(c4 != base, "ALGORITHM did not move the cursor a second time (still %d)", c4);
        key(P_RIGHT);
        WANT(ui_fx_help_cmd() != c4, "the pad's right arrow did not move the cursor (still %d)", ui_fx_help_cmd());
        int c5 = ui_fx_help_cmd();
        khold(P_SHIFT); key(P_LEFT); krel(P_SHIFT);
        WANT(!ui_fx_help_open() && *cell == c5,
             "SHIFT + LEFT did not take the command (open %d, cell %02X, want %d)", ui_fx_help_open(), *cell, c5);
        WANT(ui_view() == 2, "after the help: not the phrase view (view %d)", ui_view());
        /* The way in is the way out on the pad too: OPTION opens the help and OPTION again takes the command. And
         * entering with SHIFT + UP leaves it open once SHIFT comes off, so the arrows can be used at all. */
        key(P_OPTION);
        WANT(ui_fx_help_open(), "the pad's OPTION did not open the help");
        turn(K_ALG, 3);
        int c6 = ui_fx_help_cmd();
        WANT(c6 != base, "ALGORITHM did not move the pad-opened help (still %d)", c6);
        key(P_OPTION);
        WANT(!ui_fx_help_open() && *cell == c6,
             "the pad's OPTION did not take the command (open %d, cell %02X, want %d)",
             ui_fx_help_open(), *cell, c6);
        khold(P_SHIFT); key(P_UP); krel(P_SHIFT);
        WANT(ui_fx_help_open(), "SHIFT + UP did not open the help, or it closed when SHIFT came off");
        turn(K_SELECT, 1);
        int c7 = ui_fx_help_cmd();
        tap(B_SEL);
        WANT(!ui_fx_help_open() && *cell == c7, "SEL did not take what SHIFT + UP opened (open %d, cell %02X, want %d)",
             ui_fx_help_open(), *cell, c7);
        turn(K_ALG, 1);                                 /* and the page answers its own knobs again */
    }
    /* the pad has no HOME (the FM-1's own button): from SONG, HOME the button up to PROJECT (then the arrows and
     * EDIT + left edit TRACK 1 there) */
    tap(B_SEQ);
    tap(B_HOME);
    for (int i = 0; i < 12; i++) key(P_UP);
    for (int i = 0; i < 7; i++) key(P_DOWN);
    prj.vol_track[0] = 0x80;
    khold(P_EDIT); key(P_LEFT); krel(P_EDIT);
    WANT(prj.vol_track[0] == 0x7F, "pad HOME from SONG: not PROJECT (TRACK 1 %02X)", prj.vol_track[0]);
    /* the pad's OPTION + down: SONG's cell to its CHAIN, the chain's row to its PHRASE; OPTION + up: back up */
    tap(B_SEQ); turn(K_ALG, -20); turn(K_ALG, 1); turn(K_SELECT, -20);   /* (track 2, row 0: a chain) */
    khold(P_OPTION); key(P_DOWN); krel(P_OPTION);
    WANT(ui_view() == 1, "OPTION + down: not the cell's CHAIN (view %d)", ui_view());
    khold(P_OPTION); key(P_DOWN); krel(P_OPTION);
    WANT(ui_view() == 2, "OPTION + down: not the row's PHRASE (view %d)", ui_view());
    khold(P_OPTION); key(P_UP);
    krel(P_OPTION);
    WANT(ui_view() == 1, "OPTION + up: not back to CHAIN (view %d)", ui_view());
    khold(P_OPTION); key(P_UP); krel(P_OPTION);
    WANT(ui_view() == 0, "OPTION + up: not back to SONG (view %d)", ui_view());
    /* the pad's PLAY: as PLAY (in SONG: the song); SHIFT + PLAY: the song from the track's row */
    {
        key(P_PLAY); run(100);
        player_view_t v0; player_view(&v0);
        WANT(v0.mode == PM_SONG, "pad PLAY: not the song (mode %d)", v0.mode);
        key(P_PLAY); run(60);                        /* (stop) */
        khold(P_SHIFT); key(P_PLAY); krel(P_SHIFT); run(100);
        player_view(&v0);
        WANT(v0.mode == PM_SONG, "SHIFT + PLAY: not the song (mode %d)", v0.mode);
        key(P_PLAY); run(60);
        tap(B_EDIT); tap(B_SEQ);                  /* (the keys need no switching: notes write with the pad on) */
    }
    /* The pad's mute / solo / clear (the M8's, every view): OPTION then SHIFT mutes the cursor's track, OPTION +
     * PLAY solos, all three held clears; the other order (SHIFT then OPTION) is the selection mode's way in */
    {
        tap(B_SEQ); turn(K_SELECT, -20); turn(K_ALG, -8);   /* the song, row 0, track 0 */
        khold(P_OPTION); khold(P_SHIFT); krel(P_OPTION); krel(P_SHIFT);   /* (release OPTION first: the latch) */
        WANT(player_muted(0), "OPTION then SHIFT did not mute track 0");
        khold(P_OPTION); khold(P_PLAY); krel(P_OPTION); krel(P_PLAY);
        WANT(player_soloed(0), "OPTION + PLAY did not solo track 0");
        khold(P_OPTION); khold(P_SHIFT); key(P_PLAY); krel(P_SHIFT); krel(P_OPTION);
        WANT(!player_muted(0) && !player_soloed(0), "all three held cleared neither (mute %d, solo %d)",
             player_muted(0), player_soloed(0));
        khold(P_SHIFT); khold(P_OPTION); krel(P_OPTION); krel(P_SHIFT);
        WANT(!player_muted(0), "SHIFT then OPTION muted (it enters the selection mode, it does not mute)");
        tap(B_HOME);                                        /* leave the selection mode */
        WANT(!player_muted(1) && !player_soloed(1), "a stray mute or solo survived (track 1: %d, %d)",
             player_muted(1), player_soloed(1));
    }
    /* The rest key on the song page: the cursor's track's mute, and with the pad's SHIFT its solo */
    {
        tap(B_SEQ);
        WANT(ui_view() == 0, "not the song page (view %d)", ui_view());
        {   /* the rest key writes a rest: an empty (gray) chain in the cell, and the cursor down a row */
            int rests = 0, after = 0;
            uint8_t saved[sizeof prj.song];
            memcpy(saved, prj.song, sizeof saved);
            for (int r = 0; r < F8_SONG_ROWS; r++)
                if (prj.song[r][0] != F8_NONE && model_chain_silent(prj.song[r][0])) rests++;
            key(26);
            for (int r = 0; r < F8_SONG_ROWS; r++)
                if (prj.song[r][0] != F8_NONE && model_chain_silent(prj.song[r][0])) after++;
            WANT(after == rests + 1 && !player_muted(0), "the rest key did not insert a silent chain (%d -> %d)", rests, after);
            /* the rest chain's length: blank phrases, 4 with nothing beside it; as the longest beside it otherwise;
             * and the same chain every time */
            memset(prj.song, F8_NONE, sizeof prj.song);
            turn(K_SELECT, -300); turn(K_ALG, -20);
            key(26);
            int r1 = prj.song[0][0];
            WANT(r1 != F8_NONE && model_chain_len(r1) == 4 && model_chain_silent(r1) &&
                 model_phrase_empty(prj.chains[r1].phrase[0]),
                 "the lone rest chain: %02X, %d phrases (want 4 blank)", r1, r1 == F8_NONE ? 0 : model_chain_len(r1));
            key(26);
            WANT(prj.song[1][0] == r1, "the second rest was a new chain (%02X, not %02X)", prj.song[1][0], r1);
            turn(K_SELECT, -300); turn(K_ALG, -20); turn(K_ALG, 1);    /* track 1, row 0: beside a 6-phrase chain */
            { int cc = model_free_chain(), pp = model_free_phrase();
              for (int i = 0; i < 6; i++) prj.chains[cc].phrase[i] = (uint8_t)pp;
              prj.song[2][0] = (uint8_t)cc; prj.song[2][1] = F8_NONE; }
            turn(K_SELECT, 2); turn(K_ALG, -20); turn(K_ALG, 1);
            key(26);
            WANT(prj.song[2][1] != F8_NONE && model_chain_len(prj.song[2][1]) == 6,
                 "the rest beside a 6-phrase chain is %d phrases", prj.song[2][1] == F8_NONE ? 0 : model_chain_len(prj.song[2][1]));
            memcpy(prj.song, saved, sizeof saved);          /* (the song as it was, the cursor back at its top left) */
            turn(K_SELECT, -300); turn(K_ALG, -20);
        }
        khold(P_SHIFT); key(26); krel(P_SHIFT);
        WANT(player_soloed(0) && !player_muted(0), "SHIFT + the rest key did not solo track 0 (solo %d, mute %d)",
             player_soloed(0), player_muted(0));
        khold(P_SHIFT); key(26); krel(P_SHIFT);
        WANT(!player_soloed(0), "SHIFT + the rest key again did not end the solo");
        tap(B_ARP);                                  /* the chain page: the same, on the cursor's track */
        WANT(ui_view() == 1, "not the chain page (view %d)", ui_view());
        {   /* the rest key on the chain page: the row's phrase taken out, the cursor down a row (not a mute) */
            static uint8_t saved[sizeof prj.chains], mid[sizeof prj.chains];
            memcpy(saved, prj.chains, sizeof saved);
            for (int c = 0; c < F8_CHAINS; c++) prj.chains[c].phrase[0] = prj.chains[c].phrase[1] = 1;
            turn(K_SELECT, -20);
            memcpy(mid, prj.chains, sizeof mid);
            key(26);
            int changed_rows = 0;
            for (int c = 0; c < F8_CHAINS; c++) changed_rows += prj.chains[c].phrase[0] == F8_NONE;
            WANT(changed_rows == 1 && !player_muted(0),
                 "the rest key on the chain page: %d chains' row 0 taken out (want 1), muted %d", changed_rows, player_muted(0));
            memcpy(prj.chains, saved, sizeof saved);
            turn(K_SELECT, -20);
        }
        khold(P_SHIFT); key(26); krel(P_SHIFT);
        WANT(player_soloed(0), "SHIFT + the rest key on the chain page did not solo track 0");
        khold(P_SHIFT); key(26); krel(P_SHIFT);
        WANT(!player_muted(0) && !player_soloed(0), "the chain page's mute and solo did not clear (%d, %d)",
             player_muted(0), player_soloed(0));
        tap(B_SEQ);
    }
    /* The M8's clone: [SHIFT]+[OPTION, then EDIT] -- on the chain page the row's phrase (the M8's "selected
     * phrase" is the row's, from any column of it), on the song page the cell's chain */
    {
        int sr = -1, sc = -1;
        for (int r = 0; r < F8_SONG_ROWS && sr < 0; r++)
            for (int t = 0; t < F8_TRACKS; t++)
                if (prj.song[r][t] != F8_NONE && prj.chains[prj.song[r][t]].phrase[0] != F8_NONE)
                    { sr = r; sc = t; break; }
        WANT(sr >= 0, "no song cell with a chain that has a phrase to clone");
        if (sr >= 0) {
            tap(B_SEQ);
            turn(K_SELECT, -256); turn(K_ALG, -8);         /* the song's row 0, track 0 (clamped) */
            turn(K_SELECT, sr); turn(K_ALG, sc);           /* the found cell */
            int c0 = prj.song[sr][sc];
            khold(P_OPTION); key(P_DOWN); krel(P_OPTION);  /* the cell's chain, on the chain page */
            WANT(ui_view() == 1, "OPTION + down: not the chain page (view %d)", ui_view());
            turn(K_SELECT, -20); turn(K_ALG, -8);         /* the chain's row 0, the phrase column (clamped) */
            uint8_t n0 = F8_NONE;
            int p0 = prj.chains[c0].phrase[0];
            if (p0 != F8_NONE) n0 = prj.phrases[p0].s[0].note;
            khold(P_SHIFT); khold(P_OPTION); key(P_EDIT); krel(P_OPTION); krel(P_SHIFT);   /* the M8's clone */
            int p1 = prj.chains[c0].phrase[0];
            WANT(p1 != F8_NONE && p1 != p0, "chain page, phrase column: did not clone (was %02X, now %02X)",
                 p0, p1);
            key(P_RIGHT);                                  /* the row's TSP column, where it used to dead-end */
            khold(P_SHIFT); khold(P_OPTION); key(P_EDIT); krel(P_OPTION); krel(P_SHIFT);
            int p2 = prj.chains[c0].phrase[0];
            WANT(p2 != F8_NONE && p2 != p1, "chain page, TSP column: did not clone (was %02X, now %02X)",
                 p1, p2);
            /* the easy way: the way-in, released, then a quick EDIT -- holding all three is a mouthful */
            khold(P_SHIFT); khold(P_OPTION); krel(P_OPTION); krel(P_SHIFT); key(P_EDIT);
            int p3 = prj.chains[c0].phrase[0];
            WANT(p3 != F8_NONE && p3 != p2, "the way-in, released, then EDIT: did not clone (was %02X, now %02X)",
                 p2, p3);
            WANT(prj.phrases[p2].s[0].note == n0, "the clone's content drifted (note %02X, want %02X)",
                 prj.phrases[p2].s[0].note, n0);
            khold(P_OPTION); key(P_UP); krel(P_OPTION);    /* back to the song, the same cell */
            turn(K_SELECT, -256); turn(K_ALG, -8); turn(K_SELECT, sr); turn(K_ALG, sc);
            khold(P_SHIFT); khold(P_OPTION); key(P_EDIT); krel(P_OPTION); krel(P_SHIFT);
            int n1 = prj.song[sr][sc];
            WANT(n1 != F8_NONE && n1 != c0, "song page: did not clone the cell's chain (was %02X, now %02X)",
                 c0, n1);
        }
    }
    /* Live (no switch): track 2's phrase playing, a key lands on the step playing (or the next), not at the
     * cursor (row 0), and the cursor goes there; stopped, at the cursor */
    {
        tap(B_SEQ); turn(K_ALG, -20); turn(K_ALG, 1); turn(K_SELECT, -20);
        int lp = prj.chains[prj.song[0][1]].phrase[0];
        for (int r = 1; r < 16; r++) prj.phrases[lp].s[r].note = F8_NONE;
        tap(B_ARP); tap(B_EDIT); turn(K_SELECT, -20);
        turn(K_ALG, -8);                                 /* (the note column: in an FX column a note key writes nothing) */
        tap(B_PLAY); run(125 * 6 + 20);                  /* (a step is 125 ms at 120 BPM: into step 6) */
        player_view_t lv; player_view(&lv);
        int at = lv.step[1];
        key(5);
        int hit = -1, hits = 0;
        for (int r = 0; r < 16; r++) if (prj.phrases[lp].s[r].note == key_note_of_test(5)) { hit = r; hits++; }
        WANT(hits == 1 && hit >= at - 1 && hit <= at + 1 && hit != 0, "LIVE REC: the note on row %d (%d of them), playing step %d",
             hit, hits, at);
        tap(B_PLAY);                                     /* stopped: the key at the cursor */
        prj.phrases[lp].s[hit < 0 ? 1 : hit].note = F8_NONE;
        run(200);
        key(5);
        WANT(hit >= 0 && prj.phrases[lp].s[hit].note == key_note_of_test(5),
             "stopped: not at the cursor (left on row %d by the live note: %02X)", hit, hit < 0 ? 0 : prj.phrases[lp].s[hit].note);
        /* over OFFs (as the rest key leaves them): every key's note written, none left OFF where it went */
        for (int r = 0; r < 16; r++) prj.phrases[lp].s[r].note = F8_NOTE_OFF;
        tap(B_PLAY);
        int lost = 0;
        for (int k = 0; k < 24; k++) {
            run(37 + k * 11 % 50);
            player_view(&lv);
            int before = 0;
            for (int r = 0; r < 16; r++) before += prj.phrases[lp].s[r].note == key_note_of_test(k % 5);
            key(k % 5);
            int after = 0;
            for (int r = 0; r < 16; r++) after += prj.phrases[lp].s[r].note == key_note_of_test(k % 5);
            if (after <= before && after == 0) { lost++; printf("  live over OFF: key %d at step %d tick %d/%d: not written\n", k, lv.step[1], lv.tick_in_step[1], lv.step_ticks[1]); }
        }
        WANT(!lost, "LIVE REC over OFFs: %d notes not written", lost);
        printf("  over OFFs:");
        for (int r = 0; r < 16; r++) { char nm[4]; model_note_name(nm, prj.phrases[lp].s[r].note); printf(" %s", nm); }
        printf("\n");
        tap(B_PLAY);
    }
    /* a new track's chain from its top: track 1's chain at row 3, then track 3's new chain: SEL makes its phrase
     * on row 0 */
    tap(B_SEQ); turn(K_ALG, -20); turn(K_SELECT, -20);
    tap(B_ARP); turn(K_SELECT, 3);
    tap(B_SEQ); turn(K_ALG, 2);
    run(500); tap(B_SEL); tap(B_ARP); tap(B_SEL);
    int c3 = prj.song[0][2];
    WANT(c3 != F8_NONE && prj.chains[c3].phrase[0] != F8_NONE && prj.chains[c3].phrase[3] == F8_NONE,
         "the new chain's phrase not on row 0 (chain %02X)", c3);
    tap(B_EDIT);
    /* SAVE: the list; keys and the pad write nothing while it is open; SEL on an empty slot saves (the list closes,
     * the view unchanged by that SEL); a filled slot asks, HOME backs out with nothing written, SEL SEL writes; at
     * start-up the newest save loads */
    {
        static f8_project_t before;
        tap(B_PLAY); run(100);
        tap(B_EDIT);
        memcpy(&before, &prj, sizeof prj);
        tap(B_SAVE);
        key(0); key(5); key(26);
        WANT(!memcmp(&before, &prj, sizeof prj), "keys changed the project with the SAVE list open");
        tap(B_SEL); run(500);                            /* (its release comes after the list closed) */
        save_slot_t L[SAVE_SLOTS_ALL];
        save_scan(L);
        WANT(L[0].used, "SEL on the empty PROJECT_001 did not save");
        WANT(!memcmp(&before, &prj, sizeof prj), "the SEL that saved changed the project");
        WANT(ui_unsaved() == 0, "saved: the SAVE light still on (%u)", (unsigned)ui_unsaved());
        prj.tempo = 133;
        tap(B_SAVE); tap(B_SAVE);                       /* (PROJECT_001, the current: filled: asks) */
        uint32_t w0 = ff_writes;
        tap(B_HOME); tap(B_HOME);
        WANT(ff_writes == w0, "HOME wrote %u times", (unsigned)(ff_writes - w0));
        tap(B_SAVE); run(500); key(P_EDIT); run(500); key(P_EDIT); run(500);   /* (the pad's SEL, twice) */
        WANT(ff_writes > w0, "the pad's SEL twice on a filled slot did not write");
        prj.tempo = 77;
        boot_blank(); run(SPLASH_MS + 50);
        WANT(prj.tempo == 133 && save_current() == 0, "start-up: not the newest save (tempo %d, slot %d)", prj.tempo, save_current());
        /* SAVE held: LOAD. PROJECT_002 saved at 150; a change (unsaved); playing; SAVE held, up to PROJECT_001, SEL
         * (asks: unsaved), SEL: the player stops, PROJECT_001 (133) loads */
        prj.tempo = 150;
        tap(B_SAVE); key(P_DOWN); tap(B_SEL); run(300);
        save_scan(L);
        WANT(L[1].used && save_current() == 1, "PROJECT_002 not saved (current %d)", save_current());
        turn(K_K4, 1);                                   /* (151: a change not saved) */
        tap(B_SEQ); tap(B_PLAY); run(200);
        press(B_SAVE); run(700); release(B_SAVE);
        key(P_UP); tap(B_SEL);
        WANT(prj.tempo == 151, "SEL loaded without asking (changes not saved)");
        tap(B_SEL); run(400);
        player_view_t sv; player_view(&sv);
        WANT(prj.tempo == 133 && save_current() == 0 && ui_unsaved() == 0 && sv.mode == PM_STOP,
             "LOAD: tempo %d slot %d unsaved %u mode %d", prj.tempo, save_current(), (unsigned)ui_unsaved(), sv.mode);
        /* PREVIEW: PLAY in the LOAD list hears the highlighted project (PROJECT_002, 150) while the open one (PROJECT_001,
         * 133, edited to 134) is held in the flash; HOME brings it back, edits and all; with no edits nothing is held;
         * SEL on the one heard loads it, the hold let go */
        {
            player_view_t pw;
            turn(K_K4, 1);                               /* (134: not saved) */
            WANT(prj.tempo == 134 && ui_unsaved() > 0, "preview: the edit (tempo %d)", prj.tempo);
            press(B_SAVE); run(700); release(B_SAVE);    /* the LOAD list, on PROJECT_001 */
            key(P_DOWN);
            tap(B_PLAY); run(400);
            player_view(&pw);
            WANT(prj.tempo == 150 && save_hold_exists() && save_current() == 0 && pw.mode != PM_STOP,
                 "preview: tempo %d, held %d, open slot %d, mode %d (want 150, held, 0, playing)", prj.tempo, save_hold_exists(), save_current(), pw.mode);
            shot("load-preview");
            tap(B_PLAY); run(300);                       /* the one heard: stopped */
            player_view(&pw);
            WANT(pw.mode == PM_STOP && prj.tempo == 150, "preview: PLAY on the one heard did not stop it (mode %d)", pw.mode);
            tap(B_PLAY); run(300);
            player_view(&pw);
            WANT(pw.mode != PM_STOP, "preview: PLAY on the one heard did not start it again");
            tap(B_HOME); run(500);
            player_view(&pw);
            WANT(prj.tempo == 134 && ui_unsaved() > 0 && !save_hold_exists() && save_current() == 0 && pw.mode == PM_STOP,
                 "preview: HOME: tempo %d unsaved %u held %d slot %d mode %d (want 134, edits kept, none held, 0, stopped)",
                 prj.tempo, (unsigned)ui_unsaved(), save_hold_exists(), save_current(), pw.mode);
            /* no edits: nothing held, and the open song back from its slot */
            press(B_SAVE); run(700); release(B_SAVE);
            tap(B_SEL); tap(B_SEL); run(400);            /* (PROJECT_001 loaded: the edit lost, asked first) */
            WANT(prj.tempo == 133 && ui_unsaved() == 0, "preview: reload (tempo %d unsaved %u)", prj.tempo, (unsigned)ui_unsaved());
            press(B_SAVE); run(700); release(B_SAVE);
            key(P_DOWN); tap(B_PLAY); run(400);
            WANT(prj.tempo == 150 && !save_hold_exists(), "preview with no edits: tempo %d, held %d (want 150, none)", prj.tempo, save_hold_exists());
            tap(B_HOME); run(500);
            WANT(prj.tempo == 133 && ui_unsaved() == 0 && save_current() == 0, "preview with no edits: HOME: tempo %d unsaved %u slot %d",
                 prj.tempo, (unsigned)ui_unsaved(), save_current());
            /* SEL on the one heard: it loads (asking, with edits), the hold let go */
            turn(K_K4, 1);
            press(B_SAVE); run(700); release(B_SAVE);
            key(P_DOWN); tap(B_PLAY); run(400);
            WANT(save_hold_exists(), "preview: no hold with edits");
            tap(B_SEL); tap(B_SEL); run(500);
            player_view(&pw);
            WANT(prj.tempo == 150 && !save_hold_exists() && save_current() == 1 && ui_unsaved() == 0 && pw.mode == PM_STOP,
                 "preview: SEL: tempo %d held %d slot %d unsaved %u mode %d (want 150, none, 1, 0, stopped)", prj.tempo,
                 save_hold_exists(), save_current(), (unsigned)ui_unsaved(), pw.mode);
            /* an empty slot: nothing to hear */
            press(B_SAVE); run(700); release(B_SAVE);
            key(P_DOWN); key(P_DOWN); tap(B_PLAY); run(300);
            WANT(prj.tempo == 150 && !save_hold_exists(), "preview: an empty slot loaded (tempo %d)", prj.tempo);
            tap(B_HOME); run(300);
            press(B_SAVE); run(700); release(B_SAVE);    /* back on PROJECT_001, the way the rest expects it */
            key(P_UP); tap(B_SEL); run(400);
            WANT(prj.tempo == 133 && save_current() == 0, "preview: PROJECT_001 again (tempo %d slot %d)", prj.tempo, save_current());
        }
        /* REC in the list: asks; HOME keeps it; REC REC deletes (PROJECT_002) */
        tap(B_SAVE); key(P_DOWN);                        /* (from PROJECT_001, the current) */
        tap(B_REC); tap(B_HOME);
        save_scan(L);
        WANT(L[1].used, "REC then HOME deleted PROJECT_002");
        tap(B_REC); tap(B_REC);
        save_scan(L);
        WANT(!L[1].used && L[0].used, "REC REC: PROJECT_002 %d, PROJECT_001 %d", L[1].used, L[0].used);
        tap(B_HOME);
        WANT(prj.tempo == 133, "deleting a slot changed the project");
        tap(B_SAVE); run(100);                           /* (a short press: the SAVE list, not LOAD) */
        tap(B_HOME);
        WANT(prj.tempo == 133, "a short SAVE press did more than open the list");
        /* the instruments' library (ENV): SEL + SAVE saves the instrument shown in INST_001; a change; SEL + SAVE
         * held lists that type's saved ones, SEL loads INST_001 back into it: one instrument restored */
        static f8_inst_t ib[F8_INSTS];
        tap(B_SEQ); turn(K_ALG, -20); turn(K_SELECT, -20); tap(B_ARP); tap(B_EDIT); tap(B_ENV);
        press(B_SEL); press(B_SAVE); release(B_SAVE); release(B_SEL);
        tap(B_SEL); run(300);
        inst_slot_t IL[INST_SLOTS];
        inst_lib_scan(IL);
        WANT(IL[0].used && IL[0].type != IT_NONE, "SEL + SAVE in ENV: INST_001 not saved (%d %d)", IL[0].used, IL[0].type);
        memcpy(ib, prj.insts, sizeof ib);
        for (int i = 0; i < F8_INSTS; i++) prj.insts[i].cutoff ^= 0x55;
        press(B_SEL); press(B_SAVE); run(700); release(B_SAVE); release(B_SEL);
        {   /* a key (not one of the pad's) plays the highlighted saved instrument; nothing changes in the project */
            static f8_project_t before2;
            memcpy(&before2, &prj, sizeof prj);
            khold(0); run(60);
            WANT(snd_active(SND_KEYS), "the LOAD list's key did not sound");
            krel(0); run(100);
            WANT(!memcmp(&before2, &prj, sizeof prj), "a key in the LOAD list changed the project");
        }
        tap(B_SEL); run(300);
        int back = 0, other = 0;
        for (int i = 0; i < F8_INSTS; i++) {
            if (!memcmp(&prj.insts[i], &ib[i], sizeof ib[i])) { back++; if (ib[i].type != IL[0].type) other++; }
        }
        WANT(back == 1 && !other, "SEL + SAVE held, SEL: %d instruments restored (want 1 of type %d)", back, IL[0].type);
        WANT(prj.tempo == 133, "the instrument load changed the project's tempo");
    }
    /* SEL held: copies; REC held: clears and deletes; the pad's SHIFT + SEL as REC held (track 8, song row 5) */
    {
        tap(B_PLAY); run(50); player_stop(); run(50);
        int c = model_free_chain();
        int ph[3];
        for (int i = 0; i < 3; i++) {
            ph[i] = model_free_phrase();
            for (int st = 0; st < 16; st += 4) prj.phrases[ph[i]].s[st].note = (uint8_t)(40 + i * 5 + st);
            prj.chains[c].phrase[i] = (uint8_t)ph[i];   /* (now in a chain: the next one free is another) */
        }
        prj.chains[c].phrase[1] = (uint8_t)ph[0];        /* rows: A A B C, C made row 3 */
        prj.chains[c].phrase[3] = (uint8_t)ph[2];
        prj.chains[c].phrase[2] = (uint8_t)ph[1];
        prj.song[5][7] = (uint8_t)c;
        tap(B_SEQ); turn(K_ALG, 20); turn(K_SELECT, -40); turn(K_SELECT, 5);
        tap(B_ARP); turn(K_SELECT, 1);                   /* row 1 (A) */
        press(B_SEL); run(600); release(B_SEL);
        int q = prj.chains[c].phrase[1];
        WANT(q != ph[0] && q != F8_NONE && !memcmp(&prj.phrases[q], &prj.phrases[ph[0]], sizeof prj.phrases[q]),
             "SEL held in CHAIN: row 1 %02X, not a copy of %02X", q, ph[0]);
        WANT(prj.chains[c].phrase[0] == ph[0], "SEL held changed row 0");
        /* SONG: the chain copied with its phrases: rows A q B A -> A' q' B' A' (each a new number; A copied once) */
        prj.chains[c].phrase[3] = (uint8_t)ph[0];        /* rows: A q B A (A twice) */
        tap(B_SEQ);
        press(B_SEL); run(600);
        WANT(prj.song[5][7] != c, "SEL held: nothing happened while it was still held");
        release(B_SEL);
        int n = prj.song[5][7];
        WANT(n != c && n != F8_NONE, "SEL held in SONG: the cell %02X, not a new chain", n);
        WANT(n != c && !memcmp(prj.chains[n].phrase, prj.chains[c].phrase, F8_STEPS),
             "SEL held in SONG: the clone's phrases are not the chain's own (the M8's clone shares them)");
        /* the double tap, SHIFT + OPTION then EDIT EDIT: the deep clone, the plain one taken back */
        prj.song[5][7] = (uint8_t)c; model_chain_clear(n);   /* (the plain one put away) */
        run(700);
        khold(P_SHIFT); khold(P_OPTION); key(P_EDIT); key(P_EDIT); krel(P_OPTION); krel(P_SHIFT);
        n = prj.song[5][7];
        if (n != F8_NONE && n != c) {
            const uint8_t *r = prj.chains[n].phrase, *o = prj.chains[c].phrase;
            int ok = r[0] == r[3] && r[0] != r[1] && r[1] != r[2] && r[0] != r[2];
            for (int k = 0; k < 4; k++) ok &= r[k] != o[0] && r[k] != o[1] && r[k] != o[2] &&
                                              !memcmp(&prj.phrases[r[k]], &prj.phrases[o[k]], sizeof prj.phrases[0]);
            WANT(ok, "the chain's copy: %02X %02X %02X %02X from %02X %02X %02X %02X", r[0], r[1], r[2], r[3], o[0], o[1], o[2], o[3]);
            /* REC held in SONG: the copy deleted, its phrases emptied (numbers free) */
            int r0 = r[0];
            press(B_REC); run(600); release(B_REC);
            WANT(prj.song[5][7] == F8_NONE && model_chain_empty(n) && model_phrase_empty(r0),
                 "REC held in SONG: cell %02X, chain empty %d, its phrase empty %d", prj.song[5][7], model_chain_empty(n), model_phrase_empty(r0));
        }
        prj.song[5][7] = (uint8_t)c;
        /* CHAIN: REC held on row 1 (q, only there): deleted; on row 0 (A, also row 3): only out of the row */
        tap(B_ARP); turn(K_SELECT, -20); turn(K_SELECT, 1);
        press(B_REC); run(600); release(B_REC);
        WANT(prj.chains[c].phrase[1] == F8_NONE && model_phrase_empty(q), "REC held on q: row %02X, empty %d",
             prj.chains[c].phrase[1], model_phrase_empty(q));
        turn(K_SELECT, -1);
        press(B_REC); run(600); release(B_REC);
        WANT(prj.chains[c].phrase[0] == F8_NONE && !model_phrase_empty(ph[0]), "REC held on A (used twice): emptied it");
        /* PHRASE: REC held switches recording off and on (it empties nothing there); the pad's SHIFT + EDIT
         * empties it (row 2: B) */
        turn(K_SELECT, 2); tap(B_EDIT);
        {
            static f8_phrase_t bk;
            bk = prj.phrases[ph[1]];
            press(B_REC); run(600); release(B_REC);      /* REC off */
            turn(K_SELECT, -20); turn(K_ALG, -10);
            key(0);                                      /* a note key: nothing written (the rest key still clears:
                                                          * below, in the I column's test) */
            WANT(!memcmp(&bk, &prj.phrases[ph[1]], sizeof bk), "REC held in PHRASE, then keys: the phrase changed");
            press(B_REC); run(600); release(B_REC);      /* REC on again */
            key(0);
            WANT(prj.phrases[ph[1]].s[0].note != bk.s[0].note || bk.s[0].note == 53,
                 "REC on again: a key wrote nothing (row 0 note %02X)", prj.phrases[ph[1]].s[0].note);
        }
        /* the M8's way to empty it: SHIFT + OPTION three times (a cell, whole columns, all), then EDIT + OPTION */
        khold(P_SHIFT); key(P_OPTION); key(P_OPTION); key(P_OPTION); krel(P_SHIFT);
        khold(P_EDIT); key(P_OPTION); krel(P_EDIT);
        WANT(model_phrase_empty(ph[1]) && prj.chains[c].phrase[2] == ph[1], "select all + cut in PHRASE: not emptied in place");
        /* REC held in CHAIN on row 3 (A, now only there): deleted */
        tap(B_ARP); turn(K_SELECT, 1);
        press(B_REC); run(600); release(B_REC);
        WANT(prj.chains[c].phrase[3] == F8_NONE && model_phrase_empty(ph[0]), "REC held on A: not deleted");
        /* a short SEL press is still SEL (no copy) */
        tap(B_SEQ);
    }
    /* MODS: K1 the cursor's field, K2-K4 the next three down (on ATK of an ADSR: ATK DEC SUS REL; on HOLD of an
     * AHD: HOLD DEC, then the next slot's rows); on the MOD row K1 edits the type */
    {
        static f8_inst_t snap[F8_INSTS];
        tap(B_EDIT); tap(B_LFO);
        turn(K_ALG, -5); turn(K_SELECT, -30); turn(K_SELECT, 1);   /* (the top is INST now) MOD1 */
        memcpy(snap, prj.insts, sizeof snap);
        turn(K_K1, MT_ADSR - MT_AHD);                   /* (new instruments' MOD1: AHD) */
        int in = -1;
        for (int i = 0; i < F8_INSTS; i++) if (memcmp(&snap[i], &prj.insts[i], sizeof snap[i])) in = i;
        WANT(in >= 0 && prj.insts[in].mod[0].type == MT_ADSR, "MODS: K1 on MOD1 did not make it ADSR");
        if (in >= 0) {
            f8_mod_t m0 = prj.insts[in].mod[0];
            turn(K_SELECT, 3);                          /* ATK */
            turn(K_K1, 1); turn(K_K2, 2); turn(K_K3, -3); turn(K_K4, 4);
            f8_mod_t *m = &prj.insts[in].mod[0];
            WANT(m->a == (uint8_t)(m0.a + 1) && m->b == (uint8_t)(m0.b + 2) && m->c == (uint8_t)(m0.c - 3) &&
                 m->d == (uint8_t)(m0.d + 4) && m->amt == m0.amt, "ADSR knobs: %02X %02X %02X %02X amt %02X",
                 m->a, m->b, m->c, m->d, m->amt);
            turn(K_SELECT, -3); turn(K_K1, -1);         /* MOD1 back to AHD */
            turn(K_SELECT, 4);                          /* HOLD */
            m0 = *m;
            turn(K_K1, 1); turn(K_K2, -5);
            WANT(m->type == MT_AHD && m->b == (uint8_t)(m0.b + 1) && m->c == (uint8_t)(m0.c - 5) && m->amt == m0.amt,
                 "AHD knobs: type %d hold %02X (want %02X) dec %02X (want %02X) amt %02X", m->type, m->b,
                 (uint8_t)(m0.b + 1), m->c, (uint8_t)(m0.c - 5), m->amt);
            turn(K_SELECT, -2); m0 = *m; turn(K_K1, -1); /* AMT row: K1 edits AMT */
            WANT(m->amt == (uint8_t)(m0.amt - 1) && m->a == m0.a, "on AMT, K1 did not edit AMT");
            turn(K_SELECT, -1); m0 = *m; turn(K_K1, 1);  /* DEST row: K1 edits DEST */
            WANT(m->dest != m0.dest && m->a == m0.a, "on DEST, K1 did not edit DEST");
        }
        tap(B_EDIT);
    }
    /* INST.: MACROSYN's page: K1-K4 SHAPE TIMBRE COLOR REDUX wherever the cursor is (the M8's MSH/TIM/COL/RDX);
     * the header's TYPE and NAME keep K1/K2; FMSYNTH's and SAMPLER's: on FILTER, K2 CUTOFF, K3 RES */
    {
        static f8_inst_t snap[F8_INSTS];
        tap(B_ENV); turn(K_ALG, -5); turn(K_SELECT, -30); turn(K_SELECT, 1);   /* (the top is INST now) TYPE */
        memcpy(snap, prj.insts, sizeof snap);
        turn(K_K1, -10); turn(K_K1, IT_MACROSYN);
        int in = -1;
        for (int i = 0; i < F8_INSTS; i++) if (memcmp(&snap[i], &prj.insts[i], sizeof snap[i])) in = i;
        WANT(in >= 0 && prj.insts[in].type == IT_MACROSYN, "INST.: not made a MACROSYN");
        if (in >= 0) {
            f8_inst_t *x = &prj.insts[in], w = *x;
            turn(K_SELECT, 3);                           /* NAME TRANSP. SHAPE */
            turn(K_K1, 1); turn(K_K2, 2); turn(K_K3, 3); turn(K_K4, 4);
            WANT(x->p[XP_SHAPE] == (uint8_t)(w.p[XP_SHAPE] + 1) && x->p[XP_TIMBRE] == (uint8_t)(w.p[XP_TIMBRE] + 2) &&
                 x->p[XP_COLOR] == (uint8_t)(w.p[XP_COLOR] + 3) && x->p[XP_REDUX] == (uint8_t)(w.p[XP_REDUX] + 4) &&
                 x->p[XP_DEGRADE] == w.p[XP_DEGRADE],
                 "MACROSYN knobs: %02X %02X %02X %02X %02X", x->p[XP_SHAPE], x->p[XP_TIMBRE], x->p[XP_COLOR],
                 x->p[XP_REDUX], x->p[XP_DEGRADE]);
            /* DEGRADE is not one of the page's four, so the knobs give it back to the cursor: K1 edits DEGRADE
             * itself. (They used to turn SHAPE here, which left DEGRADE impossible to change at all.) */
            turn(K_SELECT, 4);                           /* TIMBRE COLOR REDUX DEGRADE */
            w = *x;
            turn(K_K1, 5);
            WANT(x->p[XP_DEGRADE] == (uint8_t)(w.p[XP_DEGRADE] + 5) && x->p[XP_SHAPE] == w.p[XP_SHAPE],
                 "MACROSYN on DEGRADE, K1: degrade %02X shape %02X", x->p[XP_DEGRADE], x->p[XP_SHAPE]);
            turn(K_SELECT, -6);                          /* NAME: K1 its letter, the shape left alone */
            w = *x;
            turn(K_K1, 1);
            WANT(x->name[0] != w.name[0] && x->p[XP_SHAPE] == w.p[XP_SHAPE], "MACROSYN on NAME, K1: '%s' shape %02X",
                 x->name, x->p[XP_SHAPE]);
            turn(K_SELECT, -1);                          /* TYPE */
            turn(K_K1, -10); turn(K_K1, IT_WAVSYNTH);   /* WAVSYNTH: SHAPE SIZE MULT WARP */
            turn(K_SELECT, 3);                           /* SHAPE SIZE (NAME TRANSP. SHAPE) */
            w = *x;
            turn(K_K1, 1); turn(K_K2, 2); turn(K_K3, 3); turn(K_K4, 4);
            WANT(x->type == IT_WAVSYNTH && x->p[WP_SHAPE] == (uint8_t)(w.p[WP_SHAPE] + 1) && x->p[WP_SIZE] == (uint8_t)(w.p[WP_SIZE] + 2) &&
                 x->p[WP_MULT] == (uint8_t)(w.p[WP_MULT] + 3) && x->p[WP_WARP] == (uint8_t)(w.p[WP_WARP] + 4) &&
                 x->p[WP_MIRROR] == w.p[WP_MIRROR],
                 "WAVSYNTH knobs: %02X %02X %02X %02X %02X", x->p[WP_SHAPE], x->p[WP_SIZE], x->p[WP_MULT],
                 x->p[WP_WARP], x->p[WP_MIRROR]);
            /* DRUMSYN: MODEL DECAY TONE SNAP */
            turn(K_SELECT, -3);                          /* TYPE */
            turn(K_K1, -10); turn(K_K1, IT_DRUMSYN);
            turn(K_SELECT, 3);                           /* TRANSP. MODEL DECAY */
            w = *x;
            turn(K_K1, 1); turn(K_K2, 2); turn(K_K3, 3); turn(K_K4, 4);
            WANT(x->type == IT_DRUMSYN && x->p[0] == (uint8_t)(w.p[0] + 1) && x->p[1] == (uint8_t)(w.p[1] + 2) &&
                 x->p[2] == (uint8_t)(w.p[2] + 3) && x->p[3] == (uint8_t)(w.p[3] + 4) && x->p[4] == w.p[4],
                 "DRUMSYN knobs: %02X %02X %02X %02X %02X", x->p[0], x->p[1], x->p[2], x->p[3], x->p[4]);
            /* FMSYNTH: the grid, on operator B's SHAPE: K1-K3 the SHAPEs of B, C, D (down the column), K4 the next
             * row's, MOD1 (A untouched) */
            turn(K_SELECT, -3);                          /* TYPE */
            turn(K_K1, -10); turn(K_K1, IT_FMSYNTH);
            {   /* a new FMSYNTH: no operator's feedback on (D's was MOD1's FF, A-C's the next one's SHAPE) */
                int fb = 0; for (int o = 0; o < 4; o++) fb |= x->p[FP_OP + o * FP_OP_SIZE + FP_OP_FB];
                WANT(!fb && x->p[FP_MOD] == 0xFF, "a new FMSYNTH: feedback %02X, MOD1 %02X", fb, x->p[FP_MOD]);
            }
            turn(K_SELECT, 5); turn(K_ALG, -5);          /* NAME TRANSP. ALGO A B */
            w = *x;
            turn(K_K1, 1); turn(K_K2, 1); turn(K_K3, 1); turn(K_K4, -3);
            #define OPS(o) x->p[FP_OP + (o) * FP_OP_SIZE + FP_OP_SHAPE]
            #define WOPS(o) w.p[FP_OP + (o) * FP_OP_SIZE + FP_OP_SHAPE]
            WANT(x->type == IT_FMSYNTH && OPS(1) == (uint8_t)(WOPS(1) + 1) && OPS(2) == (uint8_t)(WOPS(2) + 1) &&
                 OPS(3) == (uint8_t)(WOPS(3) + 1) && OPS(0) == WOPS(0) && x->p[FP_MOD] == (uint8_t)(w.p[FP_MOD] - 3) &&
                 x->p[FP_OP + FP_OP_SIZE + FP_OP_RATIO] == w.p[FP_OP + FP_OP_SIZE + FP_OP_RATIO],
                 "FM knobs down the SHAPE column: A %02X B %02X C %02X D %02X MOD1 %02X", OPS(0), OPS(1), OPS(2), OPS(3),
                 x->p[FP_MOD]);
            #undef OPS
            #undef WOPS
            turn(K_SELECT, -30); turn(K_SELECT, 11);    /* (the top is INST now) TYPE NAME SCALE+TRP ALGO, A-D,
                                                         * MOD1 MOD3: the eleventh, FILTER */
            w = *x;
            turn(K_K2, -3); turn(K_K3, 2);
            WANT(x->cutoff == (uint8_t)(w.cutoff - 3) && x->res == (uint8_t)(w.res + 2) && x->filter == w.filter,
                 "FILTER knobs: cutoff %02X res %02X filter %d", x->cutoff, x->res, x->filter);
        }
        tap(B_EDIT);
    }
    /* Which instrument INST. edits (INSTRUMENT_PLAN.md steps 1-3). It is chosen on the way in and changes only
     * on purpose: the INST field under K1 (a normal parameter now); PRESETS is the track everywhere, and on the
     * instrument pages re-derives the one shown -- that track's at the cursor's phrase and row; the pool's
     * SELECT steps its pick; MODS, the pool and back keep it; looking at instruments does not change what an
     * empty I cell gets. */
    {
        static f8_phrase_t ph_snap[F8_PHRASES];
        tap(B_SEQ); turn(K_ALG, -20); turn(K_SELECT, -20);    /* track 1, song row 0 */
        tap(B_ARP); turn(K_SELECT, -20);                       /* its chain's first phrase */
        tap(B_EDIT); turn(K_SELECT, -20); turn(K_ALG, -10); turn(K_ALG, 2);   /* row 0's I */
        int p = prj.chains[prj.song[0][0]].phrase[0];
        uint8_t *i0 = &prj.phrases[p].s[0].inst, was = *i0;
        const int x = 2;
        *i0 = x;                         /* (the session so far left the row bare: name one) */
        turn(K_K1, 1); turn(K_K1, -1);   /* the cell edited: the default an empty I cell gets is now x */
        WANT(*i0 == x, "K1 +1 -1 on row 0's I: %02X, want %02X", *i0, x);
        tap(B_ENV);
        WANT(ui_view() == 4 && ui_inst() == x, "ENV from the phrase: view %d instrument %02X, want INST. %02X",
             ui_view(), ui_inst(), x);
        turn(K_SELECT, -30);             /* the page's top: the INST field */
        int tempo = prj.tempo, type = prj.insts[x].type;
        turn(K_K1, 1);
        WANT(ui_inst() == x + 1, "K1 on the INST field: instrument %02X, want %02X", ui_inst(), x + 1);
        turn(K_K1, -1);
        WANT(ui_inst() == x && prj.tempo == tempo && prj.insts[x].type == type,
             "K1 back on the INST field: instrument %02X (was %02X), tempo %d (was %d), type %d (was %d)",
             ui_inst(), x, prj.tempo, tempo, prj.insts[x].type, type);
        memcpy(ph_snap, prj.phrases, sizeof ph_snap);
        int trk = ui_track();
        turn(K_PRESETS, 3);
        WANT(ui_track() == trk + 3, "PRESETS +3 on INST.: track %d, want %d", ui_track(), trk + 3);
        WANT(ui_inst() == x, "PRESETS: track %d's instrument at the cursor's phrase and row: %02X, want %02X",
             ui_track(), ui_inst(), x);
        WANT(!memcmp(ph_snap, prj.phrases, sizeof ph_snap), "PRESETS on INST. changed a phrase");
        turn(K_PRESETS, -3);
        WANT(ui_track() == trk, "PRESETS -3 back: track %d, want %d", ui_track(), trk);
        tap(B_LFO);                      /* MODS */
        WANT(ui_view() == 5 && ui_inst() == x, "INST. -> MODS: instrument %02X, want %02X", ui_inst(), x);
        tap(B_ENV);                      /* back to INST. */
        WANT(ui_view() == 4 && ui_inst() == x, "MODS -> INST.: instrument %02X, want %02X", ui_inst(), x);
        tap(B_ENV);                      /* the pool */
        int tp = ui_track();
        int cell = prj.song[0][tp + 1];  /* (the song here carries earlier sections' chains: put track 1 on
                                            * track 0's for the turn, so the re-derivation lands on the phrase
                                            * the cursor is in, and its row 0's instrument x) */
        prj.song[0][tp + 1] = prj.song[0][0];
        turn(K_PRESETS, 1);
        WANT(ui_view() == 6 && ui_track() == tp + 1 && ui_inst() == x,
             "PRESETS in the pool: view %d track %d pick %02X, want the track %d and the pick %02X",
             ui_view(), ui_track(), ui_inst(), tp + 1, x);
        turn(K_PRESETS, -1);               /* (back to the track as it was -- before the pick moves below, or
                                            * the re-derivation would pull the pick back) */
        prj.song[0][tp + 1] = cell;
        turn(K_SELECT, 1);               /* the pool's pick: SELECT steps it */
        WANT(ui_inst() == x + 1, "the pool's SELECT: pick %02X, want %02X", ui_inst(), x + 1);
        turn(K_SELECT, -1);
        tap(B_ENV);                      /* the pool's pick, opened */
        WANT(ui_view() == 4 && ui_inst() == x, "pool -> INST.: instrument %02X, want the pool's %02X",
             ui_inst(), x);
        turn(K_K1, -200);                /* the INST field: held at 00 */
        WANT(ui_inst() == 0, "INST field past the start: instrument %02X, want 00", ui_inst());
        turn(K_K1, x);
        tap(B_FX);                       /* TABLE: the edited instrument's own table */
        WANT(ui_view() == 3, "FX from INST.: view %d, want TABLE", ui_view());
        tap(B_ENV);                      /* and back: the same instrument, not the phrase cursor's */
        WANT(ui_inst() == x, "INST. -> TABLE -> INST.: instrument %02X, want %02X", ui_inst(), x);
        turn(K_K1, 5);                   /* (look at x + 5: the slot shown, not the one last edited) */
        tap(B_EDIT);                     /* the phrase: an empty I cell takes the last value edited (x), not
                                          * the one last looked at (x + 5) */
        turn(K_SELECT, 15);              /* row 15's I */
        uint8_t *i15 = &prj.phrases[p].s[15].inst;
        WANT(*i15 == F8_NONE, "row 15's I is not empty (%02X)", *i15);
        turn(K_K1, 1);
        WANT(*i15 == x, "an empty I cell after looking at %02X: got %02X, want the last edited %02X", x + 5, *i15, x);
        tap(B_REC);                      /* (cleared again) */
        WANT(*i15 == F8_NONE, "REC did not clear row 15's I");
        *i0 = was;

        /* steps 5-6: the pad's OPTION + arrows on INST. (the M8's), the pool's cursor and its ways out */
        #define PADK(k) do { next_in.notes |= 1u << (k); run(30); } while (0)
        #define PADR(k) do { next_in.notes &= ~(1u << (k)); run(30); } while (0)
        tap(B_ENV);                      /* INST.: the cursor's instrument */
        int base = ui_inst();
        PADK(P_OPTION); key(11); PADR(P_OPTION);     /* OPTION + RIGHT */
        WANT(ui_inst() == base + 1, "OPTION + RIGHT on INST.: %02X, want %02X", ui_inst(), base + 1);
        PADK(P_OPTION); key(9); PADR(P_OPTION);      /* OPTION + DOWN: 16 on */
        WANT(ui_inst() == base + 17, "OPTION + DOWN on INST.: %02X, want %02X", ui_inst(), base + 17);
        PADK(P_OPTION); key(10); key(7); PADR(P_OPTION);   /* OPTION + UP, OPTION + LEFT: back */
        WANT(ui_inst() == base, "OPTION + UP, LEFT on INST.: %02X, want %02X", ui_inst(), base);
        tap(B_ENV);                      /* the pool, on the same one */
        WANT(ui_view() == 6 && ui_inst() == base, "ENV twice: view %d on %02X, want the pool on %02X", ui_view(),
             ui_inst(), base);
        turn(K_SELECT, 3);               /* the cursor: three down */
        key(9);                          /* the pad's DOWN: one more */
        WANT(ui_inst() == base + 4, "the pool's cursor (SELECT 3, DOWN): %02X, want %02X", ui_inst(), base + 4);
        turn(K_ALG, 1);                  /* a page */
        WANT(ui_inst() == base + 20, "ALG in the pool: %02X, want %02X (a page of 16)", ui_inst(), base + 20);
        PADK(P_OPTION); key(11); PADR(P_OPTION);     /* OPTION + RIGHT: the last */
        WANT(ui_inst() == F8_INSTS - 1, "OPTION + RIGHT in the pool: %02X, want 7F", ui_inst());
        PADK(P_OPTION); key(7); key(9); PADR(P_OPTION);   /* OPTION + LEFT: the first; OPTION + DOWN: 8 on */
        WANT(ui_inst() == 8, "OPTION + LEFT, DOWN in the pool: %02X, want 08", ui_inst());
        {   /* K1: the highlighted one's TYPE, as INST.'s TYPE field (an empty slot made one); the name kept */
            f8_inst_t was8 = prj.insts[8];
            prj.insts[8].type = IT_NONE;
            turn(K_K1, 1);
            WANT(prj.insts[8].type == IT_WAVSYNTH, "K1 in the pool on an empty slot: type %d, want WAVSYNTH",
                 prj.insts[8].type);
            turn(K_K1, IT_DRUMSYN - IT_WAVSYNTH);
            WANT(prj.insts[8].type == IT_DRUMSYN && ui_inst() == 8, "K1 in the pool: type %d on %02X, want DRUMSYN on 08",
                 prj.insts[8].type, ui_inst());
            prj.insts[8] = was8;
        }
        tap(B_SEL);                      /* SEL: open it */
        WANT(ui_view() == 4 && ui_inst() == 8, "SEL in the pool: view %d on %02X, want INST. 08", ui_view(), ui_inst());
        tap(B_ENV);                      /* the pool again: still 08 */
        int pick = 0x09;
        if (prj.insts[pick].type == IT_NONE) model_inst_default(&prj.insts[pick], IT_WAVSYNTH);   /* (an instrument
                                                          * there: a note takes it, none is made for it) */
        turn(K_SELECT, pick - 8);
        PADK(P_SHIFT); key(11); PADR(P_SHIFT);     /* SHIFT + RIGHT: INST. */
        WANT(ui_view() == 4 && ui_inst() == pick, "SHIFT + RIGHT in the pool: view %d on %02X", ui_view(), ui_inst());
        tap(B_ENV);
        tap(B_EDIT);                     /* the EDIT button: the phrase, the pick the default */
        WANT(ui_view() == 2, "EDIT in the pool: view %d, want the phrase", ui_view());
        static f8_phrase_t keep;
        keep = prj.phrases[p];
        for (int r = 0; r < F8_STEPS; r++) prj.phrases[p].s[r].inst = F8_NONE;   /* a phrase naming none */
        turn(K_SELECT, -20); turn(K_ALG, -10);   /* the note column (on I the keys are a bank's instruments) */
        key(0);                          /* a note: it takes the pick, though track 1 has its own */
        WANT(prj.phrases[p].s[0].inst == pick, "a note after the pool's pick took %02X, want %02X",
             prj.phrases[p].s[0].inst, pick);
        turn(K_SELECT, -20); turn(K_ALG, 2);   /* row 0's I, now the pick */
        prj.phrases[p].s[0].inst = 0;
        PADK(P_EDIT); key(9); PADR(P_EDIT);      /* EDIT + DOWN on 00: the pool, on 00 */
        WANT(ui_view() == 6 && ui_inst() == 0, "EDIT + DOWN on I 00: view %d on %02X, want the pool on 00",
             ui_view(), ui_inst());
        PADK(P_SHIFT); key(7); PADR(P_SHIFT);      /* SHIFT + LEFT: back to the phrase with 00 as the pick */
        WANT(ui_view() == 2, "SHIFT + LEFT in the pool: view %d, want the phrase", ui_view());
        prj.phrases[p] = keep;
        #undef PADK
        #undef PADR
    }
    /* Drum kits (INSTRUMENT_PLAN.md steps 8-10): the sixteen keys, MAKE KIT, and the I column's keys playing a bank.
     * The project is put back afterwards: the sections below expect it as it was. */
    {
        static f8_inst_t insts_keep[F8_INSTS];
        static f8_phrase_t phrases_keep[F8_PHRASES];
        memcpy(insts_keep, prj.insts, sizeof insts_keep);
        memcpy(phrases_keep, prj.phrases, sizeof phrases_keep);
        /* step 8: with the pad on, exactly sixteen keys are digits, 0-F in key order, none the pad's or the two
         * fixed keys (25 the mode switch, 26 the rest) */
        int seen = 0, order = 1, last = -1;
        /* (pad mode at OCT 3: six below the pad, keys 0-5, x0-x5; a gap; the pad; a gap; four above, 20-23, x6-x9;
         * every other key none) */
        (void)last;
        for (int n = 0; n < 27; n++) {
            int want = n < 6 ? n : n >= 20 && n <= 23 ? n - 14 : -1, d = ui_key16(n);
            if (d >= 0) seen++;
            if (d != want) { order = 0; printf("FAIL: pad mode, key %d is instrument key %d, want %d\n", n, d, want); }
        }
        WANT(seen == 10 && order, "the pad mode's instrument keys: %d of them, in place %d", seen, order);

        /* step 10: MAKE KIT from a DRUMSYN: the first free bank, twelve drums named after their models */
        tap(B_SEQ); turn(K_ALG, -20); turn(K_SELECT, -20); tap(B_ARP); turn(K_SELECT, -20); tap(B_EDIT);
        int p = prj.chains[prj.song[0][0]].phrase[0];
        tap(B_ENV); turn(K_SELECT, -30); turn(K_SELECT, 1);   /* (the top is INST now) TYPE */
        int me = ui_inst();
        turn(K_K1, -10); turn(K_K1, IT_DRUMSYN);
        WANT(prj.insts[me].type == IT_DRUMSYN, "not made a DRUMSYN (%d)", prj.insts[me].type);
        int b = model_free_bank();
        WANT(b >= 0 && (b & 15) == 0, "no free bank (%d)", b);
        f8_inst_t mine = prj.insts[me];
        turn(K_SELECT, 8);                               /* NAME TRANSP. MODEL DECAY TONE EXTRA LEVEL KIT */
        turn(K_K1, 3);                                   /* (a trigger: K1 leaves it, and everything, be) */
        WANT(!memcmp(&mine, &prj.insts[me], sizeof mine) && prj.insts[b].type == IT_NONE, "K1 on KIT changed something");
        tap(B_SEL);
        int ok = b >= 0;
        for (int m = 0; ok && m < 16; m++) {
            const f8_inst_t *in = &prj.insts[b + m];
            if (m < DRUM_MODES) {
                const char *nm = drum_model_name(m);
                ok = in->type == IT_DRUMSYN && in->p[DP_MODEL] == m && !strncmp(in->name, nm, strlen(nm));
            } else ok = in->type == IT_NONE;
            if (!ok) printf("FAIL: MAKE KIT: %02X is type %d model %d '%.11s'\n", b + m, in->type, in->p[DP_MODEL], in->name);
        }
        WANT(ok, "MAKE KIT at %02X", b);
        WANT(!memcmp(&mine, &prj.insts[me], sizeof mine), "MAKE KIT changed the instrument it was made from (%02X)", me);
        int b2 = model_free_bank();
        WANT(b2 != b, "the kit's bank %02X still counts as free", b);

        /* step 9: the I column's keys play the kit's bank (the default since MAKE KIT); a row with no note takes
         * the last one; the cursor goes down; an empty slot's key is a note: written in the note column, the
         * row's instrument left to inherit, nothing made, the cursor down as a note's */
        tap(B_EDIT);
        for (int r = 0; r < F8_STEPS; r++) { prj.phrases[p].s[r].inst = F8_NONE; prj.phrases[p].s[r].note = F8_NONE; }
        turn(K_SELECT, -20); turn(K_ALG, -10); turn(K_ALG, 2);   /* row 0's I */
        f8_step_t *s = prj.phrases[p].s;
        s[0].note = 0x30;                                /* (a note there: the key keeps it) */
        key(2);                                          /* pad mode, key 2: x2, the snare */
        key(21);                                         /* key 21, the second above the pad: x7, the conga */
        tap(B_OCTP);                                     /* OCT 4: the ten keys are x6-xF */
        key(21);                                         /* x7 + 6: xD, an empty slot of the bank: a note */
        tap(B_OCTM);
        WANT(s[2].inst == F8_NONE && s[2].note != F8_NONE && s[2].note < F8_NOTE_OFF && prj.insts[b + 13].type == IT_NONE,
             "OCT 4, key 21 (an empty slot): row 2 inst %02X note %02X, slot %d (want a note, no instrument written or made)",
             s[2].inst, s[2].note, prj.insts[b + 13].type);
        key(6);                                          /* B-4, the gap below the pad: nothing */
        key(8);                                          /* C#5, a dead key among the pad's: nothing */
        WANT(s[0].inst == b + 2 && s[0].note == 0x30, "pad mode, key 2: row 0 inst %02X note %02X, want %02X, note 30 kept",
             s[0].inst, s[0].note, b + 2);
        WANT(s[1].inst == b + 7 && s[1].note != F8_NONE && s[1].note < F8_NOTE_OFF,
             "pad mode, key 21: row 1 inst %02X note %02X, want %02X and the last note", s[1].inst, s[1].note, b + 7);
        WANT(s[3].inst == F8_NONE && s[3].note == F8_NONE, "a gap or dead key wrote row 3 (%02X %02X)", s[3].inst,
             s[3].note);
        key(25);                                         /* the mode key: the keyboard */
        key(11);                                         /* keyboard mode, key 11: xB, the cymbal */
        WANT(s[3].inst == b + 11 && s[3].note == s[2].note, "keyboard mode, key 11: row 3 inst %02X note %02X, want %02X (and row 2's note, the last written)",
             s[3].inst, s[3].note, b + 11);
        WANT(ui_key16(7) == 7 && ui_key16(15) == 15 && ui_key16(16) == -1, "keyboard mode's keys: 7 %d 15 %d 16 %d",
             ui_key16(7), ui_key16(15), ui_key16(16));
        tap(B_OCTP); key(0); tap(B_OCTM);                /* OCT 4: keyboard mode's sixteen do not move: x0 */
        WANT(s[4].inst == b, "keyboard mode at OCT 4: row 4 inst %02X, want %02X", s[4].inst, b);
        key(25);                                         /* the pad again (KEYS: CHORD's stop skipped: no chord
                                                          * on this instrument) */
        /* REC off (REC held): the keys sound and write nothing, on the I column and the note column */
        turn(K_SELECT, -1);
        f8_step_t r4 = s[4], r5 = s[5];
        press(B_REC); run(600); release(B_REC);
        key(3); turn(K_ALG, -2); key(0); turn(K_ALG, 2);
        press(B_REC); run(600); release(B_REC);          /* (on again) */
        WANT(!memcmp(&r4, &s[4], sizeof r4) && !memcmp(&r5, &s[5], sizeof r5),
             "REC off + keys: row 4 %02X %02X, row 5 %02X %02X changed", s[4].inst, s[4].note, s[5].inst, s[5].note);
        turn(K_ALG, -2);                                 /* the note column: keys are notes again */
        turn(K_SELECT, 1);
        key(0);
        WANT(s[5].note != F8_NONE && s[5].note < F8_NOTE_OFF,
             "the note column after the I column: a key wrote no note on row 5 (%02X)", s[5].note);
        /* REC off: the rest key still clears the step at the cursor (2026-12-01) */
        turn(K_SELECT, -1);                              /* (back to row 5: writing walked the cursor down) */
        press(B_REC); run(600); release(B_REC);
        key(26);
        press(B_REC); run(600); release(B_REC);          /* (on again) */
        WANT(s[5].note == F8_NONE, "REC off: the rest key did not clear row 5 (%02X)", s[5].note);
        /* SEL + the keys' mode switch (key 25): REC off and on without the hold, the keys' mode left alone, SEL's own
         * release not acting; the pad's SHIFT (key 16) + the switch, the same (2026-12-01) */
        {
            int mode0 = ui_keys_mode();
            f8_step_t r6 = s[6];
            /* (the cursor on row 6: the rest key walked it down) */
            press(B_SEL); key(25); release(B_SEL); run(200);
            WANT(ui_keys_mode() == mode0, "SEL + the mode switch changed the keys' mode (%d, was %d)", ui_keys_mode(), mode0);
            key(0);
            WANT(!memcmp(&r6, &s[6], sizeof r6), "SEL + the mode switch: REC not off (row 6 written %02X)", s[6].note);
            press(B_SEL); key(25); release(B_SEL); run(200);
            key(0);
            WANT(s[6].note != F8_NONE && s[6].note < F8_NOTE_OFF, "SEL + the mode switch again: REC not on (row 6 %02X)", s[6].note);
            if (ui_keys_mode() != 0) { key(25); if (ui_keys_mode() != 0) key(25); }   /* (the pad: its SHIFT is key 14) */
            turn(K_SELECT, -1);
            f8_step_t r6b = s[6];
            next_in.notes |= 1u << P_SHIFT; run(60); key(25); next_in.notes &= ~(1u << P_SHIFT); run(60);
            WANT(ui_keys_mode() == 0, "SHIFT + the mode switch changed the keys' mode (%d)", ui_keys_mode());
            key(0);
            WANT(!memcmp(&r6b, &s[6], sizeof r6b), "SHIFT + the mode switch: REC not off");
            next_in.notes |= 1u << 16; run(60); key(25); next_in.notes &= ~(1u << 16); run(60);   /* (on again) */
        }
        memcpy(prj.insts, insts_keep, sizeof insts_keep);
        memcpy(prj.phrases, phrases_keep, sizeof phrases_keep);
    }
    /* The panel's EDIT from SONG goes all the way to a phrase: an empty cell gets a new chain and that chain a new
     * phrase (neither another track's); a cell with a chain opens it, nothing made; from CHAIN, an empty row gets
     * a new phrase. The project is put back afterwards. */
    {
        static f8_project_t keep;
        keep = prj;
        enum { R = 0x40 };
        prj.song[R][7] = F8_NONE;                       /* (an empty cell, whatever the session left) */
        tap(B_SEQ); turn(K_ALG, 20); turn(K_SELECT, -300); turn(K_SELECT, R);   /* track 8, song row 40 */
        tap(B_EDIT);
        int c = prj.song[R][7], p = c == F8_NONE ? F8_NONE : prj.chains[c].phrase[0];
        WANT(ui_view() == 2 && c != F8_NONE && p != F8_NONE, "EDIT on an empty song cell: view %d chain %02X phrase %02X",
             ui_view(), c, p);
        int others = 0;
        for (int r = 0; r < F8_SONG_ROWS; r++)
            for (int t = 0; t < F8_TRACKS; t++) if (!(r == R && t == 7) && prj.song[r][t] == c) others++;
        for (int k = 0; c != F8_NONE && k < F8_CHAINS; k++)
            for (int r = 0; r < F8_STEPS; r++) if (k != c && prj.chains[k].phrase[r] == p) others++;
        WANT(!others, "EDIT's new chain %02X or phrase %02X is used elsewhere (%d)", c, p, others);
        if (c != F8_NONE && p != F8_NONE) {   /* a chain of empty phrases is a rest (greyed); a note ends that; an
                                                 * OFF alone does not */
            WANT(model_chain_silent(c) && model_phrase_silent(p), "a new chain of an empty phrase is not silent");
            prj.phrases[p].s[0].note = 60;
            WANT(!model_chain_silent(c) && !model_phrase_silent(p), "a chain with a note counts as silent");
            prj.phrases[p].s[0].note = F8_NOTE_OFF;
            WANT(model_chain_silent(c), "a chain with only an OFF does not count as silent");
            prj.phrases[p].s[0].note = F8_NONE;
        }
        f8_chain_t was_c = c == F8_NONE ? prj.chains[0] : prj.chains[c];
        tap(B_SEQ); tap(B_EDIT);                         /* the same cell again: opened, nothing new */
        WANT(ui_view() == 2 && prj.song[R][7] == c && (c == F8_NONE || !memcmp(&was_c, &prj.chains[c], sizeof was_c)),
             "EDIT on a song cell with a chain made something (chain %02X)", prj.song[R][7]);
        tap(B_ARP); turn(K_SELECT, -20); turn(K_SELECT, 1);   /* the chain's row 1: empty */
        WANT(c == F8_NONE || prj.chains[c].phrase[1] == F8_NONE, "chain row 1 is not empty");
        tap(B_EDIT);
        int p1 = c == F8_NONE ? F8_NONE : prj.chains[c].phrase[1];
        WANT(ui_view() == 2 && p1 != F8_NONE && p1 != p, "EDIT on an empty chain row: view %d phrase %02X", ui_view(), p1);
        prj = keep;
        tap(B_SEQ); turn(K_ALG, -20); turn(K_SELECT, -300);
    }
    /* The M8's selection mode, copy, cut and paste (manual p. 7) on the pad: SHIFT + OPTION selects (again: whole
     * columns, then all), OPTION copies, EDIT + OPTION cuts, SHIFT + EDIT pastes, HOME leaves; SHIFT + OPTION then
     * EDIT clones. The project is put back afterwards. */
    {
        static f8_project_t keep;
        keep = prj;
        #define SHIFT_OPT() do { khold(P_SHIFT); key(P_OPTION); krel(P_SHIFT); } while (0)
        #define EDIT_OPT() do { khold(P_EDIT); key(P_OPTION); krel(P_EDIT); } while (0)
        #define PASTE() do { khold(P_SHIFT); key(P_EDIT); krel(P_SHIFT); } while (0)
        tap(B_SEQ); turn(K_ALG, -20); turn(K_SELECT, -300); tap(B_ARP); turn(K_SELECT, -20); tap(B_EDIT);
        int c = prj.song[0][0], p = prj.chains[c].phrase[0];
        f8_step_t *s = prj.phrases[p].s;
        for (int r = 0; r < F8_STEPS; r++) {
            f8_step_t z = { F8_NONE, F8_NONE, F8_NONE, { { 0, 0 }, { 0, 0 }, { 0, 0 } } };
            if (r < 4) { z.note = (uint8_t)(60 + r); z.vel = (uint8_t)(0x40 + r); z.inst = 1; z.fx[0].cmd = FX_ARP; z.fx[0].val = 0x37; }
            s[r] = z;
        }
        turn(K_SELECT, -20); turn(K_ALG, -10);           /* row 0, the note */
        SHIFT_OPT(); turn(K_SELECT, 1); turn(K_ALG, 1);  /* rows 0-1, note and vel */
        tap(B_OPTION);                                   /* copied; selection mode left */
        turn(K_SELECT, 7); turn(K_ALG, -1);              /* row 8, the note */
        PASTE();
        WANT(s[8].note == 60 && s[9].note == 61 && s[8].vel == 0x40 && s[9].vel == 0x41 && s[8].inst == F8_NONE &&
             s[10].note == F8_NONE, "copy rows 0-1 (N V), paste at row 8: %02X %02X %02X %02X inst %02X",
             s[8].note, s[9].note, s[8].vel, s[9].vel, s[8].inst);
        turn(K_SELECT, 4); turn(K_ALG, 2);               /* row 12, the I column: N V do not line up there */
        PASTE();
        WANT(s[12].note == 60 && s[12].vel == 0x40 && s[12].inst == F8_NONE,
             "a paste on a column of another kind: row 12 %02X %02X inst %02X (want the N V columns it came from)",
             s[12].note, s[12].vel, s[12].inst);
        turn(K_SELECT, -20); turn(K_ALG, -10);
        SHIFT_OPT(); SHIFT_OPT();                        /* the note column, every row */
        EDIT_OPT();
        int notes = 0;
        for (int r = 0; r < F8_STEPS; r++) notes += s[r].note != F8_NONE;
        WANT(!notes && s[0].vel == 0x40 && s[0].inst == 1, "cut the note column: %d notes left, row 0 vel %02X inst %02X",
             notes, s[0].vel, s[0].inst);
        PASTE();                                         /* (back) */
        WANT(s[0].note == 60 && s[3].note == 63, "the cut column pasted back: %02X %02X", s[0].note, s[3].note);
        turn(K_ALG, 1);                                  /* row 0's vel: a single cut */
        EDIT_OPT();
        WANT(s[0].vel == F8_NONE, "EDIT + OPTION on a value: vel %02X", s[0].vel);
        turn(K_SELECT, 5); PASTE();
        WANT(s[5].vel == 0x40, "the cut value pasted on row 5: vel %02X", s[5].vel);
        SHIFT_OPT(); tap(B_HOME);                        /* HOME leaves selection mode, and only that */
        WANT(ui_view() == 2, "HOME in selection mode left the view (%d)", ui_view());
        tap(B_REC);                                      /* (REC is a clear again: the mode was left) */
        WANT(s[5].vel == F8_NONE, "after HOME, REC did not clear (vel %02X)", s[5].vel);
        SHIFT_OPT(); SHIFT_OPT(); SHIFT_OPT(); EDIT_OPT();   /* all, cut: the phrase emptied */
        WANT(model_phrase_empty(p), "select all + cut: the phrase is not empty");
        tap(B_ARP); turn(K_SELECT, -20); turn(K_ALG, -5);    /* CHAIN row 0: SHIFT + OPTION, then EDIT: a clone */
        khold(P_SHIFT); khold(P_OPTION); key(P_EDIT); krel(P_OPTION); krel(P_SHIFT);
        WANT(prj.chains[c].phrase[0] != p && prj.chains[c].phrase[0] != F8_NONE,
             "SHIFT + OPTION + EDIT on a chain row: phrase %02X (was %02X), not a clone", prj.chains[c].phrase[0], p);
        tap(B_SEQ); turn(K_SELECT, -300); turn(K_ALG, -20);  /* SONG: a cell copied into another track */
        int c00 = prj.song[0][0];
        prj.song[0x40][1] = F8_NONE;
        SHIFT_OPT(); tap(B_OPTION);
        turn(K_ALG, 1); turn(K_SELECT, 0x40); PASTE();
        WANT(prj.song[0x40][1] == c00, "SONG: track 1's row 0 pasted at track 2's row 40: %02X, want %02X",
             prj.song[0x40][1], c00);
        #undef SHIFT_OPT
        #undef EDIT_OPT
        #undef PASTE
        prj = keep;
        tap(B_SEQ); turn(K_ALG, -20); turn(K_SELECT, -300);
    }
    /* Every FX command, named and described. FX_COUNT sitting mid-enum once left 99 of 123 ids returning "---"
     * (and six returning another command's name), which nothing caught: this is the loop that would have. */
    {
        int unnamed = 0, undescribed = 0, longdesc = 0, shortname = 0, first_bad = -1;
        for (int c = 1; c < FX_COUNT; c++) {
            const char *n = f8_cmd_name(c), *f = f8_cmd_name_full(c), *d = f8_cmd_desc(c);
            if (!n[0] || !strcmp(n, "---") || strlen(n) != 3) { unnamed++; if (first_bad < 0) first_bad = c; }
            if (!f[0]) shortname++;
            if (!d[0]) undescribed++;
            else if (strlen(d) > 40) longdesc++;      /* the footer's row: draw_footer puts it at one go */
        }
        WANT(!unnamed, "%d of %d commands have no name (first: %d -> \"%s\")", unnamed, FX_COUNT - 1,
             first_bad, f8_cmd_name(first_bad));
        WANT(!shortname, "%d commands have no spelled-out name", shortname);
        WANT(!undescribed, "%d commands have no description", undescribed);
        WANT(!longdesc, "%d descriptions run past the footer's 40 columns", longdesc);
    }
    /* The commands an instrument offers are one contiguous run (f8_cmd_for's -1 ends it), and the help popup
     * must be able to hold them: it caps the list, and a cap below this silently drops the engine's own. */
    {
        static const int T[] = { IT_NONE, IT_WAVSYNTH, IT_FMSYNTH, IT_SAMPLER, IT_MACROSYN, IT_DRUMSYN,
                                 IT_MIDIOUT, IT_HYPERSYN };
        int most = 0, holes = 0;
        for (unsigned ti = 0; ti < sizeof T / sizeof *T; ti++) {
            int n = 0, ended = 0;
            for (int i = 0; i < 256; i++) {
                int c = f8_cmd_for(T[ti], i);
                if (c < 0) { ended = 1; continue; }
                if (ended) holes++;                    /* a command after the run ended */
                n++;
            }
            if (n > most) most = n;
        }
        WANT(!holes, "%d commands sit after f8_cmd_for's end", holes);
        WANT(most > 0 && most <= FX_HELP_MAX, "the busiest instrument offers %d commands, the popup holds %d",
             most, FX_HELP_MAX);
        printf("commands: %d ids, busiest instrument offers %d (popup holds %d)\n", FX_COUNT - 1, most, FX_HELP_MAX);
    }
    /* The effects' own page (prj.fx_p: defaulted, saved, heard -- and named nowhere). FX from the mixer reaches
     * it, the arrows walk the three sends, K1 writes what is under the cursor into the song, and a TIME longer
     * than the delay line says so instead of showing a byte that means something else. While here: the MIDI page,
     * which was drawn and tested but had no arrow leading to it at all. */
    {
        tap(B_GLO);                                   /* PROJECT */
        tap(B_FX);                                    /* the mixer */
        WANT(ui_view() == 8, "FX from PROJECT: not the mixer (view %d)", ui_view());
        tap(B_FX);
        WANT(ui_view() == 10, "FX from the mixer: not the effects' page (view %d)", ui_view());
        /* the M8's map: the effects under the mixer, the mixer under every column (and back up to the one it
         * came from) */
        khold(P_SHIFT); key(P_UP); krel(P_SHIFT);
        WANT(ui_view() == 8, "SHIFT + up from the effects: not the mixer (view %d)", ui_view());
        khold(P_SHIFT); key(P_DOWN); krel(P_SHIFT);
        WANT(ui_view() == 10, "SHIFT + down from the mixer: not the effects' page (view %d)", ui_view());
        {   /* the M8's View Layout: the mixer under every column, and up again to the column it came from; MODS
             * over INST.; PLAY in the mixer plays the song (it played a phrase when the mixer hung under PHRASE) */
            #define SH(k) do { khold(P_SHIFT); key(k); krel(P_SHIFT); } while (0)
            tap(B_SEQ); if (ui_view() != 0) tap(B_SEQ);
            WANT(ui_view() == 0, "map: not on SONG (view %d)", ui_view());
            SH(P_DOWN); WANT(ui_view() == 8, "map: SONG, down: view %d, not the mixer", ui_view());
            SH(P_UP); WANT(ui_view() == 0, "map: the mixer, up: view %d, not SONG (whence it came)", ui_view());
            SH(P_RIGHT); SH(P_RIGHT); SH(P_RIGHT);       /* CHAIN PHRASE INST. */
            WANT(ui_view() == 4, "map: three rights from SONG: view %d, not INST.", ui_view());
            SH(P_UP); WANT(ui_view() == 5, "map: INST., up: view %d, not MODS", ui_view());
            SH(P_DOWN); SH(P_DOWN); WANT(ui_view() == 8, "map: MODS, down twice: view %d, not the mixer", ui_view());
            SH(P_UP); WANT(ui_view() == 4, "map: the mixer, up: view %d, not INST. (whence it came)", ui_view());
            SH(P_DOWN);
            player_stop(); run(60);
            tap(B_PLAY); run(200);
            player_view_t mv; player_view(&mv);
            WANT(mv.mode == PM_SONG, "PLAY in the mixer: mode %d, not the song", mv.mode);
            player_stop(); run(60);
            SH(P_DOWN); WANT(ui_view() == 10, "map: the mixer, down: view %d, not the effects", ui_view());
            #undef SH
        }
        {   /* the EQ page: RIGHT from the effects', its curve drawn, LEFT back */
            int16_t g[EQ_BANDS]; uint16_t hz[EQ_BANDS]; uint8_t ty[EQ_BANDS];
            memcpy(g, prj.eq_gain, sizeof g); memcpy(hz, prj.eq_freq, sizeof hz); memcpy(ty, prj.eq_type, sizeof ty);
            prj.eq_type[0] = EQT_LOWSHELF; prj.eq_gain[0] = 600; prj.eq_freq[0] = 120;   /* a shape to see (set */
            prj.eq_gain[1] = -900; prj.eq_freq[1] = 1500;                                /* first: the move */
            prj.eq_gain[2] = 400;                                                         /* redraws the page) */
            khold(P_SHIFT); key(P_RIGHT); krel(P_SHIFT);
            WANT(ui_view() == 11, "SHIFT + right from the effects: not the EQ page (view %d)", ui_view());
            run(120);
            shot("eq");
            turn(K_SELECT, -20);                        /* the top row: GAIN */
            turn(K_K1, 3);                              /* three clicks: 0.3 dB, band 1's own (K1 once changed the band) */
            WANT(prj.eq_gain[0] == 630 && prj.eq_gain[1] == -900, "K1 on GAIN: %d / %d, want 630 / -900",
                 prj.eq_gain[0], prj.eq_gain[1]);
            turn(K_ALG, 1);                             /* ALG: band 2 */
            turn(K_K1, -2);
            WANT(prj.eq_gain[0] == 630 && prj.eq_gain[1] == -920, "ALG then K1: band 2's GAIN %d, want -920", prj.eq_gain[1]);
            turn(K_SELECT, 1);                          /* FREQ: a click ~3% of it, not 1 hz */
            turn(K_K1, 1);
            WANT(prj.eq_freq[1] == 1500 + 1500 / 32, "K1 on FREQ: %d, want %d", prj.eq_freq[1], 1500 + 1500 / 32);
            turn(K_ALG, -5);                            /* (back to band 1, held there) */
            memcpy(prj.eq_gain, g, sizeof g); memcpy(prj.eq_freq, hz, sizeof hz); memcpy(prj.eq_type, ty, sizeof ty);
            khold(P_SHIFT); key(P_LEFT); krel(P_SHIFT);
            WANT(ui_view() == 10, "SHIFT + left from the EQ: not the effects' page (view %d)", ui_view());
        }
        tap(B_GLO);                                   /* the MIDI page: PROJECT's up, which nothing led to */
        khold(P_SHIFT); key(P_UP); krel(P_SHIFT);
        WANT(ui_view() == 9, "SHIFT + up from PROJECT: not the MIDI page (view %d)", ui_view());
        khold(P_SHIFT); key(P_DOWN); krel(P_SHIFT);
        WANT(ui_view() == 7, "SHIFT + down from MIDI: not PROJECT (view %d)", ui_view());
        tap(B_FX); tap(B_FX);                         /* the mixer, then its effects' settings */
        prj.tempo = 120;                              /* a beat is 500 ms here: the line holds it (650 ms) */
        run(200);                                     /* (the audio's time does the tempo's work) */
        prj.vol_cho = 0x80;
        turn(K_K1, 1);                                /* the cursor starts on RETURN, the mixer's own byte */
        WANT(prj.vol_cho == 0x81, "K1 on RETURN: vol_cho %02X, not 81", prj.vol_cho);
        turn(K_SELECT, 2);                            /* RETURN, TYPE, DEPTH */
        prj.fx_p[FXE_MOD][FXP_DEPTH] = 0x40;
        turn(K_K1, 0x10);
        WANT(prj.fx_p[FXE_MOD][FXP_DEPTH] == 0x50, "K1 on the mod's DEPTH: %02X, not 50",
             prj.fx_p[FXE_MOD][FXP_DEPTH]);
        shot("fx-mod");
        turn(K_ALG, 1);                               /* the delay, the cursor where it was: TIME R */
        prj.fx_p[FXE_DEL][FXP_TIME_R] = 0x10;
        turn(K_K1, 0x70);                             /* eight beats: past the line at any tempo the song runs at */
        WANT(prj.fx_p[FXE_DEL][FXP_TIME_R] == 0x80, "K1 on TIME R: %02X, not 80", prj.fx_p[FXE_DEL][FXP_TIME_R]);
        int ms = fx_delay_ms(FXE_DEL, 1);
        WANT(fx_delay_cut(FXE_DEL, 1), "TIME 80 (%d ms) is not marked as cut short", ms);
        WANT(ms > 600 && ms < 700, "the line's ceiling reads %d ms, not about 650", ms);
        shot("fx-delay-cut");
        turn(K_K1, -0x70);                            /* back to a beat: 500 ms at this tempo, so the page writes MS,
                                                         * not MAX -- through the knob, so the screen follows it */
        run(60);
        ms = fx_delay_ms(FXE_DEL, 1);
        WANT(!fx_delay_cut(FXE_DEL, 1), "TIME 10 (%d ms) reads as cut short", ms);
        shot("fx-delay");
        turn(K_ALG, 1);                               /* the reverb: nothing sends on from it, so no TO REV row */
        turn(K_SELECT, -20);                          /* back up to RETURN, however far the rows go */
        turn(K_SELECT, 3);                            /* RETURN, SIZE, DECAY, SHIMMR */
        prj.fx_p[FXE_REV][FXP_SHIM] = 0;
        turn(K_K1, 0x30);
        WANT(prj.fx_p[FXE_REV][FXP_SHIM] == 0x30, "K1 on SHIMMER: %02X, not 30", prj.fx_p[FXE_REV][FXP_SHIM]);
        shot("fx-reverb");
        /* a send with work is marked: an instrument sending into the reverb, then the page says so beside REVERB */
        /* a send with work is marked: the instruments sending into the reverb (every one, because which of them
         * the song reaches here depends on all the earlier sections), then the page says so beside REVERB */
        for (int i = 0; i < F8_INSTS; i++) prj.insts[i].rev = 0x40;
        tap(B_SEQ); turn(K_SELECT, -20);                /* SONG, row 0: PLAY there is the song (in FX it is a phrase) */
        tap(B_PLAY); run(300);
        player_view_t vv; player_view(&vv);
        WANT(vv.mode != PM_STOP, "the song is not playing (mode %d), so nothing can be sending", vv.mode);
        WANT(fx_active() & (1u << FXE_REV), "an instrument sends into the reverb and fx_active says %02X", fx_active());
        tap(B_GLO); tap(B_FX); tap(B_FX);               /* back to the effects' page, still playing */
        WANT(ui_view() == 10, "back from SONG: not the effects' page (view %d)", ui_view());
        run(120);
        shot("fx-active");
        tap(B_PLAY); run(60);                           /* (stopped: the tail rings out on the page's marks) */
    }
    /* The LIMITER page (V_LIMIT, the M8's Limiter & Mix Scope view): SEL on the mixer's master row opens it, its
     * fields write the song (ATK here), HOME goes back to the mixer. A track's cell does not open it. */
    {
        tap(B_GLO); tap(B_FX);                          /* the mixer */
        WANT(ui_view() == 8, "the mixer: view %d", ui_view());
        turn(K_SELECT, -5); run(400); tap(B_SEL);       /* (a track's row: SEL does not leave the mixer) */
        WANT(ui_view() == 8, "SEL on a track's cell left the mixer (view %d)", ui_view());
        turn(K_SELECT, 5); run(400); tap(B_SEL);        /* the master row: MIX LIM DJF OTT */
        WANT(ui_view() == 16, "SEL on the master row: view %d, not the LIMITER page (16)", ui_view());
        uint8_t atk = prj.lim_atk;
        turn(K_SELECT, -9); turn(K_SELECT, 3);          /* MIX, SOFT CLIP, LIM, ATK */
        turn(K_K1, 1);
        WANT(prj.lim_atk == (uint8_t)(atk + 1), "K1 on ATK: %02X, not %02X", prj.lim_atk, (uint8_t)(atk + 1));
        shot("limiter");
        tap(B_HOME);
        WANT(ui_view() == 8, "HOME from the LIMITER page: view %d, not the mixer (8)", ui_view());
        turn(K_SELECT, -5); turn(K_SELECT, 5); run(400); tap(B_SEL);   /* (the master row again) */
        WANT(ui_view() == 16, "SEL on the master row again: view %d", ui_view());
        khold(P_SHIFT); key(P_LEFT); krel(P_SHIFT);     /* the pad's SHIFT + LEFT: back */
        WANT(ui_view() == 8, "SHIFT + LEFT from the LIMITER page: view %d, not the mixer (8)", ui_view());
        prj.lim_atk = atk;
    }
    /* The system settings (V_SETTINGS): the M8's page, as the FM-1 can give it. Two GLOs from anywhere (the
     * second one from PROJECT, where the first leads) reach it, and GLO comes back; the theme and the keys'
     * preview apply at once, the record settles to the flash a moment after the turn; ABOUT asks and shows,
     * and ERASE wipes everything this test has made -- last, so a power-on after it is factory. */
    {
        player_stop(); run(600);                        /* stopped, and the tails left to die */
        for (int i = 0; i < F8_INSTS; i++) prj.insts[i].rev = 0;   /* (nothing under the keys' check but the keys) */
        memset(prj.vol_track, 0xFF, sizeof prj.vol_track);   /* (the mixer's checks above left TRACK 1 at 00) */
        prj.vol_main = 0xFF;                       /* (and the help walk's last command went into a phrase the
                                                    * song later played: whatever it set, the keys' check needs
                                                    * the master back up -- it took VMV with the 2026-12-04 grid) */
        run(2000);
        player_peak_clear();
        key(1); run(300);
        player_view_t pk; player_view(&pk);
        WANT(pk.mix_peak > 0, "the keys' preview sounds at all (peak %d)", pk.mix_peak);
        /* the rest key is never a note, on any page */
        run(1500);
        player_peak_clear();
        key(26); run(300);
        player_view(&pk);
        WANT(pk.mix_peak == 0, "the rest key sounded (peak %d)", pk.mix_peak);
        /* the keys take the cursor's track's fader, as a note from that track does (they were 0 dB whatever the
         * mixer said, 2026-11-29): at 00 a key is silent */
        run(1500);                                      /* (its release left to die) */
        prj.vol_track[0] = 0;
        player_peak_clear();
        key(1); run(300);
        player_view(&pk);
        WANT(pk.mix_peak == 0, "TRACK 1's fader at 00: a key on track 1 still sounds (peak %d)", pk.mix_peak);
        run(1500);
        memset(prj.vol_track, 0xFF, sizeof prj.vol_track);

        tap(B_GLO);                                     /* from wherever the test ended: PROJECT */
        WANT(ui_view() == 7, "GLO: PROJECT (view %d)", ui_view());
        tap(B_GLO);                                     /* the second: the settings' page */
        WANT(ui_view() == 12, "two GLOs: SETTINGS (view %d)", ui_view());
        shot("settings");
        turn(K_SELECT, -20);                            /* the cursor's top: THEME */

        /* the theme: stepped, the palette at once, held at its ends */
        settings.theme = 0; settings_dirty();
        turn(K_K1, 4);
        WANT(settings.theme == 4 && ui_theme() == 4, "K1: theme %d, palette %d, want 4/4", settings.theme, ui_theme());
        turn(K_K1, 30);
        WANT(settings.theme == SET_THEMES - 1, "K1 to the ceiling: %d, want %d", settings.theme, SET_THEMES - 1);
        turn(K_K1, -20);
        WANT(settings.theme == 0, "held at the floor: %d, want 0", settings.theme);
        shot("settings-theme");

        /* the theme page: SEL on THEME opens it; a color edited copies the preset into CUSTOM and shows it;
         * HOME comes back, and a preset picked again leaves the custom colors be */
        tap(B_SEL);
        WANT(ui_view() == V_THEME, "SEL on THEME: view %d, want the theme page %d", ui_view(), V_THEME);
        shot("theme-page");
        turn(K_SELECT, 1);                              /* ROLE */
        turn(K_K1, 1);                                  /* role 01 (BLUE) */
        turn(K_SELECT, 1);                              /* RED: K1 red, K2 green, K3 blue */
        turn(K_K1, 5);
        WANT(settings.theme == SET_THEMES - 1 && settings.custom_set == 1 && ui_theme() == SET_THEMES - 1,
             "a color edit: theme %d, custom made %d, palette %d (want CUSTOM)", settings.theme, settings.custom_set, ui_theme());
        WANT(settings.custom[1][0] == 0x4C + 5 && settings.custom[1][1] == 0x5C && settings.custom[1][2] == 0xD0,
             "the edited color: %02X%02X%02X, want 515CD0 (DEFAULT's blue, red up 5)", settings.custom[1][0], settings.custom[1][1], settings.custom[1][2]);
        WANT(settings.custom[2][1] == 0xAA && settings.custom[15][0] == 0xF4,
             "the rest of the custom theme is DEFAULT's: %02X %02X", settings.custom[2][1], settings.custom[15][0]);
        turn(K_K2, -0x10);                              /* green down 16 on the same role */
        WANT(settings.custom[1][1] == 0x4C, "K2 on the page: green %02X, want 4C", settings.custom[1][1]);
        shot("theme-page-custom");
        tap(B_HOME);
        WANT(ui_view() == 12, "HOME from the theme page: view %d, want SETTINGS", ui_view());
        turn(K_SELECT, -20);
        tap(B_SEL);
        WANT(ui_view() == V_THEME, "SEL on THEME again: view %d", ui_view());
        khold(P_SHIFT); key(P_LEFT); krel(P_SHIFT);     /* the pad's SHIFT + LEFT: back, as HOME */
        WANT(ui_view() == 12, "SHIFT + LEFT from the theme page: view %d, want SETTINGS", ui_view());
        turn(K_SELECT, -20);
        turn(K_K1, -20);                                /* a preset again */
        WANT(settings.theme == 0 && settings.custom[1][0] == 0x51, "a preset picked again: theme %d, custom red %02X (kept: 51)",
             settings.theme, settings.custom[1][0]);

        /* the keys' preview: ON makes a key sound, OFF makes it make none (the line's, as the M8 says) */
        turn(K_SELECT, 1);                              /* KEYS */
        settings.keys_on = 1; settings_dirty();
        player_peak_clear();
        key(1); run(300);
        player_view(&pk);
        WANT(pk.mix_peak > 0, "KEYS on: a key sounds (peak %d)", pk.mix_peak);
        turn(K_K1, -1);                                 /* OFF */
        WANT(settings.keys_on == 0, "K1: KEYS off, got %d", settings.keys_on);
        run(1500);                                      /* (the ON note's release, to die) */
        player_peak_clear();
        key(1); run(300);
        player_view(&pk);
        WANT(pk.mix_peak == 0, "KEYS off: a key makes no sound (peak %d)", pk.mix_peak);
        turn(K_K1, 1);                                  /* (on again) */

        /* the preview's volume and octave: the value, and the keys at once */
        turn(K_SELECT, 1);                              /* KEYS VEL */
        settings.keys_vol = 0x20; settings_dirty();
        turn(K_K1, 0x30);
        WANT(settings.keys_vol == 0x50, "K1: KEYS VEL %02X, want 50", settings.keys_vol);
        turn(K_SELECT, 1);                              /* KEYS OCT */
        settings.keys_oct = 4;
        turn(K_K1, -2);
        WANT(settings.keys_oct == 2 && ui_octave() == 2, "K1: KEYS OCT %d, the octave %d, want 2/2",
             settings.keys_oct, ui_octave());
        shot("settings-keys");

        /* a moment after the turn: the record settles, and a power-on finds it (the theme at zero again) */
        run(500);
        boot_blank(); run(SPLASH_MS + 300);
        WANT(settings.theme == 0 && settings.keys_on == 1 && settings.keys_vol == 0x50 && settings.keys_oct == 2,
             "a power-on keeps the settings: theme %d keys %d vol %02X oct %d",
             settings.theme, settings.keys_on, settings.keys_vol, settings.keys_oct);
        WANT(ui_theme() == 0 && ui_octave() == 2, "the page's values with it: %d %d", ui_theme(), ui_octave());

        /* ABOUT: SEL on its row opens the whole screen; HOME comes back */
        tap(B_GLO); tap(B_GLO);                         /* (the page again, the cursor at the top) */
        turn(K_SELECT, -20);
        turn(K_SELECT, 8);                              /* THEME KEYS VEL OCT CLICK LAYOUT METRONOME ERASE ABOUT */
        tap(B_SEL);
        run(300);
        shot("settings-about");
        tap(B_HOME);
        run(300);
        turn(K_SELECT, -20);
        WANT(settings.theme == 0, "and back on the page (theme %d)", settings.theme);

        /* ERASE DATA: SEL asks, SEL erases, a power-on is factory */
        turn(K_SELECT, 7);                              /* ERASE DATA */
        tap(B_SEL);                                     /* the question */
        run(300);
        shot("settings-erase");
        tap(B_SEL);                                     /* ERASE IT */
        run(800);
        save_slot_t L[SAVE_SLOTS_ALL];
        save_scan(L);
        int used = 0;
        for (int sl = 0; sl < SAVE_SLOTS_ALL; sl++) if (L[sl].used) used++;
        WANT(used == 0, "the projects' slots wiped (%d still used)", used);
        WANT(prj.name[0] == '-' && prj.tempo == 120, "the project new (name %s tempo %d)", prj.name, prj.tempo);
        WANT(settings.theme == 0 && settings.keys_on == 1 && settings.keys_vol == 0x60 && settings.keys_oct == 3,
             "the settings factory: theme %d keys %d vol %02X oct %d",
             settings.theme, settings.keys_on, settings.keys_vol, settings.keys_oct);
        boot_blank(); run(SPLASH_MS + 300);
        WANT(settings.theme == 0 && settings.keys_on == 1 && settings.keys_vol == 0x60 && settings.keys_oct == 3,
             "and a power-on after the wipe: factory (%d %d %02X %d)",
             settings.theme, settings.keys_on, settings.keys_vol, settings.keys_oct);
    }
    /* the big step on a knob: SEL held, or the pad's SHIFT (as EDIT + UP / DOWN on the pad): K1 on a phrase's note
     * moves it an octave */
    {
        model_new();
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0;
        prj.phrases[0].s[0].note = 48;
        while (ui_keys_mode() != 0) key(25);             /* (the pad on) */
        tap(B_SEQ); tap(B_EDIT);
        turn(K_SELECT, -20); turn(K_ALG, -20);
        khold(P_SHIFT); turn(K_K1, 1); krel(P_SHIFT);
        WANT(prj.phrases[0].s[0].note == 60, "SHIFT + K1 on a note: %d, not an octave up (60)", prj.phrases[0].s[0].note);
        press(B_SEL); turn(K_K1, -1); release(B_SEL); run(60);
        WANT(prj.phrases[0].s[0].note == 48, "SEL + K1 on a note: %d, not an octave down (48)", prj.phrases[0].s[0].note);
        turn(K_K1, 1);
        WANT(prj.phrases[0].s[0].note == 49, "K1 alone: %d, not a semitone up (49)", prj.phrases[0].s[0].note);
    }
    /* The sample bank, end to end through app.c: CLAIM, an upload (bank.c's own calls, as the transfer makes them),
     * the bank published to the sound at bank_init (app_init's bank_on_change), a SAMPLER on U01 sounds; the bank
     * erased: the note stops and U01 is empty again */
    {
        static uint8_t bk[BANK_DATA + 20 * BANK_BLOCK_BYTES];
        memset(bk, 0, sizeof bk);
        bank_hdr_t *h = (bank_hdr_t *)bk;
        memcpy(h->magic, "FM8S", 4); h->version = 1; h->count = 1; h->total = sizeof bk;
        memcpy(h->e[0].name, "NOISE", 5);
        h->e[0].off = BANK_DATA; h->e[0].len = 20 * BANK_BLOCK_BYTES; h->e[0].frames = 20 * BANK_BLOCK_FRAMES;
        h->e[0].rate = 44100; h->e[0].id = 0xABCD;
        srand(5);
        for (uint32_t a = BANK_DATA; a < sizeof bk; a++)   /* (noise: each block's state 0, step index 40) */
            bk[a] = (a - BANK_DATA) % BANK_BLOCK_BYTES < 4 ? ((a - BANK_DATA) % BANK_BLOCK_BYTES == 2 ? 40 : 0) : (uint8_t)rand();
        h->crc = bank_crc32(0, bk + BANK_DATA, sizeof bk - BANK_DATA);
        h->hcrc = bank_crc32(0, bk, offsetof(bank_hdr_t, hcrc));
        player_stop(); run(60);
        WANT(bank_claim() == BANK_OK && bank_file_begin(sizeof bk, 0) == BANK_OK, "bank: CLAIM or BEGIN refused");
        for (uint32_t a = BANK_DATA; a < sizeof bk; a += 256)
            WANT(bank_file_page(a, bk + a, sizeof bk - a < 256 ? sizeof bk - a : 256) == BANK_OK, "bank: page %X", a);
        WANT(bank_file_end(bk, sizeof(bank_hdr_t)) == BANK_OK && bank_usable(), "bank: END refused");
        WANT(!strcmp(snd_sample_name(SMP_BANK_FIRST), "U01 NOISE"), "bank: U01 is %s", snd_sample_name(SMP_BANK_FIRST));
        f8_inst_t *in = &prj.insts[0x20];
        model_inst_default(in, IT_SAMPLER);
        in->p[SP_SAMPLE] = SMP_BANK_FIRST; in->p[SP_PLAY] = SM_FWDLOOP; in->p[SP_SLICE] = 0;
        in->p[SP_SID] = 0xCD; in->p[SP_SID + 1] = 0xAB;
        in->mod[0].dest = MD_OFF;
        snd_note_on(1, in, 0x20, 48, 0x7F);
        int pk = 0;
        for (int i = 0; i < 100; i++) {
            app_audio(audio, PLAT_HALF); now_ms += 6; app_poll();
            for (int k = 0; k < PLAT_HALF * 2; k++) if (abs(audio[k]) > pk) pk = abs(audio[k]);
        }
        WANT(snd_active(1) && pk > 1000, "bank: U01 silent through app.c (peak %d)", pk);
        WANT(bank_erase() == BANK_OK, "bank: ERASE refused");
        run(60);
        WANT(!snd_active(1), "bank: erased, the note plays on");
        WANT(!strcmp(snd_sample_name(SMP_BANK_FIRST), "U01 ----"), "bank: erased, U01 is %s", snd_sample_name(SMP_BANK_FIRST));
        printf("bank: U01 through app.c, peak %d\n", pk);
    }
    /* SHIFT + PLAY from a phrase of a lower song row: the tracks with nothing on that row play the run they would be
     * looping (row 00's here), stopped and playing (queued) alike; a section (after an empty row) stays its own */
    {
        static f8_project_t keep;
        keep = prj;
        player_stop(); run(60);
        memset(prj.song, F8_NONE, sizeof prj.song);
        for (int c = 0x60; c < 0x66; c++) {
            memset(prj.chains[c].phrase, F8_NONE, sizeof prj.chains[c].phrase);
            prj.chains[c].phrase[0] = (uint8_t)c;
        }
        prj.song[0][0] = 0x60; prj.song[1][0] = 0x61; prj.song[2][0] = 0x62;
        prj.song[0][1] = 0x63;                          /* track 2: row 00 alone */
        prj.song[0][2] = 0x64; prj.song[1][2] = 0x65;   /* track 3: rows 00-01 */
        prj.song[4][0] = 0x60;                          /* (row 03 empty: a section of its own) */
        if (ui_keys_mode() != 0) { key(25); if (ui_keys_mode() != 0) key(25); }
        static const uint8_t ROW[4] = { 1, 2, 4, 0 };
        for (int q = 0; q < 3; q++)                     /* stopped; queued, LIVE QUANT a step; queued, at the phrase's end */
            for (int i = 0; i < 4; i++) {
                int R = ROW[i];
                prj.quantize = q == 1;
                tap(B_SEQ); turn(K_ALG, -20); turn(K_SELECT, -300); turn(K_SELECT, R);
                tap(B_EDIT);
                WANT(ui_view() == 2, "SHIFT + PLAY, row %d: not in PHRASE (view %d)", R, ui_view());
                if (q) { player_play_phrase(0, 0x60); run(60); }
                khold(P_SHIFT); key(P_PLAY); krel(P_SHIFT);
                player_view_t v; player_view(&v);
                for (int w = 0; w < 200 && v.mode != PM_SONG; w++) { run(30); player_view(&v); }   /* (a phrase: 2 s at 120) */
                int t2 = R < 4, t3 = R < 4, r3 = R == 1 ? 1 : 0;
                WANT(v.mode == PM_SONG && v.playing[0] && v.song_row[0] >= (R < 4 ? 0 : 4), "SHIFT + PLAY, row %d (queued %d): track 1 not playing (mode %d)", R, q, v.mode);
                WANT(v.playing[1] == t2 && (!t2 || v.song_row[1] == 0), "SHIFT + PLAY, row %d (queued %d): track 2 playing %d, row %d", R, q, v.playing[1], v.song_row[1]);
                WANT(v.playing[2] == t3 && (!t3 || v.song_row[2] == r3), "SHIFT + PLAY, row %d (queued %d): track 3 playing %d, row %d", R, q, v.playing[2], v.song_row[2]);
                WANT(v.song_row[0] == R, "SHIFT + PLAY, row %d (queued %d): track 1 on row %d", R, q, v.song_row[0]);
                WANT(!v.playing[3], "SHIFT + PLAY, row %d: track 4 plays, with no chain", R);
                player_stop(); run(60);
            }
        prj = keep;
    }
    /* the rest key deletes the row's note and its instrument, REC on and off; the next note that took it has it now */
    {
        static f8_project_t keep;
        keep = prj;
        player_stop(); run(60);
        prj.song[0][0] = 0x70; prj.chains[0x70].phrase[0] = 0x70;
        model_inst_default(&prj.insts[0x30], IT_WAVSYNTH);
        model_inst_default(&prj.insts[0x31], IT_WAVSYNTH);
        tap(B_SEQ); turn(K_SELECT, -300); turn(K_ALG, -20); tap(B_EDIT);
        WANT(ui_view() == 2, "REST: not in PHRASE (view %d)", ui_view());
        for (int off = 0; off < 2; off++) {
            f8_step_t *s = prj.phrases[0x70].s;
            for (int r = 0; r < F8_STEPS; r++) { s[r].note = s[r].inst = s[r].vel = F8_NONE; memset(s[r].fx, 0, sizeof s[r].fx); }
            s[0].note = 60; s[0].inst = 0x30; s[0].vel = 0x40; s[0].fx[0].cmd = FX_CUT; s[0].fx[0].val = 0x55;
            s[2].note = F8_NOTE_OFF;
            s[4].note = 62;                             /* (its instrument row 0's) */
            s[6].note = 64; s[6].inst = 0x31;
            if (off) { press(B_REC); run(600); release(B_REC); }
            turn(K_SELECT, -40);
            key(26);
            WANT(s[0].note == F8_NONE && s[0].inst == F8_NONE && s[0].vel == 0x40 && s[0].fx[0].cmd == FX_CUT && s[0].fx[0].val == 0x55,
                 "REST (REC off %d): row 0 note %02X inst %02X vel %02X", off, s[0].note, s[0].inst, s[0].vel);
            WANT(s[2].inst == F8_NONE && s[4].inst == 0x30 && s[6].inst == 0x31,
                 "REST (REC off %d): rows 2, 4, 6 on %02X %02X %02X, want FF 30 31", off, s[2].inst, s[4].inst, s[6].inst);
            turn(K_SELECT, -40); turn(K_SELECT, 4); key(26);
            WANT(s[4].note == F8_NONE && s[4].inst == F8_NONE && s[6].inst == 0x31, "REST (REC off %d): row 4 %02X %02X, row 6's instrument %02X",
                 off, s[4].note, s[4].inst, s[6].inst);
            if (off) { press(B_REC); run(600); release(B_REC); }
        }
        tap(B_SEQ);
        prj = keep;
    }
    /* SAMPLE steps over 14 (AMEN's, once), both ways, and round its ends */
    {
        static f8_project_t keep;
        keep = prj;
        player_stop(); run(60);
        tap(B_SEQ); tap(B_ENV); turn(K_SELECT, -40);
        f8_inst_t *in = &prj.insts[ui_inst()];
        model_inst_default(in, IT_SAMPLER);
        run(60);
        turn(K_SELECT, 4);              /* (rows: SCALE+TRP and TABLE TIC are one) */
        WANT(ui_view() == 4 && in->p[SP_SAMPLE] == 13, "SAMPLE: view %d, sample %d", ui_view(), in->p[SP_SAMPLE]);
        turn(K_K1, 1);  WANT(in->p[SP_SAMPLE] == SMP_BANK_FIRST, "SAMPLE up from KIT: %d, want U01", in->p[SP_SAMPLE]);
        turn(K_K1, -1); WANT(in->p[SP_SAMPLE] == 13, "SAMPLE down from U01: %d, want KIT", in->p[SP_SAMPLE]);
        for (int d = -1; d <= 1; d += 2)
            for (int i = 0; i < 40; i++) { turn(K_K1, d); WANT(in->p[SP_SAMPLE] != 14, "SAMPLE stopped on 14 (turning %d)", d); }
        tap(B_SEQ);
        prj = keep;
    }
    /* PAD CLICK: none on a press that sounds -- PLAY, and SEL alone on a phrase's row; the other presses click */
    {
        static f8_project_t keep;
        keep = prj;
        player_stop(); run(60);
        settings.pad_click = 9;
        prj.song[0][0] = 0x70; prj.chains[0x70].phrase[0] = 0x70;
        prj.phrases[0x70].s[0].note = 60; prj.phrases[0x70].s[0].inst = 0x30;
        model_inst_default(&prj.insts[0x30], IT_WAVSYNTH);
        tap(B_SEQ); turn(K_SELECT, -300); turn(K_ALG, -20);
        for (int k = 0; k < 3 && ui_keys_mode() != 0; k++) key(25);
        #define CLICKS(want, what, ...) do { clicks = 0; __VA_ARGS__; WANT(clicks == want, "PAD CLICK, %s: %d clicks, want %d", what, clicks, want); } while (0)
        CLICKS(1, "SEL in SONG", key(P_EDIT));
        tap(B_EDIT);
        WANT(ui_view() == 2, "PAD CLICK: not in PHRASE (view %d)", ui_view());
        for (int k = 0; k < 3 && ui_keys_mode() != 0; k++) key(25);
        turn(K_SELECT, -40); turn(K_ALG, -10);
        CLICKS(0, "SEL on a phrase row", khold(P_EDIT); WANT(snd_active(0), "SEL on a phrase row played nothing"); krel(P_EDIT));
        run(1000);
        /* the row at the press, the button's and the pad's; the release (a tap's, a hold's) plays nothing */
        for (int k = 0; k < 4; k++) {
            f8_step_t *st = &prj.phrases[0x70].s[0];
            player_stop(); run(1500);
            st->note = 60;
            if (k & 1) khold(P_EDIT); else press(B_SEL);
            WANT(snd_active(0) && snd_note(0) == 60, "%s pressed on a phrase row: not playing it", k & 1 ? "EDIT" : "SEL");
            if (k & 2) { run(2500); WANT(!snd_active(0), "SEL held: the row still sounds"); }
            st->note = 67;                              /* (a second play would be this one) */
            if (k & 1) krel(P_EDIT); else release(B_SEL);
            WANT(snd_note(0) != 67, "%s let go%s on a phrase row played it again", k & 1 ? "EDIT" : "SEL", k & 2 ? " after a hold" : "");
        }
        prj.phrases[0x70].s[0].note = 60;
        run(1000);
        CLICKS(1, "an arrow", key(P_DOWN));
        CLICKS(1, "SEL + an arrow", khold(P_EDIT); key(P_RIGHT); krel(P_EDIT));
        CLICKS(2, "SHIFT + SEL", khold(P_SHIFT); key(P_EDIT); krel(P_SHIFT));
        CLICKS(0, "PLAY, then PLAY", key(P_PLAY); run(60); key(P_PLAY));
        run(60);
        CLICKS(1, "SHIFT + PLAY", khold(P_SHIFT); key(P_PLAY); krel(P_SHIFT));
        player_stop(); run(60);
        CLICKS(2, "OPTION + PLAY (the solo)", khold(P_OPTION); khold(P_PLAY); krel(P_PLAY); krel(P_OPTION));
        player_all_on();
        tap(B_SEQ);
        prj = keep;
    }
    /* The tracks' meters: a key on INST. moves its track's (the cursor's, no other's), and every bar falls to nothing
     * once the sound is over -- a drum's or a one-shot's stood at its last block's level. The sends' tails too.
     * (A-4: KIT's RIM, a slice that ends loud) */
    {
        static f8_project_t keep;
        keep = prj;
        player_stop(); run(4000);
        enum { T = 6, A = 0x30 };
        static const uint8_t TYPE[3] = { IT_WAVSYNTH, IT_SAMPLER, IT_DRUMSYN };
        memset(prj.song, F8_NONE, sizeof prj.song);
        prj.song[0][T] = 0x70;
        memset(prj.chains[0x70].phrase, F8_NONE, sizeof prj.chains[0x70].phrase);
        prj.chains[0x70].phrase[0] = 0x70;
        for (int r = 0; r < F8_STEPS; r++) { prj.phrases[0x70].s[r].note = F8_NONE; prj.phrases[0x70].s[r].inst = F8_NONE; }
        prj.phrases[0x70].s[0].inst = A;
        for (int i = 0; i < 3; i++) {
            model_inst_default(&prj.insts[A], TYPE[i]);
            prj.insts[A].cho = prj.insts[A].del = prj.insts[A].rev = 0x80;
            tap(B_SEQ); turn(K_SELECT, -300); turn(K_ALG, -20); turn(K_ALG, T);
            tap(B_EDIT); tap(B_ENV);
            if (ui_keys_mode() != 0) { key(25); if (ui_keys_mode() != 0) key(25); }
            for (int drum = 0; drum < 2; drum++) {      /* a key on INST.; the track's own voice */
                player_view_t v;
                if (drum) player_preview_on_track(T, A, 57); else next_in.notes |= 1u << 4;
                int l = 0, lv = 0, n = 0, other = 0;
                for (int k = 0; k < 60; k++) {          /* (held past the hit's own end) */
                    run(6); player_view(&v);
                    if (v.levl[T] > l) l = v.levl[T];
                    if (v.level[T] > lv) lv = v.level[T];
                    if (v.note[T] != F8_NONE) n = v.note[T];
                    for (int t = 0; t < F8_TRACKS; t++) if (t != T && v.levl[t] > other) other = v.levl[t];
                }
                if (drum) player_preview(A, 57, 0); else next_in.notes &= ~(1u << 4);
                WANT(l > 0 && lv > 0 && n == 57 && !other, "meters, %s (own voice %d): bar %d, level %d, note %d, another track's %d",
                     f8_inst_type_name(TYPE[i]), drum, l, lv, n, other);
                int s = 0;
                do { run(1000); s++; player_view(&v); } while (s < 40 && (snd_active(T) || snd_active(SND_KEYS) || v.mix_l || v.mix_r));
                run(1500); player_view(&v);
                WANT(!v.levl[T] && !v.levr[T] && !v.mix_l && !v.mix_r, "meters, %s (own voice %d): %d s after, the bar stands at %d / %d, the mix at %d / %d",
                     f8_inst_type_name(TYPE[i]), drum, s, v.levl[T], v.levr[T], v.mix_l, v.mix_r);
            }
        }
        tap(B_SEQ);
        prj = keep;
    }
    /* REC off sounds what REC on does: the instrument, the note (a sliced SAMPLER's note is its slice) and the voice.
     * Track 8 on a phrase of its own; the instrument from a row above, then none named (the last one written) */
    {
        static f8_project_t keep;
        keep = prj;
        player_stop(); run(60);
        enum { R = 0x41, C = 0x70, P = 0x70, A = 0x30, B = 0x31 };
        model_inst_default(&prj.insts[A], IT_SAMPLER);   /* (KIT, SLICE ON) */
        model_inst_default(&prj.insts[B], IT_SAMPLER);
        for (int t = 0; t < F8_TRACKS; t++) prj.song[R][t] = F8_NONE;
        prj.song[R][7] = C;
        for (int r = 0; r < F8_STEPS; r++) prj.chains[C].phrase[r] = F8_NONE;
        prj.chains[C].phrase[0] = P;
        f8_step_t *s = prj.phrases[P].s, blank = s[0];
        blank.note = blank.inst = F8_NONE; memset(blank.fx, 0, sizeof blank.fx);
        int sc = prj.scale;
        for (int k = 0; k < 12; k++) prj.scales[sc].en[k] = k == 0 || k == 4 || k == 7;   /* (a triad: most keys snap) */
        if (ui_keys_mode() != 0) { key(25); if (ui_keys_mode() != 0) key(25); }
        tap(B_SEQ); turn(K_ALG, 20); turn(K_SELECT, -300); turn(K_SELECT, R);
        tap(B_EDIT);
        WANT(ui_view() == 2, "REC off = on: not in PHRASE (view %d)", ui_view());
        static const uint8_t KEYS[4] = { 0, 1, 3, 5 };
        s[0] = blank; key(0);                           /* (REC on to start with, whatever the session left) */
        if (s[0].note == F8_NONE) { press(B_REC); run(600); release(B_REC); }
        for (int cs = 0; cs < 4; cs++) {                /* bit 0: TRANSP and a transpose; bit 1: no instrument named */
            prj.insts[A].transp = prj.insts[B].transp = (uint8_t)(cs & 1);
            prj.transpose = (cs & 1) ? 3 : 0;
            int got[2][4][2];
            for (int on = 0; on < 2; on++) {
                if (!on) { press(B_REC); run(600); release(B_REC); }
                for (int k = 0; k < 4; k++) {
                    for (int r = 0; r < F8_STEPS; r++) s[r] = blank;
                    if (!(cs & 2)) s[0].inst = A;
                    turn(K_SELECT, -40); turn(K_ALG, -10);
                    f8_step_t was = s[0];
                    khold(KEYS[k]);
                    WANT(snd_active(7), "REC %s, case %d, key %d: the track's voice is silent", on ? "on" : "off", cs, KEYS[k]);
                    got[on][k][0] = snd_inst(7); got[on][k][1] = snd_note(7);
                    krel(KEYS[k]);
                    if (!on) WANT(!memcmp(&was, &s[0], sizeof was), "REC off, case %d: key %d wrote", cs, KEYS[k]);
                    else WANT(s[0].note < F8_NOTE_OFF, "REC on, case %d: key %d wrote nothing", cs, KEYS[k]);
                }
                if (!on) { press(B_REC); run(600); release(B_REC); }
            }
            for (int k = 0; k < 4; k++)
                WANT(got[0][k][0] == got[1][k][0] && got[0][k][1] == got[1][k][1],
                     "case %d, key %d: REC off plays inst %02X note %d, REC on inst %02X note %d", cs, KEYS[k],
                     got[0][k][0], got[0][k][1], got[1][k][0], got[1][k][1]);
        }
        prj = keep;
    }
    /* the computer keyboard's keys (plat.h's plain), the pad on, both layouts: only keys -- all of F-4 to A#-5 write
     * their notes, the I column's sixteen the bank's instruments; the same key not plain is the pad's as before */
    {
        static f8_project_t keep;
        keep = prj;
        const int layout = settings.pad_layout;
        player_stop(); run(60);
        prj.song[0][0] = 0x70; prj.chains[0x70].phrase[0] = 0x70;
        for (int i = 0; i < 16; i++) model_inst_default(&prj.insts[0x30 + i], IT_WAVSYNTH);
        f8_step_t *s = prj.phrases[0x70].s;
        while (ui_keys_mode() != 0) { next_in.buttons |= 1u << B_OCTM | 1u << B_OCTP; run(60); next_in.buttons = 0; run(60); }
        tap(B_SEQ); turn(K_SELECT, -300); turn(K_ALG, -20); tap(B_EDIT);
        turn(K_SELECT, -40); turn(K_ALG, -10);
        s[0].note = F8_NONE; key(0);                    /* (REC on: a key writes) */
        const int rec_was = s[0].note != F8_NONE;
        if (!rec_was) { press(B_REC); run(600); release(B_REC); }
        for (int w = 0; w < 2; w++) {
            settings.pad_layout = (uint8_t)w;
            for (int col = 0; col < 3; col += 2) {
                for (int r = 0; r < F8_STEPS; r++) { s[r].note = s[r].inst = s[r].vel = F8_NONE; memset(s[r].fx, 0, sizeof s[r].fx); }
                tap(B_SEQ); turn(K_SELECT, -300); turn(K_ALG, -20); tap(B_EDIT);
                for (int n = 0; n < (col ? 16 : 18); n++) {
                    turn(K_SELECT, -40); turn(K_ALG, -10); turn(K_ALG, col);
                    s[0].note = col ? 60 : F8_NONE; s[0].inst = 0x30;
                    next_in.plain = 1u << n; key(n); next_in.plain = 0; run(60);
                    if (col) WANT(s[0].inst == 0x30 + n, "a plain key %d on the I column (layout %d): instrument %02X", n, w, s[0].inst);
                    else WANT(s[0].note == key_note_of_test(n), "a plain key %d (layout %d): note %d, want %d", n, w, s[0].note, key_note_of_test(n));
                }
            }
            turn(K_SELECT, -40); turn(K_ALG, -10);
            s[0].note = F8_NONE;
            key(w ? 4 : 9);                             /* (DOWN) */
            WANT(s[0].note == F8_NONE, "the pad's DOWN wrote a note after the plain keys (layout %d)", w);
        }
        settings.pad_layout = (uint8_t)layout;
        if (!rec_was) { press(B_REC); run(600); release(B_REC); }   /* (as it was) */
        tap(B_SEQ);
        prj = keep;
    }
    printf("K1 + ENV first: 1:%02X/%02X/%02X 2:%02X/%02X/%02X\n", c0, p0, i0 & 0xFF, c1, p1, i1 & 0xFF);
    {
        ui_factory_reset(); settings_write();
        /* nothing saved: a new song, with where the help is over SONG until the help is opened */
        app_init(); run(SPLASH_MS + 300);
        shot("welcome");
        WANT(ui_view() == 0 && ui_welcome_shown() && save_current() < 0 && strncmp(prj.name, "F8-DEMO", 7),
             "a first power-on: view %d, welcome %d, song %.12s", ui_view(), ui_welcome_shown(), prj.name);
        turn(K_K3, 1); run(60);
        WANT(ui_welcome_shown(), "the welcome went before the help was opened");
        tap(B_EDIT); tap(B_SEQ);
        WANT(!ui_welcome_shown(), "the welcome covers a song with a chain");
        model_new();
        WANT(ui_welcome_shown(), "the welcome is not back on an empty song");
        press(B_HOME); run(700); release(B_HOME); run(60);
        shot("welcome-help");
        tap(B_SEQ); tap(B_SEQ);
        WANT(ui_view() == 0 && !ui_welcome_shown(), "the welcome stays after the help was opened (view %d)", ui_view());
        /* the demo song: PROJECT_008 of the LOAD list. PLAY hears it, HOME brings the song back; REC does not delete it;
         * SEL loads it (asking, with edits), on SONG; and a save over it asks, then is a project like any other */
        app_init(); run(SPLASH_MS + 300);
        tap(B_EDIT);
        press(B_SAVE); run(700); release(B_SAVE); turn(K_SELECT, 7); run(60);
        shot("load-demo");
        tap(B_PLAY); run(300);
        player_view_t dv; player_view(&dv);
        WANT(!strncmp(prj.name, "F8-DEMO", 7) && dv.mode != PM_STOP, "the demo previewed: %.12s, mode %d", prj.name, dv.mode);
        tap(B_HOME); run(500);
        WANT(strncmp(prj.name, "F8-DEMO", 7) && ui_unsaved(), "HOME after the demo's preview: %.12s", prj.name);
        press(B_SAVE); run(700); release(B_SAVE); turn(K_SELECT, 7);
        tap(B_REC); tap(B_SEL);                         /* (REC: only a note. SEL: asks, for the edits) */
        WANT(strncmp(prj.name, "F8-DEMO", 7), "the demo loaded over unsaved edits without asking");
        tap(B_SEL); run(400);
        shot("demo-loaded");
        WANT(!strncmp(prj.name, "F8-DEMO", 7) && ui_view() == 0 && !ui_unsaved() && save_current() == SAVE_DEMO_SLOT,
             "the demo loaded: %.12s, view %d, unsaved %u, slot %d", prj.name, ui_view(), (unsigned)ui_unsaved(), save_current());
        tap(B_PLAY); run(300); player_view(&dv);
        WANT(dv.mode != PM_STOP, "PLAY after the demo loaded plays nothing");
        tap(B_PLAY); run(100);
        tap(B_SAVE); tap(B_SEL);                        /* (on PROJECT_008: asks) */
        shot("save-over-demo");
        WANT(save_is_demo(SAVE_DEMO_SLOT), "SAVE took the demo's slot without asking");
        tap(B_SEL); run(500);
        WANT(!save_is_demo(SAVE_DEMO_SLOT), "a save over the demo was not written");
        save_delete(SAVE_DEMO_SLOT);
        ui_factory_reset(); settings_write(); app_init(); run(SPLASH_MS + 300);
        /* and its pad is WIDE's: SHIFT (21) + RIGHT (6) to CHAIN, + LEFT (2) back */
        WANT(settings.pad_layout == 1, "a factory FM-1's PAD LAYOUT is not WIDE (%d)", settings.pad_layout);
        khold(21); key(6); krel(21);
        WANT(ui_view() == 1, "WIDE: SHIFT + RIGHT from SONG went to view %d", ui_view());
        khold(21); key(2); krel(21);
        WANT(ui_view() == 0, "WIDE: SHIFT + LEFT from CHAIN went to view %d", ui_view());
    }
    {   /* BLUETOOTH and PAIRING, under CPU TEST: on a platform that has it (above: none, and no row of it) */
        memset(&fbt, 0, sizeof fbt);
        fbt.s.state = PLAT_BT_OFF;
        app_init(); run(SPLASH_MS + 300);
        player_view_t dv;
        WANT(!fbt.on && settings.bt_on == 0, "Bluetooth is on by itself");
        tap(B_GLO); tap(B_GLO); turn(K_SELECT, 11);     /* BLUETOOTH */
        shot("bt-off");
        turn(K_K1, 1);
        WANT(settings.bt_on == 1 && fbt.on == 1 && fbt.s.state == PLAT_BT_NEXT, "K1: BLUETOOTH %d, the platform's %d", settings.bt_on, fbt.on);
        shot("bt-next");
        run(500);
        fbt.runs = 1; fbt.s.state = PLAT_BT_VISIBLE;     /* the next power-on */
        strcpy(fbt.s.name, "F8 Tracker 1A2B");
        fbt.on = 0;
        app_init(); run(SPLASH_MS + 300);
        WANT(settings.bt_on == 1 && fbt.on == 1, "BLUETOOTH not kept over a power-on");
        tap(B_GLO); tap(B_GLO); turn(K_SELECT, 11);
        run(3000);
        shot("bt-waiting");
        memset(fbt.keep, 0x5A, sizeof fbt.keep);         /* someone pairs, the song playing */
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0; prj.phrases[0].s[0].note = 60; prj.phrases[0].s[0].inst = 0;
        tap(B_PLAY); run(200);
        player_view(&dv);
        WANT(dv.mode != PM_STOP, "PLAY on SETTINGS plays nothing");
        fbt.s.state = PLAT_BT_READY; fbt.s.paired = 1; fbt.due = 1;
        fbt.s.events = 100000000u; fbt.s.heard = 98700000u; fbt.s.bad = 1234567; fbt.s.lost = 2;
        run(500);
        shot("bt-connected");
        WANT(fbt.due, "the pairing written while the song plays");
        tap(B_PLAY); run(3000);
        WANT(!fbt.due && settings.bt[0] == 0x5A && settings.bt[PLAT_BT_KEEP - 1] == 0x5A, "the pairing not taken once stopped");
        shot("bt-figures");
        {   /* RUN ALL has Bluetooth's figures on its own page, the run's part of them alone */
            fbt.s.events = 100000u; fbt.s.heard = 90000u; fbt.s.bad = 500; fbt.s.lost = 2;
            turn(K_SELECT, -1); turn(K_K1, 1); tap(B_SEL);      /* CPU TEST: RUN ALL */
            run(1000);
            fbt.s.events += 5000u; fbt.s.heard += 4950u; fbt.s.bad += 12;
            run(66000);
            shot("runall-bt");
            tap(B_SEL); run(200);
            fbt.s.state = PLAT_BT_VISIBLE; fbt.s.lost = 2;
            tap(B_SEL); run(1000);
            fbt.s.lost = 3;
            run(66000);
            shot("runall-bt-lost");
            tap(B_SEL); run(200);
            fbt.s.state = PLAT_BT_READY;
        }
        memset(fbt.keep, 0, sizeof fbt.keep);
        app_init(); run(SPLASH_MS + 300);
        WANT(fbt.keep[0] == 0x5A && fbt.keep[PLAT_BT_KEEP - 1] == 0x5A, "the pairing not kept over a power-on");
        tap(B_GLO); tap(B_GLO); turn(K_SELECT, 12);     /* PAIRING */
        turn(K_K1, 1); tap(B_REC);
        WANT(!fbt.forgets && fbt.s.paired, "PAIRING is not SEL's alone");
        fbt.s.state = PLAT_BT_REFUSED;
        run(300);
        shot("bt-refused");
        tap(B_SEL);
        WANT(fbt.forgets == 1 && !fbt.s.paired, "SEL on PAIRING: forgotten %d times", fbt.forgets);
        run(600);
        WANT(settings.bt[0] == 0x5A && settings.bt[8] == 0, "the pairing still kept after it was forgotten");
        tap(B_SEL);
        WANT(fbt.forgets == 1, "SEL with nothing paired forgets again");
        settings.bt_on = 1; fbt.on = 1; fbt.s.paired = 1; fbt.keep[8] = 0xB5;
        ui_factory_reset();
        WANT(!settings.bt_on && !fbt.on && !fbt.s.paired && settings.bt[0] == 0x5A && settings.bt[8] == 0,
             "ERASE DATA: Bluetooth %d %d, paired %d, kept %02X %02X", settings.bt_on, fbt.on, fbt.s.paired, settings.bt[0], settings.bt[8]);
        WANT(ui_fields_dropped() == 0, "a page past its fields");
        fbt.s.state = PLAT_BT_NONE;
    }
    printf("flow: %s\n", fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
