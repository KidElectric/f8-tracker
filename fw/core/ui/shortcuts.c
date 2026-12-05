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
#define SC_DIAG_ROWS 5    /* the pad's diagram above the first entry: shown only while the list is at its top */
#define SC_LAST_ROW 19      /* last shortcut row */

/* ---- the dictionary: one entry per (view, trigger) pair (transcribed from shortcuts.json) ---- */
const shortcut_t shortcut_dict[] = {
/* Every note is a few words: the screen is 240 px, a long note would wrap and the list would drown in
 * line breaks (the test holds each entry to one line). The full description lives in shortcuts.json.
 * Checked against ui.c's handlers 2026-12-03: tap(), knob(), ui_poll()'s chords, pad_act(), pad_arrow(), key(). */

/* --- global (every view) --- */
{ S_All, "PLAY",                "Play / stop" },
{ S_All, "SEL + PLAY",          "Song from cursor row" },
{ S_All, "OPTION + PLAY",       "Solo (held: momentary)" },
{ S_All, "SEL + REC",           "Mute track" },
{ S_All, "OPTION + REC",        "Undo" },
{ S_All, "OPTION + SEL",        "Redo" },
{ S_All, "SAVE",                "Save list" },
{ S_All, "SAVE held",           "Load list" },
{ S_All, "HOME",                "To SONG (or back)" },
{ S_All, "OCT- / OCT+",         "Octave" },
{ S_All, "OCT- + OCT+",         "Keys: pad/notes/chord" },
{ S_All, "last black key (F#6)","Keys mode" },
{ S_All, "PRESETS",             "Track" },
{ S_All, "SEL + a knob",        "Bigger step" },
{ S_All, "pad arrows",          "Move (held: repeat)" },
{ S_All, "SHIFT + arrows (pad)","Views (map)" },
{ S_All, "EDIT tap (pad)",      "As SEL" },
{ S_All, "EDIT held (pad)",     "As SEL held" },
{ S_All, "EDIT + arrows (pad)", "Value 1 / 16" },
{ S_All, "OPTION + up/down (pad)","Data stack" },
{ S_All, "OPTION, then SHIFT (pad)","Mute track" },
{ S_All, "OPTION + PLAY (pad)", "Solo" },
{ S_All, "OPT+SHIFT+PLAY (pad)","All tracks on" },
{ S_All, "SHIFT/EDIT+PLAY (pad)","Song from row" },

/* --- opening this list itself (kept together) --- */
{ S_All, "SEL + HOME",          "This list" },
{ S_All, "SHIFT + HOME (pad)",  "This list" },
{ S_All, "HOME held 0.5 s",     "This list" },
{ S_All, "arrows",              "Scroll" },
{ S_All, "any button",          "Close" },

/* --- song --- */
{ V_SONG, "ARP",                "Chain" },
{ V_SONG, "EDIT",               "Phrase (made if none)" },
{ V_SONG, "SEL (empty cell)",   "New chain" },
{ V_SONG, "SEL SEL",            "Last chain instead" },
{ V_SONG, "SEL held",           "Clone chain" },
{ V_SONG, "REC",                "Clear" },
{ V_SONG, "REC held",           "Delete chain" },
{ V_SONG, "K1 / K2",            "Value / big step" },
{ V_SONG, "K3",                 "Track" },
{ V_SONG, "K4",                 "Tempo" },
{ V_SONG, "SHIFT + OPTION (pad)","Select" },
{ V_SONG, "OPTION (selecting)", "Copy" },
{ V_SONG, "HOME (selecting)",   "Leave select" },
{ V_SONG, "OPTION + EDIT (pad)","Cut" },
{ V_SONG, "SHIFT + EDIT (pad)", "Paste" },
{ V_SONG, "OPT+SHIFT, EDIT (pad)","Clone chain" },

/* --- chain --- */
{ V_CHAIN, "SEQ",               "Song" },
{ V_CHAIN, "EDIT",              "Phrase (made if none)" },
{ V_CHAIN, "SEL (empty row)",   "New phrase" },
{ V_CHAIN, "SEL SEL",           "Last phrase instead" },
{ V_CHAIN, "SEL held",          "Clone phrase" },
{ V_CHAIN, "REC",               "Clear" },
{ V_CHAIN, "REC held",          "Delete phrase" },
{ V_CHAIN, "K1 / K2",           "Value / big step" },
{ V_CHAIN, "K3",                "Prev / next chain" },
{ V_CHAIN, "K4",                "Tempo" },
{ V_CHAIN, "SHIFT + OPTION (pad)","Select" },
{ V_CHAIN, "OPTION (selecting)","Copy" },
{ V_CHAIN, "HOME (selecting)",  "Leave select" },
{ V_CHAIN, "OPTION + EDIT (pad)","Cut" },
{ V_CHAIN, "SHIFT + EDIT (pad)","Paste" },
{ V_CHAIN, "OPT+SHIFT, EDIT (pad)","Clone phrase" },

/* --- phrase --- */
{ V_PHRASE, "EDIT",             "Groove" },
{ V_PHRASE, "SEL (empty cell)", "Last value" },
{ V_PHRASE, "SEL (filled cell)","Hear the row" },
{ V_PHRASE, "SEL SEL (I col)",  "New instrument" },
{ V_PHRASE, "SEL SEL (TBL value)","New table" },
{ V_PHRASE, "REC",              "Clear (empty: OFF)" },
{ V_PHRASE, "REC held",         "Rec on / off" },
{ V_PHRASE, "SEL/SHIFT + F#6",  "Rec on / off" },
{ V_PHRASE, "keys",             "Write note, go down" },
{ V_PHRASE, "last white key (G-6)","Rest" },
{ V_PHRASE, "K1 / K2",          "Value / big step" },
{ V_PHRASE, "K3",               "Prev / next phrase" },
{ V_PHRASE, "K4",               "Tempo" },
{ V_PHRASE, "OPTION (FX col)",  "FX help" },
{ V_PHRASE, "SHIFT+up/dn (pad, FX)","FX help" },
{ V_PHRASE, "EDIT+down (pad, I 00)","Inst. pool" },
{ V_PHRASE, "SHIFT + OPTION (pad)","Select" },
{ V_PHRASE, "OPTION (selecting)","Copy" },
{ V_PHRASE, "HOME (selecting)", "Leave select" },
{ V_PHRASE, "EDIT+up/dn (selecting)","Move rows" },
{ V_PHRASE, "K1 (selecting)",   "Move rows" },
{ V_PHRASE, "OPTION + EDIT (pad)","Cut" },
{ V_PHRASE, "SHIFT + EDIT (pad)","Paste" },

/* --- table --- */
{ V_TABLE, "FX",                "Mixer" },
{ V_TABLE, "SEL (empty cell)",  "Last value" },
{ V_TABLE, "REC",               "Clear" },
{ V_TABLE, "REC held",          "Clear the table" },
{ V_TABLE, "K1 / K2",           "Value / big step" },
{ V_TABLE, "K3",                "Table" },
{ V_TABLE, "K4",                "Tempo" },
{ V_TABLE, "OPTION (FX col)",   "FX help" },
{ V_TABLE, "SHIFT + OPTION (pad)","Select" },
{ V_TABLE, "OPTION (selecting)","Copy" },
{ V_TABLE, "HOME (selecting)",  "Leave select" },
{ V_TABLE, "OPTION + EDIT (pad)","Cut" },
{ V_TABLE, "SHIFT + EDIT (pad)","Paste" },

/* --- instrument --- */
{ V_INST, "ENV",                "Pool" },
{ V_INST, "K1-K4",              "Field + next 3" },
{ V_INST, "REC",                "Field to default" },
{ V_INST, "SEL on NAME",        "Next letter" },
{ V_INST, "SEL on KIT",         "Make a kit" },
{ V_INST, "SEL on CHORD",       "Chords page" },
{ V_INST, "PRESETS",            "Instrument" },
{ V_INST, "OPTION+arrows (pad)","Inst 1 / 16" },
{ V_INST, "SEL + SAVE",         "Inst. library" },
{ V_INST, "SEL + SAVE held",    "Load an instrument" },

/* --- mods --- */
{ V_MODS, "K1-K4",              "Field + next 3" },
{ V_MODS, "REC",                "Field to default" },
{ V_MODS, "PRESETS",            "Instrument" },
{ V_MODS, "OPTION+arrows (pad)","Inst 1 / 16" },
{ V_MODS, "SEL + SAVE",         "Inst. library" },
{ V_MODS, "SEL + SAVE held",    "Load an instrument" },

/* --- pool --- */
{ V_INST_POOL, "SEL / ENV",     "Open instrument" },
{ V_INST_POOL, "EDIT",          "Use for new notes" },
{ V_INST_POOL, "K1 / K2",       "Type" },
{ V_INST_POOL, "PRESETS",       "Instrument" },
{ V_INST_POOL, "OPTION+up/dn (pad)","Step 8" },
{ V_INST_POOL, "OPTION+L/R (pad)","First / last" },
{ V_INST_POOL, "keys",          "Hear it" },

/* --- project --- */
{ V_PROJECT, "FX",              "Mixer" },
{ V_PROJECT, "GLO",             "System settings" },
{ V_PROJECT, "K1-K4",           "Field + next 3" },
{ V_PROJECT, "REC",             "Field to default" },
{ V_PROJECT, "SEL on NEW",      "New song (no ask)" },
{ V_PROJECT, "SEL on SCALE",    "Scale page" },
{ V_PROJECT, "SEL on CHORDS",   "Chords page" },
{ V_PROJECT, "SEL on CPU TEST", "Run it" },

/* --- midi --- */
{ V_MIDI, "K1-K4",              "Field + next 3" },
{ V_MIDI, "REC",                "Field to default" },
{ V_MIDI, "SEL on MAPPINGS",    "Mappings page" },

/* --- mixer --- */
{ V_MIXER, "FX",                "Effects page" },
{ V_MIXER, "K1-K4",             "Cell + next 3" },
{ V_MIXER, "SEL (MIX-OTT row)", "Limiter" },
{ V_MIXER, "SEL + REC",         "Mute cursor's track" },
{ V_MIXER, "PLAY",              "Song" },

/* --- fx --- */
{ V_FX, "ALG",                  "Send" },
{ V_FX, "SELECT / up-down",     "Row" },
{ V_FX, "K1-K4",                "Field + next 3" },
{ V_FX, "FX",                   "Table" },

/* --- eq --- */
{ V_EQ, "ALG",                  "Band" },
{ V_EQ, "SELECT / up-down",     "Row" },
{ V_EQ, "K1-K4",                "Field + next 3" },

/* --- limiter --- */
{ V_LIMIT, "SELECT / up-down",  "Row" },
{ V_LIMIT, "K1-K4",             "Field + next 3" },
{ V_LIMIT, "HOME",              "Mixer" },

/* --- settings --- */
{ V_SETTINGS, "GLO / HOME",     "Project" },
{ V_SETTINGS, "K1-K4",          "Field + next 3" },
{ V_SETTINGS, "REC",            "Field to default" },
{ V_SETTINGS, "SEL on ERASE",   "Erase page" },
{ V_SETTINGS, "SEL on ABOUT",   "About page" },

/* --- groove --- */
{ V_GROOVE, "EDIT",             "Phrase" },
{ V_GROOVE, "K1 / K2",          "Value / big step" },
{ V_GROOVE, "K3",               "Groove" },
{ V_GROOVE, "REC",              "Clear (groove ends)" },
{ V_GROOVE, "REC held",         "Straight 06 06" },

/* --- scale --- */
{ V_SCALE, "PRESETS",           "Scale" },
{ V_SCALE, "SEL + PRESETS",     "First / last" },
{ V_SCALE, "OPTION+L/R (pad)",  "Prev / next (wraps)" },
{ V_SCALE, "OPTION+up/dn (pad)","First / last" },
{ V_SCALE, "OPTION, then EDIT (pad)","Reset" },
{ V_SCALE, "K1-K4",             "Field + next 3" },
{ V_SCALE, "HOME",              "Project" },

/* --- chords --- */
{ V_CHORDS, "K1",               "Step 1" },
{ V_CHORDS, "K2",               "Step 7 (octave)" },
{ V_CHORDS, "K3",               "Chord" },
{ V_CHORDS, "REC",              "Clear" },
{ V_CHORDS, "REC held",         "Factory chord" },
{ V_CHORDS, "keys",             "Play the chord" },
{ V_CHORDS, "HOME",             "Back" },

/* --- maps --- */
{ V_MAPS, "K1 / K2",            "Value / big step" },
{ V_MAPS, "REC",                "Delete mapping" },
{ V_MAPS, "HOME",               "MIDI page" },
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

/* the clipboard's entries, which lead the list on the views that have them (select, copy, cut, paste, in that
 * order): the gestures people look for first, otherwise 40 rows down under the globals */
static const char *const SC_CLIP[] = { "Select", "Copy", "Cut", "Paste" };
static int sc_clip_rank(const shortcut_t *s)
{
    if (s->view == S_All) return -1;
    for (int k = 0; k < 4; k++) if (!strcmp(s->action, SC_CLIP[k])) return k;
    return -1;
}

/* the two things a player must find first on any page, ahead of everything: the navigation (SHIFT + the pad's
 * arrows: the views' map) and the way the keys switch between pad, notes and chord */
static const char *const SC_LEAD[] = { "SHIFT + arrows (pad)", "OCT- + OCT+", "last black key (F#6)" };
static int sc_is_lead(const shortcut_t *s)
{
    if (s->view != S_All) return 0;
    for (int k = 0; k < 3; k++) if (!strcmp(s->trigger, SC_LEAD[k])) return 1;
    return 0;
}

/* rebuild the list for the current view: the navigation and the keys' mode first, then the clipboard's
 * entries, then the global entries, then the view-specific ones */
static void sc_rebuild(int view)
{
    int n = 0;
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < SHORTCUT_DICT_COUNT && n < 64; i++) {
            const shortcut_t *s = &shortcut_dict[i];
            if (s->view == S_All && !strcmp(s->trigger, SC_LEAD[k])) sc_list[n++] = i;
        }
    for (int k = 0; k < 4; k++)
        for (int i = 0; i < SHORTCUT_DICT_COUNT && n < 64; i++) {
            const shortcut_t *s = &shortcut_dict[i];
            if (s->view == view && sc_clip_rank(s) == k && !sc_is_lead(s)) sc_list[n++] = i;
        }
    for (int i = 0; i < SHORTCUT_DICT_COUNT && n < 64; i++) {
        const shortcut_t *s = &shortcut_dict[i];
        if ((s->view == S_All || s->view == view) && sc_clip_rank(s) < 0 && !sc_is_lead(s))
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
    int base = SC_FIRST_ROW + (sc_scroll == 0 ? SC_DIAG_ROWS : 0);   /* (the diagram pushes the list down) */
    int cursor_start = base + rows_to_cursor;
    int cursor_end = cursor_start + sc_rows_needed(sc_cursor) - 1;
    /* if the cursor runs past the bottom, advance sc_scroll until it fits */
    while (cursor_end > SC_FIRST_ROW + visible_rows - 1 && sc_scroll < sc_cursor) {
        rows_to_cursor -= sc_rows_needed(sc_scroll);
        sc_scroll++;
        cursor_start = SC_FIRST_ROW + rows_to_cursor;   /* (scrolled: the diagram is gone) */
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
/* the list's entry i: the dictionary's, through the view's filter (i is a place in the list, not in the
 * dictionary -- drawing shortcut_dict[i] showed SONG's and CHAIN's entries below the globals in every view) */
const shortcut_t *shortcuts_entry(int i)
{
    return i >= 0 && i < sc_count ? &shortcut_dict[sc_list[i]] : 0;
}
static int sc_draw_entry(int idx, int selected, int start_row)
{
    const shortcut_t *s = shortcuts_entry(idx);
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
        g_text(xa, row * CH, &FONT_T, action, selected ? C_LGREEN : C_WHITE);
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
        g_text(xa, row * CH, &FONT_T, chunk, selected ? C_LGREEN : C_WHITE);
        pos = brk + 1;
    } else {
        char chunk[41];
        int n = first_avail < 40 ? first_avail : 40;
        memcpy(chunk, action, n);
        chunk[n] = 0;
        g_text(xa, row * CH, &FONT_T, chunk, selected ? C_LGREEN : C_WHITE);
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
        g_text(xa, row * CH, &FONT_T, chunk, selected ? C_LGREEN : C_WHITE);
        pos += take;
        if (pos < alen && action[pos] == ' ') pos++;
        row++;
    }
    return row;
}

/* the pad's diagram, the M8's layout: the arrows on the left, the four held keys on the right -- OPTION over
 * SHIFT and EDIT over PLAY -- the names every "(pad)" trigger below refers to. SC_DIAG_ROWS rows from `row` */
static uint16_t sc_pad_mask;             /* the pad's keys held now (PAD_* bits): lit green in the diagram */
void shortcuts_pad_held(uint16_t mask) { sc_pad_mask = mask; }
static void sc_pad_label(int x, int row, const char *t, int bit)   /* yellow; green while that key is held */
{
    g_text(x * CW, row * CH, &FONT_T, t, (sc_pad_mask >> bit & 1) ? C_LGREEN : C_YELLOW);
}
static void sc_draw_pad(int row)
{
    g_text(0, row * CH, &FONT_T, "THE PAD (M8 LAYOUT):", C_LCYAN);
    sc_pad_label(8, row + 1, "UP", 0);
    sc_pad_label(2, row + 2, "LEFT", 2);
    sc_pad_label(11, row + 2, "RIGHT", 3);
    sc_pad_label(7, row + 3, "DOWN", 1);
    /* the keys, two rows of three: OPTION EDIT KEYMODE over SHIFT PLAY REST (KEYMODE the keyboard switch, the
     * last black key; REST the last white key, a step cleared in PHRASE) */
    sc_pad_label(18, row + 1, "OPTION", 6);
    sc_pad_label(26, row + 1, "EDIT", 4);
    sc_pad_label(32, row + 1, "KEYMODE", 8);
    sc_pad_label(18, row + 2, "SHIFT", 5);
    sc_pad_label(26, row + 2, "PLAY", 7);
    sc_pad_label(32, row + 2, "REST", 9);
}

void shortcuts_draw(void)
{
    if (!sc_open) return;
    /* the header: the title and the view's name on the left (the name is at most nine columns,
     * "MIDI MAPS", so nothing can run together), "HOME: BACK" on the right, the position
     * counter under it. No corner hints: they can run into a wrapped line. */
    g_text(0, 0, &FONT_T, "SHORTCUTS: ", C_LCYAN);
    g_text(11 * CW, 0, &FONT_T, ui_view_name(sc_view), C_WHITE);
    g_text(30 * CW, 0, &FONT_T, "HOME: BACK", C_WHITE);
    char n[16];
    sc_dec(n, sc_cursor + 1); strcat(n, "/"); sc_dec(n + strlen(n), sc_count);
    g_text((SCREEN_COLS - (int)strlen(n)) * CW, 1 * CH, &FONT_T, n, C_WHITE);

    /* draw visible entries starting from sc_scroll, each on its own rows (the wrapped ones take more) */
    int row = SC_FIRST_ROW;
    if (sc_scroll == 0) { sc_draw_pad(row); row += SC_DIAG_ROWS; }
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
