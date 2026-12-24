/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The screens (ui.c): the views SONG, CHAIN, PHRASE, TABLE, INSTRUMENT, MODS and PROJECT on a 40 x 20 grid of
 * 6 x 12 characters, the FM-1's controls mapped onto the M8's grammar. */
#ifndef F8_UI_H
#define F8_UI_H
#include <stdint.h>

enum { V_SONG, V_CHAIN, V_PHRASE, V_TABLE, V_INST, V_MODS, V_INST_POOL, V_PROJECT, V_MIXER, V_MIDI, V_FX, V_EQ, V_SETTINGS, V_GROOVE, V_SCALE, V_CHORDS, V_LIMIT, V_MAPS, V_THEME, V_COUNT };

#define SPLASH_MS 2900                 /* the splash at power-on, unless something is pressed first */
void ui_init(void);
void ui_poll(void);                     /* a pass of the main loop: input, the screen, the LEDs */
uint32_t ui_unsaved(void);              /* changes since the last save */
int ui_minimap_ok(void);                /* (the tests) the mini-map's places against the views' moves */
int ui_view(void);                      /* (the tests) the view shown: 0 SONG, 1 CHAIN, 2 PHRASE, ... */
const char *ui_view_name(int v);          /* (the tests) the view's name: SONG, CHAIN, PHRASE, ... */
int ui_theme(void);                     /* (the tests) the theme in force (g_theme's: the settings' THEME) */
int ui_perf_on(void);                  /* PERFORMANCE mode is on (the shortcuts list leads with its keys) */
int ui_keys_mode(void);                 /* (the tests) the keys' mode: 0 the M8 pad, 1 notes, 2 KEYS: CHORD */
int ui_octave(void);                     /* (the tests) the octave the keys play at (the settings' KEYS OCT) */
int ui_fx_help_rows(int type);          /* (the tests) the rows the FX command help needs for an instrument */
void ui_cpu_test(int which);            /* (the tests) PROJECT's CPU TEST number which loaded and playing (1 ..) */
int ui_fx_help_open(void);              /* (the tests) 1 while that help covers the page */
int ui_fx_help_cmd(void);               /* (the tests) the command it highlights, -1 with no popup or no list */
void ui_factory_reset(void);            /* ERASE DATA's work: everything saved erased, the settings factory, a new song */
void ui_welcome(void);                  /* nothing saved (a new FM-1): SONG, with where the help is over its empty grid */
int ui_welcome_shown(void);             /* (the tests) it is on the screen now */
void ui_say(const char *s);             /* the toast (app.c's MIDI poll says CLOCK LOST, and the like) */
void ui_midi_record_note(int chan, int note, int vel, int on);   /* a MIDI note into the playing phrase */
void ui_midi_cc(int chan, int cc, int val);   /* a CC: learned (OPTION held) or moving its mappings (CONTROL MAP CH) */
int ui_fields_dropped(void);
int ui_field_at(int *row, int *col);   /* (the tests) the cursor's field on a page of fields: its index, row, column */
int ui_inst_set(int i);            /* (the tests) fields a page asked for past the table's room */
int ui_inst(void);                      /* (the tests) the instrument in hand: INST./MODS/pool's, else the cursor's */
int ui_track(void);                     /* (the tests) the cursor's track, 0-7 (PRESETS' wherever it steps) */
int ui_key16(int n);                    /* (the tests) the hex digit key n is in the I column, or -1 */
const char *ui_cents_str(int c);        /* (the tests) the cents' figure, as the scale page's DET draws it */
const char *ui_scale_row_name(int i);   /* (the tests) the scale page's interval row i's name, against the key */

#endif
