/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* The screens (ui.c): the views SONG, CHAIN, PHRASE, TABLE, INSTRUMENT, MODS and PROJECT on a 40 x 20 grid of
 * 6 x 12 characters, the FM-1's controls mapped onto the M8's grammar. */
#ifndef FM8_UI_H
#define FM8_UI_H
#include <stdint.h>

void ui_init(void);
void ui_poll(void);                     /* a pass of the main loop: input, the screen, the LEDs */
uint32_t ui_unsaved(void);              /* changes since the last save */
int ui_minimap_ok(void);                /* (the tests) the mini-map's places against the views' moves */
int ui_view(void);                      /* (the tests) the view shown: 0 SONG, 1 CHAIN, 2 PHRASE, ... */

#endif
