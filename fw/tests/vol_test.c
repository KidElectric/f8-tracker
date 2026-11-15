/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* The mixer's track volumes: a song with only track 0 plays; lowering its volume must lower the output. */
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

static int render_peak(int seconds)
{
    int halves = seconds * PLAT_RATE / PLAT_HALF;
    int16_t *buf = malloc((size_t)halves * PLAT_HALF * 4);
    int32_t peak = 0;
    for (int h = 0; h < halves; h++) {
        app_audio(buf + h * PLAT_HALF * 2, PLAT_HALF);
        now_ms += 6;
        if (h % 4 == 0) app_poll();
        for (int i = 0; i < PLAT_HALF * 2; i++) { int v = buf[h * PLAT_HALF * 2 + i]; if (v < 0) v = -v; if (v > peak) peak = v; }
    }
    free(buf);
    return peak;
}

int main(void)
{
    app_init();
    model_inst_default(&prj.insts[0], IT_WAVSYNTH);
    prj.insts[0].p[WP_SHAPE] = WS_SAW; prj.insts[0].filter = FLT_LP; prj.insts[0].cutoff = 0x90; prj.insts[0].res = 0x60;
    prj.insts[0].mod[1].type = MT_AHD; prj.insts[0].mod[1].dest = MD_CUTOFF; prj.insts[0].mod[1].amt = 0x80; prj.insts[0].mod[1].c = 0x60;
    fm8_phrase_t *p = &prj.phrases[0];
    static const int bass[16] = { 36, -1, 36, -1, 43, -1, 36, -1, 41, -1, 41, 43, 36, -1, 48, -1 };
    for (int i = 0; i < 16; i++) if (bass[i] >= 0) { p->s[i].note = (uint8_t)bass[i]; if (i == 0) p->s[i].inst = 0; }
    prj.chains[0].phrase[0] = 0;
    prj.song[0][0] = 0;
    for (int t = 1; t < FM8_TRACKS; t++) prj.chains[t].phrase[0] = 0xFF;   /* empty: no other tracks */
    for (int t = 1; t < FM8_TRACKS; t++) prj.song[0][t] = 0xFF;
    prj.tempo = 140;
    player_play_song(0);

    int hi = render_peak(1);
    prj.vol_track[0] = 0x10;
    int lo = render_peak(1);
    printf("vol hi peak %d, vol lo peak %d\n", hi, lo);
    return hi > 1000 && lo < hi / 2 ? 0 : 1;
}