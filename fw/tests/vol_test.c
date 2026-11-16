/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* The mixer's track volumes: a song with only track 0 plays; lowering its volume must lower the output. Then the
 * master's own stage: the DJ filter away from 80 must change it, the limiter must hold a loud mix under its
 * level, and OTT must thicken it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "app.h"
#include "seq/model.h"
#include "seq/player.h"
#include "snd/tables.h"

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

static int render_floor(int seconds)     /* (the quiet half's own loudest: the floor OTT lifts) */
{
    int halves = seconds * PLAT_RATE / PLAT_HALF;
    int16_t *buf = malloc((size_t)halves * PLAT_HALF * 4);
    int32_t peak = 0;
    for (int h = 0; h < halves; h++) {
        app_audio(buf + h * PLAT_HALF * 2, PLAT_HALF);
        now_ms += 6;
        if (h % 4 == 0) app_poll();
        if (h < halves / 2) continue;
        for (int i = 0; i < PLAT_HALF * 2; i++) { int v = buf[h * PLAT_HALF * 2 + i]; if (v < 0) v = -v; if (v > peak) peak = v; }
    }
    free(buf);
    return peak;
}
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
    if (!(hi > 1000 && lo < hi / 2)) return 1;

    /* the taper (tables.h): a fader's, so a click is the same change everywhere. FF is 0 dB, every step about a
     * quarter of a dB, and the low end still has gain (a linear share used to leave the bottom half of the travel
     * silent, and the top hundredth of it louder than everything else) */
    {
        int bad = 0;
        double prev = VOL_DB_Q16[255] / 65536.0;
        for (int v = 254; v >= 1; v--) {
            double g = VOL_DB_Q16[v] / 65536.0;
            if (!(g > 0)) { bad = 1; printf("taper: value %02X is silent\n", v); break; }
            double step = 20.0 * __builtin_log(g / prev) / __builtin_log(10.0);
            if (step < -0.40 || step > -0.10) { bad = 1; printf("taper: %02X -> %02X is %.2f dB\n", v + 1, v, step); break; }
            prev = g;
        }
        if (bad) return 1;
        printf("taper: %.2f dB a click at FF, %.2f at 01\n",
               20.0 * __builtin_log((double)VOL_DB_Q16[254] / VOL_DB_Q16[255]) / __builtin_log(10.0),
               20.0 * __builtin_log((double)VOL_DB_Q16[1] / VOL_DB_Q16[2]) / __builtin_log(10.0));
        if (VOL_DB_Q16[0] != 0) { printf("taper: 00 must be silent\n"); return 1; }
    }

    /* the DJ filter: a low-pass well under the middle must take the bass's top away (the peak fell) */
    prj.vol_track[0] = 0xFF;
    prj.djf = 0x30;                                 /* (a low-pass: its cutoff under the note's harmonics) */
    int dj = render_peak(1);
    prj.djf = 0x80;                                 /* (off) */
    printf("dj low-pass peak %d, off peak %d\n", dj, hi);
    if (!(dj < hi)) return 1;

    /* the limiter: at its hardest the mix is held under about 24.5k */
    prj.lim = 0x20;
    int lim = render_peak(1);
    prj.lim = 0;
    printf("limiter peak %d\n", lim);
    if (!(lim <= 24600 && lim > 0)) return 1;

    /* OTT: mixed in, it changes the mix (what is loud pressed, what is quiet lifted: its peaks and its floor both
     * move) */
    int ott0 = render_floor(1);
    prj.ott = 0xFF;
    int ott1 = render_floor(1);
    prj.ott = 0;
    printf("ott off floor %d, on floor %d\n", ott0, ott1);
    if (!(ott1 != ott0)) return 1;
    return 0;
}