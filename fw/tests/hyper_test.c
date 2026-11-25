/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* HYPERSYN (PLAN.md, step 1): its oscillators sound, in stereo by WIDTH; each of its four knobs changes the sound;
 * the lowest and highest notes run clean; a voice that played it plays MACROSYN as a fresh one would (the
 * engines' shared scratch); and, with "bench", the host's time of PROJECT's CPU TEST songs against HARMONICS X8
 * (the FM-1's 56%: an estimate of HYPER X8's figure there).
 *   sh fw/tests/run_hyper.sh            the checks (ASan, UBSan)
 *   sh fw/tests/run_hyper.sh bench      the timing (-O2) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "plat.h"
#include "app.h"
#include "seq/model.h"
#include "seq/player.h"
#include "snd/voice.h"
#include "snd/macro.h"
#include "ui/ui.h"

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
#define WANT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define BLOCKS 64
static int32_t out[BLOCKS * SND_BLOCK * 2];

/* a note of in on voice 0 from a fresh start, BLOCKS blocks of it into out */
static void play(const fm8_inst_t *in, int note)
{
    snd_init();
    snd_note_on(0, in, 0, note, 0x7F);
    memset(out, 0, sizeof out);
    for (int b = 0; b < BLOCKS; b++) snd_render(out + b * SND_BLOCK * 2, SND_BLOCK);
}
static uint32_t sig(void) { uint32_t h = 2166136261u; for (unsigned i = 0; i < sizeof out / 4; i++) h = (h ^ (uint32_t)out[i]) * 16777619u; return h; }
static int lr_same(void) { for (int i = 0; i < BLOCKS * SND_BLOCK; i++) if (out[2 * i] != out[2 * i + 1]) return 0; return 1; }
static int32_t peak(void) { int32_t p = 0; for (unsigned i = 0; i < sizeof out / 4; i++) { int32_t a = abs(out[i]); if (a > p) p = a; } return p; }

static void hyper_inst(fm8_inst_t *in)
{
    model_inst_default(in, IT_HYPERSYN);
    in->mod[0].dest = MD_OFF;           /* (it sounds throughout) */
}

static void checks(void)
{
    fm8_inst_t in;
    hyper_inst(&in);
    play(&in, 57);
    WANT(peak() > 2000, "HYPERSYN at A-4: peak %d", (int)peak());
    WANT(!lr_same(), "WIDTH 80: the channels the same");
    in.p[HP_WIDTH] = 0;
    play(&in, 57);
    WANT(lr_same(), "WIDTH 00: the channels differ");
    printf("hyper: peak %d at A-4\n", (int)peak());
    /* each knob changes the render */
    static const struct { int p; const char *name; } K[] = {
        { HP_SHIFT, "SHIFT" }, { HP_SWARM, "SWARM" }, { HP_WIDTH, "WIDTH" }, { HP_SUBOSC, "SUBOSC" } };
    hyper_inst(&in);
    play(&in, 57);
    uint32_t base = sig();
    for (int k = 0; k < 4; k++) {
        fm8_inst_t t = in;
        t.p[K[k].p] = (uint8_t)(in.p[K[k].p] ^ 0xC0);
        play(&t, 57);
        WANT(sig() != base, "%s: no change in the render", K[k].name);
    }
    /* the extremes (the sanitizers watch): notes 0 and 127, every knob at 00 and FF; the engine's own output in
     * the 16-bit range (the filter off: at RES FF it rings past it on any engine, the mix's to clip), then the
     * filter and AMP at full for the sanitizers alone */
    for (int n = 0; n <= 127; n += 127)
        for (int x = 0; x <= 255; x += 255) {
            fm8_inst_t t = in;
            t.p[HP_SHIFT] = t.p[HP_SWARM] = t.p[HP_WIDTH] = t.p[HP_SUBOSC] = (uint8_t)x;
            play(&t, n);
            WANT(peak() <= 32768 && peak() > 500, "note %d, knobs %02X: peak %d", n, x, (int)peak());
            t.filter = FLT_LP; t.res = 0xFF; t.amp = 0xFF;
            play(&t, n);
        }
    /* MACROSYN after HYPERSYN on one voice renders as a fresh MACROSYN (the scratch made its oscillator again):
     * CSAW (Braids' analog oscillators: the scratch's first bytes, which HYPERSYN's state overlays) and HARMONICS */
    for (int shape = 0; shape <= 24; shape += 24) {
        fm8_inst_t m;
        model_inst_default(&m, IT_MACROSYN);
        m.p[XP_SHAPE] = (uint8_t)shape;
        m.mod[0].dest = MD_OFF;
        play(&m, 57);
        uint32_t fresh = sig();
        play(&in, 57);
        snd_kill(0);
        int32_t junk[SND_BLOCK * 2];
        for (int b = 0; b < 16 && snd_active(0); b++) snd_render(junk, SND_BLOCK);
        WANT(!snd_active(0), "HYPERSYN killed: still sounding");
        snd_note_on(0, &m, 0, 57, 0x7F);
        memset(out, 0, sizeof out);
        for (int b = 0; b < BLOCKS; b++) snd_render(out + b * SND_BLOCK * 2, SND_BLOCK);
        WANT(sig() == fresh, "MACROSYN %s after HYPERSYN: not as a fresh one renders", macro_shape_name(shape));
    }
}

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

/* PROJECT's CPU TEST number which, played: the host's seconds of app_audio per second of audio */
static double bench(int which, int *sounding, int nosends)   /* nosends: 1 the sends off, 2 the filter */
{
    ui_cpu_test(which);
    for (int t = 0; t < FM8_TRACKS; t++) {
        if (nosends & 1) prj.insts[t].cho = prj.insts[t].del = prj.insts[t].rev = 0;   /* (what the effects take) */
        if (nosends & 2) prj.insts[t].filter = FLT_OFF;     /* (what the filter takes: twice, a stereo engine) */
    }
    static int16_t buf[PLAT_HALF * 2];
    int halves = 20 * PLAT_RATE / PLAT_HALF;
    double spent = 0;
    for (int h = 0; h < halves; h++) {
        double t0 = now_s();
        app_audio(buf, PLAT_HALF);
        spent += now_s() - t0;
        now_ms += 6;
        if (h % 4 == 0) app_poll();
    }
    *sounding = 0;
    for (int t = 0; t < FM8_TRACKS; t++) *sounding += snd_active(t);
    return spent / 20.0;
}

int main(int argc, char **argv)
{
    app_init();
    if (argc > 1 && !strcmp(argv[1], "bench")) {
        static const struct { int ct; const char *name; } T[] = {
            { 1, "HARMONICS X8" }, { 2, "MACRO HEAVY X8" }, { 3, "ENGINES MIX" }, { 4, "HYPER X8" },
            { -4, "  sends off" }, { -8, "  + filter off" }, { -1, "HARM filter off" } };
        double harm = 0;
        for (int r = 0; r < 2; r++)     /* (twice: the first pass warms the host up) */
            for (unsigned i = 0; i < sizeof T / sizeof *T; i++) {
                int s;
                int ct = T[i].ct < 0 ? -T[i].ct : T[i].ct, off = T[i].ct == -4 ? 1 : T[i].ct == -8 ? 3 : T[i].ct == -1 ? 2 : 0;
                double x = bench(ct > 4 ? 4 : ct, &s, off);
                if (i == 0) harm = x;
                if (r) printf("%-15s %d tracks sounding  host %.2f%% of real time  %.2fx HARMONICS  -> FM-1 ~%.0f%%\n",
                              T[i].name, s, x * 100, x / harm, 56.0 * x / harm);
            }
        return 0;
    }
    checks();
    printf(fails ? "hyper: %d FAILED\n" : "hyper: all passed\n", fails);
    return fails ? 1 : 0;
}
