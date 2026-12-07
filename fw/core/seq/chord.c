/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The chord layer (chord.h): a root plus offsets counted in the steps of the active scale, the M8's CHD/ADD
 * counting (the manual's p. 28: scales quantize them; P. Ragde's tutorial for the shape). The offsets are
 * scale steps, not semitones -- under the chromatic scale they are semitones, under C major `CHD 24` on D is
 * D F A. */
#include <stdint.h>
#include "model.h"
#include "chord.h"

/* the scale's enabled intervals in order (how many) */
static int enabled_list(const fm8_scale_t *sc, uint8_t *list)
{
    int n = 0;
    for (int i = 0; i < 12; i++) if (sc->en[i]) list[n++] = (uint8_t)i;
    return n;
}

/* the enabled interval at or below the root's (key-relative) place, counting down through the root itself
 * (the chord's home: an off-scale root counts from here). A scale with enabled intervals always has one. */
static int home_of(int r_root, const fm8_scale_t *sc)
{
    for (int d = 0; d < 12; d++) {
        int i = floormod(r_root - d, 12);
        if (sc->en[i]) return i;
    }
    return -1;   /* (unreachable with enabled intervals) */
}

int chord_tones(int root, const int8_t *steps, int n, int key, const fm8_scale_t *sc,
                uint8_t *note, int16_t *det)
{
    if (n <= 0) return 0;
    int r_root = floormod(root - key, 12);
    uint8_t list[12];
    int count = enabled_list(sc, list);
    int home_pos = -1, home_pitch = root;
    if (count > 0) {
        int home = home_of(r_root, sc);
        home_pitch = root - floormod(root - floormod(key + home, 12), 12);   /* the home at or under the root */
        for (int k = 0; k < count; k++) if (list[k] == home) { home_pos = k; break; }
    }
    for (int i = 0; i < n; i++) {
        int off = steps[i];
        int tone, d;
        if (off == 0) {                            /* the root as written (a doubled root likewise) */
            tone = root;
            d = sc->en[r_root] ? sc->det[r_root] : 0;
        } else if (count == 0) {                   /* a scale with no intervals: semitones */
            tone = root + off;
            d = 0;
        } else {
            tone = home_pitch;
            int cur = home_pos, a = off < 0 ? -off : off;
            for (int k = 0; k < a; k++) {
                if (off > 0) {
                    int nxt = (cur + 1) % count;
                    int d = list[nxt] - list[cur];
                    if (d <= 0) d += 12;   /* (a one-note scale: the next interval is itself, an octave up) */
                    tone += d;
                    cur = nxt;
                } else {
                    int nxt = (cur - 1 + count) % count;
                    int d = list[cur] - list[nxt];
                    if (d <= 0) d += 12;
                    tone -= d;
                    cur = nxt;
                }
            }
            d = sc->det[list[cur]];
        }
        if (tone < 0) tone = 0;
        if (tone > 127) tone = 127;
        note[i] = (uint8_t)tone;
        if (det) det[i] = (int16_t)d;
    }
    return n;
}

int chord_steps(const fm8_fx_t *fx, int8_t *steps)
{
    int n = 0;
    steps[n++] = 0;                                     /* the root itself */
    for (int k = 0; k < 3 && n < CHORD_MAX; k++) {
        if (fx[k].cmd == FX_CHD) {
            steps[n++] = (int8_t)(fx[k].val >> 4);
            if (n < CHORD_MAX) steps[n++] = (int8_t)(fx[k].val & 15);
        } else if (fx[k].cmd == FX_ADD) {
            steps[n++] = (int8_t)fx[k].val;
        } else if (fx[k].cmd == FX_CRD && fx[k].val < FM8_CHORDS) {   /* (a bank chord's used offsets; FF: none) */
            for (int i = 0; i < FM8_CHORD_N && n < CHORD_MAX; i++)
                if (prj.chords[fx[k].val][i] != FM8_CHORD_OFF) steps[n++] = prj.chords[fx[k].val][i];
        }
    }
    return n;
}

int chord_is_cmd(int cmd) { return cmd == FX_CHD || cmd == FX_ADD || cmd == FX_CRD; }

int chord_cmds(const fm8_fx_t *fx, fm8_fx_t *out)
{
    int n = 0;
    for (int k = 0; k < 3; k++) out[k].cmd = FX_NONE, out[k].val = 0;
    for (int k = 0; k < 3; k++) if (chord_is_cmd(fx[k].cmd)) out[n++] = fx[k];
    return n;
}
