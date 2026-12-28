/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Kerem Kilic (Ellic Studio): Melodee's firmware/src/midi_ble.c, its peripheral half
 * Copyright (C) 2026 ChoralRoot FM-1 contributors: cr_ble.c, which this follows
 * Copyright (C) 2026 F8 Tracker contributors */
/* Bluetooth MIDI: the FM-1 as a Bluetooth LE MIDI peripheral ("F8 Tracker 1A2B": a Mac, iPad or phone connects to it),
 * plat.h's side of it. The stack is Optimist's (ble/), the radio hal/fm1_ble.h's. Included by main.c after usb.c, the
 * MIDI rings and the flash reads. Channel messages, clock, start / continue / stop, the song position, and one SysEx: the
 * page's transfers (store/xfer.h), but for WIPE. An update, the chip's USB mode and WIPE are USB's alone.
 *
 *   in      the BLE interrupts (ble_app_midi_in) -> bt.rx -> TIMER5 (bt_drain) -> mrx, main.c's queue, with the
 *           packet's own time (the peer's time stamps: the spacing inside a packet kept), as cable 2
 *   out     TIMER5 (main.c's midi_out_move, midi_out_both) -> bt_emit -> bt.tx, which the BLE interrupts empty; clock and transport in
 *           a ring of their own, sent ahead of the notes. A ring full: the message is lost for the peer, never held
 *           back for USB; a note-off lost so is made good by its channel's ALL NOTES OFF once there is room
 *   loss    the notes the peer left on (bt.held) end with note-offs when the link goes or BLUETOOTH goes OFF
 *   SysEx   in: a transfer's message whole in bsx.in (bt_sx_byte), taken by the main loop (bt_sysex_take); any other is
 *           dropped. Out: its answer in bsx.out (bt_sysex_send), after the notes that wait; clock may come inside it,
 *           notes and the song position (which would end it) wait for its F7
 *   start   only at power-on, with ON saved: the supplies as stock's (hal/fm1_power.h) before the sound, the radio as
 *           the last step before the interrupts come on (bt_start_boot: ~0.1-0.2 s, the radio measuring itself). Never
 *           while the FM-1 runs: ChoralRoot's froze so. Not after a failed start (the boot guard), nor when a supply
 *           step timed out. With OFF saved: no supply, radio or interrupt register is touched
 *   resets  bt_quiet before every one (dma_quiet): the engine writes RAM by itself, and the update loader is unpacked
 *           there
 *   kept    the address, the pairing and the radio's trims, in the settings' record (plat_bt_boot, plat_bt_kept) */
#define BLE_API static
#define BLE_DEVICE_NAME "F8 Tracker"     /* advertised with the address' last four hex digits */
#define BLE_CENTRAL 0                    /* the peripheral alone (no scanning, no connecting out) */
#define FELUCCA_BLE_BOND 1               /* LE legacy pairing, Just Works, the pairing kept */
#define BLE_DIAG 0
#define BLE_LL_MAX_OCTETS 27u            /* the packet size tried on FM-1s */
#define BLE_BARRIER() RING_PUBLISH()
#define BLE_VM_STOCK_ONLY 1              /* the trims: stock's place alone (the others lie in the saves) */
#include "fm1_ble.h"
#include "ble/ble_stack.c"
#include "ble/ble_vm.c"

#define BTQ 128u                         /* packets each way (powers of two) */
#define BTRT 16u                         /* clock and transport out */
typedef struct {                         /* plat.h's PLAT_BT_KEEP bytes: 0xFF or 0 throughout reads as nothing kept */
    uint8_t has_addr, rsv;               /* 1: addr made */
    uint8_t addr[6];                     /* a random static address, made at the first start */
    uint8_t bond[28];                    /* 0xB5, 1, rand 8, ediv 2, ltk 16 */
    uint8_t rf[BLE_RF_COPY_SIZE];        /* stock's radio trims, copied before a save writes over them (ble_vm.h) */
} bt_keep_t;
typedef char bt_keep_fits[sizeof(bt_keep_t) == PLAT_BT_KEEP ? 1 : -1];

static bt_keep_t bt_keep;
static struct {
    uint32_t rx[BTQ], tx[BTQ], tx_ms[BTQ], rt[BTRT], rt_ms[BTRT];
    uint16_t rx_ms[BTQ];
    volatile uint32_t rw, rr, tw, tr, rtw, rtr;
    volatile uint8_t ready, connected, lost, overflow, closing;
    uint8_t peeked;                      /* what the stack looked at last: PK_* */
    volatile uint8_t on, started, dirty;
    uint8_t booted, go, failed;          /* go: the radio starts at bt_start_boot; failed: kept from it this time */
    uint8_t refused;                     /* a peer came with a pairing not ours; till one is let in */
    uint8_t releasing;                   /* TIMER5: note-offs owed for what the peer held */
    uint16_t cut;                        /* TIMER5: channels whose note-off found bt.tx full */
    uint16_t held[16][8];                /* bit n of [ch][k]: note k * 16 + n held by the peer */
    uint32_t in_ms;                      /* the last message in, its time */
    uint32_t losses, ev0, rx0, bad0;     /* links lost; the driver's counts when this link came up */
    struct ble_rf_trims trims;
} bt;
enum { PK_TX, PK_RT, PK_SX };
#define BTSX 640u                        /* a transfer's message at most, F0 to F7 (xfer.c's own) */
static struct {
    uint8_t in[BTSX], out[BTSX];
    uint16_t in_n;                       /* octets of the one coming in (the BLE interrupts) */
    uint8_t collect;
    volatile uint8_t ready;              /* in: whole, the main loop's until it has taken it */
    uint16_t out_at;                     /* octets of out sent */
    volatile uint16_t out_n;             /* out's length: the BLE interrupts' until it is sent (0) */
} bsx;

/* the BLE interrupts held (TIMER5 may come in between) */
static uint32_t bt_lock_depth;
static void bt_lock(void)
{
    uint32_t ie = fm1_icfg();
    fm1_irq_off();
    if (!bt_lock_depth++ && bt.started)
        fm1_ble_irqs_hold(1);
    fm1_icfg_set(ie);
}
static void bt_unlock(void)
{
    uint32_t ie = fm1_icfg();
    fm1_irq_off();
    if (--bt_lock_depth == 0u && bt.started)
        fm1_ble_irqs_hold(0);
    fm1_icfg_set(ie);
}

/* ---- the stack's calls (the BLE interrupts) ---- */
static int ble_app_midi_peek(uint32_t *pkt, uint32_t *ms)
{
    uint32_t i, k, inside = bsx.out_at != 0u;   /* (inside a SysEx: only what may come there) */
    if (bt.rtr != bt.rtw) {
        RING_PUBLISH();
        if (!inside || ((bt.rt[bt.rtr % BTRT] >> 8) & 255u) >= 0xF8u) {
            bt.peeked = PK_RT;
            *pkt = bt.rt[bt.rtr % BTRT];
            *ms = bt.rt_ms[bt.rtr % BTRT];
            return 1;
        }
    }
    if (!inside && bt.tr != bt.tw) {
        RING_PUBLISH();
        bt.peeked = PK_TX;
        *pkt = bt.tx[bt.tr % BTQ];
        *ms = bt.tx_ms[bt.tr % BTQ];
        return 1;
    }
    if (!bsx.out_n)
        return 0;
    RING_PUBLISH();
    bt.peeked = PK_SX;
    k = bsx.out_n - bsx.out_at;
    *pkt = k > 3u ? 4u : 4u + k;         /* (CIN 4 goes on, 5 / 6 / 7 the end) */
    for (i = 0; i < k && i < 3u; i++)
        *pkt |= (uint32_t)bsx.out[bsx.out_at + i] << (8u + 8u * i);
    *ms = fm1_ms;
    return 1;
}
static void ble_app_midi_pop(void)
{
    RING_PUBLISH();
    if (bt.peeked == PK_RT)
        bt.rtr++;
    else if (bt.peeked == PK_TX)
        bt.tr++;
    else if (bsx.out_n - bsx.out_at > 3)
        bsx.out_at = (uint16_t)(bsx.out_at + 3u);
    else
        bsx.out_at = bsx.out_n = 0;
}
/* a SysEx's octet in. Kept: a transfer's message (F0 7D 50 54, 50 .. 5F), begun while none waits; not WIPE (59), which
 * the install page sends over USB. Never the updater's or the chip's USB mode's */
static void bt_sx_byte(uint8_t b)
{
    if (b == 0xF0u) {
        bsx.collect = !bsx.ready;
        if (bsx.collect)
            bsx.in_n = 0;                /* (else the one that waits keeps its own) */
    } else if ((b & 0x80u) && b != 0xF7u) {
        bsx.collect = 0;
    }
    if (!bsx.collect)
        return;
    if (bsx.in_n >= BTSX) {
        bsx.collect = 0;
        return;
    }
    bsx.in[bsx.in_n++] = b;
    if (b != 0xF7u)
        return;
    bsx.collect = 0;
    if (bsx.in_n < 6u || bsx.in[1] != 0x7Du || bsx.in[2] != 0x50u || bsx.in[3] != 0x54u || (bsx.in[4] & 0xF0u) != 0x50u ||
        bsx.in[4] == 0x59u)
        return;
    RING_PUBLISH();
    bsx.ready = 1;
}
static void ble_app_midi_in(uint32_t pkt, uint16_t ts, uint16_t last)
{
    uint32_t st = (pkt >> 8) & 255u, cin = pkt & 15u, back, ms;
    if (cin >= 4u && cin <= 7u) {        /* SysEx (its later octets are no status) */
        for (ms = 0; ms < (cin == 4u ? 3u : cin - 4u) && bt.on && !bt.closing; ms++)
            bt_sx_byte((uint8_t)(pkt >> (8u + 8u * ms)));
        return;
    }
    if (!bt.on || bt.closing || !((st >= 0x80u && st < 0xF0u) || st == 0xF2u || st == 0xF8u || st == 0xFAu ||
                                  st == 0xFBu || st == 0xFCu))
        return;
    if (bt.rw - bt.rr >= BTQ) {
        bt.overflow = 1;
        return;
    }
    back = (uint32_t)(last - ts) & 0x1FFFu;   /* how long before the packet's newest message this one was, ms */
    bt.rx[bt.rw % BTQ] = (pkt & 0xFFFFFF0Fu) | 0x20u;   /* (cable 2: plat_midi_rx's source) */
    ms = fm1_ms - (back < 1000u ? back : 0u);
    if ((int32_t)(ms - bt.in_ms) < 0)
        ms = bt.in_ms;                   /* never before the last one's: a packet sent again came late, and the clock's
                                          * period is taken between two */
    bt.in_ms = ms;
    bt.rx_ms[bt.rw % BTQ] = (uint16_t)ms;
    RING_PUBLISH();
    bt.rw++;
}
static void ble_app_state(void)
{
    uint8_t ready = (uint8_t)(ble_midi_ready() && !bt.closing), connected = (uint8_t)ble_connected();
    if ((bt.ready && !ready) || (bt.connected && !connected))
        bt.lost = 1;
    if (bt.connected && !connected && bt.on && !bt.closing)
        bt.losses++;
    if (connected && !bt.connected) {
        bt.ev0 = ble_hw_stat.events;
        bt.rx0 = ble_hw_stat.rx + ble_hw_stat.rx_repeat;
        bt.bad0 = ble_hw_stat.rx_error;
    }
    if (!connected)
        bt.closing = 0;
    bt.connected = connected;
    bt.ready = ready;
    if (!ready) {                        /* nothing kept for a peer that is gone */
        bt.tr = bt.tw;
        bt.rtr = bt.rtw;
        bsx.out_at = bsx.out_n = 0;
        bsx.collect = 0;
    }
}
static void ble_app_bond(const uint8_t rand[8], uint16_t ediv, const uint8_t ltk[16])
{
    if (!bt.on || bt.closing)
        return;
    bt_keep.bond[0] = 0xB5u;
    bt_keep.bond[1] = 1u;
    ble_cpy(bt_keep.bond + 2, rand, 8);
    ble_wr16(bt_keep.bond + 10, ediv);
    ble_cpy(bt_keep.bond + 12, ltk, 16);
    bt.dirty = 1;                        /* (the app saves it once the song is stopped: plat_bt_kept) */
}
static void ble_app_peer_id(const uint8_t irk[16], const uint8_t addr[6], uint8_t rnd)
{
    (void)irk; (void)addr; (void)rnd;
}

/* ---- out (TIMER5) ---- */
static int bt_ready(void) { return bt.ready && bt.on; }
static void bt_put(uint32_t pkt)
{
    bt.tx[bt.tw % BTQ] = pkt;
    bt.tx_ms[bt.tw % BTQ] = fm1_ms;
    RING_PUBLISH();
    bt.tw++;
}
static void bt_emit(uint32_t pkt)        /* a packet for the peer (bt_ready) */
{
    uint32_t st = (pkt >> 8) & 255u;
    if (st >= 0xF0u) {
        if (bt.rtw - bt.rtr < BTRT) {
            bt.rt[bt.rtw % BTRT] = pkt;
            bt.rt_ms[bt.rtw % BTRT] = fm1_ms;
            RING_PUBLISH();
            bt.rtw++;
        }
        return;
    }
    if (bt.tw - bt.tr < BTQ)
        bt_put(pkt);
    else if ((st & 0xF0u) == 0x80u || ((st & 0xF0u) == 0x90u && !(pkt >> 24)))
        bt.cut |= (uint16_t)(1u << (st & 15u));
}

/* a message out, over USB and to the Bluetooth peer: 1 done with, 0 to be tried again (USB full). With a peer USB
 * holds nothing back: a cable pulled out leaves it full */
static int midi_out_both(uint32_t pkt)
{
    int sent = midi_out_event(pkt);
    if (bt_ready()) {
        bt_emit(pkt);
        return 1;
    }
    return sent || (bt.started && !usb.config);   /* (queued for a peer that has left, and no USB) */
}
/* somewhere to send to: USB configured, or a Bluetooth peer listening */
static int midi_out_open(void) { return *(volatile uint8_t *)&usb.config || bt_ready(); }

/* ---- the transfers (the main loop) ---- */
/* a message that came in, F0 to F7, into m (BTSX octets): its length, 0 none. None while an answer is still on its way:
 * the next one would find no room */
static uint32_t bt_sysex_take(uint8_t *m)
{
    uint32_t n;
    if (!bsx.ready || bsx.out_n)
        return 0;
    RING_PUBLISH();
    n = bsx.in_n;
    memcpy(m, bsx.in, n);
    RING_PUBLISH();
    bsx.ready = 0;
    return n;
}
static int bt_sysex_send(const uint8_t *m, uint32_t n)   /* 0 on its way; -1 not (nobody there, or one still going) */
{
    int rc = -1;
    if (n < 2u || n > BTSX || bsx.out_n)
        return -1;
    memcpy(bsx.out, m, n);
    bt_lock();
    if (bt_ready()) {
        bsx.out_at = 0;
        bsx.out_n = (uint16_t)n;
        rc = 0;
    }
    bt_unlock();
    return rc;
}
/* after a flash erase (the interrupts off for tens of ms, the radio's too): the peer heard twice before the next one,
 * so that a row of them (a sample bank's 50 and more) never lasts as long as the peer waits before it gives us up */
static void bt_breathe(void)
{
    volatile uint32_t *rx = &ble_hw_stat.rx, *again = &ble_hw_stat.rx_repeat;
    uint32_t t0 = fm1_ticks(), had = *rx + *again;
    if (!bt.started)
        return;
    while (*(volatile uint8_t *)&bt.connected && *rx + *again - had < 2u && fm1_ticks() - t0 < 120000u * FM1_TICKS_PER_US)
        fm1_wdt_feed();
}

/* ---- in (TIMER5) ---- */
static int mrx_put(uint32_t pkt, uint16_t ts);   /* main.c: into the app's queue; 0 full */
static void bt_note(uint32_t pkt)        /* bt.held follows the peer's notes */
{
    uint32_t st = (pkt >> 8) & 0xF0u, ch = (pkt >> 8) & 15u, n = (pkt >> 16) & 127u, v = (pkt >> 24) & 127u;
    if (st == 0x90u && v)
        bt.held[ch][n >> 4] |= (uint16_t)(1u << (n & 15u));
    else if (st == 0x80u || st == 0x90u)
        bt.held[ch][n >> 4] &= (uint16_t)~(1u << (n & 15u));
}
static int bt_release(void)              /* note-offs for what the peer held; 1 once all are out */
{
    uint32_t ch, k, b;
    for (ch = 0; ch < 16u; ch++)
        for (k = 0; k < 8u; k++)
            for (b = 0; bt.held[ch][k] && b < 16u; b++)
                if ((bt.held[ch][k] >> b) & 1u) {
                    if (!mrx_put(0x28u | (0x80u | ch) << 8 | (k * 16u + b) << 16, (uint16_t)fm1_ms))
                        return 0;        /* (the rest at the next tick) */
                    bt.held[ch][k] &= (uint16_t)~(1u << b);
                }
    return 1;
}
static void bt_drain(void)               /* the radio not started: one load and back */
{
    uint32_t n, at;
    if (!bt.started)
        return;
    if (bt.lost || bt.overflow) {
        bt_lock();
        bt.rr = bt.rw;
        bt.lost = bt.overflow = 0;
        bt_unlock();
        bt.releasing = 1;
    }
    if (bt.releasing && !bt_release())
        return;                          /* (the old notes' ends before anything new) */
    bt.releasing = 0;
    for (n = 0; bt.rr != bt.rw && n < 16u; n++) {
        RING_PUBLISH();
        at = bt.rr % BTQ;
        if (!mrx_put(bt.rx[at], bt.rx_ms[at]))
            break;
        bt_note(bt.rx[at]);
        RING_PUBLISH();
        bt.rr++;
    }
    if (!bt_ready())
        bt.cut = 0;
    if (bt.cut && bt.tw - bt.tr <= BTQ - 32u) {   /* the note-offs lost to a full ring */
        for (n = 0; n < 16u; n++)
            if (bt.cut >> n & 1u)
                bt_put(0x0Bu | (0xB0u | n) << 8 | 123u << 16);
        bt.cut = 0;
    }
}

/* ---- the start ---- */
static int bt_flash_read(void *ctx, uint32_t off, uint8_t *dst, uint32_t n)
{
    (void)ctx;
    return st_read(off, dst, n);
}
static void bt_supplies(void)            /* before the sound. A step timed out: no radio this time */
{
    if (!bt.go)
        return;
    fm1_irq_off();                       /* (as in bt_start_boot) */
    if (!fm1_power_stock()) {
        bt.go = 0;
        bt.failed = 1;
    }
}
static void bt_attach(void)              /* before fm1_guard_lock_top: the two vectors, masked until the start */
{
    if (bt.go)
        ble_hw_wl82_attach();
}
static void __attribute__((noinline)) bt_start_boot(void)   /* f8_main's last step before the interrupts come on (its
                                          * own frame: not the main loop's for good) */
{
    uint32_t i;
    if (!bt.go)
        return;
    fm1_irq_off();                       /* (the flash reads before this end in a plain sti: hal/fm1_flash.h's
                                          * irq_restore. fm1_irq_enable_all lets them on again) */
    bt.go = 0;
    if (bt_keep.has_addr != 1u) {
        for (i = 0; i < 6u; i++)
            bt_keep.addr[i] = (uint8_t)fm1_ble_rng32();
        bt_keep.addr[5] |= 0xC0u;        /* (a random static address) */
        bt_keep.has_addr = 1;
        bt.dirty = 1;
    }
    fm1_rf_cal_on = 1;                   /* the radio measures itself at every start: ChoralRoot's drifted off within
                                          * seconds on the stored values */
    ble_hw_wl82_start(&bt.trims);
    ble_init(bt_keep.addr, 1);
    ble_ll_advertise(1);
    if (bt_keep.bond[0] == 0xB5u && bt_keep.bond[1] == 1u)
        ble_host_set_key(bt_keep.bond + 2, ble_rd16(bt_keep.bond + 10), bt_keep.bond + 12);
    bt.started = 1;
    bt_lock();
    ble_enable(bt.on);
    bt_unlock();
}

/* before a reset, whatever runs (a crash too): the link stopped, so the engine writes no more RAM */
static void bt_quiet(void)
{
    if (!bt.started)
        return;
    fm1_ble_irqs_hold(1);
    (void)fm1_ble_link_stop(HW_LINK, 3000u);
}
/* the battery's reading with the supplies changed: the converter measures against VDDIO */
static int32_t bt_batt(int32_t a)
{
    if (a < 0 || !fm1_power.recorded || fm1_power.now[FM1_RAIL_VDDIO] == fm1_power.boot[FM1_RAIL_VDDIO])
        return a;
    return a * (28 + fm1_power.now[FM1_RAIL_VDDIO]) / (28 + fm1_power.boot[FM1_RAIL_VDDIO]);
}

/* ---- plat.h ---- */
void plat_bt_boot(int on, const uint8_t kept[PLAT_BT_KEEP])   /* in app_init: the interrupts off, nothing runs yet */
{
    static const struct ble_rf_trims sdk = {{0x0B, 0x0B}, {1, 7, 4, 7, 11, 1, 7}, {0}, {0}};
    if (!flash_ok)
        return;
    memcpy(&bt_keep, kept, sizeof bt_keep);
    if (bt_keep.has_addr != 1u)
        memset(bt_keep.addr, 0, sizeof bt_keep.addr);
    if (bt_keep.bond[0] != 0xB5u || bt_keep.bond[1] != 1u)
        memset(bt_keep.bond, 0, sizeof bt_keep.bond);
    if (ble_rf_copy_ok(bt_keep.rf))
        ble_rf_copy_get(bt_keep.rf, &bt.trims);
    else {                               /* stock's own, while they are there (a save may lie over them); else the SDK's */
        struct ble_vm_info info;
        memset(bt_keep.rf, 0, sizeof bt_keep.rf);
        if (ble_vm_scan(bt_flash_read, 0, &info, &bt.trims, 0, 0)) {
            ble_rf_copy_make(bt_keep.rf, &bt.trims, info.area);
            bt.dirty = 1;
        } else
            bt.trims = sdk;
    }
    bt.booted = 1;
    bt.on = on ? 1u : 0u;
    bt.go = (uint8_t)ble_boot_radio(bt.on, bootguard.failed, 1);
    bt.failed = (uint8_t)(bt.on && !bt.go);
    if (bt.go)
        fm1_ble_crumb_boot();
}
int plat_bt_kept(uint8_t kept[PLAT_BT_KEEP])
{
    if (!bt.dirty)
        return 0;
    bt_lock();
    memcpy(kept, &bt_keep, sizeof bt_keep);
    bt.dirty = 0;
    bt_unlock();
    return 1;
}
void plat_bt_set(int on)
{
    on = on ? 1 : 0;
    if (!bt.booted || on == bt.on)
        return;
    bt_lock();
    bt.on = (uint8_t)on;
    bt.refused = 0;
    if (bt.started) {
        if (!on)
            bt.lost = 1;                 /* (the peer's notes end at the next tick) */
        ble_enable(on);
    }
    bt_unlock();
}
void plat_bt_forget(void)
{
    if (!bt.booted)
        return;
    bt_lock();
    memset(bt_keep.bond, 0, sizeof bt_keep.bond);
    bt.dirty = 1;
    bt.refused = 0;
    if (bt.started) {
        bt.closing = (uint8_t)ble_connected();
        bt.lost = 1;
        memset(&bhs_key, 0, sizeof bhs_key);
        ble_smp_reset();
        ble_enable(0);
        ble_enable(bt.on);
    }
    bt_unlock();
}
void plat_bt(plat_bt_t *s)
{
    const uint8_t *p;
    uint32_t n, i;
    memset(s, 0, sizeof *s);
    if (!bt.booted)
        return;                          /* (PLAT_BT_NONE) */
    s->paired = bt_keep.bond[0] == 0xB5u;
    if (!bt.on)
        s->state = PLAT_BT_OFF;
    else if (!bt.started)
        s->state = bt.failed ? PLAT_BT_FAILED : PLAT_BT_NEXT;
    else {
        if (ble_host_key_refused())
            bt.refused = 1;
        if (bt.ready)
            bt.refused = 0;
        s->state = bt.ready ? PLAT_BT_READY : bt.refused ? PLAT_BT_REFUSED :
                   bt.connected ? PLAT_BT_JOINING : PLAT_BT_VISIBLE;
        n = ble_gap_name(&p);
        for (i = 0; i < n && i + 1u < sizeof s->name; i++)
            s->name[i] = (char)p[i];
        s->lost = bt.losses;
        s->events = ble_hw_stat.events - bt.ev0;
        s->heard = ble_hw_stat.rx + ble_hw_stat.rx_repeat - bt.rx0;
        s->bad = ble_hw_stat.rx_error - bt.bad0;
    }
}
