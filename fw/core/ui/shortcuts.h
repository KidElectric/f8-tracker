/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The shortcuts popup: a modal overlay listing every shortcut relevant to the
 * current view, drawn from the dictionary in shortcuts.c. Opened by a held
 * chord (see SHORTCUTS_PLAN.md). */
#ifndef F8_SHORTCUTS_H
#define F8_SHORTCUTS_H
#include <stdint.h>

void shortcuts_open(void);      /* open the popup for the current view */
void shortcuts_close(void);     /* close it */
int shortcuts_is_open(void);    /* 1 while the popup covers the screen */
int shortcuts_cursor(void);     /* (the tests) the highlighted entry, 0-based */
int shortcuts_count(void);      /* (the tests) how many entries the list holds */
void shortcuts_input(uint32_t pressed, uint32_t released, int pad_up, int pad_down, int note_up, int note_down);  /* input while open */
void shortcuts_draw(void);      /* draw while open */
int shortcuts_explained(void);  /* (the tests) 1 while an entry's explanation shows */
void shortcuts_option(void);    /* EDIT or OPTION pressed in the popup: the selected entry's explanation shows, or goes */
void shortcuts_pad_held(uint16_t mask);  /* the pad's keys held now, a bit each in the PAD_* order (UP DOWN LEFT RIGHT
                                          * EDIT SHIFT OPTION PLAY), bit 8 the keyboard switch (KEYMODE), bit 9 the rest key: the diagram
                                          * lights them while the popup is open */

/* A dictionary entry: one shortcut, one view (or a sentinel below). */
typedef struct {
    int8_t view;                /* view index, or one of the S_* sentinels below */
    const char *trigger;        /* e.g. "SEL + PLAY", "OPTION + REC", "pad arrows" */
    const char *action;         /* what it does */
    const char *detail;         /* a longer account (OPTION shows it), or 0: the trigger and action stand for it */
} shortcut_t;

extern const shortcut_t shortcut_dict[];
extern const int shortcut_dict_count;
const shortcut_t *shortcuts_entry(int i);   /* the open list's entry i (0: past its end): what is drawn */

/* the sentinel outside the V_* range: S_All (every view) */
#define S_All -1
#define S_Perf -2                       /* PERFORMANCE mode's keys: listed first while the mode is on */
int shortcuts_pick_key(int n);          /* the popup open in performance mode: key n's entry selected and explained
                                         * (1), or the key is none of the mode's (0). Nothing else happens. */

#endif
