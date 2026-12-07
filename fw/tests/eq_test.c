/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The main mix's 3-band EQ, measured. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "plat.h"
#include "seq/model.h"
#include "snd/voice.h"
#include "snd/eq.h"

uint32_t plat_ms(void) { return 0; }
uint32_t plat_us(void) { return 0; }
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

static int fails, checks;
static void ok(int cond, const char *what, long got, long want)
{
    checks++;
    if (cond) return;
    fails++;
    printf("  FAIL %s (got %ld, want %ld)\n", what, got, want);
}
#define OK(cond, what) ok((cond), (what), 0, 0)
#define NUM(cond, what, v) ok((cond), (what), (long)((v) * 1000), 0)
#define FR 16000
static int32_t outb[2 * FR];

static void band(int b, int16_t gain, uint16_t hz, uint8_t q, int type, int mode)
{
    for (int k = 0; k < EQ_BANDS; k++) {
        prj.eq_gain[k] = 0; prj.eq_freq[k] = 1000; prj.eq_q[k] = 0x40;
        prj.eq_type[k] = EQT_BELL; prj.eq_mode[k] = EQM_STEREO;
    }
    prj.eq_gain[b] = gain; prj.eq_freq[b] = hz; prj.eq_q[b] = q;
    prj.eq_type[b] = type; prj.eq_mode[b] = mode;
}

static int32_t peak(int hz, int mid_or_side)
{
    for (int i = 0; i < FR; i++) {
        double s = 8000 * sin(2 * M_PI * hz * i / PLAT_RATE);
        int32_t l = (int32_t)s;
        outb[2 * i] = l; outb[2 * i + 1] = mid_or_side ? l : -l;
    }
    for (int b = 0; b < FR / SND_BLOCK; b++)
        eq_mix(outb + (size_t)b * SND_BLOCK * 2, SND_BLOCK);
    int32_t p = 0;                       /* the steady state: the second half, past the last tone's ringing */
    for (int i = FR; i < FR * 2; i += 2) {
        int32_t a = outb[i] < 0 ? -outb[i] : outb[i];
        if (a > p) p = a;
    }
    return p;
}

int main(void)
{
    model_new();
    {   /* 0-dB bell passes exactly */
        for (int b = 0; b < EQ_BANDS; b++) prj.eq_gain[b] = 0, prj.eq_type[b] = EQT_BELL, prj.eq_mode[b] = EQM_STEREO;
        int32_t l = 12345, r = -6789;
        for (int i = 0; i < 200; i++) { outb[0] = l; outb[1] = r; eq_mix(outb, 1); l = outb[0]; r = outb[1]; }
        ok(l == 12345 && r == -6789, "three 0-dB bells: a sample in, the same sample out", l, 12345);
    }
    {   /* BELL: its peak is its gain */
        band(1, 600, 1000, 0x40, EQT_BELL, EQM_STEREO);
        double r1 = peak(1000, 0) / 8000.0;
        NUM(r1 > 1.90 && r1 < 2.10, "BELL +6 dB at its centre, want ~2000", r1);
        double r100 = peak(100, 0) / 8000.0, r10k = peak(10000, 0) / 8000.0;
        NUM(r100 > 0.97 && r100 < 1.03 && r10k > 0.97 && r10k < 1.03, "BELL flat away from its centre, want 1000", r100);
        int cdb = eq_cdb(1000);
        ok(cdb > 590 && cdb < 610, "the curve: +6 dB at the bell, want 600", cdb, 600);
    }
    {   /* LOWSHELF: its gain below the corner, flat above (Q 0x17 ~ 0.72: no overshoot at the corner) */
        band(0, 600, 100, 0x17, EQT_LOWSHELF, EQM_STEREO);
        double lo = peak(20, 0) / 8000.0, hi = peak(8000, 0) / 8000.0;
        NUM(lo > 1.90 && lo < 2.10, "LOWSHELF +6 dB below its corner, want ~2000", lo);
        NUM(hi > 0.97 && hi < 1.03, "LOWSHELF flat above its corner, want ~1000", hi);
    }
    {   /* HISHELF: flat below the corner, its gain above */
        band(2, 600, 2000, 0x17, EQT_HISHELF, EQM_STEREO);
        double up = peak(16000, 0) / 8000.0, dn = peak(30, 0) / 8000.0;
        NUM(up > 1.90 && up < 2.10, "HISHELF +6 dB above its corner, want ~2000", up);
        NUM(dn > 0.97 && dn < 1.03, "HISHELF flat below its corner, want ~1000", dn);
        int cdb = eq_cdb(16000);
        ok(cdb > 570 && cdb < 630, "the curve: +6 dB above the high shelf, want 600", cdb, 600);
    }
    {   /* LOWCUT: passband gain, other side eaten */
        band(0, 0, 100, 0x40, EQT_LOWCUT, EQM_STEREO);
        double pass = peak(1000, 0) / 8000.0, eat = peak(25, 0) / 8000.0;
        NUM(pass > 0.95 && pass < 1.05, "LOWCUT's passband is its gain (0 dB), want 1000", pass);
        NUM(eat < 0.32, "LOWCUT eats below its corner, want < 320", eat);
    }
    {   /* HICUT: passband is makeup gain, other side eaten */
        band(2, 0, 3000, 0x40, EQT_HICUT, EQM_STEREO);
        double keep = peak(100, 0) / 8000.0, cut = peak(10000, 0) / 8000.0;
        NUM(keep > 0.95 && keep < 1.05, "HICUT's passband is 0 dB, want 1000", keep);
        NUM(cut < 0.25, "HICUT eats above its corner, want < 250", cut);
    }
    {   /* BANDPASS: bump at centre */
        band(1, 600, 1000, 0x20, EQT_BANDPASS, EQM_STEREO);
        double mid = peak(1000, 0) / 8000.0, side = peak(100, 0) / 8000.0;
        NUM(mid > 1.5, "BANDPASS peaks at its centre, want > 1500", mid);
        NUM(side < 0.5, "BANDPASS quiet at its skirt, want < 500", side);
    }
    {   /* ALLPASS: flat everywhere */
        band(1, 0, 1000, 0x40, EQT_ALLPASS, EQM_STEREO);
        double a = peak(20, 0) / 8000.0, b2 = peak(1000, 0) / 8000.0, c = peak(16000, 0) / 8000.0;
        NUM(a > 0.97 && a < 1.03 && b2 > 0.97 && b2 < 1.03 && c > 0.97 && c < 1.03,
            "ALLPASS is flat at 20/1k/16k, want 1000", a < b2 ? (b2 < c ? c : b2) : (a < c ? c : a));
    }
    {   /* Modes */
        band(1, 600, 1000, 0x40, EQT_BELL, EQM_MID);
        double sd = peak(1000, 1) / 8000.0;
        double m = peak(1000, 0) / 8000.0;
        NUM(sd > 1.90 && sd < 2.10, "a MID band boosts a pure mid, want ~2000", sd);
        NUM(m < 1.06, "a MID band leaves a pure side alone, want 1000", m);
        band(1, 600, 1000, 0x40, EQT_BELL, EQM_SIDE);
        sd = peak(1000, 1) / 8000.0; m = peak(1000, 0) / 8000.0;
        NUM(m > 1.90 && m < 2.10, "a SIDE band boosts a pure side, want ~2000", m);
        NUM(sd < 1.06, "a SIDE band leaves a pure mid alone, want 1000", sd);
        band(1, 600, 1000, 0x40, EQT_BELL, EQM_LEFT);
        double lr = peak(1000, 0) / 8000.0;
        NUM(lr > 1.90 && lr < 2.10, "a LEFT band boosts the left, want ~2000", lr);
        {   /* right untouched */
            for (int i = 0; i < FR; i++) {
                double s = 8000 * sin(2 * M_PI * 1000 * i / PLAT_RATE);
                outb[2 * i] = (int32_t)s; outb[2 * i + 1] = (int32_t)s;
            }
            for (int b = 0; b < FR / SND_BLOCK; b++) eq_mix(outb + (size_t)b * SND_BLOCK * 2, SND_BLOCK);
            int32_t p = 0;
            for (int i = 160 * 2 + 1; i < FR * 2; i += 2) { int32_t a = outb[i] < 0 ? -outb[i] : outb[i]; if (a > p) p = a; }
            ok(p > 0.94 * 8000 && p < 1.06 * 8000, "a LEFT band leaves the right untouched, want ~8000", p, 8000);
        }
    }
    {   /* Extremes stay bounded */
        band(1, 1200, 1000, 127, EQT_BELL, EQM_STEREO);
        band(0, -1200, 50, 1, EQT_LOWSHELF, EQM_MID);
        band(2, 1200, 10000, 127, EQT_HISHELF, EQM_SIDE);
        for (int i = 0; i < FR * 2; i++) outb[i] = ((i * 7919) & 0x7FFF) - 16384;
        for (int b = 0; b < FR / SND_BLOCK; b++) eq_mix(outb + (size_t)b * SND_BLOCK * 2, SND_BLOCK);
        int32_t p = 0;
        for (int i = 0; i < FR * 2; i++) { int32_t a = outb[i] < 0 ? -outb[i] : outb[i]; if (a > p) p = a; }
        ok(p <= 262136 * 3, "the extremes stay bounded", p, 262136 * 3);
    }
    {   /* Silence after sound is silence: no limit cycle in a resonant band (the default low cut once hummed +-38) */
        band(0, 0, 50, 0x50, EQT_LOWCUT, EQM_STEREO);
        for (int i = 0; i < FR * 2; i++) outb[i] = ((i * 7919) & 0x7FFF) - 16384;
        for (int b = 0; b < FR / SND_BLOCK; b++) eq_mix(outb + (size_t)b * SND_BLOCK * 2, SND_BLOCK);
        int32_t p = 0;
        for (int sec = 0; sec < 3; sec++) {
            memset(outb, 0, sizeof outb);
            for (int b = 0; b < FR / SND_BLOCK; b++) eq_mix(outb + (size_t)b * SND_BLOCK * 2, SND_BLOCK);
        }
        for (int i = 0; i < FR * 2; i++) { int32_t a = outb[i] < 0 ? -outb[i] : outb[i]; if (a > p) p = a; }
        ok(p == 0, "a resonant LOWCUT's silence, a second on: exactly 0", p, 0);
    }
    {   /* The curve's axis: 20 hz to 20 khz, log, and eq_curve_x its inverse */
        ok(eq_curve_hz(0, 234) == 20, "the curve's first point: 20 hz", eq_curve_hz(0, 234), 20);
        ok(eq_curve_hz(233, 234) == 20000, "the curve's last point: 20 khz", eq_curve_hz(233, 234), 20000);
        int mid = eq_curve_hz(117, 234);    /* (sqrt(20 x 20000) = 632) */
        ok(mid > 620 && mid < 645, "the curve's middle: ~632 hz", mid, 632);
        int bad = 0;
        for (int i = 0; i < 234; i++) {     /* (within a point: at the bottom, whole hertz are ~0.6 hz apart points) */
            int d = eq_curve_x(eq_curve_hz(i, 234), 234) - i;
            if (d < -1 || d > 1) bad++;
        }
        ok(bad == 0, "eq_curve_x finds each point's own hertz, within a point", bad, 0);
        ok(eq_curve_x(5, 234) == 0 && eq_curve_x(30000, 234) == 233, "eq_curve_x clamps to the axis", eq_curve_x(5, 234), 0);
    }
    {   /* The curve says what the filter does: every shape, measured against eq_cdb (within 0.3 dB) */
        static const struct { int type; int16_t gain; uint16_t hz; uint8_t q; int probe; } C[] = {
            { EQT_BELL, -900, 300, 0x30, 300 }, { EQT_LOWSHELF, 800, 200, 0x17, 60 }, { EQT_HISHELF, -700, 3000, 0x17, 9000 },
            { EQT_LOWCUT, 300, 400, 0x17, 1500 }, { EQT_LOWCUT, 0, 400, 0x17, 200 }, { EQT_HICUT, 0, 2000, 0x40, 4000 },
            { EQT_BANDPASS, 0, 1000, 0x40, 1400 }, { EQT_ALLPASS, 500, 1000, 0x40, 3000 } };
        for (unsigned i = 0; i < sizeof C / sizeof C[0]; i++) {
            band(1, C[i].gain, C[i].hz, C[i].q, C[i].type, EQM_STEREO);
            const int got = (int)lround(2000 * log10(peak(C[i].probe, 0) / 8000.0)), want = eq_cdb(C[i].probe);
            char what[96];
            snprintf(what, sizeof what, "the curve matches the filter: type %d at %d hz (centi-dB)", C[i].type, C[i].probe);
            ok(got - want <= 30 && want - got <= 30, what, got, want);
        }
    }
    printf("eq: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
