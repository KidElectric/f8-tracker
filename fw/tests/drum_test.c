/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* DRUMSYN: a drum instrument on track 0 must produce sound when played. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "app.h"
#include "seq/model.h"
#include "seq/player.h"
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

int main(void)
{
    boot_blank();
    model_inst_default(&prj.insts[0], IT_DRUMSYN);
    prj.insts[0].p[0] = 0;             /* BASS DRUM */
    prj.insts[0].p[1] = 0x80;          /* DECAY */
    prj.insts[0].p[2] = 0x80;          /* TONE */
    prj.insts[0].p[3] = 0x80;          /* SNAP */
    prj.insts[0].p[4] = 0x80;          /* SWEEP */
    f8_phrase_t *p = &prj.phrases[0];
    p->s[0].note = 33;                 /* F-2: a bass drum */
    p->s[0].inst = 0;
    prj.chains[0].phrase[0] = 0;
    prj.song[0][0] = 0;
    for (int t = 1; t < F8_TRACKS; t++) { prj.chains[t].phrase[0] = 0xFF; prj.song[0][t] = 0xFF; }
    prj.tempo = 120;
    player_play_song(0);

    int halves = 2 * PLAT_RATE / PLAT_HALF;   /* 2 seconds */
    int16_t *buf = malloc((size_t)halves * PLAT_HALF * 4);
    int32_t peak = 0; long nz = 0;
    for (int h = 0; h < halves; h++) {
        app_audio(buf + h * PLAT_HALF * 2, PLAT_HALF);
        now_ms += 6;
        if (h % 4 == 0) app_poll();
        for (int i = 0; i < PLAT_HALF * 2; i++) { int v = buf[h * PLAT_HALF * 2 + i]; if (v < 0) v = -v; if (v > peak) peak = v; if (v) nz++; }
    }
    printf("drum peak %d, nonzero %ld of %ld\n", peak, nz, (long)halves * PLAT_HALF * 2);
    return peak > 1000 && nz > 1000 ? 0 : 1;
}