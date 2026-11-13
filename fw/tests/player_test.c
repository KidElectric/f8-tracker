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
    printf("player: %s\n", fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
