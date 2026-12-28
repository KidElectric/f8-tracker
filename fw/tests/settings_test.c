/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The system settings' record (fw/core/store/settings.c) on a fake flash with the FM-1's rules: a first
 * power-on is the defaults; a write and a boot keep the values; the record cycles its two blocks; a power cut
 * at any write leaves what was there; a corrupt record is a first power-on; an out-of-range record is clamped;
 * the flush coalesces a turn into one write and retries a failure, not every pass.   sh fw/tests/run_settings.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "fake_flash.h"
#include "store/settings.h"

static uint32_t now;
uint32_t plat_ms(void) { return now; }
void plat_fault(const char *why) { fprintf(stderr, "FAULT: %s\n", why); exit(2); }

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint8_t bh[256];                    /* the last block's header, as the flash holds it */
static int block_hdr(uint32_t a)           /* 1: a record there (its header in bh), 0: none (free, or a stranger's) */
{
    if (plat_flash_read(a, bh, 256u)) return 0;
    if (memcmp(bh, "FM8S", 4) || bh[4] != 5) return 0;
    return 1;
}
static uint32_t SEQ(void) { return bh[8] | bh[9] << 8 | bh[10] << 16 | bh[11] << 24; }   /* its seq (little-endian) */
static void page_data(uint32_t a, uint8_t *out) { if (plat_flash_read(a + 256u, out, 256u)) exit(2); }

int main(void)
{
    f8_settings_t w;                      /* a record's data, as the page holds it */
    memset(&w, 0xFF, sizeof w);

    /* 1: a first power-on (the flash erased) is the defaults, and says so */
    ff_reset(0xFF);
    CHECK(settings_boot() == 0, "a factory flash must read as none");
    CHECK(settings.theme == 0 && settings.keys_on == 1 && settings.keys_vol == 0x60 && settings.keys_oct == 3 && settings.click == 2 &&
          settings.pad_click == 9 && settings.metro == 0,
          "the defaults: got %d %d %02X %d %d %d %d", settings.theme, settings.keys_on, settings.keys_vol, settings.keys_oct,
          settings.click, settings.pad_click, settings.metro);
    CHECK(settings.pad_layout == 1, "PAD LAYOUT is WIDE by default, got %d", settings.pad_layout);
    CHECK(settings.last_slot == 0xFF, "no last slot by default, got %u", settings.last_slot);

    /* 2: a write and a power keep it (the record in block 0, the first of the two) */
    settings.theme = 5;
    CHECK(settings_write() == 0, "the first write");
    CHECK(block_hdr(0xFD000u) == 1, "the record in the first block");
    CHECK(block_hdr(0xFE000u) == 0, "the second block free");
    CHECK(settings_boot() == 1, "a boot finds it");
    CHECK(settings.theme == 5 && settings.keys_on == 1 && settings.last_slot == 0xFF,
          "it holds the values, theme %d keys %d last %u", settings.theme, settings.keys_on, settings.last_slot);

    /* 3: the next write goes to the other block, seq 2, and the first is erased: a cut midway leaves the first */
    settings.theme = 9; settings.keys_vol = 0x20; settings.keys_oct = 5; settings.keys_on = 0;
    CHECK(settings_write() == 0, "the second write");
    CHECK(block_hdr(0xFD000u) == 0, "the old block gone");
    CHECK(block_hdr(0xFE000u) == 1, "the record in the second block");
    uint8_t h[256];
    page_data(0xFE000u, h);
    CHECK(h[0] == 9 && h[1] == 0 && h[2] == 0x20 && h[3] == 5, "the data's page, got %02X %02X %02X %02X", h[0], h[1], h[2], h[3]);
    memset(&w, 0xFF, sizeof w);
    memcpy(&w, &settings, sizeof settings);
    uint8_t tail[256 - sizeof settings];
    memset(tail, 0xFF, sizeof tail);
    CHECK(memcmp(h, &w, sizeof settings) == 0 && memcmp(h + sizeof settings, tail, sizeof tail) == 0,
          "the struct at the page's start, the rest 0xFF");
    CHECK(settings_boot() == 1 && settings.theme == 9 && settings.keys_vol == 0x20 && settings.keys_oct == 5 && settings.keys_on == 0,
          "the boot takes the newest, got %d %02X %d %d", settings.theme, settings.keys_vol, settings.keys_oct, settings.keys_on);

    /* 4: a power cut at the header's write: the old block stands, the new one is not a record */
    settings.theme = 12;
    ff_fail_after = 2;                     /* the new block's erase and data page work; its header's write does not */
    CHECK(settings_write() == -1, "a cut at the header");
    ff_fail_after = -1;
    CHECK(block_hdr(0xFE000u) == 1 && SEQ() == 2, "the old record still whole (seq 2)");
    CHECK(settings_boot() == 1 && settings.theme == 9, "a boot after the cut takes the old one, got %d", settings.theme);

    /* 5: a cut at the old block's erase: the write counted, the new record's, the old one lingers and loses */
    settings.theme = 13;
    ff_fail_after = 3;                     /* erase, data, header work; the old block's erase does not */
    CHECK(settings_write() == 0, "a cut at the old block's erase still wrote its record");
    ff_fail_after = -1;
    CHECK(block_hdr(0xFD000u) == 1 && SEQ() == 3, "the new record (seq 3) in the other block");
    CHECK(block_hdr(0xFE000u) == 1 && SEQ() == 2, "the old record lingers (its erase cut)");
    uint8_t h2[256];
    page_data(0xFD000u, h2);
    CHECK(h2[0] == 13, "the newer's data holds it, got %02X", h2[0]);
    CHECK(settings_boot() == 1 && settings.theme == 13, "a boot takes the newer of the two, got %d", settings.theme);
    settings.theme = 14;
    CHECK(settings_write() == 0, "the next write completes the cycle");
    CHECK(block_hdr(0xFD000u) + block_hdr(0xFE000u) == 1, "and one block free again, got %d+%d",
          block_hdr(0xFD000u), block_hdr(0xFE000u));

    /* 6: corruption of the sort a decay or a stray write makes: each one is a first power-on */
    settings.theme = 0; settings.keys_on = 1; settings.keys_vol = 0x60; settings.keys_oct = 3;
    CHECK(settings_write() == 0, "a clean record again");
    int which = block_hdr(0xFD000u) == 1 ? 0xFD000u : 0xFE000u;
    uint8_t page[256];
    page_data(which, page);
    page[4] ^= 0xFF;                       /* a data byte, its CRC gone */
    if (plat_flash_prog(which + 256u, page, 256u)) exit(2);
    CHECK(settings_boot() == 0, "a torn data page is none");
    CHECK(settings.theme == 0, "the defaults stand");
    page[4] ^= 0xFF;
    if (plat_flash_prog(which + 256u, page, 256u)) exit(2);      /* (the data whole again) */
    uint8_t hd[256];
    plat_flash_read(which, hd, 256u);
    hd[23] ^= 1;                           /* the header's own CRC byte */
    if (plat_flash_prog(which, hd, 256u)) exit(2);
    CHECK(settings_boot() == 0, "a torn header is none");
    plat_flash_read(which, hd, 256u);
    hd[23] ^= 1;
    hd[0] = 'X';                           /* the magic, for the next */
    if (plat_flash_prog(which, hd, 256u)) exit(2);
    CHECK(settings_boot() == 0, "a stranger's magic is free room");

    /* 7: a record of another build's: its numbers clamped to the page's */
    ff_reset(0xFF);
    settings_default();
    settings.theme = 99; settings.keys_vol = 0; settings.keys_oct = 9; settings.keys_on = 1; settings.click = 99;
    settings.last_slot = 99;
    CHECK(settings_write() == 0, "the wide record out");
    CHECK(settings_boot() == 1, "and a boot of it");
    CHECK(settings.theme == 0, "a theme past the custom one is the first, got %d", settings.theme);
    CHECK(settings.keys_vol == 0x60, "a zero velocity is the default, got %02X", settings.keys_vol);
    CHECK(settings.keys_oct == 3, "an octave past its range is the keybed's, got %d", settings.keys_oct);
    CHECK(settings.click == 8, "a click past its range is the loudest, got %d", settings.click);
    CHECK(settings.last_slot == 0xFF, "a slot past the twenty-two is none, got %u", settings.last_slot);

    /* 7b: the custom theme: its colors and the theme number 16 (CUSTOM) come back from a boot */
    ff_reset(0xFF);
    settings_default();
    CHECK(settings.custom_set == 0, "the custom theme starts unmade");
    settings.theme = SET_THEMES - 1; settings.custom_set = 1;
    for (int k = 0; k < 16; k++) { settings.custom[k][0] = (uint8_t)(k * 16 + 1); settings.custom[k][1] = (uint8_t)(255 - k); settings.custom[k][2] = (uint8_t)k; }
    CHECK(settings_write() == 0, "the custom theme out");
    settings_default();
    CHECK(settings_boot() == 1 && settings.theme == SET_THEMES - 1 && settings.custom_set == 1, "the custom theme's number and flag back: %d %d", settings.theme, settings.custom_set);
    CHECK(settings.custom[5][0] == 0x51 && settings.custom[5][1] == 250 && settings.custom[15][2] == 15, "its colors back: %02X %d %d", settings.custom[5][0], settings.custom[5][1], settings.custom[15][2]);

    /* 8: the flush's cadence: due 300 ms after a change, at most one write a turn, a failure retried */
    ff_reset(0xFF);
    settings_default();
    uint32_t w0 = ff_writes;
    settings.theme = 3;
    settings_dirty();
    settings_flush();
    CHECK(ff_writes == w0, "at once: not yet due");
    now += 300;
    settings_flush();
    CHECK(ff_writes == w0 + 3, "due: one write for the change (erase, data, header), got +%u", (unsigned)(ff_writes - w0));
    settings.theme = 4;                    /* the turn: a change, and one more, then the rest */
    settings_dirty();
    now += 100;
    settings.theme = 5;
    settings_dirty();
    now += 50;
    settings_flush();
    CHECK(ff_writes == w0 + 3, "within the moment: still one");
    now += 250;
    settings_flush();
    CHECK(ff_writes >= w0 + 3, "due at the turn's rest: it wrote, got +%u", (unsigned)(ff_writes - w0));
    CHECK(ff_writes <= w0 + 4 * 3, "but no more than one write for it, got +%u", (unsigned)(ff_writes - w0));
    page_data(block_hdr(0xFD000u) == 1 ? 0xFD000u : 0xFE000u, page);
    CHECK(page[0] == 5, "the write carried the turn's last, got %02X", page[0]);
    /* a refused flash: again in two, not every pass */
    settings.theme = 6;
    settings_dirty();
    now += 300;
    ff_fail_after = 1;                     /* the write's first op (the erase) works; the rest do not */
    uint32_t f0 = ff_writes;
    settings_flush();
    CHECK(ff_writes == f0 + 1, "a refused write, once (the erase), got +%u", (unsigned)(ff_writes - f0));
    ff_fail_after = -1;                    /* (the flash forgives) */
    now += 1999;
    settings_flush();
    CHECK(ff_writes == f0 + 1, "not yet due for the retry");
    now += 2;
    settings_flush();
    CHECK(ff_writes >= f0 + 2, "the retry, when due (erase, then the write), got +%u", (unsigned)(ff_writes - f0));
    CHECK(settings_boot() == 1 && settings.theme == 6, "the retry landed, got %d", settings.theme);

    /* 9: the pad click (0-0F) and the metronome: a value round-trips, 0 stays 0, and a record of another build's
     * clamps to the page's */
    ff_reset(0xFF);
    settings_default();
    settings.pad_click = 7; settings.metro = 0x0C;
    CHECK(settings_write() == 0, "the click's write");
    CHECK(settings_boot() == 1 && settings.pad_click == 7 && settings.metro == 0x0C, "the click and metronome round-trip, got %d %d",
          settings.pad_click, settings.metro);
    settings.pad_click = 0; settings.metro = 0;
    CHECK(settings_write() == 0, "a click 0 write");
    CHECK(settings_boot() == 1 && settings.pad_click == 0 && settings.metro == 0, "0 stays 0, got %d %d", settings.pad_click, settings.metro);
    settings.pad_click = 0x40; settings.metro = 0x20;
    CHECK(settings_write() == 0, "a click past the range out");
    CHECK(settings_boot() == 1 && settings.pad_click == 15 && settings.metro == 15, "past the range is the loudest, got %d %d",
          settings.pad_click, settings.metro);

    /* 10: a record from before the 16 levels (its rest 0xFF where pad_click and metro now are): the old click at
     * the same loudness (1 -> 05, 2 -> 09, 5 and up -> 0F), the metronome off */
    static const uint8_t OLD[4][2] = { { 0, 0 }, { 1, 5 }, { 2, 9 }, { 8, 15 } };
    for (int k = 0; k < 4; k++) {
        ff_reset(0xFF);
        settings_default();
        settings.click = OLD[k][0]; settings.pad_click = 0xFF; settings.metro = 0xFF;
        CHECK(settings_write() == 0, "an old record out");
        CHECK(settings_boot() == 1 && settings.pad_click == OLD[k][1] && settings.metro == 0,
              "old click %d: want %d, got %d (metronome %d)", OLD[k][0], OLD[k][1], settings.pad_click, settings.metro);
    }

    /* 11: a record from before Bluetooth (0xFF there): off, nothing kept; then what is kept there and back */
    ff_reset(0xFF);
    settings_default();
    settings.bt_on = 0xFF;
    memset(settings.bt, 0xFF, sizeof settings.bt);
    CHECK(settings_write() == 0, "a record from before Bluetooth");
    CHECK(settings_boot() == 1 && settings.bt_on == 0 && settings.bt[0] == 0xFF, "from before Bluetooth: %d %02X", settings.bt_on, settings.bt[0]);
    settings.bt_on = 1;
    for (unsigned i = 0; i < sizeof settings.bt; i++) settings.bt[i] = (uint8_t)(i * 7u);
    CHECK(settings_write() == 0, "Bluetooth's write");
    settings_default();
    CHECK(settings.bt_on == 0 && settings.bt[1] == 0xFF, "the default: %d %02X", settings.bt_on, settings.bt[1]);
    int same = settings_boot() == 1 && settings.bt_on == 1;
    for (unsigned i = 0; i < sizeof settings.bt; i++) same &= settings.bt[i] == (uint8_t)(i * 7u);
    CHECK(same, "Bluetooth's bytes do not round-trip");

    if (fails) printf("settings: %d FAILED\n", fails);
    else printf("settings: all passed\n");
    return fails ? 1 : 0;
}
