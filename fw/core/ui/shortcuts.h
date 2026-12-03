/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* The shortcuts popup: a modal overlay listing every shortcut relevant to the
 * current view, drawn from the dictionary in shortcuts.c. Opened by a held
 * chord (see SHORTCUTS_PLAN.md). */
#ifndef FM8_SHORTCUTS_H
#define FM8_SHORTCUTS_H
#include <stdint.h>

void shortcuts_open(void);      /* open the popup for the current view */
void shortcuts_close(void);     /* close it */
int shortcuts_is_open(void);    /* 1 while the popup covers the screen */
int shortcuts_cursor(void);     /* (the tests) the highlighted entry, 0-based */
int shortcuts_count(void);      /* (the tests) how many entries the list holds */
int shortcuts_rec_held_excluded(int v);   /* 1 where REC held has its own act (delete/clear/record): the popup's
                                           * REC-held trigger stays off there, and so does its dictionary entry */
void shortcuts_input(uint32_t pressed, uint32_t released, int pad_up, int pad_down, int note_up, int note_down);  /* input while open */
void shortcuts_draw(void);      /* draw while open */

/* A dictionary entry: one shortcut, one view (or a sentinel below). */
typedef struct {
    int8_t view;                /* view index, or one of the S_* sentinels below */
    const char *trigger;        /* e.g. "SEL + PLAY", "OPTION + REC", "pad arrows" */
    const char *action;         /* what it does */
} shortcut_t;

extern const shortcut_t shortcut_dict[];
extern const int shortcut_dict_count;

/* the sentinels outside the V_* range: S_All (every view) and S_REC_HOLDS (every view except the
 * ones whose REC-held press has its own act -- the popup is opened there by HOME, not REC) */
#define S_All -1
#define S_REC_HOLDS -2

#endif
