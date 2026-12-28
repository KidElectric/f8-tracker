/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The system settings' record (settings.h). Main loop only (the flash's erase and program hold the
 * audio off while they run: a write makes a moment of silence).
 *
 * Where: the user area's end. The projects' copies are 0x93000-0xD7000 and 0xE5000-0xFD000 (save.c; 0x93000-
 * 0xCB000 the sample bank's once it is claimed, bank.h),
 * the instruments' library 0xD7000-0xE0000, the update's staging 0xE0000-0xE5000 (ota.c's own: an
 * install writes nothing here, so the record outlives updates) -- and 0xFD000-0xFF000 is the user
 * area's (main.c's FL_USER2) last 8 KB, nothing's. Two 4 KB blocks there, one always free, as the
 * library's: a write goes to the block the record is not in, is read back and checked, and only then
 * the old block is erased, so a power cut in the middle leaves the old one whole.
 *
 * Each block: its first page the header (magic, format, a sequence number, the data's CRC, its own
 * CRC last), its second the data (the struct, the page's rest 0xFF). A boot takes the highest
 * sequence number that is whole; with none whole, the defaults. */
#include <string.h>
#include "plat.h"
#include "settings.h"

#define SET_AT 0xFD000u
#define SET_BLOCKS 2
_Static_assert(SET_AT + SET_BLOCKS * 4096u <= 0xFF000u, "the settings' blocks end in the user area");
_Static_assert(0xE5000u + 6u * 0x4000u == SET_AT, "the settings sit where the projects' copies end");

#define SET_FORMAT 5                  /* 4: the custom theme (a color a role); 3: theme, keys' preview, volume, octave, the pad click, the last project
                                       * opened (it reopens at boot, even with a newer save elsewhere) */

typedef struct {
    char magic[4];                    /* "FM8S" */
    uint8_t format, rsv[3];
    uint32_t seq, crc;                /* crc: the data's page */
    uint32_t hcrc;                    /* the bytes before it */
} shdr_t;

static uint8_t pg[256];               /* the data's page (its rest 0xFF, the struct at its start) */
static uint8_t set_dirty;
static uint32_t set_flush_at;

f8_settings_t settings;
volatile uint32_t settings_loaded;
void settings_theme_loaded(void) { settings_loaded++; settings_dirty(); }

void settings_default(void)
{
    settings.theme = 0;               /* DEFAULT (the M8's, ptfm's) */
    settings.keys_on = 1;
    settings.keys_vol = 0x60;         /* ptfm's KEYS VOLUME default */
    settings.keys_oct = 3;            /* the keybed's own */
    settings.click = 2;               /* (the old scale's 2: pad_click's 09, the same loudness) */
    settings.pad_click = 9;           /* the pad click's level (0-0F; 0: none) */
    settings.metro = 0;               /* the metronome off */
    settings.bt_on = 0;               /* Bluetooth off, nothing kept of it */
    memset(settings.bt, 0xFF, sizeof settings.bt);
    settings.last_slot = 0xFF;        /* no project yet: the boot takes the newest save, if any */
    settings.pad_layout = 1;          /* WIDE (0: CENTER) */
    settings.custom_set = 0;          /* the custom theme unmade: the page seeds it from DEFAULT's colors */
    memset(settings.custom, 0, sizeof settings.custom);
}

static uint32_t set_at(int b) { return SET_AT + (uint32_t)b * 4096u; }

static uint32_t crc_upd(uint32_t c, const uint8_t *p, uint32_t n)
{
    c = ~c;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = c & 1u ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    }
    return c;
}

static int set_data(int b)            /* 1: the data's page whole (its crc in the block's header) */
{
    shdr_t h;
    if (plat_flash_read(set_at(b), &h, sizeof h)) return 0;
    if (memcmp(h.magic, "FM8S", 4) || h.format != SET_FORMAT) return 0;
    if (crc_upd(0, (const uint8_t *)&h, sizeof h - 4) != h.hcrc) return 0;
    if (plat_flash_read(set_at(b) + 256u, pg, 256u)) return 0;
    return crc_upd(0, pg, 256u) == h.crc;
}

int settings_boot(void)
{
    settings_default();
    int best = -1;
    uint32_t best_seq = 0;
    for (int b = 0; b < SET_BLOCKS; b++) {
        shdr_t h;
        if (!set_data(b)) continue;
        if (plat_flash_read(set_at(b), &h, sizeof h)) continue;   /* (cannot be: set_data read it) */
        if (best < 0 || (int32_t)(h.seq - best_seq) > 0) { best = b; best_seq = h.seq; }
    }
    if (best < 0) return 0;
    if (plat_flash_read(set_at(best) + 256u, pg, 256u)) return 0;   /* (cannot be: set_data checked it) */
    memcpy(&settings, pg, sizeof settings);
    if (settings.theme >= SET_THEMES) settings.theme = 0;           /* (a record of another build's) */
    if (settings.custom_set > 1) settings.custom_set = 0;
    if (settings.pad_layout >= SET_PAD_LAYOUTS) settings.pad_layout = 1;
    if (!settings.keys_vol) settings.keys_vol = 0x60;
    if (settings.keys_oct > 7) settings.keys_oct = 3;
    if (settings.click > 8) settings.click = 8;                    /* (a record of another build's) */
    if (settings.pad_click == 0xFF) {                              /* a record from before the 16 levels: its 0-8
                                                                    * (2048 a step) at the same loudness, 5 and up
                                                                    * the new loudest (clicks.h's CLICK_GAIN) */
        static const uint8_t L[9] = { 0, 5, 9, 11, 13, 15, 15, 15, 15 };
        settings.pad_click = L[settings.click];
    } else if (settings.pad_click > 15) settings.pad_click = 15;
    if (settings.metro == 0xFF) settings.metro = 0;                /* (from before it: off) */
    else if (settings.metro > 15) settings.metro = 15;
    if (settings.bt_on != 1) settings.bt_on = 0;                   /* (from before it, 0xFF: off) */
    if (settings.last_slot >= 0x16u) settings.last_slot = 0xFF;    /* (save.h's SAVE_SLOTS_ALL is 22; wide: none) */
    return 1;
}

int settings_write(void)
{
    int8_t where = -1;                                    /* the block the record counts, or -1 (none) */
    uint32_t best_seq = 0;                                /* (the newest whole one, as the boot takes it: both can be whole after a
                                                           * power cut, and the write must erase the older) */
    for (int b = 0; b < SET_BLOCKS; b++) {
        shdr_t h;
        if (!set_data(b) || plat_flash_read(set_at(b), &h, sizeof h)) continue;
        if (where < 0 || (int32_t)(h.seq - best_seq) > 0) { where = (int8_t)b; best_seq = h.seq; }
    }
    int to = where < 0 ? 0 : where ^ 1;                  /* the other block (or the first, with none) */
    if (plat_flash_erase(set_at(to))) return -1;
    memset(pg, 0xFF, sizeof pg);
    memcpy(pg, &settings, sizeof settings);
    if (plat_flash_prog(set_at(to) + 256u, pg, 256u)) return -1;
    /* read back: the bytes as written (the header is not out yet, so the check is the CRC's alone) */
    uint8_t rb[256];
    if (plat_flash_read(set_at(to) + 256u, rb, 256u)) return -1;   /* (a cut here: the old record stands) */
    uint32_t crc = crc_upd(0, pg, 256u);
    if (crc_upd(0, rb, 256u) != crc) return -1;
    uint32_t seq = 0;
    for (int b = 0; b < SET_BLOCKS; b++) {
        shdr_t h;
        if (!set_data(b)) continue;
        if (plat_flash_read(set_at(b), &h, sizeof h)) continue;
        if ((int32_t)(h.seq - seq) >= 0) seq = h.seq;
    }
    shdr_t h;
    memset(&h, 0, sizeof h);
    memcpy(h.magic, "FM8S", 4);
    h.format = SET_FORMAT; h.seq = seq + 1;
    h.crc = crc;
    h.hcrc = crc_upd(0, (const uint8_t *)&h, sizeof h - 4);
    if (plat_flash_prog(set_at(to), &h, sizeof h) || !set_data(to)) return -1;
    if (where >= 0) plat_flash_erase(set_at(where));     /* (the other's: where ^ 1 is to, always the other) */
    return 0;
}

void settings_dirty(void)
{
    set_dirty = 1;
    set_flush_at = plat_ms() + 300u;      /* a moment after the change: a turn is one write, not one a click */
}

void settings_last_slot(int slot)
{
    uint8_t s = slot < 0 ? 0xFF : (uint8_t)slot;
    if (s == settings.last_slot) return;  /* (the same slot: no change, no write -- a boot's own open) */
    settings.last_slot = s;
    settings_dirty();
}

void settings_flush(void)
{
    if (!set_dirty) return;
    if (plat_ms() < set_flush_at) return;
    if (settings_write() == 0) { set_dirty = 0; return; }
    set_flush_at = plat_ms() + 2000u;     /* (the flash refused: again in two, not every pass) */
}
