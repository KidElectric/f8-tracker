/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The transfer (xfer.h): the project slots to and from a page over SysEx. See xfer.h for the protocol. */
#include <string.h>
#include "xfer.h"
#include "save.h"
#include "bank.h"
#include "settings.h"
#include "plat.h"

static const uint8_t PFX[4] = { 0xF0, 0x7D, 0x50, 0x54 };

/* 7 bytes in 8: a group's top bits first (bit i the top bit of its byte i), then the bytes' low 7 bits */
static uint32_t pack7(const uint8_t *in, uint32_t n, uint8_t *out)
{
    uint32_t o = 0;
    for (uint32_t i = 0; i < n; i += 7) {
        uint32_t k = n - i < 7u ? n - i : 7u, top = o++;
        out[top] = 0;
        for (uint32_t j = 0; j < k; j++) {
            out[top] |= (uint8_t)((in[i + j] >> 7) << j);
            out[o++] = in[i + j] & 0x7Fu;
        }
    }
    return o;
}
static uint32_t unpack7(const uint8_t *in, uint32_t n, uint8_t *out, uint32_t cap)
{
    uint32_t o = 0;
    for (uint32_t i = 0; i < n; ) {
        uint8_t top = in[i++];
        for (uint32_t j = 0; j < 7u && i < n; j++, i++) {
            if (o >= cap) return o;
            out[o++] = (uint8_t)((in[i] & 0x7Fu) | (((top >> j) & 1u) << 7));
        }
    }
    return o;
}
static uint32_t rd32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

/* The buffers are on the main loop's stack, not static: RAM is the FM-1's scarcest thing, and a message is handled
 * whole in one call. BODY_MAX: the largest payload either way -- LISTED's, 19 + 21 a slot, or the bank's header in its END -- and a reply on the wire,
 * the device's frame (640) at most */
#define LIST_MAX (19u + SAVE_SLOTS_ALL * (9u + F8_NAME) + 6u + 5u + 4u)
#define BODY_MAX (LIST_MAX > sizeof(bank_hdr_t) ? LIST_MAX : sizeof(bank_hdr_t))   /* (END of the bank: its header) */
typedef char body_fits[BODY_MAX >= 5u + XFER_DATA && 6u + (BODY_MAX + 6u) / 7u * 8u <= 640u ? 1 : -1];

static void send(uint8_t cmd, const uint8_t *p, uint32_t n)
{
    uint8_t out[640];
    memcpy(out, PFX, 4);
    out[4] = cmd;
    uint32_t k = 5u + pack7(p, n, out + 5);
    out[k++] = 0xF7u;
    plat_sysex_send(out, k);            /* (busy: the page asks again when no answer comes) */
}
static void ack(uint8_t cmd, uint8_t res, uint32_t extra)
{
    uint8_t a[6] = { cmd, res };
    wr32(a + 2, extra);
    send(XF_ACK, a, sizeof a);
}
static uint8_t result_of(int rc)
{
    switch (rc) {
    case SAVE_OK: return XR_OK;
    case SAVE_E_NONE: return XR_NONE;
    case SAVE_E_BIG: return XR_BIG;
    case SAVE_E_BAD: return XR_BAD_FILE;
    default: return XR_FLASH;
    }
}
static uint8_t bank_result(int rc)
{
    switch (rc) {
    case BANK_OK: return XR_OK;
    case BANK_E_FULL: return XR_FULL;
    case BANK_E_BAD: return XR_BAD_FILE;
    case BANK_E_UNCLAIMED: return XR_UNCLAIMED;
    case BANK_E_NONE: return XR_NOT_BEGUN;
    default: return XR_FLASH;
    }
}
static int (*on_wipe)(void);
void xfer_on_wipe(int (*fn)(void)) { on_wipe = fn; }
static uint8_t writing;                 /* what BEGIN began: 0 a project slot's file, 1 the bank's, 2 the library's, 3 the theme's */
static uint8_t theme_buf[XFER_THEME_BYTES];   /* the theme file as it comes in (CHUNK), checked whole at END */
static uint32_t theme_got;                    /* its bytes so far */
static void abort_all(void) { save_file_abort(); bank_file_abort(); inst_lib_file_abort(); theme_got = 0; }

static uint32_t crc32(const uint8_t *p, uint32_t n)     /* zlib's */
{
    uint32_t c = ~0u;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = c & 1u ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    }
    return ~c;
}
/* the custom theme as a file: "F8TH", 1, 16, 0, 0, the sixteen RGBs, the CRC-32 of those 56 bytes */
static void theme_file(uint8_t f[XFER_THEME_BYTES])
{
    memcpy(f, "F8TH", 4);
    f[4] = 1; f[5] = 16; f[6] = f[7] = 0;
    for (int k = 0; k < 16; k++) memcpy(f + 8 + k * 3, settings.custom[k], 3);
    wr32(f + 56, crc32(f, 56));
}
static int theme_whole(const uint8_t *f, uint32_t n)    /* 1: a theme file this firmware takes */
{
    return n == XFER_THEME_BYTES && !memcmp(f, "F8TH", 4) && f[4] == 1 && f[5] == 16 && rd32(f + 56) == crc32(f, 56);
}

static void list(uint32_t flags, int cur)
{
    uint8_t b[BODY_MAX];
    uint32_t n = 0;
    b[n++] = XFER_VERSION;
    b[n++] = (uint8_t)flags;
    b[n++] = (uint8_t)(cur < 0 ? 0xFF : cur);
    b[n++] = SAVE_SLOTS_ALL;
    b[n++] = SAVE_SLOTS;                /* (the ones a file may be written into; past them the old slots) */
    {   /* the bank: bit 0 claimed, bit 1 usable; its entries; its file's bytes and data CRC; the region's room */
        uint32_t crc = 0, total = bank_file_total(&crc);
        const bank_hdr_t *h = bank_usable();
        b[n++] = (uint8_t)(bank_claimed() | (h ? 2u : 0u));
        b[n++] = h ? h->count : 0;
        wr32(b + n, total); n += 4;
        wr32(b + n, crc); n += 4;
        wr32(b + n, BANK_BYTES); n += 4;
    }
    save_slot_t sl[SAVE_SLOTS_ALL];
    save_scan(sl);
    for (int s = 0; s < SAVE_SLOTS_ALL; s++) {
        uint32_t total = 0, crc = 0;
        int ok = 0, there = save_file_info(s, &total, &crc, &ok);
        b[n++] = (uint8_t)((!there ? 0 : ok ? 1 : 2) | (there && save_file_in_region(s) ? 0x10u : 0u));
        wr32(b + n, there ? total : 0); n += 4;
        wr32(b + n, there ? crc : 0); n += 4;
        memset(b + n, 0, F8_NAME);
        if (there) memcpy(b + n, sl[s].name, F8_NAME - 1);
        n += F8_NAME;
    }
    {   /* the library: there, its entries, its file's CRC */
        int e = 0;
        uint32_t crc = inst_lib_file_crc(&e);
        b[n++] = 1;
        b[n++] = (uint8_t)e;
        wr32(b + n, crc); n += 4;
    }
    {   /* the theme: there, its file's CRC */
        uint8_t f[XFER_THEME_BYTES];
        theme_file(f);
        b[n++] = 1;
        wr32(b + n, rd32(f + 56)); n += 4;
    }
    wr32(b + n, bank_hcrc()); n += 4;
    send(XF_LISTED, b, n);
}

void xfer_sysex(const uint8_t *m, uint32_t n, uint32_t flags, int cur)
{
    if (n < 6u || memcmp(m, PFX, 4) || m[n - 1] != 0xF7u) return;
    uint8_t cmd = m[4];
    if (cmd < 0x50u || cmd > 0x5Fu) return;            /* (not the transfer's: other messages of this prefix) */
    uint8_t body[BODY_MAX];
    uint32_t k = unpack7(m + 5, n - 6u, body, sizeof body);
    int busy = (flags & XFER_PLAYING) != 0;
    switch (cmd) {
    case XF_LIST:
        list(flags, cur);
        return;
    case XF_READ: {                     /* u8 slot, u32 offset, u16 n */
        if (k < 7u) { ack(cmd, XR_BAD_MSG, 0); return; }
        int slot = body[0];
        uint32_t off = rd32(body + 1), len = body[5] | (uint32_t)body[6] << 8;
        if (len > XFER_DATA) len = XFER_DATA;
        if (slot == XFER_BANK) {
            uint32_t bc, bt = bank_file_total(&bc);
            if (!bt) { ack(cmd, XR_UNCLAIMED, off); return; }
            if (off > bt) { ack(cmd, XR_BAD_MSG, off); return; }
            if (len > bt - off) len = bt - off;
            uint8_t r[5 + XFER_DATA];
            r[0] = (uint8_t)slot; wr32(r + 1, off);
            int rc = bank_file_read(off, r + 5, len);
            if (rc != BANK_OK) { ack(cmd, bank_result(rc), off); return; }
            send(XF_DATA, r, 5u + len);
            return;
        }
        if (slot == XFER_THEME) {
            uint8_t f[XFER_THEME_BYTES];
            theme_file(f);
            if (off > XFER_THEME_BYTES) { ack(cmd, XR_BAD_MSG, off); return; }
            if (len > XFER_THEME_BYTES - off) len = XFER_THEME_BYTES - off;
            uint8_t r[5 + XFER_THEME_BYTES];
            r[0] = (uint8_t)slot; wr32(r + 1, off);
            memcpy(r + 5, f + off, len);
            send(XF_DATA, r, 5u + len);
            return;
        }
        if (slot == XFER_LIB) {
            if (off > INST_LIB_FILE) { ack(cmd, XR_BAD_MSG, off); return; }
            if (len > INST_LIB_FILE - off) len = INST_LIB_FILE - off;
            uint8_t r[5 + XFER_DATA];
            r[0] = (uint8_t)slot; wr32(r + 1, off);
            int rc = len ? inst_lib_file_read(off, r + 5, len) : SAVE_OK;
            if (rc != SAVE_OK) { ack(cmd, result_of(rc), off); return; }
            send(XF_DATA, r, 5u + len);
            return;
        }
        uint32_t total, crc;
        int ok;
        if (!save_file_info(slot, &total, &crc, &ok)) { ack(cmd, XR_NONE, off); return; }
        if (off > total) { ack(cmd, XR_BAD_MSG, off); return; }
        if (len > total - off) len = total - off;
        uint8_t r[5 + XFER_DATA];
        r[0] = (uint8_t)slot; wr32(r + 1, off);
        int rc = save_file_read(slot, off, r + 5, len);
        if (rc != SAVE_OK) { ack(cmd, result_of(rc), off); return; }
        send(XF_DATA, r, 5u + len);
        return; }
    case XF_BEGIN:                      /* u8 slot, u32 total */
        if (k < 5u) { ack(cmd, XR_BAD_MSG, 0); return; }
        if (body[0] == XFER_THEME) {    /* (no flash here: not refused while the player runs) */
            abort_all();
            writing = 3;
            ack(cmd, rd32(body + 1) == XFER_THEME_BYTES ? XR_OK : XR_BAD_FILE, 0);
            return;
        }
        if (busy) { abort_all(); ack(cmd, XR_BUSY, 0); return; }
        abort_all();
        writing = body[0] == XFER_BANK ? 1 : body[0] == XFER_LIB ? 2 : 0;
        if (writing == 2) ack(cmd, result_of(inst_lib_file_begin(rd32(body + 1))), 0);
        else if (writing) ack(cmd, bank_result(bank_file_begin(rd32(body + 1), k >= 5u + BANK_MAP ? body + 5 : 0)), 0);
        else ack(cmd, result_of(save_file_begin(body[0], rd32(body + 1))), 0);
        return;
    case XF_CHUNK: {                    /* u32 offset, the bytes */
        if (k < 5u) { ack(cmd, XR_BAD_MSG, 0); return; }
        uint32_t off = rd32(body);
        if (writing == 3) {             /* the theme's file: it fits one chunk, at offset 0 */
            if (off > XFER_THEME_BYTES || k - 4u > XFER_THEME_BYTES - off) { ack(cmd, XR_BIG, off); return; }
            memcpy(theme_buf + off, body + 4, k - 4u);
            if (off + (k - 4u) > theme_got) theme_got = off + (k - 4u);
            ack(cmd, XR_OK, off);
            return;
        }
        if (busy) { abort_all(); ack(cmd, XR_BUSY, off); return; }
        if (writing == 1) { ack(cmd, bank_result(bank_file_page(off, body + 4, k - 4u)), off); return; }
        int rc = writing == 2 ? inst_lib_file_page(off, body + 4, k - 4u) : save_file_page(off, body + 4, k - 4u);
        ack(cmd, rc == SAVE_E_NONE ? XR_NOT_BEGUN : result_of(rc), off);
        return; }
    case XF_END: {                      /* the file's header (its first bytes: hdr_t, 40 at least) */
        if (writing == 3) {             /* the theme: checked whole, then the custom theme, shown at once */
            writing = 0;
            if (!theme_whole(theme_buf, theme_got)) { theme_got = 0; ack(cmd, XR_BAD_FILE, 0); return; }
            for (int c = 0; c < 16; c++) memcpy(settings.custom[c], theme_buf + 8 + c * 3, 3);
            settings.custom_set = 1;
            settings.theme = SET_THEMES - 1;
            theme_got = 0;
            settings_theme_loaded();
            ack(cmd, XR_OK, 0);
            return;
        }
        if (busy) { abort_all(); ack(cmd, XR_BUSY, 0); return; }
        if (writing == 1) { ack(cmd, bank_result(bank_file_end(body, k)), 0); return; }
        int rc = writing == 2 ? inst_lib_file_end() : save_file_end(body, k);
        ack(cmd, rc == SAVE_E_NONE ? XR_NOT_BEGUN : result_of(rc), 0);
        return; }
    case XF_ERASE:                      /* u8 slot */
        if (k < 1u) { ack(cmd, XR_BAD_MSG, 0); return; }
        if (busy) { ack(cmd, XR_BUSY, 0); return; }
        if (body[0] == XFER_BANK) { ack(cmd, bank_result(bank_erase()), 0); return; }
        if (body[0] == XFER_LIB) { inst_lib_wipe(); ack(cmd, XR_OK, 0); return; }
        if (body[0] >= SAVE_SLOTS_ALL) { ack(cmd, XR_NONE, 0); return; }
        ack(cmd, result_of(save_delete(body[0])), 0);
        return;
    case XF_SUMS: {                     /* u8 slot (the bank), u32 total */
        uint32_t sum[BANK_BLOCKS];
        if (k < 5u || body[0] != XFER_BANK) { ack(cmd, XR_BAD_MSG, 0); return; }
        if (busy) { ack(cmd, XR_BUSY, 0); return; }
        int c = bank_file_sums(rd32(body + 1), sum);
        if (c < 0) { ack(cmd, bank_result(c), 0); return; }
        for (int i = 0; i < c; i++) wr32(body + 4 * i, sum[i]);
        send(XF_SUMMED, body, 4u * (uint32_t)c);
        return; }
    case XF_CLAIM:                      /* the bank's region from the projects (bank.h) */
        if (busy) { ack(cmd, XR_BUSY, 0); return; }
        ack(cmd, bank_result(bank_claim()), 0);
        return;
    case XF_WIPE:                       /* "WIPE" */
        if (k != 4u || memcmp(body, "WIPE", 4) || !on_wipe) { ack(cmd, XR_BAD_MSG, 0); return; }
        if (busy) { ack(cmd, XR_BUSY, 0); return; }
        abort_all();
        ack(cmd, on_wipe() ? XR_FLASH : XR_OK, 0);
        return;
    case XF_ABORT:
        abort_all();
        ack(cmd, XR_OK, 0);
        return;
    default:
        ack(cmd, XR_BAD_MSG, 0);
    }
}
