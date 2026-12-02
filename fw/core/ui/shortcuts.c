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
#define SCREEN_ROWS 20
#define SC_FIRST_ROW 2      /* first shortcut row (below the header) */
#define SC_LAST_ROW 19      /* last shortcut row */

/* ---- the dictionary: one entry per (view, trigger) pair ---- */
#define S_All -1

const shortcut_t shortcut_dict[] = {
/* --- global (every view) --- */
{ S_All, "PLAY",                "Play / stop what the view shows" },
{ S_All, "SEL + PLAY",          "Song from the song cursor's row; if playing, queue it to take over at the next phrase end" },
{ S_All, "OPTION + PLAY",       "Solo the cursor's track (momentary, while held)" },
{ S_All, "REC + PLAY",          "LIVE REC on / off: keys write where the phrase plays, not at the cursor" },
{ S_All, "SEL + REC",           "Mute the cursor's track" },
{ S_All, "SEL + HOME",          "Solo the cursor's track" },
{ S_All, "OPTION + REC",        "Undo" },
{ S_All, "OPTION + SEL",        "Redo" },
{ S_All, "OPTION (tap)",        "FX command help" },
{ S_All, "OCT- / OCT+",         "Octave down / up" },
{ S_All, "OCT- + OCT+",         "Switch keys mode: pad / notes / KEYS: CHORD" },
{ S_All, "last black key (F#6)","Switch keys mode: pad / notes / KEYS: CHORD" },
{ S_All, "K1-K4",               "On settings pages: the field at the cursor and the next three down; SEL held: bigger steps" },
{ S_All, "PRESETS",             "Step the track (1-8); on INST./MODS/pool: step the instrument" },
{ S_All, "pad arrows",          "Move the cursor (held: repeat)" },
{ S_All, "SHIFT + arrows (pad)","View navigation: the M8's map" },
{ S_All, "EDIT tap (pad)",      "As SEL (twice: as SEL twice)" },
{ S_All, "EDIT + arrows (pad)", "The value: left/right 1, up/down 16" },
{ S_All, "OPTION + up/down (pad)","The data's stack: phrase -> chain -> song row, and back" },
{ S_All, "OPTION + EDIT (pad)", "Cut the value under the cursor" },
{ S_All, "SHIFT + EDIT (pad)",  "Paste at the cursor" },
{ S_All, "SHIFT + OPTION (pad)","Selection mode: arrows widen; again: columns, then all; HOME leaves it" },
{ S_All, "OPTION in selection  ","Copy the selection" },
{ S_All, "OPTION + PLAY (pad)  ","Solo the cursor's track (momentary)" },
{ S_All, "PLAY (pad) / SHIFT+PLAY","As PLAY; SHIFT + PLAY or EDIT + PLAY: the song from here" },

/* --- song --- */
{ V_SONG, "SEQ",                "Open the SONG view" },
{ V_SONG, "ARP",                "Open the CHAIN view" },
{ V_SONG, "EDIT",               "Open the PHRASE view (make chain + phrase on an empty cell)" },
{ V_SONG, "SEL",                "Insert the last value; on an empty cell: a new chain" },
{ V_SONG, "SEL SEL",            "The last chain (reuse, not new)" },
{ V_SONG, "REC",                "Clear the value (empty note -> OFF)" },
{ V_SONG, "K1 / K2",            "Value at the cursor, small / big steps" },
{ V_SONG, "K3 / K4",            "Previous / next chain; tempo" },

/* --- chain --- */
{ V_CHAIN, "SEQ",               "Open the SONG view" },
{ V_CHAIN, "ARP",               "Open the CHAIN view" },
{ V_CHAIN, "EDIT",              "Open the PHRASE view" },
{ V_CHAIN, "SEL",               "Insert the last value; on an empty cell: a new phrase" },
{ V_CHAIN, "SEL SEL",           "The last phrase (reuse, not new)" },
{ V_CHAIN, "REC",               "Clear the value" },
{ V_CHAIN, "K3",                "Next chain" },
{ V_CHAIN, "K4",                "Tempo" },

/* --- phrase --- */
{ V_PHRASE, "EDIT",             "Open the GROOVE view" },
{ V_PHRASE, "SEL",              "Insert the last value; on an empty cell: a new phrase" },
{ V_PHRASE, "SEL SEL",          "The last phrase (reuse, not new)" },
{ V_PHRASE, "REC",              "Clear the value (empty note -> OFF)" },
{ V_PHRASE, "REC held",         "Recording on / off (keys write into the phrase)" },
{ V_PHRASE, "keys",             "Play the instrument; in PHRASE view, write a note on the cursor's row and move down" },
{ V_PHRASE, "last white key (G-6)","Rest: clear the step and move on" },
{ V_PHRASE, "K1 / K2",          "Value at the cursor, small / big steps" },
{ V_PHRASE, "K3 / K4",          "Previous / next phrase; tempo" },

/* --- table --- */
{ V_TABLE, "FX",                "Open the MIXER view" },
{ V_TABLE, "SEL",               "Insert the last value" },
{ V_TABLE, "REC",               "Clear the value" },
{ V_TABLE, "OPTION on FX col",  "FX command help" },

/* --- instrument --- */
{ V_INST, "ENV",                "Open the INST. POOL view" },
{ V_INST, "SEL",                "Insert the last value; SEL SEL: a new instrument" },
{ V_INST, "REC",                "Default (reset the instrument)" },
{ V_INST, "K1-K4",              "The four settings at the cursor" },
{ V_INST, "PRESETS / OPT+L/R",  "Step the instrument" },

/* --- mods --- */
{ V_MODS, "LFO",                "Open the MODS view" },
{ V_MODS, "K1-K4",              "The four settings at the cursor" },
{ V_MODS, "PRESETS / OPT+L/R",  "Step the instrument" },

/* --- project --- */
{ V_PROJECT, "FX",              "Open the MIXER view" },
{ V_PROJECT, "GLO",             "Open the SYSTEM SETTINGS view (second press returns)" },
{ V_PROJECT, "SEL",             "Insert the last value" },
{ V_PROJECT, "K4",              "Tempo" },
{ V_PROJECT, "SAVE",            "Save the project" },
{ V_PROJECT, "SEL on SCALE",    "Open the SCALE view" },

/* --- mixer --- */
{ V_MIXER, "FX",                "Open the FX (effects' setup) view" },
{ V_MIXER, "SEL + REC",         "Mute the track under the cursor" },
{ V_MIXER, "SEL + HOME",        "Solo the track under the cursor" },
{ V_MIXER, "SEL",               "Open the LIMITER page" },
{ V_MIXER, "PLAY",              "Play the song" },

/* --- fx --- */
{ V_FX, "FX",                   "Return to the MIXER view" },
{ V_FX, "SEL / U-D",            "Row: move between the three sends" },
{ V_FX, "K1 / K2",              "Value: small / big steps" },

/* --- eq --- */
{ V_EQ, "ALG",                  "Band: move between EQ bands" },
{ V_EQ, "SEL / U-D",            "Row" },
{ V_EQ, "K1 / K2",              "Value: small / big steps" },

/* --- limiter --- */
{ V_LIMIT, "SEL / U-D",         "Row" },
{ V_LIMIT, "K1 / K2",           "Value: small / big steps" },
{ V_LIMIT, "HOME",              "Back" },

/* --- settings --- */
{ V_SETTINGS, "GLO",            "Return to PROJECT" },
{ V_SETTINGS, "SEL",            "Tools" },
{ V_SETTINGS, "K1 / K2",        "Change the setting at the cursor" },

/* --- groove --- */
{ V_GROOVE, "K3",               "Groove" },
{ V_GROOVE, "K1 / K2",          "Value at the cursor" },

/* --- scale --- */
{ V_SCALE, "PRESETS",           "Step the sixteen scales" },
{ V_SCALE, "OPTION + LEFT/RIGHT","Previous / next scale (wrapping)" },
{ V_SCALE, "OPTION + UP/DOWN",  "First / last scale" },
{ V_SCALE, "EDIT + OPTION",     "Reset the slot to its factory scale" },
{ V_SCALE, "K1-K4",             "The field at the cursor and the next three down" },

/* --- chords --- */
{ V_CHORDS, "K1",               "Step" },
{ V_CHORDS, "K2",               "7 (octave)" },
{ V_CHORDS, "REC",              "Clear" },
{ V_CHORDS, "K3",               "Chord" },
{ V_CHORDS, "keys",             "Play the chord shown (KEYS: CHORD)" },

/* --- maps --- */
{ V_MAPS, "K1 / K2",            "Value: small / big steps" },
{ V_MAPS, "REC",                "Delete the mapping" },
{ V_MAPS, "HOME",               "Back" },

/* --- pool --- */
{ V_INST_POOL, "ENV",           "Open the INST. POOL view" },
{ V_INST_POOL, "SEL",           "Open the highlighted instrument" },
{ V_INST_POOL, "K1",            "Type (pick the engine)" },
{ V_INST_POOL, "EDIT",          "For new notes (set as the track's default instrument)" },
};

#define SHORTCUT_DICT_COUNT (sizeof shortcut_dict / sizeof shortcut_dict[0])
const int shortcut_dict_count = SHORTCUT_DICT_COUNT;

/* ---- the popup state ---- */
static uint8_t sc_open;                 /* 1 while the popup covers the screen */
static int sc_view;                     /* the view the popup was opened for */
static int sc_list[64];                 /* indices into shortcut_dict, filtered for this view */
static int sc_count;                    /* how many entries in the list */
static int sc_cursor;                   /* cursor within the list (entry index) */
static int sc_scroll;                   /* top entry shown */
static int sc_row_of[64];               /* starting screen row for each entry */
static int sc_total_rows;               /* total screen rows used by all entries */

/* how many screen rows entry i needs (trigger + wrapped action) */
static int sc_rows_needed(int i)
{
    const shortcut_t *s = &shortcut_dict[sc_list[i]];
    int tlen = (int)strlen(s->trigger);
    int x = tlen < 12 ? 12 : tlen + 2;
    if (x > 30) x = 30;
    int avail = SCREEN_COLS - x;        /* columns available for action on first line */
    int alen = (int)strlen(s->action);
    int rows = 1;
    int remaining = alen;
    int pos = 0;
    /* first line */
    if (remaining > avail) {
        /* find last space within avail */
        int brk = -1;
        for (int j = 0; j < avail; j++) {
            if (s->action[j] == ' ') brk = j;
        }
        if (brk >= 0) {
            pos = brk + 1;              /* skip the space */
            remaining = alen - pos;
        } else {
            pos = avail;
            remaining = alen - avail;
        }
        rows++;
    }
    /* subsequent lines: full width minus the action column */
    int cont_avail = SCREEN_COLS - x;
    while (remaining > 0) {
        rows++;
        if (remaining > cont_avail) {
            /* find last space within cont_avail starting at pos */
            int brk = -1;
            for (int j = 0; j < cont_avail && pos + j < alen; j++) {
                if (s->action[pos + j] == ' ') brk = j;
            }
            if (brk >= 0) {
                pos += brk + 1;
            } else {
                pos += cont_avail;
            }
        }
        remaining = alen - pos;
        if (remaining <= 0) break;
    }
    return rows;
}

/* rebuild the list for the current view: global entries first, then view-specific */
static void sc_rebuild(int view)
{
    int n = 0;
    for (int i = 0; i < SHORTCUT_DICT_COUNT && n < 64; i++)
        if (shortcut_dict[i].view == S_All) sc_list[n++] = i;
    for (int i = 0; i < SHORTCUT_DICT_COUNT && n < 64; i++)
        if (shortcut_dict[i].view == view) sc_list[n++] = i;
    sc_count = n;
    sc_cursor = 0;
    sc_scroll = 0;

    /* compute starting screen row for each entry */
    int row = SC_FIRST_ROW;
    for (int i = 0; i < sc_count; i++) {
        sc_row_of[i] = row;
        row += sc_rows_needed(i);
    }
    sc_total_rows = row;
}

/* clamp cursor into view and adjust scroll */
static void sc_clamp(void)
{
    if (sc_cursor < 0) sc_cursor = 0;
    if (sc_cursor >= sc_count) sc_cursor = sc_count - 1;
    /* make sure the cursor's entry is visible */
    int cur_row = sc_row_of[sc_cursor];
    int cur_rows = sc_rows_needed(sc_cursor);
    int last_row = cur_row + cur_rows - 1;
    int visible_rows = SC_LAST_ROW - SC_FIRST_ROW + 1;
    if (cur_row < SC_FIRST_ROW + sc_scroll) {
        sc_scroll = cur_row - SC_FIRST_ROW;
    } else if (last_row > SC_FIRST_ROW + sc_scroll + visible_rows - 1) {
        sc_scroll = last_row - SC_FIRST_ROW - visible_rows + 1;
    }
    if (sc_scroll < 0) sc_scroll = 0;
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

/* draw one entry, starting at its precomputed row; returns the next free row */
static int sc_draw_entry(int idx, int selected)
{
    const shortcut_t *s = &shortcut_dict[idx];
    int start_row = sc_row_of[idx];
    int c = selected ? C_LCYAN : C_WHITE;
    int tlen = (int)strlen(s->trigger);
    int x = tlen < 12 ? 12 : tlen + 2;
    if (x > 30) x = 30;

    g_text(0, start_row * CH, &FONT_T, s->trigger, c);

    /* draw the action, wrapping to fit */
    const char *action = s->action;
    int alen = (int)strlen(action);
    int row = start_row;
    int col = x;
    int pos = 0;

    /* first line: limited space after trigger */
    int avail = SCREEN_COLS - x;
    if (alen <= avail) {
        g_text(col, row * CH, &FONT_T, action, selected ? C_LGREEN : C_DGREY);
        return start_row + 1;
    }
    /* find break point */
    int brk = -1;
    for (int j = 0; j < avail; j++) {
        if (action[j] == ' ') brk = j;
    }
    if (brk >= 0) {
        char chunk[41];
        memcpy(chunk, action, brk);
        chunk[brk] = 0;
        g_text(col, row * CH, &FONT_T, chunk, selected ? C_LGREEN : C_DGREY);
        pos = brk + 1;
    } else {
        char chunk[41];
        int n = avail < 40 ? avail : 40;
        memcpy(chunk, action, n);
        chunk[n] = 0;
        g_text(col, row * CH, &FONT_T, chunk, selected ? C_LGREEN : C_DGREY);
        pos = avail;
    }
    row++;

    /* continuation lines */
    int cont_avail = SCREEN_COLS - x;
    while (pos < alen && row <= SC_LAST_ROW) {
        int remaining = alen - pos;
        int take = remaining < cont_avail ? remaining : cont_avail;
        /* try to break at a space */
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
        g_text(x, row * CH, &FONT_T, chunk, selected ? C_LGREEN : C_DGREY);
        pos += take;
        if (pos < alen && action[pos] == ' ') pos++; /* skip space */
        row++;
    }
    return row;
}

void shortcuts_draw(void)
{
    if (!sc_open) return;
    g_text(0, 0, &FONT_T, "SHORTCUTS:  HOME: BACK", C_LCYAN);
    g_text(20 * CW, 0, &FONT_T, ui_view_name(sc_view), C_WHITE);
    char n[16];
    sc_dec(n, sc_cursor + 1); strcat(n, "/"); sc_dec(n + strlen(n), sc_count);
    g_text(32 * CW - (int)strlen(n) * CW, 1 * CH, &FONT_T, n, C_DGREY);

    /* draw visible entries */
    int visible_rows = SC_LAST_ROW - SC_FIRST_ROW + 1;
    int row = SC_FIRST_ROW + sc_scroll;
    int drawn = 0;
    for (int i = 0; i < sc_count && row <= SC_LAST_ROW; i++) {
        if (sc_row_of[i] < SC_FIRST_ROW + sc_scroll) continue;
        int next_row = sc_draw_entry(i, i == sc_cursor);
        drawn++;
        row = next_row;
    }
    /* scroll hints */
    if (sc_scroll > 0) g_text(38 * CW, 2 * CH, &FONT_T, "^", C_DGREY);
    if (sc_total_rows > SC_FIRST_ROW + visible_rows) g_text(38 * CW, SC_LAST_ROW * CH, &FONT_T, "v", C_DGREY);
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
