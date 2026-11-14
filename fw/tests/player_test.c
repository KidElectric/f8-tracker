/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* The player on the host: what a step's commands do and when.   sh fw/tests/run_player.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "app.h"
#include "seq/model.h"
#include "seq/player.h"
#include "snd/voice.h"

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

static int16_t buf[PLAT_HALF * 2];
static void frames(int n) { for (int f = 0; f < n; f += PLAT_HALF) { app_audio(buf, PLAT_HALF); now_ms += 6; } }

int main(void)
{
    app_init();
    model_inst_default(&prj.insts[0], IT_WAVSYNTH);
    /* TBL in a phrase: the table's first row on the same step, after the row's other commands */
    fm8_table_t *tb = &prj.tables[0x80];
    tb->s[0].fx[0].cmd = FX_VMV; tb->s[0].fx[0].val = 0x33;
    fm8_step_t *st = &prj.phrases[0].s[0];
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
    for (int i = 0; i < 16; i++) prj.tables[0x80].s[i].vel = FM8_NONE, prj.tables[0x81].s[i].vel = FM8_NONE;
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
    memset(&prj.phrases[1], FM8_NONE, sizeof prj.phrases[1]);
    for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[1].s[i].fx[k].cmd = FX_NONE;
    fm8_step_t *m = prj.phrases[1].s;
    m[0].note = 48; m[0].inst = 1; m[0].vel = 0x64;
    m[1].note = 50; m[1].fx[0].cmd = FX_CCB; m[1].fx[0].val = 0x10;
    m[2].note = FM8_NOTE_OFF;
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
    memset(&prj.phrases[2], FM8_NONE, sizeof prj.phrases[2]);
    for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) prj.phrases[2].s[i].fx[k].cmd = FX_NONE;
    prj.phrases[2].s[0].note = 60; prj.phrases[2].s[0].inst = 1;
    memset(prj.song, FM8_NONE, sizeof prj.song);
    for (int c = 0; c < 2; c++) memset(prj.chains[c].phrase, FM8_NONE, 16);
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
        fm8_phrase_t *ph = &prj.phrases[0x10 + t];
        memset(ph, FM8_NONE, sizeof *ph);
        for (int i = 0; i < 16; i++) { for (int k = 0; k < 3; k++) ph->s[i].fx[k].cmd = FX_NONE; ph->s[i].note = (uint8_t)(48 + i); }
        ph->s[0].inst = (uint8_t)(0x10 + t);
        memset(prj.chains[0x10 + t].phrase, FM8_NONE, 16); prj.chains[0x10 + t].phrase[0] = (uint8_t)(0x10 + t);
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
    printf("player: %d + %d MIDI messages; %s\n", total, mo_n, fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
