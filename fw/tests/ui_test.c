/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* A scripted session on the host: the controls driven, the screen written as PPM images after each step.
 *   sh fw/tests/run_ui.sh DIR */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "app.h"
#include "seq/model.h"
#include "seq/player.h"
#include "snd/voice.h"
#include "ui/ui.h"

static uint32_t now_ms;
static uint16_t fb[240 * 240];
static plat_input_t next_in;
static const char *outdir = ".";
static int shot_n;

uint32_t plat_ms(void) { return now_ms; }
uint32_t plat_us(void) { return now_ms * 1000u; }
void plat_input(plat_input_t *in) { *in = next_in; memset(next_in.knob, 0, sizeof next_in.knob); }
uint32_t plat_notes(void) { return next_in.notes; }
void plat_led(int id, uint8_t level) { (void)id; (void)level; }
void plat_lcd_rows(int y, int h, const uint16_t *px) { memcpy(fb + y * 240, px, (size_t)h * 240 * 2); }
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

static int16_t audio[PLAT_HALF * 2];
static void run(int ms)
{
    for (int i = 0; i < ms; i += 6) {
        app_audio(audio, PLAT_HALF);
        now_ms += 6;
        app_poll();
    }
}
static void shot(const char *name)
{
    char path[256];
    snprintf(path, sizeof path, "%s/%02d-%s.ppm", outdir, shot_n++, name);
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6\n240 240\n255\n");
    for (int i = 0; i < 240 * 240; i++) {
        uint16_t p = fb[i];
        unsigned char rgb[3] = { (unsigned char)((p >> 11) << 3), (unsigned char)(((p >> 5) & 63) << 2), (unsigned char)((p & 31) << 3) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}
static void press(int b) { next_in.buttons |= 1u << b; run(30); }
static void release(int b) { next_in.buttons &= ~(1u << b); run(30); }
static void tap(int b) { press(b); release(b); run(120); }
static void turn(int k, int n) { next_in.knob[k] = (int16_t)n; run(30); }
static void key(int n) { next_in.notes |= 1u << n; run(60); next_in.notes &= ~(1u << n); run(60); }

int main(int argc, char **argv)
{
    if (argc > 1) outdir = argv[1];
    app_init();
    run(50);
    shot("song-empty");
    tap(B_SEL);                         /* a chain in the song */
    shot("song-chain");
    tap(B_ARP);                         /* the chain view */
    tap(B_SEL);                         /* a phrase */
    shot("chain");
    tap(B_EDIT);                        /* the phrase view */
    key(0); key(4); key(7); key(12);    /* F3 A3 C4 F4 written, the instrument made */
    turn(K_SELECT, -4);                 /* back up */
    turn(K_ALG, 3);                     /* to FX1's command */
    turn(K_K1, 1);                      /* ARP */
    turn(K_ALG, 1);
    turn(K_K1, 0x37 - 0);               /* its value: 37 */
    shot("phrase");
    tap(B_ENV);
    shot("inst");
    turn(K_SELECT, 3);                  /* SHAPE */
    turn(K_K1, 2);
    turn(K_ALG, 1);                     /* AMP column */
    shot("inst-edit");
    tap(B_LFO);
    shot("mods");
    turn(K_SELECT, 3); shot("mods-knobs"); turn(K_SELECT, -3);
    tap(B_FX);
    shot("table");
    tap(B_GLO);
    shot("project");
    tap(B_SAVE); shot("save-list"); tap(B_HOME);
    tap(B_ENV); press(B_SEL); press(B_SAVE); release(B_SAVE); release(B_SEL); shot("inst-lib"); tap(B_HOME); tap(B_GLO);
    tap(B_SEQ);
    press(B_PLAY); release(B_PLAY);     /* the song plays */
    run(700);
    shot("song-playing");
    tap(B_EDIT);
    run(100);
    shot("phrase-playing");
    player_view_t v; player_view(&v);
    tap(B_ENV);                         /* the instrument again, made an FMSYNTH */
    turn(K_SELECT, -20);                /* TYPE */
    turn(K_K1, 1);
    turn(K_SELECT, 3);                  /* ALGO */
    turn(K_K1, 7);                      /* the longest name */
    shot("inst-fm");
    turn(K_SELECT, -30); turn(K_SELECT, 4); turn(K_ALG, -5); turn(K_ALG, 1); shot("inst-fm-knobs");
    turn(K_SELECT, -20);                /* TYPE: SAMPLER */
    turn(K_K1, 1);
    turn(K_SELECT, 4);                  /* PLAY: REP BPM (STEPS shows); KIT and SLICE ON from the start */
    turn(K_K1, 12);
    shot("inst-smp");
    turn(K_SELECT, -20);                /* TYPE: MIDI OUT */
    turn(K_K1, 1);
    turn(K_SELECT, 3);                  /* CHANNEL 10, PROGRAM 05, a CC value 40 */
    turn(K_K1, 9);
    turn(K_SELECT, 2);
    turn(K_K1, -0x7B);
    turn(K_SELECT, 3);
    turn(K_ALG, 1);
    turn(K_K1, -0x40);
    shot("inst-midi");
    turn(K_SELECT, -20);                /* TYPE: MACROSYN, SHAPE: HARMONICS (24) */
    turn(K_K1, 1);
    turn(K_SELECT, 3);
    turn(K_K1, 24);
    shot("inst-macro");
    turn(K_SELECT, -30); turn(K_ALG, -5); turn(K_SELECT, 5); shot("inst-macro-knobs");
    printf("playing: mode %d track0 step %d note %d\n", v.mode, v.step[0], v.note[0]);
    /* the CPU test: PROJECT, CPU TEST: HARMONICS X8, SEL loads it; PLAY: every track sounds */
    tap(B_PLAY);
    run(100);
    tap(B_GLO);
    turn(K_SELECT, -20);
    turn(K_SELECT, 6);
    turn(K_K1, 1);
    tap(B_SEL);                         /* (it loads and plays) */
    run(600);
    shot("cpu-test");
    int sounding = 0;
    for (int t = 0; t < FM8_TRACKS; t++) sounding += snd_active(t);
    printf("cpu test: %s, %d of %d tracks sounding, instrument 0 %s shape %d\n", prj.name, sounding, FM8_TRACKS,
           fm8_inst_type_name(prj.insts[0].type), prj.insts[0].p[XP_SHAPE]);
    printf("mini-map: the views' places %s\n", ui_minimap_ok() ? "match their moves" : "DO NOT MATCH");
    if (!ui_minimap_ok()) return 1;
    return v.mode == PM_SONG && sounding == FM8_TRACKS && prj.insts[7].type == IT_MACROSYN ? 0 : 1;
}
