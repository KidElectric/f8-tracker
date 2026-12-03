/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* The shortcuts popup: lists every shortcut relevant to the current view.
 * The dictionary is transcribed from fw/core/ui/shortcuts.json (the source of
 * truth). A test sweeps it to assert every listed trigger has a handler. */
#include <string.h>
#include "ui.h"
#include "gfx.h"
#include "shortcuts.h"
#include "../plat.h"
#include "../seq/model.h"

#define CW 6      /* character cell width, as in ui.c */
#define CH 12     /* character cell height, as in ui.c */
#define SCREEN_COLS 40
#define SC_FIRST_ROW 2      /* first shortcut row (below the header) */
#define SC_LAST_ROW 19      /* last shortcut row */

/* the views whose REC-held press has its own act (delete / clear / reset / record) -- the popup is
 * opened there by HOME, not REC. One source of truth: ui.c's trigger and the list both ask this. */
int shortcuts_rec_held_excluded(int v)
{
    return v == V_SONG || v == V_CHAIN || v == V_PHRASE || v == V_TABLE || v == V_GROOVE || v == V_CHORDS;
}

/* ---- the dictionary: one entry per (view, trigger) pair (transcribed from shortcuts.json) ---- */
const shortcut_t shortcut_dict[] = {
/* Every note is one or two words: the screen is 240 px, a long note would wrap and the list
 * would drown in line breaks. The full description of each shortcut lives in shortcuts.json. */

/* --- global (every view) --- */
{ S_All, "PLAY",                "Play / stop" },
{ S_All, "SEL + PLAY",          "Song, from here" },
{ S_All, "OPTION + PLAY",       "Solo" },
{ S_All, "REC + PLAY",          "Live rec" },
{ S_All, "SEL + REC",           "Mute" },
{ S_All, "OPTION + REC",        "Undo" },
{ S_All, "OPTION + SEL",        "Redo" },
{ S_All, "OPTION (tap)",        "FX help" },
{ S_All, "OCT- / OCT+",         "Octave" },
{ S_All, "OCT- + OCT+",         "Keys mode" },
{ S_All, "last black key (F#6)","Keys mode" },
{ S_All, "K1-K4",               "Fields" },
{ S_All, "PRESETS",             "Track step" },
{ S_All, "pad arrows",          "Move" },
{ S_All, "SHIFT + arrows (pad)","Views" },
{ S_All, "EDIT tap (pad)",      "As SEL" },
{ S_All, "EDIT + arrows (pad)", "Value" },
{ S_All, "OPTION + up/down (pad)","Data stack" },
{ S_All, "OPTION + EDIT (pad)", "Cut" },
{ S_All, "SHIFT + EDIT (pad)",  "Paste" },
{ S_All, "SHIFT + OPTION (pad)","Select" },
{ S_All, "OPTION in selection  ","Copy" },
{ S_All, "OPTION + PLAY (pad)  ","Solo" },
{ S_All, "PLAY (pad) / SHIFT+PLAY","Song, from here" },

/* --- opening this list itself (kept together, at the list's end) --- */
{ S_All, "SEL + HOME",          "This list" },
{ S_All, "SHIFT + HOME",        "This list" },
{ S_All, "HOME held 0.5 s",     "This list" },
{ S_REC_HOLDS, "REC held 0.5 s","This list" },
{ S_All, "arrows",              "Scroll" },
{ S_All, "any button",          "Close" },

/* --- song --- */
{ V_SONG, "SEQ",                "Song" },
{ V_SONG, "ARP",                "Chain" },
{ V_SONG, "EDIT",               "Phrase" },
{ V_SONG, "SEL",                "Insert" },
{ V_SONG, "SEL SEL",            "Last chain" },
{ V_SONG, "REC",                "Clear" },
{ V_SONG, "K1 / K2",            "Value" },
{ V_SONG, "K3 / K4",            "Chain, tempo" },

/* --- chain --- */
{ V_CHAIN, "SEQ",               "Song" },
{ V_CHAIN, "ARP",               "Chain" },
{ V_CHAIN, "EDIT",              "Phrase" },
{ V_CHAIN, "SEL",               "Insert" },
{ V_CHAIN, "SEL SEL",           "Last phrase" },
{ V_CHAIN, "REC",               "Clear" },
{ V_CHAIN, "K3",                "Next chain" },
{ V_CHAIN, "K4",                "Tempo" },

/* --- phrase --- */
{ V_PHRASE, "EDIT",             "Groove" },
{ V_PHRASE, "SEL",              "Insert" },
{ V_PHRASE, "SEL SEL",          "Last phrase" },
{ V_PHRASE, "REC",              "Clear" },
{ V_PHRASE, "REC held",         "Record" },
{ V_PHRASE, "keys",             "Write notes" },
{ V_PHRASE, "last white key (G-6)","Rest" },
{ V_PHRASE, "K1 / K2",          "Value" },
{ V_PHRASE, "K3 / K4",          "Phrase, tempo" },

/* --- table --- */
{ V_TABLE, "FX",                "Mixer" },
{ V_TABLE, "SEL",               "Insert" },
{ V_TABLE, "REC",               "Clear" },
{ V_TABLE, "OPTION on FX col",  "FX help" },

/* --- instrument --- */
{ V_INST, "ENV",                "Pool" },
{ V_INST, "SEL",                "Insert / new" },
{ V_INST, "REC",                "Reset" },
{ V_INST, "K1-K4",              "Fields" },
{ V_INST, "PRESETS / OPT+L/R",  "Step" },

/* --- mods --- */
{ V_MODS, "LFO",                "Mods" },
{ V_MODS, "K1-K4",              "Fields" },
{ V_MODS, "PRESETS / OPT+L/R",  "Step" },

/* --- project --- */
{ V_PROJECT, "FX",              "Mixer" },
{ V_PROJECT, "GLO",             "Settings" },
{ V_PROJECT, "SEL",             "Insert" },
{ V_PROJECT, "K4",              "Tempo" },
{ V_PROJECT, "SAVE",            "Save" },
{ V_PROJECT, "SEL on SCALE",    "Scale" },

/* --- mixer --- */
{ V_MIXER, "FX",                "FX setup" },
{ V_MIXER, "SEL + REC",         "Mute" },
{ V_MIXER, "SEL",               "Limiter" },
{ V_MIXER, "PLAY",              "Play song" },

/* --- fx --- */
{ V_FX, "FX",                   "Mixer" },
{ V_FX, "SEL / U-D",            "Row" },
{ V_FX, "K1 / K2",              "Value" },

/* --- eq --- */
{ V_EQ, "ALG",                  "Band" },
{ V_EQ, "SEL / U-D",            "Row" },
{ V_EQ, "K1 / K2",              "Value" },

/* --- limiter --- */
{ V_LIMIT, "SEL / U-D",         "Row" },
{ V_LIMIT, "K1 / K2",           "Value" },
{ V_LIMIT, "HOME",              "Back" },

/* --- settings --- */
{ V_SETTINGS, "GLO",            "Back" },
{ V_SETTINGS, "SEL",            "Tools" },
{ V_SETTINGS, "K1 / K2",        "Value" },

/* --- groove --- */
{ V_GROOVE, "K3",               "Groove" },
{ V_GROOVE, "K1 / K2",          "Value" },

/* --- scale --- */
{ V_SCALE, "PRESETS",           "Step" },
{ V_SCALE, "OPTION + LEFT/RIGHT","Prev / next" },
{ V_SCALE, "OPTION + UP/DOWN",  "First / last" },
{ V_SCALE, "EDIT + OPTION",     "Reset" },
{ V_SCALE, "K1-K4",             "Fields" },

/* --- chords --- */
{ V_CHORDS, "K1",               "Step" },
{ V_CHORDS, "K2",               "Octave" },
{ V_CHORDS, "REC",              "Clear" },
{ V_CHORDS, "K3",               "Chord" },
{ V_CHORDS, "keys",             "Play" },

/* --- maps --- */
{ V_MAPS, "K1 / K2",            "Value" },
{ V_MAPS, "REC",                "Delete" },
{ V_MAPS, "HOME",               "Back" },

/* --- pool --- */
{ V_INST_POOL, "ENV",           "Instrument" },
{ V_INST_POOL, "SEL",           "Open" },
{ V_INST_POOL, "K1",            "Type" },
{ V_INST_POOL, "EDIT",          "Default" },
};

#define SHORTCUT_DICT_COUNT (sizeof shortcut_dict / sizeof shortcut_dict[0])
const int shortcut_dict_count = SHORTCUT_DICT_COUNT;

/* ---- the popup state ---- */
static uint8_t sc_open;                 /* 1 while the popup covers the screen */
static int sc_view;                     /* the view the popup was opened for */
static int sc_list[64];                 /* indices into shortcut_dict, filtered for this view */
static int sc_count;                    /* how many entries in the list */
static int sc_cursor;                   /* cursor within the list (entry index) */
static int sc_scroll;                   /* index of first entry to show */

/* how many screen rows entry i needs (trigger + wrapped action) */
static int sc_rows_needed(int i)
{
    const shortcut_t *s = &shortcut_dict[sc_list[i]];
    int tlen = (int)strlen(s->trigger);
    int x = tlen < 12 ? 12 : tlen + 2;
    if (x > 30) x = 30;
    int cont_avail = SCREEN_COLS - x;   /* columns for continuation lines */
    int alen = (int)strlen(s->action);
    int rows = 1;
    int pos = 0;
    /* first line: limited space after trigger */
    int first_avail = SCREEN_COLS - x;
    if (alen <= first_avail) {
        return 1;                       /* fits on one line */
    }
    int brk = -1;
    for (int j = 0; j < first_avail; j++) {
        if (s->action[j] == ' ') brk = j;
    }
    if (brk >= 0) {
        pos = brk + 1;                  /* skip the space */
    } else {
        pos = first_avail;
    }
    rows++;
    /* continuation lines: each advances pos */
    while (pos < alen) {
        rows++;
        int remaining = alen - pos;
        int take = remaining < cont_avail ? remaining : cont_avail;
        if (take < remaining) {
            int b2 = -1;
            for (int j = 0; j < take; j++) {
                if (s->action[pos + j] == ' ') b2 = j;
            }
            if (b2 >= 0) take = b2;
        }
        pos += take;
        if (pos < alen && s->action[pos] == ' ') pos++; /* skip space */
    }
    return rows;
}

/* rebuild the list for the current view: global entries first, then view-specific */
static void sc_rebuild(int view)
{
    int n = 0;
    for (int i = 0; i < SHORTCUT_DICT_COUNT && n < 64; i++) {
        const shortcut_t *s = &shortcut_dict[i];
        if (s->view == S_All || s->view == view ||
            (s->view == S_REC_HOLDS && !shortcuts_rec_held_excluded(view)))
            sc_list[n++] = i;
    }
    sc_count = n;
    sc_cursor = 0;
    sc_scroll = 0;
}

/* make sure the cursor entry is visible */
static void sc_clamp(void)
{
    if (sc_cursor < 0) sc_cursor = 0;
    if (sc_cursor >= sc_count) sc_cursor = sc_count - 1;
    int visible_rows = SC_LAST_ROW - SC_FIRST_ROW + 1;
    /* if sc_scroll is past the cursor, move it back to the cursor */
    if (sc_scroll > sc_cursor) { sc_scroll = sc_cursor; return; }
    /* rows from sc_scroll up to (not including) the cursor entry */
    int rows_to_cursor = 0;
    for (int i = sc_scroll; i < sc_cursor; i++) rows_to_cursor += sc_rows_needed(i);
    int cursor_start = SC_FIRST_ROW + rows_to_cursor;
    int cursor_end = cursor_start + sc_rows_needed(sc_cursor) - 1;
    /* if the cursor runs past the bottom, advance sc_scroll until it fits */
    while (cursor_end > SC_FIRST_ROW + visible_rows - 1 && sc_scroll < sc_cursor) {
        rows_to_cursor -= sc_rows_needed(sc_scroll);
        sc_scroll++;
        cursor_start = SC_FIRST_ROW + rows_to_cursor;
        cursor_end = cursor_start + sc_rows_needed(sc_cursor) - 1;
    }
}

void shortcuts_open(void)
{
    if (sc_open) return;
    sc_open = 1;
    sc_view = ui_view();
    sc_rebuild(sc_view);
    sc_clamp();
}

void shortcuts_close(void) { sc_open = 0; }
int shortcuts_is_open(void) { return sc_open; }
int shortcuts_cursor(void) { return sc_cursor; }
int shortcuts_count(void) { return sc_count; }

/* a tiny decimal writer (dec() in ui.c is static) */
static void sc_dec(char *b, int v)
{
    char t[8]; int n = 0, neg = v < 0;
    if (neg) v = -v;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    int i = 0;
    if (neg) b[i++] = '-';
    while (n) b[i++] = t[--n];
    b[i] = 0;
}

/* draw one entry starting at start_row; returns the next free row */
static int sc_draw_entry(int idx, int selected, int start_row)
{
    const shortcut_t *s = &shortcut_dict[idx];
    int c = selected ? C_LCYAN : C_WHITE;
    int tlen = (int)strlen(s->trigger);
    int x = tlen < 12 ? 12 : tlen + 2;
    if (x > 30) x = 30;

    /* g_text takes pixels: the trigger's columns times the cell width (the first version passed the
     * column number as a pixel, so every action was drawn on top of its trigger). */
    int xa = x * CW;
    g_text(0, start_row * CH, &FONT_T, s->trigger, c);

    /* draw the action, wrapping to fit (the notes are one or two words, so this rarely wraps) */
    const char *action = s->action;
    int alen = (int)strlen(action);
    int row = start_row;

    /* first line: limited space after trigger */
    int first_avail = SCREEN_COLS - x;
    if (alen <= first_avail) {
        g_text(xa, row * CH, &FONT_T, action, selected ? C_LGREEN : C_DGREY);
        return start_row + 1;
    }
    int brk = -1;
    for (int j = 0; j < first_avail; j++) {
        if (action[j] == ' ') brk = j;
    }
    int pos;
    if (brk >= 0) {
        char chunk[41];
        memcpy(chunk, action, brk);
        chunk[brk] = 0;
        g_text(xa, row * CH, &FONT_T, chunk, selected ? C_LGREEN : C_DGREY);
        pos = brk + 1;
    } else {
        char chunk[41];
        int n = first_avail < 40 ? first_avail : 40;
        memcpy(chunk, action, n);
        chunk[n] = 0;
        g_text(xa, row * CH, &FONT_T, chunk, selected ? C_LGREEN : C_DGREY);
        pos = first_avail;
    }
    row++;

    /* continuation lines */
    int cont_avail = SCREEN_COLS - x;
    while (pos < alen && row <= SC_LAST_ROW) {
        int remaining = alen - pos;
        int take = remaining < cont_avail ? remaining : cont_avail;
        if (take < remaining) {
            int b2 = -1;
            for (int j = 0; j < take; j++) {
                if (action[pos + j] == ' ') b2 = j;
            }
            if (b2 >= 0) take = b2;
        }
        char chunk[41];
        memcpy(chunk, action + pos, take);
        chunk[take] = 0;
        g_text(xa, row * CH, &FONT_T, chunk, selected ? C_LGREEN : C_DGREY);
        pos += take;
        if (pos < alen && action[pos] == ' ') pos++;
        row++;
    }
    return row;
}

void shortcuts_draw(void)
{
    if (!sc_open) return;
    /* the header: the title and the view's name on the left (the name is at most nine columns,
     * "MIDI MAPS", so nothing can run together), "HOME: BACK" on the right, the position
     * counter under it. No corner hints: they can run into a wrapped line. */
    g_text(0, 0, &FONT_T, "SHORTCUTS: ", C_LCYAN);
    g_text(11 * CW, 0, &FONT_T, ui_view_name(sc_view), C_WHITE);
    g_text(30 * CW, 0, &FONT_T, "HOME: BACK", C_DGREY);
    char n[16];
    sc_dec(n, sc_cursor + 1); strcat(n, "/"); sc_dec(n + strlen(n), sc_count);
    g_text((SCREEN_COLS - (int)strlen(n)) * CW, 1 * CH, &FONT_T, n, C_DGREY);

    /* draw visible entries starting from sc_scroll, each on its own rows (the wrapped ones take more) */
    int row = SC_FIRST_ROW;
    for (int i = sc_scroll; i < sc_count && row <= SC_LAST_ROW; i++) {
        row = sc_draw_entry(i, i == sc_cursor, row);
    }
}

void shortcuts_input(uint32_t pressed, uint32_t released, int pad_up, int pad_down, int note_up, int note_down)
{
    if (!sc_open) return;
    int up = pad_up || note_up;
    int down = pad_down || note_down;
    if (up) {
        if (sc_cursor > 0) { sc_cursor--; sc_clamp(); }
    }
    if (down) {
        if (sc_cursor + 1 < sc_count) { sc_cursor++; sc_clamp(); }
    }
    (void)pressed; (void)released;
}
