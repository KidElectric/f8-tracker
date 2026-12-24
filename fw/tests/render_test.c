/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* A host render: a small song is written into the project, played, and its audio written as a WAV, with figures.
 *   sh fw/tests/run_render.sh [out.wav] */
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

static void put_fx(f8_step_t *s, int k, int cmd, int val) { s->fx[k].cmd = (uint8_t)cmd; s->fx[k].val = (uint8_t)val; }

int main(int argc, char **argv)
{
    boot_blank();
    /* two instruments */
    model_inst_default(&prj.insts[0], IT_WAVSYNTH);
    prj.insts[0].p[WP_SHAPE] = WS_SAW; prj.insts[0].filter = FLT_LP; prj.insts[0].cutoff = 0x90; prj.insts[0].res = 0x60;
    prj.insts[0].mod[1].type = MT_AHD; prj.insts[0].mod[1].dest = MD_CUTOFF; prj.insts[0].mod[1].amt = 0x80; prj.insts[0].mod[1].c = 0x60;
    model_inst_default(&prj.insts[1], IT_FMSYNTH);
    prj.insts[1].p[FP_ALGO] = 0; prj.insts[1].p[FP_OP + 0 * FP_OP_SIZE + FP_OP_RATIO] = 0x20; prj.insts[1].p[FP_OP + 0 * FP_OP_SIZE + FP_OP_LEVEL] = 0x60;
    prj.insts[1].mod[0].c = 0x70;
    model_inst_default(&prj.insts[2], IT_SAMPLER);      /* the built-in KIT, a hit a key from F-4 */
    prj.insts[2].p[SP_SAMPLE] = 13; prj.insts[2].p[SP_SLICE] = 1; prj.insts[2].dry = 0xA0;
    model_inst_default(&prj.insts[3], IT_SAMPLER);      /* KIT's whole run locked to 16 steps */
    prj.insts[3].p[SP_SAMPLE] = 13; prj.insts[3].p[SP_SLICE] = 0; prj.insts[3].p[SP_PLAY] = SM_REPBPM; prj.insts[3].p[SP_STEPS] = 16;
    prj.insts[3].dry = 0x70;
    model_inst_default(&prj.insts[4], IT_MACROSYN);     /* Braids' PLUCKED, its TIMBRE swept by an LFO */
    prj.insts[4].p[XP_SHAPE] = 28; prj.insts[4].dry = 0x90;
    prj.insts[4].mod[2].dest = MD_ENGINE + 0; prj.insts[4].mod[2].amt = 0x60; prj.insts[4].mod[2].c = 0x08;
    /* phrase 0: a bass line with an arp and a retrig; phrase 1: FM chords */
    f8_phrase_t *p0 = &prj.phrases[0], *p1 = &prj.phrases[1];
    static const int bass[16] = { 36, -1, 36, -1, 43, -1, 36, -1, 41, -1, 41, 43, 36, -1, 48, -1 };
    for (int i = 0; i < 16; i++) if (bass[i] >= 0) { p0->s[i].note = (uint8_t)bass[i]; if (i == 0) p0->s[i].inst = 0; }
    put_fx(&p0->s[4], 0, FX_ARP, 0x37);
    put_fx(&p0->s[8], 0, FX_RET, 0x83);
    put_fx(&p0->s[14], 0, FX_OFF, 0x04);
    p1->s[0].note = 60; p1->s[0].inst = 1; p1->s[0].vel = 0x50;
    p1->s[4].note = 64; p1->s[8].note = 67; p1->s[12].note = 71;
    put_fx(&p1->s[12], 0, FX_PVB, 0x48);
    /* phrase 2: drums from the kit (F-4 KICK, G-4 SNARE, A#4 CL HAT, B-4 OP HAT), a slice cued by SLI and a
     * restart by STA; phrase 3: the kit's run, its second half from STA 80 */
    f8_phrase_t *p2 = &prj.phrases[2], *p3 = &prj.phrases[3];
    static const int drums[16] = { 53, 58, 58, 53, 55, 58, 58, 58, 53, 58, 53, 58, 55, 58, 59, 55 };
    for (int i = 0; i < 16; i++) { p2->s[i].note = (uint8_t)drums[i]; p2->s[i].vel = (i & 1) ? 0x40 : 0x7F; }
    p2->s[0].inst = 2;
    put_fx(&p2->s[15], 0, FX_SLI, 0x03);                 /* a clap instead */
    p3->s[0].note = 48; p3->s[0].inst = 3;
    p3->s[8].note = 48; put_fx(&p3->s[8], 0, FX_STA, 0x80);
    prj.chains[2].phrase[0] = 2;
    prj.chains[3].phrase[0] = 3;
    prj.song[0][2] = 2; prj.song[0][3] = 3;
    f8_phrase_t *p4 = &prj.phrases[4];                  /* phrase 4: MACROSYN arpeggio */
    static const int arp[8] = { 60, 67, 72, 67, 63, 70, 75, 70 };
    for (int i = 0; i < 16; i += 2) p4->s[i].note = (uint8_t)arp[i / 2];
    p4->s[0].inst = 4;
    prj.chains[4].phrase[0] = 4;
    prj.song[0][4] = 4;
    prj.chains[0].phrase[0] = 0; prj.chains[0].phrase[1] = 0; prj.chains[0].tsp[1] = 7;
    prj.chains[1].phrase[0] = 1;
    prj.song[0][0] = 0; prj.song[0][1] = 1;
    prj.tempo = 140;
    player_play_song(0);

    int seconds = 8, halves = seconds * PLAT_RATE / PLAT_HALF;
    int16_t *buf = malloc((size_t)halves * PLAT_HALF * 4);
    int32_t peak = 0; long nz = 0;
    for (int h = 0; h < halves; h++) {
        app_audio(buf + h * PLAT_HALF * 2, PLAT_HALF);
        now_ms += 6;
        if (h % 4 == 0) app_poll();
        for (int i = 0; i < PLAT_HALF * 2; i++) { int v = buf[h * PLAT_HALF * 2 + i]; if (v < 0) v = -v; if (v > peak) peak = v; if (v) nz++; }
    }
    player_view_t v; player_view(&v);
    printf("rendered %d s: peak %d, nonzero %ld of %ld, mode %d, track0 step %d row %d, track1 note %d\n", seconds, peak, nz,
           (long)halves * PLAT_HALF * 2, v.mode, v.step[0], v.song_row[0], v.note[1]);
    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");
        uint32_t n = (uint32_t)halves * PLAT_HALF * 4, rate = PLAT_RATE, bps = rate * 4, sz = 36 + n;
        uint16_t ch = 2, bits = 16, align = 4, fmt = 1; uint32_t fl = 16;
        fwrite("RIFF", 1, 4, f); fwrite(&sz, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fl, 4, 1, f);
        fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&bps, 4, 1, f); fwrite(&align, 2, 1, f);
        fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&n, 4, 1, f); fwrite(buf, 1, n, f); fclose(f);
        printf("wrote %s\n", argv[1]);
    }
    return peak > 1000 && nz > 100000 ? 0 : 1;
}
