/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The system settings (the SETTINGS view, ui.c): the theme, the keys' preview, the octave at power-on.
 * They are not part of a project (the M8 keeps its system settings out of the song): a change applies
 * at once, and the record the flash holds goes one moment later (settings_flush, the main loop) or with
 * SAVE. A power cut in that moment loses the last change, not the sound. */
#ifndef F8_SETTINGS_H
#define F8_SETTINGS_H
#include <stdint.h>
#include "plat.h"

#define SET_PAD_LAYOUTS 2             /* the pad layouts (ui.c pad_of): 0 DEFAULT, 1 WIDE */
#define SET_THEMES 17                 /* a theme's number: gfx.h's G_THEMES presets, then CUSTOM (G_THEME_CUSTOM) */

typedef struct {
    uint8_t theme;                    /* 0-SET_THEMES-1: g_theme() (16: the custom one) */
    uint8_t keys_on;                  /* 1: a key's note makes sound (the preview voice); the M8's note preview */
    uint8_t keys_vol;                 /* 01-7F: a preview note's velocity (ptfm's KEYS VOLUME); 0: the default */
    uint8_t keys_oct;                 /* 0-7: the octave at power-on */
    uint8_t click;                    /* 0-8: the old PAD CLICK, 2048 a step (clicks.h): kept in step with pad_click
                                       * for an older build reading this record; nothing plays it */
    uint8_t last_slot;                /* 0-save.h's SAVE_SLOTS_ALL-1: the last project opened (save.c says it):
                                       * reopened at boot; 0xFF: none (a first power-on) */
    uint8_t custom_set;               /* 1: the custom theme was made (edited or loaded); 0: it reads as DEFAULT's */
    uint8_t custom[16][3];            /* the custom theme: sixteen roles, R G B each (THEME's page) */
    uint8_t pad_layout;               /* 0-SET_PAD_LAYOUTS-1: where the M8 pad sits on the keybed (SETTINGS' PAD LAYOUT) */
    /* (appended: a record from before them reads 0xFF here, the page's erased rest, and the boot fills them in) */
    uint8_t pad_click;                /* 0-0F: the pad key's click (SETTINGS' PAD CLICK, clicks.h's CLICK_GAIN); 0: none */
    uint8_t metro;                    /* 0-0F: SETTINGS' METRONOME, a hit every beat while playing; 0: off */
    uint8_t bt_on;                    /* 1: BLUETOOTH starts at power-on (off unless it is 1) */
    uint8_t bt[PLAT_BT_KEEP];         /* what the platform keeps of it (plat.h's plat_bt_kept): the address, the
                                       * pairing's key, the radio's trims. Never sent anywhere */
} f8_settings_t;
_Static_assert(sizeof(f8_settings_t) <= 256, "the settings fit the record's data page");

extern f8_settings_t settings;
extern volatile uint32_t settings_loaded;   /* counts the custom themes the transfer has put in: the screen picks it up */
void settings_theme_loaded(void);     /* the custom colors and theme number were just set from outside (xfer.c):
                                       * the record goes due, and settings_loaded counts one more */

void settings_default(void);          /* the values as the flash is factory: theme 0, keys on, 60, octave 3,
                                       * pad click 09, metronome off */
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
