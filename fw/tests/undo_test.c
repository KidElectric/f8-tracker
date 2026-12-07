/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* Undo under the sanitizers (UBSan's alignment check above all): steps of odd lengths -- a phrase step is 9 B --
 * pack the stack's part headers at odd offsets, and the FM-1 faults on a misaligned read where a PC does not
 * (2026-11-25: a crash in drop_oldest after 21 minutes of editing, once the stack had filled). Fills the stack
 * past its room many times over, then undoes and redoes, and checks prj comes back as it was.
 *   sh fw/tests/run_undo.sh */
#include <stdio.h>
#include <string.h>
#include "seq/model.h"
#include "ui/undo.h"

static int fails;
#define WANT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    model_new();
    undo_clear();
    uint32_t t = 0;
    /* 2000 steps, each a phrase step (9 B) or a name (odd) or a byte, changed */
    for (int k = 0; k < 2000; k++) {
        undo_begin();
        fm8_step_t *s = &prj.phrases[k % 64].s[k % 16];
        int kind = k % 3;
        if (kind == 0) undo_watch(s, sizeof *s);
        else if (kind == 1) undo_watch(prj.insts[k % 8].name, FM8_NAME);
        else undo_watch(&prj.tempo, 1);
        if (kind == 0) s->note = (uint8_t)(k & 0x7F);
        else if (kind == 1) prj.insts[k % 8].name[0] = (char)('A' + k % 26);
        else ((uint8_t *)&prj.tempo)[0] ^= 1;
        undo_end(t += 2000, 0);         /* (2 s apart: each its own step) */
    }
    int depth = undo_depth();
    WANT(depth > 10, "only %d steps kept", depth);
    /* the newest few undone and redone: prj as it was */
    static uint8_t before[sizeof prj];
    memcpy(before, &prj, sizeof prj);
    int n = 0;
    while (n < 20 && undo_undo(0, 0)) n++;
    WANT(n == 20, "undid %d of 20", n);
    for (int i = 0; i < n; i++) undo_redo(0, 0);
    WANT(!memcmp(before, &prj, sizeof prj), "undo then redo: prj not as it was");
    printf("undo: %d steps kept after 2000; 20 undone and redone\n", depth);
    printf(fails ? "undo: %d FAILED\n" : "undo: all passed\n", fails);
    return fails ? 1 : 0;
}
