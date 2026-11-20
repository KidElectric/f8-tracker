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

static int fails;
#define WANT(c, ...) do { if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

/* MIDI IN, scripted: the poll reads it through plat_midi_rx (the platform's own is weak) */
static plat_midi_t mi[64];
static uint32_t mi_n, mi_r;
int plat_midi_rx(plat_midi_t *e) { if (mi_r >= mi_n) return 0; *e = mi[mi_r++]; return 1; }
static void mi_push(uint8_t a, uint8_t b, uint8_t c)
{
    if (mi_n >= sizeof mi / sizeof *mi) return;
    mi[mi_n].m[0] = a; mi[mi_n].m[1] = b; mi[mi_n].m[2] = c;
    mi[mi_n].src = PLAT_MIDI_USB; mi[mi_n].ms = now_ms;
    mi_n++;
}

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
    key(0); key(4); key(13); key(14);   /* four notes written, the instrument made -- keys the pad does not own */
    turn(K_SELECT, -4);                 /* back up */
    turn(K_ALG, 3);                     /* to FX1's command */
    turn(K_K1, 1);                      /* ARP */
    turn(K_ALG, 1);
    turn(K_K1, 0x37 - 0);               /* its value: 37 */
    shot("phrase");
    /* selection mode (the pad's SHIFT + OPTION), widened two rows down and one column left; HOME leaves it */
    next_in.notes |= 1u << 16; run(30); key(15); next_in.notes &= ~(1u << 16); run(30);
    turn(K_SELECT, 2); turn(K_ALG, -3);
    shot("phrase-select");
    tap(B_HOME);
    turn(K_SELECT, -2); turn(K_ALG, 3);
    tap(B_OPTION);                      /* OPTION: the FX help, the whole screen (the M8's) */
    shot("fx-help");
    tap(B_ENV);
    shot("inst");
    tap(B_ENV); shot("inst-pool"); tap(B_ENV);   /* the pool (ENV again), and back on the same instrument */
    turn(K_SELECT, 3);                  /* SHAPE */
    turn(K_K1, 2);
    turn(K_ALG, 1);                     /* AMP column */
    shot("inst-edit");
    tap(B_LFO);
    shot("mods");
    turn(K_SELECT, 3); shot("mods-knobs"); turn(K_SELECT, -3);
    tap(B_FX);
    shot("table");
    turn(K_ALG, 2);                     /* onto FX1's command (the help opens from an FX column only) */
    tap(B_OPTION);                      /* the FX help in the table view */
    shot("fx-help-table");
    turn(K_ALG, -2);
    tap(B_GLO);
    shot("project");
    /* the MIDI page is reached from PROJECT with SHIFT+UP (the pool's route from INST): every note and the
     * paging the song answers to. */
    next_in.notes |= 1u << 16;          /* (SHIFT is pad key 16, UP is 10) */
    run(30);                            /* (its edge first: the scan walks the notes low to high, and 10 < 16) */
    key(10);
    next_in.notes &= ~(1u << 16);
    run(30);
    shot("midi");
    WANT(ui_fields_dropped() == 0, "%d field(s) fell off a page: the fields[] table is full", ui_fields_dropped());
    /* the system settings: two GLOs (the second from PROJECT, where the first leads), its fields, the tools'
     * pages (ABOUT and ERASE's question, both left kept), and GLO the way out -- on to the save's pages */
    tap(B_GLO); tap(B_GLO);
    shot("settings");
    turn(K_SELECT, 5);                    /* ABOUT, the page's last field */
    tap(B_SEL);
    shot("settings-about");
    tap(B_HOME);
    turn(K_SELECT, -1);                   /* ERASE DATA */
    tap(B_SEL);
    shot("settings-erase");
    tap(B_HOME);                          /* (keep: the session's project stands) */
    tap(B_GLO);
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
    /* MIDI note recording: a note on the record channel lands in the phrase that is playing, on the step its
     * time implies, keeping the velocity it came with (which LIVE REC, made for the keys, never writes). */
    {
        int ph = v.phrase[0];
        WANT(ph != FM8_NONE, "nothing is playing to record into");
        if (ph != FM8_NONE) {
            for (int r = 0; r < 16; r++) { prj.phrases[ph].s[r].note = FM8_NONE; prj.phrases[ph].s[r].vel = FM8_NONE; }
            prj.midi_rec_chan = 1; prj.midi_rec_vel = 1;
            mi_n = mi_r = 0;
            mi_push(0x90, 67, 0x6A);            /* channel 1: note 67 at velocity 6A */
            run(40);
            int found = -1;
            for (int r = 0; r < 16; r++) if (prj.phrases[ph].s[r].note == 67) found = r;
            WANT(found >= 0, "a MIDI note was not recorded into the playing phrase %02X", ph);
            if (found >= 0)
                WANT(prj.phrases[ph].s[found].vel == 0x6A, "the recorded velocity is %02X, not 6A",
                     prj.phrases[ph].s[found].vel);
            mi_push(0x80, 67, 0x00);
            run(40);
            prj.midi_rec_chan = 0;
        }
    }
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
    /* The FX command help must fit the 20-row screen for every instrument, or a command is drawn off it (its
     * earliest version listed ten in a scroll window and cut the rest off entirely). */
    {
        static const int T[] = { IT_NONE, IT_WAVSYNTH, IT_FMSYNTH, IT_SAMPLER, IT_MACROSYN, IT_DRUMSYN,
                                 IT_MIDIOUT };
        int worst = 0, bad = 0;
        for (unsigned i = 0; i < sizeof T / sizeof *T; i++) {
            int r = ui_fx_help_rows(T[i]);
            if (r > 20) { bad++; printf("FAIL: the FX help needs %d rows for %s\n", r, fm8_inst_type_name(T[i])); }
            if (r > worst) worst = r;
        }
        printf("fx help: %d rows at its tallest, of 20\n", worst);
        if (bad) return 1;
    }
    if (fails) printf("ui: %d FAILED\n", fails);
    return fails || v.mode != PM_SONG || sounding != FM8_TRACKS || prj.insts[7].type != IT_MACROSYN ? 1 : 0;
}
