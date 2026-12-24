/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* Every FX command the help offers an instrument type must do something: a song is played through the player
 * and the whole mix rendered, once with nothing in the phrase's FX column and once with the command in it, and
 * the two must differ for some value of the command. The whole table is printed before the verdict, so one run
 * shows every command that is offered and does nothing (mods_test's shape of bug, for the phrase's commands).
 *
 * The song gives every command something to act on: all eight tracks play (VT1-VT8), the instrument sends to the
 * three effects (VMX VDE VRE, and the X block's settings), has a filter part-way (CUT RES FLT), a table with notes in it (TBL TBX TIC THO),
 * a second groove that differs from the first (GRV GGR), a second song row (SNG), and its modulation slot set to
 * the type the command speaks to (EA AT HO DE RT on an envelope; LA LF LT on an LFO), each with a destination,
 * some AMP (LIM), each FM operator routing one of MOD1-4 (FM1-FM4), and a SAMPLER looping a short region with
 * its note's pitch (LOP, PSL). A command that acts on another one gets that other one beside it, in its baseline
 * as well, so only the command itself differs: REP and RND a command before them to repeat or roll, RTO a REP
 * running, SED a RND to seed, ARC an ARP to shape; RMX sits on track 2, with a track to its left to turn.
 * MIDI OUT's commands send MIDI, not sound, and are not here. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "app.h"
#include "seq/model.h"
#include "seq/player.h"
#include "boot_blank.h"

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

#define HALVES (2 * PLAT_RATE / PLAT_HALF + 20) /* two seconds and a bit: a phrase at 120, and the start of the next */
static int16_t base[HALVES * PLAT_HALF * 2], out[HALVES * PLAT_HALF * 2];

/* the song: track 0 plays phrase 0 (the command's), tracks 1-7 phrase 1 (the same notes, an octave down); a
 * second song row; instrument 0 of the type. on: the command itself in phrase 0 (its context is there either way) */
static void song(int type, int cmd, int val, int on)
{
    boot_blank();
    now_ms = 0;
    f8_inst_t *in = &prj.insts[0];
    model_inst_default(in, type);
    in->transp = 1;                     /* (TRANSP on, every type: the drums' default is off, and the scale and
                                         * transpose commands are gated on it) */
    in->filter = FLT_LP; in->cutoff = 0xA0; in->res = 0x40;
    in->cho = in->del = in->rev = 0x80;
    in->amp = 0x40;
    if (type == IT_SAMPLER) { in->p[SP_SLICE] = 0; in->p[SP_PLAY] = SM_FWDLOOP; in->p[SP_LENGTH] = 0x20; in->p[SP_LOOP] = 0x40; }
    if (type == IT_FMSYNTH)
        for (int o = 0; o < 4; o++) {
            in->p[FP_MOD + o] = 0x80;
            in->p[FP_OP + o * FP_OP_SIZE + FP_OP_FB] = 0x40;
            in->p[FP_OPMOD + o * 2] = (uint8_t)(1 + o * FMT_COUNT + o);   /* A: MOD1 LEV, B: MOD2 RAT, C: MOD3 PIT, D: MOD4 FBK */
        }
    in->mod[1].dest = MD_CUTOFF; in->mod[2].dest = MD_CUTOFF; in->mod[3].dest = MD_PAN;
    if (cmd >= FX_MOD0 && cmd < FX_MOD_END) {                /* the slot the command speaks to, of its kind */
        const int n = (cmd - FX_MOD0) / 8, k = (cmd - FX_MOD0) % 8;
        f8_mod_t *m = &in->mod[n];
        const int lfo = k >= FX_MOD_LAMT;
        m->type = lfo ? MT_LFO : MT_AHD;
        m->dest = n == 0 ? MD_VOL : MD_CUTOFF;
        m->amt = lfo ? 0x50 : 0xC0;
        m->a = lfo ? LFO_TRI : 0x08; m->b = lfo ? LFO_FREE : 0x10; m->c = lfo ? 0x20 : 0x40;
    }
    static const uint8_t NOTES[4] = { 48, 52, 55, 60 };
    for (int ph = 0; ph < 3; ph++) {
        f8_phrase_t *p = &prj.phrases[ph];
        for (int r = 0; r < 16; r += 4) {
            p->s[r].note = (uint8_t)(NOTES[r / 4] - (ph == 1 ? 12 : 0) + (ph == 2 ? 7 : 0));
            p->s[r].inst = 0; p->s[r].vel = 0x60;
        }
    }
    f8_phrase_t *p0 = &prj.phrases[0];
    int row = 0;                                              /* the command's row, and its context */
    switch (cmd) {
    case FX_REP: p0->s[0].fx[0] = (f8_fx_t){ FX_CUT, 0x30 }; row = 2; break;
    case FX_RTO: p0->s[0].fx[0] = (f8_fx_t){ FX_CUT, 0x30 }; p0->s[2].fx[0] = (f8_fx_t){ FX_REP, 0x10 }; row = 6; break;
    case FX_RND: p0->s[0].fx[1] = (f8_fx_t){ FX_PIT, 0x02 }; row = 4; break;
    case FX_SED: p0->s[0].fx[1] = (f8_fx_t){ FX_PIT, 0x02 }; p0->s[4].fx[0] = (f8_fx_t){ FX_RND, 0x0C };
                 p0->s[8].fx[0] = (f8_fx_t){ FX_RND, 0x0C }; break;
    case FX_ARC: p0->s[0].fx[1] = (f8_fx_t){ FX_ARP, 0x37 }; break;
    case FX_DJR: case FX_DJT: prj.djf = 0x40; break;   /* (the DJ filter on: its resonance and type have work) */
    default:                                                  /* ET: a retrigger, between notes (beside one, it */
        if (cmd >= FX_MOD0 && cmd < FX_MOD_END && (cmd - FX_MOD0) % 8 == FX_MOD_RETRIG) row = 2;   /* is the note's) */
    }
    if (on) { p0->s[row].fx[0].cmd = (uint8_t)cmd; p0->s[row].fx[0].val = (uint8_t)val; }
    for (int r = 0; r < 4; r++) {                             /* table 0 (instrument 0's), and table 1 */
        prj.tables[0].s[r].n = (uint8_t)(r * 4);
        prj.tables[1].s[r].n = (uint8_t)(12 - r * 3);
    }
    prj.grooves[1].t[0] = 3; prj.grooves[1].t[1] = 9;        /* a swing to tell groove 1 by */
    prj.chains[0].phrase[0] = 0; prj.chains[1].phrase[0] = 1; prj.chains[2].phrase[0] = 2;
    prj.chains[0].tsp[0] = 2;                                /* a chain transpose: something added to track 0's
                                                              * notes (a scale only moves what is added to a note) */
    prj.scale = 6;                                           /* a non-chromatic project scale: SCA and SCG's
                                                              * difference from it, the instruments TRANSP on */
    const int ct = cmd == FX_RMX ? 1 : 0;                     /* the command's track */
    for (int t = 0; t < F8_TRACKS; t++) { prj.song[0][t] = t == ct ? 0 : 1; prj.song[1][t] = 2; }
    prj.tempo = 120;
}

static void render(int16_t *buf)
{
    player_play_song(0);
    for (int h = 0; h < HALVES; h++) {
        app_audio(buf + h * PLAT_HALF * 2, PLAT_HALF);
        now_ms += 6;
        if (h % 4 == 0) app_poll();
    }
    player_stop();
    int16_t rest[PLAT_HALF * 2];
    app_audio(rest, PLAT_HALF);          /* (the stop, taken before the next start: it lets a command's hold go) */
}

int main(void)
{
    static const struct { int type; const char *name; } T[] = {
        { IT_WAVSYNTH, "WAVSYNTH" }, { IT_FMSYNTH, "FMSYNTH" }, { IT_SAMPLER, "SAMPLER" },
        { IT_MACROSYN, "MACROSYN" }, { IT_DRUMSYN, "DRUMSYN" }, { IT_HYPERSYN, "HYPERSYN" } };
    static const uint8_t VALS[] = { 0x80, 0x00, 0x01, 0x10, 0x40, 0xC0, 0xFF, 0x05 };
    int dead = 0, checked = 0, chord_said = 0, rot_said = 0;
    for (unsigned t = 0; t < sizeof T / sizeof T[0]; t++) {
        song(T[t].type, FX_NONE, 0, 0); render(base);
        song(T[t].type, FX_NONE, 0, 0); render(out);
        if (memcmp(base, out, sizeof base)) { printf("%s: two plain renders differ -- not deterministic\n", T[t].name); return 2; }
        printf("%s\n", T[t].name);
        int line = 0;
        for (int i = 0; ; i++) {
            const int cmd = f8_cmd_for(T[t].type, i);
            if (cmd < 0) break;
            int hit = -1;
            song(T[t].type, cmd, 0, 0); render(base);              /* its own baseline: its context, not it */
            for (unsigned v = 0; v < sizeof VALS && hit < 0; v++) {
                song(T[t].type, cmd, VALS[v], 1); render(out);
                if (memcmp(base, out, sizeof base)) hit = VALS[v];
            }
            checked++;
            /* silent by design, each with its reason -- printed, not counted */
            if (hit < 0 && T[t].type == IT_DRUMSYN && cmd == FX_OFF) {
                printf("\n   OFF: silent by design -- a drum hit is a one-shot and plays out (KIL stops it)");
                continue;
            }
            if (hit < 0 && T[t].type != IT_HYPERSYN && (cmd == FX_CHD || cmd == FX_ADD || cmd == FX_CRD)) {
                if (!chord_said++) {
                    printf("\n   CHD, ADD, CRD: silent by design on a one-voice engine -- a chord is extra voices. MIDI "
                           "OUT sends them (player_test's chords()), HYPERSYN plays them (checked here: they must "
                           "change its render).");
                }
                continue;
            }
            if (hit < 0 && cmd == FX_ROT) {
                if (!rot_said++) {
                    printf("\n   ROT: silent within a loop by design -- rotation moves where the loop starts, which "
                           "a two-second render (one loop at 120) never reaches; player_test's phrase_rotation() "
                           "checks it across loops and through a snapshot.");
                }
                continue;
            }
            if (hit < 0) { dead++; printf("%s  %s DEAD", line++ % 6 ? "" : "\n ", f8_cmd_name(cmd)); }
        }
        printf("\n");
    }
    printf("cmds: %d commands offered, %d do nothing\n", checked, dead);
    return dead ? 1 : 0;
}
