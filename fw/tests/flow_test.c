/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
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
const uint8_t *plat_flash_ptr(uint32_t a) { (void)a; return 0; }
int plat_flash_read(uint32_t a, void *d, uint32_t n) { (void)a; (void)d; (void)n; return -1; }
int plat_flash_erase(uint32_t a) { (void)a; return -1; }
int plat_flash_prog(uint32_t a, const void *s, uint32_t n) { (void)a; (void)s; (void)n; return -1; }
uint32_t plat_fw_end(void) { return 0x50000; }
int plat_sysex_send(const uint8_t *m, uint32_t n) { (void)m; (void)n; return 0; }
int plat_battery(void) { return -1; }
void plat_fault(const char *why) { fprintf(stderr, "FAULT: %s\n", why); exit(2); }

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
enum { P_LEFT = 6, P_UP = 8, P_DOWN = 9, P_RIGHT = 12, P_HOME = 15, P_SHIFT = 16, P_EDIT = 17 };
static int key_note_of_test(int n) { return 53 + n; }   /* (OCT 3) */
static void key(int n) { next_in.notes |= 1u << n; run(60); next_in.notes &= ~(1u << n); run(60); }


#include "snd/voice.h"
static void dump(const char *what)
{
    player_view_t v; player_view(&v);
    printf("%-34s", what);
    for (int t = 0; t < 2; t++) {
        int c = prj.song[0][t], ph = c == FM8_NONE ? -1 : prj.chains[c].phrase[0];
        int in = -1;
        for (int k = 0; ph >= 0 && k < 16 && in < 0; k++) if (prj.phrases[ph].s[k].inst != FM8_NONE) in = prj.phrases[ph].s[k].inst;
        printf(" | T%d chain %02X phrase %02X inst %02X %-8s step %2d", t + 1, c, ph & 0xFF, in & 0xFF,
               in >= 0 && in < 128 ? fm8_inst_type_name(prj.insts[in].type) : "-", v.step[t]);
    }
    printf("\n");
}
int main(void)
{
    app_init(); run(50);
    /* track 1: SEL (chain), ARP (chain view), SEL (phrase), EDIT (phrase view), four notes */
    tap(B_SEL); tap(B_ARP); tap(B_SEL); tap(B_EDIT);
    key(0); key(4); key(7); key(12);
    tap(B_SEQ);
    /* track 2: one slot right, the same, then make its instrument a SAMPLER (drums) */
    turn(K_ALG, 1);
    tap(B_SEL); tap(B_ARP); tap(B_SEL); tap(B_EDIT);
    key(0); key(2); key(5);
    dump("after writing both phrases:");
    tap(B_ENV); turn(K_SELECT, -20); turn(K_K1, 2);    /* TYPE: WAVSYNTH -> SAMPLER */
    dump("after track 2's inst -> SAMPLER:");
    tap(B_SEQ);
    press(B_PLAY); release(B_PLAY); run(800);
    dump("playing the song:");
    int fails = 0;
#define WANT(c, ...) do { if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
    int c0 = prj.song[0][0], c1 = prj.song[0][1];
    WANT(c0 != FM8_NONE && c1 != FM8_NONE && c0 != c1, "the tracks share chain %02X", c0);
    int p0 = prj.chains[c0].phrase[0], p1 = prj.chains[c1].phrase[0];
    WANT(p0 != FM8_NONE && p1 != FM8_NONE && p0 != p1, "the tracks share phrase %02X", p0);
    int i0 = model_track_inst(0), i1 = model_track_inst(1);
    WANT(i0 >= 0 && i1 >= 0 && i0 != i1, "the tracks share instrument %02X", i0);
    WANT(prj.insts[i0].type == IT_WAVSYNTH, "track 1's instrument became %s", fm8_inst_type_name(prj.insts[i0].type));
    WANT(prj.insts[i1].type == IT_SAMPLER, "track 2's instrument is %s", fm8_inst_type_name(prj.insts[i1].type));
    player_view_t v; player_view(&v);
    WANT(v.mode == PM_SONG && v.step[0] > 0 && v.step[1] > 0, "not both tracks play (steps %d %d)", v.step[0], v.step[1]);
    /* SEL SEL in the song view: the last chain (reuse on purpose) */
    turn(K_ALG, 1);
    tap(B_SEL); next_in.buttons |= 1u << B_SEL; run(30); next_in.buttons &= ~(1u << B_SEL); run(30);
    WANT(prj.song[0][2] == c1, "SEL SEL put chain %02X, not the last (%02X)", prj.song[0][2], c1);
    /* all eight: tracks 3-8 built the same way (track 3's SEL SEL cell cleared first), the song played: eight
     * chains, eight phrases, eight instruments, each track on its own and playing */
    tap(B_PLAY); run(100);
    turn(K_ALG, -20);
    turn(K_ALG, 2);
    tap(B_REC);                         /* (clear the cell SEL SEL filled) */
    for (int t = 2; t < FM8_TRACKS; t++) {
        run(500);                       /* (no double taps between tracks) */
        tap(B_SEL); tap(B_ARP); tap(B_SEL); tap(B_EDIT);
        key(t); key(t + 3);
        tap(B_SEQ);
        turn(K_ALG, 1);
    }
    press(B_PLAY); release(B_PLAY); run(800);
    player_view(&v);
    for (int a = 0; a < FM8_TRACKS; a++) {
        int ca = prj.song[0][a], pa = ca == FM8_NONE ? FM8_NONE : prj.chains[ca].phrase[0], ia = model_track_inst(a);
        WANT(ca != FM8_NONE && pa != FM8_NONE && ia >= 0, "track %d: chain %02X phrase %02X inst %02X", a + 1, ca, pa, ia & 0xFF);
        WANT(v.step[a] > 0, "track %d does not play (step %d)", a + 1, v.step[a]);
        for (int b = 0; b < a; b++) {
            WANT(prj.song[0][b] != ca, "tracks %d and %d share chain %02X", b + 1, a + 1, ca);
            WANT(prj.chains[prj.song[0][b]].phrase[0] != pa, "tracks %d and %d share phrase %02X", b + 1, a + 1, pa);
            WANT(model_track_inst(b) != ia, "tracks %d and %d share instrument %02X", b + 1, a + 1, ia);
        }
    }
    printf("eight tracks:");
    for (int a = 0; a < FM8_TRACKS; a++)
        printf(" %d:%02X/%02X/%02X", a + 1, prj.song[0][a], prj.chains[prj.song[0][a]].phrase[0], model_track_inst(a));
    printf("  (chain/phrase/instrument)\n");

    /* as reported: K1 (not SEL) fills the cells, ENV before any note. Track 1 an FMSYNTH, track 2's new phrase:
     * ENV must open a free instrument (cursor on TYPE), not track 1's, and K1 must not reuse track 1's chain or
     * phrase */
    tap(B_PLAY); run(100);
    app_init(); run(600);
    tap(B_SEQ); turn(K_ALG, -20); turn(K_SELECT, -20);
    turn(K_K1, 1);                      /* chain */
    tap(B_ARP); turn(K_K1, 1);          /* phrase */
    tap(B_EDIT); tap(B_ENV);
    turn(K_K1, -10); turn(K_K1, IT_FMSYNTH);    /* TYPE: down to NONE, up to FMSYNTH */
    tap(B_EDIT); key(0); key(7);
    tap(B_SEQ); turn(K_ALG, 1);
    turn(K_K1, 1);
    tap(B_ARP); turn(K_K1, 1);
    tap(B_EDIT); tap(B_ENV);
    turn(K_K1, IT_SAMPLER);             /* from NONE (a free one), at TYPE */
    tap(B_EDIT); key(0); key(2);
    c0 = prj.song[0][0]; c1 = prj.song[0][1];
    WANT(c0 != FM8_NONE && c1 != FM8_NONE && c0 != c1, "K1: the tracks share chain %02X", c0);
    p0 = c0 == FM8_NONE ? FM8_NONE : prj.chains[c0].phrase[0];
    p1 = c1 == FM8_NONE ? FM8_NONE : prj.chains[c1].phrase[0];
    WANT(p0 != FM8_NONE && p1 != FM8_NONE && p0 != p1, "K1: the tracks share phrase %02X", p0);
    i0 = model_track_inst(0); i1 = model_track_inst(1);
    WANT(i0 >= 0 && i1 >= 0 && i0 != i1, "ENV first: the tracks share instrument %02X", i0);
    WANT(i0 >= 0 && prj.insts[i0].type == IT_FMSYNTH, "ENV first: track 1's instrument became %s",
         i0 < 0 ? "-" : fm8_inst_type_name(prj.insts[i0].type));
    WANT(i1 >= 0 && prj.insts[i1].type == IT_SAMPLER, "ENV first: track 2's instrument is %s",
         i1 < 0 ? "-" : fm8_inst_type_name(prj.insts[i1].type));
    /* a rest typed: key, the rest key (G5: OFF, on a row), key */
    p1 = prj.chains[prj.song[0][1]].phrase[0];
    for (int r = 0; r < 3; r++) prj.phrases[p1].s[r].note = FM8_NONE;
    turn(K_SELECT, -20);
    key(0); key(26); key(4);
    WANT(prj.phrases[p1].s[0].note != FM8_NONE && prj.phrases[p1].s[1].note == FM8_NOTE_OFF &&
         prj.phrases[p1].s[2].note < FM8_NOTE_OFF, "key REST key: %02X %02X %02X", prj.phrases[p1].s[0].note,
         prj.phrases[p1].s[1].note, prj.phrases[p1].s[2].note);
    /* the field cursor is a row/column one: PROJECT, TRACK 1, right (TRACK 5), down (TRACK 6), down to CHORUS (a
     * shorter row: the left) and up: the field above CHORUS (TRACK 4), not the one it came from */
    tap(B_GLO); turn(K_SELECT, -30);
    for (int i = 0; i < 8; i++) turn(K_SELECT, 1);      /* NAME (row 2), down eight rows: TRACK 1 (row 10) */
    turn(K_ALG, 1); turn(K_SELECT, 1);
    uint8_t v6 = prj.vol_track[5], v1 = prj.vol_track[1];
    turn(K_K1, -1);
    WANT(prj.vol_track[5] == (uint8_t)(v6 - 1) && prj.vol_track[1] == v1, "right then down: not TRACK 6 (T2 %02X T6 %02X)",
         prj.vol_track[1], prj.vol_track[5]);
    turn(K_SELECT, 3); turn(K_SELECT, -1);              /* TRACK 7, TRACK 8, CHORUS (col 0); up: TRACK 4, above it */
    uint8_t v4 = prj.vol_track[3];
    turn(K_K1, -1);
    WANT(prj.vol_track[3] == (uint8_t)(v4 - 1), "down to CHORUS and up: not TRACK 4, above it (%02X)", prj.vol_track[3]);
    /* the same with the arrow keys (outside the phrase view): up to NAME, D-5 down eight, F-5 right, D-5 down:
     * TRACK 6; B-4 left: TRACK 2 */
    for (int i = 0; i < 12; i++) key(8);                /* C#5: up to NAME */
    for (int i = 0; i < 8; i++) key(9);
    key(12); key(9);
    v6 = prj.vol_track[5];
    turn(K_K1, -1);
    WANT(prj.vol_track[5] == (uint8_t)(v6 - 1), "arrows: not TRACK 6 (%02X)", prj.vol_track[5]);
    key(6);
    v1 = prj.vol_track[1];
    turn(K_K1, -1);
    WANT(prj.vol_track[1] == (uint8_t)(v1 - 1), "arrow left: not TRACK 2 (%02X)", prj.vol_track[1]);
    /* the M8 pad: SHIFT + up from SONG is PROJECT; arrows to TRACK 1; EDIT + left -1, EDIT + down -16;
     * SHIFT + down: SONG, SHIFT + right twice: PHRASE */
    tap(B_SEQ);
    khold(P_SHIFT); key(P_UP); krel(P_SHIFT);
    for (int i = 0; i < 12; i++) key(P_UP);
    for (int i = 0; i < 8; i++) key(P_DOWN);
    prj.vol_track[0] = 0x80;
    khold(P_EDIT); key(P_LEFT); key(P_DOWN); krel(P_EDIT);
    WANT(prj.vol_track[0] == 0x80 - 1 - 16, "EDIT + arrows: TRACK 1 %02X, not 6F", prj.vol_track[0]);
    khold(P_SHIFT); key(P_DOWN); key(P_RIGHT); key(P_RIGHT); krel(P_SHIFT);
    /* in the phrase view: notes (key 0 writes); OCT- + OCT+: the pad (D-5 moves down, key 0 does not write);
     * again: notes */
    int pp = prj.song[0][1] == FM8_NONE ? FM8_NONE : prj.chains[prj.song[0][1]].phrase[0];   /* (the cursor: track 2, row 0) */
    WANT(pp != FM8_NONE, "SHIFT + arrows did not reach a phrase");
    if (pp != FM8_NONE) {
        for (int r = 0; r < 16; r++) prj.phrases[pp].s[r].note = FM8_NONE;
        turn(K_SELECT, -20);
        key(0);
        WANT(prj.phrases[pp].s[0].note < FM8_NOTE_OFF, "phrase view, notes: key 0 wrote nothing");
        press(B_OCTM); press(B_OCTP); release(B_OCTP); release(B_OCTM);
        key(P_DOWN); key(0);
        WANT(prj.phrases[pp].s[1].note == FM8_NONE && prj.phrases[pp].s[2].note == FM8_NONE,
             "phrase view, pad: a key wrote a note (%02X %02X)", prj.phrases[pp].s[1].note, prj.phrases[pp].s[2].note);
        press(B_OCTP); press(B_OCTM); release(B_OCTM); release(B_OCTP);
        key(0);
        WANT(prj.phrases[pp].s[2].note < FM8_NOTE_OFF, "back to notes: key 0 wrote nothing on row 2 (%02X)",
             prj.phrases[pp].s[2].note);
    }
    /* the pad's HOME: from SONG up to PROJECT (then the arrows and SEL + left edit TRACK 1 there) */
    tap(B_SEQ);
    key(P_HOME);
    for (int i = 0; i < 12; i++) key(P_UP);
    for (int i = 0; i < 8; i++) key(P_DOWN);
    prj.vol_track[0] = 0x80;
    khold(P_EDIT); key(P_LEFT); krel(P_EDIT);
    WANT(prj.vol_track[0] == 0x7F, "pad HOME from SONG: not PROJECT (TRACK 1 %02X)", prj.vol_track[0]);
    /* LIVE REC (on at first): track 2's phrase playing, a key lands on the step playing (or the next), not at the
     * cursor (row 0); REC + PLAY turns it off: then at the cursor */
    {
        tap(B_SEQ); turn(K_ALG, -20); turn(K_ALG, 1); turn(K_SELECT, -20);
        int lp = prj.chains[prj.song[0][1]].phrase[0];
        for (int r = 1; r < 16; r++) prj.phrases[lp].s[r].note = FM8_NONE;
        tap(B_ARP); tap(B_EDIT); turn(K_SELECT, -20);
        tap(B_PLAY); run(125 * 6 + 20);                  /* (a step is 125 ms at 120 BPM: into step 6) */
        player_view_t lv; player_view(&lv);
        int at = lv.step[1];
        key(5);
        int hit = -1, hits = 0;
        for (int r = 0; r < 16; r++) if (prj.phrases[lp].s[r].note == key_note_of_test(5)) { hit = r; hits++; }
        WANT(hits == 1 && hit >= at - 1 && hit <= at + 1 && hit != 0, "LIVE REC: the note on row %d (%d of them), playing step %d",
             hit, hits, at);
        press(B_REC); press(B_PLAY); release(B_PLAY); release(B_REC);   /* LIVE REC off (still playing) */
        prj.phrases[lp].s[hit < 0 ? 1 : hit].note = FM8_NONE;
        run(200);
        key(5);
        WANT(prj.phrases[lp].s[0].note == key_note_of_test(5), "LIVE REC off: not at the cursor (row 0: %02X)",
             prj.phrases[lp].s[0].note);
        player_view(&lv);
        WANT(lv.mode != PM_STOP, "REC + PLAY stopped the playing");
        tap(B_PLAY);
        press(B_REC); press(B_PLAY); release(B_PLAY); release(B_REC);   /* on again */
    }
    /* a new track's chain from its top: track 1's chain at row 3, then track 3's new chain: SEL makes its phrase
     * on row 0 */
    tap(B_SEQ); turn(K_ALG, -20); turn(K_SELECT, -20);
    tap(B_ARP); turn(K_SELECT, 3);
    tap(B_SEQ); turn(K_ALG, 2);
    run(500); tap(B_SEL); tap(B_ARP); tap(B_SEL);
    int c3 = prj.song[0][2];
    WANT(c3 != FM8_NONE && prj.chains[c3].phrase[0] != FM8_NONE && prj.chains[c3].phrase[3] == FM8_NONE,
         "the new chain's phrase not on row 0 (chain %02X)", c3);
    tap(B_EDIT);
    printf("K1 + ENV first: 1:%02X/%02X/%02X 2:%02X/%02X/%02X\n", c0, p0, i0 & 0xFF, c1, p1, i1 & 0xFF);
    printf("flow: %s\n", fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
