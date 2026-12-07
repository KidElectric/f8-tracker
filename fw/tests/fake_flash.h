/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* A 1 MiB flash in RAM with the FM-1's rules (fw/device/main.c's FL_RANGE_OK and the update's staging refused):
 * writes only in the user areas 0x93000-0xE0000 and 0xE5000-0xFF000; erase 4 KB aligned (to FF); program 1-256 B
 * inside one 256-B page, NOR (bits only cleared). ff_fail_after: that many more erases/programs work, then all fail
 * (a power cut); -1 never. Include once, in a test's main file. */
#include <string.h>
static uint8_t ff_mem[1u << 20];
static int ff_fail_after = -1;
static uint32_t ff_writes;
static void ff_reset(uint8_t fill) { memset(ff_mem, fill, sizeof ff_mem); ff_fail_after = -1; ff_writes = 0; }
static int ff_ok(uint32_t a, uint32_t n)
{
    uint32_t e = a + n;
    return e > a && ((a >= 0x93000u && e <= 0xE0000u) || (a >= 0xE5000u && e <= 0xFF000u));
}
static void (*ff_on_write)(uint32_t a, uint32_t n, int erase);   /* (a test's watch, before each erase / program) */
static int ff_cut(void) { if (ff_fail_after == 0) return 1; if (ff_fail_after > 0) ff_fail_after--; ff_writes++; return 0; }
const uint8_t *plat_flash_ptr(uint32_t a) { return a >= 0x93000u && a < 0xFF000u ? ff_mem + a : 0; }
int plat_flash_read(uint32_t a, void *d, uint32_t n)
{
    if (a >= sizeof ff_mem || n > sizeof ff_mem - a) return -1;
    memcpy(d, ff_mem + a, n);
    return 0;
}
int plat_flash_erase(uint32_t a)
{
    if (ff_on_write) ff_on_write(a, 4096u, 1);
    if ((a & 0xFFFu) || !ff_ok(a, 4096u) || ff_cut()) return -1;
    memset(ff_mem + a, 0xFF, 4096u);
    return 0;
}
int plat_flash_prog(uint32_t a, const void *s, uint32_t n)
{
    if (ff_on_write) ff_on_write(a, n, 0);
    if (!n || n > 256u || (a & 0xFFu) + n > 256u || !ff_ok(a, n) || ff_cut()) return -1;
    for (uint32_t i = 0; i < n; i++) ff_mem[a + i] &= ((const uint8_t *)s)[i];
    return 0;
}
