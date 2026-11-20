/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* Every modulation destination the MODS page offers, on every instrument type that makes sound, must change
 * that sound. A note is played twice -- unmodulated, and with an envelope at full depth on the destination --
 * and the two renders must differ. The whole matrix is printed before the verdict, so one run shows every
 * destination that is offered and does nothing (the shape of bug this exists for: DRUMSYN's PITCH was offered,
 * computed and then dropped before the drum, and no test that played a drum at its defaults could see it).
 *
 * MOD AMT and MOD RATE act on the next slot, not on the sound: slot 2 carries an LFO on CUTOFF in both renders,
 * and slot 1's envelope on MOD AMT / MOD RATE must change what that LFO does. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "plat.h"
#include "app.h"
#include "seq/model.h"
#include "seq/player.h"
#include "snd/voice.h"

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

#define N (SND_BLOCK * 345)              /* half a second */
static int32_t base[2 * N], out[2 * N];

static void play(const fm8_inst_t *in, int32_t *o)
{
    snd_init();
    memset(o, 0, sizeof(int32_t) * 2 * N);
    snd_note_on(0, in, 0, 60, 100);
    for (int b = 0; b < N / SND_BLOCK; b++) snd_render(o + 2 * b * SND_BLOCK, SND_BLOCK);
}
static double energy(const int32_t *x) { double e = 0; for (int i = 0; i < 2 * N; i++) e += (double)x[i] * x[i]; return e; }

int main(void)
{
    static const struct { int type; const char *name; } T[] = {
        { IT_WAVSYNTH, "WAVSYNTH" }, { IT_FMSYNTH, "FMSYNTH" }, { IT_SAMPLER, "SAMPLER" },
        { IT_MACROSYN, "MACROSYN" }, { IT_DRUMSYN, "DRUMSYN" } };
    int dead = 0, silent = 0, checked = 0;
    model_new();
    for (unsigned t = 0; t < sizeof T / sizeof T[0]; t++) {
        printf("%s\n", T[t].name);
        for (int d = MD_OFF + 1; d < MD_ENGINE + 4; d++) {      /* (MD_ENGINE + 3: the last the MODS page offers) */
            const char *dn = fm8_mod_dest_name(T[t].type, d);
            if (!strcmp(dn, "-")) continue;                      /* not offered for this type */
            fm8_inst_t in;
            model_inst_default(&in, T[t].type);
            in.filter = FLT_LP; in.cutoff = 0x80; in.res = 0x40;   /* (so CUTOFF and RES have a filter to move) */
            /* each setting where the modulation has room to move it, so a destination at its end is not taken
             * for a dead one: the engine's four mid-way (SAMPLER's LENGTH is FF, the whole sample, by default),
             * a SAMPLER that loops a short region (LOOP ST and LENGTH are only heard once the play reaches the
             * region's end, and the whole sample is longer than this render), a WAVSYNTH saw (AMP on a full-scale
             * pulse clips back to the same square; MIRROR leaves a sine, already symmetric, as it was) */
            if (d >= MD_ENGINE) in.p[1 + d - MD_ENGINE] = 0x80;
            if (T[t].type == IT_SAMPLER) { in.p[SP_PLAY] = SM_FWDLOOP; in.p[SP_LENGTH] = 0x10; }
            if (T[t].type == IT_WAVSYNTH) in.p[WP_SHAPE] = WS_SAW;
            memset(in.mod, 0, sizeof in.mod);
            const int on_next = d == MD_MOD_AMT || d == MD_MOD_RATE;
            if (on_next) {                                       /* the slot they act on: an LFO on CUTOFF */
                in.mod[1].type = MT_LFO; in.mod[1].dest = MD_CUTOFF; in.mod[1].amt = 0x60;
                in.mod[1].a = LFO_TRI; in.mod[1].b = LFO_RETRIG; in.mod[1].c = 0x40;
            }
            play(&in, base);
            const double e = energy(base);
            in.mod[0].type = MT_AHD; in.mod[0].dest = (uint8_t)d; in.mod[0].amt = 0xFF;
            in.mod[0].a = 0; in.mod[0].b = 0x20; in.mod[0].c = 0x40;   /* (ATK 0, a long HOLD and DEC: the whole note) */
            play(&in, out);
            double diff = 0;
            for (int i = 0; i < 2 * N; i++) { double x = out[i] - base[i]; diff += x * x; }
            checked++;
            if (e == 0) { silent++; printf("  %-10s ??  the note makes no sound to modulate\n", dn); continue; }
            const double rel = 100 * sqrt(diff / e);
            const int ok = rel > 1.0;
            if (!ok) dead++;
            printf("  %-10s %s  %.1f%%\n", dn, ok ? "ok  " : "DEAD", rel);
        }
    }
    printf("mods: %d destinations, %d do nothing, %d on a silent note\n", checked, dead, silent);

    /* what modulating modulators does, not only that it does something (a MACROSYN, its VOLUME in slot 2) */
    int bad = 0;
    {   /* MOD AMT at 0%: slot 1 holds the next slot's depth at nothing -- the note as if slot 2 were off */
        fm8_inst_t in;
        model_inst_default(&in, IT_MACROSYN);
        memset(in.mod, 0, sizeof in.mod);
        play(&in, base);
        in.mod[1].type = MT_LFO; in.mod[1].dest = MD_CUTOFF; in.mod[1].amt = 0x7F;
        in.mod[1].a = LFO_SQUUP; in.mod[1].b = LFO_RETRIG; in.mod[1].c = 0x40;
        in.filter = FLT_LP; in.cutoff = 0x80;
        play(&in, out);                                        /* (the LFO on: it must differ from the plain) */
        in.mod[0].type = MT_AHD; in.mod[0].dest = MD_MOD_AMT; in.mod[0].amt = 0;   /* at 0%: */
        in.mod[0].b = 0xFF; in.mod[0].c = 0xFF;
        static int32_t zero[2 * N];
        play(&in, zero);
        in.mod[0].type = MT_OFF; in.mod[1].type = MT_OFF;     /* the same filter, no modulation at all */
        play(&in, base);
        const int same = !memcmp(zero, base, sizeof zero), moved = memcmp(out, base, sizeof out) != 0;
        if (!same || !moved) bad++;
        printf("MOD AMT at 0%%: the next slot %s\n", same && moved ? "silenced (ok)" : "STILL HEARD");
    }
    {   /* MOD RATE at full: slot 2's envelope on VOLUME runs ~8x as fast, so the note ends ~8x sooner */
        fm8_inst_t in;
        model_inst_default(&in, IT_MACROSYN);
        memset(in.mod, 0, sizeof in.mod);
        in.mod[1].type = MT_AHD; in.mod[1].dest = MD_VOL; in.mod[1].amt = 0xFF;
        in.mod[1].a = 0; in.mod[1].b = 0x20; in.mod[1].c = 0x40;
        int end[2];
        for (int k = 0; k < 2; k++) {
            if (k) { in.mod[0].type = MT_AHD; in.mod[0].dest = MD_MOD_RATE; in.mod[0].amt = 0xFF;
                     in.mod[0].a = 0; in.mod[0].b = 0xFF; in.mod[0].c = 0xFF; }
            play(&in, out);
            end[k] = 0;
            for (int i = 0; i < 2 * N; i++) if (out[i] > 64 || out[i] < -64) end[k] = i / 2;
        }
        const double r = end[0] ? (double)end[1] / end[0] : 1;
        const int ok = end[0] > 0 && end[0] < N - SND_BLOCK && r > 1.0 / 12 && r < 1.0 / 4;   /* (not a clean 1/8: the first block is at x1 -- MOD RATE paces from the next -- and slot 1 ramps up through its own attack) */
        if (!ok) bad++;
        printf("MOD RATE at full: the next slot's envelope ends at %d frames, %d without (%.2fx, want 1/12..1/4) %s\n",
               end[1], end[0], r, ok ? "ok" : "WRONG");
    }
    return dead || silent || bad ? 1 : 0;
}
