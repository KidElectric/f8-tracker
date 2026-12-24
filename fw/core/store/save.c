/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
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
 * What (format 15 on): a stream of tagged records, each a tag (2 bytes), a length (2 bytes) and that many bytes. A
 * load starts from model_new's project, applies the records it knows and steps over the ones it does not; a record
 * shorter than this firmware's (an older save) leaves the rest at its default, a longer one (a newer save) has its
 * end ignored. So a setting added, an array grown or a field dropped does not retire anybody's saves, and an older
 * firmware loads a newer save less what it does not know. What is written: every setting before the song a record
 * of its own (PRJ_F: a frozen id each); the scales and the chords; the song up to its last row used, 32 rows a
 * record; each chain, phrase, table, groove and instrument that differs from model_new's (a phrase or table: its
 * steps that differ); the MIDI mappings, each naming its setting by those ids, not by where it lives in RAM.
 * Everything a byte stores by number is a number that stays: the FX commands through CMD_OF_ID (their order in
 * model.h's enum is free to change; a new command is added to the END of CMD_OF_ID), and the enums model.h marks
 * "saved: append only". What a byte MEANS changing (a parameter's scale, a layout over inst.p) is the one thing
 * this does not absorb: then REVISION moves, and the load converts the older ones -- never a silent wipe.
 * fw/tests/save_golden.bin, a save made 2026-11-25, must load to save_test's golden project in every later build.
 * Byte by byte throughout: a record's fields are at any address, and the FM-1 faults on a misaligned read.
 * (Formats 1-14 were the project's memory written as is, retired by any change: those saves are not loaded.)
 *
 * A load checks the copy whole (its CRC, then a dry run of the reading) before it touches prj: a bad copy leaves
 * the project as it was. One 256-byte page buffer, static: nothing large on the stack. */
#include <stddef.h>
#include <string.h>
#include "plat.h"
#include "save.h"
#include "bank.h"
#include "settings.h"

#define COPY_BYTES 0x4000u
#define COPIES 23
#define FORMAT 15                       /* the tagged stream (1-14: the RAM's image, a layout hash; retired) */
#define REVISION 4                      /* what the stream's bytes mean: moves only with a converter (hdr.rsv[0]):
                                         * 2, 2026-11-25: the LFO's ten shapes count FREQ in steps, the T ones
                                         * (new) in ticks -- a REVISION 1 save's LFOs become their T shapes;
                                         * 3, 2026-11-26: MIDI OUT's p[MP_SCALE] (it was unused) is its chords'
                                         * scale -- an older one's becomes the track's, as it counted then;
                                         * 4, 2026-11-26: HYPERSYN's and MIDI OUT's SCALE in the M8's numbering,
                                         * 00 the track's and 01-10 the song's 00-0F (they were 00-0F the slots,
                                         * 10 the track's) */
/* the instrument library: 12 on, an entry the same tagged records (11 and before: the RAM's image) */
#define IFORMAT 12
#define IREVISION 4                     /* the library's REVISION (ih.rsv[0]; 0 reads as 1): as REVISION */

/* Copies 0-13 are 0x93000-0xCB000, the sample bank's region (bank.h). Until the bank claims it a save may still go
 * there, but to a free copy from 14 on first, so it holds as few as can be when the bank does; once claimed, those
 * copies are neither read nor written (save_region_free moved what was there) */
#define BANK_COPIES 14
static uint32_t copy_at(int c) { return c < 17 ? 0x93000u + (uint32_t)c * COPY_BYTES : 0xE5000u + (uint32_t)(c - 17) * COPY_BYTES; }

typedef struct {
    char magic[4];                      /* "FM8P" */
    uint8_t format, slot, rsv[2];
    uint32_t seq, len, crc, layout;
    char name[F8_NAME];
    uint32_t hcrc;                      /* the bytes before it */
} hdr_t;

/* The held song (save_hold): the project as it was when a preview of another began, in the one free copy, under the
 * header slot SAVE_SLOTS_ALL -- past every slot the lists show, so it is never listed, loaded as a slot or sent
 * to the page. hdr.rsv[1] is the slot that was open, plus one (0: none). While it exists it counts as a slot for
 * the free copy (nothing else is written over it), and a boot finds it and gives it back (save_recovered). */
#define HOLD_SLOT SAVE_SLOTS_ALL

static uint8_t pg[256];                 /* the page being written or read */
static int cur_slot = -1;
static uint8_t recovered;

static uint32_t crc_upd(uint32_t c, const uint8_t *p, uint32_t n)
{
    c = ~c;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = c & 1u ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    }
    return ~c;
}

/* ---- what model_new leaves (save_test checks these against it) ---- */
static union { f8_chain_t c; f8_phrase_t p; f8_table_t t; f8_groove_t g; f8_inst_t i; uint8_t b[256]; } scratch;
enum { S_CHAIN, S_PHRASE, S_TABLE, S_GROOVE, S_INST, S_KINDS };
static const uint16_t S_N[S_KINDS] = { F8_CHAINS, F8_PHRASES, F8_TABLES, F8_GROOVES, F8_INSTS };
static const uint16_t S_SIZE[S_KINDS] = { sizeof(f8_chain_t), sizeof(f8_phrase_t), sizeof(f8_table_t),
                                          sizeof(f8_groove_t), sizeof(f8_inst_t) };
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
    case S_CHAIN: memset(scratch.c.phrase, F8_NONE, F8_STEPS); break;
    case S_PHRASE:
        for (int s = 0; s < F8_STEPS; s++) scratch.p.s[s].note = scratch.p.s[s].vel = scratch.p.s[s].inst = F8_NONE;
        break;
    case S_TABLE: for (int s = 0; s < F8_STEPS; s++) scratch.t.s[s].vel = F8_NONE; break;
    case S_GROOVE: memset(scratch.g.t, F8_NONE, F8_STEPS); scratch.g.t[0] = scratch.g.t[1] = 6; break;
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
static struct { uint32_t n, crc, addr, cap; uint16_t fill; uint8_t out, err; uint8_t *mem; } w;   /* (mem: into memory) */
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
    if (w.mem) {
        if (w.n > w.cap) { w.err = 1; return; }
        memcpy(w.mem + w.n - n, s, n);
        return;
    }
    while (n) {
        uint32_t k = 256u - w.fill;
        if (k > n) k = n;
        memcpy(pg + w.fill, s, k);
        w.fill = (uint16_t)(w.fill + k); s += k; n -= k;
        if (w.fill == 256u) w_flush();
    }
}
/* ---- what the stream stores by number ----
 * The FX commands: a command's id in a save is its place in CMD_OF_ID, frozen 2026-11-25 as the enum stood. The
 * enum may be reordered at will (its blocks are the help's); a new command is added to the END of this list, never
 * between, and none is ever removed (a retired one stays, so its id is not reused). An id this firmware does not
 * know (a newer save's) loads as no command. save_test checks every command has one id, and one only. */
static const uint8_t CMD_OF_ID[] = {
    FX_NONE, FX_ARP, FX_CHA, FX_DEL, FX_GRV, FX_HOP, FX_KIL, FX_RND, FX_RNL, FX_RET, FX_REP, FX_NTH, FX_PSL, FX_PBN,
    FX_PVB, FX_PVX, FX_SNG, FX_SED, FX_TBL, FX_THO, FX_TIC, FX_TBX, FX_TPO, FX_TSP, FX_OFF, FX_GGR, FX_RTO, FX_RMX,
    FX_ARC, FX_SCA, FX_SCG, FX_CHD, FX_ADD, FX_CRD, FX_VMV, FX_VT1, FX_VT2, FX_VT3, FX_VT4, FX_VT5, FX_VT6, FX_VT7,
    FX_VT8, FX_VMX, FX_VDE, FX_VRE, FX_XMT, FX_XMM, FX_XMF, FX_XMW, FX_XMR, FX_XDT, FX_XDF, FX_XDW, FX_XDR, FX_XRS,
    FX_XRD, FX_XRM, FX_XRF, FX_XRW, FX_XRZ, FX_DJC, FX_DJR, FX_DJT, FX_VOL, FX_PIT, FX_FIN, FX_CUT, FX_RES, FX_AMP,
    FX_LIM, FX_PAN, FX_DRY, FX_CHO, FX_DEL_SEND, FX_REV, FX_FLT, FX_MOD0, FX_MOD0 + 1, FX_MOD0 + 2, FX_MOD0 + 3,
    FX_MOD0 + 4, FX_MOD0 + 5, FX_MOD0 + 6, FX_MOD0 + 7, FX_MOD0 + 8, FX_MOD0 + 9, FX_MOD0 + 10, FX_MOD0 + 11,
    FX_MOD0 + 12, FX_MOD0 + 13, FX_MOD0 + 14, FX_MOD0 + 15, FX_MOD0 + 16, FX_MOD0 + 17, FX_MOD0 + 18, FX_MOD0 + 19,
    FX_MOD0 + 20, FX_MOD0 + 21, FX_MOD0 + 22, FX_MOD0 + 23, FX_MOD0 + 24, FX_MOD0 + 25, FX_MOD0 + 26, FX_MOD0 + 27,
    FX_MOD0 + 28, FX_MOD0 + 29, FX_MOD0 + 30, FX_MOD0 + 31, FX_SHP, FX_SIZ, FX_MUL, FX_WRP, FX_MIR, FX_ALG, FX_FM1,
    FX_FM2, FX_FM3, FX_FM4, FX_FMA, FX_FMB, FX_FMC, FX_FMD, FX_PLY, FX_STA, FX_LOP, FX_LEN, FX_SLI, FX_DEG, FX_CCA,
    FX_CCB, FX_CCC, FX_CCD, FX_CCE, FX_CCF, FX_CCG, FX_CCH, FX_CCI, FX_CCJ, FX_PGM, FX_MSH, FX_TIM, FX_COL, FX_RDX,
    FX_DMD, FX_DDC, FX_DTN, FX_DEX, FX_DLV, FX_HSF, FX_HSW, FX_HWD, FX_HSB, FX_ROT,
    FX_RTG, FX_RVR, FX_GTG, FX_BND, FX_OCT, FX_SCU, FX_FLS, FX_SMX,      /* (the recorded performance: new ids at the END, as always) */
};
_Static_assert(sizeof CMD_OF_ID <= 256, "a command id is a byte");
static uint8_t id_of_cmd[FX_COUNT];
static uint8_t ids_made;
static void ids_make(void)
{
    if (ids_made) return;
    memset(id_of_cmd, 0, sizeof id_of_cmd);
    for (unsigned i = 1; i < sizeof CMD_OF_ID; i++) if (CMD_OF_ID[i] < FX_COUNT) id_of_cmd[CMD_OF_ID[i]] = (uint8_t)i;
    ids_made = 1;
}
static uint8_t cmd_id(uint8_t cmd) { ids_make(); return cmd < FX_COUNT ? id_of_cmd[cmd] : 0; }
static uint8_t cmd_of(uint8_t id) { return id < sizeof CMD_OF_ID ? CMD_OF_ID[id] : (uint8_t)FX_NONE; }
int save_cmd_id(int cmd) { return cmd >= 0 && cmd < FX_COUNT ? cmd_id((uint8_t)cmd) : 0; }   /* (save_test) */
int save_cmd_of(int id) { return id >= 0 && id < 256 ? cmd_of((uint8_t)id) : FX_NONE; }

/* The records' tags. Frozen: a tag keeps its meaning for good; a new kind of record takes a new one. */
enum { T_PRJ = 0x0100,                  /* + PRJ_F's id: a setting before the song */
       T_SCALE = 0x0200, T_CHORD, T_SONG, T_CHAIN, T_PHRASE, T_TABLE, T_GROOVE, T_INST, T_MAP };
/* The settings before the song, a record each: its id (frozen, never reused), where it is and its size. A record is
 * the setting's bytes as they are (multi-byte ones little-endian, as both CPUs are), so one that grows keeps its
 * first bytes' meaning; a load copies what fits and leaves the rest at model_new's. A new setting: a new id here.
 * (fx_p a record an effect, so FXP_COUNT may grow.) */
typedef struct { uint8_t id; uint16_t off, size; } pfield_t;
#define PF(id, m) { id, (uint16_t)offsetof(f8_project_t, m), (uint16_t)sizeof(((f8_project_t *)0)->m) }
static const pfield_t PRJ_F[] = {
    PF(1, name), PF(2, tempo), PF(3, transpose), PF(4, quantize), PF(5, clock_out), PF(6, vol_main),
    PF(7, vol_track), PF(8, vol_cho), PF(9, vol_del), PF(10, vol_rev), PF(11, lim), PF(12, djf), PF(13, ott),
    PF(14, soft_clip), PF(15, lim_atk), PF(16, lim_rel), PF(17, dj_res), PF(18, dj_type), PF(19, eq_gain),
    PF(20, eq_freq), PF(21, eq_q), PF(22, eq_type), PF(23, eq_mode), PF(24, midi_sync_in), PF(25, midi_rec_chan),
    PF(26, midi_rec_vel), PF(27, midi_rec_del), PF(28, midi_map_chan), PF(29, midi_cue_chan), PF(30, midi_ch),
    PF(31, midi_tinst), PF(32, midi_tpg), PF(33, midi_tmode), PF(34, fx_p[FXE_MOD]), PF(35, fx_p[FXE_DEL]),
    PF(36, fx_p[FXE_REV]), PF(37, key), PF(38, scale), PF(39, ott_time), PF(40, ott_color),
    PF(41, key_base),
};
#define N_PRJ_F (sizeof PRJ_F / sizeof PRJ_F[0])
/* An instrument's settings and a scale's, by id: only for naming a MIDI mapping's target (the instrument record
 * itself is positional, below). Frozen as PRJ_F's. */
#define IF(id, m) { id, (uint16_t)offsetof(f8_inst_t, m), (uint16_t)sizeof(((f8_inst_t *)0)->m) }
static const pfield_t INST_F[] = {
    IF(1, type), IF(2, name), IF(3, transp), IF(4, tic), IF(5, p), IF(6, filter), IF(7, cutoff), IF(8, res),
    IF(9, amp), IF(10, lim), IF(11, pan), IF(12, dry), IF(13, cho), IF(14, del), IF(15, rev),
    IF(16, mod[0]), IF(17, mod[1]), IF(18, mod[2]), IF(19, mod[3]),
};
#define SF(id, m) { id, (uint16_t)offsetof(f8_scale_t, m), (uint16_t)sizeof(((f8_scale_t *)0)->m) }
static const pfield_t SCALE_F[] = { SF(1, name), SF(2, en), SF(3, det) };
const uint8_t *save_prj_covered(uint32_t *n);   /* (save_test: the bytes before the song PRJ_F and the rest cover) */

/* The records below write these structs a field at a time, in order. A field added to one of them is LOST from
 * every save until it is written too: these sizes are the reminder -- add the field at the END of its record
 * (enc_ and dec_ alike), then the size here. */
#define SAVED_AS(t, n) _Static_assert(sizeof(t) == (n), #t " changed: add the new field at the END of its record in " \
                                      "save.c (its enc_ and dec_), then this size -- or it is not saved")
SAVED_AS(f8_inst_t, 89); SAVED_AS(f8_mod_t, 8); SAVED_AS(f8_step_t, 9); SAVED_AS(f8_tstep_t, 8);
SAVED_AS(f8_scale_t, 48); SAVED_AS(f8_chain_t, 32); SAVED_AS(f8_groove_t, 16); SAVED_AS(f8_map_t, 8);

/* ---- a record, built in rec[] and then written ---- */
static uint8_t rec[320];
static uint32_t rn;
static void b1(uint32_t v) { if (rn < sizeof rec) rec[rn] = (uint8_t)v; rn++; }
static void b2(uint32_t v) { b1(v); b1(v >> 8); }
static void bn(const void *d, uint32_t n) { const uint8_t *p = d; while (n--) b1(*p++); }
static void barr(const void *d, uint32_t n) { b1(n); bn(d, n); }   /* an array: its length, then it */
static void rec_put(uint32_t tag)
{
    uint8_t h[4] = { (uint8_t)tag, (uint8_t)(tag >> 8), (uint8_t)rn, (uint8_t)(rn >> 8) };
    if (rn > sizeof rec) { w.err = 1; rn = 0; return; }   /* (cannot be: every record is sized under it) */
    w_put(h, 4);
    w_put(rec, rn);
    rn = 0;
}

static void enc_steps(int k, int i)     /* a phrase or table: its steps that differ from model_new's */
{
    const int ss = k == S_PHRASE ? (int)sizeof(f8_step_t) : (int)sizeof(f8_tstep_t);
    const uint8_t *f = fresh(k, i), *it = item(k, i);
    uint16_t m = 0;
    for (int j = 0; j < F8_STEPS; j++) if (memcmp(it + j * ss, f + j * ss, (size_t)ss)) m = (uint16_t)(m | 1u << j);
    b1((uint32_t)i); b1(F8_STEPS); b1(3); b2(m);   /* the number, the steps, the FX columns, which steps follow */
    for (int j = 0; j < F8_STEPS; j++) {
        if (!(m >> j & 1)) continue;
        const f8_fx_t *fx;
        if (k == S_PHRASE) { const f8_step_t *s = &prj.phrases[i].s[j]; b1(s->note); b1(s->vel); b1(s->inst); fx = s->fx; }
        else { const f8_tstep_t *s = &prj.tables[i].s[j]; b1(s->n); b1(s->vel); fx = s->fx; }
        for (int c = 0; c < 3; c++) { b1(cmd_id(fx[c].cmd)); b1(fx[c].val); }
    }
}
static void enc_inst(int i, const f8_inst_t *in)   /* positional, every field: new ones only ever at the end */
{
    b1((uint32_t)i); b1(in->type); barr(in->name, F8_NAME); b1(in->transp); b1(in->tic); barr(in->p, sizeof in->p);
    b1(in->filter); b1(in->cutoff); b1(in->res); b1(in->amp); b1(in->lim); b1(in->pan); b1(in->dry);
    b1(in->cho); b1(in->del); b1(in->rev);
    b1(4); b1(sizeof(f8_mod_t));
    for (int s = 0; s < 4; s++) bn(&in->mod[s], sizeof(f8_mod_t));   /* (eight bytes, type .. src, in order) */
}
/* a MIDI mapping's setting, named by ids: area 1 a setting before the song (PRJ_F's id), 2 an instrument's (its
 * number, INST_F's id), 3 a scale's (its number, SCALE_F's id); and the byte within it. 0: none of those. */
static int map_name(uint32_t off, uint8_t *area, uint8_t *num, uint16_t *id, uint16_t *el)
{
    for (unsigned f = 0; f < N_PRJ_F; f++)
        if (off >= PRJ_F[f].off && off < (uint32_t)PRJ_F[f].off + PRJ_F[f].size) {
            *area = 1; *num = 0; *id = PRJ_F[f].id; *el = (uint16_t)(off - PRJ_F[f].off); return 1;
        }
    const uint32_t io = offsetof(f8_project_t, insts), so = offsetof(f8_project_t, scales);
    const pfield_t *F = 0; unsigned nf = 0; uint32_t base = 0, sz = 0;
    if (off >= io && off < io + sizeof prj.insts) { *area = 2; base = io; sz = sizeof(f8_inst_t); F = INST_F; nf = sizeof INST_F / sizeof *INST_F; }
    else if (off >= so && off < so + sizeof prj.scales) { *area = 3; base = so; sz = sizeof(f8_scale_t); F = SCALE_F; nf = 3; }
    else return 0;
    uint32_t n = (off - base) / sz, o = (off - base) % sz;
    for (unsigned f = 0; f < nf; f++)
        if (o >= F[f].off && o < (uint32_t)F[f].off + F[f].size) {
            *num = (uint8_t)n; *id = F[f].id; *el = (uint16_t)(o - F[f].off); return 1;
        }
    return 0;
}
static void put_project(void)
{
    for (unsigned f = 0; f < N_PRJ_F; f++) { bn((const uint8_t *)&prj + PRJ_F[f].off, PRJ_F[f].size); rec_put(T_PRJ + PRJ_F[f].id); }
    /* the scales and the chords that differ from the factory's (a load starts from those: model_new) */
    for (int i = 0; i < 16; i++) {
        static f8_scale_t fac;                   /* (compared with a copy: the song plays on while it saves --
                                                  * the audio reads the scales and chords, never altered here) */
        memset(&fac, 0, sizeof fac); model_scale_factory(i, &fac);
        if (!memcmp(&fac, &prj.scales[i], sizeof fac)) continue;
        const f8_scale_t *sc = &prj.scales[i];
        b1((uint32_t)i); barr(sc->name, F8_NAME); barr(sc->en, 12); barr(sc->det, sizeof sc->det);
        rec_put(T_SCALE);
    }
    for (int i = 0; i < F8_CHORDS; i++) {
        int8_t fac[F8_CHORD_N];
        model_chord_factory(i, fac);
        if (!memcmp(fac, prj.chords[i], sizeof fac)) continue;
        b1((uint32_t)i); barr(prj.chords[i], F8_CHORD_N); rec_put(T_CHORD);
    }
    int rows = 0;
    for (int r = 0; r < F8_SONG_ROWS; r++)
        for (int t = 0; t < F8_TRACKS; t++) if (prj.song[r][t] != F8_NONE) rows = r + 1;
    for (int r0 = 0; r0 < rows; r0 += 32) {             /* the song: 32 rows a record (the first row, the tracks) */
        int n = rows - r0 < 32 ? rows - r0 : 32;
        b1((uint32_t)r0); b1(F8_TRACKS); bn(prj.song[r0], (uint32_t)n * F8_TRACKS);
        rec_put(T_SONG);
    }
    for (int i = 0; i < F8_CHAINS; i++) {
        if (!memcmp(item(S_CHAIN, i), fresh(S_CHAIN, i), S_SIZE[S_CHAIN])) continue;
        b1((uint32_t)i); barr(prj.chains[i].phrase, F8_STEPS); barr(prj.chains[i].tsp, F8_STEPS);
        rec_put(T_CHAIN);
    }
    for (int i = 0; i < F8_PHRASES; i++)
        if (memcmp(item(S_PHRASE, i), fresh(S_PHRASE, i), S_SIZE[S_PHRASE])) {
            enc_steps(S_PHRASE, i);
            if (prj.phrases[i].rot) b1(prj.phrases[i].rot);   /* (the rotation last, and only when one is
                                                                * recorded: an older save's record ends before
                                                                * it and loads as 0) */
            rec_put(T_PHRASE);
        }
    for (int i = 0; i < F8_TABLES; i++)
        if (memcmp(item(S_TABLE, i), fresh(S_TABLE, i), S_SIZE[S_TABLE])) { enc_steps(S_TABLE, i); rec_put(T_TABLE); }
    for (int i = 0; i < F8_GROOVES; i++) {
        if (!memcmp(item(S_GROOVE, i), fresh(S_GROOVE, i), S_SIZE[S_GROOVE])) continue;
        b1((uint32_t)i); barr(prj.grooves[i].t, F8_STEPS);
        rec_put(T_GROOVE);
    }
    for (int i = 0; i < F8_INSTS; i++)
        if (memcmp(item(S_INST, i), fresh(S_INST, i), S_SIZE[S_INST])) { enc_inst(i, &prj.insts[i]); rec_put(T_INST); }
    for (int i = 0; i < prj.n_maps && i < F8_MAPS; i++) {
        const f8_map_t *m = &prj.maps[i];
        uint8_t area, num; uint16_t id, el;
        if (!map_name(m->off[0] | (uint32_t)m->off[1] << 8 | (uint32_t)m->off[2] << 16, &area, &num, &id, &el)) continue;
        b1(m->cc); b1(m->lo); b1(m->hi); b1(m->flo); b1(m->fhi); b1(area); b1(num); b2(id); b2(el);
        rec_put(T_MAP);
    }
}
uint32_t save_size(void)
{
    memset(&w, 0, sizeof w);
    put_project();
    return w.n;
}

/* ---- reading: from r.addr, r.left bytes ---- */
static struct { uint32_t addr, left; uint16_t pos, have; uint8_t err; const uint8_t *mem; } r;   /* (mem: from memory) */
static void r_start(uint32_t addr, uint32_t len) { r.addr = addr; r.left = len; r.pos = r.have = 0; r.err = 0; r.mem = 0; }
static void r_get(void *d, uint32_t n)  /* d NULL: skipped */
{
    uint8_t *o = d;
    if (r.mem) {
        if (n > r.left) { r.err = 1; return; }
        if (o) memcpy(o, r.mem, n);
        r.mem += n; r.left -= n;
        return;
    }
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
static int r_end(void) { return !r.err && !r.left && (r.mem || r.pos == r.have); }

/* ---- a record's fields, read: past its end, a field keeps what it had (its default) ---- */
typedef struct { const uint8_t *p; uint32_t n, i; } cur_t;
static int g1(cur_t *c, uint8_t *v) { if (c->i >= c->n) return 0; *v = c->p[c->i++]; return 1; }
static int g2(cur_t *c, uint16_t *v)
{
    if (c->i + 2 > c->n) { c->i = c->n; return 0; }
    *v = (uint16_t)(c->p[c->i] | c->p[c->i + 1] << 8); c->i += 2; return 1;
}
static int gn(cur_t *c, void *d, uint32_t n)       /* n bytes, or what is left of them */
{
    uint32_t k = c->n - c->i < n ? c->n - c->i : n;
    if (d) memcpy(d, c->p + c->i, k);
    c->i += k;
    return k == n;
}
static int garr(cur_t *c, void *d, uint32_t cap)    /* an array: as many as fit, the rest of it stepped over */
{
    uint8_t n;
    if (!g1(c, &n)) return 0;
    uint32_t take = n < cap ? n : cap;
    int ok = gn(c, d, take);
    gn(c, 0, n - take);
    return ok;
}

static void dec_steps(cur_t *c, int k, void *dst)   /* into a phrase or table (dst), over what it has */
{
    uint8_t nsteps, nfx;
    uint16_t m;
    if (!g1(c, &nsteps) || !g1(c, &nfx) || !g2(c, &m)) return;
    for (int j = 0; j < nsteps && j < 16; j++) {
        if (!(m >> j & 1)) continue;
        f8_fx_t *fx;
        if (k == S_PHRASE) {
            f8_step_t *s = &((f8_phrase_t *)dst)->s[j < F8_STEPS ? j : 0];
            uint8_t b[3];
            if (!gn(c, b, 3)) return;
            if (j >= F8_STEPS) { gn(c, 0, 2u * nfx); continue; }
            s->note = b[0]; s->vel = b[1]; s->inst = b[2]; fx = s->fx;
        } else {
            f8_tstep_t *s = &((f8_table_t *)dst)->s[j < F8_STEPS ? j : 0];
            uint8_t b[2];
            if (!gn(c, b, 2)) return;
            if (j >= F8_STEPS) { gn(c, 0, 2u * nfx); continue; }
            s->n = b[0]; s->vel = b[1]; fx = s->fx;
        }
        for (int f = 0; f < nfx; f++) {
            uint8_t id, v;
            if (!g1(c, &id) || !g1(c, &v)) return;
            if (f < 3) { fx[f].cmd = cmd_of(id); fx[f].val = fx[f].cmd == FX_NONE && id ? 0 : v; }
        }
    }
}
static uint8_t load_rev = REVISION;    /* the revision of the stream being read (dec_ converts from it) */
static void inst_convert(f8_inst_t *in)    /* an instrument from an older REVISION, as this one means it */
{
    if (load_rev < 2)                   /* (2: the LFO's plain shapes count in steps; they counted in ticks) */
        for (int s = 0; s < 4; s++)
            if (in->mod[s].type == MT_LFO && in->mod[s].a < LFO_TICK) in->mod[s].a = (uint8_t)(in->mod[s].a + LFO_TICK);
    if (load_rev < 3 && in->type == IT_MIDIOUT) in->p[MP_SCALE] = 0x10;   /* (3: its own SCALE; the track's, as
                                                                           * it was -- 10 then, 00 below) */
    if (load_rev < 4 && (in->type == IT_HYPERSYN || in->type == IT_MIDIOUT)) {   /* (4: the M8's numbering) */
        uint8_t *v = &in->p[in->type == IT_HYPERSYN ? HP_SCALE : MP_SCALE];
        *v = *v < 0x10 ? (uint8_t)(*v + 1) : HP_SCALE_TRACK;
    }
}
static void dec_inst(cur_t *c, f8_inst_t *in)      /* its type's defaults first: what an older save lacks */
{
    uint8_t t;
    if (!g1(c, &t)) return;
    model_inst_default(in, t < IT_COUNT ? t : IT_NONE);   /* (a type this firmware does not know: an empty one) */
    if (t >= IT_COUNT) return;
    char nm[F8_NAME];
    memcpy(nm, in->name, F8_NAME);
    if (!garr(c, nm, F8_NAME)) return;
    memcpy(in->name, nm, F8_NAME);
    uint8_t *one[] = { &in->transp, &in->tic };
    for (int k = 0; k < 2; k++) if (!g1(c, one[k])) return;
    if (!garr(c, in->p, sizeof in->p)) return;
    uint8_t *mix[] = { &in->filter, &in->cutoff, &in->res, &in->amp, &in->lim, &in->pan, &in->dry, &in->cho,
                       &in->del, &in->rev };
    for (int k = 0; k < 10; k++) if (!g1(c, mix[k])) return;
    uint8_t nm_, ms;
    if (!g1(c, &nm_) || !g1(c, &ms)) return;
    for (int s = 0; s < nm_; s++) {
        uint8_t b[64];
        uint32_t take = ms < sizeof b ? ms : sizeof b;
        if (!gn(c, b, take)) return;
        gn(c, 0, ms - take);
        if (s < 4) memcpy(&in->mod[s], b, take < sizeof(f8_mod_t) ? take : sizeof(f8_mod_t));
    }
    inst_convert(in);
}
static int map_find_off(uint8_t area, uint8_t num, uint16_t id, uint16_t el, uint32_t *off)
{
    const pfield_t *F; unsigned nf; uint32_t base;
    if (area == 1) { F = PRJ_F; nf = N_PRJ_F; base = 0; }
    else if (area == 2 && num < F8_INSTS) { F = INST_F; nf = sizeof INST_F / sizeof *INST_F; base = offsetof(f8_project_t, insts) + num * (uint32_t)sizeof(f8_inst_t); }
    else if (area == 3 && num < 16) { F = SCALE_F; nf = 3; base = offsetof(f8_project_t, scales) + num * (uint32_t)sizeof(f8_scale_t); }
    else return 0;
    for (unsigned f = 0; f < nf; f++)
        if (F[f].id == id && el < F[f].size) { *off = base + F[f].off + el; return 1; }
    return 0;                           /* (a setting this firmware does not have: the mapping is dropped) */
}
static uint8_t rbuf[320];               /* a record's bytes (a longer one: its end stepped over) */
static void dec_record(uint32_t tag, cur_t *c)
{
    uint8_t i;
    if (tag > T_PRJ && tag < T_PRJ + 0x100) {
        for (unsigned f = 0; f < N_PRJ_F; f++)
            if (T_PRJ + PRJ_F[f].id == tag) { gn(c, (uint8_t *)&prj + PRJ_F[f].off, PRJ_F[f].size); return; }
        return;
    }
    switch (tag) {
    case T_SCALE: {
        if (!g1(c, &i) || i >= 16) return;
        f8_scale_t *sc = &prj.scales[i];
        if (garr(c, sc->name, F8_NAME) && garr(c, sc->en, 12)) garr(c, sc->det, sizeof sc->det);
        sc->name[F8_NAME - 1] = 0;
        return; }
    case T_CHORD: if (g1(c, &i) && i < F8_CHORDS) garr(c, prj.chords[i], F8_CHORD_N); return;
    case T_SONG: {
        uint8_t r0, nt;
        if (!g1(c, &r0) || !g1(c, &nt) || !nt) return;
        for (int r = r0; r < F8_SONG_ROWS && c->i + nt <= c->n; r++) {
            gn(c, prj.song[r], nt < F8_TRACKS ? nt : F8_TRACKS);
            if (nt > F8_TRACKS) gn(c, 0, (uint32_t)(nt - F8_TRACKS));
        }
        return; }
    case T_CHAIN:
        if (g1(c, &i) && i < F8_CHAINS && garr(c, prj.chains[i].phrase, F8_STEPS)) garr(c, prj.chains[i].tsp, F8_STEPS);
        return;
    case T_PHRASE:
        if (g1(c, &i) && i < F8_PHRASES) {
            dec_steps(c, S_PHRASE, &prj.phrases[i]);
            /* (the rotation, at the record's end since it was added: read when it is exactly the last byte --
             * an older save's record ends before it, and a newer save's extra fields past it are the end
             * ignored, as the format says. Anything but 0-15 reads as no rotation) */
            uint8_t rot;
            if (c->n - c->i == 1 && g1(c, &rot) && rot < F8_STEPS) prj.phrases[i].rot = rot;
        }
        return;
    case T_TABLE: if (g1(c, &i)) dec_steps(c, S_TABLE, &prj.tables[i]); return;   /* (256 tables: any byte) */
    case T_GROOVE: if (g1(c, &i) && i < F8_GROOVES) garr(c, prj.grooves[i].t, F8_STEPS); return;
    case T_INST: if (g1(c, &i) && i < F8_INSTS) dec_inst(c, &prj.insts[i]); return;
    case T_MAP: {
        uint8_t b[7]; uint16_t id, el; uint32_t off;
        if (!gn(c, b, 7) || !g2(c, &id) || !g2(c, &el) || prj.n_maps >= F8_MAPS) return;
        if (!map_find_off(b[5], b[6], id, el, &off)) return;
        f8_map_t *m = &prj.maps[prj.n_maps++];
        m->cc = b[0]; m->lo = b[1]; m->hi = b[2]; m->flo = b[3]; m->fhi = b[4];
        m->off[0] = (uint8_t)off; m->off[1] = (uint8_t)(off >> 8); m->off[2] = (uint8_t)(off >> 16);
        return; }
    }
}
static int get_project(int apply)       /* (apply 0: a dry run -- every record's length checked, nothing changes) */
{
    while (r.left || (!r.mem && r.pos < r.have)) {
        uint8_t h[4];
        r_get(h, 4);
        if (r.err) return -1;
        uint32_t tag = h[0] | (uint32_t)h[1] << 8, len = h[2] | (uint32_t)h[3] << 8;
        uint32_t k = len < sizeof rbuf ? len : sizeof rbuf;
        r_get(rbuf, k);
        r_get(NULL, len - k);
        if (r.err) return -1;
        if (apply) { cur_t c = { rbuf, k, 0 }; dec_record(tag, &c); }
    }
    return r_end() ? 0 : -1;
}

/* ---- in memory (save_test: the golden save, the unknown records) ---- */
uint32_t save_encode_mem(uint8_t *out, uint32_t cap)    /* prj's stream into out: its length (0: no room) */
{
    memset(&w, 0, sizeof w);
    w.mem = out; w.cap = cap; w.out = 1;
    put_project();
    return w.err ? 0 : w.n;
}
int save_decode_rev = REVISION;         /* (save_test: the revision save_decode_mem reads as) */
int save_decode_mem(const uint8_t *in, uint32_t n)      /* a stream into prj, over model_new: SAVE_OK or SAVE_E_BAD */
{
    load_rev = (uint8_t)save_decode_rev;
    memset(&r, 0, sizeof r); r.mem = in; r.left = n;
    if (get_project(0)) return SAVE_E_BAD;
    model_new();
    memset(&r, 0, sizeof r); r.mem = in; r.left = n;
    int rc = get_project(1) ? SAVE_E_BAD : SAVE_OK;
    load_rev = REVISION;
    return rc;
}
const uint8_t *save_prj_covered(uint32_t *n)    /* the bytes before the song the stream writes (1) or not (0) */
{
    static uint8_t cov[offsetof(f8_project_t, song)];
    memset(cov, 0, sizeof cov);
    for (unsigned f = 0; f < N_PRJ_F; f++) memset(cov + PRJ_F[f].off, 1, PRJ_F[f].size);
    memset(cov + offsetof(f8_project_t, scales), 1, sizeof prj.scales);   /* (T_SCALE's) */
    memset(cov + offsetof(f8_project_t, chords), 1, sizeof prj.chords);   /* (T_CHORD's) */
    *n = sizeof cov;
    return cov;
}
/* ---- the demo song: a project's stream in the firmware (fw/tools/gen_demo.py) ---- */
#include "store/demo_song.h"
int save_demo(void)                     /* (read as the revision it was saved in, as a slot's save is) */
{
    int was = save_decode_rev;
    save_decode_rev = DEMO_REVISION;
    int rc = save_decode_mem(DEMO_SONG, sizeof DEMO_SONG);
    save_decode_rev = was;
    return rc;
}
/* ---- the copies ---- */
static int8_t copy_slot[COPIES];        /* a whole copy's slot, or -1 */
static uint32_t copy_seq[COPIES];
static hdr_t hdr;
static int read_hdr(int c)              /* 1: copy c's header is whole and right (hdr) */
{
    if (plat_flash_read(copy_at(c), &hdr, sizeof hdr)) return 0;
    if (memcmp(hdr.magic, "FM8P", 4) || hdr.slot > HOLD_SLOT || hdr.len > COPY_BYTES - 256u) return 0;
    return crc_upd(0, (const uint8_t *)&hdr, offsetof(hdr_t, hcrc)) == hdr.hcrc;
}
static void scan(void)
{
    int from = bank_claimed() ? BANK_COPIES : 0;   /* (the bank's region: not the projects' any more) */
    for (int c = 0; c < COPIES; c++) {
        copy_slot[c] = -1;
        if (c >= from && read_hdr(c)) { copy_slot[c] = (int8_t)hdr.slot; copy_seq[c] = hdr.seq; }
    }
}
static int newest(int slot)             /* the copy that counts for slot, or -1 */
{
    int best = -1;
    for (int c = 0; c < COPIES; c++)
        if (copy_slot[c] == slot && (best < 0 || (int32_t)(copy_seq[c] - copy_seq[best]) > 0)) best = c;
    return best;
}
/* format 15 is the tagged stream, whatever was added since; a REVISION above this firmware's is a meaning it
 * cannot read (none yet) */
static int loadable(void) { return hdr.format == FORMAT && hdr.rsv[0] <= REVISION; }

void save_scan(save_slot_t out[SAVE_SLOTS_ALL])
{
    scan();
    for (int s = 0; s < SAVE_SLOTS_ALL; s++) {
        int c = newest(s);
        memset(&out[s], 0, sizeof out[s]);
        if (c < 0 || !read_hdr(c)) continue;
        out[s].used = 1;
        out[s].ok = (uint8_t)loadable();
        memcpy(out[s].name, hdr.name, F8_NAME);
        out[s].name[F8_NAME - 1] = 0;
    }
}

static int free_copy(void)              /* a copy no slot's newest save is in, past the bank's region first; -1 none */
{
    int used[COPIES];
    for (int c = 0; c < COPIES; c++) used[c] = 0;
    for (int s = 0; s <= HOLD_SLOT; s++) { int c = newest(s); if (c >= 0) used[c] = 1; }
    int n = bank_claimed() ? COPIES - BANK_COPIES : COPIES;
    for (int k = 0; k < n; k++) {
        int c = (k + BANK_COPIES) % COPIES;
        if (!used[c]) return c;
    }
    return -1;
}

/* bank_claim's first half: each slot's project saved in the bank's region copied to a free copy outside it -- its
 * stream's pages first, its header page last, with the NEXT sequence number, so a cut leaves it whole in the region
 * or whole outside and counting (on equal numbers the region's copy, the lower one, would win -- and the claim's
 * erase can leave a region copy's header over erased data). Old slots' saves there are not moved (the page offered
 * them for download). SAVE_E_BIG: not room outside for every one, and nothing done */
int save_region_free(void)
{
    save_file_abort();
    scan();
    int used[COPIES], from[SAVE_SLOTS], to[SAVE_SLOTS], n = 0;
    for (int c = 0; c < COPIES; c++) used[c] = 0;
    for (int s = 0; s <= HOLD_SLOT; s++) { int c = newest(s); if (c >= 0) used[c] = 1; }
    for (int s = 0; s < SAVE_SLOTS; s++) {
        int c = newest(s);
        if (c < 0 || c >= BANK_COPIES) continue;
        int t = -1;
        for (int k = BANK_COPIES; k < COPIES && t < 0; k++) if (!used[k]) t = k;
        if (t < 0) return SAVE_E_BIG;
        used[t] = 1; from[n] = c; to[n] = t; n++;
    }
    uint32_t seq = 0;
    for (int c = 0; c < COPIES; c++) if (copy_slot[c] >= 0 && (int32_t)(copy_seq[c] - seq) >= 0) seq = copy_seq[c];
    for (int i = 0; i < n; i++) {
        uint32_t src = copy_at(from[i]), dst = copy_at(to[i]);
        if (!read_hdr(from[i])) return SAVE_E_FLASH;
        uint32_t len = 256u + hdr.len;
        for (uint32_t b = 0; b < (len + 4095u) / 4096u; b++)
            if (plat_flash_erase(dst + b * 4096u)) return SAVE_E_FLASH;
        for (uint32_t at = 256u; at < len; at += 256u) {
            uint32_t k = len - at < 256u ? len - at : 256u;
            if (plat_flash_read(src + at, pg, k) || plat_flash_prog(dst + at, pg, k)) return SAVE_E_FLASH;
        }
        if (plat_flash_read(src, pg, 256u)) return SAVE_E_FLASH;
        hdr_t h;
        memcpy(&h, pg, sizeof h);
        h.seq = ++seq;                  /* (above every copy: the moved one counts from the moment it is whole) */
        h.hcrc = crc_upd(0, (const uint8_t *)&h, offsetof(hdr_t, hcrc));
        memcpy(pg, &h, sizeof h);
        if (plat_flash_prog(dst, pg, 256u) || !read_hdr(to[i]) || hdr.seq != seq) return SAVE_E_FLASH;
    }
    return SAVE_OK;
}

static int write_copy(int slot)         /* the project into a free copy under slot (a slot, or HOLD_SLOT) */
{
    /* a file being written in (save_file_*) holds a copy with no header yet: free to this, which would take it --
     * and the upload's next page would then write into this save. The device wins: the upload is dropped, and its
     * next page is refused (the page says so) */
    save_file_abort();
    uint32_t n = save_size();
    if (n > COPY_BYTES - 256u) return SAVE_E_BIG;
    scan();
    uint32_t seq = 0;
    for (int c = 0; c < COPIES; c++) if (copy_slot[c] >= 0 && (int32_t)(copy_seq[c] - seq) >= 0) seq = copy_seq[c];
    int to = free_copy();
    if (to < 0) return SAVE_E_FLASH;    /* (cannot be: 23 copies, 22 slots) */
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
    hdr.rsv[0] = REVISION; hdr.seq = seq + 1; hdr.len = n; hdr.crc = crc;
    if (slot == HOLD_SLOT) hdr.rsv[1] = (uint8_t)(cur_slot + 1);   /* (the slot that was open: -1 none -> 0) */
    memcpy(hdr.name, prj.name, F8_NAME);
    hdr.name[F8_NAME - 1] = 0;
    hdr.hcrc = crc_upd(0, (const uint8_t *)&hdr, offsetof(hdr_t, hcrc));
    memcpy(pg, &hdr, sizeof hdr);
    if (plat_flash_prog(base, pg, sizeof hdr) || !read_hdr(to) || hdr.seq != seq + 1) return SAVE_E_FLASH;
    /* the slot's older copies: no longer needed (should this fail, the new one still counts: its number is higher) */
    for (int c = 0; c < COPIES; c++) if (c != to && copy_slot[c] == slot) plat_flash_erase(copy_at(c));
    return SAVE_OK;
}
int save_write(int slot)
{
    if (slot < 0 || slot >= SAVE_SLOTS) return SAVE_E_FLASH;
    int rc = write_copy(slot);
    if (rc != SAVE_OK) return rc;
    cur_slot = slot;
    settings_last_slot(slot);           /* (a save is the project open: the boot reopens it) */
    return SAVE_OK;
}

int save_delete(int slot)               /* every copy of slot: its first block erased (its header gone) */
{
    save_file_abort();                  /* (as save_write: the device's change drops an upload under way) */
    if (slot < 0 || slot >= SAVE_SLOTS_ALL) return SAVE_E_NONE;
    scan();
    int rc = SAVE_OK;
    for (int c = 0; c < COPIES; c++) if (copy_slot[c] == slot && plat_flash_erase(copy_at(c))) rc = SAVE_E_FLASH;
    if (cur_slot == slot) cur_slot = -1;
    if (settings.last_slot == slot) settings_last_slot(-1);   /* (the last opened is gone: the boot takes the newest) */
    return rc;
}

void save_wipe(void)                    /* every copy, every slot (FACTORY RESET): the projects' whole region */
{
    save_file_abort();
    bank_file_abort();                  /* (a bank upload under way: its region is erased under it) */
    bank_drop();                        /* (the sound off the bank before its region is erased) */
    for (int c = 0; c < COPIES; c++) plat_flash_erase(copy_at(c));
    memset(copy_slot, -1, sizeof copy_slot);
    cur_slot = -1;
    settings_last_slot(-1);             /* (every project is gone: none is the last) */
    bank_init();                        /* (copy 0's block is the bank's header: the bank is gone too, and unclaimed --
                                         * its state in RAM read again, not left saying otherwise until a restart) */
}

static int load_copy(int c)             /* copy c (read_hdr and loadable passed: hdr is its header) into prj, checked whole
                                         * first: SAVE_OK, or SAVE_E_BAD with prj as it was */
{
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
    load_rev = hdr.rsv[0] ? hdr.rsv[0] : 1;   /* (what the save's bytes mean: converted to this firmware's) */
    int bad = get_project(1);
    load_rev = REVISION;
    if (bad) { model_new(); return SAVE_E_BAD; }   /* (cannot be: the dry run passed) */
    return SAVE_OK;
}

/* ---- the held song and the preview (save.h): another slot's project in prj while the open one waits in the free
 * copy (or, with no edits to lose, in its own slot) ---- */
int save_hold(void) { return write_copy(HOLD_SLOT); }
int save_hold_exists(void) { scan(); return newest(HOLD_SLOT) >= 0; }
void save_hold_drop(void)
{
    scan();
    for (int c = 0; c < COPIES; c++) if (copy_slot[c] == HOLD_SLOT) plat_flash_erase(copy_at(c));
}
int save_hold_restore(void)             /* the held song back into prj, the open slot as it was; the hold erased */
{
    scan();
    int c = newest(HOLD_SLOT);
    if (c < 0 || !read_hdr(c) || !loadable()) return SAVE_E_NONE;
    int was = hdr.rsv[1] ? hdr.rsv[1] - 1 : -1;
    int rc = load_copy(c);
    if (rc != SAVE_OK) return rc;
    cur_slot = was;
    save_hold_drop();
    return SAVE_OK;
}
int save_is_demo(int slot) { scan(); return slot == SAVE_DEMO_SLOT && newest(slot) < 0; }
int save_preview(int slot)              /* slot's project into prj: no open slot, no last slot changed (nothing a power cut
                                         * could keep). SAVE_E_NONE: empty; SAVE_E_FORMAT: another format */
{
    if (slot < 0 || slot >= SAVE_SLOTS_ALL) return SAVE_E_NONE;
    scan();
    int c = newest(slot);
    if (c < 0 && slot == SAVE_DEMO_SLOT) return save_demo();
    if (c < 0 || !read_hdr(c)) return SAVE_E_NONE;
    if (!loadable()) return SAVE_E_FORMAT;
    return load_copy(c);
}
int save_recovered(void) { return recovered; }

int save_load(int slot)
{
    if (slot < 0 || slot >= SAVE_SLOTS_ALL) return SAVE_E_NONE;
    scan();
    int c = newest(slot);
    if (c < 0 || !read_hdr(c)) {
        /* Empty slot: create a new project (the demo's: the demo song) */
        if (c >= 0 || slot != SAVE_DEMO_SLOT || save_demo() != SAVE_OK) model_new();
        cur_slot = slot;
        settings_last_slot(slot);         /* (the opened slot: a boot reopens it -- a new project, with none saved) */
        return SAVE_OK;
    }
    if (!loadable()) return SAVE_E_FORMAT;
    int rc = load_copy(c);
    if (rc != SAVE_OK) return rc;
    cur_slot = slot;
    settings_last_slot(slot);         /* (the last project opened: the boot reopens it, whatever saved after) */
    return SAVE_OK;
}

int save_boot(void)
{
    /* The last project opened (the settings' last_slot; a power cut keeps the open, not the last saved): its
     * newest save -- or a new project in its slot, with none there. With none (a first power-on, or the record's
     * slot gone), the newest save, as before. */
    recovered = 0;
    if (save_hold_exists() && save_hold_restore() == SAVE_OK) { recovered = 1; return cur_slot; }   /* (a preview the power
                                         * cut: the song held under it, with its edits, comes back) */
    if (settings.last_slot < SAVE_SLOTS_ALL && save_load(settings.last_slot) == SAVE_OK)
        return settings.last_slot;
    scan();
    int best = -1;
    for (int c = 0; c < COPIES; c++) {
        if (copy_slot[c] < 0 || copy_slot[c] >= SAVE_SLOTS_ALL || newest(copy_slot[c]) != c || !read_hdr(c) || !loadable()) continue;
        if (best < 0 || (int32_t)(copy_seq[c] - copy_seq[best]) > 0) best = c;
    }
    if (best < 0) return -1;
    int slot = copy_slot[best];
    return save_load(slot) == SAVE_OK ? slot : -1;
}

int save_current(void) { return cur_slot; }

/* ---- a slot as a file (the transfer's, xfer.c) ----
 * The file IS the copy: its header page (256 bytes, hdr_t then the page's rest as the flash holds it) and the
 * stream after it, 256 + hdr.len bytes. So any save this firmware or a later one wrote is a file, and a file
 * written back is a copy as save_write leaves one. Written in save_write's order: a free copy erased, the stream's
 * pages programmed, read back against the header's CRC, and only then the header -- with this device's slot and
 * the next sequence number in it -- then the slot's older copies erased. A write cut short leaves no header, so
 * the copy stays free and the slot keeps its last save. */
static struct { int8_t on, slot, copy; uint32_t total; } fw_;   /* the file being written */

int save_file_info(int slot, uint32_t *total, uint32_t *crc, int *ok)
{
    if (slot < 0 || slot >= SAVE_SLOTS_ALL) return 0;
    scan();
    int c = newest(slot);
    if (c < 0 || !read_hdr(c)) return 0;
    *total = 256u + hdr.len; *crc = hdr.crc; *ok = loadable();
    return 1;
}

int save_file_read(int slot, uint32_t off, uint8_t *out, uint32_t n)
{
    uint32_t total, crc;
    int ok;
    if (!save_file_info(slot, &total, &crc, &ok)) return SAVE_E_NONE;
    if (off > total || n > total - off) return SAVE_E_BAD;
    return plat_flash_read(copy_at(newest(slot)) + off, out, n) ? SAVE_E_FLASH : SAVE_OK;
}

int save_file_begin(int slot, uint32_t total)
{
    fw_.on = 0;
    if (slot < 0 || slot >= SAVE_SLOTS) return SAVE_E_NONE;
    if (total < 256u + 8u || total > COPY_BYTES) return SAVE_E_BIG;
    scan();
    int to = free_copy();
    if (to < 0) return SAVE_E_FLASH;
    for (uint32_t b = 0; b < (total + 4095u) / 4096u; b++)
        if (plat_flash_erase(copy_at(to) + b * 4096u)) return SAVE_E_FLASH;
    fw_.on = 1; fw_.slot = (int8_t)slot; fw_.copy = (int8_t)to; fw_.total = total;
    return SAVE_OK;
}

int save_file_page(uint32_t off, const uint8_t *data, uint32_t n)   /* a page of the stream: off 256 on, page-aligned */
{
    if (!fw_.on) return SAVE_E_NONE;
    if (off < 256u || (off & 255u) || n == 0 || n > 256u || n > fw_.total - off || off >= fw_.total) return SAVE_E_BAD;
    memcpy(pg, data, n);
    return plat_flash_prog(copy_at(fw_.copy) + off, pg, n) ? SAVE_E_FLASH : SAVE_OK;
}

int save_file_end(const uint8_t *head, uint32_t n)   /* the file's header (its first n bytes, hdr_t at least) */
{
    if (!fw_.on) return SAVE_E_NONE;
    fw_.on = 0;
    hdr_t h;
    if (n < sizeof h) return SAVE_E_BAD;
    memcpy(&h, head, sizeof h);
    if (memcmp(h.magic, "FM8P", 4) || h.len != fw_.total - 256u ||
        crc_upd(0, (const uint8_t *)&h, offsetof(hdr_t, hcrc)) != h.hcrc) return SAVE_E_BAD;
    uint32_t base = copy_at(fw_.copy), crc = 0;
    for (uint32_t at = 0; at < h.len; at += 256u) {     /* read back: every page there, as the header says */
        uint32_t k = h.len - at < 256u ? h.len - at : 256u;
        if (plat_flash_read(base + 256u + at, pg, k)) return SAVE_E_FLASH;
        crc = crc_upd(crc, pg, k);
    }
    if (crc != h.crc) return SAVE_E_BAD;
    scan();
    uint32_t seq = 0;
    for (int c = 0; c < COPIES; c++) if (copy_slot[c] >= 0 && (int32_t)(copy_seq[c] - seq) >= 0) seq = copy_seq[c];
    h.slot = (uint8_t)fw_.slot; h.seq = seq + 1;        /* (this device's slot and order: not the file's) */
    h.name[F8_NAME - 1] = 0;
    h.hcrc = crc_upd(0, (const uint8_t *)&h, offsetof(hdr_t, hcrc));
    memcpy(pg, &h, sizeof h);
    if (plat_flash_prog(base, pg, sizeof h) || !read_hdr(fw_.copy) || hdr.seq != seq + 1) return SAVE_E_FLASH;
    for (int c = 0; c < COPIES; c++) if (c != fw_.copy && copy_slot[c] == fw_.slot) plat_flash_erase(copy_at(c));
    return SAVE_OK;
}

void save_file_abort(void) { fw_.on = 0; }

int save_file_in_region(int slot)       /* 1: the slot's save is in the bank's region (a CLAIM moves or loses it) */
{
    if (slot < 0 || slot >= SAVE_SLOTS_ALL || bank_claimed()) return 0;
    scan();
    int c = newest(slot);
    return c >= 0 && c < BANK_COPIES;
}   /* (the copy has no header: free, as it was) */

/* ---- the instruments' library ----
 * 0xD7000-0xE0000: 9 blocks of 4 KB, 8 groups of 15 instruments and one block always free. A block: its first page
 * the header (magic "FM8I", the group, a sequence number, the CRC of the 15 pages after it), then an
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
/* An entry, a page: 01, then the instrument's record and its table's (T_INST, T_TABLE: the project's own, so the
 * library keeps what a save keeps -- an older entry loads into a newer firmware the same way). */
static struct { f8_inst_t inst; f8_table_t table; } ie;   /* (static: no large stack frame) */
_Static_assert(0x93000u + 17u * COPY_BYTES <= IB_AT && IB_AT + IB_BLOCKS * 4096u <= 0xE0000u,
               "the library between the projects' copies and the update's staging");

static uint32_t ib_at(int b) { return IB_AT + (uint32_t)b * 4096u; }
static int8_t ib_group[IB_BLOCKS];      /* a whole block's group, or -1 */
static uint32_t ib_seq[IB_BLOCKS];
static uint8_t ib_rev[IB_BLOCKS];       /* its IREVISION (0 read as 1) */
static ihdr_t ih;
static int ib_read_hdr(int b)           /* 1: block b whole and right (ih) */
{
    if (plat_flash_read(ib_at(b), &ih, sizeof ih)) return 0;
    if (memcmp(ih.magic, "FM8I", 4) || ih.group >= IB_GROUPS || ih.format != IFORMAT || ih.rsv[0] > IREVISION) return 0;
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
        if (ib_read_hdr(b)) { ib_group[b] = (int8_t)ih.group; ib_seq[b] = ih.seq; ib_rev[b] = ih.rsv[0] ? ih.rsv[0] : 1; }
    }
}
static int ib_newest(int g)
{
    int best = -1;
    for (int b = 0; b < IB_BLOCKS; b++)
        if (ib_group[b] == g && (best < 0 || (int32_t)(ib_seq[b] - ib_seq[best]) > 0)) best = b;
    return best;
}
static int ib_entry(int slot)           /* slot's entry decoded into ie: 1 used */
{
    int b = ib_newest(slot / IB_PER);
    if (b < 0 || plat_flash_read(ib_at(b) + (uint32_t)(slot % IB_PER + 1) * 256u, pg, 256u) || pg[0] != 1) return 0;
    model_inst_default(&ie.inst, IT_NONE);
    load_rev = ib_rev[b];
    memcpy(&ie.table, fresh(S_TABLE, 0), sizeof ie.table);
    uint32_t at = 1;
    while (at + 4 <= 256u) {
        uint32_t tag = pg[at] | (uint32_t)pg[at + 1] << 8, len = pg[at + 2] | (uint32_t)pg[at + 3] << 8;
        if (tag == 0xFFFFu || at + 4 + len > 256u) break;   /* (the page's erased end) */
        cur_t c = { pg + at + 4, len, 0 };
        uint8_t i;
        if (tag == T_INST && g1(&c, &i)) dec_inst(&c, &ie.inst);
        else if (tag == T_TABLE && g1(&c, &i)) dec_steps(&c, S_TABLE, &ie.table);
        at += 4 + len;
    }
    load_rev = REVISION;
    return 1;
}
static uint32_t ib_encode(int inst)     /* instrument inst and its table into pg: the bytes (over 256: too big) */
{
    memset(pg, 0xFF, sizeof pg);
    memset(&w, 0, sizeof w);
    static uint8_t e[512];
    w.mem = e; w.cap = sizeof e; w.out = 1;
    uint8_t one = 1;
    w_put(&one, 1);
    enc_inst(inst, &prj.insts[inst]); rec_put(T_INST);
    enc_steps(S_TABLE, inst); rec_put(T_TABLE);
    if (w.err || w.n > 256u) return 999;
    memcpy(pg, e, w.n);
    return w.n;
}
uint32_t inst_lib_entry_size(int inst) { uint32_t n = ib_encode(inst); return n; }   /* (save_test) */

void inst_lib_scan(inst_slot_t out[INST_SLOTS])
{
    ib_scan();
    for (int s = 0; s < INST_SLOTS; s++) {
        memset(&out[s], 0, sizeof out[s]);
        if (!ib_entry(s)) continue;
        out[s].used = 1;
        out[s].type = ie.inst.type;
        memcpy(out[s].name, ie.inst.name, F8_NAME);
        out[s].name[F8_NAME - 1] = 0;
    }
}

int inst_lib_delete(int slot) { return inst_lib_write(slot, -1); }
int inst_lib_write(int slot, int inst)  /* (inst -1: the slot emptied) */
{
    if (slot < 0 || slot >= INST_SLOTS || inst < -1 || inst >= F8_INSTS) return SAVE_E_FLASH;
    if (inst >= 0 && ib_encode(inst) > 256u) return SAVE_E_BIG;   /* (before anything is erased) */
    inst_lib_file_abort();                /* (the device wins: a library upload under way is dropped -- its half-written
                                           * block reads as free, and this write could take it) */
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
            if (ib_encode(inst) > 256u) return SAVE_E_BIG;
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
    ih.format = IFORMAT; ih.rsv[0] = IREVISION; ih.group = (uint8_t)g; ih.seq = seq + 1; ih.crc = crc;
    ih.hcrc = crc_upd(0, (const uint8_t *)&ih, offsetof(ihdr_t, hcrc));
    memcpy(pg, &ih, sizeof ih);
    if (plat_flash_prog(ib_at(to), pg, sizeof ih) || !ib_read_hdr(to) || ih.seq != seq + 1) return SAVE_E_FLASH;
    for (int b = 0; b < IB_BLOCKS; b++) if (b != to && ib_group[b] == g) plat_flash_erase(ib_at(b));
    return SAVE_OK;
}

int inst_lib_peek(int slot, f8_inst_t *out)
{
    if (slot < 0 || slot >= INST_SLOTS || !ib_entry(slot) || ie.inst.type >= IT_COUNT) return SAVE_E_NONE;
    *out = ie.inst;
    return SAVE_OK;
}

int inst_lib_load(int slot, int inst)
{
    if (slot < 0 || slot >= INST_SLOTS || inst < 0 || inst >= F8_INSTS) return SAVE_E_NONE;
    ib_scan();
    if (!ib_entry(slot)) return SAVE_E_NONE;
    if (ie.inst.type >= IT_COUNT) return SAVE_E_BAD;
    prj.insts[inst] = ie.inst;
    prj.tables[inst] = ie.table;
    return SAVE_OK;
}

/* ---- the library as a file (the transfer's, store/xfer.c): IB_GROUPS block images of 4 KB, a group's newest block
 * as it is in the flash (its header page, then its 15 entries), a group with none all FF. Written group by group:
 * a group's header page (kept, not written), its 15 pages into the free block, then -- its header checked, the pages
 * read back against its CRC -- the header with the next sequence number, and the group's old block erased: each
 * group is a save of its own (a cut leaves it as it was). A group all FF in the file: the group emptied. */
static int ib_used_blocks(int used[IB_BLOCKS])   /* the blocks that count (a group's newest); the free one, or -1 */
{
    for (int b = 0; b < IB_BLOCKS; b++) used[b] = 0;
    for (int k = 0; k < IB_GROUPS; k++) { int b = ib_newest(k); if (b >= 0) used[b] = 1; }
    for (int b = 0; b < IB_BLOCKS; b++) if (!used[b]) return b;
    return -1;
}
_Static_assert(INST_LIB_FILE == IB_GROUPS * 4096u && IB_GROUPS <= 8, "the library's file: its groups' blocks");
uint32_t inst_lib_file_crc(int *entries)
{
    ib_scan();
    uint32_t crc = 0;
    int n = 0;
    for (int g = 0; g < IB_GROUPS; g++) {
        int b = ib_newest(g);
        for (int j = 0; j < 16; j++) {
            if (!j) continue;           /* (the headers left out: their sequence numbers are this device's) */
            if (b < 0 || plat_flash_read(ib_at(b) + (uint32_t)j * 256u, pg, 256u)) memset(pg, 0xFF, 256u);
            else if (pg[0] == 1) n++;
            crc = crc_upd(crc, pg, 256u);
        }
    }
    if (entries) *entries = n;
    return crc;
}
int inst_lib_file_read(uint32_t off, uint8_t *out, uint32_t n)
{
    if (off >= INST_LIB_FILE || n > INST_LIB_FILE - off) return SAVE_E_NONE;
    ib_scan();
    while (n) {
        uint32_t g = off / 4096u, in = off % 4096u, k = 4096u - in < n ? 4096u - in : n;
        int b = ib_newest((int)g);
        if (b < 0) memset(out, 0xFF, k);
        else if (plat_flash_read(ib_at(b) + in, out, k)) return SAVE_E_FLASH;
        out += k; off += k; n -= k;
    }
    return SAVE_OK;
}
static struct { uint8_t on, done; int8_t g, to; uint8_t next, blank; ihdr_t h; } lw;   /* (done: groups, a bit each) */
void inst_lib_file_abort(void) { lw.on = 0; }
int inst_lib_file_begin(uint32_t total)
{
    if (total != INST_LIB_FILE) return SAVE_E_BIG;
    memset(&lw, 0, sizeof lw);
    lw.on = 1; lw.g = -1;
    return SAVE_OK;
}
int inst_lib_file_page(uint32_t off, const uint8_t *d, uint32_t n)
{
    if (!lw.on) return SAVE_E_NONE;
    if (off % 256u || off >= INST_LIB_FILE || n != 256u) { lw.on = 0; return SAVE_E_BAD; }
    int g = (int)(off / 4096u), j = (int)(off % 4096u / 256u);
    if (j == 0) {                       /* a group's header: kept, and its free block made ready */
        memcpy(&lw.h, d, sizeof lw.h);
        lw.blank = 1;
        for (uint32_t i = 0; i < 256u && lw.blank; i++) lw.blank = d[i] == 0xFF;
        ib_scan();
        int used[IB_BLOCKS];
        lw.to = (int8_t)ib_used_blocks(used);
        if (lw.to < 0 || plat_flash_erase(ib_at(lw.to))) { lw.on = 0; return SAVE_E_FLASH; }
        lw.g = (int8_t)g; lw.next = 1;
        return SAVE_OK;
    }
    if (g != lw.g) { lw.on = 0; return SAVE_E_BAD; }          /* (a page with no header before it) */
    if (j == lw.next - 1) return SAVE_OK;                      /* (the last page again: a retry) */
    if (j != lw.next) { lw.on = 0; return SAVE_E_BAD; }
    lw.next++;
    int blank = 1;
    for (uint32_t i = 0; i < 256u && blank; i++) blank = d[i] == 0xFF;
    if (lw.blank && !blank) { lw.on = 0; return SAVE_E_BAD; }  /* (an empty group's pages are empty) */
    if (!blank && plat_flash_prog(ib_at(lw.to) + (uint32_t)j * 256u, d, 256u)) { lw.on = 0; return SAVE_E_FLASH; }
    if (j < IB_PER) return SAVE_OK;
    /* the group's last page: the group in place */
    ib_scan();
    if (lw.blank) {                     /* emptied: every block of it erased, the newest last (a cut between: an
                                         * older copy left would come back as the group) */
        int nb = ib_newest(g);
        for (int b = 0; b < IB_BLOCKS; b++) if (ib_group[b] == g && b != nb) plat_flash_erase(ib_at(b));
        if (nb >= 0) plat_flash_erase(ib_at(nb));
        lw.done |= (uint8_t)(1u << g);
        return SAVE_OK;
    }
    if (memcmp(lw.h.magic, "FM8I", 4) || lw.h.group != g || lw.h.format != IFORMAT || lw.h.rsv[0] > IREVISION ||
        crc_upd(0, (const uint8_t *)&lw.h, offsetof(ihdr_t, hcrc)) != lw.h.hcrc) { lw.on = 0; return SAVE_E_BAD; }
    uint32_t crc = 0;
    for (int k = 1; k <= IB_PER; k++) {
        if (plat_flash_read(ib_at(lw.to) + (uint32_t)k * 256u, pg, 256u)) { lw.on = 0; return SAVE_E_FLASH; }
        crc = crc_upd(crc, pg, 256u);
    }
    if (crc != lw.h.crc) { lw.on = 0; return SAVE_E_BAD; }    /* (a page lost or changed on the way) */
    uint32_t seq = 0;
    for (int b = 0; b < IB_BLOCKS; b++) if (ib_group[b] >= 0 && (int32_t)(ib_seq[b] - seq) >= 0) seq = ib_seq[b];
    ihdr_t h = lw.h;
    h.seq = seq + 1;
    h.hcrc = crc_upd(0, (const uint8_t *)&h, offsetof(ihdr_t, hcrc));
    memset(pg, 0xFF, sizeof pg);
    memcpy(pg, &h, sizeof h);
    if (plat_flash_prog(ib_at(lw.to), pg, sizeof h) || !ib_read_hdr(lw.to) || ih.seq != seq + 1) { lw.on = 0; return SAVE_E_FLASH; }
    for (int b = 0; b < IB_BLOCKS; b++) if (b != lw.to && ib_group[b] == g) plat_flash_erase(ib_at(b));
    lw.done |= (uint8_t)(1u << g);
    return SAVE_OK;
}
int inst_lib_file_end(void)
{
    if (!lw.on) return SAVE_E_NONE;
    lw.on = 0;
    return lw.done == (uint8_t)((1u << IB_GROUPS) - 1u) ? SAVE_OK : SAVE_E_BAD;
}

void inst_lib_wipe(void)                /* every block (FACTORY RESET): the library's whole region */
{
    inst_lib_file_abort();                /* (an upload under way is dropped, as the project writers drop theirs) */
    for (int b = 0; b < IB_BLOCKS; b++) plat_flash_erase(ib_at(b));
    memset(ib_group, -1, sizeof ib_group);
}
