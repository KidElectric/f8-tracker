/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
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
#include "ui/undo.h"
#include "ui/shortcuts.h"
#include "boot_blank.h"

static uint32_t now_ms;
static uint16_t fb[240 * 240];
static plat_input_t next_in;
static const char *outdir = ".";
static int shot_n;

uint32_t plat_ms(void) { return now_ms; }
uint32_t plat_us(void) { return now_ms * 1000u; }
void plat_input(plat_input_t *in) { *in = next_in; memset(next_in.knob, 0, sizeof next_in.knob); }
uint32_t plat_notes(void) { return next_in.notes; }
static uint8_t led[64];
void plat_led(int id, uint8_t level) { if (id >= 0 && id < 64) led[id] = level; }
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
    boot_blank();
    run(50);
    shot("splash");
    run(750); shot("splash-rows");      /* (the cursor part-way down the name) */
    run(900); shot("splash-pivot");     /* (the letters leaving the column) */
    run(750); shot("splash-gleam");
    run(SPLASH_MS);                    /* (the splash closes by itself) */
    shot("song-empty");
    tap(B_SEL);                         /* a chain in the song */
    shot("song-chain");
    tap(B_ARP);                         /* the chain view */
    tap(B_SEL);                         /* a phrase */
    shot("chain");
    tap(B_EDIT);                        /* the phrase view */
    key(0); key(4); key(17); key(18);   /* four notes written, the instrument made -- keys the pad does not own */
    turn(K_SELECT, -4);                 /* back up */
    turn(K_ALG, 3);                     /* to FX1's command */
    turn(K_K1, 1);                      /* ARP */
    turn(K_ALG, 1);
    turn(K_K1, 0x37 - 0);               /* its value: 37 */
    shot("phrase");
    /* selection mode (the pad's SHIFT + OPTION), widened two rows down and one column left; HOME leaves it */
    next_in.notes |= 1u << 14; run(30); key(13); next_in.notes &= ~(1u << 14); run(30);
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
    next_in.notes |= 1u << 14;          /* (SHIFT is pad key 14, UP is 10) */
    run(30);                            /* (its edge first: the scan walks the notes low to high, and 10 < 16) */
    key(10);
    next_in.notes &= ~(1u << 14);
    run(30);
    shot("midi");
    WANT(ui_fields_dropped() == 0, "%d field(s) fell off a page: the fields[] table is full", ui_fields_dropped());
    /* the system settings: two GLOs (the second from PROJECT, where the first leads), its fields, the tools'
     * pages (ABOUT and ERASE's question, both left kept), and GLO the way out -- on to the save's pages */
    tap(B_GLO); tap(B_GLO);
    shot("settings");
    turn(K_SELECT, 6);                    /* ABOUT (VERSION and CPU TEST sit below it; PAD CLICK is the 5th) */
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
     * time implies, keeping the velocity it came with (which the keys' live notes never write); REC off: none. */
    {
        int ph = v.phrase[0];
        WANT(ph != F8_NONE, "nothing is playing to record into");
        if (ph != F8_NONE) {
            for (int r = 0; r < 16; r++) { prj.phrases[ph].s[r].note = F8_NONE; prj.phrases[ph].s[r].vel = F8_NONE; }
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
            press(B_REC); run(600); release(B_REC); run(40);   /* REC held in PHRASE: REC off */
            mi_push(0x90, 69, 0x50);
            run(40);
            int off_hit = 0;
            for (int r = 0; r < 16; r++) off_hit |= prj.phrases[ph].s[r].note == 69;
            WANT(!off_hit, "REC off: a MIDI note was still recorded");
            mi_push(0x80, 69, 0x00);
            run(40);
            press(B_REC); run(600); release(B_REC); run(40);   /* REC on again */
            /* REC DEL/KIL: the row and its DEL are where the note came (to a tick), and KIL how long it was held -- a long
             * note is not a late one. An earlier take's DEL and KIL on the row go; a full row keeps its commands */
            prj.midi_rec_del = 1;
            static const int OFF[5] = { 0, 30, 60, 90, 110 }, HOLD[5] = { 30, 100, 300, 500, 60 };
            for (int k = 0; k < 6; k++) {
                int i = k % 5, full = k == 5;
                for (int g = 0; g < 3000; g += 6) { run(6); player_view(&v); if (v.step[0] == 3 && v.tick_in_step[0] == 0) break; }
                ph = v.phrase[0];
                for (int r = 0; r < 16; r++) {
                    f8_step_t *q = &prj.phrases[ph].s[r];
                    q->note = F8_NONE;
                    for (int c = 0; c < 3; c++) { q->fx[c].cmd = full ? FX_VOL : FX_NONE; q->fx[c].val = 0x33; }
                    if (!full) { q->fx[0].cmd = FX_DEL; q->fx[1].cmd = FX_KIL; q->fx[2].cmd = FX_VOL; }
                }
                run(OFF[i]); player_view(&v);
                double tick_ms = v.tick_frames_q8 / 256.0 * 1000 / PLAT_RATE;
                double at = v.step[0] * v.step_ticks[0] + v.tick_in_step[0] + v.tick_frac / 256.0 - plat_out_delay() * 1000.0 / PLAT_RATE / tick_ms;
                mi_push(0x90, 71, 0x6A); run(HOLD[i]);
                mi_push(0x80, 71, 0); run(12);
                int row = -1, del = 0, kil = 0, vols = 0;
                for (int r = 0; r < 16; r++) if (prj.phrases[ph].s[r].note == 71) row = r;
                WANT(row >= 0, "REC DEL/KIL %d: not recorded", k);
                if (row < 0) continue;
                for (int c = 0; c < 3; c++) {
                    const f8_fx_t *x = &prj.phrases[ph].s[row].fx[c];
                    if (x->cmd == FX_DEL) del = x->val;
                    if (x->cmd == FX_KIL) kil = x->val;
                    vols += x->cmd == FX_VOL && x->val == 0x33;
                }
                double got = row * v.step_ticks[0] + del, want_k = HOLD[i] / tick_ms;
                WANT(del < v.step_ticks[0], "REC DEL/KIL %d: DEL %d is a step or more", k, del);
                if (full) { WANT(vols == 3, "REC DEL/KIL: a full row's commands were written over"); continue; }
                WANT(got - at < 1.0 && at - got < 1.0, "REC DEL/KIL %d: at tick %.2f, wrote row %d DEL %d", k, at, row, del);
                WANT(kil >= 1 && kil - want_k < 1.5 && want_k - kil < 1.5, "REC DEL/KIL %d: held %.1f ticks, KIL %d", k, want_k, kil);
                WANT(vols == 1, "REC DEL/KIL %d: the row's own command is gone", k);
            }
            prj.midi_rec_del = 0;
            for (int r = 0; r < 16; r++) for (int c = 0; c < 3; c++) { prj.phrases[ph].s[r].fx[c].cmd = FX_NONE; prj.phrases[ph].s[r].fx[c].val = 0; }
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
    {   /* HYPERSYN's page: CHORD with its offsets, SHIFT .. SUBOSC, SCALE */
        f8_inst_t keep = prj.insts[ui_inst()];
        model_inst_default(&prj.insts[ui_inst()], IT_HYPERSYN);
        run(20); turn(K_SELECT, -30); turn(K_SELECT, 4); run(20); shot("inst-hyper");
        prj.insts[ui_inst()] = keep; run(20);
    }
    printf("playing: mode %d track0 step %d note %d\n", v.mode, v.step[0], v.note[0]);
    /* the CPU test: SETTINGS, CPU TEST: RUN ALL, SEL: 8 s stopped, then HARMONICS X8: every track sounds */
    tap(B_PLAY);
    run(100);
    tap(B_GLO); tap(B_GLO);             /* (PROJECT, then the settings' page: the test's home now) */
    turn(K_SELECT, -20);
    turn(K_SELECT, 10);                 /* THEME KEYS VEL OCT CLICK LAYOUT METRONOME ERASE ABOUT VERSION CPU TEST */
    turn(K_K1, 1);
    tap(B_SEL);
    run(8600);
    shot("cpu-test");
    int sounding = 0;
    for (int t = 0; t < F8_TRACKS; t++) sounding += snd_active(t);
    printf("cpu test: %s, %d of %d tracks sounding, instrument 0 %s shape %d\n", prj.name, sounding, F8_TRACKS,
           f8_inst_type_name(prj.insts[0].type), prj.insts[0].p[XP_SHAPE]);
    if (sounding != F8_TRACKS) return 1;
    run(58000);                         /* the rest of the run, its page, and back */
    shot("cpu-run-all");
    tap(B_SEL);
    ui_cpu_test(1);
    run(600);
    printf("mini-map: the views' places %s\n", ui_minimap_ok() ? "match their moves" : "DO NOT MATCH");
    if (!ui_minimap_ok()) return 1;
    /* The FX command help must fit the 20-row screen for every instrument, or a command is drawn off it (its
     * earliest version listed ten in a scroll window and cut the rest off entirely). */
    {
        static const int T[] = { IT_NONE, IT_WAVSYNTH, IT_FMSYNTH, IT_SAMPLER, IT_MACROSYN, IT_DRUMSYN,
                                 IT_MIDIOUT, IT_HYPERSYN };
        int worst = 0, bad = 0;
        for (unsigned i = 0; i < sizeof T / sizeof *T; i++) {
            int r = ui_fx_help_rows(T[i]);
            if (r > 20) { bad++; printf("FAIL: the FX help needs %d rows for %s\n", r, f8_inst_type_name(T[i])); }
            if (r > worst) worst = r;
        }
        printf("fx help: %d rows at its tallest, of 20\n", worst);
        if (bad) return 1;
    }
    const int cpu_ok = v.mode == PM_SONG && sounding == F8_TRACKS && prj.insts[7].type == IT_MACROSYN;
    /* the phrase view with the keys as notes (the pad off): the cursor row's note lit on its key as SELECT walks
     * the rows (160: between a C's 48 and a playing note's 255); a row without a note lights none; the pad on,
     * none either */
    {
        player_stop(); run(50);
        model_new();
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0;
        prj.phrases[0].s[0].note = 55; prj.phrases[0].s[1].note = 60;   /* (G-4 and C-5 at OCT 3: keys 2 and 7) */
        prj.phrases[0].s[3].note = 20; prj.phrases[0].s[4].note = 110;  /* (below the keys at OCT 3, above them) */
        tap(B_HOME); tap(B_SEQ);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_EDIT);
        WANT(ui_view() == 2, "not in the phrase view for the cursor-note test (view %d)", ui_view());
        turn(K_SELECT, -20);
        key(25);                         /* (KEY_MODE: the keys as notes) */
        run(60);
        WANT(led[LED_NOTE(2)] == 160 && led[LED_NOTE(7)] == 0, "row 0's G-4 not lit (C-5 dark: no C markers): keys %d %d",
             led[LED_NOTE(2)], led[LED_NOTE(7)]);
        turn(K_SELECT, 1); run(60);
        WANT(led[LED_NOTE(7)] == 160 && led[LED_NOTE(2)] == 0, "row 1's C-5 not lit: keys %d %d",
             led[LED_NOTE(7)], led[LED_NOTE(2)]);
        turn(K_SELECT, 1); run(60);
        int any = 0;
        for (int n = 0; n < 25; n++) any |= led[LED_NOTE(n)] == 160;
        WANT(!any, "an empty row lit a key");
        /* a note out of the keys' range: the lowest key (below) or the highest note key, 24 (above), flashing --
         * lit and dark in turn over a second -- and no other key at the cursor's level */
        for (int r = 3; r <= 4; r++) {
            turn(K_SELECT, 1);
            const int k = r == 3 ? 0 : 24;
            int on = 0, off = 0, other = 0;
            for (int i = 0; i < 40; i++) {
                run(30);
                if (led[LED_NOTE(k)] == 160) on++; else if (led[LED_NOTE(k)] == 0) off++;
                for (int n = 0; n < 25; n++) if (n != k && led[LED_NOTE(n)] == 160) other++;
            }
            WANT(on && off && !other, "row %d's out-of-range note: key %d lit %d, dark %d; others lit %d", r, k, on,
                 off, other);
        }
        turn(K_SELECT, -4);
        key(25); run(60);                /* (the pad back on: KEYS: CHORD's stop skipped, no chord on this
                                          * instrument -- no cursor note) */
        WANT(led[LED_NOTE(2)] != 160, "the cursor note lit with the pad on");
    }
    /* hearing a row, the song stopped. K1 on a note: the new note on the row's instrument (inherited from row 0),
     * on the keys' voice, released a moment after the last turn. SEL on a filled cell: the row in place on its
     * track, its FX run, ended after its step; the transport never starts. */
    {
        player_stop(); run(50);
        model_new();
        model_inst_default(&prj.insts[4], IT_WAVSYNTH);
        prj.insts[4].mod[0].dest = MD_OFF;      /* (no envelope: only a release ends a note) */
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0;
        prj.phrases[0].s[0].note = 55; prj.phrases[0].s[0].inst = 4;
        prj.phrases[0].s[1].note = 60;          /* (its instrument row 0's) */
        prj.phrases[0].s[1].fx[0].cmd = FX_VMV; prj.phrases[0].s[1].fx[0].val = 0x44;
        tap(B_HOME); tap(B_SEQ);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_EDIT);
        turn(K_SELECT, -20); turn(K_ALG, -20);
        turn(K_SELECT, 1);                       /* row 1, the note column */
        run(400);
        prj.vol_main = 0xFF;
        turn(K_K1, 2);                           /* 60 -> 62: the row played, as SEL plays it */
        WANT(prj.phrases[0].s[1].note == 62, "K1 did not change the note (%d)", prj.phrases[0].s[1].note);
        WANT(prj.vol_main == 0x44, "K1's note change did not play the row's commands, as SEL does (VMV: %02X)", prj.vol_main);
        prj.vol_main = 0xFF;
        WANT(snd_active(0) && snd_note(0) == 62, "the changed note was not heard on the track (active %d, note %d)",
             snd_active(0), snd_note(0));
        const int full = snd_level(0);
        run(600);
        WANT(!snd_active(0), "the K1 preview did not end");
        prj.vol_track[0] = 0xA0;                /* the track's fader down: the preview follows it */
        turn(K_K1, 1); turn(K_K1, -1);
        const int low = snd_level(0);
        WANT(snd_note(0) == 62 && low > 0 && low * 4 < full * 3, "the K1 preview ignored the track's volume (%d at A0, %d at FF)",
             low, full);
        prj.vol_track[0] = 0xFF;
        run(600);
        prj.vol_main = 0xFF;
        press(B_SEL); release(B_SEL);           /* a filled cell: the row in place (looked at 30 ms in: a step is 125) */
        player_view_t rv; player_view(&rv);
        WANT(snd_active(0) && rv.note[0] == 62, "SEL did not play the row on its track (active %d, note %d)",
             snd_active(0), rv.note[0]);
        WANT(rv.mode == PM_STOP, "SEL on a row started the transport (mode %d)", rv.mode);
        WANT(prj.vol_main == 0x44, "the row's VMV did not run (vol_main %02X)", prj.vol_main);
        run(600);
        WANT(!snd_active(0), "the row's note did not end after its step");
        prj.vol_main = 0xFF;
        /* SEL on a SAMPLER's and a DRUMSYN's row: heard too (a hit plays out) */
        for (int k = 0; k < 2; k++) {
            model_inst_default(&prj.insts[4], k ? IT_DRUMSYN : IT_SAMPLER);
            run(50);
            press(B_SEL); release(B_SEL); run(5);
            WANT(snd_active(0), "SEL did not play a %s row (active %d)", k ? "DRUMSYN" : "SAMPLER", snd_active(0));
            run(800);
        }
        /* ... and from the I column (a DRUMSYN kit is worked there): row 0, which names the instrument */
        turn(K_SELECT, -20); turn(K_ALG, 2); run(20);
        press(B_SEL); release(B_SEL); run(5);
        WANT(snd_active(0), "SEL on the I column did not play the DRUMSYN row (active %d)", snd_active(0));
        run(800);
        turn(K_ALG, -2); turn(K_SELECT, 1);
        model_inst_default(&prj.insts[4], IT_WAVSYNTH);
        prj.insts[4].mod[0].dest = MD_OFF;
        run(50);
        /* the song playing: K1's change is not previewed over it */
        player_play_song(0); run(100);
        turn(K_K1, 1);                           /* 62 -> 63 */
        WANT(prj.phrases[0].s[1].note == 63, "K1 did not change the note while playing (%d)", prj.phrases[0].s[1].note);
        WANT(!snd_active(SND_KEYS), "K1's note was previewed over the playing song");
        player_stop(); run(100);
    }
    /* HOME from PHRASE or CHAIN: straight to SONG (a level at a time is SHIFT + LEFT's) */
    {
        tap(B_EDIT); tap(B_HOME);
        WANT(ui_view() == 0, "HOME from PHRASE went to view %d, not SONG", ui_view());
        tap(B_ARP); tap(B_HOME);
        WANT(ui_view() == 0, "HOME from CHAIN went to view %d, not SONG", ui_view());
        /* and from every other page: the mixer (FX twice from PHRASE), the effects (three), TABLE, INST, the pool,
         * MODS, PROJECT. From SONG: PROJECT */
        static const struct { int b, n; const char *name; } P[] = {
            { B_FX, 1, "TABLE" }, { B_FX, 2, "MIXER" }, { B_FX, 3, "FX" }, { B_ENV, 1, "INST" },
            { B_ENV, 2, "POOL" }, { B_LFO, 1, "MODS" }, { B_GLO, 1, "PROJECT" } };
        for (unsigned i = 0; i < sizeof P / sizeof *P; i++) {
            tap(B_EDIT);
            for (int k = 0; k < P[i].n; k++) tap(P[i].b);
            int from = ui_view();
            tap(B_HOME);
            WANT(ui_view() == 0, "HOME from %s (view %d) went to view %d, not SONG", P[i].name, from, ui_view());
        }
        tap(B_HOME);
        WANT(ui_view() == 7, "HOME from SONG went to view %d, not PROJECT", ui_view());
        tap(B_HOME);
    }
    /* PLAY in a phrase, HOME to SONG, SEL + PLAY: the song queued, the phrase playing on to its end; then the song */
    {
        player_stop(); run(50);
        model_new();
        model_inst_default(&prj.insts[0], IT_WAVSYNTH);
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0;
        prj.phrases[0].s[0].note = 48; prj.phrases[0].s[0].inst = 0;
        tap(B_HOME); tap(B_SEQ);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_EDIT);
        tap(B_PLAY); run(200);
        tap(B_HOME);                             /* (to SONG, the phrase playing on) */
        press(B_SEL); tap(B_PLAY); release(B_SEL);
        player_view_t qv; player_view(&qv);
        WANT(ui_view() == 0 && qv.mode == PM_PHRASE && qv.song_q == 0,
             "SEL + PLAY did not queue the song (view %d, mode %d, queued %d)", ui_view(), qv.mode, qv.song_q);
        run(2500);
        player_view(&qv);
        WANT(qv.mode == PM_SONG && qv.song_q == F8_NONE, "the queued song never started (mode %d)", qv.mode);
        player_stop(); run(100);
        /* the pad's EDIT (its SEL) held + PLAY, the pad's key and the button: the same, and EDIT's release no tap
         * (a SEL tap there, twice, swaps the cell's chain for the last one) */
        for (int via = 0; via < 2; via++) {
            const uint8_t cell = prj.song[0][0];
            tap(B_EDIT); tap(B_PLAY); run(200); tap(B_HOME);
            next_in.notes |= 1u << 15; run(60);          /* (the pad's EDIT: key 15) */
            if (via == 0) key(16); else tap(B_PLAY);     /* (the pad's PLAY: key 16) */
            next_in.notes &= ~(1u << 15); run(60);
            player_view(&qv);
            WANT(qv.mode == PM_PHRASE && qv.song_q == 0, "EDIT + PLAY (%s) did not queue the song (mode %d, queued %d)",
                 via ? "the button" : "the pad's", qv.mode, qv.song_q);
            WANT(prj.song[0][0] == cell, "EDIT's release changed the song cell (%02X, was %02X)", prj.song[0][0], cell);
            run(2500);
            player_view(&qv);
            WANT(qv.mode == PM_SONG, "EDIT + PLAY (%s): the song never started (mode %d)", via ? "the button" : "the pad's",
                 qv.mode);
            player_stop(); run(100);
        }
    }
    /* mute and solo on the mixer, the M8's chords, on the track under the mixer's cursor (track 3 here, the
     * cursor's track still 1): OPTION + SHIFT mutes, OPTION + PLAY solos, OPTION + SHIFT + PLAY clears them;
     * OPTION released first holds it, SHIFT or PLAY released first undoes it. OPTION the button or the pad's. */
    {
#define PAD_DN(k) do { next_in.notes |= 1u << (k); run(60); } while (0)
#define PAD_UP(k) do { next_in.notes &= ~(1u << (k)); run(60); } while (0)
        enum { PO = 13, PS = 14, PP = 16 };      /* (the pad's OPTION, SHIFT, PLAY) */
        player_stop(); run(50); player_all_on();
        tap(B_HOME); tap(B_EDIT); tap(B_FX); tap(B_FX);
        WANT(ui_view() == 8, "not on the mixer (view %d)", ui_view());
        turn(K_SELECT, -5); turn(K_ALG, -10); turn(K_ALG, 2);   /* (the track strips; track 3) */
        PAD_DN(PO); PAD_DN(PS); PAD_UP(PO); PAD_UP(PS);
        WANT(player_muted(2) && !player_muted(0), "OPTION + SHIFT, OPTION up first: track 3 %d, track 1 %d",
             player_muted(2), player_muted(0));
        PAD_DN(PO); PAD_DN(PS); PAD_DN(PP); PAD_UP(PP); PAD_UP(PS); PAD_UP(PO);
        WANT(!player_muted(2), "OPTION + SHIFT + PLAY left track 3 muted");
        PAD_DN(PO); PAD_DN(PS);
        WANT(player_muted(2), "OPTION + SHIFT held: track 3 not muted");
        PAD_UP(PS);
        WANT(!player_muted(2), "SHIFT up first: the mute stayed");
        PAD_UP(PO);
        WANT(!player_muted(2), "and OPTION after: muted again");
        /* the OPTION button + the PLAY button: solo, held by OPTION's release first; then a momentary one undone */
        press(B_OPTION); press(B_PLAY); release(B_OPTION); release(B_PLAY);
        player_view_t mv; player_view(&mv);
        WANT(player_soloed(2) && mv.mode == PM_STOP && ui_view() == 8 && !ui_fx_help_open(),
             "OPTION + PLAY (buttons): solo %d, mode %d, view %d, help %d", player_soloed(2), mv.mode, ui_view(),
             ui_fx_help_open());
        press(B_OPTION); press(B_PLAY);
        WANT(!player_soloed(2), "OPTION + PLAY again, held: the solo still on");
        release(B_PLAY);
        WANT(player_soloed(2), "PLAY up first: the solo not back");
        release(B_OPTION);
        player_all_on();
        /* SEL + REC: the mixer's track, latched */
        press(B_SEL); tap(B_REC); release(B_SEL);
        WANT(player_muted(2) && !player_muted(0), "SEL + REC on the mixer: track 3 %d, track 1 %d", player_muted(2),
             player_muted(0));
        player_all_on();
        tap(B_HOME);
#undef PAD_DN
#undef PAD_UP
    }
    /* SEL + PLAY in a phrase view plays the song: stopped, at once (every track); playing, queued as the song */
    {
        player_stop(); run(50);
        model_new();
        model_inst_default(&prj.insts[0], IT_WAVSYNTH);
        for (int t = 0; t < 2; t++) {
            prj.song[0][t] = (uint8_t)t; prj.chains[t].phrase[0] = (uint8_t)t;
            prj.phrases[t].s[0].note = 48; prj.phrases[t].s[0].inst = 0;
        }
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_EDIT);                             /* (track 1's phrase 00) */
        press(B_SEL); tap(B_PLAY); release(B_SEL); run(100);
        player_view_t qv; player_view(&qv);
        WANT(qv.mode == PM_SONG && qv.playing[0] && qv.playing[1], "SEL + PLAY in PHRASE, stopped: not the song (mode %d, %d %d)",
             qv.mode, qv.playing[0], qv.playing[1]);
        press(B_SEL); tap(B_PLAY); release(B_SEL);
        player_view(&qv);
        WANT(qv.mode == PM_SONG && qv.q_kind == PM_SONG, "SEL + PLAY in PHRASE, playing: the song not queued (mode %d, kind %d)",
             qv.mode, qv.q_kind);
        player_stop(); run(100);
    }
    /* a key in the phrase view, the song stopped, plays on the track's own voice: its release must end that voice
     * (it ended only the keys' preview voice, so an ADSR's note held at its sustain for ever) -- the release runs,
     * and the voice is done after it */
    {
        player_stop(); run(50);
        model_new();
        f8_inst_t *in = &prj.insts[0];
        model_inst_default(in, IT_MACROSYN);
        in->mod[0].type = MT_ADSR; in->mod[0].dest = MD_VOL; in->mod[0].amt = 0xFF;
        in->mod[0].a = 0; in->mod[0].b = 0x40; in->mod[0].c = 0xC0; in->mod[0].d = 0x40;
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0; prj.phrases[0].s[0].inst = 0;
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_EDIT);
        next_in.notes |= 1u << 0; run(400);
        WANT(snd_active(0), "the key's note did not sound on the track's voice");
        next_in.notes &= ~1u; run(2000);
        WANT(!snd_active(0), "the key's note held on after its release (level %d)", snd_level(0));
        player_stop(); run(50);
    }
    /* GROOVE: over PHRASE (the pad's SHIFT + UP, SHIFT + DOWN back; the EDIT button toggles). K1 on row 0 moves rows 0
     * and 1 together, the pair's sum kept (06 06 -> 07 05: the M8's swing); SEL fills an empty row, REC empties
     * it, REC held makes it straight again. The player takes it: a step of 07 ticks, then 05 */
    {
        player_stop(); run(50);
        model_new();
        model_inst_default(&prj.insts[0], IT_WAVSYNTH);
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0;
        for (int r = 0; r < 16; r++) prj.phrases[0].s[r].note = 48;
        prj.phrases[0].s[0].inst = 0;
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_EDIT);
        turn(K_ALG, -20);                        /* (the note column: SHIFT + UP on an FX column is the FX help) */
        next_in.notes |= 1u << 14; run(60); key(10); next_in.notes &= ~(1u << 14); run(60);   /* SHIFT + UP */
        WANT(ui_view() == 13, "SHIFT + UP from PHRASE: view %d, not GROOVE", ui_view());
        next_in.notes |= 1u << 14; run(60); key(9); next_in.notes &= ~(1u << 14); run(60);    /* SHIFT + DOWN */
        WANT(ui_view() == 2, "SHIFT + DOWN from GROOVE: view %d, not PHRASE", ui_view());
        tap(B_EDIT);
        WANT(ui_view() == 13, "EDIT in PHRASE: view %d, not GROOVE", ui_view());
        turn(K_SELECT, -20);
        turn(K_K1, 1);
        const uint8_t *gt = prj.grooves[0].t;
        WANT(gt[0] == 7 && gt[1] == 5 && gt[2] == F8_NONE, "K1 on row 0: %02X %02X %02X, not 07 05 --", gt[0], gt[1], gt[2]);
        tap(B_PLAY); run(60);
        int ticks[3] = { 0 };
        for (int k = 0; k < 3; k++) {            /* (the steps' lengths, as the player reports them) */
            player_view_t gv; int st;
            player_view(&gv); st = gv.step[0];
            for (int i = 0; i < 200; i++) { run(6); player_view(&gv); if (gv.step[0] != st) break; }
            ticks[k] = gv.step_ticks[0];
        }
        WANT((ticks[0] == 5 && ticks[1] == 7 && ticks[2] == 5) || (ticks[0] == 7 && ticks[1] == 5 && ticks[2] == 7),
             "the player's steps: %d %d %d ticks, not 7 and 5 in turn", ticks[0], ticks[1], ticks[2]);
        tap(B_PLAY); run(60);
        turn(K_SELECT, 2);                       /* row 2: empty */
        tap(B_SEL);
        WANT(gt[2] == 5, "SEL on an empty row: %02X, not the row above's 05", gt[2]);
        tap(B_REC);
        WANT(gt[2] == F8_NONE, "REC: row 2 %02X, not --", gt[2]);
        press(B_REC); run(600); release(B_REC);
        WANT(gt[0] == 6 && gt[1] == 6 && gt[2] == F8_NONE, "REC held: %02X %02X %02X, not 06 06 --", gt[0], gt[1], gt[2]);
        shot("groove");
        tap(B_EDIT);
        WANT(ui_view() == 2, "EDIT in GROOVE: view %d, not PHRASE", ui_view());
        WANT(ui_minimap_ok(), "the mini-map and the moves disagree with GROOVE in them");
    }
    /* UNDO (OPTION + REC) and REDO (OPTION + SEL): a run of K1 turns on one cell is one step; a key's note is a
     * step of its own; an instrument's field; a song cell's delete (its chain and phrase with it); a new song
     * forgets it all */
    {
#define UNDO() do { press(B_OPTION); tap(B_REC); release(B_OPTION); } while (0)
#define REDO() do { press(B_OPTION); tap(B_SEL); release(B_OPTION); } while (0)
        player_stop(); run(50);
        tap(B_GLO); turn(K_SELECT, -20);          /* (PROJECT's NEW, so the history starts empty) */
        model_new(); undo_clear();
        model_inst_default(&prj.insts[0], IT_WAVSYNTH);
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0;
        prj.phrases[0].s[0].note = 48; prj.phrases[0].s[0].inst = 0;
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_EDIT);
        turn(K_SELECT, -20); turn(K_ALG, -20);
        for (int i = 0; i < 4; i++) turn(K_K1, 1);   /* 48 -> 52, four turns */
        WANT(prj.phrases[0].s[0].note == 52 && undo_depth() == 1, "four K1 turns: note %d, %d steps (want 52, 1)",
             prj.phrases[0].s[0].note, undo_depth());
        UNDO();
        WANT(prj.phrases[0].s[0].note == 48, "UNDO: note %d, not 48", prj.phrases[0].s[0].note);
        REDO();
        WANT(prj.phrases[0].s[0].note == 52, "REDO: note %d, not 52", prj.phrases[0].s[0].note);
        UNDO();
        turn(K_SELECT, 1);                       /* row 1: two notes by key, rows 1 and 2 */
        key(0); key(2);
        WANT(prj.phrases[0].s[1].note != F8_NONE && prj.phrases[0].s[2].note != F8_NONE, "the keys wrote no notes");
        UNDO();
        WANT(prj.phrases[0].s[1].note != F8_NONE && prj.phrases[0].s[2].note == F8_NONE,
             "UNDO after two keys: rows 1 %02X, 2 %02X (want the second gone only)", prj.phrases[0].s[1].note,
             prj.phrases[0].s[2].note);
        UNDO();
        WANT(prj.phrases[0].s[1].note == F8_NONE, "UNDO again: row 1 %02X, not gone", prj.phrases[0].s[1].note);
        /* an instrument's PAN, and the note it sounds told */
        tap(B_ENV);
        turn(K_SELECT, -20);
        for (int k = 0; k < 5; k++) turn(K_SELECT, 1);   /* (INST TYPE NAME SCALE+TRP TABLE TIC: the engine's first) */
        turn(K_ALG, 5);                          /* (the right column: AMP) */
        turn(K_SELECT, 2);                       /* (PAN, two under it) */
        const uint8_t pan0 = prj.insts[0].pan;
        turn(K_K1, 0x10);
        WANT(prj.insts[0].pan != pan0, "the instrument's PAN did not change (%02X)", prj.insts[0].pan);
        UNDO();
        WANT(prj.insts[0].pan == pan0, "UNDO on INST.: PAN %02X, not %02X", prj.insts[0].pan, pan0);
        /* the song cell's delete: the chain and its phrase come back */
        tap(B_SEQ); turn(K_SELECT, -200); turn(K_ALG, -20);
        prj.phrases[0].s[5].note = 60;
        press(B_REC); run(600); release(B_REC);
        WANT(prj.song[0][0] == F8_NONE, "REC held on the song cell did not delete it");
        UNDO();
        WANT(prj.song[0][0] == 0 && prj.chains[0].phrase[0] == 0 && prj.phrases[0].s[5].note == 60,
             "UNDO of the delete: cell %02X, chain row %02X, phrase row 5 %02X", prj.song[0][0], prj.chains[0].phrase[0],
             prj.phrases[0].s[5].note);
        /* a new song: nothing to undo */
        tap(B_GLO); turn(K_SELECT, -20);
        model_new(); undo_clear();
        WANT(undo_depth() == 0, "a new song kept %d steps", undo_depth());
        tap(B_HOME);
#undef UNDO
#undef REDO
    }
    /* K1-K4 on the pages of fields: K1 the cursor's field, K2-K4 the next three SELECT reaches going down; SELECT
     * one row on, and the four move with it. The mixer: the cursor's cell and the next three */
    {
        player_stop(); run(50);
        model_new(); undo_clear();
        model_inst_default(&prj.insts[0], IT_WAVSYNTH);
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0; prj.phrases[0].s[0].note = 48; prj.phrases[0].s[0].inst = 0;
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_EDIT); tap(B_ENV);
        f8_inst_t *ki = &prj.insts[0];
        /* SELECT on INST.: the left column down, then on into the right; up retraces it exactly, and the cursor
         * never goes back to the left once across -- for every engine (a gap in the left column, WAVSYNTH's rows
         * 11-12, used to pull it across to CHO and DEL and back) */
        {
            static const int TY[6] = { IT_WAVSYNTH, IT_MACROSYN, IT_DRUMSYN, IT_HYPERSYN, IT_FMSYNTH, IT_SAMPLER };
            for (int k = 0; k < 6; k++) {
                model_inst_default(ki, TY[k]); run(60);
                int down[48], up[48], nd = 0, nu = 0, r, c, crossed = 0, back = 0;
                turn(K_SELECT, -60);
                for (int s = 0; s < 48; s++) {
                    int f = ui_field_at(&r, &c);
                    if (nd && down[nd - 1] == f) break;
                    down[nd++] = f;
                    if (c >= 20) crossed = 1; else if (crossed) back = 1;
                    turn(K_SELECT, 1);
                }
                for (int s = 0; s < 48; s++) {
                    int f = ui_field_at(&r, &c);
                    if (nu && up[nu - 1] == f) break;
                    up[nu++] = f;
                    turn(K_SELECT, -1);
                }
                int same = nd == nu;
                for (int i = 0; same && i < nd; i++) same = down[i] == up[nu - 1 - i];
                WANT(same && crossed && !back, "%s: SELECT down (%d fields) and up (%d) not one path, or back across (%d)",
                     f8_inst_type_name(TY[k]), nd, nu, back);
            }
            /* TYPE's order: the engines, then MIDI OUT last (after HYPERSYN; the saved numbers are not the order) */
            model_inst_default(ki, IT_DRUMSYN); run(60);
            turn(K_SELECT, -60);
            turn(K_SELECT, 1);                       /* (the top is the INST field now: one down, TYPE) */
            turn(K_K1, 1); int t1 = ki->type;
            turn(K_K1, 1); int t2 = ki->type;
            turn(K_K1, 1); int t3 = ki->type;
            WANT(t1 == IT_HYPERSYN && t2 == IT_MIDIOUT && t3 == IT_MIDIOUT, "TYPE after DRUMSYN: %s, %s, %s (want HYPERSYN, MIDI OUT, MIDI OUT)",
                 f8_inst_type_name(t1), f8_inst_type_name(t2), f8_inst_type_name(t3));
            model_inst_default(ki, IT_WAVSYNTH); run(60);
        }
        turn(K_SELECT, -30); turn(K_SELECT, 10);   /* (INST TYPE NAME SCALE+TRP, SHAPE .. MIRROR, FILTER: the
                                                     * tenth, CUTOFF) */
        const uint8_t c0 = ki->cutoff, r0 = ki->res;
        turn(K_K1, -2); turn(K_K2, 3);
        WANT(ki->cutoff == (uint8_t)(c0 - 2) && ki->res == (uint8_t)(r0 + 3),
             "on CUTOFF: K1 cutoff %02X (want %02X), K2 res %02X (want %02X)", ki->cutoff, (uint8_t)(c0 - 2), ki->res,
             (uint8_t)(r0 + 3));
        turn(K_SELECT, 1);                       /* RES: K1 is RES now */
        turn(K_K1, 1);
        WANT(ki->res == (uint8_t)(r0 + 4) && ki->cutoff == (uint8_t)(c0 - 2), "SELECT one on: K1 res %02X, cutoff %02X",
             ki->res, ki->cutoff);
        /* the mixer: on track 1, K1 its volume, K2 track 2's */
        tap(B_FX); tap(B_FX);
        WANT(ui_view() == 8, "not on the mixer (view %d)", ui_view());
        turn(K_SELECT, -5); turn(K_ALG, -10);
        prj.vol_track[0] = prj.vol_track[1] = 0x80;
        turn(K_K1, 1); turn(K_K2, -1);
        WANT(prj.vol_track[0] == 0x81 && prj.vol_track[1] == 0x7F, "mixer: K1 track 1 %02X, K2 track 2 %02X",
             prj.vol_track[0], prj.vol_track[1]);
        tap(B_HOME);
    }
    /* a key written in the phrase lands on the scale (p.29: the keys are quantized to the scale): the project's
     * C major, TRANSP on. C#-4 is off major and is written as the D-4; the same key with TRANSP off is written as
     * written; F#-4 is off major and is written as the G-4. The offsets added at play time are snapped there too,
     * as the player does (the player's test). */
    {
        player_stop(); run(50);
        model_new();
        model_inst_default(&prj.insts[0], IT_WAVSYNTH);
        prj.key = 0; prj.scale = 1; prj.transpose = 0;
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0;
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_EDIT);
        run(200);                                 /* (the player publishes the track's scale to the view) */
        next_in.notes |= 1u << 8; run(400);       /* (key 8 at OCT 3: C#-4, off major: written as the D-4) */
        next_in.notes &= ~(1u << 8); run(60);
        int r1 = -1;
        for (int r = 0; r < 16; r++) if (prj.phrases[0].s[r].note != F8_NONE) { r1 = r; break; }
        WANT(r1 >= 0 && prj.phrases[0].s[r1].note == 62, "C#-4 written as %d, not 62 (quantized to the D)",
             r1 >= 0 ? prj.phrases[0].s[r1].note : -1);
        prj.insts[0].transp = 0;
        next_in.notes |= 1u << 8; run(400);       /* (the same key, TRANSP off: not quantized) */
        next_in.notes &= ~(1u << 8); run(60);
        int r2 = -1;
        for (int r = 0; r < 16; r++) if (prj.phrases[0].s[r].note != F8_NONE && r != r1) { r2 = r; break; }
        WANT(r2 >= 0 && prj.phrases[0].s[r2].note == 61, "TRANSP off: C#-4 written as %d, not 61 (as written)",
             r2 >= 0 ? prj.phrases[0].s[r2].note : -1);
        prj.insts[0].transp = 1;
        next_in.notes |= 1u << 20; run(400);      /* (key 20: C#-5, off major: written as the D-5) */
        next_in.notes &= ~(1u << 20); run(60);
        int r3 = -1;
        for (int r = 0; r < 16; r++) if (prj.phrases[0].s[r].note != F8_NONE && r != r1 && r != r2) { r3 = r; break; }
        WANT(r3 >= 0 && prj.phrases[0].s[r3].note == 74, "C#-5 written as %d, not 74 (quantized to the D)",
             r3 >= 0 ? prj.phrases[0].s[r3].note : -1);
        prj.key = 0; prj.scale = 0; prj.transpose = 0;
        player_stop(); run(50);
        tap(B_HOME);
    }
    /* KEYS: CHORD (the keys' switch, its third stop): a key is a root that plays the chord in force on the cursor's
     * track. A row with no chord takes the track's last one into its free FX lanes (the step plays what was
     * heard); a row with its own keeps it, untouched; with too few lanes free the root alone is written. The
     * keys' LEDs light the chord's tones while it sounds. */
    {
        player_stop(); run(50);
        model_new();
        model_inst_default(&prj.insts[0], IT_MIDIOUT);
        prj.key = 0; prj.scale = 1; prj.transpose = 0;    /* C major */
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0;
        f8_step_t *s = prj.phrases[0].s;
        s[0].note = 60; s[0].inst = 0; s[0].fx[0].cmd = FX_CHD; s[0].fx[0].val = 0x24;
        player_play_phrase(0, 0); run(300);              /* (the track plays the chord: its last) */
        player_stop(); run(50);
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_EDIT);
        key(25); key(25);                                /* (the pad -> notes -> KEYS: CHORD) */
        turn(K_SELECT, -20); turn(K_SELECT, 1);          /* row 1: no chord of its own */
        next_in.notes |= 1u << 0; run(200);              /* (key 0 at OCT 3: F-4, a root: F A C) */
        WANT(led[LED_NOTE(4)] == 255 && led[LED_NOTE(7)] == 255, "KEYS: CHORD: the chord's tones not lit (A %d C %d)",
             led[LED_NOTE(4)], led[LED_NOTE(7)]);
        next_in.notes &= ~1u; run(200);
        WANT(led[LED_NOTE(4)] != 255, "KEYS: CHORD: a released chord's tone still lit (%d)", led[LED_NOTE(4)]);
        WANT(s[1].note == 53 && s[1].fx[0].cmd == FX_CHD && s[1].fx[0].val == 0x24,
             "KEYS: CHORD: row 1 wrote %d %s %02X, not F-4 with the track's last chord (CHD 24)", s[1].note,
             f8_cmd_name(s[1].fx[0].cmd), s[1].fx[0].val);
        for (int k = 0; k < 3; k++) { s[2].fx[k].cmd = FX_VOL; s[2].fx[k].val = (uint8_t)k; }
        key(0);                                          /* row 2: every lane taken -- the root alone */
        WANT(s[2].note == 53 && s[2].fx[0].cmd == FX_VOL && s[2].fx[2].val == 2,
             "KEYS: CHORD, no free lane: row 2 is %d %s, not the root with its lanes kept", s[2].note,
             f8_cmd_name(s[2].fx[0].cmd));
        turn(K_SELECT, -20);
        key(4);                                          /* row 0, its own chord: the note only, the chord kept */
        WANT(s[0].note == 57 && s[0].fx[0].cmd == FX_CHD && s[0].fx[1].cmd == FX_NONE,
             "KEYS: CHORD on a row with a chord: %d, lanes %s %s", s[0].note, f8_cmd_name(s[0].fx[0].cmd),
             f8_cmd_name(s[0].fx[1].cmd));
        WANT(ui_keys_mode() == 2, "KEYS: CHORD not reached on a MIDI OUT (mode %d)", ui_keys_mode());
        prj.insts[0].type = IT_WAVSYNTH; run(20);        /* (an instrument that cannot sound a chord: notes) */
        WANT(ui_keys_mode() == 1, "KEYS: CHORD kept on a WAVSYNTH (mode %d, want 1: notes)", ui_keys_mode());
        prj.insts[0].type = IT_MIDIOUT;
        key(25); key(25);                                /* (the pad again: notes -> chord -> pad) */
        WANT(ui_keys_mode() == 0, "the pad not back on (mode %d)", ui_keys_mode());
        turn(K_SELECT, 2);
        key(0);                                          /* (the pad: key 0 is not a note now -- nothing more) */
        player_stop(); run(50);
        prj.scale = 0;
        tap(B_HOME);
        /* a phrase on a track that has never played a chord (MIDI OUT): a key still writes a chord -- the last the
         * keys wrote or saw -- and a row's own CRD, once a key has been on it, is what the next empty row gets.
         * (It played the root alone and wrote nothing: there was no "last chord" to take) */
        player_init(); run(20);
        model_new();
        model_inst_default(&prj.insts[0], IT_MIDIOUT);
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0;
        s[0].note = 60; s[0].inst = 0;
        s[3].note = 62; s[3].fx[1].cmd = FX_CRD; s[3].fx[1].val = 0x05;
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_EDIT);
        key(25); key(25);                                /* (the pad -> notes -> KEYS: CHORD) */
        WANT(ui_keys_mode() == 2, "a fresh MIDI OUT phrase: KEYS: CHORD not reached (mode %d)", ui_keys_mode());
        turn(K_SELECT, -20); turn(K_SELECT, 1);          /* row 1: no chord, none played */
        key(0);
        int any = 0; for (int k = 0; k < 3; k++) any |= s[1].fx[k].cmd == FX_CRD || s[1].fx[k].cmd == FX_CHD;
        WANT(s[1].note == 53 && any, "a fresh MIDI OUT phrase: row 1 wrote %d with %s, not a note and a chord", s[1].note,
             f8_cmd_name(s[1].fx[0].cmd));
        turn(K_SELECT, 1); key(2);                       /* (the key moved the cursor to row 2) row 3: its own CRD 05 */
        key(0);                                          /* row 4: empty -- CRD 05, the one last seen */
        WANT(s[4].fx[0].cmd == FX_CRD && s[4].fx[0].val == 0x05, "after a row with CRD 05: row 4 wrote %s %02X, not CRD 05",
             f8_cmd_name(s[4].fx[0].cmd), s[4].fx[0].val);
        key(25);                                         /* (the pad back) */
        player_stop(); run(50);
        tap(B_HOME);
        /* HYPERSYN in KEYS: CHORD writes its chord into the row too (FX1: CRD, its CHORD), so the phrase plays the
         * same on a MIDI OUT */
        player_init(); run(20);
        model_new();
        model_inst_default(&prj.insts[0], IT_HYPERSYN); prj.insts[0].p[HP_CHORD] = 0x03;
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0;
        s[0].note = 60; s[0].inst = 0;
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_EDIT);
        key(25); key(25);
        WANT(ui_keys_mode() == 2, "HYPERSYN: KEYS: CHORD not reached (mode %d)", ui_keys_mode());
        turn(K_SELECT, -20); turn(K_SELECT, 1);
        key(0);
        WANT(s[1].fx[0].cmd == FX_CRD && s[1].fx[0].val == 0x03, "HYPERSYN, KEYS: CHORD: row 1 FX1 %s %02X, not CRD 03 (its CHORD)",
             f8_cmd_name(s[1].fx[0].cmd), s[1].fx[0].val);
        key(25);
        player_stop(); run(50);
        tap(B_HOME);
        /* the same as a user does it: a new song, a chain and a phrase made with SEL, the track's instrument made
         * MIDI OUT on its page (TYPE: MIDI OUT is the last), back to the phrase, the keys to CHORD, a key */
        player_init(); run(20);
        model_new(); undo_clear();
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_SEL); tap(B_ARP); tap(B_SEL); tap(B_EDIT);    /* chain, its view, a phrase, the phrase view */
        WANT(ui_view() == 2, "user path: not in a phrase (view %d)", ui_view());
        key(0);                                          /* (a first note: the track's instrument made) */
        tap(B_ENV);
        WANT(ui_view() == 4, "user path: ENV not INST. (view %d)", ui_view());
        turn(K_SELECT, -60); turn(K_SELECT, 1); turn(K_K1, 20);   /* (the top is INST now: one down, TYPE -- to
                                                                    * the last, MIDI OUT) */
        int ui_i = ui_inst();
        WANT(prj.insts[ui_i].type == IT_MIDIOUT, "user path: TYPE not MIDI OUT (%s)", f8_inst_type_name(prj.insts[ui_i].type));
        tap(B_EDIT);
        WANT(ui_view() == 2, "user path: EDIT not back to the phrase (view %d)", ui_view());
        key(25); key(25);
        WANT(ui_keys_mode() == 2, "user path: KEYS: CHORD not reached (mode %d)", ui_keys_mode());
        {
            int up = prj.song[0][0] == F8_NONE ? F8_NONE : prj.chains[prj.song[0][0]].phrase[0];
            int rowc = -1;
            turn(K_SELECT, -20); turn(K_SELECT, 1);      /* row 1 */
            key(4);
            if (up != F8_NONE) {
                f8_step_t *us = &prj.phrases[up].s[1];
                for (int k = 0; k < 3; k++) if (us->fx[k].cmd == FX_CRD || us->fx[k].cmd == FX_CHD) rowc = k;
                WANT(us->note != F8_NONE && rowc >= 0, "user path: row 1 note %d, FX1 %s %02X -- no chord written",
                     us->note, f8_cmd_name(us->fx[0].cmd), us->fx[0].val);
            }
        }
        key(25);
        player_stop(); run(50);
        tap(B_HOME);
    }
    /* The CHORDS page (V_CHORDS, the song's bank chords): SEL on PROJECT's CHORDS opens it and HOME comes back; K3
     * the chord, SELECT the offset, K1 one step, K2 seven; REC clears an offset, SEL starts an empty one at 00, REC
     * held puts the factory chord back; an edit undone; the keys play the chord shown (its tones lit). */
    {
        player_stop(); run(50);
        model_new();
        model_inst_default(&prj.insts[0], IT_MIDIOUT);
        prj.key = 0; prj.scale = 1;                       /* C major */
        tap(B_GLO); if (ui_view() != 7) tap(B_GLO);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        turn(K_SELECT, 13); turn(K_ALG, 1);               /* (CHORDS: CHORUS's row... DELAY's, the right column;
                                                        * one row short since CPU TEST moved to the settings) */
        tap(B_SEL);
        WANT(ui_view() == 16 - 1, "SEL on PROJECT's CHORDS: view %d, not the CHORDS page", ui_view());
        if (ui_view() == 15) {
            turn(K_K3, 2);                                /* (chord 02: sus2, steps 1 4) */
            turn(K_K1, 1);
            WANT(prj.chords[2][0] == 2, "K1 on chord 02's first offset: %d, not 2", prj.chords[2][0]);
            turn(K_K2, 1);
            WANT(prj.chords[2][0] == 9, "K2: %d, not 9 (seven steps)", prj.chords[2][0]);
            press(B_OPTION); tap(B_REC); release(B_OPTION);   /* (one cell's edits are one undo: back to 1) */
            WANT(prj.chords[2][0] == 1, "UNDO on the CHORDS page: %d, not the factory 1", prj.chords[2][0]);
            tap(B_REC);
            WANT(prj.chords[2][0] == F8_CHORD_OFF, "REC did not clear the offset (%d)", prj.chords[2][0]);
            tap(B_SEL);
            WANT(prj.chords[2][0] == 0, "SEL on an unused offset: %d, not 00", prj.chords[2][0]);
            turn(K_SELECT, 9);
            turn(K_K1, -3);                               /* (the last offset, unused: 00 first, then down) */
            turn(K_K1, -1);
            WANT(prj.chords[2][5] == -1, "the last offset, K1 down: %d, not -1", prj.chords[2][5]);
            press(B_REC); run(600); release(B_REC); run(60);
            WANT(prj.chords[2][0] == 1 && prj.chords[2][1] == 4 && prj.chords[2][2] == F8_CHORD_OFF
                 && prj.chords[2][5] == F8_CHORD_OFF, "REC held: chord 02 is %d %d %d .. %d, not the factory 1 4",
                 prj.chords[2][0], prj.chords[2][1], prj.chords[2][2], prj.chords[2][5]);
            shot("chords");
            key(25);                                    /* (the keys as notes: the pad off) */
            next_in.notes |= 1u << 0; run(200);           /* (key 0: F-4 -- sus2 in C major: F G C) */
            WANT(led[LED_NOTE(2)] == 255 && led[LED_NOTE(7)] == 255, "the CHORDS page's keys: G %d C %d not lit",
                 led[LED_NOTE(2)], led[LED_NOTE(7)]);
            next_in.notes &= ~1u; run(200);
            key(25); key(25);                             /* (notes -> chord -> the pad again) */
            next_in.notes |= 1u << 14; run(30); key(7); next_in.notes &= ~(1u << 14); run(30);   /* the pad's SHIFT + LEFT: back */
            WANT(ui_view() == 7, "SHIFT + LEFT from CHORDS: view %d, not PROJECT", ui_view());
            tap(B_SEL);
            WANT(ui_view() == 15, "SEL on CHORDS again: view %d", ui_view());
            tap(B_HOME);
            WANT(ui_view() == 7, "HOME from CHORDS: view %d, not PROJECT", ui_view());
        }
        prj.scale = 0;
        tap(B_HOME);
    }
    /* PERFORMANCE mode: the pad's SHIFT + the keys' switch (outside PHRASE) toggles it; on, the keys are the
     * performance controls -- F#3 saves the snapshot, F-3 recalls it -- and write no step; off again, the keys
     * are the keyboard once more. The effects act where the cursor is; the snapshot is the part built. */
    {
        player_stop(); run(50);
        model_new();
        tap(B_GLO); if (ui_view() != 7) tap(B_GLO);   /* (PROJECT: not PHRASE, where the pair is REC's) */
        next_in.notes |= 1u << 14; run(60);           /* (the pad's SHIFT, held) */
        next_in.notes |= 1u << 25; run(60); next_in.notes &= ~(1u << 25); run(60);   /* (KEY_MODE: on) */
        next_in.notes &= ~(1u << 14); run(60);
        WANT(player_snap_has(), "entering performance mode did not save the state");
        WANT(ui_perf_on() && ui_keys_mode() == 1, "performance mode on: %d, the keys mode %d, not the pad off", ui_perf_on(), ui_keys_mode());
        prj.tempo = 100;
        key(1);                                       /* (OP1, the left black key: recall -- back to the state
                                                      * the mode's entry saved, the tempo 120) */
        WANT(prj.tempo == 120, "the recall did not return the state at entry: %d, not 120", prj.tempo);
        prj.tempo = 90;
        int km_pre = ui_keys_mode();
        press(B_OCTM); press(B_OCTP); run(30); release(B_OCTP); release(B_OCTM); run(60);
        WANT(ui_keys_mode() == km_pre, "the OCT pair cycled the keys in performance mode (%d)", ui_keys_mode());
        prj.tempo = 140;
        key(1);
        WANT(prj.tempo == 90, "the OCT pair's save did not come back: %d, not 90", prj.tempo);
        /* the bottom left key saves, held half a second -- not on a press that lets go sooner */
        prj.tempo = 111;
        key(0);
        prj.tempo = 140;
        key(1);
        WANT(prj.tempo == 90, "a momentary press of the snapshot key saved (%d, not 90)", prj.tempo);
        prj.tempo = 111;
        next_in.notes |= 1u << 0; run(600);
        prj.tempo = 140;                              /* (still held: it saved when the half second was up) */
        next_in.notes &= ~(1u << 0); run(60);
        key(1);
        WANT(prj.tempo == 111, "the held snapshot key did not save (%d, not 111)", prj.tempo);
        prj.tempo = 90;
        next_in.notes |= 1u << 0; run(600); next_in.notes &= ~(1u << 0); run(60);   /* (90 saved again, as the rest expects) */
        /* the help from performance mode with the pad off (the keys' notes): the keys' switch works under it, so
         * the pad can come back to scroll it */
        WANT(ui_keys_mode() == 1, "the pad came back by itself (%d)", ui_keys_mode());
        press(B_HOME); run(600);
        WANT(shortcuts_is_open(), "HOME held did not open the help in performance mode");
        {   /* a performance key shows its help, and does nothing else */
            const uint8_t del0 = prj.insts[0].del;
            next_in.notes |= 1u << 2; run(60); next_in.notes &= ~(1u << 2); run(60);   /* (G-3: the DELAY send) */
            const shortcut_t *e = shortcuts_entry(shortcuts_cursor());
            WANT(e && e->view == S_Perf && !strncmp(e->trigger, "G-3", 3), "a performance key under the help did not select its entry (%s)",
                 e ? e->trigger : "none");
            WANT(prj.insts[0].del == del0 && !snd_send_max_at(0), "a performance key under the help acted");
            next_in.notes |= 1u << 0; run(700); next_in.notes &= ~(1u << 0); run(60);   /* (the snapshot key, held under the help) */
            e = shortcuts_entry(shortcuts_cursor());
            WANT(e && !strncmp(e->trigger, "F-3", 3), "the snapshot key under the help did not select its entry");
            next_in.notes |= 1u << 14; run(60); next_in.notes &= ~(1u << 14); run(60);
            shot("perf-help");
        }
        int km_help = ui_keys_mode();
        key(25);
        WANT(ui_keys_mode() != km_help, "the keys' switch did nothing under the help (%d)", ui_keys_mode());
        release(B_HOME); run(60);
        if (shortcuts_is_open()) tap(B_HOME);
        while (ui_keys_mode() != 0) key(25);          /* (the pad again, as the rest expects) */
        prj.insts[0].del = 0x10;                      /* (the sends: G-3 holds the DELAY send at max while it
                                                      * is held, and the release puts it back) */
        next_in.notes |= 1u << 2; run(60);
        WANT(snd_send_max_at(0) == 2 && prj.insts[0].del == 0x10, "the held DELAY send is not max: %d (the instrument %02X)", snd_send_max_at(0), prj.insts[0].del);
        WANT(led[LED_NOTE(2)] == 255, "the held effect key is not lit full: %d", led[LED_NOTE(2)]);
        next_in.notes &= ~(1u << 2); run(60);
        WANT(!snd_send_max_at(0), "the released DELAY send is still held");
        WANT(led[LED_NOTE(2)] == 64, "the free effect key is not marked dim: %d", led[LED_NOTE(2)]);
        WANT(led[LED_NOTE(21)] == 64, "an untouched effect key is not marked: %d", led[LED_NOTE(21)]);
        /* PERF REC: REC held in the mode toggles it, and a key's press and release write their command pair
         * into a row's FX lanes -- the shared lanes, the first free (the octave keys': FX_OCT E8, then 00) */
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 3;   /* (track 0 has a phrase under the cursor: the
                                                             * recorder, stopped, writes to the cursor's) */
        press(B_REC); run(600); release(B_REC); run(120);
        next_in.notes |= 1u << 5; run(60);
        next_in.notes &= ~(1u << 5); run(60);
        int rec_found = 0;
        for (int p = 0; p < F8_PHRASES && !rec_found; p++)
            for (int r = 0; r < F8_STEPS && !rec_found; r++)
                for (int k = 0; k < 3; k++)
                    if (prj.phrases[p].s[r].fx[k].cmd == FX_OCT && prj.phrases[p].s[r].fx[k].val == 0xE8)
                        rec_found = 1;
        WANT(rec_found, "the recorded octave-down (FX_OCT E8) did not land in any row's FX lane");
        /* the retrigs record: the rate sounding after each press and release, FF when the last is let go; a tap's off
         * on the row below its on; a new one on the row the last ended keeps that FF before it */
        {
            f8_step_t *s = prj.phrases[3].s;
            while (ui_keys_mode() != 1) key(25);
#define FXCLR() do { for (int r = 0; r < F8_STEPS; r++) for (int k = 0; k < 3; k++) s[r].fx[k] = (f8_fx_t){ FX_NONE, 0 }; } while (0)
            FXCLR();
            int r0 = -1, n = 0;
            next_in.notes |= 1u << 19; run(60);
            for (int r = 0; r < F8_STEPS; r++) if (s[r].fx[0].cmd == FX_RTG) r0 = r;
            WANT(r0 >= 0 && s[r0].fx[0].val == 1, "the retrig key recorded no RTG 01 (row %d)", r0);
            if (r0 >= 0) {
                const f8_step_t *b = &s[(r0 + 1) & 15];
                next_in.notes |= 1u << 20; run(60);
                WANT(s[r0].fx[0].val == 2 && s[r0].fx[1].cmd == FX_NONE, "a second rate: %02X", s[r0].fx[0].val);
                next_in.notes &= ~(1u << 20); run(60);
                WANT(b->fx[0].cmd == FX_RTG && b->fx[0].val == 1, "the second let go: not back to 01 (%02X)", b->fx[0].val);
                next_in.notes &= ~(1u << 19); run(60);
                WANT(b->fx[0].val == 0xFF && s[r0].fx[0].val == 2, "a tap's off is not on the row below (%02X)", b->fx[0].val);
                for (int r = 0; r < F8_STEPS; r++) for (int k = 0; k < 3; k++) n += s[r].fx[k].cmd != FX_NONE;
                WANT(n == 2, "the retrig's tap left %d commands, not 2", n);
                FXCLR();
                s[r0].fx[1] = (f8_fx_t){ FX_RTG, 0xFF };
                next_in.notes |= 1u << 21; run(60);
                WANT(s[r0].fx[0].val == 0xFF && s[r0].fx[1].cmd == FX_RTG && s[r0].fx[1].val == 3,
                     "a retrig on the row the last ended: %02X %02X, not FF then 03", s[r0].fx[0].val, s[r0].fx[1].val);
                next_in.notes &= ~(1u << 21); run(60);
            }
            FXCLR();
            next_in.notes |= 1u << 12; run(60); next_in.notes &= ~(1u << 12); run(60);
            n = 0; for (int r = 0; r < F8_STEPS; r++) for (int k = 0; k < 3; k++) n += s[r].fx[k].cmd != FX_NONE;
            WANT(!n, "the mute recorded (%d)", n);
            /* playing: a tap's on and off on two rows of the live phrase, whatever row it falls in */
            for (int r = 0; r < F8_STEPS; r += 4) { s[r].note = 60; s[r].inst = 0; }
            tap(B_PLAY); run(700);
            next_in.notes |= 1u << 20; run(24); next_in.notes &= ~(1u << 20); run(400);
            int on = -1, of = -1;
            for (int r = 0; r < F8_STEPS; r++) for (int k = 0; k < 3; k++) if (s[r].fx[k].cmd == FX_RTG) { if (s[r].fx[k].val == 2) on = r; else if (s[r].fx[k].val == 0xFF) of = r; }
            WANT(on >= 0 && of == ((on + 1) & 15), "a tap while playing: on at row %d, off at row %d", on, of);
            player_stop(); run(100);
            FXCLR();
            for (int r = 0; r < F8_STEPS; r++) s[r].note = s[r].inst = F8_NONE;
        }
        /* the filter's keys and the chop record what is held after each press and release: HPF + the wobble, then the
         * wobble alone, then nothing; the chop is GTG 02 */
        {
            f8_step_t *s = &prj.phrases[3].s[0];
            while (ui_keys_mode() != 1) key(25);          /* (the pad off: every key an effect's) */
            for (int r = 0; r < F8_STEPS; r++) for (int k = 0; k < 3; k++) prj.phrases[3].s[r].fx[k].cmd = FX_NONE;
            static const struct { uint8_t key, down, cmd, val; } G[] = {
                { 14, 1, FX_FLS, 0x02 }, { 16, 1, FX_FLS, 0x22 }, { 14, 0, FX_FLS, 0x20 }, { 16, 0, FX_FLS, 0 },
                { 18, 1, FX_GTG, 2 }, { 11, 1, FX_GTG, 3 }, { 18, 0, FX_GTG, 1 }, { 11, 0, FX_GTG, 0xFF },
                { 7, 1, FX_BND, 2 }, { 7, 0, FX_BND, 0 }, { 9, 1, FX_SCU, 1 }, { 9, 0, FX_SCU, 0 },
                { 10, 1, FX_RVR, 1 }, { 10, 0, FX_RVR, 0xFF } };
            for (unsigned g = 0; g < sizeof G / sizeof G[0]; g++) {
                if (G[g].down) next_in.notes |= 1u << G[g].key; else next_in.notes &= ~(1u << G[g].key);
                run(60);
                int got = 0;
                for (int r = 0; r < F8_STEPS; r++) for (int k = 0; k < 3; k++) {
                    f8_fx_t *f = &s[r].fx[k];
                    if (f->cmd == G[g].cmd && f->val == G[g].val) got = 1;
                    f->cmd = FX_NONE;
                }
                WANT(got, "PERF REC, key %d %s: no command %d %02X", G[g].key, G[g].down ? "down" : "up", G[g].cmd, G[g].val);
            }
            next_in.notes |= 1u << 15 | 1u << 18; run(60); shot("perf-wobble");
            for (int n = 0; n < 25; n++)
                WANT(led[LED_NOTE(n)] == (n == 15 || n == 18 ? 255 : 64), "performance key %d is lit %d", n, led[LED_NOTE(n)]);
            next_in.notes &= ~(1u << 15 | 1u << 18); run(60);
            while (ui_keys_mode() != 0) key(25);
            for (int r = 0; r < F8_STEPS; r++) for (int k = 0; k < 3; k++) prj.phrases[3].s[r].fx[k].cmd = FX_NONE;
        }
        press(B_REC); run(600); release(B_REC); run(120);   /* (off again) */
        /* SHIFT's place + REC: PERF REC on and off without the hold; its own effect, held from before, records no release */
        for (int k = 0; k < 2; k++) {
            next_in.notes |= 1u << 14; run(60);
            static f8_project_t was; was = prj;
            tap(B_REC); run(60);
            WANT(led[B_REC] == (k ? 16 : 255) && ui_perf_on(), "SHIFT + REC in the mode, press %d: REC's light %d", k + 1, led[B_REC]);
            next_in.notes &= ~(1u << 14); run(200);
            if (!k) WANT(!memcmp(was.phrases, prj.phrases, sizeof was.phrases), "SHIFT + REC wrote into a phrase");
        }
        /* ... with the pad off, SHIFT's place is an effect's key too (HPF; WIDE: RT 1/8): SHIFT + REC and SHIFT + the
         * keys' switch leave nothing of it in the take, and what the row had stays -- stopped and playing, after a take
         * that did record that key, on a row with that very command */
        for (int w = 0; w < 8; w++) {
            const int wide = w & 1, play = w >> 1 & 1, out = w >> 2, sh = wide ? 21 : 14, layout = settings.pad_layout;
            static f8_project_t was;
            settings.pad_layout = (uint8_t)wide;
            while (ui_keys_mode() != 1) key(25);
            for (int r = 0; r < F8_STEPS; r++) for (int k = 0; k < 3; k++) prj.phrases[3].s[r].fx[k] = (f8_fx_t){ FX_NONE, 0 };
            press(B_REC); run(600); release(B_REC); run(120);              /* (a take with the key as an effect) */
            next_in.notes |= 1u << sh; run(60); next_in.notes &= ~(1u << sh); run(60);
            int took = 0;
            for (int r = 0; r < F8_STEPS; r++) for (int k = 0; k < 3; k++) took |= prj.phrases[3].s[r].fx[k].cmd == (wide ? FX_RTG : FX_FLS);
            WANT(took, "SHIFT's place, %d: its effect alone is not recorded", w);
            press(B_REC); run(600); release(B_REC); run(120);
            for (int r = 0; r < F8_STEPS; r++) {
                prj.phrases[3].s[r].fx[0] = (f8_fx_t){ (uint8_t)(wide ? FX_RTG : FX_FLS), 1 };
                prj.phrases[3].s[r].fx[1] = prj.phrases[3].s[r].fx[2] = (f8_fx_t){ FX_NONE, 0 };
            }
            if (play) { player_play_phrase(0, 3); run(100); }
            was = prj;
            for (int k = 0; k < 2; k++) {                /* (on, then off -- or, out, the mode left recording) */
                next_in.notes |= 1u << sh; run(60);
                if (k && out) key(25); else tap(B_REC);
                run(60); next_in.notes &= ~(1u << sh); run(300);
                WANT(!memcmp(was.phrases, prj.phrases, sizeof was.phrases), "SHIFT + %s, case %d, press %d: its effect is in the take", k && out ? "the switch" : "REC", w, k + 1);
            }
            WANT(ui_perf_on() == !out, "SHIFT's place, %d: performance %d", w, ui_perf_on());
            if (play) { player_stop(); run(100); }
            if (out) { press(B_SEL); key(25); release(B_SEL); run(60); }
            settings.pad_layout = (uint8_t)layout;
        }
        for (int r = 0; r < F8_STEPS; r++) for (int k = 0; k < 3; k++) prj.phrases[3].s[r].fx[k] = (f8_fx_t){ FX_NONE, 0 };
        while (ui_keys_mode() != 0) key(25);
        /* the keys' switch stays the keys' switch in performance mode: a plain KEY_MODE still cycles the
         * keys (the pad's SHIFT + it is the mode's own shortcut, and nothing else touches it) */
        int km0 = ui_keys_mode();
        key(25);
        WANT(ui_keys_mode() != km0, "KEY_MODE did not switch the keys in performance mode (%d)", ui_keys_mode());
        key(25);
        WANT(ui_keys_mode() == km0, "KEY_MODE's cycle did not come back (%d)", ui_keys_mode());
        shot("perf");
        next_in.notes |= 1u << 14; run(60);           /* (and the pair again: off) */
        next_in.notes |= 1u << 25; run(60); next_in.notes &= ~(1u << 25); run(60);
        next_in.notes &= ~(1u << 14); run(60);
        WANT(!ui_perf_on() && ui_keys_mode() == 0, "the pair again: performance %d, keys mode %d", ui_perf_on(), ui_keys_mode());
        /* ... and on and off in PHRASE itself, by either pair; REC as it was */
        tap(B_EDIT);
        for (int k = 0; k < 4; k++) {
            if (k & 2) { next_in.notes |= 1u << 14; run(60); key(25); next_in.notes &= ~(1u << 14); run(60); }
            else { press(B_SEL); key(25); release(B_SEL); run(60); }
            WANT(ui_view() == 2 && ui_perf_on() == !(k & 1) && (k & 1 ? led[B_REC] == 255 : 1), "PHRASE, the pair %d: performance %d, view %d, REC's light %d", k, ui_perf_on(), ui_view(), led[B_REC]);
        }
        /* SEL + the switch does it too; the pad stays off over every page, PHRASE and back; and off, from PHRASE and with
         * the pad off, by either pair -- an effect still held let go, the pad back */
        for (int k = 0; k < 2; k++) {
            tap(B_SEQ);
            press(B_SEL); key(25); release(B_SEL); run(60);
            WANT(ui_perf_on() && ui_keys_mode() == 1 && ui_view() == 0, "SEL + the switch: performance %d, keys mode %d, view %d", ui_perf_on(), ui_keys_mode(), ui_view());
            tap(B_EDIT); tap(B_SEQ);
            WANT(ui_keys_mode() == 1, "PHRASE and back turned the pad on in performance mode");
            tap(B_EDIT);
            prj.insts[0].del = 0x10;
            next_in.notes |= 1u << 2; run(60);
            if (k) { press(B_SEL); key(25); release(B_SEL); run(60); }
            else { next_in.notes |= 1u << 14; run(60); key(25); next_in.notes &= ~(1u << 14); run(60); }
            WANT(!ui_perf_on() && ui_keys_mode() == 0, "off from PHRASE (%d): performance %d, keys mode %d", k, ui_perf_on(), ui_keys_mode());
            WANT(!snd_send_max_at(0), "the mode ended with DELAY held: its send stayed");
            next_in.notes &= ~(1u << 2); run(60);
        }
        tap(B_SEQ);
    }
    /* The scale page (V_SCALE): SEL on PROJECT's SCALE opens it and HOME comes back; SCALE and NEW both
     * reachable by SELECT; K1 at an EN row toggles once per detent, K2 the DET below; DET +1/-1 cent; the DET's
     * figure; the KEY's edit moves the rows' names; the pad's OPTION + arrows step and wrap the scale (PRESETS
     * is the track, as everywhere); EDIT + OPTION resets the slot; an EN edit undone and redone; a mixer edit's
     * watch carries no scales. */
    {
#define UUNDO() do { press(B_OPTION); tap(B_REC); release(B_OPTION); } while (0)
#define UREDO() do { press(B_OPTION); run(400); tap(B_SEL); release(B_OPTION); } while (0)
        player_stop(); run(50);
        model_new();
        prj.scale = 1;                                /* (MAJOR, a scale with something to toggle) */
        tap(B_GLO); if (ui_view() != 7) tap(B_GLO);
        turn(K_SELECT, -200); turn(K_ALG, -20);       /* (the page's top: NAME) */
        turn(K_SELECT, 15); turn(K_ALG, 1);          /* (SCALE, REVERB's row, the right column) */
        turn(K_K1, 1);
        WANT(prj.scale == 2, "K1 on PROJECT's SCALE: %d, not 2 (the cursor was not on it)", prj.scale);
        /* a SCALE edit on PROJECT, undone and redone (the watch must reach past key to scale) */
        UUNDO();
        WANT(prj.scale == 1, "UNDO: a SCALE edit on PROJECT did not come back (%d, not 1)", prj.scale);
        UREDO();
        WANT(prj.scale == 2, "REDO: a SCALE edit on PROJECT was lost (%d, not 2)", prj.scale);
        turn(K_K1, -1);
        run(400); tap(B_SEL);
        WANT(ui_view() == 14, "SEL on the SCALE field: view %d, not the scale page (14)", ui_view());
        shot("scale-page");
        tap(B_HOME);
        WANT(ui_view() == 7, "HOME from the scale page: view %d, not PROJECT (7)", ui_view());
        /* NEW, the field at row 14, reachable the same way */
        turn(K_SELECT, -200); turn(K_ALG, -20);
        turn(K_SELECT, 12);
        run(400); tap(B_SEL);
        WANT(prj.tempo == 120 && prj.name[0] == '-', "SEL on NEW made no song (tempo %d name %s)",
             prj.tempo, prj.name);
        /* the page again: its fields under the knobs */
        prj.scale = 1;
        turn(K_SELECT, -200); turn(K_ALG, -20);
        turn(K_SELECT, 15); turn(K_ALG, 1);
        run(400); tap(B_SEL);
        WANT(ui_view() == 14, "the scale page did not open (view %d)", ui_view());
        turn(K_SELECT, 1);                            /* (EN of the first interval, row 2) */
        const uint8_t en0 = prj.scales[1].en[0];      /* (MAJOR: 1) */
        turn(K_K1, 1);
        WANT(prj.scales[1].en[0] == en0 ? 0 : 1, "K1 at the EN row did not toggle it (%d)", prj.scales[1].en[0]);
        turn(K_K1, 1);
        WANT(prj.scales[1].en[0] == en0, "K1 again: the toggle is once per detent (%d)", prj.scales[1].en[0]);
        turn(K_ALG, 1);                               /* (the DET of the row: the next field right) */
        const int16_t d0 = prj.scales[1].det[0];
        turn(K_K1, 1);
        WANT(prj.scales[1].det[0] == d0 + 1, "K1 at the DET: %d, not %d (a cent at a time)",
             prj.scales[1].det[0], d0 + 1);
        turn(K_K1, -1);
        WANT(prj.scales[1].det[0] == d0, "K1 back: %d, not %d", prj.scales[1].det[0], d0);
        turn(K_K2, 1);                                /* (K2: the DET below, the next row's) */
        WANT(prj.scales[1].det[1] == d0 + 1 && prj.scales[1].det[0] == d0,
             "K2 at the DET: %d / %d, want %d / %d (the row below, not the row's own)",
             prj.scales[1].det[1], prj.scales[1].det[0], d0 + 1, d0);
        turn(K_K2, -1);
        /* the DET's figure: +SS.CC, two semitone digits always */
        WANT(!strcmp(ui_cents_str(150), "+01.50"), "150 drawn %s, not +01.50", ui_cents_str(150));
        WANT(!strcmp(ui_cents_str(-2400), "-24.00"), "-2400 drawn %s, not -24.00", ui_cents_str(-2400));
        /* the KEY: its edit moves the rows' names against it */
        turn(K_SELECT, -100); turn(K_ALG, -100);      /* (the page's top again: the SCALE field) */
        turn(K_ALG, 1);                               /* (the KEY, row 1) */
        WANT(!strcmp(ui_scale_row_name(0), "C"), "the first row's name %s, not C (key C)", ui_scale_row_name(0));
        turn(K_K1, 1);                               /* (KEY C#: the rows' names move) */
        WANT(prj.key == 1 && !strcmp(ui_scale_row_name(0), "C#") && !strcmp(ui_scale_row_name(11), "C"),
             "KEY edited: %d, rows %s / %s, want 1 / C# / C", prj.key, ui_scale_row_name(0), ui_scale_row_name(11));
        turn(K_K1, -1);
        /* PRESETS: the track, as everywhere (the scale is the page's own field, row 1) */
        prj.scale = 5;
        int trk0 = ui_track();
        turn(K_PRESETS, -200);
        WANT(ui_track() == 0, "PRESETS past the start: track %d, want 0", ui_track());
        turn(K_PRESETS, 1);
        WANT(ui_track() == 1, "PRESETS: track %d, not 1", ui_track());
        WANT(prj.scale == 5, "PRESETS touched the scale: %d, not 5", prj.scale);
        turn(K_PRESETS, -1);
        WANT(ui_track() == 0, "PRESETS back: track %d, not 0", ui_track());
        turn(K_PRESETS, trk0);            /* (the track as it was) */
        prj.scale = 0;                      /* (the pad's walk below starts at the first, as the old PRESETS block
                                             * left it: PRESETS no longer touches the scale) */
        /* the pad's OPTION + arrows (p. 29): previous / next, wrapping; first / last */
        next_in.notes |= 1u << 13; run(30);           /* (the pad's OPTION, key 13) */
        key(7);
        WANT(prj.scale == 15, "OPTION + left at 0: %d, not 15 (wrapping)", prj.scale);
        key(11);
        WANT(prj.scale == 0, "OPTION + right at 15: %d, not 0 (wrapping)", prj.scale);
        key(10);
        WANT(prj.scale == 0, "OPTION + up: %d, not the first (0)", prj.scale);
        key(9);
        WANT(prj.scale == 15, "OPTION + down: %d, not the last (15)", prj.scale);
        next_in.notes &= ~(1u << 13); run(30);
        /* EDIT + OPTION: the slot back to its factory scale */
        prj.scale = 2;                               /* (MINOR) */
        prj.scales[2].det[3] = 123; prj.scales[2].en[4] = 1;
        next_in.notes |= 1u << 13; run(30);          /* (OPTION held, then the pad's EDIT, key 15) */
        key(15);
        next_in.notes &= ~(1u << 13); run(30);
        WANT(prj.scales[2].det[3] == 0 && prj.scales[2].en[4] == 0,
             "EDIT + OPTION did not reset the slot (det[3] %d en[4] %d)", prj.scales[2].det[3], prj.scales[2].en[4]);
        /* an EN edit, undone and redone */
        turn(K_SELECT, -100); turn(K_ALG, -100);
        turn(K_SELECT, 1);                            /* (the EN row again) */
        const uint8_t en2 = prj.scales[2].en[0];
        turn(K_K1, 1);
        WANT(prj.scales[2].en[0] == en2 ? 0 : 1, "the EN did not toggle (%d)", prj.scales[2].en[0]);
        UUNDO();
        WANT(prj.scales[2].en[0] == en2, "UNDO: the EN %d, not %d", prj.scales[2].en[0], en2);
        UREDO();
        WANT(prj.scales[2].en[0] == (en2 ? 0 : 1), "REDO: the EN %d, not toggled", prj.scales[2].en[0]);
        UUNDO();
        /* a mixer edit's watch carries no scales (the default case stops at key/scale) */
        tap(B_HOME);
        tap(B_FX);
        WANT(ui_view() == 8, "FX from PROJECT: view %d, not the mixer (8)", ui_view());
        turn(K_K1, 1);
        WANT(undo_last_watch() < 770, "a mixer edit's watch %u B carries the scales (770 B or more)",
             undo_last_watch());
        /* the scale page's own watch: the one scale (48 B) and the two bytes, not the block */
        tap(B_HOME); tap(B_GLO);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        turn(K_SELECT, 15); turn(K_ALG, 1);
        run(400); tap(B_SEL);
        turn(K_SELECT, 1); turn(K_ALG, 1);            /* (a DET row) */
        turn(K_K1, 1);
        WANT(undo_last_watch() == 50, "the scale page's watch %u B, not 50 (48 + 2)", undo_last_watch());
        tap(B_HOME);
        prj.scale = 0;
#undef UUNDO
#undef UREDO
    }
    /* MIDI mappings (the M8's MIDI Mapping view): OPTION held and a CC moved learns it onto the cursor's setting
     * (CONTROL MAP CH off: it takes the CC's channel); the CC then sets the byte over its range -- an ENUM's
     * within its names, not to 255; learning a setting again moves it to the new CC; the MIDI MAPS page (SEL on
     * the MIDI page's MAPPINGS) edits and deletes. (save_test: they outlive a save and a load) */
    {
        prj.midi_map_chan = 0; prj.n_maps = 0;
        tap(B_HOME); tap(B_GLO); tap(B_FX);             /* the mixer */
        WANT(ui_view() == 8, "mappings: not on the mixer (view %d)", ui_view());
        turn(K_SELECT, -5); turn(K_ALG, -8); turn(K_ALG, 2);   /* TRK3's cell */
        mi_n = mi_r = 0;
        press(B_OPTION); mi_push(0xB3, 20, 64); run(60); release(B_OPTION);   /* CC 20 on channel 4 */
        WANT(prj.n_maps == 1 && prj.midi_map_chan == 4, "learn: %d mapping(s), CONTROL MAP CH %d (want 1, 4)",
             prj.n_maps, prj.midi_map_chan);
        mi_push(0xB3, 20, 0); run(60);
        WANT(prj.vol_track[2] == 0x00, "CC 20 at 0: TRK3 %02X, not 00", prj.vol_track[2]);
        mi_push(0xB3, 20, 127); run(60);
        WANT(prj.vol_track[2] == 0xFF, "CC 20 at 127: TRK3 %02X, not FF", prj.vol_track[2]);
        mi_push(0xB4, 20, 0); run(60);                  /* (another channel: nothing) */
        WANT(prj.vol_track[2] == 0xFF, "a CC on another channel moved TRK3 (%02X)", prj.vol_track[2]);
        /* the LIMITER page's TYPE: three names, so 127 is the last of them */
        turn(K_SELECT, 5); run(400); tap(B_SEL);
        WANT(ui_view() == 16, "mappings: not on the LIMITER page (view %d)", ui_view());
        turn(K_SELECT, -9); turn(K_SELECT, 6);          /* TYPE */
        press(B_OPTION); mi_push(0xB3, 21, 0); run(60); release(B_OPTION);
        mi_push(0xB3, 21, 127); run(60);
        WANT(prj.dj_type == DJT_BSHP, "CC 21 at 127 on TYPE: %d, not %d (its last name)", prj.dj_type, DJT_BSHP);
        mi_push(0xB3, 21, 64); run(60);
        WANT(prj.dj_type == DJT_LPBS, "CC 21 at 64 on TYPE: %d, not %d", prj.dj_type, DJT_LPBS);
        press(B_OPTION); mi_push(0xB3, 22, 0); run(60); release(B_OPTION);   /* TYPE again: moved to CC 22 */
        WANT(prj.n_maps == 2 && (prj.maps[1].cc & 0x7F) == 22, "learned again: %d mappings, CC %d (want 2, 22)",
             prj.n_maps, prj.maps[1].cc & 0x7F);
        /* the page: MIDI, its MAPPINGS row, SEL */
        tap(B_HOME); tap(B_HOME);                       /* (LIMITER -> mixer -> SONG) */
        tap(B_GLO);
        next_in.notes |= 1u << 14; run(30); key(10); next_in.notes &= ~(1u << 14); run(30);   /* SHIFT + UP */
        WANT(ui_view() == 9, "mappings: not on the MIDI page (view %d)", ui_view());
        WANT(ui_fields_dropped() == 0, "the MIDI page lost %d field(s)", ui_fields_dropped());
        turn(K_SELECT, 60); run(400); tap(B_SEL);
        WANT(ui_view() == 17, "SEL on MAPPINGS: view %d, not MIDI MAPS (17)", ui_view());
        shot("midi-maps");
        turn(K_ALG, 2);                                 /* row 0's MAX */
        turn(K_K1, -0x1F);
        WANT(prj.maps[0].hi == 0xE0, "K1 on MAX: %02X, not E0", prj.maps[0].hi);
        mi_push(0xB3, 20, 127); run(60);
        WANT(prj.vol_track[2] == 0xE0, "CC 20 at 127 with MAX E0: TRK3 %02X", prj.vol_track[2]);
        turn(K_SELECT, 5);                              /* the last (TYPE's) */
        tap(B_REC);
        WANT(prj.n_maps == 1 && (prj.maps[0].cc & 0x7F) == 20, "REC deleted: %d left, CC %d", prj.n_maps, prj.maps[0].cc & 0x7F);
        next_in.notes |= 1u << 14; run(30); key(7); next_in.notes &= ~(1u << 14); run(30);   /* the pad's SHIFT + LEFT: back */
        WANT(ui_view() == 9, "SHIFT + LEFT from MIDI MAPS: view %d, not MIDI (9)", ui_view());
        turn(K_SELECT, 60); run(400); tap(B_SEL);
        WANT(ui_view() == 17, "SEL on MAPPINGS again: view %d", ui_view());
        tap(B_HOME);
        WANT(ui_view() == 9, "HOME from MIDI MAPS: view %d, not MIDI (9)", ui_view());
        prj.n_maps = 0; prj.midi_map_chan = 0; memset(prj.maps, 0, sizeof prj.maps);
        prj.vol_track[2] = 0xFF; prj.dj_type = 0;
    }
    if (fails) printf("ui: %d FAILED\n", fails);
    /* K1 on a phrase's I column, the song stopped: the row heard on its new instrument (a kit's hit picked by ear),
     * as a note's change is. (Last: it leaves the instrument picked, which the UI's own NEW clears and model_new
     * does not.) */
    {
        player_stop(); run(50);
        model_new();
        model_inst_default(&prj.insts[4], IT_DRUMSYN);
        model_inst_default(&prj.insts[5], IT_DRUMSYN);
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0;
        prj.phrases[0].s[0].note = 53; prj.phrases[0].s[0].inst = 4;
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_EDIT);
        turn(K_SELECT, -20); turn(K_ALG, -20); turn(K_ALG, 2); run(800);
        /* SELECT down the I column: the instrument keys stay dark (lit, they hid the pad: the user's, 2026-12-13) */
        prj.phrases[0].s[1].note = 55;
        run(50);
        WANT(led[LED_NOTE(4)] == 0, "I column, row 0: an instrument key lit (%d)", led[LED_NOTE(4)]);
        turn(K_SELECT, 1); run(50);
        WANT(led[LED_NOTE(4)] == 0, "I column, row 1: an instrument key lit (%d)", led[LED_NOTE(4)]);
        turn(K_SELECT, -1); run(50);
        turn(K_K1, 1); run(5);
        WANT(prj.phrases[0].s[0].inst == 5 && snd_active(0), "K1 on the I column: inst %02X, not heard (active %d)",
             prj.phrases[0].s[0].inst, snd_active(0));
        run(800);
        /* the keys in the I column: a key whose instrument exists writes it (the kit's hit); one whose slot is
         * empty is a note -- the note column written, the instrument inherited, nothing made */
        key(25);                                         /* (the pad -> notes: the keys are the bank's slots) */
        turn(K_SELECT, 2);                               /* row 2: no instrument */
        key(7);                                          /* slot 07: empty -- a note, the instrument inherited */
        WANT(prj.phrases[0].s[2].inst == F8_NONE && prj.phrases[0].s[2].note < F8_NOTE_OFF && prj.insts[7].type == IT_NONE,
             "an empty slot's key in the I column: row 2 inst %02X note %02X, slot 07 %s (want a note, nothing else)",
             prj.phrases[0].s[2].inst, prj.phrases[0].s[2].note, f8_inst_type_name(prj.insts[7].type));
        key(4);                                          /* row 3, slot 04: the DRUMSYN */
        WANT(prj.phrases[0].s[3].inst == 4, "a kit slot's key in the I column: row 3 inst %02X, not 04", prj.phrases[0].s[3].inst);
        /* the KEYS block: a kit in 10-1B, a row above naming 02 (bank 0) -- the keys stay on the kit, where they
         * followed the row's bank to 00-0F (the kit "overwritten" by the 02 there) */
        for (int k = 0; k < 12; k++) model_inst_default(&prj.insts[0x10 + k], IT_DRUMSYN);
        model_inst_default(&prj.insts[2], IT_WAVSYNTH);
        prj.key_base = 0x10;
        prj.phrases[0].s[4].inst = 2; prj.phrases[0].s[4].note = 50;
        turn(K_SELECT, -20); turn(K_SELECT, 5);          /* row 5: inherits 02 */
        key(2);                                          /* key x2: the kit's 12, not 02 */
        WANT(prj.phrases[0].s[5].inst == 0x12, "the KEYS block: row 5 inst %02X, want 12 (the kit's)", prj.phrases[0].s[5].inst);
        prj.key_base = F8_NONE;                          /* (none: the row's bank again -- row 6 inherits 12, so 10-1F) */
        key(3);
        WANT(prj.phrases[0].s[6].inst == 0x13, "no KEYS block: row 6 inst %02X, want 13 (the row's bank)", prj.phrases[0].s[6].inst);
        key(25);                                         /* (notes -> the pad: CHORD is skipped on a DRUMSYN) */
        run(800);
    }
    /* TYPE turned onto DRUMSYN: once it rests there a moment, the question -- make a whole kit? SEL makes it (the
     * KEYS block on it), HOME keeps the one DRUMSYN; a turn on through DRUMSYN asks nothing */
    {
        player_stop(); run(50);
        model_new(); undo_clear();
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        tap(B_ENV); run(50);
        turn(K_SELECT, -20); turn(K_K1, -200); turn(K_K1, 1);      /* INST 01 (empty) */
        turn(K_SELECT, 1); turn(K_K1, 5); run(100);                 /* TYPE: NONE -> DRUMSYN */
        run(600); shot("kit-ask"); tap(B_SEL); run(50);             /* the question: SEL makes the kit */
        WANT(prj.insts[1].type == IT_DRUMSYN && prj.insts[0x10].type == IT_DRUMSYN && prj.insts[0x1B].type == IT_DRUMSYN &&
             prj.key_base == 0x10, "the kit question: 01 %s, 10 %s, 1B %s, KEYS %02X (want a kit at 10-1B, KEYS 10)",
             f8_inst_type_name(prj.insts[1].type), f8_inst_type_name(prj.insts[0x10].type),
             f8_inst_type_name(prj.insts[0x1B].type), prj.key_base);
        turn(K_K1, 1); run(100); turn(K_K1, -1); run(100); turn(K_K1, 1); run(700);   /* on past it, back, on: none due */
        tap(B_SEL); run(50);
        WANT(prj.insts[0x20].type == IT_NONE, "a turn through DRUMSYN made a kit (20 %s)", f8_inst_type_name(prj.insts[0x20].type));
        turn(K_K1, -1); run(700); tap(B_HOME); run(50);             /* rests on DRUMSYN: asked; HOME: no kit */
        WANT(prj.insts[0x20].type == IT_NONE && prj.insts[1].type == IT_DRUMSYN && ui_view() != 0,
             "HOME on the kit question: 20 %s, 01 %s, view %d (want no kit, the page kept)",
             f8_inst_type_name(prj.insts[0x20].type), f8_inst_type_name(prj.insts[1].type), ui_view());
        tap(B_HOME); run(50);
    }
    /* No key makes an instrument: with every slot empty, the keys on a phrase's note and I columns (REC on and
     * off), on SONG, and a MIDI note recorded write notes or nothing -- never a WAVSYNTH nobody asked for (they
     * each made one where the slot was empty) */
    {
        player_stop(); run(50);
        model_new(); undo_clear();
        for (int i = 0; i < F8_INSTS; i++) prj.insts[i].type = IT_NONE;
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0;
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        key(0); key(17);                                 /* (SONG: the keys preview) */
        tap(B_EDIT);
        turn(K_SELECT, -20); turn(K_ALG, -20);
        key(0); key(17); key(18);                        /* the note column */
        turn(K_ALG, 2); key(0); key(4);                  /* the I column */
        key(25);                                         /* (notes) */
        key(2); key(3);
        press(B_REC); run(600); release(B_REC);          /* REC off */
        key(0); turn(K_ALG, -2); key(1);
        press(B_REC); run(600); release(B_REC);
        key(25); key(25);
        prj.midi_rec_chan = 1;                           /* a MIDI note recorded into the phrase */
        mi_n = mi_r = 0; mi_push(0x90, 64, 0x60); run(100); mi_push(0x80, 64, 0); run(100);
        prj.midi_rec_chan = 0;
        int made = 0; for (int i = 0; i < F8_INSTS; i++) made += prj.insts[i].type != IT_NONE;
        WANT(made == 0, "keys and a MIDI note on an empty project made %d instrument(s)", made);
        WANT(prj.phrases[0].s[0].note != F8_NONE, "the note column wrote no note with no instrument to take (%02X)",
             prj.phrases[0].s[0].note);
    }
    {   /* PHRASE selection: the rows moved (EDIT + UP / DOWN, K1), a block through the phrase, wrapping at its ends;
         * every row: a rotation. Notes 40 + row, velocities 10 + row (only the note column selected: they stay) */
        player_stop(); run(50);
        model_new();
        model_inst_default(&prj.insts[0], IT_WAVSYNTH);
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0;
        #define RESET() for (int r = 0; r < 16; r++) { prj.phrases[0].s[r].note = (uint8_t)(40 + r); prj.phrases[0].s[r].vel = (uint8_t)(10 + r); }
        #define N(r) prj.phrases[0].s[r].note
        RESET();
        for (int i = 0; i < 3 && ui_keys_mode() != 0; i++) key(25);
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_ARP); tap(B_EDIT);
        turn(K_SELECT, -20); turn(K_ALG, -20); turn(K_SELECT, 2);   /* (row 2, the note column) */
        next_in.notes |= 1u << 14; run(30); key(13); next_in.notes &= ~(1u << 14); run(900);   /* SHIFT + OPTION */
        turn(K_SELECT, 2);                                /* (rows 2-4) */
        next_in.notes |= 1u << 15; run(30); key(9); next_in.notes &= ~(1u << 15); run(60);    /* EDIT + DOWN */
        WANT(N(2) == 45 && N(3) == 42 && N(4) == 43 && N(5) == 44 && N(6) == 46 && prj.phrases[0].s[3].vel == 13,
             "EDIT + DOWN on rows 2-4: %d %d %d %d %d (vel %d)", N(2), N(3), N(4), N(5), N(6), prj.phrases[0].s[3].vel);
        turn(K_K1, -2);                                   /* (K1: two rows up -- the selection followed: rows 3-5) */
        WANT(N(1) == 42 && N(2) == 43 && N(3) == 44 && N(4) == 41 && N(5) == 45, "K1 -2 after: %d %d %d %d %d",
             N(1), N(2), N(3), N(4), N(5));
        tap(B_HOME);                                      /* (the selection left) */
        /* across the edge: rows 14-15 down twice -- row 15 to 0, then both at the top; plain again, OPTION copies */
        RESET();
        turn(K_SELECT, 20); turn(K_SELECT, -1);           /* (row 14) */
        next_in.notes |= 1u << 14; run(30); key(13); next_in.notes &= ~(1u << 14); run(900);
        turn(K_SELECT, 1);
        next_in.notes |= 1u << 15; run(30); key(9); key(9); next_in.notes &= ~(1u << 15); run(60);
        WANT(N(0) == 54 && N(1) == 55 && N(14) == 40 && N(15) == 41 && N(2) == 42,
             "rows 14-15 down twice: rows 0 1 %d %d, 14 15 %d %d", N(0), N(1), N(14), N(15));
        tap(B_OPTION); run(60);                           /* (copy: the block at rows 0-1 now, not wrapped) */
        turn(K_SELECT, 5); next_in.notes |= 1u << 14; run(30); key(15); next_in.notes &= ~(1u << 14); run(60);   /* SHIFT + EDIT: paste */
        WANT(N(5) == 54 && N(6) == 55, "the shifted rows copied and pasted at row 5: %d %d", N(5), N(6));
        /* whole columns (SHIFT + OPTION twice): every row selected, the columns rotate in place (row 0 to 15 going
         * up) -- they used to record a start row for the player and move nothing */
        RESET(); prj.phrases[0].s[7].note = F8_NONE;
        turn(K_SELECT, -20);
        next_in.notes |= 1u << 14; run(30); key(13); run(30); key(13); next_in.notes &= ~(1u << 14); run(900);
        next_in.notes |= 1u << 15; run(30); key(10); next_in.notes &= ~(1u << 15); run(60);    /* EDIT + UP */
        WANT(prj.phrases[0].rot == 0 && N(0) == 41 && N(5) == 46 && N(6) == F8_NONE && N(14) == 55 && N(15) == 40,
             "EDIT + UP on every row: rot %d, rows 0 %d 6 %d 14 %d 15 %d", prj.phrases[0].rot, N(0), N(6), N(14), N(15));
        next_in.notes |= 1u << 15; run(30); key(9); next_in.notes &= ~(1u << 15); run(60);    /* EDIT + DOWN: back */
        WANT(N(0) == 40 && N(7) == F8_NONE && N(15) == 55, "EDIT + DOWN back: rows 0 %d 7 %d 15 %d", N(0), N(7), N(15));
        turn(K_K1, 3);                                    /* (K1 too: three down) */
        WANT(N(3) == 40 && N(10) == F8_NONE && N(2) == 55, "K1 +3 on every row: rows 3 %d 10 %d 2 %d", N(3), N(10), N(2));
        tap(B_HOME);
        #undef RESET
        #undef N
    }
    {   /* CHAIN REC: LIVE REC on, the chain playing (started from the chain page: the follow's way in), PHRASE follows
         * the playing phrase down the chain and a key writes into whichever phrase plays. SEL on empty chain rows:
         * a new unused phrase each */
        player_stop(); run(50);
        model_new();
        model_inst_default(&prj.insts[0], IT_WAVSYNTH);
        prj.song[0][0] = 0;
        for (int i = 0; i < 3 && ui_keys_mode() != 0; i++) key(25);
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_ARP);
        turn(K_SELECT, -20);
        for (int r = 0; r < 3; r++) { tap(B_SEL); turn(K_SELECT, 1); }   /* (rows 0-2: SEL each) */
        int a0 = prj.chains[0].phrase[0], a1 = prj.chains[0].phrase[1], a2 = prj.chains[0].phrase[2];
        WANT(a0 != F8_NONE && a1 != F8_NONE && a2 != F8_NONE && a0 != a1 && a1 != a2 && a0 != a2,
             "SEL on empty chain rows: phrases %02X %02X %02X", a0, a1, a2);
        prj.phrases[a0].s[0].inst = 0;
        turn(K_SELECT, -20);
        tap(B_PLAY); run(100);                     /* (from the chain page: the start the follow wants) */
        tap(B_EDIT);
        key(25);                                          /* (the keys as notes) */
        player_view_t cv;
        int moved = 0;
        for (int i = 0; i < 400 && !moved; i++) { run(20); player_view(&cv); moved = cv.chain_pos[0] == 1; }
        run(300);
        WANT(moved && ui_view() == 2, "the chain never reached its second phrase (view %d)", ui_view());
        key(0);
        int in1 = 0, in0 = 0;
        for (int r = 0; r < 16; r++) { in1 += prj.phrases[a1].s[r].note < F8_NOTE_OFF; in0 += prj.phrases[a0].s[r].note < F8_NOTE_OFF; }
        WANT(in1 == 1 && in0 == 0, "CHAIN REC: a key while phrase 2 plays went to phrase 1 %d times, phrase 2 %d", in0, in1);
        player_stop(); run(100);
        for (int i = 0; i < 3 && ui_keys_mode() != 0; i++) key(25);
    }
    {   /* the scale on the keys (2026-12-01): the keys as notes, the instrument on TRANSP, C MAJOR -- its notes dim, its
         * root brighter, the rest dark; the cursor row's CRD chord lit whole; TRANSP off, CHROMATIC: no scale lit */
        player_stop(); run(50);
        model_new();
        model_inst_default(&prj.insts[0], IT_WAVSYNTH);
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0;
        prj.phrases[0].s[0].note = 60; prj.phrases[0].s[0].inst = 0;
        prj.phrases[0].s[0].fx[1].cmd = FX_CRD; prj.phrases[0].s[0].fx[1].val = 0;   /* (00: the triad, C E G) */
        prj.key = 0; prj.scale = 1;                       /* (C MAJOR) */
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_ARP); turn(K_SELECT, -20); tap(B_EDIT);
        turn(K_SELECT, -20);
        for (int i = 0; i < 3 && ui_keys_mode() != 1; i++) key(25);
        run(100);
        int oc = (ui_octave() - 3) * 12;
        #define KL(note) led[LED_NOTE((note) - 53 - oc)]
        WANT(ui_view() == 2 && ui_keys_mode() == 1, "the scale's test: PHRASE, keys as notes (view %d, mode %d)", ui_view(), ui_keys_mode());
        WANT(KL(60) == 160 && KL(64) == 160 && KL(67) == 160, "the row's CRD chord C E G not lit (%d %d %d)", KL(60), KL(64), KL(67));
        WANT(KL(62) == 40 && KL(65) == 40 && KL(61) == 0 && KL(63) == 0, "C MAJOR's notes dim, the rest dark: D %d F %d C# %d D# %d",
             KL(62), KL(65), KL(61), KL(63));
        WANT(KL(72) == 96, "C MAJOR's root an octave up not brighter: %d", KL(72));
        prj.phrases[0].s[0].fx[1].cmd = FX_NONE; run(60);
        WANT(KL(60) == 160 && KL(64) == 40, "no chord: only the row's note lit (C %d, E %d)", KL(60), KL(64));
        prj.insts[0].transp = 0; run(60);
        WANT(KL(62) == 0 && KL(72) == 0, "TRANSP off: the scale still lit (D %d, C %d)", KL(62), KL(72));
        prj.insts[0].transp = 1; prj.scale = 0; run(60);
        WANT(KL(62) == 0 && KL(61) == 0, "CHROMATIC: keys lit as a scale (D %d, C# %d)", KL(62), KL(61));
        prj.scale = 1;
        for (int i = 0; i < 3 && ui_keys_mode() != 0; i++) key(25);
        run(60);
        WANT(KL(65) == 0, "the pad on: the scale still lit (F %d)", KL(65));
        #undef KL
    }
    {   /* the keys' lights while the song plays (2026-12-01): with the pad on, no track's notes on them; with the keys as
         * notes, in CHAIN and PHRASE only the tracks playing the chain / phrase shown. And out of PHRASE the pad comes
         * back on. Track 1 plays 55 (chain 0), track 2 plays 57 (chain 1). */
        player_stop(); run(50);
        model_new();
        model_inst_default(&prj.insts[0], IT_WAVSYNTH); model_inst_default(&prj.insts[1], IT_WAVSYNTH);
        prj.song[0][0] = 0; prj.song[0][1] = 1; prj.chains[0].phrase[0] = 0; prj.chains[1].phrase[0] = 1;
        for (int r = 0; r < 16; r++) {
            prj.phrases[0].s[r].note = 55; prj.phrases[0].s[r].inst = 0;
            prj.phrases[1].s[r].note = 57; prj.phrases[1].s[r].inst = 1;
        }
        for (int i = 0; i < 3 && ui_keys_mode() != 0; i++) key(25);
        int oc = (ui_octave() - 3) * 12, k55 = 55 - 53 - oc, k57 = 57 - 53 - oc;
        WANT(k55 >= 0 && k57 < 7, "the lights' test: the octave %d puts its notes off the keys", ui_octave());
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        player_play_song(0); run(400);
        player_view_t lv; player_view(&lv);
        WANT(lv.note[0] == 55 && lv.note[1] == 57, "the lights' test: the tracks sound %d %d", lv.note[0], lv.note[1]);
        WANT(led[LED_NOTE(k55)] != 255 && led[LED_NOTE(k57)] != 255, "the pad on: the song's notes lit the keys (%d %d)",
             led[LED_NOTE(k55)], led[LED_NOTE(k57)]);
        tap(B_ARP);                                       /* (track 1's chain 0) */
        key(25); run(200);                                /* (the keys as notes) */
        WANT(ui_view() == 1 && ui_keys_mode() == 1, "the lights' test: CHAIN with the keys as notes (view %d, mode %d)", ui_view(), ui_keys_mode());
        WANT(led[LED_NOTE(k55)] == 255 && led[LED_NOTE(k57)] != 255, "CHAIN: not only its chain's note lit (%d, the other track's %d)",
             led[LED_NOTE(k55)], led[LED_NOTE(k57)]);
        tap(B_EDIT); run(200);
        WANT(ui_view() == 2 && ui_keys_mode() == 1, "the lights' test: PHRASE, the keys still notes (view %d, mode %d)", ui_view(), ui_keys_mode());
        WANT(led[LED_NOTE(k55)] == 255 && led[LED_NOTE(k57)] != 255, "PHRASE: not only its phrase's note lit (%d, the other track's %d)",
             led[LED_NOTE(k55)], led[LED_NOTE(k57)]);
        tap(B_ARP);
        WANT(ui_view() == 1 && ui_keys_mode() == 0, "ARP out of PHRASE: the pad not back on (view %d, mode %d)", ui_view(), ui_keys_mode());
        tap(B_HOME); run(200);                            /* (SONG: every track's notes, with the keys as notes) */
        key(25); run(200);
        WANT(led[LED_NOTE(k55)] == 255 && led[LED_NOTE(k57)] == 255, "SONG, keys as notes: every track's notes not lit (%d %d)",
             led[LED_NOTE(k55)], led[LED_NOTE(k57)]);
        for (int i = 0; i < 3 && ui_keys_mode() != 0; i++) key(25);
        player_stop(); run(100);
    }
    {   /* the input's own pad (the emulator's computer keyboard, plat.h PAD_*): the pad in NOTES mode too, and no
         * note written by it */
        player_stop(); run(50);
        model_new();
        model_inst_default(&prj.insts[0], IT_WAVSYNTH);
        prj.song[0][0] = 0; prj.chains[0].phrase[0] = 0;
        prj.phrases[0].s[0].note = 48; prj.phrases[0].s[0].inst = 0;
        for (int i = 0; i < 3 && ui_keys_mode() != 1; i++) key(25);
        WANT(ui_keys_mode() == 1, "own pad: NOTES not reached (mode %d)", ui_keys_mode());
        tap(B_HOME); if (ui_view() != 0) tap(B_HOME);
        turn(K_SELECT, -200); turn(K_ALG, -20);
        tap(B_EDIT);
        turn(K_ALG, -20); turn(K_SELECT, -20);
        int v0 = ui_view();
        next_in.pad = 1u << PAD_SHIFT; run(60);
        next_in.pad |= 1u << PAD_UP; run(60); next_in.pad &= ~(1u << PAD_UP); run(60);
        next_in.pad = 0; run(60);
        WANT(ui_view() == 13, "own pad SHIFT + UP from PHRASE (keys NOTES): view %d, not GROOVE", ui_view());
        next_in.pad = 1u << PAD_SHIFT; run(60);
        next_in.pad |= 1u << PAD_DOWN; run(60); next_in.pad &= ~(1u << PAD_DOWN); run(60);
        next_in.pad = 0; run(60);
        WANT(ui_view() == v0, "own pad SHIFT + DOWN: view %d, not back to %d", ui_view(), v0);
        next_in.pad = 1u << PAD_DOWN; run(700); next_in.pad = 0; run(60);   /* (held: it repeats) */
        int notes = 0; for (int r = 1; r < 16; r++) notes += prj.phrases[0].s[r].note != F8_NONE;
        WANT(notes == 0, "own pad: %d note(s) written by the pad's keys", notes);
        WANT(ui_view() == v0, "own pad DOWN moved the view (%d)", ui_view());
        for (int i = 0; i < 3 && ui_keys_mode() != 0; i++) key(25);
    }
    return fails || !cpu_ok ? 1 : 0;
}
