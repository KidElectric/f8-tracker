/* SPDX-License-Identifier: GPL-3.0-only */
/* Undo and redo (undo.h). The song is 92 KB and RAM has room for a few KB, so no copy of it is kept: a step is
 * the parts an input changed, each as its offset in prj, its length and the bytes it held before. They live in a
 * stack (UNDO_ROOM bytes); when it is full the oldest steps go. Redo is a second stack of the same shape, filled
 * by undo with what it replaced. */
#include <string.h>
#include "undo.h"
#include "seq/model.h"

/* (RAM is what limits these: the device's spare zone must keep 8 KB, and at 8 + 6 + 5 KB it was 5 KB short. A
 * phrase step is 144 B, a song cell's delete with its chain and phrases about 2.5 KB) */
enum { UNDO_ROOM = 6144, REDO_ROOM = 3072, WATCH_ROOM = 3072, WATCH_MAX = 24 };
typedef struct { uint32_t off; uint16_t len; uint16_t step; } part_t;   /* (the bytes follow it) */

static struct { uint8_t b[UNDO_ROOM]; uint32_t used; } und;
static struct { uint8_t b[REDO_ROOM]; uint32_t used; } red;
static uint16_t step_no;                 /* the newest step's number */

/* the watch: what the input may change, copied before it */
static uint8_t wbuf[WATCH_ROOM];
static struct { uint32_t off, len, at; } w[WATCH_MAX];
static int wn, watching;
static uint32_t last_ms;                 /* when the newest step was made (a run of turns joins it) */
static uint32_t last_sig;                /* its parts' offsets and lengths, hashed */
static uint32_t last_key;                /* its cell, when it was knob turns (0: it was not) */
static uint32_t last_watch;              /* the watch bytes the last input carried */

static uint8_t *base(void) { return (uint8_t *)&prj; }

void undo_clear(void) { und.used = 0; red.used = 0; watching = 0; wn = 0; last_sig = 0; }
void undo_abort(void) { watching = 0; wn = 0; }
void undo_begin(void) { watching = 1; wn = 0; }

void undo_watch(const void *p, uint32_t n)
{
    if (!watching || wn >= WATCH_MAX || !n) return;
    uint32_t off = (uint32_t)((const uint8_t *)p - base()), at = wn ? w[wn - 1].at + w[wn - 1].len : 0;
    if (off + n > sizeof prj || at + n > WATCH_ROOM) return;   /* (outside prj, or no room: not watched) */
    for (int i = 0; i < wn; i++) if (w[i].off == off && w[i].len == n) return;   /* (twice: once) */
    memcpy(wbuf + at, base() + off, n);
    w[wn].off = off; w[wn].len = n; w[wn].at = at; wn++;
}

/* a stack's parts, walked: the first part at or after i, its total size */
static uint32_t part_size(const part_t *p) { return (uint32_t)sizeof(part_t) + p->len; }
/* the part header at b + i, copied out: the parts are packed, so a header after an odd length (a phrase step is
 * 9 B) sits at an odd address, and the FM-1 faults on a misaligned read where a PC does not (2026-11-25: a
 * crash in drop_oldest once the stack had filled; run_undo.sh catches it with UBSan's alignment check) */
static part_t part_at(const uint8_t *b, uint32_t i) { part_t p; memcpy(&p, b + i, sizeof p); return p; }

/* the oldest step dropped from the undo stack (room for a new one) */
static void drop_oldest(void)
{
    if (!und.used) return;
    uint16_t s = part_at(und.b, 0).step;
    uint32_t i = 0;
    while (i < und.used) {
        part_t p = part_at(und.b, i);
        if (p.step != s) break;
        i += part_size(&p);
    }
    memmove(und.b, und.b + i, und.used - i);
    und.used -= i;
}

static int push(uint8_t *b, uint32_t *used, uint32_t room, uint32_t off, uint32_t len, uint16_t step, const uint8_t *data)
{
    uint32_t need = (uint32_t)sizeof(part_t) + len;
    if (need > room) return 0;
    if (b == und.b) while (*used + need > room && *used) drop_oldest();
    if (*used + need > room) return 0;
    part_t p = { off, (uint16_t)len, step };
    memcpy(b + *used, &p, sizeof p);
    memcpy(b + *used + sizeof p, data, len);
    *used += need;
    return 1;
}

int undo_end(uint32_t now_ms, uint32_t key)
{
    if (!watching) return 0;
    watching = 0;
    uint32_t sig = 2166136261u;
    int changed = 0;
    uint32_t tw = 0;
    for (int i = 0; i < wn; i++) tw += w[i].len;
    last_watch = tw;
    for (int i = 0; i < wn; i++)
        if (memcmp(wbuf + w[i].at, base() + w[i].off, w[i].len)) {
            changed++;
            sig = (sig ^ w[i].off) * 16777619u; sig = (sig ^ w[i].len) * 16777619u;
        }
    if (!changed) return 0;
    red.used = 0;                        /* (a new step: what was undone is not coming back) */
    /* knob turns on the same cell again, soon after: the same step (a run of K1 turns is one undo, back to before
     * the first). A key, SEL or REC is a step of its own */
    if (key && und.used && key == last_key && sig == last_sig && now_ms - last_ms < 1500u) { last_ms = now_ms; return 0; }
    step_no++;
    for (int i = 0; i < wn; i++)
        if (memcmp(wbuf + w[i].at, base() + w[i].off, w[i].len))
            push(und.b, &und.used, UNDO_ROOM, w[i].off, w[i].len, step_no, wbuf + w[i].at);
    last_sig = sig; last_key = key; last_ms = now_ms;
    return 1;
}

/* the newest step of a stack: where it begins */
static uint32_t newest(const uint8_t *b, uint32_t used)
{
    uint32_t i = 0, start = 0;
    uint16_t s = 0;
    while (i < used) {
        part_t p = part_at(b, i);
        if (!i || p.step != s) { start = i; s = p.step; }
        i += part_size(&p);
    }
    return start;
}

/* a step moved from one stack to the other: each part's bytes now kept on the other, its old ones put back */
static int move_step(uint8_t *from, uint32_t *fused, uint8_t *to, uint32_t *tused, uint32_t troom,
                     uint32_t *lo, uint32_t *hi)
{
    if (!*fused) return 0;
    uint32_t start = newest(from, *fused), i = start;
    if (to == red.b && *tused + (*fused - start) > troom) *tused = 0;   /* (the way back whole, or none of it) */
    const int keep = *tused + (*fused - start) <= troom || to == und.b;
    int n = 0;
    uint32_t l = 0xFFFFFFFFu, h = 0;
    while (i < *fused) {
        part_t p;
        memcpy(&p, from + i, sizeof p);
        if (keep) push(to, tused, troom, p.off, p.len, p.step, base() + p.off);   /* (what it replaces: the way back) */
        memcpy(base() + p.off, from + i + sizeof p, p.len);
        if (p.off < l) l = p.off;
        if (p.off + p.len > h) h = p.off + p.len;
        i += part_size(&p);
        n++;
    }
    *fused = start;
    if (lo) *lo = l;
    if (hi) *hi = h;
    return n;
}

int undo_undo(uint32_t *lo, uint32_t *hi)
{
    undo_abort();
    last_sig = 0;                        /* (the next turn after an undo is a step of its own) */
    return move_step(und.b, &und.used, red.b, &red.used, REDO_ROOM, lo, hi);
}

int undo_redo(uint32_t *lo, uint32_t *hi)
{
    undo_abort();
    last_sig = 0;
    return move_step(red.b, &red.used, und.b, &und.used, UNDO_ROOM, lo, hi);
}

int undo_depth(void)
{
    int n = 0;
    uint32_t i = 0;
    uint16_t s = 0;
    while (i < und.used) {
        part_t p = part_at(und.b, i);
        if (!i || p.step != s) { n++; s = p.step; }
        i += part_size(&p);
    }
    return n;
}
uint32_t undo_last_watch(void) { return last_watch; }
