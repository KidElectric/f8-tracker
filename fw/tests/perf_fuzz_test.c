/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* PERF REC under random playing: takes of random overlapping holds on two tracks, played with the real keys into the
 * running song, then the song played back. What the replay holds, row by row, is checked against what the keys held.
 *   ./build/perf_fuzz FIRST_SEED TAKES [SECONDS]      a report by the kind of failure, each with its smallest take
 *   ./build/perf_fuzz show SEED [HOLD ...]            one take row by row (only the holds named, 0-9), and what it wrote
 * What is allowed: a command acts from its row's start, so on the row a key moved on the replay may hold what was held
 * at any moment of it (or of the row before, for a tap's off); and a row whose three lanes are taken passes the command
 * on, so each one just before allows a row more. Everywhere else it must hold exactly the same. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "plat.h"
#include "app.h"
#include "seq/model.h"
#include "seq/player.h"
#include "snd/voice.h"
#include "ui/ui.h"
#include "boot_blank.h"

static uint32_t now_ms;
static plat_input_t next_in;
static uint8_t led[64];
uint32_t plat_ms(void) { return now_ms; }
uint32_t plat_us(void) { return now_ms * 1000u; }
void plat_input(plat_input_t *in) { *in = next_in; memset(next_in.knob, 0, sizeof next_in.knob); }
uint32_t plat_notes(void) { return next_in.notes; }
void plat_led(int id, uint8_t level) { if (id >= 0 && id < 64) led[id] = level; }
void plat_lcd_rows(int y, int h, const uint16_t *px) { (void)y; (void)h; (void)px; }
int plat_screen_lost(void) { return 0; }
void plat_cpu(plat_cpu_t *c, int reset) { memset(c, 0, sizeof *c); (void)reset; }
void plat_output(int mono, int db) { (void)mono; (void)db; }
void plat_usb_gain(int db) { (void)db; }
const uint8_t *plat_flash_ptr(uint32_t a) { (void)a; return 0; }
int plat_flash_read(uint32_t a, void *d, uint32_t n) { (void)a; (void)d; (void)n; return -1; }
int plat_flash_erase(uint32_t a) { (void)a; return -1; }
int plat_flash_prog(uint32_t a, const void *s, uint32_t n) { (void)a; (void)s; (void)n; return -1; }
uint32_t plat_fw_end(void) { return 0x50000; }
int plat_sysex_send(const uint8_t *m, uint32_t n) { (void)m; (void)n; return 0; }
int plat_battery(void) { return -1; }
void plat_fault(const char *why) { fprintf(stderr, "FAULT: %s\n", why); exit(2); }

#define TR 2                    /* the tracks played on */
#define ROWS 32                 /* a take: two phrases */
#define MAXR (3 * ROWS + 4)
#define ROW_MS 100              /* (tempo 150) */

/* ---- what is held, by the command that records it: one value a family */
enum { Q_RTG, Q_OCT, Q_GTG, Q_FLS, Q_BND, Q_RVR, Q_SCU, Q_DEL, Q_REV, Q_CHO, FAMS };
static const char *const FAM[FAMS] = { "RETRIG", "OCTAVE", "GATE/CHOP", "FILTER/WOBBLE", "BEND", "REVERSE", "SCALE", "DELAY", "REVERB", "CHORUS" };
static const char *const KEYN[25] = { "SAVE", "RECALL", "DELAY", "REVERB", "CHORUS", "OCT-", "OCT+", "BEND-", "BEND+", "SCALE",
    "REVERSE", "GATE", "MUTE", "LPF", "HPF", "WOB1/4", "WOB1/8", "WOB1/16", "CHOP", "RT1/32", "RT1/16", "RT1/8", "RT1/8T", "RT1/4", "RT1/4T" };
static const int8_t KEYQ[25] = { -1, -1, Q_DEL, Q_REV, Q_CHO, Q_OCT, Q_OCT, Q_BND, Q_BND, Q_SCU, Q_RVR, Q_GTG, -1, Q_FLS, Q_FLS, Q_FLS, Q_FLS, Q_FLS,
    Q_GTG, Q_RTG, Q_RTG, Q_RTG, Q_RTG, Q_RTG, Q_RTG };
static void state_of(int t, int *q)
{
    const uint32_t b = (uint32_t)player_perf_bits(t);
    q[Q_RTG] = player_rt(t);
    q[Q_OCT] = player_oct(t);
    q[Q_GTG] = (b & PERF_GATE ? 1 : 0) | (b & PERF_CHOP ? 2 : 0);
    q[Q_FLS] = (b & PERF_LPF ? 1 : b & PERF_HPF ? 2 : 0) | (b & PERF_WOB16 ? 0x30 : b & PERF_WOB8 ? 0x20 : b & PERF_WOB4 ? 0x10 : 0);
    q[Q_BND] = (b & PERF_BENDUP ? 1 : 0) - (b & PERF_BENDDN ? 1 : 0);
    q[Q_RVR] = !!(b & PERF_REVR);
    q[Q_SCU] = !!(b & PERF_SCALE);
    q[Q_DEL] = !!(b & PERF_DEL); q[Q_REV] = !!(b & PERF_REV); q[Q_CHO] = !!(b & PERF_CHO);
}

/* ---- a pass written down: a row's values of each family, and the notes it struck */
#define SEEN 6
typedef struct { int n; int8_t v[SEEN]; } seen_t;          /* the values seen in the row, in order */
typedef struct { seen_t q[FAMS]; uint32_t notes[4]; } row_t;
static row_t live[TR][MAXR], play[TR][MAXR];
static row_t (*into)[MAXR];
static uint32_t struck[TR][4];                             /* the notes of this audio half: its row is known after it */
static int at_row[TR], at_step[TR];                        /* the row since the start, and the player's step it is */
int plat_midi_tx(const uint8_t m[3])
{
    const int t = (m[0] & 15) - 5;
    if ((m[0] & 0xF0) == 0x90 && m[2] && t >= 0 && t < TR)
        struck[t][m[1] >> 5] |= 1u << (m[1] & 31);
    return 0;
}
static int16_t audio[PLAT_HALF * 2];
static void see(void)
{
    player_view_t v;
    player_view(&v);
    for (int t = 0; t < TR; t++) {
        if (!v.playing[t]) continue;
        if (v.step[t] != at_step[t]) { at_step[t] = v.step[t]; at_row[t]++; }
        if (at_row[t] < 0 || at_row[t] >= MAXR) continue;
        for (int i = 0; i < 4; i++) into[t][at_row[t]].notes[i] |= struck[t][i];
        int q[FAMS];
        state_of(t, q);
        for (int f = 0; f < FAMS; f++) {
            seen_t *s = &into[t][at_row[t]].q[f];
            if (s->n && s->v[s->n - 1] == q[f]) continue;
            if (s->n == SEEN) { memmove(s->v, s->v + 1, SEEN - 1); s->n--; }
            s->v[s->n++] = (int8_t)q[f];
        }
    }
}
static void poll(void) { memset(struck, 0, sizeof struck); app_audio(audio, PLAT_HALF); now_ms += 6; app_poll(); if (into) see(); }
static void run(int ms) { for (int i = 0; i < ms; i += 6) poll(); }
static void start(row_t (*to)[MAXR])
{
    memset(to, 0, sizeof live);
    for (int t = 0; t < TR; t++) { at_row[t] = -1; at_step[t] = -1; }
    into = to;
    player_play_song(0);
}

/* ---- a take */
enum { W_INST = 1,              /* every note names its instrument (as notes written with the keys do) */
       W_TYPED = 2,             /* commands already in the rows */
       W_SHARED = 4,            /* the two tracks play one instrument */
       W_STOP = 8,              /* the song stopped with keys held */
       W_WRAP = 16,             /* played on over the song's end, into a second pass */
       W_ALL = 32 };
static const char *const WHAT[5] = { "instrument on every note", "typed commands", "one instrument on both tracks", "stopped while holding", "held over the loop" };
typedef struct { uint8_t t, key; int16_t down, up; } hold_t;     /* ms from the start */
typedef struct { uint32_t notes; int flags, n; hold_t h[10]; } take_t;

static uint32_t rs;
static uint32_t rnd(uint32_t n) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs % n; }
static void take_make(take_t *k, uint32_t seed)
{
    rs = seed * 2654435761u | 1u; for (int i = 0; i < 8; i++) rnd(2);
    memset(k, 0, sizeof *k);
    k->notes = rnd(1u << 30) | 1;
    for (int i = 0; i < 5; i++) if (!rnd(i < 2 ? 2 : 5)) k->flags |= 1 << i;
    const int want = 1 + (int)rnd(10), end = (k->flags & W_WRAP ? 2 * ROWS - 3 : ROWS - 3) * ROW_MS;
    int pile = rnd(3) ? -1 : 200 + (int)rnd((uint32_t)end - 1000);          /* (many let go together: a hand lifted) */
    for (int i = 0; i < want; i++) {
        hold_t h;
        do h.key = (uint8_t)(2 + rnd(23)); while (KEYQ[h.key] < 0);
        h.t = (uint8_t)rnd(TR);
        h.down = (int16_t)(ROW_MS + rnd((uint32_t)end - ROW_MS));
        int len = rnd(4) ? 60 + (int)rnd(900) : 12 + (int)rnd(80);
        if (pile > h.down) len = pile - h.down;
        if (len > (ROWS - 4) * ROW_MS) len = (ROWS - 4) * ROW_MS;       /* (never a whole pass: that would be on throughout) */
        h.up = (int16_t)(h.down + len > end ? end : h.down + len);
        if (h.up <= h.down + 6) continue;
        int ok = 1;
        for (int j = 0; j < k->n; j++) ok &= k->h[j].key != h.key || k->h[j].up + 12 < h.down || h.up + 12 < k->h[j].down;
        if (ok) k->h[k->n++] = h;
    }
}
static void song_make(const take_t *k)
{
    const uint32_t keep = rs;
    model_new();
    prj.tempo = 150;
    rs = k->notes;
    for (int t = 0; t < TR; t++) {
        const int in = k->flags & W_SHARED ? 0 : t;
        model_inst_default(&prj.insts[t], IT_MIDIOUT);
        prj.insts[t].p[MP_CHAN] = (uint8_t)(6 + t);
        prj.song[0][t] = (uint8_t)t;
        for (int c = 0; c < 2; c++) {
            const int p = t * 2 + c;
            prj.chains[t].phrase[c] = (uint8_t)p;
            for (int r = 0; r < 16; r++) {
                f8_step_t *s = &prj.phrases[p].s[r];
                const int n = rnd(3), nn = 48 + (int)rnd(20);
                if (!n || (!r && !c)) { s->note = (uint8_t)nn; if ((!r && !c) || k->flags & W_INST) s->inst = (uint8_t)in; }
                const uint32_t ty = rnd(12);
                if (k->flags & W_TYPED) for (uint32_t j = 0; j < 3 && j < (ty > 8 ? ty - 8 : 0); j++) s->fx[j] = (f8_fx_t){ FX_PAN, (uint8_t)(0x40 + r) };
            }
        }
    }
    rs = keep;
}

/* ---- the check: the first thing wrong, "" none */
typedef struct { char kind[96], more[200]; } verdict_t;
static int has(const seen_t *s, int v) { for (int i = 0; i < s->n; i++) if (s->v[i] == v) return 1; return 0; }
/* the filter's two digits are two keys': each held at some moment of the row will do */
static int near(int f, const seen_t *s, int v)
{
    if (f != Q_FLS) return has(s, v);
    int lo = 0, hi = 0;
    for (int i = 0; i < s->n; i++) { lo |= (s->v[i] & 15) == (v & 15); hi |= (s->v[i] >> 4) == (v >> 4); }
    return lo && hi;
}
static int full(int t, int r)
{
    const f8_fx_t *x = prj.phrases[t * 2 + r / 16 % 2].s[r % 16].fx;
    return x[0].cmd && x[1].cmd && x[2].cmd;
}
static int bad(verdict_t *w, const char *kind, const char *what, int t, int r, int want, int got)
{
    snprintf(w->kind, sizeof w->kind, "%s: %s", kind, what);
    snprintf(w->more, sizeof w->more, "track %d, phrase %d row %X: held %02X, the replay %02X", t + 1, r / 16 % 2 + 1, r % 16, want & 255, got & 255);
    return 1;
}
static int check(const take_t *k, verdict_t *w)
{
    w->kind[0] = w->more[0] = 0;
    song_make(k);
    f8_project_t *was = malloc(sizeof prj);
    memcpy(was, &prj, sizeof prj);
    into = 0;
    if (!ui_perf_on()) { next_in.buttons |= 1u << B_SEL; run(12); next_in.notes |= 1u << 25; run(12); next_in.notes = 0; run(12); next_in.buttons = 0; run(30); }
    if (led[B_REC] != 255) { next_in.buttons |= 1u << B_REC; run(520); next_in.buttons = 0; run(30); }
    if (!ui_perf_on() || led[B_REC] != 255) { printf("harness: PERF REC is not on\n"); exit(2); }
    next_in.knob[K_ALG] = -8; run(12);
    int cur = 0, held = 0, res = 0;
    /* the take */
    start(live);
    const int end = ROWS * ROW_MS * (k->flags & W_WRAP ? 2 : 1), cutat = k->flags & W_STOP && k->n ? (k->h[0].down + k->h[0].up) / 2 : -1;
    for (int ms = 0; at_row[0] < end / ROW_MS - 1; ms += 6) {
        if (cutat >= 0 && ms >= cutat) break;
        for (int i = 0; i < k->n; i++) {
            const hold_t *h = &k->h[i];
            if (ms >= h->up && held >> i & 1) { next_in.notes &= ~(1u << h->key); held &= ~(1 << i); poll(); ms += 6; }   /* (seen by itself) */
            else if (ms >= h->down && ms < h->up && !(held >> i & 1)) {
                if (h->t != cur) { next_in.knob[K_ALG] = (int16_t)(h->t - cur); cur = h->t; poll(); ms += 6; }
                next_in.notes |= 1u << h->key; held |= 1 << i;
                poll(); ms += 6;                       /* (its own pass: the next key may be another track's) */
            }
        }
        poll();
    }
    const int took = at_row[0];
    player_stop(); run(60);
    if (held) { next_in.notes = 0; run(60); }
    into = 0;
    run(60);
    /* nothing left, and nothing changed but the FX lanes, which still have what was typed */
    for (int t = 0; t < TR && !res; t++) if (player_perf_bits(t) || player_rt(t) || player_oct(t)) res = bad(w, "HELD AFTER THE TAKE", "the player", t, 0, 0, player_perf_bits(t));
    for (int t = 0; t < TR && !res; t++)
        if (prj.insts[t].del != was->insts[t].del || prj.insts[t].rev != was->insts[t].rev || prj.insts[t].cho != was->insts[t].cho) res = bad(w, "NOT PUT BACK", "the instrument's sends", t, 0, was->insts[t].del, prj.insts[t].del);
    if (!res && prj.djf != was->djf) res = bad(w, "NOT PUT BACK", "the mix's filter", 0, 0, was->djf, prj.djf);
    for (int p = 0; p < 2 * TR && !res; p++) for (int r = 0; r < 16 && !res; r++) {
        const f8_step_t *a = &was->phrases[p].s[r], *b = &prj.phrases[p].s[r];
        int pa = 0, pb = 0;
        for (int j = 0; j < 3; j++) { pa += a->fx[j].cmd == FX_PAN; pb += b->fx[j].cmd == FX_PAN; }
        if (a->note != b->note || a->inst != b->inst || pa != pb) res = bad(w, "THE SONG CHANGED", "a note or a typed command", p / 2, p % 2 * 16 + r, pa, pb);
    }
    /* the replay, three passes */
    if (!res) {
        start(play);
        for (int g = 0; g < 4 * ROWS * 20 && at_row[0] < 3 * ROWS; g++) poll();
        for (int t = 0; t < TR && !res; t++) for (int f = 0; f < FAMS && !res; f++) {
            /* from the second pass on every pass is the same; and no effect holds for a whole pass (none was held one) */
            int all = 1;
            for (int r = ROWS; r < 2 * ROWS; r++) all &= !has(&play[t][r].q[f], 0);
            int on = 0;                                /* (but by holds that make one up between them) */
            for (int i = 0; i < k->n; i++) if (k->h[i].t == t && KEYQ[k->h[i].key] == f) on += k->h[i].up - k->h[i].down;
            if (all && on < (ROWS - 4) * ROW_MS) { res = bad(w, "STUCK ON", FAM[f], t, ROWS, 0, play[t][ROWS].q[f].v[0]); break; }
            for (int r = ROWS + 1; r < 2 * ROWS && !res; r++)
                if (play[t][r].q[f].v[0] != play[t][r + ROWS].q[f].v[0]) res = bad(w, "PASSES DIFFER", FAM[f], t, r, play[t][r].q[f].v[0], play[t][r + ROWS].q[f].v[0]);
            if (k->flags & (W_WRAP | W_STOP)) continue;
            /* the first pass against the keys */
            for (int r = 1; r <= took && !res; r++) {
                const seen_t *a = &live[t][r].q[f], *g = &play[t][r].q[f];
                if (!a->n || !g->n) continue;
                const int got = g->v[g->n - 1];
                int late = 1, ok = near(f, a, got);
                for (int j = 0; j < 8 && r - j >= 0; j++) late += full(t, r - j);
                for (int j = 1; j <= late && r - j >= 0; j++) ok |= near(f, &live[t][r - j].q[f], got);
                if (ok) continue;
                res = bad(w, !got ? "LOST" : !a->v[a->n - 1] ? "STILL ON" : "WRONG VALUE", FAM[f], t, r, a->v[a->n - 1], got);
            }
        }
        /* a tap is heard: every press shows on its row or the next, but for another of its family beside it */
        if (!res && !(k->flags & (W_WRAP | W_STOP)))
            for (int t = 0; t < TR && !res; t++) for (int f = 0; f < FAMS && !res; f++) for (int r = 1; r < took && !res; r++) {
                const seen_t *a = &live[t][r].q[f];
                int alone = 0, others = 0;         /* (one key down and up in the row, none of its family near) */
                for (int i = 0; i < k->n; i++) {
                    const hold_t *h = &k->h[i];
                    if (h->t != t || KEYQ[h->key] != f || h->up < (r - 1) * ROW_MS || h->down > (r + 3) * ROW_MS) continue;
                    if (h->up - h->down < ROW_MS) alone++; else others++;
                }
                if (alone != 1 || others) continue;
                if (a->n < 3 || a->v[0] || a->v[a->n - 1] || has(&play[t][r].q[f], 0) == 0) continue;
                int any = 0;
                for (int j = r; j < ROWS && j <= r + 8; j++) {
                    for (int i = 0; i < play[t][j].q[f].n; i++) any |= play[t][j].q[f].v[i];
                    if (!full(t, j)) break;
                }
                if (!any) res = bad(w, "TAP NOT HEARD", FAM[f], t, r, a->v[1], 0);
            }
        /* the row that lets a retrig or a reverse go plays its own note */
        if (!res && !(k->flags & W_SHARED))
            for (int t = 0; t < TR && !res; t++) for (int r = 1; r < ROWS && !res; r++) {
                const row_t *o = &play[t][r], *b = &play[t][r - 1];
                const int was_on = b->q[Q_RTG].v[b->q[Q_RTG].n - 1] || b->q[Q_RVR].v[b->q[Q_RVR].n - 1];
                const int on = o->q[Q_RTG].v[o->q[Q_RTG].n - 1] || o->q[Q_RVR].v[o->q[Q_RVR].n - 1];
                if (was_on && !on && prj.phrases[t * 2 + r / 16].s[r % 16].note < F8_NOTE_OFF && !(o->notes[0] | o->notes[1] | o->notes[2] | o->notes[3]))
                    res = bad(w, "SILENT", "the note on the row that lets go", t, r, prj.phrases[t * 2 + r / 16].s[r % 16].note, 0);
            }
        /* the notes: on the rows with every family steady for two rows and the same in both, the same notes */
        if (!res && !(k->flags & (W_WRAP | W_STOP | W_SHARED | W_TYPED)))      /* (one instrument: one MIDI channel, the notes mixed) */
            for (int t = 0; t < TR && !res; t++) for (int r = 2; r < took && !res; r++) {
                int calm = 1, rates = 0;
                /* (a rate changed under a held retrig falls on the row, not the tick: its window may be a strike off) */
                for (int i = 0; i < k->n; i++) for (int j = 0; j < k->n; j++) {
                    const hold_t *a = &k->h[i], *b = &k->h[j];
                    rates |= i != j && a->t == t && b->t == t && KEYQ[a->key] == Q_RTG && KEYQ[b->key] == Q_RTG && a->down <= b->up + ROW_MS && b->down <= a->up + ROW_MS;
                }
                for (int j = 0; j < 8 && j <= r; j++) rates |= full(t, r - j);     /* (a full row passed something on) */
                if (rates) continue;
                for (int f = 0; f < FAMS; f++) for (int j = 0; j < 3; j++) {
                    const seen_t *a = &live[t][r - j].q[f], *b = &play[t][r - j].q[f];
                    calm &= a->n == 1 && b->n == 1 && a->v[0] == b->v[0] && a->v[0] == live[t][r].q[f].v[0];
                }
                if (calm && memcmp(live[t][r].notes, play[t][r].notes, sizeof live[t][r].notes)) {
                    char s[60]; s[0] = 0;
                    for (int f = 0; f < FAMS; f++) if (live[t][r].q[f].v[0]) { strncat(s, " ", 2); strncat(s, FAM[f], 14); if (strlen(s) > 40) break; }
                    char m[96]; snprintf(m, sizeof m, "under%s", s[0] ? s : " nothing");
                    int na = 0, nb = 0;
                    for (int i = 0; i < 128; i++) { if (live[t][r].notes[i >> 5] >> (i & 31) & 1) na = i; if (play[t][r].notes[i >> 5] >> (i & 31) & 1) nb = i; }
                    res = bad(w, "OTHER NOTES", m, t, r, na, nb);
                }
            }
        player_stop(); into = 0; run(60);
    }
    free(was);
    return res;
}

static void show(int argc, char **argv)
{
    take_t k; verdict_t v;
    take_make(&k, (uint32_t)strtoul(argv[2], 0, 10));
    if (argc > 3) {
        take_t o = k;
        k.n = 0;
        for (int i = 3; i < argc; i++) {
            if (argv[i][0] == 'f') k.flags = atoi(argv[i] + 1);
            else if (atoi(argv[i]) < o.n) k.h[k.n++] = o.h[atoi(argv[i])];
        }
    }
    printf("flags %d\n", k.flags);
    for (int i = 0; i < k.n; i++) printf("  %d: T%d %-8s %.2f-%.2f\n", i, k.h[i].t + 1, KEYN[k.h[i].key], k.h[i].down / (double)ROW_MS, k.h[i].up / (double)ROW_MS);
    check(&k, &v);
    printf("%s  (%s)\n", v.kind[0] ? v.kind : "right", v.more);
    for (int t = 0; t < TR; t++) for (int r = 0; r < ROWS; r++) {
        const f8_step_t *s = &prj.phrases[t * 2 + r / 16].s[r % 16];
        printf("T%d %2d  %02X %02X ", t + 1, r, s->note, s->inst);
        for (int j = 0; j < 3; j++) printf(" %s%02X", s->fx[j].cmd ? f8_cmd_name(s->fx[j].cmd) : "---", s->fx[j].val);
        for (int w = 0; w < 2; w++) {
            const row_t *o = w ? &play[t][r] : &live[t][r];
            printf("  %s", w ? "| play" : "live");
            for (int f = 0; f < FAMS; f++) for (int i = 0; i < o->q[f].n; i++) if (o->q[f].n > 1 || o->q[f].v[i]) printf(" %.3s:%X", FAM[f], o->q[f].v[i] & 255);
            printf(" (");
            for (int i = 0; i < 128; i++) if (o->notes[i >> 5] >> (i & 31) & 1) printf("%X ", i);
            printf(")");
        }
        printf("\n");
    }
}

int main(int argc, char **argv)
{
    if (argc > 2 && !strcmp(argv[1], "show")) { boot_blank(); run(SPLASH_MS + 3000); show(argc, argv); return 0; }
    const uint32_t first = argc > 1 ? (uint32_t)strtoul(argv[1], 0, 10) : 1;
    const int takes = argc > 2 ? atoi(argv[2]) : 200;
    const int secs = argc > 3 ? atoi(argv[3]) : 1000;
    const time_t t0 = time(0);
    boot_blank();
    run(SPLASH_MS + 3000);
    static struct { char kind[96]; int n; take_t k; verdict_t v; uint32_t seed; } K[64];
    int nk = 0, done = 0, failed = 0;
    for (; done < takes && time(0) - t0 < secs; done++) {
        take_t k; verdict_t v;
        take_make(&k, first + (uint32_t)done);
        if (!check(&k, &v)) continue;
        failed++;
        int i = 0;
        while (i < nk && strcmp(K[i].kind, v.kind)) i++;
        if (i == nk) { if (nk == 64) continue; nk++; strcpy(K[i].kind, v.kind); K[i].k = k; K[i].v = v; K[i].seed = first + (uint32_t)done; }
        else if (k.n < K[i].k.n) { K[i].k = k; K[i].v = v; K[i].seed = first + (uint32_t)done; }
        K[i].n++;
    }
    /* the smallest take of each kind: holds and circumstances taken away while it still fails the same way */
    for (int i = 0; i < nk; i++) {
        for (int again = 1; again;) {
            again = 0;
            for (int j = 0; j < K[i].k.n + 5; j++) {
                take_t k = K[i].k; verdict_t v;
                if (j < k.n) { memmove(&k.h[j], &k.h[j + 1], sizeof(hold_t) * (size_t)(k.n - j - 1)); k.n--; }
                else if (k.flags >> (j - k.n) & 1) k.flags &= ~(1 << (j - k.n));
                else continue;
                if (check(&k, &v) && !strcmp(v.kind, K[i].kind)) { K[i].k = k; K[i].v = v; again = 1; break; }
            }
        }
        printf("KIND\t%s\t%d\t%u\t%d\t", K[i].kind, K[i].n, K[i].seed, K[i].k.n);
        for (int j = 0; j < K[i].k.n; j++) {
            const hold_t *h = &K[i].k.h[j];
            printf("%sT%d %s rows %.1f-%.1f", j ? ", " : "", h->t + 1, KEYN[h->key], h->down / (double)ROW_MS, h->up / (double)ROW_MS);
        }
        for (int f = 0; f < 5; f++) if (K[i].k.flags >> f & 1) printf(" [%s]", WHAT[f]);
        printf(" -> %s\n", K[i].v.more);
    }
    printf("TOTAL\t%d\t%d\n", done, failed);
    return 0;
}
