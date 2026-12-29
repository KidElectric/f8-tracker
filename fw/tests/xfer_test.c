/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The transfer (fw/core/store/xfer.h), driven as a page drives it: messages packed and sent to xfer_sysex, the
 * answers caught at plat_sysex_send and unpacked. A project read out as a file is its copy byte for byte; written
 * into another slot it loads as the same project; a write refused, short of a page, with a bad header or cut by the
 * power at any point leaves the slot's last save; nothing answers longer than the device's 640-byte frame. */
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "seq/model.h"
#include "store/save.h"
#include "store/xfer.h"
#include "store/bank.h"
#include "store/settings.h"
#include "fake_flash.h"

uint32_t plat_ms(void) { return 0; }    /* (the settings' write-behind clock: save.c's last-slot note links it in) */

static int fails, checks;
#define WANT(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

/* ---- the page's side ---- */
static uint8_t rx[4096];                /* the last answer, unpacked: its cmd in rx_cmd */
static uint32_t rx_n, rx_wire, rx_count;
static uint8_t rx_cmd;
static int plat_busy;                   /* plat_sysex_send refuses (the device's queue full) */
int plat_sysex_send(const uint8_t *m, uint32_t n)
{
    if (plat_busy) return -1;
    rx_count++; rx_wire = n; rx_cmd = m[4]; rx_n = 0;
    for (uint32_t i = 5; i < n - 1; ) {
        uint8_t top = m[i++];
        for (uint32_t j = 0; j < 7 && i < n - 1; j++, i++) rx[rx_n++] = (uint8_t)((m[i] & 0x7F) | (((top >> j) & 1) << 7));
    }
    return 0;
}
static uint32_t flags_now;
static int wipes, wipe_rc;
static int wipe_hook(void) { wipes++; return wipe_rc; }
static void msg(uint8_t cmd, const uint8_t *p, uint32_t n)
{
    static uint8_t m[1024];
    uint32_t k = 0;
    m[k++] = 0xF0; m[k++] = 0x7D; m[k++] = 0x50; m[k++] = 0x54; m[k++] = cmd;
    for (uint32_t i = 0; i < n; i += 7) {
        uint32_t g = n - i < 7 ? n - i : 7, top = k++;
        m[top] = 0;
        for (uint32_t j = 0; j < g; j++) { m[top] |= (uint8_t)((p[i + j] >> 7) << j); m[k++] = p[i + j] & 0x7F; }
    }
    m[k++] = 0xF7;
    rx_cmd = 0; rx_n = 0;
    xfer_sysex(m, k, flags_now, save_current());
}
static uint32_t r32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void w32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static int acked(uint8_t cmd) { return rx_cmd == XF_ACK && rx_n >= 6 && rx[0] == cmd ? rx[1] : -1; }   /* its result */

typedef struct { int state, in_region; uint32_t total, crc; char name[F8_NAME + 1]; } slot_t;
static slot_t L[SAVE_SLOTS_ALL];
static struct { int claimed, usable, count; uint32_t total, crc, room, hcrc; } B;
static struct { int has, entries; uint32_t crc; } LB;   /* the library, as LIST has it */
static struct { int has; uint32_t crc; } TH;            /* the theme, as LIST has it */
static int list(void)
{
    msg(XF_LIST, 0, 0);
    if (rx_cmd != XF_LISTED || rx_n < 19 || rx[0] != XFER_VERSION || rx[4] != SAVE_SLOTS) return 0;
    int n = rx[3];
    if (rx_n != 19u + (uint32_t)n * 21u + 6u + 5u + 4u) return 0;
    { const uint8_t *e = rx + 19 + n * 21; LB.has = e[0]; LB.entries = e[1]; LB.crc = r32(e + 2); TH.has = e[6]; TH.crc = r32(e + 7); B.hcrc = r32(e + 11); }
    B.claimed = rx[5] & 1; B.usable = (rx[5] >> 1) & 1; B.count = rx[6];
    B.total = r32(rx + 7); B.crc = r32(rx + 11); B.room = r32(rx + 15);
    for (int s = 0; s < n && s < SAVE_SLOTS_ALL; s++) {
        const uint8_t *e = rx + 19 + s * 21;
        L[s].state = e[0] & 15; L[s].in_region = (e[0] >> 4) & 1; L[s].total = r32(e + 1); L[s].crc = r32(e + 5);
        memcpy(L[s].name, e + 9, F8_NAME); L[s].name[F8_NAME] = 0;
    }
    return n;
}
static uint8_t file[0x4000];
static uint32_t read_file(int slot)     /* the slot's file, page by page: its length, 0 none */
{
    if (!list() || !L[slot].state) return 0;
    uint32_t total = L[slot].total;
    for (uint32_t off = 0; off < total; off += 256) {
        uint8_t q[7] = { (uint8_t)slot };
        w32(q + 1, off); q[5] = 0; q[6] = 1;          /* 256 */
        msg(XF_READ, q, 7);
        uint32_t want = total - off < 256 ? total - off : 256;
        if (rx_cmd != XF_DATA || rx_n != 5 + want || rx[0] != slot || r32(rx + 1) != off) return 0;
        memcpy(file + off, rx + 5, want);
    }
    return total;
}
/* the file written into slot: BEGIN, its pages (skip: one left out, -1 none), END; END's result (or -1 earlier) */
static int write_file(int slot, const uint8_t *f, uint32_t total, int skip)
{
    uint8_t q[5 + 256];
    q[0] = (uint8_t)slot; w32(q + 1, total);
    msg(XF_BEGIN, q, 5);
    if (acked(XF_BEGIN) != XR_OK) return -1;
    for (uint32_t off = 256; off < total; off += 256) {
        if ((int)(off / 256) == skip) continue;
        uint32_t k = total - off < 256 ? total - off : 256;
        w32(q, off); memcpy(q + 4, f + off, k);
        msg(XF_CHUNK, q, 4 + k);
        if (acked(XF_CHUNK) != XR_OK || r32(rx + 2) != off) return -1;
    }
    msg(XF_END, f, 256);
    return acked(XF_END);
}

static void song(int tempo, const char *name)   /* a project with something in it */
{
    model_new();
    prj.tempo = (uint16_t)tempo;
    memset(prj.name, 0, F8_NAME); memcpy(prj.name, name, strlen(name));
    model_inst_default(&prj.insts[3], IT_FMSYNTH);
    for (int s = 0; s < 16; s += 2) { prj.phrases[5].s[s].note = (uint8_t)(48 + s); prj.phrases[5].s[s].inst = 3; }
    prj.song[0][0] = 2; prj.chains[2].phrase[0] = 5;
}

/* ---- the sample bank (store/bank.h) ---- */
static uint32_t crc32b(uint32_t c, const uint8_t *p, uint32_t n)
{
    c = ~c;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c & 1u ? (c >> 1) ^ 0xEDB88320u : c >> 1; }
    return ~c;
}
static void rename_copy(uint32_t at, int slot)  /* a copy in the fake flash renamed to slot (its header's CRC again) */
{
    ff_mem[at + 5] = (uint8_t)slot;
    uint32_t c = crc32b(0, ff_mem + at, 36);
    memcpy(ff_mem + at + 36, &c, 4);
}
static uint32_t copy_addr(int c) { return c < 17 ? 0x93000u + (uint32_t)c * 0x4000u : 0xE5000u + (uint32_t)(c - 17) * 0x4000u; }
static uint32_t copy_of(int slot)       /* where slot's copy is (the newest: these tests make one), 0 none */
{
    uint32_t at = 0, best = 0;
    for (int c = 0; c < 23; c++) {
        uint32_t a = copy_addr(c), seq;
        memcpy(&seq, ff_mem + a + 8, 4);
        if (!memcmp(ff_mem + a, "FM8P", 4) && ff_mem[a + 5] == slot && (!at || seq > best)) { at = a; best = seq; }
    }
    return at;
}
static uint8_t bankf[BANK_BYTES];
static uint32_t make_bank(int count, uint8_t seed)   /* a bank file: count entries of noise; entry 1 sliced by a table */
{
    memset(bankf, 0xFF, BANK_DATA);
    bank_hdr_t h;
    memset(&h, 0, sizeof h);
    memcpy(h.magic, "FM8S", 4); h.version = 1; h.count = (uint8_t)count;
    uint32_t at = BANK_DATA;
    for (int i = 0; i < count; i++) {
        bank_entry_t *e = &h.e[i];
        memcpy(e->name, "SMP0", 4); e->name[3] = (char)('0' + i);
        e->frames = 1000u + 700u * (uint32_t)i;
        e->len = (e->frames + 127u) / 128u * BANK_BLOCK_BYTES;
        e->off = at; e->rate = 22050;
        for (uint32_t k = 0; k < e->len; k++) bankf[at + k] = (uint8_t)(seed + k * 7u + (uint32_t)i);
        at += e->len;
        if (i == 1) { e->slices = 4; e->slice_at = at; for (int q = 0; q < 4; q++) { uint32_t v = (uint32_t)q * 400u; memcpy(bankf + at, &v, 4); at += 4; } }
    }
    h.total = at;
    h.crc = crc32b(0, bankf + BANK_DATA, at - BANK_DATA);
    h.hcrc = crc32b(0, (const uint8_t *)&h, offsetof(bank_hdr_t, hcrc));
    memcpy(bankf, &h, sizeof h);
    return at;
}
static int write_bank(const uint8_t *f, uint32_t total)   /* END's result, or -1 earlier */
{
    uint8_t q[5 + 256];
    q[0] = XFER_BANK; w32(q + 1, total);
    msg(XF_BEGIN, q, 5);
    if (acked(XF_BEGIN) != XR_OK) return -1;
    for (uint32_t off = BANK_DATA; off < total; off += 256) {
        uint32_t k = total - off < 256 ? total - off : 256;
        w32(q, off); memcpy(q + 4, f + off, k);
        msg(XF_CHUNK, q, 4 + k);
        if (acked(XF_CHUNK) != XR_OK) return -1;
    }
    msg(XF_END, f, sizeof(bank_hdr_t));
    return acked(XF_END);
}
/* a bank written as the page does now: SUMS, then the blocks that differ alone. END's result, -1 earlier; *sent its CHUNKs */
static int patch_bank(const uint8_t *f, uint32_t total, uint32_t *sent)
{
    uint8_t q[5 + 256] = { XFER_BANK }, map[BANK_MAP] = { 0 };
    *sent = 0;
    w32(q + 1, total);
    msg(XF_SUMS, q, 5);
    uint32_t n = (total - BANK_DATA + 4095u) / 4096u;
    if (rx_cmd != XF_SUMMED || rx_n != 4u * n) return -1;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t at = BANK_DATA + i * 4096u, k = total - at < 4096u ? total - at : 4096u;
        if (r32(rx + 4 * i) != crc32b(0, f + at, k)) map[i / 8] |= (uint8_t)(1u << (i % 8));
    }
    q[0] = XFER_BANK; w32(q + 1, total); memcpy(q + 5, map, sizeof map);
    msg(XF_BEGIN, q, 5 + sizeof map);
    if (acked(XF_BEGIN) != XR_OK) return -1;
    for (uint32_t off = BANK_DATA; off < total; off += 256) {
        uint32_t i = (off - BANK_DATA) / 4096u, k = total - off < 256 ? total - off : 256;
        if (!(map[i / 8] >> (i % 8) & 1)) continue;
        w32(q, off); memcpy(q + 4, f + off, k);
        msg(XF_CHUNK, q, 4 + k);
        if (acked(XF_CHUNK) != XR_OK) return -1;
        ++*sent;
    }
    msg(XF_END, f, sizeof(bank_hdr_t));
    return acked(XF_END);
}
static void rehead(uint8_t *f)           /* a bank file's CRCs made again */
{
    bank_hdr_t h;
    memcpy(&h, f, sizeof h);
    h.crc = crc32b(0, f + BANK_DATA, h.total - BANK_DATA);
    h.hcrc = crc32b(0, (const uint8_t *)&h, offsetof(bank_hdr_t, hcrc));
    memcpy(f, &h, sizeof h);
}
static void patch_tests(void)            /* (claimed, the bank empty) */
{
    static uint8_t a[BANK_BYTES], b[BANK_BYTES];
    uint32_t bt = make_bank(16, 3), sent, full;
    memcpy(a, bankf, bt); memcpy(b, bankf, bt);
    WANT(patch_bank(a, bt, &full) == XR_OK && full == (bt - BANK_DATA + 255u) / 256u, "patch: a first bank: %u chunks of %u", full, (bt - BANK_DATA + 255u) / 256u);
    WANT(patch_bank(a, bt, &sent) == XR_OK && sent == 0 && list() && B.count == 16, "patch: the same again: %u chunks", sent);
    uint32_t h0 = B.hcrc, c0 = B.crc;
    memcpy(b + 16 + 32, "OTHER", 5); rehead(b);          /* renamed: the header alone, told apart by its own CRC */
    WANT(patch_bank(b, bt, &sent) == XR_OK && sent == 0 && list() && B.hcrc != h0 && B.crc == c0, "patch: a rename: %u chunks", sent);
    WANT(!memcmp(bank_usable()->e[1].name, "OTHER", 5) && r32(b + offsetof(bank_hdr_t, hcrc)) == B.hcrc, "patch: the name or LIST's mark");
    b[BANK_DATA + 0x3000 + 5] ^= 1; rehead(b);           /* a byte: its block */
    WANT(patch_bank(b, bt, &sent) == XR_OK && sent == 16 && list() && B.count == 16, "patch: one block: %u chunks", sent);
    WANT(!memcmp(ff_mem + BANK_AT, b, sizeof(bank_hdr_t)) && !memcmp(ff_mem + BANK_AT + BANK_DATA, b + BANK_DATA, bt - BANK_DATA), "patch: the flash is not the file");
    {   /* shorter by its last sample: what is past its end in the last block does not count */
        bank_hdr_t h;
        memcpy(&h, b, sizeof h);
        h.count = 15; h.total = h.e[15].off; memset(&h.e[15], 0, sizeof h.e[15]);
        memcpy(a, b, bt); memcpy(a, &h, sizeof h); rehead(a);
        WANT((h.total & 4095u) != 0 && patch_bank(a, h.total, &sent) == XR_OK && sent == 0 && list() && B.count == 15, "patch: the last sample out: %u chunks", sent);
        WANT(patch_bank(b, bt, &sent) == XR_OK && sent == 0, "patch: and back, its bytes still there: %u chunks", sent);
    }
    /* a CHUNK in a block BEGIN did not name; a map that leaves out a changed block: END says no, the bank empty */
    uint8_t q[5 + 256] = { XFER_BANK };
    uint32_t w0;
    w32(q + 1, bt); memset(q + 5, 0, BANK_MAP); q[5] = 2;
    msg(XF_BEGIN, q, 5 + BANK_MAP);
    WANT(acked(XF_BEGIN) == XR_OK, "patch: BEGIN with a map: %d", acked(XF_BEGIN));
    w0 = ff_writes; w32(q, BANK_DATA); memset(q + 4, 0, 256);
    msg(XF_CHUNK, q, 260);
    WANT(acked(XF_CHUNK) == XR_BAD_FILE && ff_writes == w0, "patch: a CHUNK in a kept block: %d", acked(XF_CHUNK));
    msg(XF_END, b, sizeof(bank_hdr_t));
    WANT(acked(XF_END) == XR_BAD_FILE && list() && B.claimed && !B.count, "patch: an erased block left empty passed: %d", acked(XF_END));
    WANT(patch_bank(b, bt, &sent) == XR_OK && sent == 16, "patch: only what is missing after it: %u chunks", sent);
    /* SUMS: nothing written; refused while playing, for another slot, past the region */
    w0 = ff_writes; q[0] = XFER_BANK; w32(q + 1, BANK_BYTES + 1u);
    msg(XF_SUMS, q, 5); WANT(acked(XF_SUMS) == XR_BAD_FILE, "SUMS past the region: %d", acked(XF_SUMS));
    w32(q + 1, BANK_BYTES); msg(XF_SUMS, q, 5); WANT(rx_cmd == XF_SUMMED && rx_n == 4u * BANK_BLOCKS, "SUMS of the whole region: %u", rx_n);
    w32(q + 1, BANK_DATA); msg(XF_SUMS, q, 5); WANT(rx_cmd == XF_SUMMED && rx_n == 0, "SUMS of an empty bank: %u", rx_n);
    q[0] = 0; msg(XF_SUMS, q, 5); WANT(acked(XF_SUMS) == XR_BAD_MSG && ff_writes == w0, "SUMS of a project slot: %d", acked(XF_SUMS));
    /* the power cut at every write of a patch: the bank empty or whole; the next goes through, no more than a full one */
    bt = make_bank(16, 3); memcpy(a, bankf, bt);
    w0 = ff_writes;
    WANT(patch_bank(a, bt, &sent) == XR_OK, "patch: before the cuts");
    uint32_t writes = ff_writes - w0, bad = 0, unclaimed = 0;
    for (uint32_t cut = 0; cut <= writes; cut++) {
        const uint8_t *to = cut & 1 ? a : b, *from = cut & 1 ? b : a;
        if (patch_bank(from, bt, &sent) != XR_OK) bad++;
        ff_fail_after = (int)cut;
        patch_bank(to, bt, &sent);
        ff_fail_after = -1;
        msg(XF_ABORT, 0, 0);
        bank_init();
        const bank_hdr_t *h = bank_usable();
        if (h && h->count && h->count != 16) bad++;
        if (!bank_claimed()) {           /* (cut between the header block's erase and its new header: claimed again, as the page does) */
            unclaimed++;
            msg(XF_CLAIM, 0, 0);
            if (acked(XF_CLAIM) != XR_OK || patch_bank(to, bt, &sent) != XR_OK) bad++;
            continue;
        }
        if (patch_bank(to, bt, &sent) != XR_OK || sent > 32u || memcmp(ff_mem + BANK_AT + BANK_DATA, to + BANK_DATA, bt - BANK_DATA)) bad++;
    }
    WANT(!bad && writes > 20u && unclaimed <= 6u, "a power cut in a patch: %u bad, %u unclaimed of %u", bad, unclaimed, writes);
}
static void bank_tests(void)
{
    ff_reset(0xFF); bank_init(); model_new();
    /* unclaimed: the bank answers UNCLAIMED */
    WANT(list() && !B.claimed && B.total == 0 && B.room == BANK_BYTES, "LIST before a claim: claimed %d total %u", B.claimed, B.total);
    uint8_t q[8] = { XFER_BANK };
    w32(q + 1, 0x2000);
    msg(XF_BEGIN, q, 5);
    WANT(acked(XF_BEGIN) == XR_UNCLAIMED, "BEGIN of the bank unclaimed: %d", acked(XF_BEGIN));
    w32(q + 1, 0); q[5] = 0; q[6] = 1;
    msg(XF_READ, q, 7);
    WANT(acked(XF_READ) == XR_UNCLAIMED, "READ of the bank unclaimed: %d", acked(XF_READ));

    /* the eight slots saved (all outside the region), slot 2's then moved into it; an old slot 16 there too; and an
     * old slot 17 outside, which leaves no room outside for slot 2: CLAIM answers FULL and changes nothing */
    for (int sl = 0; sl < SAVE_SLOTS; sl++) { song(100 + sl, "S"); WANT(save_write(sl) == SAVE_OK, "bank: save %d", sl); }
    uint32_t c2 = copy_of(2), c5 = copy_of(5);
    memcpy(ff_mem + 0x97000, ff_mem + c2, 0x4000); memset(ff_mem + c2, 0xFF, 0x4000);       /* slot 2: in the region */
    memcpy(ff_mem + 0x9B000, ff_mem + c5, 0x4000); rename_copy(0x9B000, 16);                /* old 16: in the region */
    memcpy(ff_mem + c2, ff_mem + c5, 0x4000); rename_copy(c2, 17);                          /* old 17: outside */
    for (int c = 14; c < 23; c++)                                       /* old 18: the last copy outside left free */
        if (memcmp(ff_mem + copy_addr(c), "FM8P", 4)) { memcpy(ff_mem + copy_addr(c), ff_mem + c5, 0x4000); rename_copy(copy_addr(c), 18); break; }
    WANT(list() && L[2].in_region && L[16].in_region && !L[17].in_region && !L[3].in_region,
         "LIST: in the region 2 %d 16 %d 17 %d", L[2].in_region, L[16].in_region, L[17].in_region);
    uint32_t w0 = ff_writes;
    msg(XF_CLAIM, 0, 0);
    WANT(acked(XF_CLAIM) == XR_FULL && ff_writes == w0, "CLAIM with no room outside: %d, %u writes", acked(XF_CLAIM), ff_writes - w0);
    q[0] = 17;
    msg(XF_ERASE, q, 1);
    WANT(acked(XF_ERASE) == XR_OK, "ERASE old 17");
    flags_now = XFER_PLAYING;
    msg(XF_CLAIM, 0, 0);
    WANT(acked(XF_CLAIM) == XR_BUSY, "CLAIM while playing: %d", acked(XF_CLAIM));
    flags_now = 0;
    msg(XF_CLAIM, 0, 0);
    WANT(acked(XF_CLAIM) == XR_OK, "CLAIM: %d", acked(XF_CLAIM));
    WANT(list() && B.claimed && B.usable && B.count == 0 && B.total == BANK_DATA, "LIST after the claim: %d %d %d %u", B.claimed, B.usable, B.count, B.total);
    WANT(L[2].state == 1 && !L[2].in_region && L[16].state == 0, "after the claim: slot 2 %d (in region %d), old 16 %d", L[2].state, L[2].in_region, L[16].state);
    model_new();
    WANT(save_load(2) == SAVE_OK && prj.tempo == 102, "slot 2 after the claim: tempo %d", prj.tempo);
    int dirty = 0;
    for (uint32_t a = BANK_AT + 0x1000; a < BANK_END; a++) dirty |= ff_mem[a] != 0xFF;
    WANT(!dirty, "the region past the bank's header is not erased");
    /* claimed: the saves never go there */
    for (int k = 0; k < 4; k++) for (int sl = 0; sl < SAVE_SLOTS; sl++) { song(200 + sl, "T"); save_write(sl); }
    int in = 0;
    for (uint32_t a = BANK_AT; a < BANK_END; a += 0x4000) in += !memcmp(ff_mem + a, "FM8P", 4);
    WANT(in == 0, "claimed: %d copies saved into the region", in);

    /* a bank written, listed, read back; usable after a power-on */
    uint32_t bt = make_bank(3, 11);
    WANT(write_bank(bankf, bt) == XR_OK, "the bank's write: %d", acked(XF_END));
    WANT(list() && B.usable && B.count == 3 && B.total == bt && B.crc == crc32b(0, bankf + BANK_DATA, bt - BANK_DATA),
         "LIST after the bank: usable %d count %d total %u", B.usable, B.count, B.total);
    static uint8_t back[BANK_BYTES];
    int same = 1;
    for (uint32_t off = 0; off < bt; off += 256) {
        uint8_t r[7] = { XFER_BANK };
        w32(r + 1, off); r[5] = 0; r[6] = 1;
        msg(XF_READ, r, 7);
        uint32_t want = bt - off < 256 ? bt - off : 256;
        if (rx_cmd != XF_DATA || rx_n != 5 + want) { same = 0; break; }
        memcpy(back + off, rx + 5, want);
    }
    WANT(same && !memcmp(back + BANK_DATA, bankf + BANK_DATA, bt - BANK_DATA) && !memcmp(back, bankf, sizeof(bank_hdr_t)), "the bank read back differs");
    bank_init();
    WANT(bank_usable() && bank_usable()->count == 3 && bank_usable()->e[1].slices == 4, "the bank after a power-on");
    /* a bad bank: refused, and an empty bank left (still claimed) */
    static uint8_t bad[BANK_BYTES];
    memcpy(bad, bankf, bt); bad[BANK_DATA + 100] ^= 1;
    WANT(write_bank(bad, bt) == XR_BAD_FILE, "a damaged bank: %d", acked(XF_END));
    WANT(list() && B.claimed && B.usable && B.count == 0, "after a damaged bank: claimed %d count %d", B.claimed, B.count);
    /* the power cut at every write of a bank's upload: claimed, and the bank empty or whole, never broken */
    uint32_t w1 = ff_writes;
    WANT(write_bank(bankf, bt) == XR_OK, "the bank again");
    uint32_t writes = ff_writes - w1, bad_cuts = 0;
    for (uint32_t cut = 0; cut < writes; cut += 7) {
        ff_fail_after = (int)cut;
        write_bank(bankf, bt);
        ff_fail_after = -1;
        msg(XF_ABORT, 0, 0);
        bank_init();
        const bank_hdr_t *h = bank_usable();
        int ok = bank_claimed() && (!h || h->count == 0 || h->count == 3);
        if (!ok) bad_cuts++;
    }
    WANT(bad_cuts == 0, "a power cut in a bank's upload left it broken %u times", bad_cuts);
    WANT(write_bank(bankf, bt) == XR_OK, "the bank after the cuts");
    q[0] = XFER_BANK; msg(XF_ERASE, q, 1);
    patch_tests();
    bt = make_bank(3, 11);
    /* ERASE: an empty bank, still claimed */
    q[0] = XFER_BANK;
    msg(XF_ERASE, q, 1);
    WANT(acked(XF_ERASE) == XR_OK && list() && B.claimed && B.count == 0, "ERASE of the bank: %d %d", B.claimed, B.count);

    /* ERASE DATA (save_wipe) with a bank: copy 0's block is its header -- unclaimed at once, not at the next start */
    WANT(write_bank(bankf, bt) == XR_OK, "a bank before the wipe");
    save_wipe();
    WANT(!bank_claimed() && !bank_usable(), "after save_wipe the bank still reads claimed %d / usable %d", bank_claimed(), !!bank_usable());

    /* the power cut at every write of a CLAIM, with a slot's only save in copy 0 (0x93000, the bank's header block):
     * after each, a power-on, the slot loads; a CLAIM again, it still loads */
    {
        uint32_t writes = 0, bad = 0;
        for (int pass = 0; pass < 2; pass++) {
            for (uint32_t cut = 0; pass == 0 ? cut < 1 : cut <= writes; cut++) {
                ff_reset(0xFF); bank_init();
                song(123, "ZERO");                        /* (bigger than a block: its stream past 0x94000) */
                for (int ph = 10; ph < 60; ph++)
                    for (int st = 0; st < 16; st++) { prj.phrases[ph].s[st].note = (uint8_t)(30 + (ph + st) % 60); prj.phrases[ph].s[st].vel = (uint8_t)(st * 5); }
                WANT(save_write(4) == SAVE_OK && save_size() > 4096u, "claim cuts: save 4 (%u bytes)", save_size());
                uint32_t at = copy_of(4);
                memcpy(ff_mem + 0x93000, ff_mem + at, 0x4000); memset(ff_mem + at, 0xFF, 0x4000);
                for (int sl = 0; sl < 3; sl++) { song(60 + sl, "X"); save_write(sl); }
                if (pass == 0) {                          /* (counted: the claim's writes) */
                    uint32_t w0 = ff_writes;
                    msg(XF_CLAIM, 0, 0);
                    writes = ff_writes - w0;
                    continue;
                }
                ff_fail_after = (int)cut;
                msg(XF_CLAIM, 0, 0);
                ff_fail_after = -1;
                bank_init();                              /* (a power-on) */
                model_new();
                int r1 = save_load(4), t1 = prj.tempo;
                msg(XF_CLAIM, 0, 0);
                int again = acked(XF_CLAIM);
                bank_init(); model_new();
                int r2 = save_load(4), t2 = prj.tempo;
                if (r1 != SAVE_OK || t1 != 123 || again != XR_OK || r2 != SAVE_OK || t2 != 123) {
                    if (bad++ < 3) printf("  cut after %u writes: load %d tempo %d, claim again %d, load %d tempo %d\n", cut, r1, t1, again, r2, t2);
                }
            }
        }
        WANT(writes > 50 && bad == 0, "a power cut in a CLAIM lost the slot's project %u times of %u", bad, writes + 1);
    }
}

/* the sound's view of the bank (bank_on_change): never on a bank while its region is erased or its header or
 * samples rewritten (an empty bank, no samples, may stay while the data's blocks are erased and written) */
/* ---- the library (slot 81) ---- */
static uint8_t libf[INST_LIB_FILE], libx[INST_LIB_FILE], liby[INST_LIB_FILE];
static uint32_t lib_crc(const uint8_t *f)   /* LIST's: the entry pages, the headers left out */
{
    uint32_t c = 0;
    for (int g = 0; g < 8; g++) c = crc32b(c, f + g * 4096 + 256, 15 * 256);
    return c;
}
static int read_lib(uint8_t *out)       /* 1: the whole file read */
{
    for (uint32_t off = 0; off < INST_LIB_FILE; off += 256) {
        uint8_t q[7] = { XFER_LIB };
        w32(q + 1, off); q[5] = 0; q[6] = 1;
        msg(XF_READ, q, 7);
        if (rx_cmd != XF_DATA || rx_n != 5 + 256 || rx[0] != XFER_LIB || r32(rx + 1) != off) return 0;
        memcpy(out + off, rx + 5, 256);
    }
    return 1;
}
static int write_lib(const uint8_t *f, int again)   /* END's result, or -1 earlier (again: each page sent twice) */
{
    uint8_t q[5 + 256];
    q[0] = XFER_LIB; w32(q + 1, INST_LIB_FILE);
    msg(XF_BEGIN, q, 5);
    if (acked(XF_BEGIN) != XR_OK) return -1;
    for (uint32_t off = 0; off < INST_LIB_FILE; off += 256) {
        for (int t = 0; t <= again; t++) {
            w32(q, off); memcpy(q + 4, f + off, 256);
            msg(XF_CHUNK, q, 4 + 256);
            if (acked(XF_CHUNK) != XR_OK) return -1;
        }
    }
    msg(XF_END, 0, 0);
    return acked(XF_END);
}
static void lib_put(int slot, const char *name)
{
    model_inst_default(&prj.insts[0], IT_WAVSYNTH);
    memset(prj.insts[0].name, 0, F8_NAME); memcpy(prj.insts[0].name, name, strlen(name));
    WANT(inst_lib_write(slot, 0) == SAVE_OK, "library: write slot %d", slot);
}
static int lib_name_is(int slot, const char *name)
{
    f8_inst_t in;
    static inst_slot_t sl[INST_SLOTS];
    inst_lib_scan(sl);                  /* (peek reads the last scan's blocks) */
    return inst_lib_peek(slot, &in) == SAVE_OK && !strncmp(in.name, name, F8_NAME);
}
static void lib_tests(void)
{
    inst_lib_wipe();
    WANT(list() && LB.has == 1 && LB.entries == 0, "LIST: the library empty (has %d, %d entries)", LB.has, LB.entries);
    model_new();
    lib_put(0, "KICKY"); lib_put(16, "PAD"); lib_put(119, "LAST");
    WANT(list() && LB.entries == 3, "LIST: %d library entries, not 3", LB.entries);
    WANT(read_lib(libx) && lib_crc(libx) == LB.crc, "the library read: its CRC not LIST's");
    /* a second library: one renamed, one gone, one new (another group) */
    lib_put(0, "SNARE"); inst_lib_delete(16); lib_put(30, "BASS");
    WANT(list() && LB.entries == 3 && read_lib(liby), "the second library");
    /* ERASE: empty */
    uint8_t q[8] = { XFER_LIB };
    msg(XF_ERASE, q, 1);
    WANT(acked(XF_ERASE) == XR_OK && list() && LB.entries == 0, "ERASE of the library: %d entries", LB.entries);
    /* the first one written back, every page twice (retries): as it was */
    WANT(write_lib(libx, 1) == XR_OK, "the library's write: %d", acked(XF_END));
    WANT(list() && LB.entries == 3 && read_lib(libf), "the library written back: %d entries", LB.entries);
    WANT(lib_name_is(0, "KICKY") && lib_name_is(16, "PAD") && lib_name_is(119, "LAST") && !lib_name_is(30, "BASS"),
         "the library's entries after the write");
    /* the entries' pages the same (the headers' sequence numbers are the device's own) */
    int same = 1;
    for (int g = 0; g < 8; g++) same &= !memcmp(libf + g * 4096 + 256, libx + g * 4096 + 256, 15 * 256);
    WANT(same, "the library's entries read back differ");
    /* while playing: refused */
    flags_now = XFER_PLAYING;
    q[0] = XFER_LIB; w32(q + 1, INST_LIB_FILE);
    msg(XF_BEGIN, q, 5);
    WANT(acked(XF_BEGIN) == XR_BUSY, "the library's BEGIN while playing: %d", acked(XF_BEGIN));
    flags_now = 0;
    /* the wrong size; a page out of order; END before every group */
    q[0] = XFER_LIB; w32(q + 1, INST_LIB_FILE - 256);
    msg(XF_BEGIN, q, 5);
    WANT(acked(XF_BEGIN) == XR_BIG, "the library's BEGIN of the wrong size: %d", acked(XF_BEGIN));
    q[0] = XFER_LIB; w32(q + 1, INST_LIB_FILE);
    msg(XF_BEGIN, q, 5);
    { uint8_t c[4 + 256]; w32(c, 512); memcpy(c + 4, liby + 512, 256); msg(XF_CHUNK, c, 4 + 256); }
    WANT(acked(XF_CHUNK) == XR_BAD_FILE, "a library page with no header before it: %d", acked(XF_CHUNK));
    msg(XF_END, 0, 0);
    WANT(acked(XF_END) == XR_NOT_BEGUN, "END after a refused page: %d", acked(XF_END));
    /* a damaged entry in group 2 (slot 30's): groups 0-1 written, group 2 as it was, refused */
    memcpy(libf, liby, sizeof libf);
    libf[2 * 4096 + 256 * 1 + 7] ^= 0x40;
    WANT(write_lib(libf, 0) == -1 && acked(XF_CHUNK) == XR_BAD_FILE, "a damaged library: not refused (%d)", acked(XF_CHUNK));
    WANT(lib_name_is(0, "SNARE") && !lib_name_is(16, "PAD") && !lib_name_is(30, "BASS") && lib_name_is(119, "LAST"),
         "after a damaged library: groups 0-1 the new, 2 and on the old");
    WANT(write_lib(liby, 0) == XR_OK && list() && LB.entries == 3 && lib_name_is(30, "BASS"), "the second library whole");
    WANT(read_lib(libf) && lib_crc(libf) == LB.crc && lib_crc(liby) == LB.crc, "LIST's library CRC is not the file's");
    /* a power cut at every write: each group the old or the new, never broken */
    WANT(write_lib(libx, 0) == XR_OK, "the first library again");
    uint32_t w1 = ff_writes;
    WANT(write_lib(liby, 0) == XR_OK, "the second library again");
    uint32_t writes = ff_writes - w1, bad = 0;
    for (uint32_t cut = 0; cut < writes; cut++) {
        WANT(write_lib(libx, 0) == XR_OK, "cuts: the first library");
        ff_fail_after = (int)cut;
        write_lib(liby, 0);
        ff_fail_after = -1;
        msg(XF_ABORT, 0, 0);
        if (!read_lib(libf)) { bad++; continue; }
        for (int g = 0; g < 8; g++) {
            const uint8_t *e = libf + g * 4096 + 256;
            if (memcmp(e, libx + g * 4096 + 256, 15 * 256) && memcmp(e, liby + g * 4096 + 256, 15 * 256)) bad++;
        }
    }
    WANT(writes > 12 && bad == 0, "a power cut in a library's upload broke a group %u times (of %u cuts)", bad, writes);
    /* an empty library over a full one, cut at every write; each group full (the old) or empty, never an older copy.
     * Group 1 given a stale second block first (a copy left by an earlier cut: the same entries, an older number) */
    {
        static uint8_t empty[INST_LIB_FILE];
        memset(empty, 0xFF, sizeof empty);
        uint32_t w2 = ff_writes;
        WANT(write_lib(liby, 0) == XR_OK && write_lib(empty, 0) == XR_OK, "an empty library written");
        uint32_t n2 = ff_writes - w2, bad2 = 0;
        for (uint32_t cut = 0; cut < n2 + 4; cut++) {
            WANT(write_lib(libx, 0) == XR_OK, "cuts (empty): the first library");
            /* a stale copy of group 1: STALE saved, its block kept aside with sequence number 1, PAD saved over it
             * (which erases the STALE block), then the kept block put back into a free one */
            static uint8_t blk[4096];
            lib_put(16, "STALE");
            uint32_t from = 0, to = 0;
            for (int b = 0; b < 9; b++) {
                uint32_t a = 0xD7000u + (uint32_t)b * 4096u;
                if (!memcmp(ff_mem + a, "FM8I", 4) && ff_mem[a + 5] == 1) from = a;
            }
            if (from) { memcpy(blk, ff_mem + from, 4096); w32(blk + 8, 1); w32(blk + 20, crc32b(0, blk, 20)); }
            lib_put(16, "PAD");
            for (int b = 8; b >= 0 && !to; b--) {   /* (the highest free block: after the newest, by index) */
                uint32_t a = 0xD7000u + (uint32_t)b * 4096u;
                int blank = 1;
                for (int i = 0; i < 4096 && blank; i++) blank = ff_mem[a + i] == 0xFF;
                if (blank) to = a;
            }
            if (from && to) memcpy(ff_mem + to, blk, 4096);
            WANT(from && to && lib_name_is(16, "PAD"), "cuts (empty): the stale copy made (from %X to %X, PAD %d)", from, to, lib_name_is(16, "PAD"));
            ff_fail_after = (int)cut;
            write_lib(empty, 0);
            ff_fail_after = -1;
            msg(XF_ABORT, 0, 0);
            if (lib_name_is(16, "STALE")) bad2++;
            /* (clean up: the stale block gone for the next round) */
            write_lib(empty, 0);
        }
        WANT(bad2 == 0, "emptying the library: a cut brought back an older copy %u times (of %u)", bad2, n2 + 4);
    }
    printf("xfer: the library through %u power cuts\n", writes);
}

static const bank_hdr_t *live;
static uint32_t live_sets, region_writes, live_bad;
static void watch_live(const bank_hdr_t *h) { live = h; live_sets += h != 0; }
static void watch_write(uint32_t a, uint32_t n, int erase)
{
    if (a >= BANK_END || a + n <= BANK_AT) return;
    region_writes++;
    (void)erase;
    if (live && (a < BANK_AT + BANK_DATA || live->count)) live_bad++;
}

/* the custom theme (slot 82): a 60-byte file out and in; refused when not whole; taken while the player runs */
static uint32_t crc32_of(const uint8_t *p, uint32_t n)
{
    uint32_t c = ~0u;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c & 1u ? (c >> 1) ^ 0xEDB88320u : c >> 1; }
    return ~c;
}
static int theme_in(const uint8_t *f, uint32_t total, uint32_t chunk_len)   /* BEGIN, one CHUNK, END: END's result (or -1) */
{
    uint8_t q[5 + 256];
    q[0] = XFER_THEME; w32(q + 1, total);
    msg(XF_BEGIN, q, 5);
    if (acked(XF_BEGIN) != XR_OK) return -1;
    w32(q, 0); memcpy(q + 4, f, chunk_len);
    msg(XF_CHUNK, q, 4 + chunk_len);
    if (acked(XF_CHUNK) != XR_OK) return -1;
    msg(XF_END, 0, 0);
    return acked(XF_END);
}
static void theme_tests(void)
{
    settings_default();
    for (int k = 0; k < 16; k++) { settings.custom[k][0] = (uint8_t)k; settings.custom[k][1] = (uint8_t)(0x80 + k); settings.custom[k][2] = (uint8_t)(0xF0 - k); }
    WANT(list() && TH.has == 1, "LIST has no theme block (%d)", TH.has);
    uint8_t q[7] = { XFER_THEME, 0, 0, 0, 0, 0, 1 };
    msg(XF_READ, q, 7);
    WANT(rx_cmd == XF_DATA && rx_n == 5 + XFER_THEME_BYTES && rx[0] == XFER_THEME, "READ of the theme: cmd %02X, %u bytes", rx_cmd, rx_n);
    uint8_t f[XFER_THEME_BYTES];
    memcpy(f, rx + 5, sizeof f);
    WANT(!memcmp(f, "F8TH", 4) && f[4] == 1 && f[5] == 16 && f[8 + 3 * 3 + 1] == 0x83, "the theme file's shape: %.4s %u %u, role 3 green %02X", f, f[4], f[5], f[8 + 3 * 3 + 1]);
    WANT(r32(f + 56) == crc32_of(f, 56) && TH.crc == r32(f + 56), "the theme's CRC: file %08X, LIST %08X", r32(f + 56), TH.crc);
    /* written back changed (the player running: not refused), it is the custom theme and counts as loaded */
    uint32_t loaded0 = settings_loaded;
    f[8 + 5 * 3] = 0x12; f[8 + 5 * 3 + 1] = 0x34; f[8 + 5 * 3 + 2] = 0x56;
    w32(f + 56, crc32_of(f, 56));
    flags_now = XFER_PLAYING;
    WANT(theme_in(f, XFER_THEME_BYTES, XFER_THEME_BYTES) == XR_OK, "the theme written while playing: refused");
    flags_now = 0;
    WANT(settings.custom[5][0] == 0x12 && settings.custom[5][1] == 0x34 && settings.custom[5][2] == 0x56 && settings.custom_set == 1 &&
         settings.theme == SET_THEMES - 1 && settings_loaded == loaded0 + 1,
         "the theme taken: role 5 %02X%02X%02X, made %d, theme %d, loaded %u", settings.custom[5][0], settings.custom[5][1],
         settings.custom[5][2], settings.custom_set, settings.theme, settings_loaded - loaded0);
    /* refused when not whole: a bad CRC, a bad magic, short, wrong total -- and nothing changes */
    uint8_t keep[16][3];
    memcpy(keep, settings.custom, sizeof keep);
    {   /* an offset that wraps round: refused, nothing written before the buffer (the sanitizer watches) */
        uint8_t w[4 + 32] = { 0 };
        q[0] = XFER_THEME; w32(q + 1, XFER_THEME_BYTES); msg(XF_BEGIN, q, 5);
        w32(w, 0xFFFFFFF0u); msg(XF_CHUNK, w, sizeof w);
        WANT(acked(XF_CHUNK) == XR_BIG, "a theme CHUNK at a wrapping offset: %d", acked(XF_CHUNK));
    }
    uint8_t bad[XFER_THEME_BYTES];
    memcpy(bad, f, sizeof bad); bad[8] ^= 0x55;
    WANT(theme_in(bad, XFER_THEME_BYTES, XFER_THEME_BYTES) == XR_BAD_FILE, "a theme with a wrong CRC was taken");
    memcpy(bad, f, sizeof bad); bad[0] = 'X'; w32(bad + 56, crc32_of(bad, 56));
    WANT(theme_in(bad, XFER_THEME_BYTES, XFER_THEME_BYTES) == XR_BAD_FILE, "a theme with a wrong magic was taken");
    WANT(theme_in(f, XFER_THEME_BYTES, XFER_THEME_BYTES - 7) == XR_BAD_FILE, "a short theme was taken");
    q[0] = XFER_THEME; w32(q + 1, 61);
    msg(XF_BEGIN, q, 5);
    WANT(acked(XF_BEGIN) == XR_BAD_FILE, "BEGIN of a theme of another size: %d", acked(XF_BEGIN));
    WANT(!memcmp(keep, settings.custom, sizeof keep) && settings_loaded == loaded0 + 1, "a refused theme changed the custom colors");
    msg(XF_ABORT, 0, 0);
}

int main(int argc, char **argv)
{
    ff_reset(0xFF);
    bank_on_change(watch_live);
    ff_on_write = watch_write;
    model_new();

    /* the packing: every byte value through and back */
    {
        uint8_t q[7 + 256];
        q[0] = 0; w32(q + 1, 0); q[5] = 0; q[6] = 1;
        msg(XF_READ, q, 7);                           /* (an empty slot: NONE) */
        WANT(acked(XF_READ) == XR_NONE, "READ of an empty slot: not NONE (cmd %02X)", rx_cmd);
    }

    /* LIST, empty */
    WANT(list() == SAVE_SLOTS_ALL, "LIST: %u bytes, not %d slots", rx_n, SAVE_SLOTS);
    int empty = 1;
    for (int s = 0; s < SAVE_SLOTS_ALL; s++) empty &= L[s].state == 0;
    WANT(empty, "LIST of an empty flash shows a save");
    WANT(rx_wire <= 640, "LISTED is %u bytes on the wire: over the device's 640", rx_wire);

    /* a save, listed and read out */
    song(133, "MY SONG");
    WANT(save_write(3) == SAVE_OK, "save_write");
    WANT(list() && L[3].state == 1 && !strcmp(L[3].name, "MY SONG"), "LIST: slot 3 %d %s", L[3].state, L[3].name);
    uint32_t t3, c3; int ok3;
    WANT(save_file_info(3, &t3, &c3, &ok3) && L[3].total == t3 && L[3].crc == c3, "LIST: slot 3's length or CRC");
    uint32_t n = read_file(3);
    WANT(n == t3 && n > 256, "READ: %u bytes, not %u", n, t3);
    static uint8_t ref[0x4000];
    WANT(save_file_read(3, 0, ref, t3) == SAVE_OK && !memcmp(ref, file, n), "READ: the file is not the copy");

    /* written into another slot: the same project loads from it */
    WANT(write_file(7, file, n, -1) == XR_OK, "write into slot 7: %d", acked(XF_END));
    WANT(list() && L[7].state == 1 && L[7].crc == c3 && L[7].total == t3 && !strcmp(L[7].name, "MY SONG"),
         "LIST after the write: slot 7 %d crc %08X", L[7].state, L[7].crc);
    model_new();
    WANT(save_load(7) == SAVE_OK && prj.tempo == 133 && prj.phrases[5].s[2].note == 50 && prj.insts[3].type == IT_FMSYNTH,
         "slot 7 loads otherwise (tempo %d)", prj.tempo);
    WANT(save_load(3) == SAVE_OK && prj.tempo == 133, "slot 3 still loads");

    /* over a slot that has a save: the new one counts, the old copy goes */
    song(90, "OTHER");
    WANT(save_write(5) == SAVE_OK, "save_write 5");
    uint32_t n9 = read_file(5);
    static uint8_t f9[0x4000];
    memcpy(f9, file, n9);
    WANT(write_file(7, f9, n9, -1) == XR_OK && list() && !strcmp(L[7].name, "OTHER"), "slot 7 overwritten: %s", L[7].name);
    model_new();
    WANT(save_load(7) == SAVE_OK && prj.tempo == 90, "slot 7 after the overwrite: tempo %d", prj.tempo);

    /* refused, short or bad: slot 7 keeps OTHER */
    flags_now = XFER_PLAYING;
    uint8_t q[8] = { 7 };
    w32(q + 1, n);
    msg(XF_BEGIN, q, 5);
    WANT(acked(XF_BEGIN) == XR_BUSY, "BEGIN while playing: %d, not BUSY", acked(XF_BEGIN));
    msg(XF_ERASE, q, 1);
    WANT(acked(XF_ERASE) == XR_BUSY, "ERASE while playing: %d, not BUSY", acked(XF_ERASE));
    flags_now = 0;
    w32(q, 256);
    msg(XF_CHUNK, q, 8);
    WANT(acked(XF_CHUNK) == XR_NOT_BEGUN, "CHUNK with no BEGIN: %d", acked(XF_CHUNK));
    WANT(n > 512, "the test project fills two pages (%u)", n);
    WANT(write_file(7, file, n, 1) == XR_BAD_FILE, "END with a page missing: %d, not BAD_FILE", acked(XF_END));
    static uint8_t bad[0x4000];
    memcpy(bad, file, n); bad[20] ^= 1;               /* (the header's length: its own CRC no longer matches) */
    WANT(write_file(7, bad, n, -1) == XR_BAD_FILE, "a corrupt header: %d", acked(XF_END));
    memcpy(bad, file, n); bad[300] ^= 0x40;           /* (the stream: the header's CRC no longer matches) */
    WANT(write_file(7, bad, n, -1) == XR_BAD_FILE, "a corrupt stream: %d", acked(XF_END));
    q[0] = 7; w32(q + 1, 0x8000);
    msg(XF_BEGIN, q, 5);
    WANT(acked(XF_BEGIN) == XR_BIG, "BEGIN over a copy's room: %d", acked(XF_BEGIN));
    WANT(list() && L[7].state == 1 && !strcmp(L[7].name, "OTHER"), "slot 7 after the refusals: %s", L[7].name);

    /* the power cut at every write of an upload: slot 7 is OTHER or MY SONG, whole, never broken */
    {
        uint32_t w0 = ff_writes;
        WANT(write_file(7, file, n, -1) == XR_OK, "the upload, counted");
        uint32_t writes = ff_writes - w0, cuts = 0;
        WANT(write_file(7, f9, n9, -1) == XR_OK, "back to OTHER");
        for (uint32_t cut = 0; cut < writes; cut++) {
            ff_fail_after = (int)cut;
            write_file(7, file, n, -1);
            ff_fail_after = -1;
            msg(XF_ABORT, 0, 0);
            model_new();
            int rc = save_load(7);
            WANT(rc == SAVE_OK && (prj.tempo == 90 || prj.tempo == 133), "cut after %u writes: slot 7 %d tempo %d", cut, rc, prj.tempo);
            cuts++;
            if (prj.tempo == 133) WANT(write_file(7, f9, n9, -1) == XR_OK, "back to OTHER after cut %u", cut);
        }
        WANT(cuts > 3, "too few cuts tried (%u)", cuts);
    }

    /* a SAVE on the FM-1 in the middle of an upload: the upload's copy has no header yet, so the SAVE could take it
     * -- the device wins, the upload is dropped (its next page refused), and the SAVE loads whole. Into another slot,
     * then into the upload's own */
    for (int pass = 0; pass < 2; pass++) {
        int local = pass ? 6 : 2;
        uint8_t m[5 + 256];
        m[0] = 6; w32(m + 1, n);
        msg(XF_BEGIN, m, 5);
        WANT(acked(XF_BEGIN) == XR_OK, "mid-upload save %d: BEGIN", pass);
        w32(m, 256); memcpy(m + 4, file + 256, 256);
        msg(XF_CHUNK, m, 260);
        WANT(acked(XF_CHUNK) == XR_OK, "mid-upload save %d: the first page", pass);
        song(150 + pass, "LOCAL");
        WANT(save_write(local) == SAVE_OK, "mid-upload save %d: the SAVE", pass);
        w32(m, 512); memcpy(m + 4, file + 512, n - 512 < 256 ? n - 512 : 256);
        msg(XF_CHUNK, m, 4 + (n - 512 < 256 ? n - 512 : 256));
        WANT(acked(XF_CHUNK) == XR_NOT_BEGUN, "mid-upload save %d: the upload's next page %d, not NOT_BEGUN", pass, acked(XF_CHUNK));
        msg(XF_END, file, 256);
        WANT(acked(XF_END) == XR_NOT_BEGUN, "mid-upload save %d: END %d, not NOT_BEGUN", pass, acked(XF_END));
        model_new();
        WANT(save_load(local) == SAVE_OK && prj.tempo == 150 + pass && prj.phrases[5].s[2].note == 50,
             "mid-upload save %d: slot %d tempo %d -- the SAVE was damaged", pass, local, prj.tempo);
        WANT(save_load(7) == SAVE_OK && prj.tempo == 90, "mid-upload save %d: slot 7 tempo %d", pass, prj.tempo);
    }

    /* an OLD slot (a save from the firmware of 22 slots: slot 16 here, made by renaming slot 5's copy in the flash):
     * listed past the writable ones, read out, loaded, erased -- never written into */
    {
        uint32_t c5 = 0;
        for (uint32_t a = 0x93000; a < 0xFF000; a += 0x4000)
            if (!memcmp(ff_mem + a, "FM8P", 4) && ff_mem[a + 5] == 5) c5 = a;
        WANT(c5 != 0, "slot 5's copy not found in the flash");
        if (c5) {
            ff_mem[c5 + 5] = 16;                          /* (the header's slot, and its own CRC again) */
            uint32_t c = ~0u;
            for (int i = 0; i < 36; i++) { c ^= ff_mem[c5 + i]; for (int k = 0; k < 8; k++) c = c & 1 ? (c >> 1) ^ 0xEDB88320u : c >> 1; }
            c = ~c; ff_mem[c5 + 36] = (uint8_t)c; ff_mem[c5 + 37] = (uint8_t)(c >> 8); ff_mem[c5 + 38] = (uint8_t)(c >> 16); ff_mem[c5 + 39] = (uint8_t)(c >> 24);
        }
        WANT(list() && L[16].state == 1 && !strcmp(L[16].name, "OTHER") && L[5].state == 0, "LIST: the old slot 16 %d %s", L[16].state, L[16].name);
        WANT(read_file(16) == n9, "READ of the old slot 16");
        uint8_t m[5] = { 16 }; w32(m + 1, n9);
        msg(XF_BEGIN, m, 5);
        WANT(acked(XF_BEGIN) == XR_NONE, "BEGIN into the old slot 16: %d, not NONE", acked(XF_BEGIN));
        model_new();
        WANT(save_load(16) == SAVE_OK && prj.tempo == 90, "the old slot 16 loads: tempo %d", prj.tempo);
        WANT(save_write(16) != SAVE_OK, "a SAVE into the old slot 16 was taken");
        m[0] = 16;
        msg(XF_ERASE, m, 1);
        WANT(acked(XF_ERASE) == XR_OK && list() && L[16].state == 0, "ERASE of the old slot 16");
    }

    /* ERASE */
    q[0] = 3;
    msg(XF_ERASE, q, 1);
    WANT(acked(XF_ERASE) == XR_OK && list() && L[3].state == 0 && L[7].state == 1, "ERASE slot 3: %d", L[3].state);
    q[0] = SAVE_SLOTS_ALL;
    msg(XF_ERASE, q, 1);
    WANT(acked(XF_ERASE) == XR_NONE, "ERASE of slot %d: %d", SAVE_SLOTS_ALL, acked(XF_ERASE));

    {   /* WIPE: refused while playing, with other bytes, and with no app behind it; the app's failure is FLASH */
        msg(XF_WIPE, (const uint8_t *)"WIPE", 4);
        WANT(acked(XF_WIPE) == XR_BAD_MSG, "WIPE with no app: %d", acked(XF_WIPE));
        xfer_on_wipe(wipe_hook);
        flags_now = XFER_PLAYING; msg(XF_WIPE, (const uint8_t *)"WIPE", 4); flags_now = 0;
        WANT(acked(XF_WIPE) == XR_BUSY && !wipes, "WIPE while playing: %d, %d run", acked(XF_WIPE), wipes);
        msg(XF_WIPE, (const uint8_t *)"WIPF", 4);
        WANT(acked(XF_WIPE) == XR_BAD_MSG && !wipes, "WIPE misspelled: %d", acked(XF_WIPE));
        msg(XF_WIPE, 0, 0);
        WANT(acked(XF_WIPE) == XR_BAD_MSG && !wipes, "WIPE empty: %d", acked(XF_WIPE));
        msg(XF_WIPE, (const uint8_t *)"WIPE", 4);
        WANT(acked(XF_WIPE) == XR_OK && wipes == 1, "WIPE: %d, %d run", acked(XF_WIPE), wipes);
        wipe_rc = -1; msg(XF_WIPE, (const uint8_t *)"WIPE", 4);
        WANT(acked(XF_WIPE) == XR_FLASH, "WIPE, the flash refusing: %d", acked(XF_WIPE));
    }

    /* other messages of the prefix: no answer from the transfer; a short one: none either */
    rx_count = 0;
    msg(0x43, q, 2);
    msg(0x30, 0, 0);
    { uint8_t m[3] = { 0xF0, 0x7D, 0xF7 }; xfer_sysex(m, 3, 0, -1); }
    WANT(rx_count == 0, "the transfer answered %u messages not its own", rx_count);
    msg(0x5A, 0, 0);
    WANT(acked(0x5A) == XR_BAD_MSG, "an unknown transfer command: %d", acked(0x5A));
    /* the device's queue full: no answer, nothing breaks; asked again, it answers */
    plat_busy = 1; msg(XF_LIST, 0, 0); plat_busy = 0;
    WANT(list() == SAVE_SLOTS_ALL, "LIST after a refused send");

    bank_tests();
    lib_tests();
    theme_tests();
    /* a project renamed by the page (xfer.js renamed(), run_xfer.sh makes it): written, loaded, its NAME the new one */
    if (argc > 1) {
        FILE *fp = fopen(argv[1], "rb");
        uint32_t n = fp ? (uint32_t)fread(file, 1, sizeof file, fp) : 0;
        if (fp) fclose(fp);
        WANT(n > 256 && write_file(1, file, n, -1) == XR_OK, "the page's renamed project: written (%u bytes)", n);
        WANT(save_load(1) == SAVE_OK && !memcmp(prj.name, "AMEN JAM---", 12), "the page's renamed project loads as %.11s", prj.name);
        WANT(list() && !strcmp(L[1].name, "AMEN JAM---"), "the page's renamed project listed as %s", L[1].name);
    }
    /* the sound was off the bank at every write to its region (CLAIM, uploads, ERASE, the wipe, the cut ones) */
    WANT(live_bad == 0, "%u writes to the bank's region with the sound on a bank", live_bad);
    WANT(region_writes > 1000 && live_sets > 10, "the watch saw %u region writes, %u banks published", region_writes, live_sets);
    printf("xfer: the sound off the bank at all %u writes to its region (%u banks published)\n", region_writes, live_sets);
    printf("xfer: %d checks, %s\n", checks, fails ? "FAILED" : "all passed");
    return fails != 0;
}
