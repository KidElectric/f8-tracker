/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* Projects in the flash (fw/core/store/save.c) on a fake flash with the FM-1's rules: a save loads back byte for
 * byte; a save cut off at any write leaves the slot's last save; the copies cycle; garbage is free room; a project
 * too big is refused with nothing written; the last project opened reopens at boot (the settings' record); the
 * newest save, with none.   sh fw/tests/run_save.sh */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "seq/model.h"
#include "store/save.h"
#include "store/settings.h"
#include "fake_flash.h"

static uint32_t now;
uint32_t plat_ms(void) { return now; }

int save_fresh_ok(void);
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static f8_project_t want;
static uint32_t rng = 1;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static void some_project(int seed)      /* a few of everything changed */
{
    model_new();
    rng = (uint32_t)seed * 2654435761u + 1;
    snprintf(prj.name, F8_NAME, "SONG%d", seed);
    prj.tempo = (uint16_t)(90 + seed);
    for (int r = 0; r < 12; r++) for (int t = 0; t < 8; t++) if (rnd() & 1) prj.song[r * 3][t] = (uint8_t)(rnd() % 40);
    for (int c = 0; c < 40; c++) for (int i = 0; i < 16; i++) if (rnd() & 1) prj.chains[c].phrase[i] = (uint8_t)(rnd() % 60);
    for (int p = 0; p < 60; p++) for (int s = 0; s < 16; s++) if (rnd() % 3 == 0) {
        prj.phrases[p].s[s].note = (uint8_t)(rnd() % 128); prj.phrases[p].s[s].inst = (uint8_t)(rnd() % 8);
        prj.phrases[p].s[s].fx[1].cmd = (uint8_t)(rnd() % 50); prj.phrases[p].s[s].fx[1].val = (uint8_t)rnd();
    }
    for (int i = 0; i < 8; i++) { model_inst_default(&prj.insts[i], 1 + i % 5); prj.insts[i].cutoff = (uint8_t)rnd(); }
    prj.tables[0x83].s[2].fx[0].cmd = 3; prj.grooves[1].t[0] = 4;
    prj.insts[0].type = IT_NONE;        /* (instrument 0 made other than model_new's) */
    prj.key = (uint8_t)(seed % 12); prj.scale = (uint8_t)(seed % 16);
    prj.scales[seed % 16].en[2] = 1; prj.scales[seed % 16].det[5] = (int16_t)(seed % 100);   /* (a scale moved) */
    prj.chords[seed % 16][1] = (int8_t)-(seed % 9); prj.chords[seed % 16][5] = F8_CHORD_OFF;   /* (a chord moved) */
    prj.midi_map_chan = (uint8_t)(1 + seed % 16);       /* (MIDI mappings: a few, saved as a count and those) */
    prj.n_maps = (uint8_t)(1 + seed % 5);
    for (int i = 0; i < prj.n_maps; i++) {
        f8_map_t *m = &prj.maps[i];
        m->cc = (uint8_t)(rnd() & 0xFF); m->lo = (uint8_t)rnd(); m->hi = (uint8_t)rnd(); m->flo = 0; m->fhi = 0xFF;
        /* (a setting a mapping can name: the mixer's TRK n, an instrument's CUTOFF or p[k], a scale's EN) */
        uint32_t k = rnd() % 3, off = k == 0 ? (uint32_t)offsetof(f8_project_t, vol_track) + rnd() % 8
                   : k == 1 ? (uint32_t)offsetof(f8_project_t, insts) + (rnd() % 8) * (uint32_t)sizeof(f8_inst_t)
                              + (uint32_t)(rnd() & 1 ? offsetof(f8_inst_t, cutoff) : offsetof(f8_inst_t, p) + rnd() % 32)
                   : (uint32_t)offsetof(f8_project_t, scales) + (rnd() % 16) * (uint32_t)sizeof(f8_scale_t)
                     + (uint32_t)offsetof(f8_scale_t, en) + rnd() % 12;
        m->off[0] = (uint8_t)off; m->off[1] = (uint8_t)(off >> 8); m->off[2] = (uint8_t)(off >> 16);
    }
}


/* ---- the golden save (2026-11-25): what a save made then must load to, in every later build ----
 * NEVER EDIT golden_project or GOLDEN_CMDS: fw/tests/save_golden.bin was written from them, and the test is that
 * today's firmware still reads that file as this project. If it fails, a change has altered what a saved byte means
 * (a command's id, a setting's id, an enum's numbers, a layout over inst.p): put the meaning back, or move REVISION
 * and convert -- do not rewrite the file. (SAVE_GOLDEN_WRITE=1 writes it, once, when it is missing.) */
static const uint8_t GOLDEN_CMDS[] = {   /* every command as it stood, by name, in its id's place */
    FX_NONE, FX_ARP, FX_CHA, FX_DEL, FX_GRV, FX_HOP, FX_KIL, FX_RND, FX_RNL, FX_RET, FX_REP, FX_NTH, FX_PSL, FX_PBN,
    FX_PVB, FX_PVX, FX_SNG, FX_SED, FX_TBL, FX_THO, FX_TIC, FX_TBX, FX_TPO, FX_TSP, FX_OFF, FX_GGR, FX_RTO, FX_RMX,
    FX_ARC, FX_SCA, FX_SCG, FX_CHD, FX_ADD, FX_CRD, FX_VMV, FX_VT1, FX_VT2, FX_VT3, FX_VT4, FX_VT5, FX_VT6, FX_VT7,
    FX_VT8, FX_VMX, FX_VDE, FX_VRE, FX_XMT, FX_XMM, FX_XMF, FX_XMW, FX_XMR, FX_XDT, FX_XDF, FX_XDW, FX_XDR, FX_XRS,
    FX_XRD, FX_XRM, FX_XRF, FX_XRW, FX_XRZ, FX_DJC, FX_DJR, FX_DJT, FX_VOL, FX_PIT, FX_FIN, FX_CUT, FX_RES, FX_AMP,
    FX_LIM, FX_PAN, FX_DRY, FX_CHO, FX_DEL_SEND, FX_REV, FX_FLT, FX_MOD0, FX_MOD0 + 1, FX_MOD0 + 2, FX_MOD0 + 3,
    FX_MOD0 + 4, FX_MOD0 + 5, FX_MOD0 + 6, FX_MOD0 + 7, FX_MOD0 + 8, FX_MOD0 + 9, FX_MOD0 + 10, FX_MOD0 + 11,
    FX_MOD0 + 12, FX_MOD0 + 13, FX_MOD0 + 14, FX_MOD0 + 15, FX_MOD0 + 16, FX_MOD0 + 17, FX_MOD0 + 18, FX_MOD0 + 19,
    FX_MOD0 + 20, FX_MOD0 + 21, FX_MOD0 + 22, FX_MOD0 + 23, FX_MOD0 + 24, FX_MOD0 + 25, FX_MOD0 + 26, FX_MOD0 + 27,
    FX_MOD0 + 28, FX_MOD0 + 29, FX_MOD0 + 30, FX_MOD0 + 31, FX_SHP, FX_SIZ, FX_MUL, FX_WRP, FX_MIR, FX_ALG, FX_FM1,
    FX_FM2, FX_FM3, FX_FM4, FX_FMA, FX_FMB, FX_FMC, FX_FMD, FX_PLY, FX_STA, FX_LOP, FX_LEN, FX_SLI, FX_DEG, FX_CCA,
    FX_CCB, FX_CCC, FX_CCD, FX_CCE, FX_CCF, FX_CCG, FX_CCH, FX_CCI, FX_CCJ, FX_PGM, FX_MSH, FX_TIM, FX_COL, FX_RDX,
    FX_DMD, FX_DDC, FX_DTN, FX_DEX, FX_DLV, FX_HSF, FX_HSW, FX_HWD, FX_HSB,
};
static void golden_project(void)
{
    model_new();
    memcpy(prj.name, "GOLDEN\0\0\0\0\0", F8_NAME);
    prj.tempo = 133; prj.transpose = -3; prj.quantize = 4; prj.clock_out = 0;
    prj.vol_main = 0xE0; for (int i = 0; i < F8_TRACKS; i++) prj.vol_track[i] = (uint8_t)(0x80 + i);
    prj.vol_cho = 0x11; prj.vol_del = 0x22; prj.vol_rev = 0x33;
    prj.lim = 0x30; prj.djf = 0x60; prj.ott = 0x20;
    prj.soft_clip = 1; prj.lim_atk = 5; prj.lim_rel = 0x40; prj.dj_res = 0x90; prj.dj_type = DJT_BSHP;
    prj.eq_gain[1] = -450; prj.eq_freq[2] = 8000; prj.eq_q[0] = 0x30; prj.eq_type[1] = EQT_LOWSHELF; prj.eq_mode[2] = EQM_SIDE;
    prj.midi_sync_in = MS_CLOCK | MS_TRANSPORT; prj.midi_rec_chan = 2; prj.midi_rec_vel = 1; prj.midi_rec_del = 1;
    prj.midi_map_chan = 9; prj.midi_cue_chan = 10;
    static const uint8_t MODES[3] = { MM_MONO, MM_LEGATO, MM_POLY };
    for (int t = 0; t < F8_TRACKS; t++) { prj.midi_ch[t] = (uint8_t)(t + 1); prj.midi_tinst[t] = (uint8_t)t; prj.midi_tpg[t] = (uint8_t)(t & 1); prj.midi_tmode[t] = MODES[t % 3]; }
    for (int e = 0; e < FXE_COUNT; e++) for (int k = 0; k < FXP_COUNT; k++) prj.fx_p[e][k] = (uint8_t)(0x10 * e + k + 1);
    /* (by name, so a renumbered enum shows: every value below that is an enum's is set by its name) */
    prj.fx_p[FXE_MOD][FXP_TYPE] = MX_PHASER; prj.fx_p[FXE_DEL][FXP_FB] = 0xA1; prj.fx_p[FXE_REV][FXP_SHIM] = 0xA2;
    prj.fx_p[FXE_REV][FXP_DECAY] = 0xA3; prj.fx_p[FXE_MOD][FXP_RSEND] = 0xA4; prj.fx_p[FXE_DEL][FXP_TIME_R] = 0xA5;
    prj.key = 2; prj.scale = 3;
    memcpy(prj.scales[5].name, "GOLD", 4); prj.scales[5].en[2] = (uint8_t)!prj.scales[5].en[2]; prj.scales[5].det[7] = -150;
    prj.chords[3][0] = 2; prj.chords[3][1] = -5; prj.chords[3][5] = F8_CHORD_OFF;
    for (int r = 0; r < 40; r++) prj.song[r][r % F8_TRACKS] = (uint8_t)(r % 4);   /* (past 32 rows: two records) */
    prj.song[255][7] = 3;                                                        /* (the last row) */
    for (int c = 0; c < 4; c++) for (int i = 0; i < F8_STEPS; i++) { prj.chains[c].phrase[i] = (uint8_t)(c * 16 + i); prj.chains[c].tsp[i] = (int8_t)(i - 8); }
    /* every command, its id's place: phrases 10 on, three a step */
    for (unsigned i = 1; i < sizeof GOLDEN_CMDS; i++) {
        unsigned at = i - 1;
        f8_step_t *s = &prj.phrases[10 + at / 48].s[at / 3 % 16];
        s->note = (uint8_t)(36 + at % 48); s->vel = (uint8_t)at; s->inst = (uint8_t)(at % 8);
        s->fx[at % 3].cmd = GOLDEN_CMDS[i]; s->fx[at % 3].val = (uint8_t)(i * 7);
    }
    prj.phrases[0].s[15].note = F8_NOTE_OFF;
    for (int j = 0; j < F8_STEPS; j++) {
        f8_tstep_t *s = &prj.tables[0x81].s[j];
        s->n = (uint8_t)(int8_t)(j - 8); s->vel = (uint8_t)(j * 9); s->fx[j % 3].cmd = GOLDEN_CMDS[1 + j * 9]; s->fx[j % 3].val = (uint8_t)j;
    }
    prj.tables[5].s[2].fx[1].cmd = FX_VOL; prj.tables[5].s[2].fx[1].val = 0x44;
    prj.grooves[2].t[0] = 7; prj.grooves[2].t[1] = 5; prj.grooves[2].t[2] = 9;
    static const uint8_t TY[8] = { IT_NONE, IT_WAVSYNTH, IT_FMSYNTH, IT_SAMPLER, IT_MACROSYN, IT_DRUMSYN, IT_MIDIOUT, IT_HYPERSYN };
    static const uint8_t FL[5] = { FLT_OFF, FLT_LP, FLT_HP, FLT_BP, FLT_BS };
    static const uint8_t LI[6] = { LIM_CLIP, LIM_SIN, LIM_FOLD, LIM_WRAP, LIM_POST, LIM_POSTAD };
    static const uint8_t MTY[4] = { MT_AHD, MT_ADSR, MT_LFO, MT_TRACK }, MDE[4] = { MD_CUTOFF, MD_PAN, MD_MOD_BOTH, MD_ENGINE + 2 };
    for (int i = 0; i < 8; i++) {                    /* every instrument type, set off its defaults */
        f8_inst_t *in = &prj.insts[i];
        model_inst_default(in, TY[i]);
        memcpy(in->name, "GOLD-", 5); in->name[5] = (char)('0' + i);
        in->transp = (uint8_t)(i & 1); in->tic = (uint8_t)i;
        for (int k = 0; k < 32; k++) in->p[k] = (uint8_t)(k * 3 + i);
        in->filter = FL[i % 5]; in->cutoff = (uint8_t)(0x40 + i); in->res = 0x21; in->amp = 0x22;
        in->lim = LI[i % 6]; in->pan = 0x70; in->dry = 0xC0; in->cho = 0x10; in->del = 0x20; in->rev = 0x30;
        for (int s = 0; s < 4; s++) {
            f8_mod_t *m = &in->mod[s];
            m->type = MTY[(i + s) % 4]; m->dest = MDE[(i + s) % 4]; m->amt = (uint8_t)(0x30 + s);
            m->a = m->type == MT_LFO ? LFO_DRUNK : 1; m->b = m->type == MT_LFO ? LFO_ONCE : 2; m->c = 3; m->d = 4; m->src = (uint8_t)(0x80 + s);
        }
    }
    /* each engine's parameters by their names (a layout over inst.p moved shows) */
    prj.insts[1].p[WP_SHAPE] = WS_OVERFLOW; prj.insts[1].p[WP_MIRROR] = 0x9A;
    prj.insts[2].p[FP_ALGO] = 7; prj.insts[2].p[FP_OP + 2 * FP_OP_SIZE + FP_OP_FB] = 0x9B;
    prj.insts[2].p[FP_OPMOD + 3] = (uint8_t)(1 + 2 * FMT_COUNT + FMT_PIT); prj.insts[2].p[FP_MOD + 1] = 0x9C;
    prj.insts[3].p[SP_PLAY] = SM_BPMPP; prj.insts[3].p[SP_SLICE] = 0x9D; prj.insts[3].p[SP_DETUNE] = 0x9E;
    prj.insts[4].p[XP_SHAPE] = 0x21; prj.insts[4].p[XP_DEGRADE] = 0x9F;
    prj.insts[5].p[DP_MODEL] = 0x0A; prj.insts[5].p[DP_LEVEL] = 0xA0;
    prj.insts[6].p[MP_CHAN] = 0x0C; prj.insts[6].p[MP_CC + 4] = 0x4A; prj.insts[6].p[MP_CCV + 9] = MIDI_OFF;
    prj.insts[7].p[HP_SCALE] = HP_SCALE_TRACK; prj.insts[7].p[HP_SUBOSC] = 0xA1;
    prj.n_maps = 3;                                  /* a setting before the song, an instrument's, a scale's */
    const uint32_t mo[3] = { (uint32_t)offsetof(f8_project_t, vol_track) + 3,
                             (uint32_t)offsetof(f8_project_t, insts) + 4 * (uint32_t)sizeof(f8_inst_t) + (uint32_t)offsetof(f8_inst_t, cutoff),
                             (uint32_t)offsetof(f8_project_t, scales) + 5 * (uint32_t)sizeof(f8_scale_t) + (uint32_t)offsetof(f8_scale_t, en) + 2 };
    for (int i = 0; i < 3; i++) {
        f8_map_t *m = &prj.maps[i];
        m->cc = (uint8_t)(20 + i); m->lo = 0x10; m->hi = 0xE0; m->flo = 0; m->fhi = i == 2 ? 1 : 0xFF;
        m->off[0] = (uint8_t)mo[i]; m->off[1] = (uint8_t)(mo[i] >> 8); m->off[2] = (uint8_t)(mo[i] >> 16);
    }
}
static uint8_t gbuf[SAVE_ROOM], gbuf2[SAVE_ROOM + 512], gbuf3[SAVE_ROOM];
static f8_project_t gwant;
static void golden_tests(void)
{
    /* the command ids: every command one, none twice */
    {
        int bad = 0, seen[256] = { 0 };
        for (int c = 1; c < FX_COUNT; c++) {
            int id = save_cmd_id(c);
            if (!id || seen[id]++ || save_cmd_of(id) != c) { bad++; printf("  command %d (%s): id %d\n", c, f8_cmd_name(c), id); }
        }
        CHECK(!bad, "%d command(s) without one id of their own: add them to the END of save.c's CMD_OF_ID", bad);
    }
    /* the settings before the song: each written (the padding byte before the EQ's int16s is key_base's now) */
    {
        uint32_t n, un = 0;
        const uint8_t *cov = save_prj_covered(&n);
        for (uint32_t i = 0; i < n; i++) if (!cov[i]) { un++; if (un > 1) printf("  byte %u before the song is in no record\n", i); }
        CHECK(un <= 1, "%u bytes before the song are not saved: a setting with no PRJ_F id in save.c", un);
    }
    /* the golden save */
    golden_project();
    memcpy(&gwant, &prj, sizeof prj);
    uint32_t gn = save_encode_mem(gbuf, sizeof gbuf);
    CHECK(gn > 0, "the golden project does not encode");
    model_new();
    CHECK(save_decode_mem(gbuf, gn) == SAVE_OK && !memcmp(&prj, &gwant, sizeof prj), "the golden project does not round-trip");
    /* the phrase's rotation rides at the T_PHRASE record's end: a rotation-only change differs from the
     * factory phrase and loads back (an older record ends before the byte, and loads as 0 -- the golden one) */
    prj.phrases[2].rot = 7;
    uint32_t rn = save_encode_mem(gbuf, sizeof gbuf);
    model_new();
    CHECK(rn > 0 && save_decode_mem(gbuf, rn) == SAVE_OK && prj.phrases[2].rot == 7,
          "the phrase's rotation did not round-trip (%d)", prj.phrases[2].rot);
    /* the golden file is a REVISION 1 save: what it means now is the project above with every conversion since
     * applied -- REVISION 2, its LFOs' plain shapes (in ticks, then) their T shapes; REVISION 3 and 4, MIDI OUT's
     * and HYPERSYN's SCALE the track's (00 in the M8's numbering: the builder's HP_SCALE_TRACK, 10 then) */
    #define GOLDEN_REV 1
    f8_project_t *gconv = malloc(sizeof *gconv);
    memcpy(gconv, &gwant, sizeof *gconv);
    for (int i = 0; i < 8; i++)                      /* (the eight it sets: the rest are not in the save) */
        for (int s = 0; s < 4; s++)
            if (gconv->insts[i].mod[s].type == MT_LFO && gconv->insts[i].mod[s].a < LFO_TICK) gconv->insts[i].mod[s].a += LFO_TICK;
    for (int i = 0; i < 8; i++)                      /* (REVISION 3: MIDI OUT's SCALE the track's) */
        if (gconv->insts[i].type == IT_MIDIOUT) gconv->insts[i].p[MP_SCALE] = HP_SCALE_TRACK;
    FILE *f = fopen("fw/tests/save_golden.bin", "rb");
    if (!f && getenv("SAVE_GOLDEN_WRITE")) {
        f = fopen("fw/tests/save_golden.bin", "wb");
        fwrite(gbuf, 1, gn, f); fclose(f);
        printf("save: wrote fw/tests/save_golden.bin (%u bytes)\n", gn);
        f = fopen("fw/tests/save_golden.bin", "rb");
    }
    CHECK(f != NULL, "fw/tests/save_golden.bin is missing");
    if (f) {
        size_t n = fread(gbuf2, 1, sizeof gbuf2, f); fclose(f);
        model_new();
        save_decode_rev = GOLDEN_REV;
        int rc = save_decode_mem(gbuf2, (uint32_t)n);
        save_decode_rev = 4;
        int same = !memcmp(&prj, gconv, sizeof prj);
        if (!same) {
            const uint8_t *a = (const uint8_t *)gconv, *b = (const uint8_t *)&prj;
            for (size_t i = 0, k = 0; i < sizeof prj && k < 8; i++)
                if (a[i] != b[i]) { printf("  golden: byte %zu of prj is %02X, was %02X\n", i, b[i], a[i]); k++; }
        }
        CHECK(rc == SAVE_OK && same, "THE GOLDEN SAVE (2026-11-25) NO LONGER LOADS AS IT WAS: a saved byte's meaning changed");
    }
    free(gconv);
    /* every byte the positional records carry, off its default: an instrument of each type, a phrase's and a
     * table's every step, a chain, a groove -- all back whole (a field the records forgot would come back as its
     * default and fail here) */
    {
        model_new();
        uint32_t x = 99;
        #define XR() (x ^= x << 13, x ^= x >> 17, x ^= x << 5, x)
        for (int i = 0; i < IT_COUNT; i++) {
            uint8_t *b = (uint8_t *)&prj.insts[20 + i];
            for (unsigned k = 0; k < sizeof(f8_inst_t); k++) b[k] = (uint8_t)XR();
            prj.insts[20 + i].type = (uint8_t)i;
        }
        for (int j = 0; j < F8_STEPS; j++) {
            f8_step_t *s = &prj.phrases[70].s[j]; f8_tstep_t *u = &prj.tables[0x90].s[j];
            s->note = (uint8_t)XR(); s->vel = (uint8_t)XR(); s->inst = (uint8_t)XR(); u->n = (uint8_t)XR(); u->vel = (uint8_t)XR();
            for (int c = 0; c < 3; c++) {
                s->fx[c].cmd = (uint8_t)(1 + XR() % (FX_COUNT - 1)); s->fx[c].val = (uint8_t)XR();
                u->fx[c].cmd = (uint8_t)(1 + XR() % (FX_COUNT - 1)); u->fx[c].val = (uint8_t)XR();
            }
            prj.chains[60].phrase[j] = (uint8_t)XR(); prj.chains[60].tsp[j] = (int8_t)XR(); prj.grooves[9].t[j] = (uint8_t)XR();
        }
        #undef XR
        memcpy(&want, &prj, sizeof prj);
        uint32_t n = save_encode_mem(gbuf3, sizeof gbuf3);
        model_new();
        CHECK(n && save_decode_mem(gbuf3, n) == SAVE_OK && !memcmp(&prj, &want, sizeof prj),
              "an instrument, step, chain or groove with every byte set did not come back whole: a field not saved");
    }
    /* HYPERSYN's SHAPE: SAW by default, and back whole */
    {
        model_new();
        model_inst_default(&prj.insts[9], IT_HYPERSYN);
        CHECK(prj.insts[9].p[HP_SHAPE] == 0, "a new HYPERSYN is not on SAW");
        prj.insts[9].p[HP_SHAPE] = 0x0B;
        uint32_t n = save_encode_mem(gbuf3, sizeof gbuf3);
        model_new();
        CHECK(n && save_decode_mem(gbuf3, n) == SAVE_OK && prj.insts[9].type == IT_HYPERSYN && prj.insts[9].p[HP_SHAPE] == 0x0B,
              "HYPERSYN's SHAPE does not round-trip (%02X)", prj.insts[9].p[HP_SHAPE]);
    }
    /* a newer save: a record this firmware does not know, and records longer than it knows (their ends ignored) */
    {
        uint32_t o = 0;
        const uint8_t junk[9] = { 0xBC, 0x7A, 5, 0, 1, 2, 3, 4, 5 };   /* tag 7ABC, 5 bytes */
        memcpy(gbuf2, junk, 9); o = 9;
        for (uint32_t at = 0; at + 4 <= gn; ) {
            uint32_t tag = gbuf[at] | (uint32_t)gbuf[at + 1] << 8, len = gbuf[at + 2] | (uint32_t)gbuf[at + 3] << 8;
            int grow = tag >= 0x0200;                 /* (every record but the settings' grows 3 bytes) */
            uint32_t nl = len + (grow ? 3u : 0u);
            gbuf2[o] = (uint8_t)tag; gbuf2[o + 1] = (uint8_t)(tag >> 8); gbuf2[o + 2] = (uint8_t)nl; gbuf2[o + 3] = (uint8_t)(nl >> 8);
            memcpy(gbuf2 + o + 4, gbuf + at + 4, len);
            if (grow) memset(gbuf2 + o + 4 + len, 0xEE, 3);
            o += 4 + nl; at += 4 + len;
        }
        model_new();
        CHECK(save_decode_mem(gbuf2, o) == SAVE_OK && !memcmp(&prj, &gwant, sizeof prj),
              "a newer save (an unknown record, records longer than these) did not load as the same project");
    }
    /* an older save: an instrument record without its modulation slots loads them as its type's defaults */
    {
        uint32_t o = 0;
        for (uint32_t at = 0; at + 4 <= gn; ) {
            uint32_t tag = gbuf[at] | (uint32_t)gbuf[at + 1] << 8, len = gbuf[at + 2] | (uint32_t)gbuf[at + 3] << 8;
            uint32_t nl = len;
            if (tag == 0x0207 && gbuf[at + 4] == 3) nl = len - (2 + 4 * (uint32_t)sizeof(f8_mod_t));   /* (instrument 3) */
            memcpy(gbuf2 + o, gbuf + at, 4 + nl);
            gbuf2[o + 2] = (uint8_t)nl; gbuf2[o + 3] = (uint8_t)(nl >> 8);
            o += 4 + nl; at += 4 + len;
        }
        model_new();
        int rc = save_decode_mem(gbuf2, o);
        f8_inst_t d; model_inst_default(&d, gwant.insts[3].type);
        CHECK(rc == SAVE_OK && !memcmp(prj.insts[3].mod, d.mod, sizeof d.mod) && prj.insts[3].rev == gwant.insts[3].rev
              && !memcmp(&prj.insts[4], &gwant.insts[4], sizeof prj.insts[4]),
              "an older save's instrument (no mod slots): not its type's defaults there, its own the rest");
    }
    /* the library's page: an instrument with every byte set, its table every step full, still fits */
    {
        model_new();
        f8_inst_t *in = &prj.insts[2];
        model_inst_default(in, IT_MIDIOUT);
        memset(in->name, 'W', F8_NAME - 1);
        for (int k = 0; k < 32; k++) in->p[k] = 0x7E;
        for (int s = 0; s < 4; s++) memset(&in->mod[s], 0x55, sizeof in->mod[s]);
        for (int j = 0; j < F8_STEPS; j++) {
            prj.tables[2].s[j].n = 0x0C; prj.tables[2].s[j].vel = 0x40;
            for (int c = 0; c < 3; c++) { prj.tables[2].s[j].fx[c].cmd = FX_VOL; prj.tables[2].s[j].fx[c].val = 0x33; }
        }
        uint32_t sz = inst_lib_entry_size(2);
        printf("save: the fullest library entry takes %u of 256 bytes\n", sz);
        CHECK(sz <= 256, "the fullest instrument and table do not fit the library's page (%u)", sz);
        ff_reset(0xFF);
        f8_inst_t wi = *in; f8_table_t wt = prj.tables[2];
        CHECK(inst_lib_write(40, 2) == SAVE_OK, "library: the fullest entry did not save");
        model_new();
        CHECK(inst_lib_load(40, 6) == SAVE_OK && !memcmp(&prj.insts[6], &wi, sizeof wi) && !memcmp(&prj.tables[6], &wt, sizeof wt),
              "library: the fullest entry did not load back");
    }
}

int main(void)
{
    model_new();
    CHECK(save_fresh_ok(), "save.c's idea of a new project is not model_new's (update fresh())");
    save_slot_t L[SAVE_SLOTS_ALL];

    /* empty flash, and one of 0x00 (as written by something else) or random: nothing listed, nothing loads */
    for (int f = 0; f < 3; f++) {
        ff_reset(f == 0 ? 0xFF : 0x00);
        if (f == 2) for (uint32_t i = 0x93000; i < 0xFF000; i++) ff_mem[i] = (uint8_t)rnd();
        settings_boot();                  /* (the record with the flash: a first power-on is the defaults) */
        save_scan(L);
        int any = 0; for (int s = 0; s < SAVE_SLOTS_ALL; s++) any |= L[s].used;
        CHECK(!any, "flash fill %d: a slot listed", f);
        CHECK(save_boot() < 0, "flash fill %d: something loaded at boot", f);
        some_project(7);
        CHECK(save_write(3) == SAVE_OK, "flash fill %d: the save failed", f);
        memcpy(&want, &prj, sizeof prj);
        model_new();
        CHECK(save_load(3) == SAVE_OK && !memcmp(&prj, &want, sizeof prj), "flash fill %d: not loaded back byte for byte", f);
    }

    /* the demo song (what a boot with no project opens): it decodes, fills no slot, and needs no user sample */
    {
        ff_reset(0xFF); settings_boot(); save_scan(L);
        CHECK(save_boot() < 0 && save_demo() == SAVE_OK, "the demo song does not decode");
        CHECK(!strncmp(prj.name, "F8-DEMO", 7) && save_boot() < 0, "the demo song: %s, or it filled a slot", prj.name);
        CHECK(save_demo() == SAVE_OK, "the demo song, again");
        /* PROJECT_008 is it while nothing is saved there: loaded, it is the one a power-on reopens; a save replaces it,
         * and that save deleted, it is back. No other empty slot has it */
        CHECK(save_is_demo(SAVE_DEMO_SLOT) && !save_is_demo(0), "the demo's slot");
        CHECK(save_load(SAVE_DEMO_SLOT) == SAVE_OK && !strncmp(prj.name, SAVE_DEMO_NAME, 7), "the demo's slot loaded %s", prj.name);
        model_new();
        CHECK(save_boot() == SAVE_DEMO_SLOT && !strncmp(prj.name, SAVE_DEMO_NAME, 7), "the demo open, a power-on: %s", prj.name);
        CHECK(save_load(3) == SAVE_OK && strncmp(prj.name, SAVE_DEMO_NAME, 7), "an empty slot loaded the demo");
        some_project(4); memcpy(&want, &prj, sizeof prj);
        CHECK(save_write(SAVE_DEMO_SLOT) == SAVE_OK && !save_is_demo(SAVE_DEMO_SLOT), "a save over the demo");
        model_new();
        CHECK(save_load(SAVE_DEMO_SLOT) == SAVE_OK && !memcmp(&prj, &want, sizeof prj), "the save over the demo, loaded");
        CHECK(save_delete(SAVE_DEMO_SLOT) == SAVE_OK && save_is_demo(SAVE_DEMO_SLOT), "that save deleted: no demo");
        CHECK(save_preview(SAVE_DEMO_SLOT) == SAVE_OK && !strncmp(prj.name, SAVE_DEMO_NAME, 7), "the demo previewed: %s", prj.name);
        int cells = 0, used = 0;
        for (int r = 0; r < F8_SONG_ROWS; r++) for (int t = 0; t < F8_TRACKS; t++) cells += prj.song[r][t] != F8_NONE;
        for (int i = 0; i < F8_INSTS; i++) {
            const f8_inst_t *in = &prj.insts[i];
            if (in->type == IT_NONE) continue;
            used++;
            if (getenv("DEMO")) printf("demo: inst %02X %s %.12s sample %d\n", i, f8_inst_type_name(in->type), in->name, in->type == IT_SAMPLER ? in->p[SP_SAMPLE] : -1);
            CHECK(in->type != IT_SAMPLER || in->p[SP_SAMPLE] < SMP_GONE, "the demo's instrument %02X plays sample %d, not a built-in", i, in->p[SP_SAMPLE]);
        }
        CHECK(cells && used, "the demo song is empty");
        printf("save: the demo song is %s, %d BPM, %d song cells, %d instruments, %u MIDI maps\n", prj.name, prj.tempo, cells, used, (unsigned)prj.n_maps);
    }

    /* the list, the boot load (the newest) */
    ff_reset(0xFF);
    settings_boot();
    some_project(1); CHECK(save_write(0) == SAVE_OK, "save 0");
    some_project(2); CHECK(save_write(5) == SAVE_OK, "save 5");
    memcpy(&want, &prj, sizeof prj);
    save_scan(L);
    CHECK(L[0].used && L[5].used && !L[1].used && L[0].ok && !strcmp(L[5].name, "SONG2"), "the list: %d %d %d %s",
          L[0].used, L[5].used, L[1].used, L[5].name);
    model_new();
    CHECK(save_boot() == 5 && !memcmp(&prj, &want, sizeof prj) && save_current() == 5, "boot: not the newest (slot 5)");

    /* the preview: slot 0's project in prj while the open one (slot 5's, edited) waits in the held song; the held song
     * comes back byte for byte with its open slot; the hold is never listed, never a slot, and frees its copy */
    {
        f8_project_t was;
        some_project(33);                 /* (slot 5's song, edited: not what the flash holds) */
        memcpy(&was, &prj, sizeof prj);
        CHECK(save_current() == 5, "preview: the open slot is %d, not 5", save_current());
        CHECK(save_hold() == SAVE_OK && save_hold_exists(), "preview: the hold was not written");
        save_scan(L);
        int used = 0; for (int s = 0; s < SAVE_SLOTS_ALL; s++) used += L[s].used;
        CHECK(used == 2 && L[0].used && L[5].used, "preview: the hold is listed (%d slots used)", used);
        CHECK(save_preview(0) == SAVE_OK && save_current() == 5, "preview: slot 0 did not load, or moved the open slot (%d)", save_current());
        some_project(1);                  /* (slot 0's song as some_project(1) made it) */
        f8_project_t s0;
        memcpy(&s0, &prj, sizeof prj);
        CHECK(save_preview(0) == SAVE_OK && !memcmp(&prj, &s0, sizeof prj), "preview: slot 0 is not what was saved");
        CHECK(save_preview(3) == SAVE_E_NONE, "preview: an empty slot did not say so");
        CHECK(save_hold_restore() == SAVE_OK && !memcmp(&prj, &was, sizeof prj), "preview: the held song is not back byte for byte");
        CHECK(save_current() == 5 && !save_hold_exists(), "preview: open slot %d after the restore, hold still there %d", save_current(), save_hold_exists());
        CHECK(save_hold_restore() == SAVE_E_NONE, "preview: a second restore found a hold");
        /* the power cut mid-preview: the hold is found at boot, the edited song given back as it was */
        CHECK(save_hold() == SAVE_OK, "preview: hold again");
        CHECK(save_preview(0) == SAVE_OK, "preview: slot 0 again");
        model_new();
        CHECK(save_boot() == 5 && save_recovered() && !memcmp(&prj, &was, sizeof prj) && !save_hold_exists(),
              "boot: the held song not recovered (recovered %d)", save_recovered());
        CHECK(save_boot() == 5 && !save_recovered(), "boot: recovered again with no hold");
        /* held, then dropped (the previewed song taken): nothing held, nothing at boot */
        CHECK(save_hold() == SAVE_OK, "hold for the drop");
        save_hold_drop();
        CHECK(!save_hold_exists(), "the hold dropped is still there");
        save_write(5);                    /* (slot 5 is the song as it was: the later checks start from the flash's) */
        some_project(2);
        save_write(5);
        memcpy(&want, &prj, sizeof prj);
    }

    /* overwriting one slot again and again: the copies cycle, every save loads, the other slot stays */
    for (int k = 0; k < 60; k++) {
        some_project(100 + k);
        CHECK(save_write(5) == SAVE_OK, "overwrite %d failed", k);
    }
    memcpy(&want, &prj, sizeof prj);
    model_new();
    CHECK(save_load(5) == SAVE_OK && !memcmp(&prj, &want, sizeof prj), "after 60 overwrites: not the last");
    some_project(1); memcpy(&want, &prj, sizeof prj); model_new();
    CHECK(save_load(0) == SAVE_OK && !memcmp(&prj, &want, sizeof prj), "slot 0 changed by slot 5's saves");

    /* the last project opened (the settings' record): a power cycle reopens it, not the newest save; its slot
     * deleted, the newest save, as before */
    some_project(8); CHECK(save_load(0) == SAVE_OK, "open slot 0 (the last opened; slot 5 the newest save)");
    CHECK(save_current() == 0, "open: the current slot, got %d", save_current());
    memcpy(&want, &prj, sizeof prj);
    now += 300; settings_flush();         /* (a moment: the record into the flash) */
    settings_boot();                      /* (a power cycle) */
    CHECK(settings.last_slot == 0, "the record kept the last slot, got %u", settings.last_slot);
    model_new();
    CHECK(save_boot() == 0 && !memcmp(&prj, &want, sizeof prj) && save_current() == 0,
          "the boot: not the newest save (slot 5) but the last opened (slot 0)");
    CHECK(save_delete(0) == SAVE_OK, "delete the last slot");
    now += 300; settings_flush();
    settings_boot();
    CHECK(settings.last_slot == 0xFF, "the delete cleared the record, got %u", settings.last_slot);
    model_new();
    CHECK(save_boot() == 5 && save_current() == 5, "its slot gone: the boot, the newest save");

    /* a power cut at every write of a save: the slot loads either the old or (only when whole) the new */
    some_project(2000); CHECK(save_write(1) == SAVE_OK, "save 1");
    f8_project_t *old = malloc(sizeof *old); memcpy(old, &prj, sizeof prj);
    some_project(2001);
    f8_project_t *nu = malloc(sizeof *nu); memcpy(nu, &prj, sizeof prj);
    ff_fail_after = -1; ff_writes = 0;
    { uint8_t *keep = malloc(sizeof ff_mem); memcpy(keep, ff_mem, sizeof ff_mem);
      CHECK(save_write(1) == SAVE_OK, "the full save");
      uint32_t total = ff_writes;
      int bad = 0;
      for (uint32_t cut = 0; cut <= total; cut++) {
          memcpy(ff_mem, keep, sizeof ff_mem);
          memcpy(&prj, nu, sizeof prj);
          ff_fail_after = (int)cut;
          int rc = save_write(1);
          ff_fail_after = -1;
          model_new();
          int lr = save_load(1);
          int is_old = !memcmp(&prj, old, sizeof prj), is_new = !memcmp(&prj, nu, sizeof prj);
          if (lr != SAVE_OK || !(is_old || is_new) || (rc == SAVE_OK && !is_new)) { bad++; printf("  cut after %u writes: save %d load %d old %d new %d\n", cut, rc, lr, is_old, is_new); }
      }
      CHECK(!bad, "power cuts: %d of %u left slot 1 wrong", bad, total + 1);
      free(keep); }
    free(old); free(nu);

    /* too big: every phrase full, every instrument changed: refused, nothing written */
    ff_reset(0xFF);
    some_project(3); CHECK(save_write(2) == SAVE_OK, "save 2");
    memcpy(&want, &prj, sizeof prj);
    for (int p = 0; p < F8_PHRASES; p++) for (int s = 0; s < 16; s++) prj.phrases[p].s[s].note = (uint8_t)(s + p);
    ff_writes = 0;
    CHECK(save_write(2) == SAVE_E_BIG && ff_writes == 0, "too big: %u writes", ff_writes);
    model_new();
    CHECK(save_load(2) == SAVE_OK && !memcmp(&prj, &want, sizeof prj), "too big: the old save changed");

    /* the instruments' library: saved and loaded with the table; slots apart; many overwrites; power cuts */
    {
        static f8_inst_t wi; static f8_table_t wt;
        ff_reset(0xFF);
        inst_slot_t IL[INST_SLOTS];
        inst_lib_scan(IL);
        int any = 0; for (int i = 0; i < INST_SLOTS; i++) any |= IL[i].used;
        CHECK(!any, "library: an empty flash lists instruments");
        model_new();
        model_inst_default(&prj.insts[5], IT_FMSYNTH); memcpy(prj.insts[5].name, "BELL", 4); prj.insts[5].cutoff = 0x42;
        prj.tables[5].s[3].fx[0].cmd = 7; prj.tables[5].s[3].fx[0].val = 9;
        wi = prj.insts[5]; wt = prj.tables[5];
        CHECK(inst_lib_write(17, 5) == SAVE_OK, "library: save 17");
        model_inst_default(&prj.insts[9], IT_SAMPLER); memcpy(prj.insts[9].name, "KIT2", 4);
        CHECK(inst_lib_write(18, 9) == SAVE_OK && inst_lib_write(119, 9) == SAVE_OK && inst_lib_write(0, 9) == SAVE_OK,
              "library: saves 18, 119, 0");
        inst_lib_scan(IL);
        CHECK(IL[17].used && IL[17].type == IT_FMSYNTH && !strncmp(IL[17].name, "BELL", 4) && IL[18].used &&
              IL[18].type == IT_SAMPLER && IL[119].used && IL[0].used && !IL[16].used, "library: the list");
        model_new();
        CHECK(inst_lib_load(17, 40) == SAVE_OK && !memcmp(&prj.insts[40], &wi, sizeof wi) &&
              !memcmp(&prj.tables[40], &wt, sizeof wt), "library: 17 not loaded back with its table");
        CHECK(inst_lib_load(16, 40) == SAVE_E_NONE, "library: an empty slot loaded");
        for (int k = 0; k < 50; k++) { prj.insts[9].cutoff = (uint8_t)k; CHECK(inst_lib_write(18 + k % 3, 9) == SAVE_OK, "overwrite %d", k); }
        CHECK(inst_lib_load(17, 41) == SAVE_OK && !memcmp(&prj.insts[41], &wi, sizeof wi), "library: 17 changed by its neighbors' saves");
        /* a cut at every write of a save of 17: 17 loads the old or the whole new */
        uint8_t *keep = malloc(sizeof ff_mem); memcpy(keep, ff_mem, sizeof ff_mem);
        f8_inst_t nu = wi; nu.cutoff = 0x99;
        prj.insts[5] = nu;
        ff_writes = 0; CHECK(inst_lib_write(17, 5) == SAVE_OK, "library: the full save");
        uint32_t total = ff_writes; int bad = 0;
        for (uint32_t cut = 0; cut <= total; cut++) {
            memcpy(ff_mem, keep, sizeof ff_mem);
            ff_fail_after = (int)cut; int rc = inst_lib_write(17, 5); ff_fail_after = -1;
            memset(&prj.insts[42], 0, sizeof prj.insts[42]);
            int lr = inst_lib_load(17, 42);
            int is_old = !memcmp(&prj.insts[42], &wi, sizeof wi), is_new = !memcmp(&prj.insts[42], &nu, sizeof nu);
            int n18 = inst_lib_load(18, 43) == SAVE_OK;
            if (lr != SAVE_OK || !(is_old || is_new) || (rc == SAVE_OK && !is_new) || !n18) bad++;
        }
        CHECK(!bad, "library power cuts: %d of %u wrong", bad, total + 1);
        free(keep);
        /* garbage there: nothing listed, saves work */
        for (uint32_t i = 0xD7000; i < 0xE0000; i++) ff_mem[i] = (uint8_t)rnd();
        inst_lib_scan(IL); any = 0; for (int i = 0; i < INST_SLOTS; i++) any |= IL[i].used;
        CHECK(!any, "library: garbage listed");
        CHECK(inst_lib_write(60, 5) == SAVE_OK && inst_lib_load(60, 44) == SAVE_OK, "library: a save over garbage");
        /* deleting: the slot empty, its neighbors kept */
        CHECK(inst_lib_write(61, 5) == SAVE_OK && inst_lib_delete(60) == SAVE_OK, "library: save 61, delete 60");
        inst_lib_scan(IL);
        CHECK(!IL[60].used && IL[61].used && inst_lib_load(60, 45) == SAVE_E_NONE, "library: 60 not deleted, or 61 lost");
    }

    /* deleting a project: the slot empty (all its copies), the others kept */
    ff_reset(0xFF);
    some_project(5); save_write(4); save_write(4); some_project(6); save_write(6);
    CHECK(save_delete(4) == SAVE_OK, "delete 4");
    save_scan(L);
    CHECK(!L[4].used && L[6].used && save_load(4) == SAVE_OK && save_load(6) == SAVE_OK, "after deleting 4: %d %d", L[4].used, L[6].used);

    /* A save the firmware cannot vouch for is never loaded as data. This matters more since FORMAT 3 -> 4: the FX
     * commands were renumbered, so an old save's command bytes mean different commands now, and the layout check
     * cannot see it (no struct changed size) -- the format byte is what retires them. Two cases, and the second
     * is the one reachable from here: a whole header of another format is refused by loadable() (SAVE_E_FORMAT),
     * while a damaged one fails read_hdr and reads as an empty slot, so the load makes a NEW project rather than
     * the old one's data. (Writing a valid old-format header would need save.c's own CRC, which is private.) */
    ff_reset(0xFF);
    some_project(3);
    CHECK(save_write(2) == SAVE_OK, "write for the format check");
    save_scan(L);
    char saved_name[F8_NAME];
    memcpy(saved_name, L[2].name, F8_NAME);
    /* the slot's newest copy: the copies rotate, so find the header that names slot 2 */
    uint8_t *hdr = 0;
    for (int c = 0; c < 23; c++) {
        uint32_t a = c < 17 ? 0x93000u + (uint32_t)c * 0x4000u : 0xE5000u + (uint32_t)(c - 17) * 0x4000u;
        uint8_t *p = (uint8_t *)plat_flash_ptr(a);
        if (p && p[0] == 'F' && p[1] == 'M' && p[2] == '8' && p[3] == 'P' && p[5] == 2) hdr = p;
    }
    CHECK(hdr != 0 && saved_name[0], "the slot's header (magic FM8P, slot 2) and its name");
    if (hdr) {
        hdr[4] = 3;                         /* (the format before this one; its header CRC no longer matches) */
        save_scan(L);
        CHECK(!L[2].ok, "a save this firmware cannot vouch for reads as loadable");
        CHECK(save_load(2) == SAVE_OK, "loading a damaged slot should make a new project, not fail");
        CHECK(memcmp(prj.name, saved_name, F8_NAME) != 0, "a damaged save's project was loaded as data");
    }

    /* An older format's save, its header whole (re-stamped and its CRC made again, as the older firmware wrote
     * it): before a release old saves are retired, not converted -- so it is listed (filled, not loadable),
     * refused as OLDER FORMAT, never what boot loads, and REC's delete clears it. */
    ff_reset(0xFF);
    some_project(11);
    CHECK(save_write(7) == SAVE_OK, "write for the older-format check");
    {
        uint8_t *h = 0;
        for (int c = 0; c < 23; c++) {
            uint32_t a = c < 17 ? 0x93000u + (uint32_t)c * 0x4000u : 0xE5000u + (uint32_t)(c - 17) * 0x4000u;
            uint8_t *p = (uint8_t *)plat_flash_ptr(a);
            if (p && !memcmp(p, "FM8P", 4) && p[5] == 7) h = p;
        }
        CHECK(h != 0, "the older-format check's header");
        if (h) {
            const uint32_t hn = 4 + 4 + 16 + F8_NAME;   /* (the header up to its own CRC: save.c's hdr_t) */
            h[4] = (uint8_t)(h[4] - 1);                  /* (the format before this one) */
            uint32_t c = 0xFFFFFFFFu;
            for (uint32_t i = 0; i < hn; i++) {
                c ^= h[i];
                for (int k = 0; k < 8; k++) c = c & 1u ? (c >> 1) ^ 0xEDB88320u : c >> 1;
            }
            c = ~c;
            memcpy(h + hn, &c, 4);
            save_scan(L);
            CHECK(L[7].used && !L[7].ok, "an older format's save: listed %d, loadable %d (want filled, not loadable)",
                  L[7].used, L[7].ok);
            CHECK(save_load(7) == SAVE_E_FORMAT, "an older format's save was not refused as OLDER FORMAT");
            CHECK(save_boot() != 7, "boot loaded an older format's save");
            CHECK(save_delete(7) == SAVE_OK, "an older format's save could not be deleted");
            save_scan(L);
            CHECK(!L[7].used, "an older format's save still listed after its delete");
        }
    }

    golden_tests();

    /* a typical project's size */
    some_project(4);
    /* 8 slots (2026-11-30): a save into 9-22 refused; the eight saved on an empty flash leave the bank's region
     * (0x93000-0xCB000) empty; an OLD slot's save there (as the firmware of 22 left them) is listed, loads, deletes */
    {
        ff_reset(0xFF);
        CHECK(save_write(SAVE_SLOTS) != SAVE_OK && save_write(SAVE_SLOTS_ALL - 1) != SAVE_OK, "a save into an old slot was taken");
        for (int sl = 0; sl < SAVE_SLOTS; sl++) { some_project(100 + sl); CHECK(save_write(sl) == SAVE_OK, "8 slots: save %d", sl); }
        for (int k = 0; k < 3; k++) for (int sl = 0; sl < SAVE_SLOTS; sl++) { some_project(200 + sl); save_write(sl); }
        int in_bank = 0;
        for (uint32_t a = 0x93000; a < 0xCB000; a += 0x4000) in_bank += !memcmp(ff_mem + a, "FM8P", 4);
        CHECK(in_bank == 0, "8 slots saved and saved over: %d copies in the bank's region", in_bank);
        /* an old save: slot 3's copy moved to 0x97000 and renamed slot 15 */
        uint32_t from = 0;
        for (uint32_t a = 0xCB000; a < 0xFF000; a += 0x4000) if (!memcmp(ff_mem + a, "FM8P", 4) && ff_mem[a + 5] == 3) from = a;
        CHECK(from != 0, "slot 3's copy");
        if (from) {
            memcpy(ff_mem + 0x97000, ff_mem + from, 0x4000);
            ff_mem[0x97000 + 5] = 15;
            uint32_t c = ~0u;
            for (int i = 0; i < 36; i++) { c ^= ff_mem[0x97000 + i]; for (int k = 0; k < 8; k++) c = c & 1u ? (c >> 1) ^ 0xEDB88320u : c >> 1; }
            c = ~c;
            memcpy(ff_mem + 0x97000 + 36, &c, 4);
        }
        save_slot_t L[SAVE_SLOTS_ALL];
        save_scan(L);
        CHECK(L[15].used && L[15].ok && L[3].used, "the old slot 15 not listed (%d %d)", L[15].used, L[15].ok);
        some_project(203); want = prj; model_new();
        CHECK(save_load(15) == SAVE_OK && !memcmp(&prj, &want, sizeof prj), "the old slot 15 does not load as slot 3's project");
        CHECK(save_delete(15) == SAVE_OK, "the old slot 15 not deleted");
        save_scan(L);
        CHECK(!L[15].used && L[3].used, "after deleting the old slot 15: %d %d", L[15].used, L[3].used);
    }
    printf("save: a project of 40 chains, 60 phrases, 8 instruments takes %u of %u bytes\n", save_size(), SAVE_ROOM);
    printf("save: %s\n", fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
