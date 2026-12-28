/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 ChoralRoot FM-1 contributors: tests/cr_ble_test.c, which this follows
 * Copyright (C) 2026 F8 Tracker contributors */
/* Bluetooth MIDI's glue (fw/device/bt.c) with the real stack (fw/device/ble/) on the fake radio (fake/fm1_ble.h), and the
 * supplies' sequence (fw/hal/fm1_power.h) on a fake P33:
 *   out      once to USB and once to the peer; clock ahead of notes; a peer is never held up by USB, nor USB's queue
 *            kept by a peer that has left; a note-off lost to a full ring made good
 *   in       MIDI only, as cable 2, with the packet's own time; the app's queue full: nothing lost
 *   loss     the link gone, or OFF: the notes the peer held end, those alone
 *   on/off   OFF touches no radio; ON while running waits for the next power-on; a failed start, a failed supply: none
 *   kept     the address, the pairing and the trims: 136 bytes there and back; the pairing forgotten
 *   supplies stock's order; no rail lowered; a timeout stops it at once
 * sh fw/tests/run_ble.sh */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#include "plat.h"

/* ---- the P33, for fm1_power.h */
static uint8_t p33[256];
static uint32_t fm1_p33_timeouts, p33_ops, p33_fail_at, p33_log[128], p33_writes, p33_late;   /* (late: writes tried after a timeout) */
static int p33_op(void)
{
    if (p33_fail_at && ++p33_ops >= p33_fail_at) { fm1_p33_timeouts++; return 0; }
    return 1;
}
static uint8_t fm1_p33_read(uint32_t r) { return p33_op() ? p33[r] : 0xFF; }
static void fm1_p33_write(uint32_t r, uint8_t v)
{
    if (fm1_p33_timeouts) p33_late++;
    if (!p33_op()) return;
    p33[r] = v;
    if (p33_writes < 128u) p33_log[p33_writes] = r << 8 | v;
    p33_writes++;
}
static void fm1_p33_or(uint32_t r, uint8_t v) { fm1_p33_write(r, (uint8_t)(p33[r] | v)); }   /* (one transfer: the chip's own) */
static void fm1_p33_and(uint32_t r, uint8_t v) { fm1_p33_write(r, (uint8_t)(p33[r] & v)); }
static uint32_t ie_state = 1, ie_in_supplies, ie_in_radio;   /* (the interrupts; how two steps of the start found them) */
static void fm1_power_settle(void) { ie_in_supplies |= ie_state; }
static void fm1_delay_us(uint32_t us) { (void)us; }
#define FM1_POWER_MOCK
#include "../../hal/fm1_power.h"

/* ---- what bt.c takes from main.c and usb.c */
static volatile uint32_t fm1_ms = 5000;
static uint32_t fm1_icfg(void) { return ie_state; }
static void fm1_irq_off(void) { ie_state = 0; }
static void fm1_icfg_set(uint32_t v) { ie_state = v; }
static uint8_t flash_ok = 1;
static struct { uint32_t failed; } bootguard;
static uint8_t flash[0x100000];
static uint32_t read_lo, read_hi;
static int st_read(uint32_t off, void *d, uint32_t n)
{
    if (!read_hi || off < read_lo) read_lo = off;
    if (off + n > read_hi) read_hi = off + n;
    memcpy(d, flash + off, n);
    return 0;
}
static struct { uint8_t config; } usb;
static uint32_t usb_q[256], usb_n, usb_room = 256;
static int midi_out_event(uint32_t pkt)
{
    if (!usb.config || usb_n >= usb_room) return 0;
    usb_q[usb_n++] = pkt;
    return 1;
}
static uint32_t fm1_ble_crumbs;
static void fm1_ble_crumb_boot(void) { fm1_ble_crumbs++; }
static uint32_t radio_steps;
#define FM1_BLE_FAKE_STEP(s) ((void)(s), radio_steps++, ie_in_radio |= ie_state)
#include "../../device/bt.c"

#define MRX 48u
static uint32_t mrx_pkt[256], mrx_n, mrx_room = 256;
static uint16_t mrx_ts[256];
static int mrx_put(uint32_t pkt, uint16_t ts)
{
    if (mrx_n >= mrx_room) return 0;
    mrx_pkt[mrx_n] = pkt;
    mrx_ts[mrx_n++] = ts;
    return 1;
}

static int fails, checks;
static void check(const char *what, int ok)
{
    checks++;
    if (!ok) { fails++; printf("FAIL bt: %s\n", what); }
}
static uint32_t pk(uint32_t st, uint32_t a, uint32_t b) { return (st >= 0xF8u ? 0xFu : st == 0xF2u ? 3u : st >> 4) | st << 8 | a << 16 | b << 24; }

static uint8_t none[PLAT_BT_KEEP];
static void fresh(void)
{
    memset(&bt, 0, sizeof bt);
    memset(&bt_keep, 0, sizeof bt_keep);
    memset(&bhs_key, 0, sizeof bhs_key);
    memset(none, 0xFF, sizeof none);
    memset(flash, 0xFF, sizeof flash);
    bt_lock_depth = 0;
    mrx_n = usb_n = 0;
    mrx_room = usb_room = 256;
    usb.config = 1;
    flash_ok = 1;
    bootguard.failed = 0;
    ie_state = 1;
    fm1_rf_cal_on = 0;
    read_lo = read_hi = 0;
}
static void linked(void) { fresh(); bt.booted = bt.on = bt.started = bt.connected = bt.ready = 1; }
static uint32_t take(uint32_t *ms)       /* what the stack would send next */
{
    uint32_t p, t;
    if (!ble_app_midi_peek(&p, &t)) return 0;
    ble_app_midi_pop();
    if (ms) *ms = t;
    return p;
}

static void t_out(void)
{
    uint32_t i, ms, n, note = pk(0x90, 60, 100);
    fresh();
    bt.booted = bt.on = bt.started = 1;
    check("out: no peer: USB alone", midi_out_both(note) && usb_n == 1u && bt.tw == 0u);
    usb_room = 1;
    check("out: no peer, USB full: held, as before", !midi_out_both(note) && usb_n == 1u && bt.tw == 0u);
    usb.config = 0;
    check("out: no peer, no USB: what a peer left behind is dropped", midi_out_both(note) && !midi_out_open());
    bt.started = 0;
    check("out: the radio off, no USB: held, as before", !midi_out_both(note));

    linked();
    check("out: a peer and USB: once to each", midi_out_both(note) && usb_n == 1u && bt.tw == 1u && take(0) == note);
    usb_room = 1;
    check("out: a peer, USB full (its cable out): the peer gets it, once", midi_out_both(note) && usb_n == 1u &&
          bt.tw == 2u && take(0) == note && !take(0));
    usb.config = 0;
    check("out: a peer and no USB: open", midi_out_open() && midi_out_both(note) && take(0) == note);
    bt.on = 0;
    check("out: OFF: closed", !midi_out_open());

    linked();
    fm1_ms = 1000; bt_emit(note);
    fm1_ms = 1010; bt_emit(pk(0xF8, 0, 0));
    fm1_ms = 1012; bt_emit(pk(0xF2, 16, 1));
    fm1_ms = 1025;
    check("out: the clock ahead of the note, with its own time", take(&ms) == pk(0xF8, 0, 0) && ms == 1010u);
    check("out: then the song position", take(&ms) == pk(0xF2, 16, 1) && ms == 1012u);
    check("out: then the note, with its own time", take(&ms) == note && ms == 1000u && !take(0));

    for (i = 0; i < 2u * BTQ; i++) bt_emit(note);
    check("out: a full ring takes no more", bt.tw - bt.tr == BTQ && !bt.cut);
    bt_emit(pk(0x83, 60, 0));
    bt_emit(pk(0x95, 60, 0));
    check("out: a note-off lost to it is owed", bt.cut == ((1u << 3) | (1u << 5)));
    bt_drain();
    check("out: still full: still owed", bt.cut != 0u);
    for (i = 0; i < 40u; i++) take(0);
    bt_drain();
    for (n = 0; bt.tr != bt.tw; n++) {
        uint32_t p = take(0);
        if (n == BTQ - 40u) check("out: room again: ALL NOTES OFF on its channel", p == pk(0xB3, 123, 0));
        if (n == BTQ - 39u) check("out: ... and on the other", p == pk(0xB5, 123, 0));
    }
    check("out: nothing more", n == BTQ - 38u && !bt.cut);

    bt_emit(note);
    bt_emit(pk(0xF8, 0, 0));
    ble_app_state();                     /* (the stack: no link) */
    check("out: the peer gone: what waited for it dropped", bt.tr == bt.tw && bt.rtr == bt.rtw && bt.lost && !bt.ready &&
          bt.losses == 1u);
}

static void t_in(void)
{
    linked();
    fm1_ms = 5000;
    ble_app_midi_in(pk(0x90, 60, 100), 100, 140);   /* 40 ms before the packet's newest */
    ble_app_midi_in(pk(0x90, 61, 100), 8190, 6);    /* (the 13-bit time wraps: 8 ms) */
    ble_app_midi_in(pk(0xF0, 0x7E, 0x7F), 0, 0);
    ble_app_midi_in(0x04u | 0xF0u << 8 | 0x22u << 16 | 0x24u << 24, 0, 0);   /* (UBOOT's first bytes) */
    ble_app_midi_in(pk(0xFE, 0, 0), 0, 0);
    ble_app_midi_in(pk(0xFA, 0, 0), 0, 0);
    ble_app_midi_in(pk(0xB0, 74, 64), 0, 0);
    check("in: no SysEx, no active sensing", bt.rw == 4u);
    bt_drain();
    check("in: as cable 2, in order", mrx_n == 4u && mrx_pkt[0] == (pk(0x90, 60, 100) | 0x20u) &&
          mrx_pkt[2] == (pk(0xFA, 0, 0) | 0x20u) && mrx_pkt[3] == (pk(0xB0, 74, 64) | 0x20u));
    check("in: with the packet's own time", mrx_ts[0] == 4960u && mrx_ts[1] == 4992u && mrx_ts[2] == 5000u);
    check("in: held", (bt.held[0][3] >> 12 & 3u) == 3u);
    ble_app_midi_in(pk(0x80, 60, 0), 0, 0);
    ble_app_midi_in(pk(0x90, 61, 0), 0, 0);
    bt_drain();
    check("in: let go by a note-off, and by velocity 0", !bt.held[0][3]);
    fm1_ms = 5010;
    ble_app_midi_in(pk(0xF8, 0, 0), 500, 500);
    fm1_ms = 5012;                       /* (the next packet, sent again, came late: 12 ms before its newest) */
    ble_app_midi_in(pk(0xF8, 0, 0), 520, 532);
    ble_app_midi_in(pk(0xF8, 0, 0), 532, 532);
    bt_drain();
    check("in: never before the last one", mrx_ts[mrx_n - 3u] == 5010u && mrx_ts[mrx_n - 2u] == 5010u && mrx_ts[mrx_n - 1u] == 5012u);
    fm1_ms = 5012u + 65000u;             /* (nothing for a minute: the 16-bit time has gone round) */
    ble_app_midi_in(pk(0xF8, 0, 0), 600, 600);
    bt_drain();
    check("in: nor held at one long gone", mrx_ts[mrx_n - 1u] == (uint16_t)(5012u + 65000u));
    mrx_room = mrx_n + 2u;               /* the app's queue full: the rest waits */
    for (uint32_t i = 0; i < 5u; i++) ble_app_midi_in(pk(0x90, 40u + i, 100), 0, 0);
    bt_drain();
    check("in: the app's queue full: nothing lost", bt.rw - bt.rr == 3u);
    mrx_room = 256;
    bt_drain();
    check("in: ... and the rest once it has room", bt.rr == bt.rw && mrx_pkt[mrx_n - 1u] == (pk(0x90, 44, 100) | 0x20u));
    mrx_n = 0;
    for (uint32_t i = 0; i <= BTQ; i++) ble_app_midi_in(pk(0x90, i & 127u, 100), 0, 0);
    check("in: a flood past the ring: flagged", bt.overflow);
    bt_drain();
    check("in: ... dropped whole, what was held let go", bt.rr == bt.rw && !bt.overflow && mrx_n == 5u &&
          mrx_pkt[0] == (0x28u | 0x80u << 8 | 40u << 16));
    bt.on = 0;
    ble_app_midi_in(pk(0x90, 61, 100), 0, 0);
    check("in: nothing while OFF", bt.rw == bt.rr);
    bt.on = 1;
    bt.started = 0;
    mrx_n = 0;
    ble_app_midi_in(pk(0x90, 61, 100), 0, 0);
    bt_drain();
    check("in: the radio not started: nothing", !mrx_n);
}

static void t_loss(void)
{
    linked();
    ble_app_midi_in(pk(0x90, 60, 100), 0, 0);
    ble_app_midi_in(pk(0x95, 127, 100), 0, 0);
    ble_app_midi_in(pk(0x90, 0, 100), 0, 0);
    bt_drain();
    mrx_n = 0;
    ble_app_midi_in(pk(0x90, 64, 100), 0, 0);   /* on its way in when the link goes: never sounds */
    ble_app_state();
    mrx_room = 0;
    bt_drain();
    check("loss: the app's queue full: the note-offs wait", !mrx_n && bt.releasing && bt.held[5][7]);
    mrx_room = 256;
    bt_drain();
    check("loss: a note-off for each of the peer's three", mrx_n == 3u && mrx_pkt[0] == (0x28u | 0x80u << 8) &&
          mrx_pkt[1] == (0x28u | 0x80u << 8 | 60u << 16) && mrx_pkt[2] == (0x28u | 0x85u << 8 | 127u << 16));
    bt_drain();
    check("loss: ... once", mrx_n == 3u && !bt.releasing);
    linked();
    ble_app_midi_in(pk(0x90, 62, 100), 0, 0);
    bt_drain();
    mrx_n = 0;
    plat_bt_set(0);
    bt_drain();
    check("loss: OFF ends them too", mrx_n == 1u && mrx_pkt[0] == (0x28u | 0x80u << 8 | 62u << 16));
    check("the interrupts as they were", ie_state == 1u && !bt_lock_depth);
}

static void t_start(void)
{
    plat_bt_t s;
    uint8_t k[PLAT_BT_KEEP], k2[PLAT_BT_KEEP];
    uint32_t col;

    fresh();
    plat_bt(&s);
    check("state: before app_init: none", s.state == PLAT_BT_NONE);
    flash_ok = 0;
    plat_bt_boot(1, none);
    plat_bt(&s);
    check("start: no flash: none", s.state == PLAT_BT_NONE && !bt.go);

    fresh();
    col = fk.log_n;
    plat_bt_boot(0, none);
    bt_attach();
    bt_start_boot();
    bt_quiet();
    plat_bt(&s);
    check("start: OFF: nothing of the radio touched", s.state == PLAT_BT_OFF && !bt.started && fk.log_n == col && !bt.go);
    check("start: the trims looked for at stock's place alone", read_lo == 0xE8000u && read_hi <= 0xE9000u);
    check("start: none there: nothing to keep", !plat_bt_kept(k));
    plat_bt_set(1);
    plat_bt(&s);
    check("ON while running: for the next power-on", s.state == PLAT_BT_NEXT && !bt.started && fk.log_n == col);
    plat_bt_set(0);

    fresh();
    bootguard.failed = 1;
    plat_bt_boot(1, none);
    plat_bt(&s);
    check("start: the last start failed: none", s.state == PLAT_BT_FAILED && !bt.go);
    fresh();
    plat_bt_boot(1, none);
    check("start: ON: to be started", bt.go);
    p33_ops = p33_writes = 0;
    p33_fail_at = 5;
    bt_supplies();
    p33_fail_at = fm1_p33_timeouts = 0;
    bt_start_boot();
    plat_bt(&s);
    check("start: a supply timed out: none", s.state == PLAT_BT_FAILED && !bt.started);

    fresh();
    plat_bt_boot(1, none);
    ie_state = 1;                        /* (as the flash reads leave them) */
    ie_in_supplies = 0;
    p33_writes = 0;
    bt_supplies();
    check("start: the supplies set, the interrupts off", p33_writes > 10u && !ie_in_supplies);
    ie_state = 1;
    ie_in_radio = 0;
    bt_start_boot();
    check("start: the radio started, the interrupts off", radio_steps > 0u && !ie_in_radio);
    plat_bt(&s);
    check("start: ON: waiting under its name", s.state == PLAT_BT_VISIBLE && bt.started && !bt.go &&
          !strncmp(s.name, "F8 Tracker ", 11) && strlen(s.name) == 15u && !s.paired);
    check("start: the radio measures itself", fm1_rf_cal_on == 1);
    check("start: the SDK's trims", bt.trims.x106[0] == 0x0Bu && bt.trims.x107[4] == 11u);
    check("start: the interrupts still off", ie_state == 0u);
    check("kept: the address, made once", plat_bt_kept(k) && k[0] == 1u && (k[7] & 0xC0u) == 0xC0u && !plat_bt_kept(k));
    ble_app_bond((const uint8_t *)"RANDRAND", 0x1234u, (const uint8_t *)"0123456789abcdef");
    plat_bt(&s);
    check("kept: a pairing", s.paired && plat_bt_kept(k2) && !memcmp(k, k2, 8) && k2[8] == 0xB5u && k2[9] == 1u &&
          !memcmp(k2 + 10, "RANDRAND\x34\x12" "0123456789abcdef", 26));

    fresh();                             /* the next power-on */
    plat_bt_boot(1, k2);
    bt_start_boot();
    plat_bt(&s);
    check("kept: the same address and pairing the next time", !memcmp(bt_keep.addr, k2 + 2, 6) && s.paired && bhs_key.valid &&
          bhs_key.ediv == 0x1234u && !memcmp(bhs_key.ltk, "0123456789abcdef", 16) && !bt.dirty);
    bt.refused = 1;
    plat_bt_forget();
    plat_bt(&s);
    check("forget: the pairing gone, the address kept", !s.paired && !bhs_key.valid && plat_bt_kept(k) && !memcmp(k, k2, 8) &&
          k[8] == 0u && k[20] == 0u && s.state == PLAT_BT_VISIBLE);
    plat_bt_set(0);
    plat_bt(&s);
    check("OFF: at once", s.state == PLAT_BT_OFF && bt.started);
    plat_bt_set(1);
    plat_bt(&s);
    check("ON again, the radio running: at once", s.state == PLAT_BT_VISIBLE);
    bhs_key_refused = 1;
    plat_bt(&s);
    plat_bt(&s);
    check("a peer with a pairing not ours: said till one is let in", s.state == PLAT_BT_REFUSED);
    bt.ready = 1;
    plat_bt(&s);
    check("... then connected", s.state == PLAT_BT_READY);
    bt_quiet();
    check("quiet: the link stopped, 3 ms at most", fk.col[14] == 0u && fkb.last_max == 3000u);

    fresh();                             /* a zeroed record, as good as none */
    memset(k, 0, sizeof k);
    plat_bt_boot(1, k);
    check("kept: a zeroed record: nothing", bt_keep.has_addr != 1u && !bt_keep.bond[0]);
    {                                    /* the trims' copy */
        static const struct ble_rf_trims tr = {{1, 2}, {3, 4, 5, 6, 7, 8, 9}, {10}, {0}};
        fresh();
        memset(&bt_keep, 0, sizeof bt_keep);
        ble_rf_copy_make(bt_keep.rf, &tr, 0xE8000u);
        memcpy(k, &bt_keep, sizeof bt_keep);
        plat_bt_boot(1, k);
        check("kept: the radio's trims", bt.trims.x106[1] == 2u && bt.trims.x107[6] == 9u && !read_hi && !bt.dirty);
    }
}

static void t_supplies(void)
{
    static const uint32_t want[] = {0x0014, 0x001C, 0x0018, 0x0120, 0x0540, 0x060C, 0x07A5, 0x0896, 0x091B, 0x0544, 0x060D,
                                    0x0574, 0x0098, 0x1600, 0x0240, 0x175F, 0x091E};
    uint32_t i, n;
    memset(p33, 0, sizeof p33);
    memset(&fm1_power, 0, sizeof fm1_power);
    p33[0x00] = 0x10; p33[0x05] = 0x32; p33[0x06] = 0x0B; p33[0x09] = 0x0B; p33[0x16] = 0x2A; p33[0x17] = 0x7F;
    p33_writes = p33_ops = p33_fail_at = fm1_p33_timeouts = 0;
    check("supplies: done", fm1_power_stock() == 1);
    n = sizeof want / sizeof want[0];
    check("supplies: as many writes as stock's", p33_writes == n);
    for (i = 0; i < n && i < p33_writes; i++)
        if (p33_log[i] != want[i]) { printf("write %u: %04X, not %04X\n", (unsigned)i, (unsigned)p33_log[i], (unsigned)want[i]); check("supplies: a write", 0); }
    check("battery: read against 3.2 V where the boot left 3.0", bt_batt(480) == 512 && bt_batt(-1) == -1);
    p33[0x05] = 0x30 | 6; p33[0x06] = 0x08 | 7; p33[0x09] = 0x1F;
    memset(&fm1_power, 0, sizeof fm1_power);
    check("supplies: a rail found higher is not lowered", fm1_power_stock() == 1 && (p33[0x09] & 15u) == 15u && (p33[0x06] & 7u) == 7u);
    for (i = 1; i < 60u; i++) {          /* a timeout at any transfer: refused, nothing written after it */
        memset(&fm1_power, 0, sizeof fm1_power);
        p33_ops = p33_writes = p33_late = fm1_p33_timeouts = 0;
        p33_fail_at = i;
        if (fm1_power_stock()) break;
        if (p33_late) { check("supplies: stopped at the timeout", 0); break; }
    }
    check("supplies: every transfer's timeout refused", i > 25u && i < 60u);
    memset(&fm1_power, 0, sizeof fm1_power);
    check("battery: as read, the supplies untouched", bt_batt(550) == 550);
}

int main(void)
{
    t_out();
    t_in();
    t_loss();
    t_start();
    t_supplies();
    printf("bt: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
