/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Vasily Kazantsev
 *
 * stems_test.mjs's song, put in an emulator of its own (emulator/build.py --extra): what makes an export hard. A groove,
 * a tempo that changes, tracks of other lengths, an arpeggio, chords, random notes, a note held over a chain, a sample
 * that is not there, a chain the song does not reach from its top, and a second part below an empty row. */
#include <string.h>
#include "seq/model.h"
#define EXPORT(n) __attribute__((export_name(n)))

static void note(int p, int row, int n, int inst, int cmd, int val)
{
    f8_step_t *s = &prj.phrases[p].s[row];
    s->note = (uint8_t)n; s->vel = 100; s->inst = (uint8_t)inst;
    s->fx[0].cmd = (uint8_t)cmd; s->fx[0].val = (uint8_t)val;
}
static void chain(int c, int a, int b) { prj.chains[c].phrase[0] = (uint8_t)a; if (b >= 0) prj.chains[c].phrase[1] = (uint8_t)b; }
static void inst(int i, int type, const char *name)
{
    model_inst_default(&prj.insts[i], type);
    memset(prj.insts[i].name, '-', F8_NAME);
    memcpy(prj.insts[i].name, name, strlen(name));
}
/* a song of drums and samples, for what the MIDI tracks play. T1: the sliced KIT, by its notes, a note that wraps round to
 * the same slice, SLI beside a note and alone, PIT, and a hit that is cut; T2: DRUMSYNs, one that DMD makes another, two
 * pitches, VOL; T3: one sample at three pitches; T4: a loop; T5: a drum and a synth on one track; T6: a sample by STA;
 * T7: SLICE on and no slices, so that every note is the same */
EXPORT("web_test_kit") void web_test_kit(void)
{
    model_new();
    prj.tempo = 120;
    inst(0, IT_SAMPLER, "MY KIT"); inst(1, IT_DRUMSYN, "BOOM"); inst(2, IT_DRUMSYN, ""); inst(3, IT_SAMPLER, "BELL");
    inst(4, IT_SAMPLER, "ROUND"); inst(5, IT_FMSYNTH, "LEAD"); inst(6, IT_SAMPLER, "CHOP"); inst(7, IT_SAMPLER, "SAME");
    for (int i = 0; i < 8; i++) {
        prj.insts[i].cho = prj.insts[i].del = prj.insts[i].rev = 0;
        memset(prj.insts[i].mod, 0, sizeof prj.insts[i].mod);
    }
    prj.insts[0].p[SP_SAMPLE] = 13; prj.insts[0].p[SP_SLICE] = 1;
    prj.insts[2].p[DP_MODEL] = 3;
    prj.insts[3].p[SP_SAMPLE] = 10; prj.insts[3].p[SP_SLICE] = 0;
    prj.insts[7].p[SP_SAMPLE] = 10; prj.insts[7].p[SP_SLICE] = 1;
    prj.insts[4].p[SP_SAMPLE] = 9; prj.insts[4].p[SP_PLAY] = SM_FWDLOOP;
    prj.insts[6].p[SP_SAMPLE] = 9;
    note(0, 0, 53, 0, 0, 0); note(0, 2, 55, 0, 0, 0); note(0, 4, 53 + 13, 0, 0, 0); note(0, 6, 60, 0, FX_SLI, 5);
    prj.phrases[0].s[7].fx[0].cmd = FX_SLI; prj.phrases[0].s[7].fx[0].val = 10;
    note(0, 8, 61, 0, FX_PIT, 5); note(0, 10, 61, 0, 0, 0); note(0, 12, 62, 0, FX_KIL, 4);
    note(1, 0, 48, 1, 0, 0); note(1, 4, 55, 1, 0, 0); note(1, 8, 48, 2, 0, 0); note(1, 10, 48, 2, FX_DMD, 5);
    note(1, 12, 48, 1, FX_VOL, 0x7F);
    note(2, 0, 48, 3, 0, 0); note(2, 4, 55, 3, 0, 0); note(2, 8, 48, 3, 0, 0); note(2, 12, 43, 3, 0, 0);
    note(3, 0, 48, 4, 0, 0); note(3, 12, F8_NOTE_OFF, F8_NONE, 0, 0); prj.phrases[3].s[12].vel = F8_NONE;
    note(4, 0, 48, 1, 0, 0); note(4, 8, 60, 5, 0, 0);
    note(5, 0, 48, 6, 0, 0); note(5, 8, 48, 6, FX_STA, 0x40);
    note(6, 0, 48, 7, 0, 0); note(6, 8, 60, 7, 0, 0);
    for (int t = 0; t < 7; t++) { chain(t, t, -1); prj.song[0][t] = (uint8_t)t; }
}
/* GONE's sample: whatever is in the bank's first slot (id 0), or the one of that id */
EXPORT("web_test_sid") void web_test_sid(uint32_t id) { prj.insts[5].p[SP_SID] = (uint8_t)id; prj.insts[5].p[SP_SID + 1] = (uint8_t)(id >> 8); }
EXPORT("web_test_song") void web_test_song(void)
{
    model_new();
    prj.tempo = 130;
    inst(0, IT_DRUMSYN, "KICK"); inst(1, IT_FMSYNTH, "ARPER"); inst(2, IT_HYPERSYN, "PAD"); inst(3, IT_MACROSYN, "DICE");
    inst(4, IT_MIDIOUT, "OUT"); inst(5, IT_SAMPLER, "GONE");
    memset(prj.insts[1].mod, 0, sizeof prj.insts[1].mod);       /* (no envelope: a note of it is on until it is ended) */
    prj.insts[1].rev = 0xA0; prj.insts[2].del = 0x90;
    prj.insts[5].p[SP_SAMPLE] = SMP_BANK_FIRST; prj.insts[5].p[SP_SID] = 1;
    for (int i = 0; i < F8_STEPS; i++) prj.grooves[1].t[i] = i & 1 ? 4 : 8;
    /* T1: six bars of a swung kick; the tempo changes in its second row */
    note(0, 0, 60, 0, FX_GRV, 1); note(0, 1, 60, 0, 0, 0); note(0, 2, 60, 0, 0, 0);
    note(1, 0, 60, 0, 0, 0); note(1, 8, 60, 0, FX_TPO, 97);
    chain(0, 0, 0); chain(1, 1, 0); chain(2, 0, 0);
    /* T2: an arpeggio; then a note held over two chains */
    note(2, 0, 60, 1, FX_ARP, 0x47); note(3, 0, 48, 1, FX_ARP, 0);
    chain(3, 2, 2); chain(4, 3, 20); chain(5, 20, 20);          /* (20: an empty phrase) */
    /* T3: a chord a bar, one phrase long, round and round */
    note(4, 4, 57, 2, FX_KIL, 20);
    chain(6, 4, -1);
    /* T4: what it plays is thrown each time */
    for (int i = 0; i < 16; i += 2) { note(5, i, 60, 3, FX_ARP, 0x10); prj.phrases[5].s[i].fx[1].cmd = FX_RND; prj.phrases[5].s[i].fx[1].val = 0xFF; }
    chain(7, 5, -1);
    /* T5: MIDI OUT; T7: no sample */
    note(6, 0, 64, 4, 0, 0); note(6, 8, F8_NOTE_OFF, F8_NONE, 0, 0); prj.phrases[6].s[8].vel = F8_NONE;
    note(7, 0, 60, 5, 0, 0);
    chain(8, 6, -1); chain(9, 7, -1);
    /* T8: nothing but one hit, after the tempo change */
    note(8, 12, 60, 0, 0, 0);
    chain(10, 20, 20); chain(11, 20, 8);
    /* T6: below the top's reach */
    note(9, 0, 72, 1, FX_KIL, 30);
    chain(12, 9, -1); chain(13, 9, 9);

    static const uint8_t rows[5][8] = {
        { 0,  3, 6, 7, 8, 255, 9, 10 },
        { 1,  4, 255, 7, 255, 255, 255, 11 },
        { 2,  5, 255, 255, 255, 12, 255, 10 },
        { 255, 255, 255, 255, 255, 255, 255, 255 },
        { 13, 255, 255, 255, 255, 255, 255, 255 } };
    for (int r = 0; r < 5; r++) for (int t = 0; t < 8; t++) prj.song[r][t] = rows[r][t];
}
