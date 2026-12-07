/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The scale model (fw/core/seq/model.c) on the host: the sixteen factory scales, the chromatic's no-op,
 * the nearest-enabled interval (a halfway tie goes up, octaves wrap around the root, an all-off scale passes
 * its notes through), and the detune's range.   sh fw/tests/run_scale.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "seq/model.h"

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
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* the factory set, checked against the test's own derivation (not a copy of model.c's table, which a shared
 * typo would pass): MAJOR is the anchor, MINOR lowers its third, the modes rotate it to their degree, the rest
 * take steps from or to it. The pitch-class sets, bit k = interval k. */
static uint16_t set_of(const int *iv, int n)
{
    uint16_t m = 0;
    for (int k = 0; k < n; k++) m |= (uint16_t)(1u << iv[k]);
    return m;
}
static uint16_t rot(uint16_t m, int by)   /* the same set with its root `by` semitones up (each class moves down) */
{
    uint16_t r = 0;
    for (int k = 0; k < 12; k++) if (m >> k & 1) r |= (uint16_t)(1u << ((k - by + 12) % 12));
    return r;
}
static uint16_t swap(uint16_t m, int out, int in) { return (uint16_t)((m & ~(1u << out)) | (1u << in)); }
static uint16_t del(uint16_t m, int cls) { return (uint16_t)(m & ~(1u << cls)); }
static const char *NAMES[16] = { "CHROMATIC", "MAJOR", "MINOR", "HARM MIN", "MELOD MIN", "MAJ PENT",
                                 "MIN PENT", "BLUES", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYD",
                                 "LOCRIAN", "WHOLE TONE", "HALFWH DIM", "HARM MAJ" };

int main(void)
{
    /* the expected sets: MAJOR the anchor, the rest derived (a shared typo in model.c's table would pass a copy) */
    static const int MJ[] = {0, 2, 4, 5, 7, 9, 11};
    uint16_t majset = set_of(MJ, 7);
    uint16_t minoset = swap(swap(swap(majset, 4, 3), 9, 8), 11, 10);   /* natural minor: the third, sixth, seventh lowered */
    static const int DIM[] = {0, 1, 3, 4, 6, 7, 9, 10};
    uint16_t dimset = set_of(DIM, 8);
    static const int WT[] = {0, 2, 4, 6, 8, 10};
    uint16_t wtset = set_of(WT, 6);
    uint16_t EXP[16] = {
        0xFFF,                       /* CHROMATIC */
        majset,                      /* MAJOR (the anchor) */
        minoset,                     /* MINOR */
        swap(minoset, 10, 11),       /* HARM MIN: the seventh raised */
        swap(majset, 4, 3),          /* MELOD MIN: MAJOR's third lowered */
        del(del(majset, 5), 11),     /* MAJ PENT: the fourth and seventh out */
        del(del(minoset, 2), 8),     /* MIN PENT: the second and sixth out */
        (uint16_t)(del(del(minoset, 2), 8) | (1u << 6)),   /* BLUES: MIN PENT plus the blue note */
        rot(majset, 2),              /* DORIAN: MAJOR on its second degree */
        rot(majset, 4),              /* PHRYGIAN: its third */
        rot(majset, 5),              /* LYDIAN: its fourth */
        rot(majset, 7),              /* MIXOLYD: its fifth */
        rot(majset, 11),             /* LOCRIAN: its seventh */
        wtset,                       /* WHOLE TONE */
        dimset,                      /* HALFWH DIM (minor) */
        swap(majset, 9, 8),          /* HARM MAJ: MAJOR's sixth lowered */
    };
    /* the checks on the derivation itself, so a bug here is not taken for the model's: the modes' shapes (their
     * intervals spelled out, as the manual has them), and the diminished set's symmetry (a rotation by its third
     * degree lands on itself) */
    static const int DOR[] = {0, 2, 3, 5, 7, 9, 10};
    static const int LYD[] = {0, 2, 4, 6, 7, 9, 11};
    CHECK(rot(majset, 2) == set_of(DOR, 7) && rot(majset, 5) == set_of(LYD, 7), "the derivation's own DORIAN/LYDIAN shapes");
    CHECK(rot(dimset, 3) == dimset, "HALFWH DIM rotated by its third degree maps onto itself");

    model_new();

    /* the factory sixteen: names, intervals, no detune; the project's key and default scale */
    for (int i = 0; i < 16; i++) {
        CHECK(!strcmp(prj.scales[i].name, NAMES[i]), "factory %d's name (%s, want %s)", i, prj.scales[i].name, NAMES[i]);
        uint16_t got = 0;
        for (int k = 0; k < 12; k++) {
            got |= (uint16_t)(prj.scales[i].en[k] << k);
            CHECK(prj.scales[i].det[k] == 0, "factory %d's detune %d", i, k);
        }
        CHECK(got == EXP[i], "factory %d (%s) intervals %04X, want %04X", i, NAMES[i], got, EXP[i]);
    }
    CHECK(prj.key == 0 && prj.scale == 0, "the project's key/scale defaults (got %d/%d)", prj.key, prj.scale);

    /* model_scale_at: one slot to its factory scale (the scale page's reset); out of range: nothing */
    fm8_scale_t want = prj.scales[7];
    memset(&prj.scales[7], 0xAB, sizeof prj.scales[7]);
    model_scale_at(7);
    CHECK(!memcmp(&prj.scales[7], &want, sizeof want), "model_scale_at(7) not the factory's");
    model_scale_at(16);
    model_scale_at(-1);
    CHECK(!memcmp(&prj.scales[7], &want, sizeof want), "model_scale_at out of range changed a slot");

    /* 00 the chromatic: a no-op, every note, every key (the M8's default scale: a song with no SCA/SCG is untouched) */
    const fm8_scale_t *chr = &prj.scales[0];
    for (int key = 0; key < 12; key++)
        for (int n = 0; n <= 127; n++) {
            int o = 0, d = 0;
            scale_note(n, key, chr, &o, &d);
            CHECK(o == n && d == 0, "chromatic moved %d (key %d) to %d", n, key, o);
        }
    for (int o = -36; o <= 36; o++) CHECK(scale_off(o, chr) == o, "chromatic offset %d", o);

    /* the nearest enabled interval: the fixed points, and a halfway tie goes up */
    const fm8_scale_t *maj = &prj.scales[1];
    CHECK(scale_nearest(0, maj) == 0 && scale_nearest(2, maj) == 2 && scale_nearest(11, maj) == 11, "major's fixed points");
    CHECK(scale_nearest(1, maj) == 2, "major 1 -> 2 (tie up, got %d)", scale_nearest(1, maj));
    CHECK(scale_nearest(3, maj) == 4, "major 3 -> 4 (tie up)");
    CHECK(scale_nearest(6, maj) == 7, "major 6 -> 7 (tie up)");
    CHECK(scale_nearest(8, maj) == 9, "major 8 -> 9 (tie up)");
    CHECK(scale_nearest(10, maj) == 11, "major 10 -> 11 (tie up)");

    /* notes against a key: the octave kept, the wrap around the root (key 9 = A) */
    int o = 0, d = 0;
    scale_note(60, 0, maj, &o, &d); CHECK(o == 60 && d == 0, "major C4 (fixed)");
    scale_note(61, 0, maj, &o, &d); CHECK(o == 62 && d == 0, "major C#4 -> D4");
    scale_note(63, 0, maj, &o, &d); CHECK(o == 64, "major D#4 -> E4");
    scale_note(66, 0, maj, &o, &d); CHECK(o == 67, "major F4 -> G4");
    scale_note(68, 0, maj, &o, &d); CHECK(o == 69, "major G#4 -> A4");
    scale_note(70, 0, maj, &o, &d); CHECK(o == 71, "major A#4 -> B4");
    scale_note(33, 9, maj, &o, &d); CHECK(o == 33, "A major A0 (fixed, got %d)", o);
    scale_note(60, 9, maj, &o, &d); CHECK(o == 61, "A major C4 -> C#4 (tie up, got %d)", o);
    scale_note(3, 9, maj, &o, &d); CHECK(o == 4, "A major D-1 -> E-1 (below the root, got %d)", o);

    /* offsets: snapped, their octave kept (B and its octaves are major's fixed points) */
    CHECK(scale_off(13, maj) == 14, "major off 13 -> 14 (got %d)", scale_off(13, maj));
    CHECK(scale_off(-13, maj) == -13, "major off -13 (fixed)");
    CHECK(scale_off(-12, maj) == -12, "major off -12 (fixed)");
    CHECK(scale_off(6, maj) == 7, "major off 6 -> 7 (tie up)");
    CHECK(scale_off(-6, maj) == -5, "major off -6 -> -5 (tie up, got %d)", scale_off(-6, maj));
    CHECK(scale_off(-1, maj) == -1, "major off -1 (fixed)");

    /* the other factory scales, a few each */
    const fm8_scale_t *minpent = &prj.scales[6];
    CHECK(scale_off(1, minpent) == 0 && scale_off(2, minpent) == 3 && scale_off(4, minpent) == 5 &&
          scale_off(6, minpent) == 7 && scale_off(8, minpent) == 7 && scale_off(9, minpent) == 10,
          "minor pentatonic's nearest");
    const fm8_scale_t *blues = &prj.scales[7];
    CHECK(scale_off(1, blues) == 0 && scale_off(2, blues) == 3 && scale_off(4, blues) == 5 &&
          scale_off(8, blues) == 7 && scale_off(9, blues) == 10, "blues's nearest");
    const fm8_scale_t *wto = &prj.scales[13];
    CHECK(scale_off(1, wto) == 2 && scale_off(3, wto) == 4 && scale_off(5, wto) == 6 && scale_off(7, wto) == 8 &&
          scale_off(9, wto) == 10, "whole tone's nearest");

    /* the octave boundary: the tie across the root moves the short way up, not a step down the other side. B
     * against C min pent ties to A# (11 down) and C (1 up): the C is the next octave up. (Rebuilding the note
     * from its old octave put it 11 semitones low.) */
    scale_note(71, 0, minpent, &o, &d); CHECK(o == 72 && d == 0, "min pent B4 -> C5 (got %d)", o);
    CHECK(scale_off(11, minpent) == 12, "min pent off 11 -> 12 (got %d)", scale_off(11, minpent));
    CHECK(scale_off(11, blues) == 12, "blues off 11 -> 12 (got %d)", scale_off(11, blues));
    CHECK(scale_off(11, wto) == 12, "whole tone off 11 -> 12 (got %d)", scale_off(11, wto));

    /* a root the scale does not have: the note goes the short way, whichever side that is (only interval 11:
     * C# falls 2 to the B below; only interval 10: C falls 2 to the A below, not 10 up to the A above) */
    fm8_scale_t b_only = prj.scales[1]; memset(b_only.en, 0, sizeof b_only.en); b_only.en[11] = 1;
    fm8_scale_t a_only = prj.scales[1]; memset(a_only.en, 0, sizeof a_only.en); a_only.en[10] = 1;
    scale_note(61, 0, &b_only, &o, &d); CHECK(o == 59, "B-only: C#4 -> B3 (got %d)", o);
    scale_note(60, 0, &a_only, &o, &d); CHECK(o == 58, "A-only: C4 -> A3, the short way (got %d)", o);

    /* a scale with no interval enabled: the notes pass through (the M8 does not say; F8 Tracker's choice) */
    fm8_scale_t off_scale = prj.scales[1];
    memset(off_scale.en, 0, sizeof off_scale.en);
    CHECK(scale_nearest(0, &off_scale) == -1, "an all-off scale has no nearest");
    scale_note(62, 0, &off_scale, &o, &d);
    CHECK(o == 62 && d == 0, "an all-off scale passes a note through");
    CHECK(scale_off(-6, &off_scale) == -6, "an all-off scale passes an offset through");

    /* the detune: the matched interval's, in centi-semitones, at the manual's extremes */
    fm8_scale_t det = prj.scales[1];
    det.det[2] = -2400; det.det[9] = 2400; det.det[7] = 137;
    scale_note(62, 0, &det, &o, &d); CHECK(o == 62 && d == -2400, "det[2] (got %d)", d);
    scale_note(69, 0, &det, &o, &d); CHECK(o == 69 && d == 2400, "det[9]");
    scale_note(67, 0, &det, &o, &d); CHECK(o == 67 && d == 137, "det[7]");
    scale_note(61, 0, &det, &o, &d); CHECK(o == 62 && d == -2400, "the detune of the interval landed on");

    printf("scale: %s (%d checks)\n", fails ? "FAILED" : "all passed", checks);
    return fails ? 1 : 0;
}
