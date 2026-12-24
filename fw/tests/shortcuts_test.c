/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* A scripted session: the shortcuts popup. Its triggers (HOME held exactly half a second, SHIFT + HOME,
 * SEL + HOME, REC held where no own act holds), its one-entry scrolling, its closing, and a sweep of the
 * dictionary. Screenshots as PPM into DIR.
 *   sh fw/tests/run_shortcuts.sh DIR
 * A hang is a failure: the host has no watchdog, so an infinite loop in the popup's row math hangs here
 * (the device's fourth version froze on SHIFT + HOME this way). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "app.h"
#include "ui/ui.h"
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

static void run(int ms)
{
    for (int i = 0; i < ms; i += 6) {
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
static void key(int n) { next_in.notes |= 1u << n; run(60); next_in.notes &= ~(1u << n); run(60); }

/* the view's list as the popup builds it: the sweep and the popup must agree */
static int static_list(int v)
{
    int n = 0;
    for (int i = 0; i < shortcut_dict_count; i++) {
        int ev = shortcut_dict[i].view;
        if (ev == S_All || ev == v) n++;
    }
    return n;
}

int main(int argc, char **argv)
{
    if (argc > 1) outdir = argv[1];
    boot_blank();
    run(SPLASH_MS + 50);
    shot("00-start");
    WANT(ui_view() == V_SONG, "not in the song view to start (%d)", ui_view());

    /* 1. the dictionary sweep: every entry must be drawable on one line -- the trigger fits before the
     * action's column, and the action (one or two words) fits after it, so nothing wraps (a wrapped note
     * was the whole point of the complaint) -- and no view's list may outgrow the popup's 64-slot table. */
    {
        int worst = 0;
        for (int i = 0; i < shortcut_dict_count; i++) {
            const shortcut_t *s = &shortcut_dict[i];
            int tlen = (int)strlen(s->trigger), alen = (int)strlen(s->action);
            int x = tlen < 12 ? 12 : tlen + 2; if (x > 30) x = 30;
            WANT(tlen >= 1 && tlen <= 28, "trigger %d columns: \"%s\"", tlen, s->trigger);
            WANT(alen >= 2, "action too short for \"%s\"", s->trigger);
            WANT(alen <= 40 - x, "the note needs a line break: \"%s\" + \"%s\"", s->trigger, s->action);
            if (tlen > worst) worst = tlen;
        }
        int worst_list = 0, perf_n = 0;
        for (int i = 0; i < shortcut_dict_count; i++) perf_n += shortcut_dict[i].view == S_Perf;
        for (int v = 0; v < V_COUNT; v++) {
            int n = static_list(v);
            WANT(n + perf_n <= 96, "view %d's list holds %d entries (and %d performance ones), the table takes 96", v, n, perf_n);
            if (n > worst_list) worst_list = n;
        }
        printf("dict: %d entries, trigger at most %d columns, list at most %d entries\n",
               shortcut_dict_count, worst, worst_list);
    }

    /* 2. HOME held: the list at exactly half a second, while still held; releasing keeps it open; a press
     * closes it without touching the view. */
    press(B_HOME);
    run(300);
    WANT(!shortcuts_is_open(), "opened before 0.3 s of the hold");
    run(160);                         /* about 0.46 s: still not */
    WANT(!shortcuts_is_open(), "opened before 0.5 s of the hold");
    run(100);                         /* about 0.56 s: it must be open now */
    WANT(shortcuts_is_open(), "HOME held half a second did not open the list");
    release(B_HOME);
    run(100);
    WANT(shortcuts_is_open(), "releasing HOME closed the list (it opens while held and stays open)");
    shot("02-home-held");
    tap(B_HOME);                      /* any press closes */
    WANT(!shortcuts_is_open(), "a press should close the list");
    WANT(ui_view() == V_SONG, "closing the list moved the view (%d)", ui_view());

    /* 3. SHIFT + HOME (the pad's SHIFT): opens on the press. (A loop in the row math would hang here.) */
    next_in.pad |= 1u << PAD_SHIFT;
    run(30);
    press(B_HOME);
    release(B_HOME);
    next_in.pad &= ~(1u << PAD_SHIFT);
    run(30);
    WANT(shortcuts_is_open(), "SHIFT + HOME did not open the list");
    shot("03-shift-home");
    tap(B_HOME);
    WANT(!shortcuts_is_open(), "a press should close the list");
    WANT(ui_view() == V_SONG, "closing moved the view (%d)", ui_view());

    /* 4. SEL + HOME: opens on the first entry; an arrow moves exactly one entry; both ends reachable. */
    press(B_SEL);
    press(B_HOME);
    release(B_HOME);
    release(B_SEL);
    run(50);
    WANT(shortcuts_is_open(), "SEL + HOME did not open the list");
    {
        int n = shortcuts_count(), c = shortcuts_cursor();
        WANT(n == static_list(V_SONG), "the list holds %d entries, the dictionary gives %d", n, static_list(V_SONG));
        WANT(n >= 20, "the song's list is only %d entries (it should not fit the 18 rows it scrolls in)", n);
        WANT(c == 0, "the list should open on its first entry (cursor %d)", c);
        key(9);
        WANT(shortcuts_cursor() == c + 1, "one key down should move one entry (now %d of %d)", shortcuts_cursor(), n);
        key(9);
        WANT(shortcuts_cursor() == c + 2, "two keys down should be two entries (now %d)", shortcuts_cursor());
        key(10);
        WANT(shortcuts_cursor() == c + 1, "one key up should move one entry back (now %d)", shortcuts_cursor());
        key(10);
        WANT(shortcuts_cursor() == c, "back at the first entry (now %d)", shortcuts_cursor());
        shot("04-scroll-one");
        for (int i = 0; i < n + 10 && shortcuts_cursor() < n - 1; i++) key(9);
        WANT(shortcuts_cursor() == n - 1, "could not reach the last entry: %d of %d", shortcuts_cursor(), n);
        shot("05-bottom");
        for (int i = 0; i < n + 10 && shortcuts_cursor() > 0; i++) key(10);
        WANT(shortcuts_cursor() == 0, "could not get back to the top: %d", shortcuts_cursor());
        shot("06-top");
        /* the pad stays put while the list scrolls; OPTION shows the selected entry's explanation under it
         * (the list stays open), OPTION again takes it away */
        for (int i = 0; i < 12; i++) key(9);
        shot("06a-scrolled-pad-frozen");
        tap(B_OPTION);
        WANT(shortcuts_is_open(), "OPTION closed the list instead of explaining");
        shot("06b-explained");
        key(9);
        shot("06c-explained-next");
        tap(B_OPTION);
        WANT(shortcuts_is_open(), "OPTION again closed the list");
        shot("06d-dismissed");
        next_in.pad |= (uint8_t)(1u << PAD_SHIFT | 1u << PAD_UP);   /* (two pad keys held: lit in the diagram) */
        next_in.notes |= 1u << 25;                                    /* (the keyboard switch too) */
        run(100);
        shot("06e-keys-held");
        next_in.pad = 0; next_in.notes = 0;
        run(100);
        for (int i = 0; i < n + 10 && shortcuts_cursor() > 0; i++) key(10);
    }
    {   /* PAD LAYOUT WIDE (the default): its UP (5) and DOWN (4) scroll, a step and held; CENTER's (10, 9) are notes there */
        const int layout = settings.pad_layout;
        for (int i = 0; i < 3 && ui_keys_mode() != 0; i++) key(25);   /* (the keyboard switch above turned the pad off) */
        for (int i = 0; i < 200 && shortcuts_cursor() > 0; i++) key(10);
        WANT(ui_keys_mode() == 0 && shortcuts_cursor() == 0, "the pad on, the list at its top (mode %d, entry %d)", ui_keys_mode(), shortcuts_cursor());
        settings.pad_layout = 1;
        key(4); key(4);
        WANT(shortcuts_cursor() == 2, "WIDE: two DOWNs should be two entries (now %d)", shortcuts_cursor());
        key(5);
        WANT(shortcuts_cursor() == 1, "WIDE: UP should move one entry back (now %d)", shortcuts_cursor());
        key(9); key(10); key(9);
        WANT(shortcuts_is_open() && shortcuts_cursor() == 1, "WIDE: CENTER's arrow keys moved the list (now %d)", shortcuts_cursor());
        next_in.notes |= 1u << 4; run(900); next_in.notes &= ~(1u << 4); run(60);
        WANT(shortcuts_cursor() >= 5, "WIDE: DOWN held does not repeat (now %d)", shortcuts_cursor());
        /* EDIT explains, as OPTION does: the pad's (22 in WIDE) and the panel's. LEFT alone does nothing. SHIFT (21) +
         * RIGHT (6) explains (again: it stays), + LEFT (2) back to the list, then closes it and moves no page */
        key(22);
        WANT(shortcuts_is_open() && shortcuts_explained(), "the pad's EDIT does not explain");
        tap(B_EDIT);
        WANT(shortcuts_is_open() && !shortcuts_explained(), "EDIT again: open %d, explained %d", shortcuts_is_open(), shortcuts_explained());
        key(2);
        WANT(shortcuts_is_open(), "LEFT alone closed the list");
        next_in.notes |= 1u << 21; run(60); key(6); key(6);
        WANT(shortcuts_is_open() && shortcuts_explained(), "SHIFT + RIGHT does not explain");
        key(2);
        WANT(shortcuts_is_open() && !shortcuts_explained(), "SHIFT + LEFT in the explanation: open %d, explained %d", shortcuts_is_open(), shortcuts_explained());
        key(2);
        next_in.notes = 0; run(100);
        WANT(!shortcuts_is_open() && ui_view() == V_SONG, "SHIFT + LEFT: open %d, view %d", shortcuts_is_open(), ui_view());
        settings.pad_layout = (uint8_t)layout;
        press(B_HOME); run(700); release(B_HOME); run(60);
        WANT(shortcuts_is_open(), "HOME held did not open the list again");
    }
    tap(B_HOME);
    WANT(!shortcuts_is_open(), "a press should close the list");
    WANT(ui_view() == V_SONG, "closing moved the view (%d)", ui_view());

    /* 5. REC held never opens the list (REC held is not one of its ways in: HOME held, SEL + HOME, the pad's
     * SHIFT + HOME are) -- not in the instrument, where REC has no held act of its own, either. */
    tap(B_ENV);
    WANT(ui_view() == V_INST, "B_ENV from the song should open the instrument (%d)", ui_view());
    press(B_REC);
    run(700);
    WANT(!shortcuts_is_open(), "REC held in INST. opened the list (REC held is not a way in)");
    release(B_REC);
    run(100);
    WANT(!shortcuts_is_open(), "REC released in INST. left the list open");
    shot("07-rec-held-inst");

    /* 6. REC held in PHRASE: its own act (recording on / off) -- the list must not open, on press or release. */
    tap(B_HOME);                      /* the instrument's HOME: back to the song */
    WANT(ui_view() == V_SONG, "HOME from INST. should return to the song (%d)", ui_view());
    tap(B_SEL); tap(B_ARP); tap(B_SEL); tap(B_EDIT);   /* a chain, a phrase, the phrase view */
    WANT(ui_view() == V_PHRASE, "could not reach the phrase view (%d)", ui_view());
    /* every entry the list draws is the view's or a global one, to its end (the drawing once read the
     * dictionary by the list's place: SONG's and CHAIN's entries under the globals in PHRASE) */
    press(B_HOME); run(600); release(B_HOME); run(60);
    WANT(shortcuts_is_open(), "HOME held in PHRASE did not open the list");
    {
        int wrong = 0, phrase_rows = 0;
        for (int i = 0; i < shortcuts_count(); i++) {
            const shortcut_t *s = shortcuts_entry(i);
            if (!s || (s->view != S_All && s->view != V_PHRASE)) { wrong++; if (s) printf("  not PHRASE's: %s / %s\n", s->trigger, s->action); }
            else if (s->view == V_PHRASE) phrase_rows++;
        }
        WANT(!wrong, "the PHRASE list draws %d entries of other views", wrong);
        WANT(phrase_rows > 0, "the PHRASE list draws none of PHRASE's own entries");
    }
    /* DOWN held: one entry at once, the repeat after 350 ms, then one every 70 ms; UP held the same way back */
    next_in.pad |= 1u << PAD_DOWN; run(200);
    WANT(shortcuts_cursor() == 1, "DOWN pressed: cursor %d, not 1 (no repeat before 350 ms)", shortcuts_cursor());
    run(800);
    WANT(shortcuts_cursor() >= 8, "DOWN held 1 s: cursor only %d (held should repeat)", shortcuts_cursor());
    run(4000);
    WANT(shortcuts_cursor() == shortcuts_count() - 1, "DOWN held 5 s: cursor %d, not the last %d", shortcuts_cursor(), shortcuts_count() - 1);
    next_in.pad &= ~(1u << PAD_DOWN); run(300);
    { int at = shortcuts_cursor(); run(500); WANT(shortcuts_cursor() == at, "DOWN let go: the cursor still moved"); }
    shot("08-phrase-list-end");
    next_in.pad |= 1u << PAD_UP; run(1000); next_in.pad &= ~(1u << PAD_UP); run(60);
    WANT(shortcuts_cursor() <= shortcuts_count() - 9, "UP held 1 s: cursor %d (held should repeat)", shortcuts_cursor());
    tap(B_HOME);
    WANT(!shortcuts_is_open(), "a press should close the list");
    WANT(ui_view() == V_PHRASE, "closing the list moved the view (%d)", ui_view());
    press(B_REC);
    run(700);
    WANT(!shortcuts_is_open(), "REC held in PHRASE opened the list (it must keep its recording act)");
    release(B_REC);
    run(100);
    WANT(!shortcuts_is_open(), "REC released in PHRASE left the list open");
    shot("08-phrase-rec");

    printf(fails ? "shortcuts: %d FAILED\n" : "shortcuts: all passed\n", fails);
    return fails ? 1 : 0;
}
