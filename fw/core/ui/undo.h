/* SPDX-License-Identifier: GPL-3.0-only */
/* Undo and redo for the song (prj), by what an input changed (ui/undo.c).
 *   Before an input is handled, the view says what it may change (undo_begin, undo_watch: its phrase, its
 *   instrument, the song grid ...); after it, undo_end keeps what did change, as one step. A run of turns on
 *   the same cell, close together, is one step (the first one's "before"). undo_undo puts the last step back
 *   (and keeps what it replaced for undo_redo); a new step forgets the redos. undo_clear forgets everything (a
 *   project loaded or made new: its history is not this one's). */
#ifndef FM8_UNDO_H
#define FM8_UNDO_H
#include <stdint.h>

void undo_clear(void);
void undo_begin(void);
void undo_watch(const void *p, uint32_t n);   /* a part of prj the input may change */
int undo_end(uint32_t now_ms, uint32_t key);  /* 1: a step kept. key: the input was knob turns on that one cell
                                               * (0: anything else); turns on the same cell, soon after, join the
                                               * last step */
void undo_abort(void);                        /* the watch dropped (the input was an undo, or replaced prj) */
/* the last step undone (redone): the number of parts put back (0: none), and the range of prj they cover */
int undo_undo(uint32_t *lo, uint32_t *hi);
int undo_redo(uint32_t *lo, uint32_t *hi);
int undo_depth(void);                         /* the steps that can be undone */
uint32_t undo_last_watch(void);               /* the watch bytes the last input carried (what it could have
                                               * kept: the parts an input may change, copied before it) */

#endif
