/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Kerem Kilic (Melodee's hal/fm1_power.h: PR 21 and 5e66df3 "match stock V15 supply startup"), through
 * ChoralRoot's; the register layout after JieLi's AC79 SDK p33.h (Apache-2.0)
 * Copyright (C) 2026 F8 Tracker contributors (cut: the stock sequence alone) */
/* The FM-1's supply rails as the stock firmware sets them before it runs its radio, for a start with BLUETOOTH on
 * (device/bt.c). Without them ChoralRoot's FM-1 crashed when the radio started with both cores in use; a start without
 * Bluetooth runs on the boot loader's levels, as F8 Tracker always has.
 *
 *   fm1_power_record()   the levels the boot loader left (P33 reads only)
 *   fm1_power_stock()    stock V15's order: LDO13 on, DCDC13 on, LDO13 off, the analog words, VDDIOM / VDDIOW 3.2 V,
 *                        VDC14, RC_250k_EN, analog keep, VDDOK_DIS, SYSVDD last. 1 done, 0 a P33 transfer timed out
 *                        (it stops there: no radio this start). Interrupts off, core 2 not started
 *
 * Levels: SYSVDD (P3_ANA_CON9 [3:0]) 0.93 V + 30 mV a step, the boot loader's 11 = 1.26 V; VDC14 (P3_ANA_CON6 [2:0])
 * 1.25 V + 50 mV a step, the boot loader's 3 = 1.40 V; VDDIOM (P3_ANA_CON5 [2:0]) 2.8 V + 100 mV a step. Stock runs
 * SYSVDD 15 and VDC14 7 (1.60 V); the datasheet allows VDC14 1.55 V, so they stop at 14 (1.35 V, JieLi's own for this
 * clock) and 5 (1.50 V), the levels ChoralRoot's Bluetooth runs on. No rail is set below what was found. */
#pragma once
#include <stdint.h>
#ifndef FM1_POWER_MOCK                          /* (the host test: its own P33) */
#include "fm1_sys.h"
#include "fm1_time.h"
#endif

enum { FM1_RAIL_SYSVDD, FM1_RAIL_VDC14, FM1_RAIL_VDDIO, FM1_RAILS };
#define FM1_SYSVDD_MAX 14u
#define FM1_VDC14_MAX 5u
#define FM1_VDDIO_STOCK 4u                      /* 3.2 V */
static struct { uint8_t boot[FM1_RAILS], now[FM1_RAILS], recorded; } fm1_power;

static void fm1_power_record(void)
{
    static const uint8_t reg[FM1_RAILS] = {0x09, 0x06, 0x05}, mask[FM1_RAILS] = {15, 7, 7};
    uint32_t i;
    if (fm1_power.recorded)
        return;
    for (i = 0; i < FM1_RAILS; i++)
        fm1_power.boot[i] = fm1_power.now[i] = fm1_p33_read(reg[i]) & mask[i];
    fm1_power.recorded = 1;
}

#ifndef FM1_POWER_MOCK
static inline __attribute__((always_inline)) void fm1_power_settle(void)   /* stock's delay(1000): a loop, not 1000 us */
{
    int32_t n = -1000;
    __asm__ volatile("goto 2f\n1:\n\tnop\n\t%0 += 1\n2:\n\tif (%0 != 0) goto 1b" : "+r"(n) :: "memory");
}
#endif

static int fm1_power_field(uint32_t reg, uint32_t start, uint32_t width, uint32_t value)
{
    uint32_t t = fm1_p33_timeouts, mask = ((1u << width) - 1u) << start;
    uint8_t old = fm1_p33_read(reg);
    if (fm1_p33_timeouts != t)
        return 0;
    fm1_p33_write(reg, (uint8_t)((old & ~mask) | ((value << start) & mask)));
    return fm1_p33_timeouts == t;
}

static int fm1_power_stock(void)
{
    uint32_t t = fm1_p33_timeouts, vdc14 = FM1_VDC14_MAX, sysvdd = FM1_SYSVDD_MAX, first;
    fm1_power_record();
    if (fm1_p33_timeouts != t)
        return 0;                               /* (the levels not known: nothing written) */
    if (vdc14 < fm1_power.boot[FM1_RAIL_VDC14])
        vdc14 = fm1_power.boot[FM1_RAIL_VDC14];
    if (sysvdd < fm1_power.boot[FM1_RAIL_SYSVDD])
        sysvdd = fm1_power.boot[FM1_RAIL_SYSVDD];
    first = fm1_power.boot[FM1_RAIL_VDC14] > 4u ? fm1_power.boot[FM1_RAIL_VDC14] : 4u;
#define FM1_PS_STEP(op) do { op; if (fm1_p33_timeouts != t) return 0; } while (0)
#define FM1_PS_FIELD(r, s, w, v) do { if (!fm1_power_field(r, s, w, v)) return 0; } while (0)
    FM1_PS_FIELD(0x00u, 2, 1, 1);               /* LDO13 on during the handover */
    fm1_power_settle();
    FM1_PS_FIELD(0x00u, 3, 1, 1);               /* DCDC13 on */
    fm1_power_settle();
    FM1_PS_FIELD(0x00u, 2, 1, 0);               /* LDO13 off */
    fm1_power_settle();
    FM1_PS_STEP(fm1_p33_write(0x01u, 0x20));
    FM1_PS_STEP(fm1_p33_write(0x05u, 0x40));
    FM1_PS_STEP(fm1_p33_write(0x06u, (uint8_t)(0x08u | first)));   /* (stock 0x0C) */
    FM1_PS_STEP(fm1_p33_write(0x07u, 0xA5));
    FM1_PS_STEP(fm1_p33_write(0x08u, 0x96));
    FM1_PS_FIELD(0x09u, 4, 1, 1);               /* SYSVDD drive */
    FM1_PS_FIELD(0x05u, 0, 3, FM1_VDDIO_STOCK); /* VDDIOM 3.2 V */
    FM1_PS_FIELD(0x06u, 0, 3, vdc14);
    FM1_PS_FIELD(0x05u, 4, 2, 3);               /* VDDIOW 3.2 V */
    FM1_PS_STEP((void)fm1_p33_read(0x06u));     /* (stock's reads, kept in place) */
    FM1_PS_STEP((void)fm1_p33_read(0x05u));
    FM1_PS_STEP((void)fm1_p33_read(0x05u));
    FM1_PS_STEP(fm1_p33_or(0x00u, 0x80));       /* RC_250k_EN */
    FM1_PS_FIELD(0x16u, 0, 6, 0);               /* analog keep */
    FM1_PS_STEP(fm1_p33_or(0x02u, 0x40));       /* VDDOK_DIS */
    FM1_PS_STEP(fm1_p33_and(0x17u, 0xDF));
    FM1_PS_FIELD(0x09u, 0, 4, sysvdd);          /* SYSVDD last */
#undef FM1_PS_FIELD
#undef FM1_PS_STEP
    fm1_power.now[FM1_RAIL_VDC14] = (uint8_t)vdc14;
    fm1_power.now[FM1_RAIL_SYSVDD] = (uint8_t)sysvdd;
    fm1_power.now[FM1_RAIL_VDDIO] = FM1_VDDIO_STOCK;
    fm1_delay_us(1000);
    return 1;
}
