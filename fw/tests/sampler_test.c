/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* SAMPLER on the host: each play mode, slices, the commands, then random settings for out-of-bounds reads (built
 * with the sanitizers).   sh fw/tests/run_sampler.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "snd/voice.h"
#include "snd/tables.h"
#include "snd/samples.h"
#include "store/bank.h"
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
static f8_inst_t in;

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

/* ---- the sample bank: a bank in RAM (store/bank.h's layout), its ADPCM made here as the page will make it ---- */
static const int16_t ESTEP[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
    5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
    27086, 29794, 32767 };
static const int8_t EIDX[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
static int ima_enc(int x, int *pr, int *ix)  /* one frame: its nibble; the state moved as the decoder's */
{
    int st = ESTEP[*ix], d = x - *pr, n = 0, vp = st >> 3;
    if (d < 0) { n = 8; d = -d; }
    if (d >= st) { n |= 4; d -= st; vp += st; }
    st >>= 1;
    if (d >= st) { n |= 2; d -= st; vp += st; }
    st >>= 1;
    if (d >= st) { n |= 1; vp += st; }
    int y = *pr + (n & 8 ? -vp : vp);
    *pr = y > 32767 ? 32767 : y < -32768 ? -32768 : y;
    *ix += EIDX[n & 7];
    *ix = *ix < 0 ? 0 : *ix > 88 ? 88 : *ix;
    return n;
}
static uint8_t bimg[BANK_BYTES];
static uint32_t bat;                    /* the next free byte */
static int16_t udec[6][40000];          /* what each sample decodes to (the encoder's own state: the reference) */
/* sample k: frames of pcm, encoded at bat, its entry filled */
static void bank_add(int k, const char *name, const int16_t *pcm, int frames, int rate, uint16_t id)
{
    bank_hdr_t *h = (bank_hdr_t *)bimg;
    bank_entry_t *e = &h->e[k];
    memset(e, 0, sizeof *e);
    strncpy(e->name, name, BANK_NAME);
    e->off = bat; e->frames = (uint32_t)frames; e->rate = (uint16_t)rate; e->id = id;
    int pr = 0, ix = 0;
    for (int b = 0; b * BANK_BLOCK_FRAMES < frames; b++) {
        uint8_t *q = bimg + bat;
        q[0] = (uint8_t)pr; q[1] = (uint8_t)(pr >> 8); q[2] = (uint8_t)ix; q[3] = 0;
        memset(q + 4, 0, BANK_BLOCK_BYTES - 4);
        for (int j = 0; j < BANK_BLOCK_FRAMES; j++) {
            int f = b * BANK_BLOCK_FRAMES + j;
            int n = ima_enc(f < frames ? pcm[f] : 0, &pr, &ix);
            if (f < frames && k < 6) udec[k][f] = (int16_t)pr;
            q[4 + j / 2] |= (uint8_t)(j & 1 ? n << 4 : n);
        }
        bat += BANK_BLOCK_BYTES;
    }
    e->len = bat - e->off;
    if (h->count <= k) h->count = (uint8_t)(k + 1);
}
static int16_t tone[40000];
static void bank_make(void)
{
    memset(bimg, 0xFF, sizeof bimg);
    bank_hdr_t *h = (bank_hdr_t *)bimg;
    memset(h, 0, sizeof *h);
    memcpy(h->magic, "FM8S", 4); h->version = 1;
    bat = BANK_DATA;
    /* U01: 100 Hz at 24 kHz, 12000 frames (the last block part-filled), half scale */
    for (int i = 0; i < 12000; i++) tone[i] = (int16_t)(16000 * sin(2 * M_PI * 100 * i / 24000.0));
    bank_add(0, "Sine", tone, 12000, 24000, 0x1234);
    /* U02: a rising ramp in four even slices */
    for (int i = 0; i < 8000; i++) tone[i] = (int16_t)(i * 4 - 16000);
    bank_add(1, "ramp", tone, 8000, 24000, 0x2222);
    h->e[1].slices = 4;
    /* U03: a table of slices, out of order and past the end (the page's numbers: clamped) */
    for (int i = 0; i < 6000; i++) tone[i] = (int16_t)(8000 * sin(i * 0.05));
    bank_add(2, "TAB\x01\x7F", tone, 6000, 16000, 0x3333);
    h->e[2].slices = 4;
    h->e[2].slice_at = bat;
    static const uint32_t T[4] = { 3000, 100, 99999999u, 5999 };
    memcpy(bimg + bat, T, sizeof T);
    bat += 16;
    /* U04: noise as ADPCM (step indices over 88, any predictor) */
    bank_add(3, "JUNK", tone, 4000, 44100, 0x4444);
    srand(3);
    for (uint32_t a = h->e[3].off; a < h->e[3].off + h->e[3].len; a++) bimg[a] = (uint8_t)rand();
    /* U05: no frames (an empty slot) */
    bank_add(4, "EMPTY", tone, 0, 24000, 0x5555);
    /* U06: sampler_test's saw (integers only: bank_web_test.mjs makes the same) at 44.1 kHz, a step of 1 at C-4 */
    for (int i = 0; i < 12000; i++) tone[i] = (int16_t)(((i * 37) % 2000) * 16 - 16000);
    bank_add(5, "SAW", tone, 12000, 44100, 0x6666);
    h->total = bat;
}
static void inst_u(int u, int mode, uint16_t id)
{
    inst(SMP_BANK_FIRST + u, mode);
    in.p[SP_SID] = (uint8_t)id; in.p[SP_SID + 1] = (uint8_t)(id >> 8);
}
/* frames a note plays into o (its left channel), up to max: how many it sounded */
static int capture(int note, int32_t *o, int max)
{
    snd_init();
    snd_note_on(0, &in, 0, note, 0x7F);
    int f = 0;
    while (snd_active(0) && f + SND_BLOCK <= max) { block(); for (int i = 0; i < SND_BLOCK; i++) o[f + i] = mix[2 * i]; f += SND_BLOCK; }
    return f;
}
static int sign_changes(const int32_t *o, int from, int to)
{
    int n = 0;
    for (int i = from + 1; i < to; i++) n += (o[i] > 0) != (o[i - 1] > 0);
    return n;
}

static uint8_t js_saw[8192];
static uint32_t js_saw_n;               /* (main's argv[1]: bank.js's encoding of the saw; 0 none) */
static void bank_tests(void)
{
    static int32_t fw[60000], rv[60000], o[60000];
    const int len1 = 12000 * 44100 / 24000;             /* U01 at C-4: 22,050 frames */
    const int tol = 3 * SND_BLOCK;

    /* no bank: the slots are names, silent */
    snd_bank_set(0);
    CHECK(snd_sample_count() == 31, "sample count %d", snd_sample_count());
    CHECK(!strcmp(snd_sample_name(15), "U01 ----") && !strcmp(snd_sample_name(30), "U16 ----"), "empty names: %s", snd_sample_name(15));
    inst_u(0, SM_FWD, 0x1234);
    CHECK(run_len(48, 100000) <= SND_BLOCK, "a slot with no bank sounds");

    bank_make();
    snd_bank_set((const bank_hdr_t *)bimg);
    /* the encoder's frames decode back near the tone (the codec's error) */
    double err = 0, pw = 0;
    for (int i = 0; i < 12000; i++) { double t = 16000 * sin(2 * M_PI * 100 * i / 24000.0); err += (udec[0][i] - t) * (udec[0][i] - t); pw += t * t; }
    CHECK(err / pw < 0.001, "the test's ADPCM: noise %.4f of the tone", err / pw);
    CHECK(!strcmp(snd_sample_name(15), "U01 SINE"), "name %s", snd_sample_name(15));
    CHECK(!strcmp(snd_sample_name(16), "U02 RAMP"), "name %s", snd_sample_name(16));
    CHECK(!strcmp(snd_sample_name(17), "U03 TAB??"), "name %s (the font's letters only)", snd_sample_name(17));
    CHECK(!strcmp(snd_sample_name(19), "U05 ----") && !strcmp(snd_sample_name(21), "U07 ----"), "empty: %s", snd_sample_name(19));
    CHECK(snd_sample_slices(16) == 4 && snd_sample_slices(15) == 0, "slices");
    CHECK(snd_sample_id(15) == 0x1234 && snd_sample_id(19) == 0 && snd_sample_id(3) == 0, "ids");

    /* FWD: as long as the sample at its rate, at its pitch (100 Hz: 200 sign changes a second) */
    inst_u(0, SM_FWD, 0x1234);
    CHECK(!snd_sample_missing(&in), "U01 missing");
    int n = capture(48, fw, 60000);
    CHECK(near(n, len1, tol), "U01 FWD ran %d, want %d", n, len1);
    int sc = sign_changes(fw, 1000, 21000);
    CHECK(near(sc, 200 * 20000 / 44100, 3), "U01 FWD: %d sign changes, want ~%d", sc, 200 * 20000 / 44100);
    int32_t pk = 0;
    for (int i = 1000; i < 21000; i++) if (abs(fw[i]) > pk) pk = abs(fw[i]);
    CHECK(pk > 2000, "U01 FWD quiet: %d", pk);
    /* REV: the same frames backwards (each window decoded from its block's start) */
    inst_u(0, SM_REV, 0x1234);
    n = capture(48, rv, 60000);
    CHECK(near(n, len1, tol), "U01 REV ran %d", n);
    double d = 0, e = 0;
    for (int i = 2000; i < 20000; i++) { double a = fw[i], b = rv[len1 - 1 - i]; d += (a - b) * (a - b); e += a * a; }
    CHECK(e > 0 && d / e < 0.01, "U01 REV is not FWD backwards: %.4f", d / e);
    /* START 80: from frame 6000 (mid-block, random access), the same frames as FWD there */
    inst_u(0, SM_FWD, 0x1234);
    in.p[SP_START] = 0x80;
    n = capture(48, o, 60000);
    CHECK(near(n, len1 / 2, tol), "U01 START 80 ran %d", n);
    d = e = 0;
    for (int i = 1000; i < 10000; i++) { double a = fw[len1 / 2 + i], b = o[i]; d += (a - b) * (a - b); e += a * a; }
    CHECK(e > 0 && d / e < 0.01, "U01 START 80 is not FWD's second half: %.4f", d / e);
    /* the ping-pong goes on, sounding */
    inst_u(0, SM_REVPP, 0x1234);
    in.p[SP_LOOP] = 0x40;
    CHECK(run_len(48, 3 * len1) >= 3 * len1 && peak_at(48, 2 * len1, 4096) > 2000, "U01 REVPP stopped or silent");
    /* OSC over the whole sample at a high note: the step at its cap (8 frames a frame), sounding, in bounds */
    inst_u(0, SM_OSC, 0x1234);
    CHECK(peak_at(84, 4096, 4096) > 2000, "U01 OSC C-7 silent");

    /* even slices: F-4 the first quarter, G-4 the third */
    inst_u(1, SM_FWD, 0x2222);
    in.p[SP_SLICE] = 1;
    n = run_len(53, 100000);
    CHECK(near(n, 2000 * 44100 / 24000, tol), "U02 slice 0 ran %d", n);
    n = capture(55, o, 60000);
    CHECK(near(n, 2000 * 44100 / 24000, tol) && o[500] > 0, "U02 slice 2 ran %d, from %d (the ramp's upper half)", n, o[500]);
    /* a table's slices, clamped (100 before 3000, one past the end, 5999): each plays, none reads outside */
    inst_u(2, SM_FWD, 0x3333);
    in.p[SP_SLICE] = 1;
    for (int k = 0; k < 4; k++) { n = run_len(53 + k, 100000); CHECK(n >= SND_BLOCK && n < 20000, "U03 slice %d ran %d", k, n); }

    /* the wrong id (the slot rewritten with another sample): nothing, and INST. says MISSING */
    inst_u(0, SM_FWD, 0x9999);
    CHECK(snd_sample_missing(&in), "a wrong id not missing");
    CHECK(run_len(48, 100000) <= SND_BLOCK, "a wrong id sounds");
    inst_u(0, SM_FWD, 0);               /* SID 0 (set on a slot then empty): whatever is there */
    CHECK(!snd_sample_missing(&in) && run_len(48, 100000) > 10000, "SID 0 on U01: missing or silent");
    inst_u(4, SM_FWD, 0x5555);          /* no frames */
    CHECK(snd_sample_missing(&in) && run_len(48, 100000) <= SND_BLOCK, "an empty entry sounds");
    inst_u(9, SM_FWD, 0);               /* past the bank's count */
    CHECK(snd_sample_missing(&in) && run_len(48, 100000) <= SND_BLOCK, "a slot past the count sounds");
    inst(0, SM_FWD);
    CHECK(!snd_sample_missing(&in), "a built-in missing");

    /* the voice plays what the encoder reconstructed, frame for frame: U06 at a step of 1, against udec (a gain
     * fitted, the residual what is left; a decoder a frame off, or another header rule, leaves ~20 %) */
    inst_u(5, SM_FWD, 0x6666);
    in.mod[0].dest = MD_OFF;
    n = capture(48, o, 60000);
    double sxy = 0, syy = 0, sxx = 0;
    for (int i = 1000; i < 4000; i++) { sxy += (double)o[i] * udec[5][i]; syy += (double)udec[5][i] * udec[5][i]; sxx += (double)o[i] * o[i]; }
    double g = sxy / syy, res = 0;
    for (int i = 1000; i < 4000; i++) { double r = o[i] - g * udec[5][i]; res += r * r; }
    CHECK(n > 10000 && sxx > 0 && res / sxx < 0.01, "U06 is not the encoder's frames: residual %.4f (gain %.3f)", res / sxx, g);
    printf("sampler: the voice against the encoder's frames: residual %.5f\n", res / sxx);
    if (js_saw_n) {                       /* bank.js's encoder (the page's) against this one: the same bytes */
        const bank_entry_t *e6 = &((bank_hdr_t *)bimg)->e[5];
        CHECK(js_saw_n == e6->len && !memcmp(js_saw, bimg + e6->off, e6->len), "bank.js encodes the saw otherwise (%u bytes, here %u)", js_saw_n, e6->len);
        printf("sampler: bank.js's ADPCM is this test's, byte for byte (%u bytes)\n", js_saw_n);
    }

    /* the bank changes under a held note: the same sample (published again) plays on; another stops it; none too */
    inst_u(0, SM_FWDLOOP, 0x1234);
    snd_init();
    snd_note_on(0, &in, 0, 48, 0x7F);
    for (int b = 0; b < 50; b++) block();
    snd_bank_set((const bank_hdr_t *)bimg);
    for (int b = 0; b < 4; b++) block();
    CHECK(snd_active(0) && block() > 2000, "republished: the note stopped");
    ((bank_hdr_t *)bimg)->e[0].id = 0x7777;
    snd_bank_set((const bank_hdr_t *)bimg);
    for (int b = 0; b < 4; b++) block();
    CHECK(!snd_active(0), "another sample in the slot: the note plays on");
    ((bank_hdr_t *)bimg)->e[0].id = 0x1234;
    snd_bank_set((const bank_hdr_t *)bimg);
    snd_note_on(0, &in, 0, 48, 0x7F);
    for (int b = 0; b < 4; b++) block();
    snd_bank_set(0);
    for (int b = 0; b < 4; b++) block();
    CHECK(!snd_active(0), "the bank dropped: the note plays on");
    snd_bank_set((const bank_hdr_t *)bimg);

    /* the junk sample, every mode, and random everything over the bank (the sanitizers watch) */
    for (int m = 0; m < SM_MODES; m++) {
        inst_u(3, m, 0x4444);
        in.p[SP_STEPS] = 1;
        peak_at(36 + m * 5, 0, 8192);
    }
    srand(11);
    for (int r = 0; r < 3000; r++) {
        int v = r % SND_VOICES, u = rand() % 17;
        inst_u(u, rand() % SM_MODES, rand() % 3 ? snd_sample_id(SMP_BANK_FIRST + u) : (uint16_t)rand());
        for (int k = 1; k < SP_COUNT; k++) in.p[k] = (uint8_t)rand();
        in.p[SP_SLICE] &= 1;
        in.mod[1].dest = (uint8_t)(MD_ENGINE + rand() % 4); in.mod[1].amt = (uint8_t)rand();
        snd_tick_frames((uint32_t)(100 + rand() % 4000) << 8);
        snd_note_on(v, &in, 0, rand() % 128, 1 + rand() % 127);
        if (rand() % 4 == 0) snd_param(v, FX_SLI, rand() & 255);
        if (rand() % 4 == 0) snd_param(v, FX_STA, rand() & 255);
        if (rand() % 8 == 0) snd_pitch(v, rand() % (140 * 256) - 1000);
        if (rand() % 50 == 0) snd_bank_set(rand() % 2 ? (const bank_hdr_t *)bimg : 0);
        for (int b = rand() % 40; b > 0; b--) block();
    }
    snd_bank_set(0);

    /* the CPU TEST's stand-in bank: eight samples over the built-ins' bytes, in bounds at any note */
    snd_bank_bench(1);
    CHECK(!strcmp(snd_sample_name(15), "U01 TEST 1") && snd_sample_id(22) == 0xBE08, "the bench bank: %s", snd_sample_name(15));
    for (int u = 0; u < 8; u++) {
        inst_u(u, u < 4 ? SM_REVPP : SM_OSC, snd_sample_id(SMP_BANK_FIRST + u));
        peak_at(60 + u * 4, 0, 16384);
    }
    snd_bank_bench(0);
    CHECK(!strcmp(snd_sample_name(15), "U01 ----"), "the bench bank stays: %s", snd_sample_name(15));
    printf("sampler: the bank's U01 FWD %d sign changes, peak %d\n", sc, pk);
}

int main(int argc, char **argv)
{
    if (argc > 1) {                     /* (run_sampler.sh: bank_web_test.mjs --saw's file) */
        FILE *fp = fopen(argv[1], "rb");
        if (fp) { js_saw_n = (uint32_t)fread(js_saw, 1, sizeof js_saw, fp); fclose(fp); }
        if (!js_saw_n) { printf("FAIL: %s unread\n", argv[1]); return 1; }
    }
    model_new();                        /* (the track volumes: snd_render multiplies by prj.vol_track, which a
                                         * bare prj leaves 0 - and VOL_DB_Q16[0] is silence) */
    /* the generated step constants are the 64-bit divides they stand for (gen_samples.py) */
    CHECK(SMP_ROOT_RECIP == (uint32_t)((1ull << 48) / NOTE_INC[48]), "SMP_ROOT_RECIP %u", SMP_ROOT_RECIP);
    for (int i = 0; i < SMP_COUNT; i++)
        CHECK(SMP_INFO[i].kstep == (uint32_t)(((uint64_t)SMP_INFO[i].rate << 48) / ((uint64_t)NOTE_INC[48] * PLAT_RATE)),
              "%s kstep %u", SMP_INFO[i].name, SMP_INFO[i].kstep);

    /* AMEN, 14: three bars, a slice a drum hit in order, its hit at its start, the recording's own levels; the bank's numbers as they were */
    CHECK(SMP_BANK_FIRST == 15 && snd_sample_count() == 31, "the bank's first is %d of %d", SMP_BANK_FIRST, snd_sample_count());
    {
        const smp_info_t *a = &SMP_INFO[14];
        inst(14, SM_FWD);
        CHECK(!strcmp(snd_sample_name(14), "AMEN") && a->nslices == 36 && !snd_sample_missing(&in) && !snd_sample_id(14), "sample 14: %s, %d slices", snd_sample_name(14), a->nslices);
        for (int k = 0; k < a->nslices; k++) {
            uint32_t s0 = SMP_SLICES[a->slice0 + k], s1 = k + 1 < a->nslices ? SMP_SLICES[a->slice0 + k + 1] : a->len;
            int top = 0, early = 0;       /* (early: in its first 50 ms) */
            for (uint32_t f = s0; f < s1 && f < a->len; f++) {
                int y = abs(SMP_ULAW[SMP_DATA[a->off + f]]);
                if (y > top) top = y;
                if (y > early && f < s0 + 1102) early = y;
            }
            CHECK(early > top * 2 / 3, "AMEN's slice %d does not start on its hit: %d of %d in its first 50 ms", k, early, top);
            CHECK(s1 > s0 + 1000 && s1 <= a->len && top > 4000 && (k || top > 28000), "AMEN's slice %d: %u to %u, peak %d", k, s0, s1, top);
            in.p[SP_SLICE] = 1;
            CHECK(peak_at(53 + k, 0, 4096) > 0, "AMEN's slice %d is silent", k);
        }
    }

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
        CHECK(n >= 4 * kick, "%s stopped at %d", f8_play_name(loops[k]), n);
        int32_t pk = peak_at(48, 3 * kick, 4096);
        CHECK(pk > 1000, "%s silent late: %d", f8_play_name(loops[k]), pk);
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

    bank_tests();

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
