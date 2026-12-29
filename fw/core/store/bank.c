/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The sample bank in the flash (bank.h). */
#include <stddef.h>
#include <string.h>
#include "plat.h"
#include "bank.h"
#include "save.h"

static bank_hdr_t hdr;                  /* the header as the flash holds it (claimed: whole and right) */
static uint8_t claimed, usable;
static uint8_t pg[256];
static struct { uint8_t on, map[BANK_MAP]; uint32_t total; } wr;   /* the file being written */
static void (*on_change)(const bank_hdr_t *h);
void bank_on_change(void (*fn)(const bank_hdr_t *h)) { on_change = fn; }
void bank_drop(void) { if (on_change) on_change(0); }

uint32_t bank_crc32(uint32_t c, const uint8_t *p, uint32_t n)
{
    c = ~c;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = c & 1u ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    }
    return ~c;
}
static int hdr_ok(const bank_hdr_t *h)
{
    return !memcmp(h->magic, "FM8S", 4) && h->version == 1 &&
           bank_crc32(0, (const uint8_t *)h, offsetof(bank_hdr_t, hcrc)) == h->hcrc;
}
/* an entry's parts inside the file, its slices' table too */
static int entries_ok(const bank_hdr_t *h)
{
    if (h->count > BANK_ENTRIES || h->total < BANK_DATA || h->total > BANK_BYTES) return 0;
    for (int i = 0; i < h->count; i++) {
        const bank_entry_t *e = &h->e[i];
        if (!e->frames) continue;       /* (an empty slot among used ones: nothing to read, its numbers unused) */
        if (e->off < BANK_DATA || e->len > h->total || e->off > h->total - e->len) return 0;
        if (((uint64_t)e->frames + BANK_BLOCK_FRAMES - 1) / BANK_BLOCK_FRAMES * BANK_BLOCK_BYTES > e->len) return 0;
        if (e->slice_at && ((e->slice_at & 3u) || e->slice_at < BANK_DATA || e->slice_at > h->total || h->total - e->slice_at < 4u * e->slices)) return 0;
    }
    return 1;
}
static uint32_t data_crc(uint32_t total)
{
    uint32_t c = 0;
    for (uint32_t at = BANK_DATA; at < total; at += 256u) {
        uint32_t k = total - at < 256u ? total - at : 256u;
        if (plat_flash_read(BANK_AT + at, pg, k)) return ~c;   /* (a read refused: not this CRC) */
        c = bank_crc32(c, pg, k);
    }
    return c;
}
void bank_init(void)
{
    bank_drop();
    claimed = usable = 0;
    if (plat_flash_read(BANK_AT, &hdr, sizeof hdr) || !hdr_ok(&hdr)) return;
    claimed = 1;
    usable = entries_ok(&hdr) && data_crc(hdr.total) == hdr.crc;
    /* the sound reads it in place (an address the platform cannot read in place: no samples, as no bank) */
    const uint8_t *at = plat_flash_ptr(BANK_AT);
    if (usable && on_change && at && plat_flash_ptr(BANK_AT + hdr.total - 1u)) on_change((const bank_hdr_t *)at);
}
int bank_claimed(void) { return claimed; }
const bank_hdr_t *bank_usable(void) { return claimed && usable ? &hdr : 0; }

/* the header block: erased, then h programmed into it, a page at a time; read back */
static int put_hdr(const bank_hdr_t *h)
{
    bank_drop();
    if (plat_flash_erase(BANK_AT)) return BANK_E_FLASH;
    const uint8_t *b = (const uint8_t *)h;
    for (uint32_t at = 0; at < sizeof *h; at += 256u) {
        uint32_t k = sizeof *h - at < 256u ? sizeof *h - at : 256u;
        memcpy(pg, b + at, k);
        if (plat_flash_prog(BANK_AT + at, pg, k)) return BANK_E_FLASH;
    }
    bank_init();
    return claimed && !memcmp(&hdr, h, sizeof *h) ? BANK_OK : BANK_E_FLASH;
}
static void empty(bank_hdr_t *h)
{
    memset(h, 0, sizeof *h);
    memcpy(h->magic, "FM8S", 4);
    h->version = 1; h->total = BANK_DATA; h->crc = 0;
    h->hcrc = bank_crc32(0, (const uint8_t *)h, offsetof(bank_hdr_t, hcrc));
}
int bank_erase(void)
{
    if (!claimed) return BANK_E_UNCLAIMED;
    bank_file_abort();
    bank_hdr_t h;
    empty(&h);
    return put_hdr(&h);
}

/* CLAIM: the projects out (save.c: a slot's project saved in the region moved to a copy outside it, or nothing done
 * when there is no room), then the region erased, then an empty bank. Cut short anywhere: the projects whole (a moved
 * one is in both places until the region's erase), and the region unclaimed until the header is there */
int bank_claim(void)
{
    if (claimed) return BANK_OK;
    int rc = save_region_free();
    if (rc == SAVE_E_BIG) return BANK_E_FULL;
    if (rc != SAVE_OK) return BANK_E_FLASH;
    /* the region erased from its first block: copy 0's header goes before any copy's data (a header left over erased
     * data would name a save that is not there); put_hdr erases it again for the bank's header */
    bank_drop();
    for (uint32_t a = BANK_AT; a < BANK_END; a += 0x1000u)
        if (plat_flash_erase(a)) return BANK_E_FLASH;
    bank_hdr_t h;
    empty(&h);
    return put_hdr(&h);
}

/* ---- the bank as a file ---- */
uint32_t bank_file_total(uint32_t *crc)
{
    if (!claimed) return 0;
    *crc = hdr.crc;
    return hdr.total;
}
uint32_t bank_hcrc(void) { return claimed ? hdr.hcrc : 0; }
int bank_file_sums(uint32_t total, uint32_t out[BANK_BLOCKS])
{
    int n = 0;
    if (!claimed) return BANK_E_UNCLAIMED;
    if (total < BANK_DATA || total > BANK_BYTES) return BANK_E_BAD;
    for (uint32_t at = BANK_DATA; at < total; n++) {
        uint32_t c = 0, end = total - at < 0x1000u ? total : at + 0x1000u;
        for (; at < end; at += 256u) {
            uint32_t k = end - at < 256u ? end - at : 256u;
            if (plat_flash_read(BANK_AT + at, pg, k)) return BANK_E_FLASH;
            c = bank_crc32(c, pg, k);
        }
        out[n] = c;
    }
    return n;
}
int bank_file_read(uint32_t off, uint8_t *out, uint32_t n)
{
    if (!claimed) return BANK_E_UNCLAIMED;
    if (off > hdr.total || n > hdr.total - off) return BANK_E_BAD;
    return plat_flash_read(BANK_AT + off, out, n) ? BANK_E_FLASH : BANK_OK;
}
static int mapped(uint32_t off)         /* off's block is one this write erased */
{
    uint32_t i = (off - BANK_DATA) >> 12;
    return wr.map[i >> 3] >> (i & 7u) & 1;
}
int bank_file_begin(uint32_t total, const uint8_t *map)
{
    wr.on = 0;
    if (!claimed) return BANK_E_UNCLAIMED;
    if (total < BANK_DATA || total > BANK_BYTES) return BANK_E_FULL;
    bank_hdr_t h;                       /* first an empty bank: the region stays claimed, and no header names data
                                         * that is being rewritten */
    empty(&h);
    int rc = put_hdr(&h);
    if (rc != BANK_OK) return rc;
    if (map) memcpy(wr.map, map, sizeof wr.map);
    else memset(wr.map, 0xFF, sizeof wr.map);
    for (uint32_t off = BANK_DATA; off < total; off += 0x1000u)
        if (mapped(off) && plat_flash_erase(BANK_AT + off)) return BANK_E_FLASH;
    wr.on = 1; wr.total = total;
    return BANK_OK;
}
int bank_file_page(uint32_t off, const uint8_t *data, uint32_t n)
{
    if (!wr.on) return BANK_E_NONE;
    if (off < BANK_DATA || (off & 255u) || n == 0 || n > 256u || off >= wr.total || n > wr.total - off || !mapped(off)) return BANK_E_BAD;
    memcpy(pg, data, n);
    return plat_flash_prog(BANK_AT + off, pg, n) ? BANK_E_FLASH : BANK_OK;
}
int bank_file_end(const uint8_t *head, uint32_t n)
{
    if (!wr.on) return BANK_E_NONE;
    wr.on = 0;
    bank_hdr_t h;
    if (n < sizeof h) return BANK_E_BAD;
    memcpy(&h, head, sizeof h);
    if (!hdr_ok(&h) || h.total != wr.total || !entries_ok(&h) || data_crc(h.total) != h.crc) return BANK_E_BAD;
    return put_hdr(&h);
}
void bank_file_abort(void) { wr.on = 0; }
