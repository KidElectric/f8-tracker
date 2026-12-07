/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The chord layer (fw/core/seq/chord.c) on the host: the root as written, the offsets counted in the active
 * scale's enabled intervals (upward and downward), the detune that comes with each tone, and the clamps.
 * Exhaustive: every factory scale x every key x every offset, chromatic == semitones exactly.
 *   sh fw/tests/run_chord.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "seq/model.h"
#include "seq/chord.h"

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

static int det_is_enabled(const fm8_scale_t *sc, int d)
{
    if (d == 0) return 1;
    for (int k = 0; k < 12; k++) if (sc->en[k] && sc->det[k] == d) return 1;
    return 0;
}

/* the sweep's reference, an independent count of chord_tones' walk: the scale's pitches 0-127 in order
 * (l, with idx the note-to-place map), and the tone for offset off is the one off scale-steps from the home
 * (the enabled interval at or below the root), clamped to 0-127. Indexing a pre-built list instead of walking
 * interval by interval is what catches a walk that mis-measures a step (a one-note scale's step as 0, not 12).
 * -1 when the home falls below 0, out of this list. */
static int ref_tone(int root, int off, int key, const fm8_scale_t *sc, const int *l, int len, const int *idx)
{
    if (off == 0) return root;
    if (len == 0) { int t = root + off; return t < 0 ? 0 : (t > 127 ? 127 : t); }
    int r_root = floormod(root - key, 12);
    int home = -1;
    for (int d = 0; d < 12; d++) {
        int i = floormod(r_root - d, 12);
        if (sc->en[i]) { home = i; break; }
    }
    int home_pitch = root - floormod(root - floormod(key + home, 12), 12);
    if (home_pitch < 0) return -1;
    int i = idx[home_pitch] + off;
    if (i < 0) return 0;
    if (i >= len) return 127;
    return l[i];
}

int main(void)
{
    model_new();
    const fm8_scale_t *chr = &prj.scales[0];   /* CHROMATIC (all twelve) */
    const fm8_scale_t *maj = &prj.scales[1];   /* MAJOR */

    /* C major CHD 24 on D: D F A (the plan's own example) */
    {
        int8_t st[3] = {0, 2, 4};
        uint8_t note[3]; int16_t det[3];
        chord_tones(62, st, 3, 0, maj, note, det);   /* D4, key C */
        CHECK(note[0] == 62 && note[1] == 65 && note[2] == 69,
              "C major CHD 24 on D4: %d %d %d, want 62 65 69 (D F A)", note[0], note[1], note[2]);
        CHECK(det[0] == 0 && det[1] == 0 && det[2] == 0, "C major CHD 24 on D4 detunes %d %d %d",
              det[0], det[1], det[2]);
    }
    /* ADD 18 (+24) on the chromatic: a full byte, two octaves up (a nibble could not reach it) */
    {
        int8_t st[2] = {0, 24};
        uint8_t note[2]; int16_t det[2];
        chord_tones(60, st, 2, 0, chr, note, det);   /* C4 */
        CHECK(note[0] == 60 && note[1] == 84 && det[1] == 0,
              "chromatic ADD 18 (+24) on C4: %d %d, want 60 84", note[0], note[1]);
    }
    /* ADD F9 (-7) on C major: seven scale steps down. C major has seven steps per octave, so -7 is the octave
     * below the root (same pitch class); the fifth below is -4 (ADD FC). */
    {
        int8_t st[2] = {0, (int8_t)0xF9};
        uint8_t note[2]; int16_t det[2];
        chord_tones(60, st, 2, 0, maj, note, det);   /* C4 */
        CHECK(note[0] == 60 && note[1] == 48,
              "C major ADD F9 (-7) on C4: %d %d, want 60 48 (the octave below)", note[0], note[1]);
    }
    /* an off-scale root: the root stays as written (no detune), the offsets count from the nearest enabled
     * interval below it (D# against C major counts from D) */
    {
        int8_t st[3] = {0, 2, 4};
        uint8_t note[3]; int16_t det[3];
        chord_tones(63, st, 3, 0, maj, note, det);   /* D#4 */
        CHECK(note[0] == 63 && det[0] == 0, "off-scale root D# moved or detuned (%d, %d)", note[0], det[0]);
        CHECK(note[1] == 65 && note[2] == 69, "off-scale D# CHD 24: %d %d, want 65 69 (the D chord's F A)",
              note[1], note[2]);
    }
    /* a scale with no enabled intervals: semitones */
    {
        fm8_scale_t off;
        memset(&off, 0, sizeof off);
        int8_t st[2] = {0, -5};
        uint8_t note[2]; int16_t det[2];
        chord_tones(60, st, 2, 0, &off, note, det);
        CHECK(note[0] == 60 && note[1] == 55 && det[1] == 0,
              "all-off ADD -5 on C4: %d %d, want 60 55 (semitones)", note[0], note[1]);
    }
    /* the detune that comes with each tone: C major with E +50 cents, a triad on C */
    {
        fm8_scale_t m2 = *maj;
        m2.det[4] = 50;
        int8_t st[3] = {0, 2, 4};
        uint8_t note[3]; int16_t det[3];
        chord_tones(60, st, 3, 0, &m2, note, det);   /* C E G */
        CHECK(note[0] == 60 && note[1] == 64 && note[2] == 67, "detune triad notes %d %d %d", note[0], note[1], note[2]);
        CHECK(det[0] == 0 && det[1] == 50 && det[2] == 0, "detune triad detunes %d %d %d, want 0 50 0",
              det[0], det[1], det[2]);
    }
    /* the clamps: above 127 and below 0 */
    {
        int8_t up[2] = {0, 40}, dn[2] = {0, -40};
        uint8_t note[2]; int16_t det[2];
        chord_tones(120, up, 2, 0, chr, note, det);
        CHECK(note[1] == 127, "chromatic +40 on 120 clamped to %d, want 127", note[1]);
        chord_tones(5, dn, 2, 0, chr, note, det);
        CHECK(note[1] == 0, "chromatic -40 on 5 clamped to %d, want 0", note[1]);
    }
    /* a full seven-note row (CHD CHD ADD): the general path past three tones */
    {
        int8_t st[7] = {0, 2, 4, 2, 4, 6, 3};
        uint8_t note[7]; int16_t det[7];
        int r = chord_tones(60, st, 7, 0, maj, note, det);
        CHECK(r == 7, "seven tones returned %d", r);
        for (int i = 0; i < 7; i++)
            CHECK(note[i] >= 60 && note[i] <= 127 && det_is_enabled(maj, det[i]),
                  "seven-tone %d: note %d detune %d", i, note[i], det[i]);
    }
    /* a one-note scale: the next interval is itself, an octave away (the old (list[nxt]-list[cur]+12)%12
     * measured that step as 0 and stacked the whole chord on the root) */
    {
        fm8_scale_t one;
        memset(&one, 0, sizeof one);
        one.en[11] = 1;   /* B only, key C */
        uint8_t note[2]; int16_t det[2];
        int8_t a1[2] = {0, 1}, a2[2] = {0, 2};
        chord_tones(71, a1, 2, 0, &one, note, det);   /* B5 */
        CHECK(note[0] == 71 && note[1] == 83, "one-note ADD 01 on B5: %d %d, want 71 83 (an octave up)", note[0], note[1]);
        chord_tones(71, a2, 2, 0, &one, note, det);
        CHECK(note[0] == 71 && note[1] == 95, "one-note ADD 02 on B5: %d %d, want 71 95 (two octaves up)", note[0], note[1]);
        int8_t d1[2] = {0, (int8_t)0xFF}, d2[2] = {0, (int8_t)0xFE};
        chord_tones(83, d1, 2, 0, &one, note, det);   /* B6 */
        CHECK(note[1] == 71, "one-note ADD FF (-1) on B6: %d, want 71 (an octave down)", note[1]);
        chord_tones(83, d2, 2, 0, &one, note, det);
        CHECK(note[1] == 59, "one-note ADD FE (-2) on B6: %d, want 59 (two octaves down)", note[1]);
    }
    /* a two-note scale (C and F): the steps alternate a fourth up and a fifth up (the tritone split unevenly) */
    {
        fm8_scale_t two;
        memset(&two, 0, sizeof two);
        two.en[0] = 1; two.en[5] = 1;
        uint8_t note[2]; int16_t det[2];
        int8_t st[2];
        for (int off = 1; off <= 5; off++) {
            int want;
            switch (off) {
                case 1: want = 53; break;   /* F3, a fourth up */
                case 2: want = 60; break;   /* C4, the octave */
                case 3: want = 65; break;   /* F4 */
                case 4: want = 72; break;   /* C5 */
                default: want = 77; break;  /* F5 */
            }
            st[0] = 0; st[1] = (int8_t)off;
            chord_tones(48, st, 2, 0, &two, note, det);   /* C3 */
            CHECK(note[0] == 48 && note[1] == (uint8_t)want, "two-note C/F ADD %d on C3: %d, want %d", off, note[1], want);
        }
    }

    /* exhaustive: every factory scale x every key x every offset -15..15 x every root. The chromatic is
     * checked exactly against root+offset; the other fifteen against the reference (a tone that is not a scale
     * note, or a step mis-measured, fails). The root's as-written and the detune's range hold throughout. */
    for (int s = 0; s < 16; s++) {
        const fm8_scale_t *sc = &prj.scales[s];
        for (int key = 0; key < 12; key++) {
            int l[128], idx[128];
            int len = 0;
            for (int n = 0; n <= 127; n++) {
                idx[n] = -1;
                if (sc->en[floormod(n - key, 12)]) { idx[n] = len; l[len++] = n; }
            }
            for (int off = -15; off <= 15; off++) {
                int8_t st[2] = {0, (int8_t)off};
                for (int root = 0; root <= 127; root++) {
                    uint8_t note[2]; int16_t det[2];
                    chord_tones(root, st, 2, key, sc, note, det);
                    CHECK(note[0] == (uint8_t)root, "scale %d key %d off %d moved the root (%d to %d)",
                          s, key, off, root, note[0]);
                    CHECK(det_is_enabled(sc, det[0]) && det_is_enabled(sc, det[1]),
                          "scale %d key %d off %d root %d: a detune that is no enabled interval's (%d %d)",
                          s, key, off, root, det[0], det[1]);
                    if (s == 0) {
                        int want = root + off;
                        if (want < 0) want = 0;
                        if (want > 127) want = 127;
                        CHECK(note[1] == (uint8_t)want && det[1] == 0,
                              "chromatic key %d off %d root %d: %d det %d, want %d", key, off, root, note[1], det[1], want);
                    } else {
                        int ref = ref_tone(root, off, key, sc, l, len, idx);
                        if (ref >= 0)
                            CHECK(note[1] == (uint8_t)ref,
                                  "scale %d key %d off %d root %d: note %d, the reference has %d",
                                  s, key, off, root, note[1], ref);
                    }
                }
            }
        }
    }

    if (fails) printf("chord: %d FAILED of %d\n", fails, checks);
    else printf("chord: %d checks, all passed\n", checks);
    return fails ? 1 : 0;
}
