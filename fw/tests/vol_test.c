/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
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

/* ---- the instrument's filter types and LIM's post-filter folds, on a WAVSYNTH sine (snd_render directly) ---- */
static int32_t vb[SND_BLOCK * 2];
/* a voice's level in dB against the same note with the filter off: a sine at note, the filter as given */
static int32_t voice_peak(int filter, int cutoff, int res, int lim, int amp, int note)
{
    f8_inst_t in;
    model_inst_default(&in, IT_WAVSYNTH);
    in.p[WP_SHAPE] = WS_SINE; in.filter = (uint8_t)filter; in.cutoff = (uint8_t)cutoff; in.res = (uint8_t)res;
    in.lim = (uint8_t)lim; in.amp = (uint8_t)amp; in.cho = in.del = in.rev = 0;
    in.mod[0].type = MT_ADSR; in.mod[0].dest = MD_VOL; in.mod[0].amt = 0xFF;   /* (held: full sustain, no decay) */
    in.mod[0].a = 0; in.mod[0].b = 0; in.mod[0].c = 0xFF; in.mod[0].d = 0;
    snd_init();
    snd_note_on(0, &in, 0, note, 0x7F);
    int32_t pk = 0;
    for (int b = 0; b < 44100 / 2 / SND_BLOCK; b++) {
        memset(vb, 0, sizeof vb);
        snd_render(vb, SND_BLOCK);
        if (b > 44100 / 4 / SND_BLOCK) for (int i = 0; i < SND_BLOCK * 2; i++) { int32_t a = vb[i] < 0 ? -vb[i] : vb[i]; if (a > pk) pk = a; }
    }
    return pk;
}
static double rel_db(int filter, int cutoff, int res, int note)
{
    int32_t off = voice_peak(FLT_OFF, cutoff, res, LIM_CLIP, 0, note), on = voice_peak(filter, cutoff, res, LIM_CLIP, 0, note);
    return 20 * log10((on + 1e-9) / (off + 1e-9));
}
static void filter_tests(void)
{

    /* CUTOFF 80 is about 580 Hz; notes 36 (65 Hz) and 108 (4.2 kHz) are three octaves either side */
    double zl_lo = rel_db(FLT_ZLP, 0x80, 0x00, 36), zl_hi = rel_db(FLT_ZLP, 0x80, 0x00, 108);
    STAGE(zl_lo > -3 && zl_hi < -20, "ZDF LP 80: 65 Hz %.1f dB, 4.2 kHz %.1f dB", zl_lo, zl_hi);
    double zh_lo = rel_db(FLT_ZHP, 0x80, 0x00, 36), zh_hi = rel_db(FLT_ZHP, 0x80, 0x00, 108);
    STAGE(zh_lo < -20 && zh_hi > -3, "ZDF HP 80: 65 Hz %.1f dB, 4.2 kHz %.1f dB", zh_lo, zh_hi);
    double zr = rel_db(FLT_ZLP, 0x80, 0xFF, 74);    /* (note 74: 587 Hz, at the cutoff: the peak) */
    STAGE(zr > 6, "ZDF LP RES FF near the cutoff: %.1f dB, not a peak", zr);
    int32_t top = voice_peak(FLT_ZLP, 0xFF, 0xFF, LIM_CLIP, 0, 120);
    STAGE(top > 0 && top < 32768 * 8, "ZDF LP at CUTOFF FF, RES FF: %d (silent or running away)", top);
    /* LP>HP: RES is the high-pass's cutoff -- 00 leaves the bass, C0 takes it */
    double lh0 = rel_db(FLT_LPHP, 0xE0, 0x00, 36), lh1 = rel_db(FLT_LPHP, 0xE0, 0xC0, 36), lhh = rel_db(FLT_LPHP, 0x60, 0x00, 108);
    STAGE(lh0 > -3 && lh1 < -15 && lhh < -15, "LP>HP: 65 Hz %.1f dB at RES 00, %.1f at C0; 4.2 kHz under CUTOFF 60 %.1f",
          lh0, lh1, lhh);
    /* POST:W1-W3: loud, each its own shape, none past full scale */
    int32_t p0 = voice_peak(FLT_LP, 0xFF, 0, LIM_POST, 0xFF, 48);
    int32_t w[3];
    for (int k = 0; k < 3; k++) w[k] = voice_peak(FLT_LP, 0xFF, 0, LIM_POSTW1 + k, 0xFF, 48);
    uint32_t sig[4] = { 0 };
    for (int k = 0; k < 4; k++) {                   /* (a render's signature: the shapes differ, not just the peaks) */
        f8_inst_t in; model_inst_default(&in, IT_WAVSYNTH);
        in.p[WP_SHAPE] = WS_SINE; in.filter = FLT_LP; in.cutoff = 0xFF; in.amp = 0xFF; in.cho = in.del = in.rev = 0;
        in.mod[0].type = MT_ADSR; in.mod[0].dest = MD_VOL; in.mod[0].amt = 0xFF; in.mod[0].a = 0; in.mod[0].b = 0; in.mod[0].c = 0xFF; in.mod[0].d = 0;
        in.lim = (uint8_t)(k ? LIM_POSTW1 + k - 1 : LIM_POST);
        snd_init(); snd_note_on(0, &in, 0, 48, 0x7F);
        for (int b = 0; b < 40; b++) { memset(vb, 0, sizeof vb); snd_render(vb, SND_BLOCK); for (int i = 0; i < SND_BLOCK * 2; i++) sig[k] = sig[k] * 31u + (uint32_t)vb[i]; }
    }
    STAGE(sig[0] != sig[1] && sig[1] != sig[2] && sig[2] != sig[3] && sig[1] != sig[3] && sig[0] != sig[2] && sig[0] != sig[3],
          "POST, POST:W1, W2, W3: two of them render the same");
    STAGE(p0 > 0 && w[0] > 0 && w[1] > 0 && w[2] > 0, "a POST LIM silent: %d %d %d %d", p0, w[0], w[1], w[2]);
    /* the LFO: a plain shape's FREQ counts in steps, its T shape's in ticks -- six times as many cycles at six
     * ticks a step (a square on the volume, counted as the level's flips over a second) */
    {
        int flips[2];
        for (int k = 0; k < 2; k++) {
            f8_inst_t in; model_inst_default(&in, IT_WAVSYNTH);
            in.p[WP_SHAPE] = WS_SINE; in.cho = in.del = in.rev = 0;
            in.mod[0].type = MT_ADSR; in.mod[0].dest = MD_VOL; in.mod[0].amt = 0x80; in.mod[0].a = 0; in.mod[0].b = 0; in.mod[0].c = 0xFF; in.mod[0].d = 0;
            in.mod[1].type = MT_OFF;
            in.mod[2].type = MT_LFO; in.mod[2].dest = MD_VOL; in.mod[2].amt = 0x7F; in.mod[2].a = k ? LFO_SQUUP_T : LFO_SQUUP;
            in.mod[2].b = LFO_FREE; in.mod[2].c = 0x40;
            in.mod[3].type = MT_OFF;
            snd_init(); snd_note_on(0, &in, 0, 69, 0x7F);
            int hi = -1; flips[k] = 0;
            for (int b = 0; b < 44100 / SND_BLOCK; b++) {
                memset(vb, 0, sizeof vb); snd_render(vb, SND_BLOCK);
                int32_t pk = 0; for (int i = 0; i < SND_BLOCK * 2; i++) { int32_t a = vb[i] < 0 ? -vb[i] : vb[i]; if (a > pk) pk = a; }
                int h = pk > 6000;
                if (hi >= 0 && h != hi) flips[k]++;
                hi = h;
            }
        }
        STAGE(flips[0] >= 2 && flips[1] >= flips[0] * 4, "LFO FREQ 40: %d flips a second in steps, %d in ticks (want ~6x)",
              flips[0], flips[1]);
    }
    /* Tracking's VEL TAKEOVER: the velocity no longer sets the volume (VELOCITY still does) */
    {
        int32_t lv[2][2];
        for (int src = 0; src < 2; src++)
            for (int vel = 0; vel < 2; vel++) {
                f8_inst_t in; model_inst_default(&in, IT_WAVSYNTH);
                in.p[WP_SHAPE] = WS_SINE; in.cho = in.del = in.rev = 0;
                in.mod[0].type = MT_ADSR; in.mod[0].dest = MD_VOL; in.mod[0].amt = 0xFF; in.mod[0].a = 0; in.mod[0].b = 0; in.mod[0].c = 0xFF; in.mod[0].d = 0;
                in.mod[1].type = MT_TRACK; in.mod[1].dest = MD_PAN; in.mod[1].src = (uint8_t)(src ? TRK_VELTO : TRK_VEL);
                in.mod[1].amt = 0; in.mod[1].b = 0; in.mod[1].c = 0xFF;
                in.mod[2].type = in.mod[3].type = MT_OFF;
                snd_init(); snd_note_on(0, &in, 0, 69, vel ? 0x7F : 0x20);
                int32_t pk = 0;
                for (int b = 0; b < 100; b++) { memset(vb, 0, sizeof vb); snd_render(vb, SND_BLOCK); if (b > 50) for (int i = 0; i < SND_BLOCK * 2; i++) { int32_t a = vb[i] < 0 ? -vb[i] : vb[i]; if (a > pk) pk = a; } }
                lv[src][vel] = pk;
            }
        STAGE(lv[0][0] * 2 < lv[0][1] && lv[1][0] == lv[1][1], "velocity 20 vs 7F: VELOCITY %d / %d, VEL TAKEOVER %d / %d",
              lv[0][0], lv[0][1], lv[1][0], lv[1][1]);
    }
    /* FMSYNTH's twelve operator shapes (SW6 and NOISE the last two): each sounds, and each its own */
    {
        uint32_t fs[12]; int quiet = 0, same = 0;
        for (int sh = 0; sh < 12; sh++) {
            f8_inst_t in; model_inst_default(&in, IT_FMSYNTH);
            in.p[FP_ALGO] = 10;                     /* (A+B+C+D: each operator heard as its own shape) */
            for (int o = 0; o < 4; o++) { in.p[FP_OP + o * FP_OP_SIZE + FP_OP_SHAPE] = (uint8_t)sh; in.p[FP_OP + o * FP_OP_SIZE + FP_OP_FB] = 0; }
            in.cho = in.del = in.rev = 0;
            in.mod[0].type = MT_ADSR; in.mod[0].dest = MD_VOL; in.mod[0].amt = 0xFF; in.mod[0].a = 0; in.mod[0].b = 0; in.mod[0].c = 0xFF; in.mod[0].d = 0;
            snd_init(); snd_note_on(0, &in, 0, 48, 0x7F);
            fs[sh] = 0; int32_t pk = 0;
            for (int b = 0; b < 60; b++) {
                memset(vb, 0, sizeof vb); snd_render(vb, SND_BLOCK);
                for (int i = 0; i < SND_BLOCK * 2; i++) { fs[sh] = fs[sh] * 31u + (uint32_t)vb[i]; int32_t a = vb[i] < 0 ? -vb[i] : vb[i]; if (a > pk) pk = a; }
            }
            if (pk < 200) { quiet++; printf("  FM shape %d: peak %d\n", sh, pk); }
            for (int k = 0; k < sh; k++) if (fs[k] == fs[sh]) { same++; printf("  FM shapes %d and %d render the same\n", k, sh); }
        }
        STAGE(!quiet && !same, "FMSYNTH's shapes: %d silent, %d the same as another", quiet, same);
    }
}

int main(void)
{
    boot_blank();
    model_inst_default(&prj.insts[0], IT_WAVSYNTH);
    prj.insts[0].p[WP_SHAPE] = WS_SAW; prj.insts[0].filter = FLT_LP; prj.insts[0].cutoff = 0x90; prj.insts[0].res = 0x60;
    prj.insts[0].mod[1].type = MT_AHD; prj.insts[0].mod[1].dest = MD_CUTOFF; prj.insts[0].mod[1].amt = 0x80; prj.insts[0].mod[1].c = 0x60;
    f8_phrase_t *p = &prj.phrases[0];
    static const int bass[16] = { 36, -1, 36, -1, 43, -1, 36, -1, 41, -1, 41, 43, 36, -1, 48, -1 };
    for (int i = 0; i < 16; i++) if (bass[i] >= 0) { p->s[i].note = (uint8_t)bass[i]; if (i == 0) p->s[i].inst = 0; }
    prj.chains[0].phrase[0] = 0;
    prj.song[0][0] = 0;
    for (int t = 1; t < F8_TRACKS; t++) prj.chains[t].phrase[0] = 0xFF;   /* empty: no other tracks */
    for (int t = 1; t < F8_TRACKS; t++) prj.song[0][t] = 0xFF;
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

    /* OTT's TIME and COLOR: each moves what OTT does (its floor), at both ends, and nothing runs away */
    {
        prj.ott = 0xFF;
        int f[4];
        prj.ott_time = 0x00; f[0] = render_floor(1);
        prj.ott_time = 0xFF; f[1] = render_floor(1);
        prj.ott_time = 0x80;
        prj.ott_color = 0x00; f[2] = render_floor(1);
        prj.ott_color = 0xFF; f[3] = render_floor(1);
        prj.ott_color = 0x80;
        int pk = render_peak(1);
        prj.ott = 0;
        printf("ott: TIME 00 / FF floor %d / %d, COLOR 00 / FF %d / %d, peak %d\n", f[0], f[1], f[2], f[3], pk);
        if (!(f[0] != f[1] && f[2] != f[3] && pk > 0 && pk <= 32767)) return 1;
    }

    /* SOFT CLIP: loud, it shapes the peaks (the mix differs) and stays in range */
    prj.vol_track[0] = 0xFF; prj.vol_main = 0xFF;
    int sc0 = render_peak(1);
    prj.soft_clip = 1;
    int sc1 = render_peak(1);
    prj.soft_clip = 0;
    printf("soft clip: peak %d off, %d on\n", sc0, sc1);
    if (!(sc1 != sc0 && sc1 <= 32767)) return 1;

    stage_tests();
    filter_tests();
    printf("master stage: %s\n", stage_fails ? "FAILED" : "DJ filter (3 types, RES), limiter ATK / REL all pass; the instrument's ZDF LP / HP, LP>HP, POST:W1-W3 too");
    if (stage_fails) return 1;
    return 0;
}