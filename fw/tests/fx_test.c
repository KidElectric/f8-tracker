/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The three send effects, measured. Each effect is fed on its own (fx_send filled, fx_run called over a silent
 * mix), so what comes out is that effect's doing and nothing else's; then one test goes through the whole path --
 * an instrument that sends into the reverb, and the tail heard after the voice is gone.
 *
 * What is asserted is what the effects claim to be: a delay whose echo waits the number of beats its TIME says,
 * in the other channel; a feedback that repeats and stays bounded however it is set; a reverb whose tail grows
 * with DECAY and with SIZE and never runs away; a MOD FX that actually moves with DEPTH (a swing that multiplied
 * itself to nothing once passed every test here, so DEPTH 00 against DEPTH FF is asserted on purpose); and a
 * WIDTH that means mono at 00. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include "plat.h"
#include "app.h"
#include "seq/model.h"
#include "seq/player.h"
#include "snd/voice.h"
#include "snd/tables.h"
#include "fx/fx.h"

static uint32_t now_ms;
uint32_t plat_ms(void) { return now_ms; }
uint32_t plat_us(void) { return now_ms * 1000u; }
void plat_input(plat_input_t *in) { memset(in, 0, sizeof *in); }
uint32_t plat_notes(void) { return 0; }
void plat_led(int id, uint8_t level) { (void)id; (void)level; }
void plat_lcd_rows(int y, int h, const uint16_t *px) { (void)y; (void)h; (void)px; }
int plat_screen_lost(void) { return 0; }
void plat_cpu(plat_cpu_t *c, int reset) { memset(c, 0, sizeof *c); (void)reset; }
void plat_output(int mono, int db) { (void)mono; (void)db; }
void plat_usb_gain(int db) { (void)db; }
const uint8_t *plat_flash_ptr(uint32_t a) { (void)a; return 0; }
int plat_flash_read(uint32_t a, void *d, uint32_t n) { (void)a; (void)d; (void)n; return -1; }
int plat_flash_erase(uint32_t a) { (void)a; return -1; }
int plat_flash_prog(uint32_t a, const void *s, uint32_t n) { (void)a; (void)s; (void)n; return -1; }
uint32_t plat_fw_end(void) { return 0x50000; }
int plat_sysex_send(const uint8_t *m, uint32_t n) { (void)m; (void)n; return 0; }
int plat_battery(void) { return -1; }
void plat_fault(const char *why) { fprintf(stderr, "FAULT: %s\n", why); exit(2); }

static int fails, checks;
static void ok(int cond, const char *what, long got, long want)
{
    checks++;
    if (cond) return;
    fails++;
    printf("  FAIL %s (got %ld, want %ld)\n", what, got, want);
}
#define OK(cond, what) ok((cond), (what), 0, 0)
#define CLOSE(got, want, tol, what) ok((long)(got) - (long)(want) <= (tol) && (long)(want) - (long)(got) <= (tol), \
                                       (what), (long)(got), (long)(want))

/* ---- driving one effect ---- */
static int32_t *out;                     /* the mix the effects are added to: zero, so what is there is the return */
static int32_t *cur;                     /* what win/first_above/last_above read: `out`, or the voice's mix in 12 */
static int blocks;
#define OUTFR (4 * 44100)                /* frames of stereo mix the test can hold: 4 s */

static void room(int nblocks)
{
    if ((long)nblocks * SND_BLOCK > OUTFR) {
        printf("  test bug: %d blocks is more than the %d-frame buffer\n", nblocks, OUTFR);
        exit(2);
    }
}

static void fx_start(void)
{
    fx_init();
    prj.vol_cho = prj.vol_del = prj.vol_rev = 0xFF;      /* the returns open: what follows is about the DSP */
    /* TIME a beat a side, a middling feedback: a known starting point every test below moves from */
    prj.fx_p[FXE_DEL][FXP_TIME_L] = prj.fx_p[FXE_DEL][FXP_TIME_R] = 0x10;
    prj.fx_p[FXE_DEL][FXP_FB] = 0x60;
    prj.fx_p[FXE_DEL][FXP_WIDTH] = 0xFF;                 /* each side its own, so L/R tests can tell them apart */
    prj.fx_p[FXE_MOD][FXP_TYPE] = MX_CHORUS;
    prj.fx_p[FXE_MOD][FXP_DEPTH] = 0x40; prj.fx_p[FXE_MOD][FXP_FREQ] = 0x40;
    prj.fx_p[FXE_MOD][FXP_WIDTH] = 0xFF;
    prj.fx_p[FXE_REV][FXP_SIZE] = 0x80; prj.fx_p[FXE_REV][FXP_DECAY] = 0x80;
    prj.fx_p[FXE_REV][FXP_WIDTH] = 0xFF;
    fx_settings();
}

/* n blocks, the impulse (amp, amp) into the send at the first frame; the mix, frame by frame, into `out` */
static uint32_t ever_active;              /* what fx_active said in any block of the last impulse() */
static void impulse(int e, int n, int32_t amp, int left_only)
{
    room(n);
    blocks = n;
    cur = out;
    ever_active = 0;
    memset(out, 0, (size_t)n * SND_BLOCK * 2 * 4);
    for (int b = 0; b < n; b++) {
        fx_send_clear();
        if (b == 0) {
            fx_send[e][0] = amp;
            if (!left_only) fx_send[e][1] = amp;
        }
        fx_run(out + (size_t)b * SND_BLOCK * 2);
        ever_active |= fx_active();
    }
}

/* a steady tone into one effect, for the tests that need a sound rather than a click */
static void tone(int e, int n, int hz, int amp)
{
    room(n);
    blocks = n;
    cur = out;
    memset(out, 0, (size_t)n * SND_BLOCK * 2 * 4);
    for (int b = 0; b < n; b++) {
        fx_send_clear();
        for (int i = 0; i < SND_BLOCK; i++) {
            long at = (long)b * SND_BLOCK + i;
            /* a square: the loudest thing of that pitch, so an effect that can grow would show it */
            int32_t s = ((at * hz * 2) / PLAT_RATE) & 1 ? amp : -amp;
            fx_send[e][2 * i] = s; fx_send[e][2 * i + 1] = s;
        }
        fx_run(out + (size_t)b * SND_BLOCK * 2);
    }
}

/* one partial, so that anything at twice the pitch can only have come from the shimmer */
static void sine(int e, int n, double hz, double amp)
{
    room(n);
    blocks = n;
    cur = out;
    memset(out, 0, (size_t)n * SND_BLOCK * 2 * 4);
    for (int b = 0; b < n; b++) {
        fx_send_clear();
        for (int i = 0; i < SND_BLOCK; i++) {
            long at = (long)b * SND_BLOCK + i;
            int32_t v = (int32_t)(amp * sin(2.0 * 3.14159265358979 * hz * at / PLAT_RATE));
            fx_send[e][2 * i] = v; fx_send[e][2 * i + 1] = v;
        }
        fx_run(out + (size_t)b * SND_BLOCK * 2);
    }
}

static void win(int from, int to, int32_t *peak, long *sum)   /* over both channels */
{
    *peak = 0; if (sum) *sum = 0;
    if (to > OUTFR) to = OUTFR;
    for (int i = from * 2; i < to * 2; i++) {
        int32_t a = cur[i] < 0 ? -cur[i] : cur[i];
        if (a > *peak) *peak = a;
        if (sum) *sum += a;
    }
}

/* the last frame at which the mix is still above `thr` (of the first window's peak), both channels */
static int last_above(int thr, int n)
{
    int last = -1;
    for (int f = 0; f < n; f++) {
        int32_t p; win(f, f + 1, &p, 0);
        if (p > thr) last = f;
    }
    return last;
}

/* the first frame at which the mix is above `thr`: when a line's first return arrives */
static int first_above(int thr, int n)
{
    for (int f = 1; f < n; f++) {
        int32_t p; win(f, f + 1, &p, 0);
        if (p > thr) return f;
    }
    return n;
}

/* n blocks of nothing, so a delay line's old content is written over: fx's state is deliberately kept (that is
 * what test 11 is about), so clearing it is the test's job and can only be done by outliving what is in there. */
static void flush(int nblocks)
{
    int32_t scratch[SND_BLOCK * 2];
    for (int b = 0; b < nblocks; b++) { fx_send_clear(); fx_run(scratch); }
}

/* one frequency's level in the window, by Goertzel with a Hann window (leakage from the neighbouring partials
 * is what makes a bare DFT bin unreliable here) */
static double mag_at(int from, int n, double hz)
{
    double w = 2.0 * 3.14159265358979 * hz / PLAT_RATE, coeff = 2.0 * cos(w), s0 = 0, s1 = 0, s2 = 0;
    for (int i = 0; i < n; i++) {
        double hn = 0.5 - 0.5 * cos(2.0 * 3.14159265358979 * i / (n - 1));
        s0 = (double)cur[from + i] * hn + coeff * s1 - s2; s2 = s1; s1 = s0;
    }
    double m = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    return sqrt(m > 0 ? m : 0.0) * 2.0 / n;
}

int main(void)
{
    out = malloc((size_t)OUTFR * 2 * 4);                 /* 4 s of stereo */
    cur = out;
    blocks = 0;
    model_new();
    fx_start();

    /* ---- 1. nothing sent is nothing added ---- */
    {
        memset(out, 0, (size_t)200 * SND_BLOCK * 2 * 4);
        for (int b = 0; b < 200; b++) { fx_send_clear(); fx_run(out + (size_t)b * SND_BLOCK * 2); }
        int32_t p; win(0, 200 * SND_BLOCK, &p, 0);
        OK(p == 0, "a silent input stays exactly silent");
        OK(fx_active() == 0, "nothing fed, nothing active");
    }

    /* ---- 2. each effect passes sound, and its return volume closes it ---- */
    for (int e = 0; e < FXE_COUNT; e++) {
        fx_start();
        impulse(e, 200, 20000, 0);
        int32_t p; win(0, 200 * SND_BLOCK, &p, 0);
        OK(p > 200, "an effect with a send returns sound");
        fx_start();
        uint8_t *vol = e == FXE_MOD ? &prj.vol_cho : e == FXE_DEL ? &prj.vol_del : &prj.vol_rev;
        *vol = 0;                                         /* the mixer's return down: silence is what it must mean */
        impulse(e, 200, 20000, 0);
        win(0, 200 * SND_BLOCK, &p, 0);
        OK(p == 0, "an effect's return at 00 is silent");
    }

    /* ---- 3. the delay's TIME is beats, and the echo answers from the other side ---- */
    {
        fx_start();
        player_init();                                    /* 120 BPM: the tempo the delay reads */
        int beat = PLAT_RATE * 60 / 120;                 /* 22,050 frames: a quarter at 120 BPM */
        CLOSE(fx_delay_frames(FXE_DEL, 0), beat, 1, "TIME 10 is a beat of frames at 120 BPM");
        CLOSE(fx_delay_ms(FXE_DEL, 0), 500, 1, "and 500 ms");
        fx_start(); player_init();
        impulse(FXE_DEL, 1200, 24000, 1);                 /* into the left only, long enough for three repeats */
        int n = fx_delay_frames(FXE_DEL, 0);
        int32_t p;
        win(0, n / 2, &p, 0);                             /* before the first echo: the line's own silence */
        OK(p == 0, "nothing comes out before TIME is up");
        int32_t l0 = 0, r0 = 0;
        for (int f = n - 1; f <= n + 1; f++) {            /* a frame either side, for the rounding */
            if (out[2 * f] > l0) l0 = out[2 * f];
            if (out[2 * f + 1] > r0) r0 = out[2 * f + 1];
        }
        OK(r0 > 2000 && r0 > l0, "the first repeat comes back in the other channel");
        /* the second repeat is the first one, round the other line: back in the channel it started in */
        int n2 = n + fx_delay_frames(FXE_DEL, 1);
        long l2 = 0, r2 = 0;
        for (int f = n2 - 1; f <= n2 + 1; f++) { if (out[2*f] > l2) l2 = out[2*f]; if (out[2*f+1] > r2) r2 = out[2*f+1]; }
        OK(l2 > 200 && l2 > r2, "the second repeat is back where it started");
        OK(l2 < r0, "and quieter: the feedback is under unity");
        long l3 = 0;
        int n3 = n2 + n;
        for (int f = n3 - 1; f <= n3 + 1; f++) if (out[2*f+1] > l3) l3 = out[2*f+1];
        OK(l3 > 0 && l3 < l2, "the third is quieter still, and on the other side again");
    }

    /* ---- 4. TIME's nibbles, and the line's ceiling said out loud rather than truncated in silence ---- */
    {
        fx_start(); player_init();                        /* 120 BPM */
        prj.fx_p[FXE_DEL][FXP_TIME_L] = 0x20;             /* two beats would be 1000 ms; the two lines hold 650 */
        CLOSE(fx_delay_ms(FXE_DEL, 0), 650, 1, "what does not fit is held to the line, and named as 650 ms");
        prj.fx_p[FXE_DEL][FXP_TIME_L] = 0xFF;             /* the longest ask there is */
        CLOSE(fx_delay_ms(FXE_DEL, 0), 650, 1, "TIME FF is the same ceiling, not a wrap to a short tap");
        prj.fx_p[FXE_DEL][FXP_TIME_L] = 0x00;             /* and 00 is the shortest tap, not silence */
        OK(fx_delay_frames(FXE_DEL, 0) >= 1, "TIME 00 still delays a frame or more");
        /* The ceiling is RAM, not a choice: the two lines are 115 KB of the 181 KB the data region has free, so
         * a longer echo would have to be bought from the reverb. At a slow tempo one beat alone is over a second,
         * which is why the page has to show the ms it settled on rather than the beats that were asked for. */
        prj.tempo = 20; player_init();                    /* a beat is 3 s: nothing of the ask fits */
        prj.fx_p[FXE_DEL][FXP_TIME_L] = 0x10;
        CLOSE(fx_delay_ms(FXE_DEL, 0), 650, 1, "at 20 BPM a beat is over the ceiling, so 650 ms it is");
        prj.tempo = 120;
        prj.fx_p[FXE_DEL][FXP_TIME_L] = 0xFF;             /* four beats and fifteen sixteenths: cannot fit */
        int f = fx_delay_frames(FXE_DEL, 0);
        OK(f > 0, "the ceiling is a real number, not zero");
        OK(fx_delay_ms(FXE_DEL, 0) < 1000, "and it says so: under a second, which is what the line holds");
        int want = (int)((long)f * 1000 / PLAT_RATE);
        CLOSE(fx_delay_ms(FXE_DEL, 0), want, 1, "the milliseconds match the frames");
    }

    /* ---- 5. feedback: 00 one repeat, FF many, none of them out of bounds ---- */
    {
        fx_start(); player_init();
        prj.fx_p[FXE_DEL][FXP_FB] = 0x00;
        impulse(FXE_DEL, 1200, 24000, 1);
        int n = fx_delay_frames(FXE_DEL, 0);
        int32_t one; win(n - 1, n + 2, &one, 0);
        int32_t later; win(n * 2, 1200 * SND_BLOCK, &later, 0);
        OK(one > 200, "FB 00 still gives the one repeat");
        OK(later == 0, "and no second one");
        fx_start(); player_init();
        prj.fx_p[FXE_DEL][FXP_FB] = 0xFF;                 /* as close to a runaway as the control gets */
        impulse(FXE_DEL, 1200, 32767, 0);
        int32_t hi, tail;
        win(0, n * 3, &hi, 0); win(n * 3, 1200 * SND_BLOCK, &tail, 0);
        OK(hi <= 32767, "FB FF does not exceed full scale");
        OK(tail > 200, "and it is still repeating long after the first three");
    }

    /* ---- 6. the reverb: its tail is DECAY's, and SIZE's, and it never runs away ---- */
    {
        int32_t last_low, last_high;
        for (int d = 0; d < 2; d++) {
            fx_start(); player_init();
            prj.fx_p[FXE_REV][FXP_DECAY] = d ? 0xFF : 0x00;
            impulse(FXE_REV, 1378, 24000, 0);             /* two seconds (the frame buffer's limit) */
            int32_t p0; win(0, 4410, &p0, 0);             /* the first 100 ms' loudness, as the ruler */
            int last = last_above(p0 / 100 + 1, 1378 * SND_BLOCK);   /* -40 dB, in frames */
            printf("  decay %02X: ruler %d, -40 dB at frame %d (%d ms)\n",
                   d ? 0xFF : 0x00, (int)p0, last, last * 1000 / PLAT_RATE);
            if (d) last_high = last; else last_low = last;
        }
        OK(last_high > last_low + 441, "DECAY FF rings far longer than DECAY 00");
        OK(last_low > 0, "even at 00 there is a tail at all");

        int32_t sz_small, sz_big, back_small, back_big;
        for (int s = 0; s < 2; s++) {
            fx_start(); player_init();
            prj.fx_p[FXE_REV][FXP_SIZE] = s ? 0xFF : 0x00;
            prj.fx_p[FXE_REV][FXP_DECAY] = 0x40;         /* a tail that fits the window, so its length can be read */
            impulse(FXE_REV, 1378, 24000, 0);
            int32_t p0; win(0, 4410, &p0, 0);
            int last = last_above(p0 / 100 + 1, 1378 * SND_BLOCK);
            int back = first_above(p0 / 50 + 1, 8820);    /* when the network's first return comes in */
            printf("  size  %02X: ruler %d, first return frame %d (%d ms), -40 dB at %d ms\n",
                   s ? 0xFF : 0x00, (int)p0, back, back * 1000 / PLAT_RATE, last * 1000 / PLAT_RATE);
            if (s) { sz_big = last; back_big = back; } else { sz_small = last; back_small = back; }
        }
        OK(sz_big > sz_small, "a bigger SIZE rings longer");
        OK(back_big > back_small + 200, "and its first return comes back later: the lines are longer");

        fx_start(); player_init();                        /* the loudest thing there is, at the longest settings */
        prj.fx_p[FXE_REV][FXP_DECAY] = 0xFF; prj.fx_p[FXE_REV][FXP_SIZE] = 0xFF;
        prj.fx_p[FXE_REV][FXP_SHIM] = 0xFF;
        tone(FXE_REV, 1378, 200, 32767);                  /* two seconds of a full-scale square */
        int32_t hi; win(0, 1378 * SND_BLOCK, &hi, 0);
        /* Bounded, and not growing. (It asserted "inside full scale", which held only because the lines clipped
         * hard inside the loop -- the fuzz of 2026-11-29. The network now works 18 dB under the mix with a soft
         * knee at its lines' top, so its return can pass the mix's full scale -- this, the loudest input at the
         * longest settings, about +19 dB -- and the master's ceiling and the return's volume are what take it.
         * A real chord sent at FF, DECAY FF, peaks near -3 dBFS.) The ceiling: the lines' full scale, 8x, the sum's
         * sqrt 2 and the right side's all-passes, doubled for room; never reached unless something runs away. */
        OK(hi < 2 * 46341 * 8, "a full-scale square at every setting open stays under the network's ceiling");
        int32_t q2, q3;
        win(1378 * SND_BLOCK / 2, 1378 * SND_BLOCK * 3 / 4, &q2, 0);
        win(1378 * SND_BLOCK * 3 / 4, 1378 * SND_BLOCK, &q3, 0);
        OK(q3 <= q2 + q2 / 20, "and its last half second is no louder than the one before: it has stopped growing");
        fx_start(); player_init();
        prj.fx_p[FXE_REV][FXP_DECAY] = 0xFF; prj.fx_p[FXE_REV][FXP_SHIM] = 0xFF;
        tone(FXE_REV, 689, 200, 32767);                   /* then the input stops (the tail is what is left) */
        int32_t early;
        win(689 * SND_BLOCK - 4410, 689 * SND_BLOCK, &early, 0);
        OK(early > 0, "and it goes on after the input stops");
    }

    /* ---- 6b. XRZ: a frozen reverb holds its tail, takes nothing new in, and lets go when unfrozen ----
     * Runs: 0 frozen at block 200 with a second tone sent while frozen; 1 the same, unfrozen at 700; 2 never
     * frozen; 3 frozen with no second tone (run 0 must match it sample for sample: nothing got in). DECAY 00, so
     * anything left late is held. (Frozen, the lossless mix spreads what the lines hold: at so short a DECAY the
     * held level is above what was heard -- about 11k against 1.7k here, 15k against 11k at DECAY 80 -- the
     * energy kept, not grown.) */
    {
        static int32_t keep[2][1200 * SND_BLOCK * 2];
        int32_t late[4], at_freeze = 0, early_max = 0, frozen_max = 0;
        for (int k = 0; k < 4; k++) {
            fx_start(); player_init();
            prj.fx_p[FXE_REV][FXP_DECAY] = 0x00;
            room(1200); cur = out; blocks = 1200;
            memset(out, 0, (size_t)1200 * SND_BLOCK * 2 * 4);
            for (int b = 0; b < 1200; b++) {
                fx_send_clear();
                if (b < 200 || (b >= 400 && b < 500 && k != 3))
                    for (int i = 0; i < SND_BLOCK; i++) {
                        long at = (long)b * SND_BLOCK + i;
                        int32_t v = (int32_t)(12000 * sin(2.0 * 3.14159265358979 * 220 * at / PLAT_RATE));
                        fx_send[FXE_REV][2 * i] = v; fx_send[FXE_REV][2 * i + 1] = v;
                    }
                if (b == 200 && k != 2) fx_freeze(1);
                if (b == 700 && k == 1) fx_freeze(0);
                fx_run(out + (size_t)b * SND_BLOCK * 2);
            }
            win(1100 * SND_BLOCK, 1200 * SND_BLOCK, &late[k], 0);
            if (k == 0) {
                win(190 * SND_BLOCK, 200 * SND_BLOCK, &at_freeze, 0);
                win(300 * SND_BLOCK, 400 * SND_BLOCK, &early_max, 0);
                win(400 * SND_BLOCK, 1200 * SND_BLOCK, &frozen_max, 0);
                memcpy(keep[0], out, sizeof keep[0]);
            }
            if (k == 3) memcpy(keep[1], out, sizeof keep[1]);
        }
        printf("  freeze: %d heard as it froze, %d held 1.3 s later (never frozen: %d; unfrozen at 0.5 s: %d)\n",
               (int)at_freeze, (int)late[0], (int)late[2], (int)late[1]);
        OK(late[0] > at_freeze, "XRZ: the frozen tail is still there 1.3 s on");
        OK(!memcmp(keep[0] + 400 * SND_BLOCK * 2, keep[1] + 400 * SND_BLOCK * 2,
                   (size_t)800 * SND_BLOCK * 2 * sizeof keep[0][0]), "XRZ: a tone sent while frozen does not get in");
        OK(frozen_max <= early_max * 2, "XRZ: the held tail does not grow (no runaway)");
        OK(late[2] < 40, "without XRZ, DECAY 00's tail is long gone by then");
        OK(late[1] < late[0] / 10, "XRZ 00: unfrozen, it decays again");
        fx_freeze(0);
    }

    /* ---- 7. WIDTH 00 is mono ---- */
    {
        fx_start(); player_init();
        prj.fx_p[FXE_DEL][FXP_TIME_L] = 0x10; prj.fx_p[FXE_DEL][FXP_TIME_R] = 0x14;   /* different: L/R can differ */
        prj.fx_p[FXE_DEL][FXP_WIDTH] = 0x00;
        impulse(FXE_DEL, 800, 24000, 1);
        int diff = 0;
        for (int f = 0; f < 800 * SND_BLOCK; f++) if (out[2 * f] != out[2 * f + 1]) diff++;
        OK(diff == 0, "WIDTH 00 puts the same thing in both channels");
        fx_start(); player_init();
        prj.fx_p[FXE_DEL][FXP_TIME_L] = 0x10; prj.fx_p[FXE_DEL][FXP_TIME_R] = 0x14;
        prj.fx_p[FXE_DEL][FXP_WIDTH] = 0xFF;
        impulse(FXE_DEL, 800, 24000, 1);
        diff = 0;
        for (int f = 0; f < 800 * SND_BLOCK; f++) if (out[2 * f] != out[2 * f + 1]) diff++;
        int32_t sep = 0;
        for (int f = 0; f < 800 * SND_BLOCK; f++) {       /* an impulse is one frame, so counting frames that
                                                            differ says nothing: it is the depth of the split */
            int32_t d = out[2 * f] - out[2 * f + 1]; if (d < 0) d = -d;
            if (d > sep) sep = d;
        }
        OK(sep > 4000, "WIDTH FF splits them (unequal times, so the sides differ)");
    }

    /* ---- 8. MOD FX: all three kinds work, differ, and DEPTH does something ---- */
    {
        long lv[MX_COUNT]; int32_t pv[MX_COUNT];
        for (int t = 0; t < MX_COUNT; t++) {
            fx_start(); player_init();
            prj.fx_p[FXE_MOD][FXP_TYPE] = (uint8_t)t;
            tone(FXE_MOD, 441, 220, 12000);               /* 1 s */
            win(0, 441 * SND_BLOCK, &pv[t], &lv[t]);
            OK(pv[t] > 100, "every MOD FX kind passes sound");
            OK(pv[t] <= 32767, "and none of them exceeds full scale");
        }
        OK(pv[MX_CHORUS] != pv[MX_FLANGER], "a chorus and a flanger are not the same thing");
        OK(pv[MX_PHASER] != pv[MX_CHORUS], "nor is a phaser a chorus");

        /* DEPTH: 00 the line sits still (a still comb is a fixed colouring), FF it swings. Measured as the
         * spread of the level over the second: a swing moves the notches, which moves the level. */
        for (int d = 0; d < 2; d++) {
            fx_start(); player_init();
            prj.fx_p[FXE_MOD][FXP_TYPE] = MX_CHORUS;
            prj.fx_p[FXE_MOD][FXP_DEPTH] = d ? 0xFF : 0x00;
            prj.fx_p[FXE_MOD][FXP_FREQ] = 0x60;
            tone(FXE_MOD, 441, 220, 12000);
            long best = 0, worst = 1 << 30;
            for (int w = 0; w < 441 - 22; w += 22) {      /* a quarter second a window, 22 frames at 441 blocks */
                int32_t p; long s;
                win(w * SND_BLOCK, (w + 22) * SND_BLOCK, &p, &s);
                if (s > best) best = s;
                if (s < worst) worst = s;
            }
            lv[d] = best - worst;                         /* how much the level moves over the second */
            if (!d) pv[0] = lv[d];
        }
        OK(lv[1] > lv[0], "MOD DEPTH FF moves the level over time; 00 holds it");

        /* The flanger and the phaser are heard: a steady 700 Hz, its dry beside the wet as the mix has it (a send
         * as loud as the dry), rises and falls by more than 6 dB as the sweep passes over it. (The phaser swept its
         * notches at 11 kHz and up, and its wet carried half the dry, which filled them in; the flanger's comb moved
         * inside an octave up top, over 10-30 s: both "did nothing" on the FM-1, 2026-11-30, while every test
         * above passed -- they only asked that the kinds differ and that something moved) */
        for (int t = MX_FLANGER; t <= MX_PHASER; t++) {
            fx_start(); player_init();
            prj.fx_p[FXE_MOD][FXP_TYPE] = (uint8_t)t;
            prj.fx_p[FXE_MOD][FXP_DEPTH] = 0xFF;
            prj.fx_p[FXE_MOD][FXP_FREQ] = 0x60;          /* (a sweep in under 3 s) */
            const int nb = 2700;                          /* 3.9 s */
            sine(FXE_MOD, nb, 700.0, 8000.0);
            double hi = 0, lo = 1e30;
            for (int w = 4410; w + 2205 <= nb * SND_BLOCK; w += 2205) {   /* 50 ms windows, from 0.1 s */
                double e = 0;
                for (int i = w; i < w + 2205; i++) {
                    double d = 8000.0 * sin(2.0 * 3.14159265358979 * 700.0 * i / PLAT_RATE) + out[2 * i];
                    e += d * d;
                }
                if (e > hi) hi = e;
                if (e < lo) lo = e;
            }
            double db = 10.0 * log10(hi / (lo + 1.0));
            printf("  %s at 700 Hz, DEPTH FF: the level swings %.1f dB\n", t == MX_FLANGER ? "flanger" : "phaser", db);
            OK(db > 6.0, t == MX_FLANGER ? "the flanger's sweep is heard: a tone rises and falls by more than 6 dB"
                                         : "the phaser's sweep is heard: a tone rises and falls by more than 6 dB");
        }
    }

    /* ---- 9. the shimmer reads the tail at twice the rate ----
     * Feed one partial (a sine, so there is no second harmonic to be confused with the effect) and ask how much
     * of the tail sits at exactly twice the pitch, against the tail's own loudness. The network is linear, so
     * with SHIMMER down nothing can be there; with it up the tail is being played back twice as fast, and 2f
     * is where that lands.
     * Four pitches rather than one, because an eight-line network has modes: at some pitches the room is deep
     * in a null and a single measurement says nothing about anything. And not a zero-crossing count, which
     * measured the room's own dullness rather than the shift, nor an autocorrelation, which locks onto whatever
     * periodicity a diffuse field happens to offer. */
    {
        static const double hz[4] = { 220, 317, 431, 599 };
        int up = 0;
        for (int q = 0; q < 4; q++) {
            double r[2], lvl[2];
            for (int s2 = 0; s2 < 2; s2++) {
                fx_start(); player_init();
                prj.fx_p[FXE_REV][FXP_DECAY] = 0xC0; prj.fx_p[FXE_REV][FXP_DEPTH] = 0x00;
                prj.fx_p[FXE_REV][FXP_SHIM] = s2 ? 0xFF : 0x00;
                sine(FXE_REV, 300, hz[q], 16000);         /* stops at frame 19,200; the tail is what follows */
                long a = 0;
                for (int i = 19400; i < 23496; i++) { int32_t v = out[2 * i] < 0 ? -out[2 * i] : out[2 * i]; a += v; }
                lvl[s2] = (double)(a / 4096);
                r[s2] = mag_at(19400, 4096, 2.0 * hz[q]) / (lvl[s2] + 1.0);
            }
            printf("  %3.0f Hz in: level %.0f -> %.0f, and 2x there %.3f -> %.3f\n",
                   hz[q], lvl[0], lvl[1], r[0], r[1]);
            if (r[1] > r[0] * 3.0) up++;
        }
        OK(up >= 3, "twice the pitch shows up in the tail with SHIMMER on, at most of the pitches tried");
    }

    /* ---- 10. MOD FX and DELAY can send their wet on into the reverb ---- */
    {
        for (int e = 0; e < 2; e++) {
            fx_start(); player_init();
            prj.fx_p[e][FXP_RSEND] = 0x80;                /* the effect's own wet, on into the reverb */
            /* past the delay's first echo (a beat, 0.5 s). The reverb's bit, in any block: set only if it was fed --
             * and the only thing that fed it is the chain. (It was read in the last block, 1.7 s on, which passed
             * only while the reverb never went idle -- a DC held in its loop, 2026-11-29; a click's tail now ends,
             * as it should, in a few tenths of a second) */
            impulse(e, 1200, 20000, 0);
            OK((ever_active & (1u << FXE_REV)) != 0, "a wet sent on makes the reverb live");
            fx_start(); player_init();
            prj.fx_p[e][FXP_RSEND] = 0x00;
            impulse(e, 1200, 20000, 0);
            OK((ever_active & (1u << FXE_REV)) == 0, "and with nothing sent on, the reverb stays quiet throughout");
        }
    }

    /* ---- 11. the settings are picked up without anyone having to say so ---- */
    {
        fx_start(); player_init();
        impulse(FXE_DEL, 1200, 24000, 1);                 /* TIME 10: a beat */
        int n1 = fx_delay_frames(FXE_DEL, 0);
        int32_t at1; win(n1 - 1, n1 + 2, &at1, 0);
        /* Now change TIME between two runs and call nothing: the effects are supposed to notice by themselves.
         * (Every other path that changes a song -- a load, a NEW, the page -- would otherwise need its own hook.)
         * Down to half a beat rather than up to two: two beats is over the line's ceiling, so it would show the
         * clamp rather than the pickup. */
        /* Down to half a beat rather than up to two: two beats is over the line's ceiling, so it would show the
         * clamp rather than the pickup. Feedback off and the lines flushed first, because fx's state is kept on
         * purpose: run one's echo is still in the line, and without this it would be read back as if run two
         * had made it. */
        prj.fx_p[FXE_DEL][FXP_FB] = 0x00;
        prj.fx_p[FXE_DEL][FXP_TIME_L] = 0x08; prj.fx_p[FXE_DEL][FXP_TIME_R] = 0x08;
        flush(500);                       /* 32,000 frames: further than the longest line reaches (28,672) */
        impulse(FXE_DEL, 1200, 24000, 1);
        int n2 = fx_delay_frames(FXE_DEL, 0);
        int32_t at2; win(n2 - 1, n2 + 2, &at2, 0);
        OK(n2 * 2 == n1, "TIME read as beats: half a beat is half the frames, noticed without a call");
        OK(at2 > 200 && at1 > 200, "and the echo is where the new TIME says it is");
        int32_t before; win(0, n2 - 2, &before, 0);
        printf("  TIME 10 -> 08: %d -> %d frames; peak before the new echo %d\n", n1, n2, (int)before);
        /* With the old, longer TIME there would be silence here; the line reads the new one, so it is silent
         * up to the new first echo and sounding at it. (Testing the old place for silence would be wrong: the
         * halved time's second repeat lands exactly there.) */
        OK(before == 0, "and nothing at all before it: the shorter line is the one being read");
    }

    /* ---- 12. end to end: an instrument that sends is audible after its voice has gone ---- */
    {
        model_new();
        fx_start(); player_init();
        fm8_inst_t in;
        model_inst_default(&in, IT_WAVSYNTH);
        in.dry = 255; in.rev = 0xC0;                      /* a third of what it plays on into the reverb */
        prj.vol_rev = 0xFF;
        snd_init();
        int n = 600;
        int32_t *lr = calloc((size_t)n * SND_BLOCK * 2, 4);
        cur = lr;                                         /* this one is measured on the voice's own mix */
        snd_note_on(SND_KEYS, &in, 0, 69, 110);
        for (int b = 0; b < 100; b++) snd_render(lr + (size_t)b * SND_BLOCK * 2, SND_BLOCK);
        snd_note_off(SND_KEYS);
        for (int b = 100; b < n; b++) snd_render(lr + (size_t)b * SND_BLOCK * 2, SND_BLOCK);
        int32_t while_on, after;
        win(0, 100 * SND_BLOCK, &while_on, 0);
        /* the voice's own decay is long gone by the end; the reverb's is not */
        win((n - 100) * SND_BLOCK, n * SND_BLOCK, &after, 0);
        OK(while_on > 500, "the note itself is audible");
        OK(after > 20, "and sound is still coming out after the voice has stopped: the send reached the effect");
        OK(after < while_on, "and it is a tail, not the note: quieter than the note was");
        /* the same, with the send at 00: nothing should be left */
        free(lr);
        model_new(); fx_start(); player_init();
        model_inst_default(&in, IT_WAVSYNTH);
        in.dry = 255; in.rev = 0;
        snd_init();
        lr = calloc((size_t)n * SND_BLOCK * 2, 4);
        cur = lr;
        snd_note_on(SND_KEYS, &in, 0, 69, 110);
        for (int b = 0; b < 100; b++) snd_render(lr + (size_t)b * SND_BLOCK * 2, SND_BLOCK);
        snd_note_off(SND_KEYS);
        for (int b = 100; b < n; b++) snd_render(lr + (size_t)b * SND_BLOCK * 2, SND_BLOCK);
        win((n - 100) * SND_BLOCK, n * SND_BLOCK, &after, 0);
        OK(after == 0, "with no send and no other effect, the same note leaves nothing behind");
        free(lr);
    }

    /* ---- what a block of all three costs (the host's clock, not the device's: an order of magnitude) ---- */
    {
        fx_start(); player_init();
        prj.fx_p[FXE_MOD][FXP_RSEND] = 0x80; prj.fx_p[FXE_DEL][FXP_RSEND] = 0x80;
        prj.fx_p[FXE_REV][FXP_SHIM] = 0xFF;
        clock_t t0 = clock();
        for (int r = 0; r < 2000; r++) {
            fx_send_clear();
            for (int i = 0; i < SND_BLOCK; i++) { int32_t s = (i & 8) ? 12000 : -12000;
                for (int e = 0; e < FXE_COUNT; e++) { fx_send[e][2*i] = s; fx_send[e][2*i+1] = s; } }
            fx_run(out);
        }
        double us = (double)(clock() - t0) / CLOCKS_PER_SEC * 1e6 / 2000;
        printf("all three, one block: %.1f us on the host at -O1 (a block is %.0f us of audio)\n",
               us, 1e6 * SND_BLOCK / PLAT_RATE);
    }

    printf("fx: %d checks, %d failed\n", checks, fails);
    free(out);
    return fails ? 1 : 0;
}
