/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* SAMPLER on the host: each play mode, slices, the commands, then random settings for out-of-bounds reads (built
 * with the sanitizers).   sh fw/tests/run_sampler.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "snd/voice.h"
#include "snd/tables.h"
#include "snd/samples.h"
#include "plat.h"
#include "snd/macro.h"
#include "third_party/braids/fm8_rate.h"
#include <math.h>

#define S_KICK 0
#define S_RIM  4
#define S_HAT  5
#define S_KIT  13
#define KICK_LEN 10800                  /* samples.h: KICK's frames at 24 kHz */

uint32_t plat_us(void) { return 0; }   /* (snd_render times its stages for the CPU readout's split) */

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int32_t mix[SND_BLOCK * 2];
static fm8_inst_t in;

static void inst(int sample, int mode)
{
    model_inst_default(&in, IT_SAMPLER);
    in.p[SP_SLICE] = 0;
    in.p[SP_SAMPLE] = (uint8_t)sample;
    in.p[SP_PLAY] = (uint8_t)mode;
}
/* a block; its peak (left channel) */
static int32_t block(void)
{
    memset(mix, 0, sizeof mix);
    snd_render(mix, SND_BLOCK);
    int32_t pk = 0;
    for (int i = 0; i < SND_BLOCK; i++) { int32_t a = abs(mix[2 * i]); if (a > pk) pk = a; }
    return pk;
}
/* frames until the voice stops (cap: max) */
static int run_len(int note, int max)
{
    snd_init();
    snd_note_on(0, &in, 0, note, 0x7F);
    int f = 0;
    while (snd_active(0) && f < max) { block(); f += SND_BLOCK; }
    return f;
}
/* the peak over frames [from, from + n) of a note */
static int32_t peak_at(int note, int from, int n)
{
    snd_init();
    snd_note_on(0, &in, 0, note, 0x7F);
    int32_t pk = 0;
    for (int f = 0; f < from + n; f += SND_BLOCK) { int32_t p = block(); if (f >= from && p > pk) pk = p; }
    return pk;
}
static int near(int a, int b, int tol) { return abs(a - b) <= tol; }

int main(void)
{
    model_new();                        /* (the track volumes: snd_render multiplies by prj.vol_track, which a
                                         * bare prj leaves 0 - and VOL_DB_Q16[0] is silence) */
    /* the generated step constants are the 64-bit divides they stand for (gen_samples.py) */
    CHECK(SMP_ROOT_RECIP == (uint32_t)((1ull << 48) / NOTE_INC[48]), "SMP_ROOT_RECIP %u", SMP_ROOT_RECIP);
    for (int i = 0; i < SMP_COUNT; i++)
        CHECK(SMP_INFO[i].kstep == (uint32_t)(((uint64_t)SMP_INFO[i].rate << 48) / ((uint64_t)NOTE_INC[48] * PLAT_RATE)),
              "%s kstep %u", SMP_INFO[i].name, SMP_INFO[i].kstep);

    const int kick = KICK_LEN * 44100 / 24000;          /* 19,845 frames at C-4 */
    const int tol = 3 * SND_BLOCK;

    /* FWD: the hit once, then the voice ends */
    inst(S_KICK, SM_FWD);
    int n = run_len(48, 200000);
    CHECK(near(n, kick, tol), "FWD C-4 ran %d frames, the kick is %d", n, kick);
    n = run_len(60, 200000);
    CHECK(near(n, kick / 2, tol), "FWD C-5 ran %d frames, want %d", n, kick / 2);
    CHECK(peak_at(48, 0, 512) > 8000, "FWD starts quiet");

    /* REV: as long; starts at the quiet tail, ends at the loud attack */
    inst(S_KICK, SM_REV);
    n = run_len(48, 200000);
    CHECK(near(n, kick, tol), "REV ran %d frames, want %d", n, kick);
    CHECK(peak_at(48, 0, 512) < 4000, "REV starts loud: %d", peak_at(48, 0, 512));
    CHECK(peak_at(48, kick - 1024, 768) > 8000, "REV does not end loud");

    /* START / LENGTH: half the kick */
    inst(S_KICK, SM_FWD);
    in.p[SP_START] = 0x80;
    n = run_len(48, 200000);
    CHECK(near(n, kick / 2, tol), "START 80 ran %d, want %d", n, kick / 2);
    inst(S_KICK, SM_FWD);
    in.p[SP_LENGTH] = 0x7F;
    n = run_len(48, 200000);
    CHECK(near(n, kick / 2, tol), "LENGTH 7F ran %d, want %d", n, kick / 2);
    inst(S_KICK, SM_FWD);
    in.p[SP_START] = 0xFF; in.p[SP_LENGTH] = 0x00;     /* an empty region: a frame, then the end */
    n = run_len(48, 200000);
    CHECK(n <= 2 * SND_BLOCK, "START FF LENGTH 00 ran %d", n);

    /* the loops and ping-pongs go on, and still sound late */
    static const int loops[] = { SM_FWDLOOP, SM_REVLOOP, SM_FWDPP, SM_REVPP, SM_OSC, SM_OSCREV, SM_OSCPP, SM_REPPP,
                                 SM_BPMPP };
    for (unsigned k = 0; k < sizeof loops / sizeof *loops; k++) {
        inst(S_KICK, loops[k]);
        in.p[SP_LOOP] = 0x10;                           /* (the kick's body, loud) */
        in.p[SP_STEPS] = 2;
        n = run_len(48, 4 * kick);
        CHECK(n >= 4 * kick, "%s stopped at %d", fm8_play_name(loops[k]), n);
        int32_t pk = peak_at(48, 3 * kick, 4096);
        CHECK(pk > 1000, "%s silent late: %d", fm8_play_name(loops[k]), pk);
    }

    /* OSC: the loop region a cycle of the note: A-4 here (MIDI 57, 220 Hz) repeats every 200.45 frames */
    inst(S_KICK, SM_OSC);
    in.p[SP_LOOP] = 0x20; in.p[SP_LENGTH] = 0x2F;
    snd_init();
    snd_note_on(0, &in, 0, 57, 0x7F);
    static int32_t o[8192];
    for (int f = 0; f < 8192; f += SND_BLOCK) { block(); for (int i = 0; i < SND_BLOCK; i++) o[f + i] = mix[2 * i]; }
    double c200 = 0, c100 = 0, e = 0;
    for (int i = 1024; i < 7000; i++) { c200 += (double)o[i] * o[i + 200]; c100 += (double)o[i] * o[i + 100]; e += (double)o[i] * o[i]; }
    CHECK(e > 0 && c200 / e > 0.9 && c100 / e < c200 / e, "OSC not periodic at 200: %.2f (100: %.2f)", c200 / e, c100 / e);

    /* REPITCH: the region over STEPS steps (6 ticks a step, 919 frames a tick: 120 BPM at 44.1 kHz) */
    snd_init();
    snd_tick_frames(919u << 8);
    inst(S_KICK, SM_REPITCH);
    in.p[SP_STEPS] = 4;
    n = run_len(48, 200000);
    CHECK(near(n, 4 * 6 * 919, tol), "REPITCH 4 steps ran %d, want %d", n, 4 * 6 * 919);
    n = run_len(60, 200000);
    CHECK(near(n, 2 * 6 * 919, tol), "REPITCH C-5 ran %d, want %d (the note transposes)", n, 2 * 6 * 919);
    inst(S_KICK, SM_REPBPM);
    in.p[SP_STEPS] = 4;
    n = run_len(60, 200000);
    CHECK(near(n, 4 * 6 * 919, tol), "REP BPM C-5 ran %d, want %d (the note does not)", n, 4 * 6 * 919);
    inst(S_KICK, SM_REPREV);
    in.p[SP_STEPS] = 4;
    n = run_len(48, 200000);
    CHECK(near(n, 4 * 6 * 919, tol), "REP REV ran %d, want %d", n, 4 * 6 * 919);
    snd_tick_frames(1838u << 8);                        /* half the tempo: twice as long */
    inst(S_KICK, SM_REPITCH);
    in.p[SP_STEPS] = 4;
    n = run_len(48, 200000);
    CHECK(near(n, 4 * 6 * 1838, tol), "REPITCH at 60 BPM ran %d, want %d", n, 4 * 6 * 1838);
    snd_tick_frames(919u << 8);

    /* SLICE: KIT, F-4 (the keys' first) the kick, A-4 (slice 4) the rim, at their own pitch */
    inst(S_KIT, SM_FWD);
    in.p[SP_SLICE] = 1;
    n = run_len(53, 400000);
    CHECK(near(n, kick, tol), "KIT slice 0 ran %d, want %d", n, kick);
    n = run_len(57, 400000);
    CHECK(near(n, 1680 * 44100 / 24000, tol), "KIT slice 4 (RIM) ran %d", n);
    n = run_len(53 + 13, 400000);                       /* wraps to slice 0 */
    CHECK(near(n, kick, tol), "KIT slice 13 (wrapped) ran %d", n);
    in.p[SP_SLICE] = 0;                                 /* off: the whole kit */
    n = run_len(48, 1000000);
    CHECK(near(n, (int)(97680LL * 44100 / 24000), tol), "KIT whole ran %d", n);

    /* SLI: a slice now; STA: from there now */
    inst(S_KIT, SM_FWD);
    snd_init();
    snd_note_on(0, &in, 0, 48, 0x7F);
    snd_param(0, FX_SLI, 5);                            /* CL HAT */
    n = 0;
    while (snd_active(0) && n < 400000) { block(); n += SND_BLOCK; }
    CHECK(near(n, 1920 * 44100 / 24000, tol), "SLI 05 ran %d", n);
    inst(S_KICK, SM_FWD);
    snd_init();
    snd_note_on(0, &in, 0, 48, 0x7F);
    snd_param(0, FX_STA, 0xC0);
    n = 0;
    while (snd_active(0) && n < 400000) { block(); n += SND_BLOCK; }
    CHECK(near(n, kick / 4, tol), "STA C0 ran %d, want %d", n, kick / 4);

    /* RET: from the start again */
    inst(S_KICK, SM_FWD);
    snd_init();
    snd_note_on(0, &in, 0, 48, 0x7F);
    for (int f = 0; f < kick / 2; f += SND_BLOCK) block();
    snd_retrig(0, 0x7F);
    n = kick / 2;
    while (snd_active(0) && n < 400000) { block(); n += SND_BLOCK; }
    CHECK(near(n, kick / 2 + kick, tol), "RET mid-way ran %d, want %d", n, kick / 2 + kick);

    /* RET after a one-shot ended (a RIM shorter than the retrig): it plays again; SLI too */
    inst(S_RIM, SM_FWD);
    snd_init();
    snd_note_on(0, &in, 0, 48, 0x7F);
    for (n = 0; snd_active(0) && n < 100000; n += SND_BLOCK) block();
    CHECK(!snd_active(0), "RIM never ended");
    snd_retrig(0, 0x7F);
    CHECK(snd_active(0) && block() > 8000, "RET after the end is silent");
    for (n = 0; snd_active(0) && n < 100000; n += SND_BLOCK) block();
    snd_param(0, FX_SLI, 0);
    CHECK(snd_active(0) && block() > 8000, "SLI after the end is silent");
    snd_note_off(0);
    for (n = 0; snd_active(0) && n < 100000; n += SND_BLOCK) block();
    snd_retrig(0, 0x7F);
    CHECK(!snd_active(0), "RET after OFF plays");

    /* a key let go: a one-shot plays out, a loop stops */
    inst(S_KICK, SM_FWD);
    snd_init();
    snd_note_on(0, &in, 0, 48, 0x7F);
    block();
    snd_note_off(0);
    for (n = SND_BLOCK; snd_active(0) && n < 400000; n += SND_BLOCK) block();
    CHECK(near(n, kick, tol), "FWD cut by note off: ran %d, want %d", n, kick);
    inst(S_KICK, SM_FWDLOOP);
    snd_init();
    snd_note_on(0, &in, 0, 48, 0x7F);
    block();
    snd_note_off(0);
    for (n = SND_BLOCK; snd_active(0) && n < 400000; n += SND_BLOCK) block();
    CHECK(n <= 4 * SND_BLOCK, "FWDLOOP not stopped by note off: ran %d", n);

    /* DEGRADE: still the kick, coarser */
    inst(S_KICK, SM_FWD);
    in.p[SP_DEGRADE] = 0xFF;
    CHECK(peak_at(48, 0, 512) > 8000, "DEGRADE FF silent");

    /* random everything, modulated, over all voices: the sanitizers watch the reads */
    srand(1);
    for (int r = 0; r < 3000; r++) {
        int v = r % SND_VOICES;
        inst(rand() % snd_sample_count(), rand() % SM_MODES);
        for (int k = 1; k < SP_COUNT; k++) in.p[k] = (uint8_t)rand();
        in.p[SP_SLICE] &= 1;
        for (int m = 0; m < 4; m++) {
            in.mod[m].type = (uint8_t)(rand() % MT_COUNT);
            in.mod[m].dest = (uint8_t)(rand() % (MD_ENGINE + 4));
            in.mod[m].amt = (uint8_t)rand();
            in.mod[m].a = (uint8_t)(rand() % 10); in.mod[m].b = (uint8_t)(rand() % 4); in.mod[m].c = (uint8_t)rand();
        }
        snd_tick_frames((uint32_t)(100 + rand() % 4000) << 8);
        snd_note_on(v, &in, 0, rand() % 128, 1 + rand() % 127);
        if (rand() % 4 == 0) snd_param(v, FX_SLI, rand() & 255);
        if (rand() % 4 == 0) snd_param(v, FX_STA, rand() & 255);
        if (rand() % 4 == 0) snd_param(v, FX_PLY, rand() & 255);
        if (rand() % 8 == 0) snd_pitch(v, rand() % (140 * 256) - 1000);
        for (int b = rand() % 40; b > 0; b--) block();
    }

    /* MACROSYN (Braids at 44.1 kHz): the rescaled decays keep Braids' time constants (d/4096 a sample at 96 kHz) */
    static const int d96[] = { 3340, 3072, 4093, 1536, 1200 };
    const int d44[] = { BRAIDS_DECAY_3340, BRAIDS_DECAY_3072, BRAIDS_DECAY_4093, BRAIDS_DECAY_1536, BRAIDS_DECAY_1200 };
    for (int i = 0; i < 5; i++) {
        double t96 = -1.0 / (96000 * log(d96[i] / 4096.0)), t44 = -1.0 / (BRAIDS_SAMPLE_RATE * log(d44[i] / 4096.0));
        CHECK(fabs(t44 / t96 - 1) < 0.08, "decay %d: %.1f us at 96 kHz, %.1f us here", d96[i], t96 * 1e6, t44 * 1e6);
    }
    /* its pitch: SIN/TRI (3) at A-4 (MIDI 69) is 440 Hz: about 880 sign changes a second */
    model_inst_default(&in, IT_MACROSYN);
    in.p[XP_SHAPE] = 3; in.p[XP_TIMBRE] = 0; in.p[XP_COLOR] = 0;
    in.mod[0].dest = MD_OFF;            /* (the default envelope would close the volume within the second) */
    snd_init();
    snd_note_on(0, &in, 0, 69, 0x7F);
    int zc = 0, prev = 0;
    for (int f = 0; f < PLAT_RATE; f += SND_BLOCK) {
        block();
        for (int i = 0; i < SND_BLOCK; i++) { int x = mix[2 * i]; if ((x > 0) != (prev > 0) && f > 4096) zc++; prev = x; }
    }
    const int want = (int)(880.0 * (PLAT_RATE - 4096) / PLAT_RATE);   /* (counted after the first 4096 frames) */
    CHECK(zc > want * 98 / 100 && zc < want * 102 / 100, "SIN/TRI at A-4: %d sign changes, want ~%d", zc, want);
    /* every model, the lowest and highest notes, random TIMBRE and COLOR, REDUX and DEGRADE (the sanitizers watch) */
    srand(7);
    int silent = 0;
    for (int sh = 0; sh < MACRO_SHAPES; sh++)
        for (int k = 0; k < 4; k++) {
            int note = k == 0 ? 0 : k == 1 ? 127 : rand() % 128;
            model_inst_default(&in, IT_MACROSYN);
            in.p[XP_SHAPE] = (uint8_t)sh; in.p[XP_TIMBRE] = (uint8_t)rand(); in.p[XP_COLOR] = (uint8_t)rand();
            if (k == 3) { in.p[XP_REDUX] = (uint8_t)rand(); in.p[XP_DEGRADE] = (uint8_t)rand(); }
            snd_init();
            snd_note_on(0, &in, 0, note, 0x7F);
            int32_t pk = 0;
            for (int f = 0; f < 8192; f += SND_BLOCK) { int32_t q = block(); if (q > pk) pk = q; }
            if (k == 2 && pk < 100) silent++;
        }
    CHECK(silent < 6, "%d of %d MACROSYN models silent at a middle note", silent, MACRO_SHAPES);
    printf("macrosyn: %d models; at A-4 %d sign changes a second; %d quiet at a random note\n", MACRO_SHAPES, zc, silent);

    printf("sampler: %d samples, %s\n", snd_sample_count(), fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
