/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The three send effects. See fx.h for the routing; this file is the DSP.
 *
 * Scale: the mix is int32 at the 16-bit scale (a full-scale sample is 32767). A send is clamped to that scale on
 * the way in, the lines hold int16, and every gain is a shift of a 32-bit product -- no float, no 64-bit divide.
 * A line's feedback is always under unity and every write is clamped, so no effect can grow without bound however
 * loud it is fed or however long its tail is set (fx_test proves it with the loudest thing it can build).
 *
 * Shape of a block: each effect writes its own wet into `wet`, and fx_run adds that into the mix at the mixer's
 * return volume. Doing it that way rather than writing straight into the mix is what keeps the three returns in
 * one place and lets an effect be measured on its own (which is what fx_test does).
 *
 * The lines are the only big part, and they are PLAT_POOL: fx.o's pool is the first thing in the data region's
 * pool (device/app.ld). All of it is sized by the four defines below -- about 146 KB at HEAD, against the
 * roughly 172 KB build.py leaves past the spare zone's own 8 KB. */
#include "fx.h"
#include "../plat.h"
#include "../snd/tables.h"
#include <string.h>

#define FXD_LN   28672                  /* a delay line's frames: 650 ms. TIME asks for beats; what does not fit
                                         * waits as long as the line can and fx_delay_ms says what it came to, so
                                         * the ceiling is on the page and not a silent surprise. A multiple of
                                         * 1024 and of SND_BLOCK, so wrapping is a compare rather than a mask. */
#define FXM_LN   1024                   /* MOD FX's line: 23 ms, more than a chorus or a flanger ever swings */
#define FXS_LN   1024                   /* a shimmer line: 23 ms of the tail, read at twice the rate */
#define FXS_HALF (FXS_LN / 2)           /* a grain: the two taps are this far apart and crossfade over it */
#define FXR_LN   13588                  /* the reverb's eight lines together (their own lengths, and their offsets,
                                         * are in RV_MAX and RV_BASE below -- they must and do add up) */

/* The reverb's line lengths at SIZE FF, in frames: four a side, the two sides' lengths a little apart so the
 * channels do not share their modes -- that sharing is what makes a cheap reverb ring. None is even, none is a
 * multiple of another, none is within 3% of another.
 * Macros rather than an array, because the check below has to be a constant expression: the device's compiler
 * will not index an array in a _Static_assert and the host's would, so an array-shaped version passed the tests
 * and failed the build. RV_BASE is the running sum, so the eight lines tile by construction rather than by a
 * second list someone has to keep in step. */
#define RV_L0 1487
#define RV_L1 1601
#define RV_L2 1723
#define RV_L3 1861
#define RV_L4 1543
#define RV_L5 1663
#define RV_L6 1789
#define RV_L7 1921
#define RV_SUM (RV_L0 + RV_L1 + RV_L2 + RV_L3 + RV_L4 + RV_L5 + RV_L6 + RV_L7)

static const uint16_t RV_MAX[8] = { RV_L0, RV_L1, RV_L2, RV_L3, RV_L4, RV_L5, RV_L6, RV_L7 };
static const int RV_BASE[8] PLAT_C2_RO = { 0, RV_L0, RV_L0 + RV_L1, RV_L0 + RV_L1 + RV_L2,
                                RV_L0 + RV_L1 + RV_L2 + RV_L3,
                                RV_L0 + RV_L1 + RV_L2 + RV_L3 + RV_L4,
                                RV_L0 + RV_L1 + RV_L2 + RV_L3 + RV_L4 + RV_L5,
                                RV_L0 + RV_L1 + RV_L2 + RV_L3 + RV_L4 + RV_L5 + RV_L6 };
_Static_assert(RV_SUM == FXR_LN, "the eight lines do not add up to FXR_LN");

/* ---- the state ---- */
static int16_t dly_l[FXD_LN] PLAT_POOL;                 /* the ping-pong's two lines */
static int16_t dly_r[FXD_LN] PLAT_POOL;
static int16_t mod_l[FXM_LN] PLAT_POOL;                 /* MOD FX's line (chorus, flanger); the phaser uses none */
static int16_t mod_r[FXM_LN] PLAT_POOL;
static int16_t rv_mem[FXR_LN] PLAT_POOL;                /* the reverb's eight lines, end to end */
#define RV_AP0 113                                       /* the reverb's right-side all-passes (run_rev) */
#define RV_AP1 211
#define RV_AP2 347
static int16_t rv_ap0[RV_AP0], rv_ap1[RV_AP1], rv_ap2[RV_AP2];
static uint16_t rv_api[3];
static int16_t shim[2][FXS_LN] PLAT_POOL;               /* the shimmer's two lines */

int32_t fx_send[FXE_COUNT][2 * SND_BLOCK];              /* a block's sends (fx.h) */

static int32_t wet[2 * SND_BLOCK];                      /* the effect running now, before its return is mixed in */
static int32_t chain[2 * SND_BLOCK];                    /* MOD FX's and DELAY's wet, on its way to the reverb */

/* the delay */
static int d_wp;                                        /* the two lines share their write head */
static int d_n[2];                                      /* what TIME L and TIME R came to, in frames */
static int32_t d_dmp[2];                                /* the feedback's one-pole, so the repeats darken */
/* MOD FX */
static int m_wp;
static int32_t m_prev[2];                               /* the last sample's wet, a channel (the flanger's comb) */
static int32_t m_ap[2][4][2];                           /* the phaser's stages: y[n-1] and x[n-1], a stage */
/* the reverb */
static uint16_t rv_wp[8];
static int rv_len[8], rv_len_t[8];                      /* a line's length now and its target: they walk, never jump */
static int32_t rv_lp[8];                                /* the damping filter's state, a line, Q8 (run_rev) */
static int rv_fb;                                       /* the network's feedback, Q15, from DECAY */
static int rv_shim;                                     /* SHIMMER's gain, Q16 (to .35) */
static int rv_fbs;                                      /* the feedback with SHIMMER's room taken out (fx_derive) */
static volatile uint8_t rv_freeze;                      /* XRZ: 1 the tail held -- nothing in, the loop at unity,
                                                         * no damping, no shimmer (fx_freeze; read by core 2) */
static uint16_t sh_wp[2], sh_rp[2];                     /* a shimmer line's write head and its read position */
/* shared */
static const int16_t *SIN;                              /* snd_sin_tab(): a cycle of 1024, Q15 */
static uint32_t lfo_ph[2], lfo_step[2];                 /* a phase a effect that swings: MOD FX, the reverb */
static uint32_t beat_q8;                                /* a beat's frames, Q8: TIME's unit */
static int32_t peak[FXE_COUNT];                         /* what an effect last put out (its meter, fx_active) */
/* the reverb runs on core 2, a block behind (pl_c2_job): what core 1 hands it and what it hands back, in core 2's
 * room (plat.h: PLAT_C2_BSS), outside what core 1 works on while it runs */
static int32_t rev_in[2 * SND_BLOCK] PLAT_C2_BSS;       /* its send (the instruments', MOD FX's and DELAY's) */
static int32_t rev_out[2 * SND_BLOCK] PLAT_C2_BSS;      /* its return, at the mixer's volume: the next block's */
static uint32_t rev_g PLAT_C2_BSS;                      /* that volume, Q16 */
static uint8_t rev_posted, rev_sent_prev;               /* (core 1's) a block handed over; it had a send */
static volatile uint8_t derive_req;                     /* fx_settings: re-derive at the next block (the audio
                                                         * context's: the reverb may be running on core 2 now) */
static int32_t raw_pk[FXE_COUNT];                       /* ... before its return's volume (the idle test's) */
static int32_t idle_left[FXE_COUNT];                    /* frames an effect still runs with nothing sent: a whole
                                                         * line's length after it last had or made sound */
static uint32_t active;

/* ---- small helpers ---- */
static inline PLAT_C2 int32_t clamp16(int32_t v) { return v < -32768 ? -32768 : (v > 32767 ? 32767 : v); }
static inline PLAT_C2 int32_t q15(int32_t a, int32_t b) { return (a * b) >> 15; }   /* a full scale, b 0..32768 */
/* b 0..65536, and a is a clamped sample: 32,767 . 63,279 is 2.07e9, which still fits 31 bits, so this stays a
 * single 32-bit multiply like q15. Two scales live here and mixing them up is not a rounding error but a factor
 * of two: the phaser's coefficient, the flanger's comb and the delay's damping are Q15 (all under 32,768 by
 * construction), the reverb's feedback and shimmer are Q16 -- read as Q15, rv_fb's table reaches 63,279 = a loop
 * gain of 1.93, and rv_shim's 22,000 is .67 of the tail where the control says .34. */
static inline PLAT_C2 int32_t q16(int32_t a, int32_t b) { return (a * b) >> 16; }

/* The reverb's headroom. The network rings: a tone on one of its modes builds in the lines to 16 dB over what
 * was sent at DECAY 70, 26 dB at FF (measured, a sine swept 40 Hz - 4 kHz). Sent at the mix's own scale, a single
 * HYPERSYN chord at send FF filled the int16 lines, and two or three instruments sending, or a long DECAY, did it
 * at a quarter of that -- and a line clipped inside the loop goes round again, clipping its own clipping: the
 * tail turned to fuzz "after a few clicks" of send (2026-11-29). So the network works RV_HEAD bits under the mix
 * (18 dB: what is sent is divided by 8 on the way in, and the return multiplied back on the way out), and what
 * still goes past half the line's range bends into a soft knee rather than a wall (rv_knee). The cost is 18 dB of
 * the lines' resolution: the floor is near -78 dBFS of the return.
 * A trip round the loop is quantised once: the damping's state and the mix carry 8 bits under the lines' own
 * (Q8), the mix's 1/sqrt 8 and DECAY's gain are one product, and only the line's write drops to whole counts --
 * cut toward zero (rz). A floor (>>) of a small negative number is -1 for ever, which held a DC in the network
 * that never died (2026-11-29: DECAY C0's tail stuck at -57 dBFS, FF's at -52, the reverb running on core 2 for
 * good); rounding to nearest holds a few counts going round just the same. Cut toward zero, a gain under one
 * always makes a small number smaller, so a tail always reaches silence -- and with one cut a trip, not three, it
 * gets there at the slope DECAY sets rather than falling off a ledge 40 dB down. */
#define RV_HEAD 3
static inline PLAT_C2 int32_t rz(int32_t x, int sh) { return x >= 0 ? x >> sh : -((-x) >> sh); }   /* x / 2^sh */
/* a line's write: linear to half its range, then a knee that flattens into full scale -- y = K + a - a^2/4K
 * above K, whose slope falls from 1 to 0 over the next 2K. No divide (core 2 reads no flash, where libgcc's is) */
static inline PLAT_C2 int32_t rv_knee(int32_t x)
{
    int32_t a = x < 0 ? -x : x;
    if (a <= 16384) return x;
    a -= 16384;
    a = a >= 32768 ? 16383 : a - ((a * a) >> 16);       /* (a < 2^15: a^2 fits 31 bits) */
    a += 16384;
    return x < 0 ? -a : a;
}

/* An effect's width: 00 both channels hear the same (the mean, so it stays mono), FF each hears its own. */
static inline PLAT_C2 void widen(int32_t l, int32_t r, int w, int32_t *ol, int32_t *or_)
{
    int32_t mid = (l + r) >> 1;
    *ol = mid + (((l - mid) * w) >> 8);
    *or_ = mid + (((r - mid) * w) >> 8);
}

/* A swing: the LFO's sample (or its opposite) moved by how deep the parameter says, in Q8 frames. `full` is the
 * most it ever swings, in frames, and `dep` the parameter: (w +32768)/65536 . dep/255 . full, in Q8, which comes
 * out of one shift because 255 . 256 is 65,280 and a shift of 16 is 65,536 (a part in 4,000). The LFO's sample
 * loses its two low bits first so the product stays inside 32 bits: 16,383 . 255 . 264 is 1.1e9, and nothing
 * swings further than the chorus's 264 frames (a quarter of a Q8 frame is far under the read's interpolation). */
static inline PLAT_C2 int32_t swing(int dep, int full, int32_t w)
{
    return (((w + 32768) >> 2) * dep * full) >> 14;
}

/* the reverb's LFO without the table (it runs on core 2, which reads no flash): a sine's parabola, the same phase
 * and period as lfo's, within 6% of it */
static inline PLAT_C2 int32_t lfo_par(int which)
{
    lfo_ph[which] += lfo_step[which];
    int32_t t = (int32_t)(lfo_ph[which] << 8) >> 16;    /* -32768 .. 32767: a cycle of the 2^24 phase */
    int32_t y = (t * (32768 - (t < 0 ? -t : t))) >> 13;
    return y > 32767 ? 32767 : y < -32768 ? -32768 : y;
}
static inline PLAT_C2 int32_t lfo(int which)
{
    lfo_ph[which] += lfo_step[which];
    return SIN[(lfo_ph[which] >> 14) & 1023];
}

/* How far a swing goes, in frames: the two effects that swing want different things from MOD DEPTH, and MOD FREQ
 * means Hertz. A 2^24 phase a 1024-entry table at PLAT_RATE is a step of 380.4 per Hertz, and the parameter is
 * passed a quarter-Hertz (x256), hence the 95/64 (380.4/256 = 1.486 = 95/64 to a part in 4,000). */
static uint32_t lfo_rate(int p, int floor256)
{
    uint32_t hz256 = (uint32_t)floor256 + (uint32_t)p * (uint32_t)p / 80;   /* a quadratic: near enough to a log */
    uint32_t s = (hz256 * 95) >> 6;
    return s ? s : 1;
}

/* ---- what the parameters set ---- */
static int time_cut[2];                                /* each side's TIME cut short by the line's ceiling: the page
                                                        * says so, because a raw byte cannot (fx_delay_cut) */
static int time_frames(int side)                        /* a TIME value's frames, at the tempo, under the ceiling */
{
    int32_t bf = (int32_t)((beat_q8 + 128) >> 8);        /* a beat's frames: beat_q8 is Q8 frames a beat already
                                                             (a tick is 1/24 of it, and fx_tempo does the 24) */
    int v = prj.fx_p[FXE_DEL][FXP_TIME_L + side];
    int q = 16 * (v >> 4) + (v & 15);                   /* beats and sixteenths of a beat, in sixteenths of a beat */
    if (!q) { time_cut[side] = 0; return 1; }           /* TIME 00 is not nothing: it is the shortest tap */
    int64_t f = ((int64_t)bf * q) >> 4;
    if (f < 1) { time_cut[side] = 0; return 1; }
    time_cut[side] = f > FXD_LN - 2;
    return time_cut[side] ? FXD_LN - 2 : (int)f;
}

static void fx_derive(void)
{
    if (!SIN) SIN = snd_sin_tab();
    for (int s = 0; s < 2; s++) d_n[s] = time_frames(s);
    /* the chorus 0.25 .. 3.4 Hz; the flanger and the phaser, whose sweeps want to be slower, from 0.125 Hz. (Both
     * started at 0.03 Hz: at the defaults a chorus whose pitch swung a quarter of a cent -- a comb standing still,
     * "the chorus seemed off" -- and a sweep of 10-30 s, a flanger or a phaser that "did nothing", 2026-11-29) */
    lfo_step[0] = lfo_rate(prj.fx_p[FXE_MOD][FXP_FREQ], prj.fx_p[FXE_MOD][FXP_TYPE] == MX_CHORUS ? 64 : 32);
    /* SIZE: the room, as a share of a line's longest read -- half at 00 (a room), all of it at FF (a hall). The
     * lines walk to the target a frame a sample, so turning it is a glide and not a click. */
    int sz = prj.fx_p[FXE_REV][FXP_SIZE];
    for (int i = 0; i < 8; i++) rv_len_t[i] = RV_MAX[i] / 2 + (RV_MAX[i] / 2 * sz) / 255;
    /* DECAY: the network's feedback. The Hadamard mixing below keeps the network's energy (it is scaled by
     * 1/sqrt(8), not 1/8), so the loop's gain IS this number and the tail is a property of it. The table is its
     * Q15 value for a tail measured in seconds -- 0.15 s at 00 to about 9 s at FF, at a line of 1,600 frames;
     * SIZE moves the tail with it, as a real room's does. Capped below unity: the damping takes the rest. */
    static const uint16_t TAB[17] = { 8140, 13714, 21444, 29986, 37111, 44327, 49295, 53205, 56045,
                                      58139, 59611, 60721, 61561, 62202, 62661, 63013, 63279 };
    int d = prj.fx_p[FXE_REV][FXP_DECAY];
    int i0 = d >> 4, i1 = i0 + 1 > 16 ? 16 : i0 + 1;
    rv_fb = TAB[i0] + ((TAB[i1] - TAB[i0]) * (d & 15)) / 16;
    /* SHIMMER: up to .35 of the tail put back an octave up (run_rev). What it adds is room the loop no longer
     * has, so the feedback is held under .97 / (1 + the shimmer's gain): at most DECAY's own, and the loop's whole
     * gain under .97 however both are set. (It was added with nothing taken out -- .67 of a line into four, a
     * gain of 2.7 -- and from SHIMMER 30 or so at a long DECAY the loop gain passed one: a tail that never ended,
     * held at -6 dBFS by the lines' clamp, 2026-11-29.) A long DECAY with a heavy SHIMMER rings about as long as
     * DECAY 70 does, the octaves going up through it. */
    rv_shim = (prj.fx_p[FXE_REV][FXP_SHIM] * 22938) / 255;
    {
        int32_t cap = (int32_t)(((int64_t)63570 << 16) / (65536 + rv_shim));   /* .97 / (1 + s), Q16 */
        rv_fbs = rv_fb < cap ? rv_fb : cap;
    }
    lfo_step[1] = lfo_rate(prj.fx_p[FXE_REV][FXP_FREQ], 4);       /* .016 .. 3.3 Hz, the same curve */
}

void fx_settings(void) { derive_req = 1; }
void fx_freeze(int on) { rv_freeze = (uint8_t)(on != 0); }

/* The settings are the song's, and the song can change under the sound: a save loaded, a NEW, the page's knobs.
 * Rather than trusting every one of those paths to remember a hook, fx_run compares the bytes it works from with
 * what they were last block (33 compares, nothing beside a block's work) and re-derives when any moved. A page
 * that edits prj.fx_p is enough; no caller has to know this happens. */
static uint8_t fx_cache[FXE_COUNT][FXP_COUNT];
static void fx_check(void)
{
    if (memcmp(fx_cache, prj.fx_p, sizeof fx_cache)) {
        memcpy(fx_cache, prj.fx_p, sizeof fx_cache);
        fx_derive();
    }
}

void fx_init(void)
{
    memset(dly_l, 0, sizeof dly_l); memset(dly_r, 0, sizeof dly_r);
    memset(mod_l, 0, sizeof mod_l); memset(mod_r, 0, sizeof mod_r);
    memset(rv_mem, 0, sizeof rv_mem); memset(shim, 0, sizeof shim);
    memset(m_ap, 0, sizeof m_ap); memset(rv_lp, 0, sizeof rv_lp);
    memset(rv_wp, 0, sizeof rv_wp); memset(sh_wp, 0, sizeof sh_wp); memset(sh_rp, 0, sizeof sh_rp);
    memset(rv_ap0, 0, sizeof rv_ap0); memset(rv_ap1, 0, sizeof rv_ap1); memset(rv_ap2, 0, sizeof rv_ap2);
    memset(rv_api, 0, sizeof rv_api);
    sh_rp[1] = FXS_LN / 4;                             /* the sides a quarter of a cycle apart: not one grain */
    d_wp = m_wp = 0; d_dmp[0] = d_dmp[1] = 0; m_prev[0] = m_prev[1] = 0;
    lfo_ph[0] = lfo_ph[1] = 0; peak[0] = peak[1] = peak[2] = 0; active = 0;
    for (int e = 0; e < FXE_COUNT; e++) raw_pk[e] = idle_left[e] = 0;
    memset(rev_in, 0, sizeof rev_in); memset(rev_out, 0, sizeof rev_out);   /* (at start-up: nothing is on core 2) */
    rev_posted = rev_sent_prev = 0;
    rv_freeze = 0;
    fx_derive();
    memcpy(fx_cache, prj.fx_p, sizeof fx_cache);
    for (int i = 0; i < 8; i++) rv_len[i] = rv_len_t[i];
}

void fx_tempo(uint32_t tick_frames_q8)
{
    beat_q8 = tick_frames_q8 * 24;
    for (int s = 0; s < 2; s++) d_n[s] = time_frames(s);
}

void fx_send_clear(void) { memset(fx_send, 0, sizeof fx_send); }

int fx_delay_frames(int e, int side) { return (e == FXE_DEL && side >= 0 && side <= 1) ? time_frames(side) : 0; }
int fx_delay_ms(int e, int side) { return (int)((int64_t)fx_delay_frames(e, side) * 1000 / PLAT_RATE); }
/* 1 when a TIME is longer than the line: the echo is the longest the RAM holds, not what the byte asks for. Asked
 * after fx_delay_frames or fx_delay_ms, which are what refresh it. */
int fx_delay_cut(int e, int side) { return (e == FXE_DEL && side >= 0 && side <= 1) ? time_cut[side] : 0; }
uint32_t fx_active(void) { return active; }

/* ---- DELAY: ping-pong ----
 * What a line holds is heard in its own channel; what is written into a line is the OTHER channel's send plus its
 * own feedback. So a send into the left is heard at left as the dry (in the mix, from the voice), comes back from
 * the left line after TIME L, is written into the right line by the crossing, and answers from the right after
 * TIME R: the repeats walk across and back. Two different times is what makes it limp instead of tick.
 * The dry is not passed through -- the voice already put it in the mix; an effect only ever adds. */
static PLAT_C2 void run_delay(int w, int chain_n)
{
    int fb = prj.fx_p[FXE_DEL][FXP_FB];
    int nl = d_n[0], nr = d_n[1];
    for (int i = 0; i < SND_BLOCK; i++) {
        int pl = d_wp - nl; if (pl < 0) pl += FXD_LN;
        int pr = d_wp - nr; if (pr < 0) pr += FXD_LN;
        int32_t tl = dly_l[pl], tr = dly_r[pr];
        /* the way round darkens a little (a one-pole), so a long tail loses its top instead of buzzing */
        d_dmp[0] += ((tr - d_dmp[0]) * 112) >> 8;
        d_dmp[1] += ((tl - d_dmp[1]) * 112) >> 8;
        int32_t wl = fx_send[FXE_DEL][2 * i + 1] + ((d_dmp[0] * fb) >> 8);
        int32_t wr = fx_send[FXE_DEL][2 * i] + ((d_dmp[1] * fb) >> 8);
        dly_l[d_wp] = (int16_t)clamp16(wl);
        dly_r[d_wp] = (int16_t)clamp16(wr);
        if (++d_wp >= FXD_LN) d_wp = 0;
        int32_t ol, or_;
        widen(tl, tr, w, &ol, &or_);
        wet[2 * i] = ol; wet[2 * i + 1] = or_;
        if (chain_n) { chain[2 * i] += (ol * chain_n) >> 8; chain[2 * i + 1] += (or_ * chain_n) >> 8; }
    }
}

/* ---- MOD FX: chorus, flanger, phaser ----
 * Chorus and flanger read one line whose length the LFO swings; they differ in how far it swings, how far off it
 * reads, and whether its own output comes back in -- the flanger's comb is the point of it. The phaser has no
 * line at all: four all-pass stages a channel with their pole swept, whose notches travel through the sound.
 * Either way the two channels are swung in opposite, so the effect opens across the field. */
static PLAT_C2 void run_mod(int chain_n)
{
    int type = prj.fx_p[FXE_MOD][FXP_TYPE];
    int dep = prj.fx_p[FXE_MOD][FXP_DEPTH];
    int w = prj.fx_p[FXE_MOD][FXP_WIDTH];
    if (type == MX_PHASER) {
        /* The stages' coefficient, Q15: y = a(x - y[n-1]) + x[n-1] turns a quarter of a cycle at the frequency
         * where a = (tan(w/2) - 1) / (tan(w/2) + 1) -- negative, for anything under a quarter of the rate: -.749 at
         * 2 kHz, -.972 at 200 Hz. Four stages, summed with the dry, notch where they have turned half a cycle, so
         * the sweep from 2 kHz down (DEPTH FF: to 200 Hz) is where the notches travel. (It swept 0 .. +.73, which
         * puts them at 11 kHz and above: a phaser that did nothing anyone could hear, and DEPTH read by nobody) */
        const int32_t span = (7209 * dep) / 255;         /* -.749 .. -.972, as far as DEPTH says */
        for (int i = 0; i < SND_BLOCK; i++) {
            int32_t v = lfo(0);
            int32_t a = ((v + 32768) * span) >> 16;      /* 0 .. span */
            int32_t res[2];
            for (int c = 0; c < 2; c++) {
                int32_t aa = -24547 - (c ? a : span - a);   /* the sides' notches on the way past each other */
                int32_t x = fx_send[FXE_MOD][2 * i + c], dry = x;
                for (int s = 0; s < 4; s++) {
                    /* y = a(x - y[n-1]) + x[n-1]: an all-pass, its phase the thing that moves (64 bits: a stage's
                     * output can pass full scale for a while, and twice that times 31,756 does not fit 32) */
                    int32_t y = (int32_t)(((int64_t)(x - m_ap[c][s][0]) * aa) >> 15) + m_ap[c][s][1];
                    m_ap[c][s][0] = y; m_ap[c][s][1] = x;
                    x = y;
                }
                /* the swept less the dry, halved: with the instrument's own dry beside it in the mix that is
                 * (dry + swept) / 2, the phaser, notched to nothing where the stages have turned half a cycle (at
                 * a send as loud as the dry; shallower as the send is turned down, as any send). Heard alone, DRY
                 * 00, it is the same sweep as peaks. (It was dry and swept summed in the wet, and the instrument's
                 * dry added on top left notches 6 dB deep at best) */
                res[c] = (x - dry) >> 1;
            }
            int32_t ol, or_;
            widen(res[0], res[1], w, &ol, &or_);
            wet[2 * i] = ol; wet[2 * i + 1] = or_;
            if (chain_n) { chain[2 * i] += (ol * chain_n) >> 8; chain[2 * i + 1] += (or_ * chain_n) >> 8; }
        }
        return;
    }
    int fl = type == MX_FLANGER;
    /* frames away and how far it swings: the flanger 0.2 ms + up to 5 (DEPTH FF), its comb's notches swept from
     * 2.8 kHz apart to 100 Hz -- the jet; the chorus 5 ms + up to 6, the classic ensemble's ground -- a swing of
     * ±3 ms at a fraction of a Hertz is several cents of pitch, which is the chorus. (The flanger swung 0.55 -
     * 1 ms, its notches moving inside an octave up top; the chorus ±1.1 ms at most, at DEPTH 40 a quarter of a
     * millisecond: both nearly still, 2026-11-29) */
    int base = fl ? 8 : 220;
    int full = fl ? 220 : 264;
    int fb = fl ? 19660 : 0;                             /* the flanger's comb (.6); a chorus has none */
    if (base + full >= FXM_LN - 2) { base = FXM_LN - 3 - full; }   /* (never: both kinds are far inside) */
    for (int i = 0; i < SND_BLOCK; i++) {
        int32_t v = lfo(0), rw[2];
        for (int c = 0; c < 2; c++) {
            int32_t off = (base << 8) + swing(dep, full, c ? -v : v);
            int d = (int)(off >> 8);
            if (d < 1) d = 1; if (d > FXM_LN - 2) d = FXM_LN - 2;
            int p = m_wp - d; if (p < 0) p += FXM_LN;
            int pv = p - 1; if (pv < 0) pv += FXM_LN;    /* the neighbour a frame further back (older): the line is
                                                            written upward, so that is p - 1. (It was p + 1, the
                                                            NEWER one: each time the swing crossed a whole frame the
                                                            read jumped two, a click many times a second -- the
                                                            chorus sounded like distortion) */
            int f = (int)(off & 255);
            int16_t *buf = c ? mod_r : mod_l;
            int32_t a = buf[p], b = buf[pv];
            rw[c] = a + (((b - a) * f) >> 8);            /* the line, read where the swing says */
            /* what goes into the line is the send plus the last sample's wet back through the comb (0 for a
             * chorus, so a chorus writes its send and nothing else) */
            int32_t wr = fx_send[FXE_MOD][2 * i + c] + q15(m_prev[c], fb);
            buf[m_wp] = (int16_t)clamp16(wr);
            m_prev[c] = rw[c];
        }
        if (++m_wp >= FXM_LN) m_wp = 0;
        int32_t ol, or_;
        widen(rw[0], rw[1], w, &ol, &or_);
        wet[2 * i] = ol; wet[2 * i + 1] = or_;
        if (chain_n) { chain[2 * i] += (ol * chain_n) >> 8; chain[2 * i + 1] += (or_ * chain_n) >> 8; }
    }
}

/* ---- REVERB: a feedback delay network ----
 * Eight lines, four a side. Their outputs go through an 8x8 Hadamard mixing -- its butterfly, scaled by
 * 1/sqrt(8), which neither grows nor shrinks the network -- and back into the lines at DECAY's gain, damped on
 * the way round. A line's read swings a little (MOD DEPTH, MOD FREQ), which is what keeps the tail from ringing:
 * lines of fixed length ring, moving ones do not. A side's output is its four lines summed. SHIMMER takes the
 * circulating signal and puts it back an octave up. */
enum { RV_SWING_ROOM = 8 };              /* frames short of a line's length its read sits: the swing (6 at most) and
                                         * the older neighbour stay inside the line */
static inline PLAT_C2 int32_t rvl_read(int i, int32_t off_q8)     /* Q8 frames back from the line's write head */
{
    int len = rv_len[i];
    int32_t p = (int32_t)rv_wp[i] - (off_q8 >> 8);
    while (p < 0) p += len;
    while (p >= len) p -= len;
    int32_t f = off_q8 & 255;
    int b = RV_BASE[i];
    /* The neighbour is the one a frame further back (older): the line is written upward, so p - 1. The caller
     * keeps off under the line's length (run_rev: the swing rides below len - 1), so p - 1 never wraps round to
     * the newest frame. (It read len + the swing once, past the line's start, which wrapped to the frames just
     * written -- the modulated lines answered in 1-6 frames, not hundreds -- and p + 1, the newer neighbour,
     * which hid that and made the swing jump two frames at each whole one: a click a crossing in the tail.) */
    int q = p - 1; if (q < 0) q += len;
    int32_t a = rv_mem[b + p], o = rv_mem[b + q];
    return a + (int32_t)(((o - a) * f + 128) >> 8);     /* (rounded: in the loop, a floor is a DC) */
}

/* the right side's all-passes: y = -g x + x[n-D] + g y[n-D], g = 1/2; lengths mutually prime and short (2-8 ms),
 * so they smear phase without being heard as echoes */
static inline PLAT_C2 int32_t ap_step(int16_t *line, int n, uint16_t *ix, int32_t x)
{
    int32_t d = line[*ix];                       /* x[n-D] + g y[n-D], stored as w[n-D] (the one-delay form) */
    int32_t w = x + rz(d, 1);                    /* w = x + g w[n-D] (toward zero: its own loop, as run_rev's) */
    int32_t y = d - rz(w, 1);                    /* y = w[n-D] - g w */
    line[*ix] = (int16_t)clamp16(w);
    if (++*ix >= n) *ix = 0;
    return y;
}
static PLAT_C2 int32_t rv_allpass(int32_t x)
{
    x = ap_step(rv_ap0, RV_AP0, &rv_api[0], x);
    x = ap_step(rv_ap1, RV_AP1, &rv_api[1], x);
    return ap_step(rv_ap2, RV_AP2, &rv_api[2], x);
}

static PLAT_C2 void run_rev(void)
{
    int w = prj.fx_p[FXE_REV][FXP_WIDTH];
    int dep = prj.fx_p[FXE_REV][FXP_DEPTH];
    const int frz = rv_freeze;
    const int32_t fb = frz ? 65536 : rv_fbs;            /* (frozen: the Hadamard mix keeps the energy, and the
                                                         * write rounds to nearest: held, neither sinking nor
                                                         * growing) */
    for (int i = 0; i < SND_BLOCK; i++) {
        int32_t lp[8], mx[8];
        int32_t v = lfo_par(1);
        for (int n = 0; n < 8; n++) {
            if (rv_len[n] < rv_len_t[n]) rv_len[n]++;
            else if (rv_len[n] > rv_len_t[n]) rv_len[n]--;
            /* two lines a side take the swing, the other two keep their length: enough to move the modes apart
             * without wobbling the whole network (which is a chorus, not a room) */
            int32_t mod = (n & 3) == 1 ? swing(dep, 6, v) : ((n & 3) == 3 ? swing(dep, 4, -v) : 0);
            int32_t d = rvl_read(n, ((int32_t)(rv_len[n] - RV_SWING_ROOM) << 8) + mod);   /* (inside the line) */
            /* the damping: a one-pole of about 3.5 kHz, so the top of the tail goes first, as a room's does */
            /* (Q8, d * 256 * 112/256 + state * 144/256: a line at full scale is 8.4e6, times 144 1.2e9 -- 32 bits) */
            if (frz) rv_lp[n] = d * 256;
            else rv_lp[n] = d * 112 + rz(rv_lp[n] * 144, 8);
            lp[n] = mx[n] = rv_lp[n];
        }
        /* the butterfly, on the Q8 states as they are: eight full-scale lines in step sum to 6.7e7, inside 32 bits.
         * Its 1/sqrt 8 (which makes it lossless) is folded into the feedback's product below, so the mix itself
         * loses nothing to rounding. (It once multiplied the sums by 23,170 in 32 bits -- 6e9, which UBSan caught
         * at DECAY FF -- and then scaled each input instead, a count's cut on each, a trip) */
        for (int s = 1; s < 8; s <<= 1)                  /* the butterfly */
            for (int n = 0; n < 8; n += s << 1)
                for (int k = 0; k < s; k++) {
                    int32_t a = mx[n + k], b = mx[n + k + s];
                    mx[n + k] = a + b; mx[n + k + s] = a - b;
                }

        /* The shimmer: the tail read a second time at twice the rate -- an octave up -- and put back into the
         * network, where the room then diffsuses it. Two taps a half-line apart, crossfaded over that half with
         * a triangular window (their weights always sum to one), so a grain hands over at full weight instead of
         * clicking.
         * The octave is the read position GAINING on the write head: it advances two frames an input frame while
         * the head advances one, so the distance between them shrinks by a frame a frame and two of the tail's
         * frames are spent for every one written. Ramping that distance the other way -- which is what this did
         * first, `r += 2` subtracted from the head -- walks backwards through the tail at 1x: a reverse reverb.
         * It measures as louder-but-no-brighter, which is how it was caught. */
        int32_t sh[2] = { 0, 0 };
        const int sh_on = rv_shim && !frz;
        if (sh_on) {
            for (int c = 0; c < 2; c++) {
                shim[c][sh_wp[c]] = (int16_t)clamp16(rz(lp[c * 4 + 3], 8));
                int a = sh_rp[c], b = a + FXS_HALF; if (b >= FXS_LN) b -= FXS_LN;
                int u = a < FXS_HALF ? a : FXS_LN - 1 - a;      /* up then down: this tap's window */
                int32_t g = (shim[c][a] * u + shim[c][b] * (FXS_HALF - 1 - u)) / FXS_HALF;
                sh[c] = g;                              /* (its share: the crossfade, below) */
                int na = a + 2; if (na >= FXS_LN) na -= FXS_LN;
                sh_rp[c] = (uint16_t)na;
                if (++sh_wp[c] >= FXS_LN) sh_wp[c] = 0;
            }
        }
        /* what was sent, RV_HEAD bits down (rounded): the network's scale */
        int32_t il = frz ? 0 : (rev_in[2 * i] + (1 << (RV_HEAD - 1))) >> RV_HEAD;
        int32_t ir = frz ? 0 : (rev_in[2 * i + 1] + (1 << (RV_HEAD - 1))) >> RV_HEAD;
        /* which of the butterfly's outputs goes back into which line: each side two of its sums and two of its
         * differences. In order, the last stage put the left lines' plus the right's into lines 0-3 and their
         * minus into 4-7 -- and for a sound in the middle, where the two sides carry much the same, the left fed
         * itself twice over and the right next to nothing: the tail leaned left by 2 dB. (A permutation of an
         * orthogonal mix is still orthogonal: nothing gained or lost.) */
        static const uint8_t RV_FEED[8] PLAT_C2_RO = { 0, 4, 1, 5, 2, 6, 3, 7 };
        /* DECAY's gain and the mix's 1/sqrt 8 in one, Q17: 23,170 . 65,536 is 1.5e9, and frozen (fb 1) it is
         * 46,340, 1/sqrt 8 exactly to a part in 50,000 */
        const int32_t gq = (23170 * fb) >> 15;
        for (int n = 0; n < 8; n++) {
            int32_t in = n < 4 ? il : ir;
            /* SHIMMER: the octave-up read at its gain, halved -- a side's read goes into its four lines, and four
             * halves have the power of one whole. The read has at most the power of the line it was taken from,
             * which is not more than the mix's, so the two together are at most (1 + s) of the mix: what rv_fbs
             * makes room for. In the mix's own terms (Q8, before its 1/sqrt 8): a count of the read is
             * 256 . sqrt 8 = 724, halved 362. */
            int32_t fed = mx[RV_FEED[n]];
            if (sh_on) fed += (int32_t)(((int64_t)(sh[n < 4 ? 0 : 1] * 362) * rv_shim) >> 16);
            /* the feedback at its gain, back to whole counts: the loop's one cut (toward zero, as rz). In 64 bits
             * (6.7e7 . 46,340). It was clamped to full scale first to make it fit 32 -- a hard clip inside the loop,
             * now the knee's to bend */
            int64_t bk = (int64_t)fed * gq;
            /* Frozen, to nearest instead: the loop is lossless then, and a cut toward zero, a count a trip, bled
             * the held tail to silence in seconds (a floor, before, raised it 14 dB in 20 s). To nearest it holds;
             * a few counts left going round are what XRZ is for, and the knee bounds them */
            int32_t back = frz ? (int32_t)((bk + ((int64_t)1 << 24)) >> 25)
                               : (int32_t)(bk >= 0 ? bk >> 25 : -((-bk) >> 25));
            rv_mem[RV_BASE[n] + rv_wp[n]] = (int16_t)rv_knee(in + back);   /* (the knee is at most 32,767) */
            if (++rv_wp[n] >= rv_len[n]) rv_wp[n] = 0;
        }
        /* The two sides: all eight lines summed for the left, and the same through three all-passes for the
         * right. An all-pass moves phase and never level, so a held note is as loud on both sides whatever its
         * pitch, while the phase keeps them apart enough to be wide (WIDTH, below, then sets how wide). Four
         * lines a side, as it was, gave each side its own lines' modes: a held note on one side's mode and
         * between the other's leaned the tail as far as 12 dB one way or the other, as its pitch fell. */
        int32_t l = (lp[0] + lp[1] + lp[2] + lp[3] + lp[4] + lp[5] + lp[6] + lp[7] + 1024) >> 11;   /* (Q8 /8) */
        l = l * 181 >> 7;                                /* (x sqrt 2: eight uncorrelated lines /8 are a sqrt 2 under
                                                         * four /4, so the room keeps its level) */
        int32_t r = rv_allpass(l);
        int32_t ol, or_;
        widen(l, r, w, &ol, &or_);
        rev_out[2 * i] = ol; rev_out[2 * i + 1] = or_;   /* (its own: core 1 uses wet meanwhile) */
    }
}

/* ---- the block ---- */
static PLAT_C2 void mix_return(int32_t *lr, int e, uint32_t g)   /* g: the return's gain, Q16 (the mixer's taper) */
{
    int32_t pk = 0, rk = 0;
    for (int i = 0; i < 2 * SND_BLOCK; i++) {
        int32_t w = wet[i];
        int32_t s = (int32_t)(((int64_t)w * g) >> 16);   /* (64-bit: a wet past full scale at FF overflowed) */
        lr[i] += s;
        wet[i] = 0;
        int32_t a = s < 0 ? -s : s, b = w < 0 ? -w : w;
        if (a > pk) pk = a;
        if (b > rk) rk = b;
    }
    peak[e] = pk;
    raw_pk[e] = rk;
}

/* The reverb's block, on core 2 (plat_c2_post; or on core 1, at once, when core 2 is not taking the half): rev_in
 * in, rev_out out at the return's volume, the peaks for core 1's bookkeeping. Core 1 adds rev_out into the next
 * block (a block's lag, 1.45 ms, under a reverb's own predelay). */
static PLAT_C2 void pl_c2_job(uint32_t j)
{
    (void)j;
    run_rev();
    int32_t pk = 0, rk = 0;
    for (int i = 0; i < 2 * SND_BLOCK; i++) {
        /* the network's scale back to the mix's (RV_HEAD), at the return's volume: one shift */
        int32_t w = rev_out[i] * (1 << RV_HEAD);
        int32_t s = (int32_t)(((int64_t)w * rev_g) >> 16);   /* (64-bit: the tail can pass full scale -- UBSan, 2026-11-25) */
        rev_out[i] = s;
        int32_t a = s < 0 ? -s : s, b = w < 0 ? -w : w;
        if (a > pk) pk = a;
        if (b > rk) rk = b;
    }
    peak[FXE_REV] = pk;
    raw_pk[FXE_REV] = rk;
}

/* One block of the three, in core 2's room (RAM, plat.h): run from the flash it took a third of the FM-1's core
 * (2026-11-24). Core 1 calls it there through PLAT_FAR. g: the returns' gains (Q16); the sends it found, bit e. */
static uint32_t returns_g[FXE_COUNT];
static PLAT_C2 uint32_t fx_blocks(int32_t *lr)
{
    c2_memset(wet, 0, sizeof wet); c2_memset(chain, 0, sizeof chain);
    /* the sends are held to the scale the lines can hold, so nothing downstream has to guess how loud it is */
    for (int e = 0; e < FXE_COUNT; e++)
        for (int i = 0; i < 2 * SND_BLOCK; i++) fx_send[e][i] = clamp16(fx_send[e][i]);
    uint32_t sent = 0;
    for (int e = 0; e < FXE_COUNT; e++)
        for (int i = 0; i < 2 * SND_BLOCK; i++) if (fx_send[e][i]) { sent |= 1u << e; break; }

    /* An effect with nothing sent to it and nothing left in it is not run (it took a third of the FM-1's core
     * with every send at 00, 2026-11-24). "Nothing left": its wet, before the return's volume, under -66 dB for
     * a whole line's length -- by then everything its lines hold was written from silence, so starting it again
     * later brings back nothing audible. (Not the return's peak: a return turned down would freeze a tail.) */
    if ((sent & (1u << FXE_MOD)) || idle_left[FXE_MOD] > 0) {
        run_mod(prj.fx_p[FXE_MOD][FXP_RSEND]); mix_return(lr, FXE_MOD, returns_g[FXE_MOD]);
    } else {
        peak[FXE_MOD] = raw_pk[FXE_MOD] = 0;
        lfo_ph[0] += lfo_step[0] * SND_BLOCK;            /* (its LFO keeps time: it starts again where it would be) */
    }
    if ((sent & (1u << FXE_DEL)) || idle_left[FXE_DEL] > 0) {
        run_delay(prj.fx_p[FXE_DEL][FXP_WIDTH], prj.fx_p[FXE_DEL][FXP_RSEND]);
        mix_return(lr, FXE_DEL, returns_g[FXE_DEL]);
    } else peak[FXE_DEL] = raw_pk[FXE_DEL] = 0;
    for (int i = 0; i < 2 * SND_BLOCK; i++) {            /* what the two sent on is the reverb's too: its input */
        rev_in[i] = clamp16(fx_send[FXE_REV][i] + chain[i]);
        if (chain[i]) sent |= 1u << FXE_REV;
    }
    return sent;
}

void fx_run(int32_t *lr)
{
    /* the reverb's block before this one: done (core 2), its return into this block, its bookkeeping. Only then
     * may anything it reads change (the settings below) */
    if (rev_posted) { plat_c2_wait(); rev_posted = 0; }
    for (int i = 0; i < 2 * SND_BLOCK; i++) { lr[i] += rev_out[i]; rev_out[i] = 0; }
    const int32_t rev_hold = RV_L7 + FXS_LN + 3 * SND_BLOCK;   /* (the longest line, the shimmer's) */
    if (rev_sent_prev || raw_pk[FXE_REV] > 16) idle_left[FXE_REV] = rev_hold;
    else if (idle_left[FXE_REV] > 0) idle_left[FXE_REV] -= SND_BLOCK;
    uint32_t a = rev_sent_prev || peak[FXE_REV] > 16 ? 1u << FXE_REV : 0;
    peak[FXE_REV] -= peak[FXE_REV] >> 4;

    if (derive_req) { derive_req = 0; fx_derive(); }
    fx_check();
    returns_g[FXE_MOD] = VOL_DB_Q16[prj.vol_cho];
    returns_g[FXE_DEL] = VOL_DB_Q16[prj.vol_del];
    rev_g = VOL_DB_Q16[prj.vol_rev];
    uint32_t sent = PLAT_FAR(fx_blocks)(lr);            /* MOD FX and DELAY here; the reverb's input made */
    rev_sent_prev = (sent >> FXE_REV) & 1;
    if (rev_sent_prev || idle_left[FXE_REV] > 0) {
        rev_posted = 1;
        plat_c2_post(pl_c2_job, 0);
    } else {
        peak[FXE_REV] = raw_pk[FXE_REV] = 0;
        lfo_ph[1] += lfo_step[1] * SND_BLOCK;
    }

    const int32_t hold[2] = { FXM_LN + SND_BLOCK, (d_n[0] > d_n[1] ? d_n[0] : d_n[1]) + 2 * SND_BLOCK };
    for (int e = 0; e < 2; e++) {                        /* MOD FX, DELAY */
        if ((sent & (1u << e)) || raw_pk[e] > 16) idle_left[e] = hold[e];
        else if (idle_left[e] > 0) idle_left[e] -= SND_BLOCK;
        if ((sent & (1u << e)) || peak[e] > 16) a |= 1u << e;   /* doing something: fed now, or still ringing */
        peak[e] -= peak[e] >> 4;                         /* the meter falls, in about a second */
    }
    active = a;
}
