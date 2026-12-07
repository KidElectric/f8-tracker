/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The system settings (the SETTINGS view, ui.c): the theme, the keys' preview, the octave at power-on.
 * They are not part of a project (the M8 keeps its system settings out of the song): a change applies
 * at once, and the record the flash holds goes one moment later (settings_flush, the main loop) or with
 * SAVE. A power cut in that moment loses the last change, not the sound. */
#ifndef FM8_SETTINGS_H
#define FM8_SETTINGS_H
#include <stdint.h>

#define SET_THEMES 16                 /* a theme's number (gfx.h's G_THEMES): one is the palette of sixteen roles */

typedef struct {
    uint8_t theme;                    /* 0-SET_THEMES-1: g_theme() */
    uint8_t keys_on;                  /* 1: a key's note makes sound (the preview voice); the M8's note preview */
    uint8_t keys_vol;                 /* 01-7F: a preview note's velocity (ptfm's KEYS VOLUME); 0: the default */
    uint8_t keys_oct;                 /* 0-7: the octave at power-on */
    uint8_t click;                    /* 0-8: the pad key's click (SETTINGS' PAD CLICK); 0: none */
    uint8_t last_slot;                /* 0-save.h's SAVE_SLOTS_ALL-1: the last project opened (save.c says it):
                                       * reopened at boot; 0xFF: none (a first power-on) */
} fm8_settings_t;

extern fm8_settings_t settings;

void settings_default(void);          /* the values as the flash is factory: theme 0, keys on, 60, octave 3,
                                       * click 2 */
int settings_boot(void);              /* at start-up: the newest whole record in (1: one was there), else the
                                       * defaults (0: a first power-on, or the record gone) */
int settings_write(void);             /* the record into the flash (the user area's end): 0, or -1 (a write
                                       * failed: what is there stands; the values apply in RAM either way) */
void settings_dirty(void);            /* a setting changed: its change is in RAM; the record goes due */
void settings_last_slot(int slot);    /* the last project opened or saved (save.c: -1 none): it is a setting in
                                       * the record's sense (it goes due), though no page shows it */
void settings_flush(void);            /* the main loop: the record to the flash if it is due (at most one a
                                       * moment: a turn is one write, not one a click) */
#endif
