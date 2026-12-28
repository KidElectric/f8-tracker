/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The voices' split between the cores (snd/voice.c): whichever tracks core 2 renders, and in whichever order the two
 * cores come to their voices, the sound is the same bit for bit -- every engine, the sends, a stereo voice, the
 * filter, the keys' voice; the split that snd_split picks; and, with a clock that runs, a song all on tracks 1-4
 * shared by the two.
 *   sh fw/tests/run_split.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "app.h"
#include "seq/model.h"
#include "snd/voice.h"
#include "fx/fx.h"
#include "boot_blank.h"

static uint32_t now_ms, clock_us, clock_step;   /* (clock_step: what each read of the clock moves it on; 0: it stands) */
uint32_t plat_ms(void) { return now_ms; }
uint32_t plat_us(void) { return clock_us += clock_step; }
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


/* core 2: a voice job run when it is handed over (before core 1's voices), or at the wait (after them) */
static int later;
static void (*held_job)(uint32_t);
static uint32_t held_j, jobs, last_tracks;
void plat_c2_post(void (*job)(uint32_t), uint32_t j)
{
    if (j & PLAT_C2_VOICE_JOB) { jobs++; last_tracks = j & 0xFFu; }
    if (later && (j & PLAT_C2_VOICE_JOB)) { held_job = job; held_j = j; }
    else { clock_us -= clock_step; job(j); }     /* (begun the moment it is handed over) */
}
void plat_c2_wait(void) { if (held_job) { void (*f)(uint32_t) = held_job; held_job = 0; f(held_j); } }

static int fails;
#define WANT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define BLOCKS 600
static int32_t out[BLOCKS * SND_BLOCK * 2];

/* the nine voices, every engine among them, from a fresh start; split: 00-FF, -1 its own, -2 another each block */
static int all_hyper;                   /* (every voice HYPERSYN, none of which ends) */
static uint32_t render(int split, int sends, int tracks)
{
    static const uint8_t TYPES[SND_VOICES] = { IT_HYPERSYN, IT_MACROSYN, IT_SAMPLER, IT_DRUMSYN, IT_FMSYNTH, IT_WAVSYNTH,
                                            IT_HYPERSYN, IT_MACROSYN, IT_HYPERSYN };
    static const int16_t TRIAD[3] = { 0, 4 * 256, 7 * 256 };
    uint8_t TY[SND_VOICES];
    for (int v = 0; v < SND_VOICES; v++) TY[v] = all_hyper ? IT_HYPERSYN : TYPES[v];
    snd_init();
    fx_init();
    for (int v = 0; v < SND_VOICES; v++) {
        if (!(tracks >> v & 1)) continue;
        f8_inst_t in;
        model_inst_default(&in, TY[v]);
        in.mod[0].dest = MD_OFF;
        in.filter = v & 1 ? FLT_LP : FLT_HP; in.cutoff = 0x90; in.res = 0x60;
        in.amp = (uint8_t)(v * 8);
        if (sends) { in.cho = 0x40; in.del = 0x60; in.rev = 0x80; }
        if (TY[v] == IT_HYPERSYN) { in.p[HP_WIDTH] = v ? 0xC0 : 0; in.p[HP_SHAPE] = (uint8_t)v; in.p[HP_SWARM] = 0x80; }
        if (TY[v] == IT_MACROSYN) in.p[XP_SHAPE] = v == 1 ? 24 : 10;   /* (HARMONICS, SQR X3: none of Braids' noise,
                                                         * one stream for all its voices, taken in the order they run) */
        if (TY[v] == IT_SAMPLER) in.p[SP_SAMPLE] = 13;
        snd_note_on(v, &in, v, 45 + 3 * v, 0x7F);
        snd_chord(v, TRIAD, 3);
    }
    memset(out, 0, sizeof out);
    for (int b = 0; b < BLOCKS; b++) {
        snd_split_test = split == -2 ? (b * 37 + (b >> 3)) & 0xFF : split;
        if (b == BLOCKS / 2) for (int v = 0; v < SND_VOICES; v += 2) if (tracks >> v & 1) snd_retrig(v, 0x60);
        snd_render(out + b * SND_BLOCK * 2, SND_BLOCK);
    }
    snd_split_test = -1;
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < sizeof out / 4; i++) h = (h ^ (uint32_t)out[i]) * 16777619u;
    for (int v = 0; v < SND_VOICES; v++) {
        uint8_t l, r;
        snd_meter(v, &l, &r);
        h = (h ^ l ^ (uint32_t)r << 8 ^ (uint32_t)snd_active(v) << 16) * 16777619u;
    }
    return h;
}

static void same_sound(void)
{
    static const int S[] = { 0xF0, 0x00, 0xFF, 0x0F, 0xAA, 0x55, 0x01, 0x80, -1, -2 };
    uint32_t first[2];
    for (int sends = 0; sends < 2; sends++) {
        later = 0;
        const uint32_t want = first[sends] = render(0xF0, sends, 0x1FF);
        int32_t peak = 0;
        for (unsigned i = 0; i < sizeof out / 4; i++) if (abs(out[i]) > peak) peak = abs(out[i]);
        WANT(peak > 3000, "the voices do not sound (peak %d)", (int)peak);
        for (later = 0; later < 2; later++)
            for (unsigned i = 0; i < sizeof S / sizeof *S; i++)
                WANT(render(S[i], sends, 0x1FF) == want, "split %02X, core 2 %s, sends %d: another sound", S[i] & 0xFFF,
                     later ? "after" : "before", sends);
        clock_step = 7;                 /* its own split, by times: the same sound still */
        for (later = 0; later < 2; later++) WANT(render(-1, sends, 0x1FF) == want, "its own split, timed: another sound");
        clock_step = 0;
    }
    WANT(first[0] != first[1], "the sends are not heard: nothing checked of them");
    later = 0;
}

static uint32_t end_of(const uint32_t *c, uint32_t on, uint32_t m, uint32_t keys, uint32_t lag)
{
    uint32_t a = keys, b = lag;
    for (int i = 0; i < 8; i++) if (on >> i & 1) { if (m >> i & 1) b += c[i]; else a += c[i]; }
    return a > b ? a : b;
}
static int bits(uint32_t m) { int n = 0; for (; m; m &= m - 1) n++; return n; }
static void picks(void)
{
    uint32_t m;
    static const uint32_t EQ[8] = { 100, 100, 100, 100, 100, 100, 100, 100 };
    WANT(snd_split(EQ, 0xFF, 0, 0, 0xF0) == 0xF0, "eight equal tracks: moved");
    m = snd_split(EQ, 0xFF, 0, 0, 0x00);
    WANT(bits(m) == 4, "eight equal tracks: %02X", (unsigned)m);
    m = snd_split(EQ, 0x0F, 0, 0, 0xF0);
    WANT(bits(m & 0x0F) == 2 && (m & 0xF0) == 0xF0, "tracks 1-4 alone: %02X", (unsigned)m);
    static const uint32_t ONE[8] = { 400, 50, 50, 50, 50, 50, 50, 50 };
    m = snd_split(ONE, 0xFF, 0, 0, 0xF0);
    WANT(end_of(ONE, 0xFF, m, 0, 0) == 400, "one dear track: %02X ends at %u", (unsigned)m, (unsigned)end_of(ONE, 0xFF, m, 0, 0));
    m = snd_split(EQ, 0xFF, 300, 0, 0xF0);
    WANT(end_of(EQ, 0xFF, m, 300, 0) <= 600, "dear keys: %02X", (unsigned)m);
    m = snd_split(EQ, 0xFF, 0, 400, 0xF0);
    WANT(end_of(EQ, 0xFF, m, 0, 400) == 600, "core 2 late: %02X", (unsigned)m);
    static const uint32_t NEAR[8] = { 104, 100, 100, 100, 100, 100, 100, 98 };
    WANT(snd_split(NEAR, 0xFF, 0, 0, 0xF0) == 0xF0, "moved for next to nothing");
    WANT(snd_split(EQ, 0, 0, 0, 0xF0) == 0xF0, "nothing sounding: moved");
    uint32_t seed = 1, was = 0xF0;      /* any costs: never later than the split it had, nor past 7/6 of the best */
    for (int n = 0; n < 4000; n++) {
        uint32_t c[8], k, lag, on, best = ~0u;
#define RND() (seed = seed * 1664525u + 1013904223u, seed >> 16)
        for (int i = 0; i < 8; i++) c[i] = 1 + RND() % 4000;
        k = RND() & 1 ? RND() % 4000 : 0; lag = RND() % 3000; on = RND() & 0xFF;
        m = snd_split(c, on, k, lag, was);
        for (uint32_t x = 0; x < 256; x++) if (end_of(c, on, x, k, lag) < best) best = end_of(c, on, x, k, lag);
        const uint32_t e = end_of(c, on, m, k, lag);
        WANT(e <= end_of(c, on, was, k, lag), "a worse split than it had");
        WANT(e <= best * 5 / 4 + 1, "ends at %u, the best at %u", (unsigned)e, (unsigned)best);
        was = m;
    }
}

static void lopsided(void)
{
    all_hyper = 1;
    clock_step = 5;
    jobs = last_tracks = 0;
    render(-1, 0, 0x0F);
    WANT(jobs > BLOCKS / 2 && bits(last_tracks) == 2, "four tracks on 1-4: core 2 has %02X, %u jobs", (unsigned)last_tracks, (unsigned)jobs);
    later = 1; clock_step = 900;        /* core 2 very late for a spell, then in time: it gets tracks again */
    render(-1, 0, 0x0F);
    later = 0; clock_step = 5;
    jobs = last_tracks = 0;
    render(-1, 0, 0x0F);
    WANT(jobs > BLOCKS / 2 && bits(last_tracks) == 2, "after a late spell: core 2 has %02X, %u jobs", (unsigned)last_tracks, (unsigned)jobs);
    jobs = last_tracks = 0;
    render(-1, 0, 0x100);
    WANT(!jobs, "the keys alone: a job for core 2");
    clock_step = 0;
    all_hyper = 0;
}

int main(void)
{
    boot_blank();
    /* (before any time is seen: tracks 5-8, as ever) */
    render(-1, 0, 0xFF);
    WANT(last_tracks == 0xF0, "no times to go by: core 2 has %02X", (unsigned)last_tracks);
    same_sound();
    picks();
    lopsided();
    printf(fails ? "split: %d FAILED\n" : "split: all passed\n", fails);
    return fails ? 1 : 0;
}
