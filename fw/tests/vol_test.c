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
#include "snd/voice.h"
#include <math.h>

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

/* ---- the master's stage measured directly (player_master_block): a sine in, its level out ---- */
static int32_t mb[SND_BLOCK * 2];
/* the gain in dB at hz through the stage as the song's settings have it: a second to settle, the next half
 * second's peak */
static double stage_db(double hz, int amp)
{
    double ph = 0, pk = 0;
    for (int blk = 0; blk < 44100 * 3 / 2 / SND_BLOCK; blk++) {
        for (int i = 0; i < SND_BLOCK; i++) {
            int32_t x = (int32_t)(amp * sin(ph)); ph += 2 * M_PI * hz / 44100.0;
            mb[2 * i] = mb[2 * i + 1] = x;
        }
        player_master_block(mb);
        if (blk * SND_BLOCK > 44100)
            for (int i = 0; i < SND_BLOCK * 2; i++) if (fabs((double)mb[i]) > pk) pk = fabs((double)mb[i]);
    }
    return 20 * log10(pk / amp + 1e-9);
}
static int stage_fails;
#define STAGE(c, ...) do { if (!(c)) { stage_fails++; printf("FAIL master: "); printf(__VA_ARGS__); printf("\n"); } } while (0)
static void stage_tests(void)
{
    prj.lim = 0; prj.dj_res = 0x40; prj.dj_type = DJT_LPHP;
    /* the DJ filter. (It was a filter whose cutoff was a few hertz at any setting: the low-pass cut everything
     * 24-50 dB and the high-pass did nothing -- 2026-11-25. These measure the response itself.) */
    prj.djf = 0x40;                                 /* a low-pass at about 650 Hz */
    double lp_lo = stage_db(100, 8000), lp_hi = stage_db(8000, 8000);
    STAGE(lp_lo > -3 && lp_hi < -20, "LP 40: 100 Hz %.1f dB, 8 kHz %.1f dB", lp_lo, lp_hi);
    prj.djf = 0xC0;                                 /* a high-pass at about 650 Hz */
    double hp_lo = stage_db(100, 8000), hp_hi = stage_db(8000, 8000);
    STAGE(hp_lo < -20 && hp_hi > -3, "HP C0: 100 Hz %.1f dB, 8 kHz %.1f dB", hp_lo, hp_hi);
    prj.djf = 0x7F; double near_lo = stage_db(1000, 8000);
    prj.djf = 0x81; double near_hi = stage_db(1000, 8000);
    STAGE(fabs(near_lo) < 1 && fabs(near_hi) < 1, "beside 80 the sound is untouched: 7F %.1f dB, 81 %.1f dB at 1 kHz",
          near_lo, near_hi);
    prj.djf = 0x40; prj.dj_res = 0xFF; double res_pk = stage_db(651, 4000);
    prj.dj_res = 0x00; double res_0 = stage_db(651, 4000);
    STAGE(res_pk > 12 && res_0 < 0, "RES at the cutoff: FF %.1f dB, 00 %.1f dB", res_pk, res_0);
    prj.dj_res = 0x40;
    prj.dj_type = DJT_LPBS; prj.djf = 0xC0;         /* the upper half a band-stop at about 650 Hz */
    double bs_c = stage_db(651, 8000), bs_lo = stage_db(100, 8000), bs_hi = stage_db(8000, 8000);
    STAGE(bs_c < -20 && bs_lo > -3 && bs_hi > -3, "LP/BS C0: 651 Hz %.1f dB, 100 Hz %.1f, 8 kHz %.1f", bs_c, bs_lo, bs_hi);
    prj.djf = 0x40; double lpbs_lo = stage_db(8000, 8000);
    STAGE(lpbs_lo < -20, "LP/BS 40 is the low-pass: 8 kHz %.1f dB", lpbs_lo);
    prj.dj_type = DJT_BSHP; prj.djf = 0x40;         /* the lower half a band-stop now */
    double bh_c = stage_db(651, 8000), bh_hi = stage_db(8000, 8000);
    STAGE(bh_c < -20 && bh_hi > -3, "BS/HP 40: 651 Hz %.1f dB, 8 kHz %.1f", bh_c, bh_hi);
    prj.djf = 0xC0; double bshp_lo = stage_db(100, 8000);
    STAGE(bshp_lo < -20, "BS/HP C0 is the high-pass: 100 Hz %.1f dB", bshp_lo);
    for (int t = 0; t < DJT_COUNT; t++)             /* every setting, loud, at full resonance: bounded */
        for (int v = 0; v < 256; v += 15) {
            prj.dj_type = (uint8_t)t; prj.djf = (uint8_t)v; prj.dj_res = 0xFF;
            double d = stage_db(v < 0x80 ? 300 : 3000, 30000);
            STAGE(d < 30, "type %d DJF %02X RES FF: %.1f dB", t, v, d);
        }
    prj.djf = 0x80; prj.dj_type = DJT_LPHP; prj.dj_res = 0x40;

    /* the limiter: ATK 00 catches a peak where it lands -- the output never over the level (LIM 20: 10,240) */
    prj.lim = 0x20; prj.lim_atk = 0; prj.lim_rel = 0;
    double l = stage_db(200, 24000);
    int pk = (int)(24000 * pow(10, l / 20));
    STAGE(pk <= 10300, "LIM 20 ATK 00: a peak of %d (the level is 10240)", pk);
    /* REL: a loud second, then a quiet tone under the level: how far down is it 50 ms later? 4 ms lets it go,
     * 1000 ms still holds it */
    int quiet_after[2];
    for (int k = 0; k < 2; k++) {
        prj.lim_rel = k ? 0xFF : 0x01;
        stage_db(200, 30000);
        double ph = 0, qp = 0;
        for (int blk = 0; blk < 44100 / 20 / SND_BLOCK + 8; blk++) {
            for (int i = 0; i < SND_BLOCK; i++) { int32_t x = (int32_t)(4000 * sin(ph)); ph += 2 * M_PI * 200 / 44100.0; mb[2 * i] = mb[2 * i + 1] = x; }
            player_master_block(mb);
            if (blk * SND_BLOCK >= 44100 / 20 - SND_BLOCK * 4)
                for (int i = 0; i < SND_BLOCK * 2; i++) if (fabs((double)mb[i]) > qp) qp = fabs((double)mb[i]);
        }
        quiet_after[k] = (int)qp;
    }
    STAGE(quiet_after[0] > 3900 && quiet_after[1] < 3000, "REL: 50 ms after, the quiet tone at %d (REL 01) and %d (REL FF) of 4000",
          quiet_after[0], quiet_after[1]);
    prj.lim = 0; prj.lim_rel = 0;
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

    /* SOFT CLIP: loud, it shapes the peaks (the mix differs) and stays in range */
    prj.vol_track[0] = 0xFF; prj.vol_main = 0xFF;
    int sc0 = render_peak(1);
    prj.soft_clip = 1;
    int sc1 = render_peak(1);
    prj.soft_clip = 0;
    printf("soft clip: peak %d off, %d on\n", sc0, sc1);
    if (!(sc1 != sc0 && sc1 <= 32767)) return 1;

    stage_tests();
    printf("master stage: %s\n", stage_fails ? "FAILED" : "DJ filter (3 types, RES), limiter ATK / REL all pass");
    if (stage_fails) return 1;
    return 0;
}