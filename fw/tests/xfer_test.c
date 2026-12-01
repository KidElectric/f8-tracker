/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* The transfer (fw/core/store/xfer.h), driven as a page drives it: messages packed and sent to xfer_sysex, the
 * answers caught at plat_sysex_send and unpacked. A project read out as a file is its copy byte for byte; written
 * into another slot it loads as the same project; a write refused, short of a page, with a bad header or cut by the
 * power at any point leaves the slot's last save; nothing answers longer than the device's 640-byte frame. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "seq/model.h"
#include "store/save.h"
#include "store/xfer.h"
#include "fake_flash.h"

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

typedef struct { int state; uint32_t total, crc; char name[FM8_NAME + 1]; } slot_t;
static slot_t L[SAVE_SLOTS_ALL];
static int list(void)
{
    msg(XF_LIST, 0, 0);
    if (rx_cmd != XF_LISTED || rx_n < 5 || rx[0] != XFER_VERSION || rx[4] != SAVE_SLOTS) return 0;
    int n = rx[3];
    if (rx_n != 5u + (uint32_t)n * 21u) return 0;
    for (int s = 0; s < n && s < SAVE_SLOTS_ALL; s++) {
        const uint8_t *e = rx + 5 + s * 21;
        L[s].state = e[0]; L[s].total = r32(e + 1); L[s].crc = r32(e + 5);
        memcpy(L[s].name, e + 9, FM8_NAME); L[s].name[FM8_NAME] = 0;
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
    memset(prj.name, 0, FM8_NAME); memcpy(prj.name, name, strlen(name));
    model_inst_default(&prj.insts[3], IT_FMSYNTH);
    for (int s = 0; s < 16; s += 2) { prj.phrases[5].s[s].note = (uint8_t)(48 + s); prj.phrases[5].s[s].inst = 3; }
    prj.song[0][0] = 2; prj.chains[2].phrase[0] = 5;
}

int main(void)
{
    ff_reset(0xFF);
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

    printf("xfer: %d checks, %s\n", checks, fails ? "FAILED" : "all passed");
    return fails != 0;
}
