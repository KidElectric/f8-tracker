/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* Projects in the flash (save.h).
 *
 * Where: 16 KB areas ("copies"), 17 in the user area 0x93000-0xD7000 and 6 in 0xE5000-0xFD000: the flash the
 * platform lets the firmware write (never its head, its own slot or the update's staging at 0xE0000-0xE5000; an
 * install does not touch these, so saves outlive updates). 23 copies for 22 slots: one is always free. The
 * instruments' library (below) has 0xD7000-0xE0000.
 *
 * A save goes to a free copy: its blocks erased, the project written from its second page on, read back and
 * checked, and only then its first page, the header (magic, format, slot, a sequence number, the length, the
 * data's CRC, the name; its own CRC last). Then the slot's older copies are erased. A copy whose header is not
 * whole and right is free; of a slot's copies the highest sequence number counts. So a save cut off (the power,
 * a failed write) leaves the slot's last save as it was.
 *
 * What: the project as model_new leaves it, plus what differs: the fields before the song; the song up to its last
 * row used; then chains, phrases, tables, grooves and instruments, each a bitmap of those that differ from
 * model_new's and those (whole; a phrase or table: a mask of its steps that differ, and those). The header records the layout (each part's size and count). A save of another format or
 * layout is listed (OLDER FORMAT) but not loaded, and REC deletes it: until there is a release, a change retires
 * the old saves rather than converting them.
 *
 * A load checks the copy whole (its CRC, then a dry run of the reading) before it touches prj: a bad copy leaves
 * the project as it was. One 256-byte page buffer, static: nothing large on the stack. */
#include <stddef.h>
#include <string.h>
#include "plat.h"
#include "save.h"

#define COPY_BYTES 0x4000u
#define COPIES 23
#define FORMAT 14                       /* (2: FMSYNTH's operators 4 bytes apart, 2026-11-14; 3: the mixer's master
                                         * stage's LIM, DJF and OTT bytes, 2026-11-15: a project grew 3 bytes;
                                         * 4: the FX command ids were reordered, 2026-11-16 -- FX_COUNT moved
                                         * last and the M8's sequencer commands into their block, so a command
                                         * saved as a byte means something else now. The layout check cannot see
                                         * this (no struct changed size), so the format is what retires them;
                                         * 5: MIDI IN's settings, 2026-11-16 -- a block before `song`, so the
                                         * layout hash does move, and the format names the reason;
                                         * 6: the three send effects' settings, 2026-11-17 -- again a block before
                                         * `song` (fx_p), so the layout hash moves with it;
                                         * 7: the main mix's 3-band parametric EQ, 2026-11-18 -- again a block
                                         * before `song` (eq_*), so the layout hash moves with it;
                                         * 8: the scales, 2026-11-23 -- again a block before `song` (key, scale
                                         * and the sixteen scales), so the layout hash moves;
                                         * 9: the commands renumbered, 2026-11-24 -- SCA, SCG, CHD and ADD moved
                                         * from the enum's tail into the sequencer's block, and DRUMSYN no longer
                                         * reads WAVSYNTH's SHP..MIR as its own. The format-7 conversion went with
                                         * it: before a release, old saves are retired, not converted;
                                         * 10: the chord banks, 2026-11-24 -- prj.chords after the scales, and
                                         * CRD in the sequencer's block (every command after it renumbered);
                                         * 11: HYPERSYN, 2026-11-25 -- a new instrument type and its parameters
                                         * (HP_*) in a project's instruments;
                                         * 12: SONGROW CUE CH, 2026-11-25 -- prj.midi_cue_chan among MIDI IN's
                                         * settings;
                                         * 13: the M8's X / DJ mixer commands, 2026-11-25 -- 18 ids in the
                                         * mixer's block (every instrument command after them renumbered), and
                                         * the LIMITER page's SOFT CLIP, ATK, REL, DJ RES and DJ TYPE bytes;
                                         * 14: MIDI mappings, 2026-11-25 -- CONTROL MAP CH before the song, the
                                         * mappings after the instruments, saved as a count and the used ones.) */
/* the instrument library's own format number (it used to check the project's FORMAT, so every project change
 * retired every saved instrument although instruments did not change): it moves only when fm8_inst_t or
 * fm8_table_t does -- or what their bytes mean: 8, 2026-11-24, the commands a table's steps hold renumbered
 * (SCA..ADD moved); 9, the same day, CRD among them; 10, 2026-11-25, HYPERSYN (a type and its HP_ bytes); 11, the
 * same day, the mixer's X / DJ commands (every instrument command after them renumbered). */
#define IFORMAT 11

static uint32_t copy_at(int c) { return c < 17 ? 0x93000u + (uint32_t)c * COPY_BYTES : 0xE5000u + (uint32_t)(c - 17) * COPY_BYTES; }

typedef struct {
    char magic[4];                      /* "FM8P" */
    uint8_t format, slot, rsv[2];
    uint32_t seq, len, crc, layout;
    char name[FM8_NAME];
    uint32_t hcrc;                      /* the bytes before it */
} hdr_t;

static uint8_t pg[256];                 /* the page being written or read */
static int cur_slot = -1;

static uint32_t crc_upd(uint32_t c, const uint8_t *p, uint32_t n)
{
    c = ~c;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = c & 1u ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    }
    return ~c;
}

#define PRE_SONG (offsetof(fm8_project_t, song))   /* the part before the song: written and read whole */
static uint32_t layout(void)            /* the model's shape: a save of another is not loaded */
{
    const uint32_t L[] = { PRE_SONG, FM8_SONG_ROWS, FM8_TRACKS,
                           sizeof(fm8_chain_t), FM8_CHAINS, sizeof(fm8_phrase_t), FM8_PHRASES,
                           sizeof(fm8_table_t), FM8_TABLES, sizeof(fm8_groove_t), FM8_GROOVES,
                           sizeof(fm8_inst_t), FM8_INSTS, sizeof(fm8_map_t), FM8_MAPS };
    return crc_upd(0, (const uint8_t *)L, sizeof L);
}

/* ---- what model_new leaves (save_test checks these against it) ---- */
static union { fm8_chain_t c; fm8_phrase_t p; fm8_table_t t; fm8_groove_t g; fm8_inst_t i; uint8_t b[256]; } scratch;
enum { S_CHAIN, S_PHRASE, S_TABLE, S_GROOVE, S_INST, S_KINDS };
static const uint16_t S_N[S_KINDS] = { FM8_CHAINS, FM8_PHRASES, FM8_TABLES, FM8_GROOVES, FM8_INSTS };
static const uint16_t S_SIZE[S_KINDS] = { sizeof(fm8_chain_t), sizeof(fm8_phrase_t), sizeof(fm8_table_t),
                                          sizeof(fm8_groove_t), sizeof(fm8_inst_t) };
static uint8_t *item(int k, int i)
{
    switch (k) {
    case S_CHAIN: return (uint8_t *)&prj.chains[i];
    case S_PHRASE: return (uint8_t *)&prj.phrases[i];
    case S_TABLE: return (uint8_t *)&prj.tables[i];
    case S_GROOVE: return (uint8_t *)&prj.grooves[i];
    default: return (uint8_t *)&prj.insts[i];
    }
}
static const uint8_t *fresh(int k, int i)   /* item i of kind k as model_new makes it */
{
    memset(&scratch, 0, sizeof scratch);
    switch (k) {
    case S_CHAIN: memset(scratch.c.phrase, FM8_NONE, FM8_STEPS); break;
    case S_PHRASE:
        for (int s = 0; s < FM8_STEPS; s++) scratch.p.s[s].note = scratch.p.s[s].vel = scratch.p.s[s].inst = FM8_NONE;
        break;
    case S_TABLE: for (int s = 0; s < FM8_STEPS; s++) scratch.t.s[s].vel = FM8_NONE; break;
    case S_GROOVE: memset(scratch.g.t, FM8_NONE, FM8_STEPS); scratch.g.t[0] = scratch.g.t[1] = 6; break;
    default:
        model_inst_default(&scratch.i, i == 0 ? IT_WAVSYNTH : IT_NONE);
        if (i == 0) memcpy(scratch.i.name, "INIT", 4);
    }
    return scratch.b;
}
int save_fresh_ok(void)                 /* (for save_test: fresh() is model_new's) */
{
    for (int k = 0; k < S_KINDS; k++)
        for (int i = 0; i < S_N[k]; i++)
            if (memcmp(item(k, i), fresh(k, i), S_SIZE[k])) return 0;
    return 1;
}

/* ---- writing: the bytes counted, or put into pages from w.addr on ---- */
static struct { uint32_t n, crc, addr; uint16_t fill; uint8_t out, err; } w;
static void w_flush(void)
{
    if (!w.fill) return;
    if (!w.err && plat_flash_prog(w.addr, pg, w.fill)) w.err = 1;
    w.addr += 256u;
    w.fill = 0;
}
static void w_put(const void *d, uint32_t n)
{
    const uint8_t *s = d;
    w.crc = crc_upd(w.crc, s, n);
    w.n += n;
    if (!w.out) return;
    while (n) {
        uint32_t k = 256u - w.fill;
        if (k > n) k = n;
        memcpy(pg + w.fill, s, k);
        w.fill = (uint16_t)(w.fill + k); s += k; n -= k;
        if (w.fill == 256u) w_flush();
    }
}
static int step_size(int k) { return k == S_PHRASE ? (int)sizeof(fm8_step_t) : k == S_TABLE ? (int)sizeof(fm8_tstep_t) : 0; }
static void put_item(int k, int i)      /* a phrase or table: a mask of its steps that differ, and those; else whole */
{
    int ss = step_size(k);
    if (!ss) { w_put(item(k, i), S_SIZE[k]); return; }
    const uint8_t *f = fresh(k, i), *it = item(k, i);
    uint16_t m = 0;
    for (int j = 0; j < FM8_STEPS; j++) if (memcmp(it + j * ss, f + j * ss, (size_t)ss)) m = (uint16_t)(m | 1u << j);
    w_put(&m, 2);
    for (int j = 0; j < FM8_STEPS; j++) if (m >> j & 1) w_put(it + j * ss, (uint32_t)ss);
}
static void put_project(void)
{
    w_put(&prj, PRE_SONG);
    uint16_t rows = 0;
    for (int r = 0; r < FM8_SONG_ROWS; r++)
        for (int t = 0; t < FM8_TRACKS; t++) if (prj.song[r][t] != FM8_NONE) rows = (uint16_t)(r + 1);
    w_put(&rows, 2);
    w_put(prj.song, (uint32_t)rows * FM8_TRACKS);
    for (int k = 0; k < S_KINDS; k++) {
        uint8_t bm[32];
        memset(bm, 0, sizeof bm);
        for (int i = 0; i < S_N[k]; i++)
            if (memcmp(item(k, i), fresh(k, i), S_SIZE[k])) bm[i >> 3] |= (uint8_t)(1u << (i & 7));
        w_put(bm, (uint32_t)(S_N[k] + 7) / 8);
        for (int i = 0; i < S_N[k]; i++) if (bm[i >> 3] >> (i & 7) & 1) put_item(k, i);
    }
    uint8_t n = prj.n_maps > FM8_MAPS ? FM8_MAPS : prj.n_maps;   /* the MIDI mappings: a count, and the used ones */
    w_put(&n, 1);
    w_put(prj.maps, (uint32_t)n * sizeof(fm8_map_t));
}
uint32_t save_size(void)
{
    memset(&w, 0, sizeof w);
    put_project();
    return w.n;
}

/* ---- reading: from r.addr, r.left bytes ---- */
static struct { uint32_t addr, left; uint16_t pos, have; uint8_t err; } r;
static void r_start(uint32_t addr, uint32_t len) { r.addr = addr; r.left = len; r.pos = r.have = 0; r.err = 0; }
static void r_get(void *d, uint32_t n)  /* d NULL: skipped */
{
    uint8_t *o = d;
    while (n) {
        if (r.pos == r.have) {
            uint32_t k = r.left < 256u ? r.left : 256u;
            if (!k || plat_flash_read(r.addr, pg, k)) { r.err = 1; return; }
            r.addr += k; r.left -= k; r.pos = 0; r.have = (uint16_t)k;
        }
        uint32_t k = (uint32_t)(r.have - r.pos);
        if (k > n) k = n;
        if (o) { memcpy(o, pg + r.pos, k); o += k; }
        r.pos = (uint16_t)(r.pos + k); n -= k;
    }
}
static int r_end(void) { return !r.err && r.pos == r.have && !r.left; }
static void get_item(int k, int i, int apply)   /* (apply: over model_new's, so the steps left out are right) */
{
    int ss = step_size(k);
    if (!ss) { r_get(apply ? item(k, i) : NULL, S_SIZE[k]); return; }
    uint16_t m = 0;
    r_get(&m, 2);
    for (int j = 0; j < FM8_STEPS && !r.err; j++) if (m >> j & 1) r_get(apply ? item(k, i) + j * ss : NULL, (uint32_t)ss);
}
static int get_project(int apply)       /* (apply 0: a dry run (nothing changes)) */
{
    uint16_t rows;
    r_get(apply ? (void *)&prj : NULL, PRE_SONG);
    r_get(&rows, 2);
    if (r.err || rows > FM8_SONG_ROWS) return -1;
    r_get(apply ? (void *)prj.song : NULL, (uint32_t)rows * FM8_TRACKS);
    for (int k = 0; k < S_KINDS; k++) {
        uint8_t bm[32];
        r_get(bm, (uint32_t)(S_N[k] + 7) / 8);
        if (r.err) return -1;
        for (int i = 0; i < S_N[k]; i++) if (bm[i >> 3] >> (i & 7) & 1) get_item(k, i, apply);
    }
    uint8_t n = 0;
    r_get(&n, 1);
    if (r.err || n > FM8_MAPS) return -1;
    r_get(apply ? (void *)prj.maps : NULL, (uint32_t)n * sizeof(fm8_map_t));
    if (apply) prj.n_maps = n;
    return r_end() ? 0 : -1;
}

/* ---- the copies ---- */
static int8_t copy_slot[COPIES];        /* a whole copy's slot, or -1 */
static uint32_t copy_seq[COPIES];
static hdr_t hdr;
static int read_hdr(int c)              /* 1: copy c's header is whole and right (hdr) */
{
    if (plat_flash_read(copy_at(c), &hdr, sizeof hdr)) return 0;
    if (memcmp(hdr.magic, "FM8P", 4) || hdr.slot >= SAVE_SLOTS || hdr.len > COPY_BYTES - 256u) return 0;
    return crc_upd(0, (const uint8_t *)&hdr, offsetof(hdr_t, hcrc)) == hdr.hcrc;
}
static void scan(void)
{
    for (int c = 0; c < COPIES; c++) {
        copy_slot[c] = -1;
        if (read_hdr(c)) { copy_slot[c] = (int8_t)hdr.slot; copy_seq[c] = hdr.seq; }
    }
}
static int newest(int slot)             /* the copy that counts for slot, or -1 */
{
    int best = -1;
    for (int c = 0; c < COPIES; c++)
        if (copy_slot[c] == slot && (best < 0 || (int32_t)(copy_seq[c] - copy_seq[best]) > 0)) best = c;
    return best;
}
static int loadable(void) { return hdr.format == FORMAT && hdr.layout == layout(); }

void save_scan(save_slot_t out[SAVE_SLOTS])
{
    scan();
    for (int s = 0; s < SAVE_SLOTS; s++) {
        int c = newest(s);
        memset(&out[s], 0, sizeof out[s]);
        if (c < 0 || !read_hdr(c)) continue;
        out[s].used = 1;
        out[s].ok = (uint8_t)loadable();
        memcpy(out[s].name, hdr.name, FM8_NAME);
        out[s].name[FM8_NAME - 1] = 0;
    }
}

int save_write(int slot)
{
    if (slot < 0 || slot >= SAVE_SLOTS) return SAVE_E_FLASH;
    uint32_t n = save_size();
    if (n > COPY_BYTES - 256u) return SAVE_E_BIG;
    scan();
    uint32_t seq = 0;
    int used[COPIES];
    for (int c = 0; c < COPIES; c++) { used[c] = 0; if (copy_slot[c] >= 0 && (int32_t)(copy_seq[c] - seq) >= 0) seq = copy_seq[c]; }
    for (int s = 0; s < SAVE_SLOTS; s++) { int c = newest(s); if (c >= 0) used[c] = 1; }
    int to = -1;
    for (int c = 0; c < COPIES && to < 0; c++) if (!used[c]) to = c;
    if (to < 0) return SAVE_E_FLASH;    /* (cannot be: 25 copies, 24 slots) */
    uint32_t base = copy_at(to);
    for (uint32_t b = 0; b < (256u + n + 4095u) / 4096u; b++)
        if (plat_flash_erase(base + b * 4096u)) return SAVE_E_FLASH;
    memset(&w, 0, sizeof w);
    w.out = 1; w.addr = base + 256u;
    put_project();
    w_flush();
    if (w.err || w.n != n) return SAVE_E_FLASH;
    /* read back: the bytes as written */
    uint32_t crc = 0;
    for (uint32_t at = 0; at < n; at += 256u) {
        uint32_t k = n - at < 256u ? n - at : 256u;
        if (plat_flash_read(base + 256u + at, pg, k)) return SAVE_E_FLASH;
        crc = crc_upd(crc, pg, k);
    }
    if (crc != w.crc) return SAVE_E_FLASH;
    memset(&hdr, 0, sizeof hdr);
    memcpy(hdr.magic, "FM8P", 4);
    hdr.format = FORMAT; hdr.slot = (uint8_t)slot;
    hdr.seq = seq + 1; hdr.len = n; hdr.crc = crc; hdr.layout = layout();
    memcpy(hdr.name, prj.name, FM8_NAME);
    hdr.name[FM8_NAME - 1] = 0;
    hdr.hcrc = crc_upd(0, (const uint8_t *)&hdr, offsetof(hdr_t, hcrc));
    memcpy(pg, &hdr, sizeof hdr);
    if (plat_flash_prog(base, pg, sizeof hdr) || !read_hdr(to) || hdr.seq != seq + 1) return SAVE_E_FLASH;
    /* the slot's older copies: no longer needed (should this fail, the new one still counts: its number is higher) */
    for (int c = 0; c < COPIES; c++) if (c != to && copy_slot[c] == slot) plat_flash_erase(copy_at(c));
    cur_slot = slot;
    return SAVE_OK;
}

int save_delete(int slot)               /* every copy of slot: its first block erased (its header gone) */
{
    if (slot < 0 || slot >= SAVE_SLOTS) return SAVE_E_NONE;
    scan();
    int rc = SAVE_OK;
    for (int c = 0; c < COPIES; c++) if (copy_slot[c] == slot && plat_flash_erase(copy_at(c))) rc = SAVE_E_FLASH;
    if (cur_slot == slot) cur_slot = -1;
    return rc;
}

void save_wipe(void)                    /* every copy, every slot (FACTORY RESET): the projects' whole region */
{
    for (int c = 0; c < COPIES; c++) plat_flash_erase(copy_at(c));
    memset(copy_slot, -1, sizeof copy_slot);
    cur_slot = -1;
}

int save_load(int slot)
{
    if (slot < 0 || slot >= SAVE_SLOTS) return SAVE_E_NONE;
    scan();
    int c = newest(slot);
    if (c < 0 || !read_hdr(c)) {
        /* Empty slot: create a new project */
        model_new();
        cur_slot = slot;
        return SAVE_OK;
    }
    if (!loadable()) return SAVE_E_FORMAT;
    uint32_t base = copy_at(c) + 256u, len = hdr.len, crc = 0;
    for (uint32_t at = 0; at < len; at += 256u) {
        uint32_t k = len - at < 256u ? len - at : 256u;
        if (plat_flash_read(base + at, pg, k)) return SAVE_E_BAD;
        crc = crc_upd(crc, pg, k);
    }
    if (crc != hdr.crc) return SAVE_E_BAD;
    r_start(base, len);
    if (get_project(0)) return SAVE_E_BAD;
    model_new();
    r_start(base, len);
    if (get_project(1)) { model_new(); return SAVE_E_BAD; }   /* (cannot be: the dry run passed) */
    cur_slot = slot;
    return SAVE_OK;
}

int save_boot(void)
{
    scan();
    int best = -1;
    for (int c = 0; c < COPIES; c++) {
        if (copy_slot[c] < 0 || newest(copy_slot[c]) != c || !read_hdr(c) || !loadable()) continue;
        if (best < 0 || (int32_t)(copy_seq[c] - copy_seq[best]) > 0) best = c;
    }
    if (best < 0) return -1;
    int slot = copy_slot[best];
    return save_load(slot) == SAVE_OK ? slot : -1;
}

int save_current(void) { return cur_slot; }

/* ---- the instruments' library ----
 * 0xD7000-0xE0000: 9 blocks of 4 KB, 8 groups of 15 instruments and one block always free. A block: its first page
 * the header (magic "FM8I", the group, a sequence number, the CRC of the 15 pages after it, the layout), then an
 * instrument a page. Saving one: the group's block copied page by page to the free block with the one page new, read
 * back, the header written last, then the old block erased: a cut leaves the old block, which still counts. */
#define IB_AT 0xD7000u
#define IB_BLOCKS 9
#define IB_PER 15
#define IB_GROUPS (INST_SLOTS / IB_PER)
typedef struct {
    char magic[4];                      /* "FM8I" */
    uint8_t format, group, rsv[2];
    uint32_t seq, crc, layout;
    uint32_t hcrc;
} ihdr_t;
typedef struct {
    uint8_t used, rsv[3];
    fm8_inst_t inst;
    fm8_table_t table;
} ientry_t;
_Static_assert(sizeof(ientry_t) <= 256, "an instrument and its table fit a page");
_Static_assert(0x93000u + 17u * COPY_BYTES <= IB_AT && IB_AT + IB_BLOCKS * 4096u <= 0xE0000u,
               "the library between the projects' copies and the update's staging");

static uint32_t ib_at(int b) { return IB_AT + (uint32_t)b * 4096u; }
static uint32_t ilayout(void)
{
    const uint32_t L[] = { sizeof(ientry_t), sizeof(fm8_inst_t), sizeof(fm8_table_t) };
    return crc_upd(0, (const uint8_t *)L, sizeof L);
}
static int8_t ib_group[IB_BLOCKS];      /* a whole block's group, or -1 */
static uint32_t ib_seq[IB_BLOCKS];
static ihdr_t ih;
static int ib_read_hdr(int b)           /* 1: block b whole and right (ih) */
{
    if (plat_flash_read(ib_at(b), &ih, sizeof ih)) return 0;
    if (memcmp(ih.magic, "FM8I", 4) || ih.group >= IB_GROUPS || ih.format != IFORMAT || ih.layout != ilayout()) return 0;
    if (crc_upd(0, (const uint8_t *)&ih, offsetof(ihdr_t, hcrc)) != ih.hcrc) return 0;
    uint32_t crc = 0;
    for (int j = 1; j <= IB_PER; j++) {
        if (plat_flash_read(ib_at(b) + (uint32_t)j * 256u, pg, 256u)) return 0;
        crc = crc_upd(crc, pg, 256u);
    }
    return crc == ih.crc;
}
static void ib_scan(void)
{
    for (int b = 0; b < IB_BLOCKS; b++) {
        ib_group[b] = -1;
        if (ib_read_hdr(b)) { ib_group[b] = (int8_t)ih.group; ib_seq[b] = ih.seq; }
    }
}
static int ib_newest(int g)
{
    int best = -1;
    for (int b = 0; b < IB_BLOCKS; b++)
        if (ib_group[b] == g && (best < 0 || (int32_t)(ib_seq[b] - ib_seq[best]) > 0)) best = b;
    return best;
}
static ientry_t ie;                     /* (static: no large stack frame) */
static int ib_entry(int slot)           /* slot's entry into ie: 1 used */
{
    int b = ib_newest(slot / IB_PER);
    if (b < 0 || plat_flash_read(ib_at(b) + (uint32_t)(slot % IB_PER + 1) * 256u, &ie, sizeof ie)) return 0;
    return ie.used == 1;
}

void inst_lib_scan(inst_slot_t out[INST_SLOTS])
{
    ib_scan();
    for (int s = 0; s < INST_SLOTS; s++) {
        memset(&out[s], 0, sizeof out[s]);
        if (!ib_entry(s)) continue;
        out[s].used = 1;
        out[s].type = ie.inst.type;
        memcpy(out[s].name, ie.inst.name, FM8_NAME);
        out[s].name[FM8_NAME - 1] = 0;
    }
}

int inst_lib_delete(int slot) { return inst_lib_write(slot, -1); }
int inst_lib_write(int slot, int inst)  /* (inst -1: the slot emptied) */
{
    if (slot < 0 || slot >= INST_SLOTS || inst < -1 || inst >= FM8_INSTS) return SAVE_E_FLASH;
    ib_scan();
    int g = slot / IB_PER, old = ib_newest(g), used[IB_BLOCKS];
    uint32_t seq = 0;
    for (int b = 0; b < IB_BLOCKS; b++) { used[b] = 0; if (ib_group[b] >= 0 && (int32_t)(ib_seq[b] - seq) >= 0) seq = ib_seq[b]; }
    for (int k = 0; k < IB_GROUPS; k++) { int b = ib_newest(k); if (b >= 0) used[b] = 1; }
    int to = -1;
    for (int b = 0; b < IB_BLOCKS && to < 0; b++) if (!used[b]) to = b;
    if (to < 0 || plat_flash_erase(ib_at(to))) return SAVE_E_FLASH;
    for (int j = 1; j <= IB_PER; j++) {
        if (j == slot % IB_PER + 1) {
            if (inst < 0) continue;     /* (deleted: the page stays erased) */
            memset(pg, 0xFF, sizeof pg);
            memset(&ie, 0, sizeof ie);
            ie.used = 1;
            ie.inst = prj.insts[inst];
            ie.table = prj.tables[inst];
            memcpy(pg, &ie, sizeof ie);
        } else if (old < 0 || plat_flash_read(ib_at(old) + (uint32_t)j * 256u, pg, 256u)) {
            if (old >= 0) return SAVE_E_FLASH;
            continue;                   /* (no old block: the page stays erased) */
        }
        int blank = 1;
        for (int i = 0; i < 256 && blank; i++) blank = pg[i] == 0xFF;
        if (!blank && plat_flash_prog(ib_at(to) + (uint32_t)j * 256u, pg, 256u)) return SAVE_E_FLASH;
    }
    uint32_t crc = 0;
    for (int j = 1; j <= IB_PER; j++) {
        if (plat_flash_read(ib_at(to) + (uint32_t)j * 256u, pg, 256u)) return SAVE_E_FLASH;
        crc = crc_upd(crc, pg, 256u);
    }
    memset(&ih, 0, sizeof ih);
    memcpy(ih.magic, "FM8I", 4);
    ih.format = IFORMAT; ih.group = (uint8_t)g; ih.seq = seq + 1; ih.crc = crc; ih.layout = ilayout();
    ih.hcrc = crc_upd(0, (const uint8_t *)&ih, offsetof(ihdr_t, hcrc));
    memcpy(pg, &ih, sizeof ih);
    if (plat_flash_prog(ib_at(to), pg, sizeof ih) || !ib_read_hdr(to) || ih.seq != seq + 1) return SAVE_E_FLASH;
    for (int b = 0; b < IB_BLOCKS; b++) if (b != to && ib_group[b] == g) plat_flash_erase(ib_at(b));
    return SAVE_OK;
}

int inst_lib_peek(int slot, fm8_inst_t *out)
{
    if (slot < 0 || slot >= INST_SLOTS || !ib_entry(slot) || ie.inst.type >= IT_COUNT) return SAVE_E_NONE;
    *out = ie.inst;
    return SAVE_OK;
}

int inst_lib_load(int slot, int inst)
{
    if (slot < 0 || slot >= INST_SLOTS || inst < 0 || inst >= FM8_INSTS) return SAVE_E_NONE;
    ib_scan();
    if (!ib_entry(slot)) return SAVE_E_NONE;
    if (ie.inst.type >= IT_COUNT) return SAVE_E_BAD;
    prj.insts[inst] = ie.inst;
    prj.tables[inst] = ie.table;
    return SAVE_OK;
}

void inst_lib_wipe(void)                /* every block (FACTORY RESET): the library's whole region */
{
    for (int b = 0; b < IB_BLOCKS; b++) plat_flash_erase(ib_at(b));
    memset(ib_group, -1, sizeof ib_group);
}
