/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* HYPERSYN (PLAN.md, step 1): its oscillators sound, in stereo by WIDTH; each of its four knobs changes the sound;
 * the lowest and highest notes run clean; a voice that played it plays MACROSYN as a fresh one would (the
 * engines' shared scratch); and, with "bench", the host's time of PROJECT's CPU TEST songs against HARMONICS X8
 * (the FM-1's 56%: an estimate of HYPER X8's figure there).
 *   sh fw/tests/run_hyper.sh            the checks (ASan, UBSan)
 *   sh fw/tests/run_hyper.sh bench      the timing (-O2) */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "plat.h"
#include "app.h"
#include "seq/model.h"
#include "seq/player.h"
#include "snd/voice.h"
#include "snd/macro.h"
#include "snd/hyper.h"
#include "seq/chord.h"
#include "store/settings.h"
#include "ui/ui.h"
#include "boot_blank.h"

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

static int fails;
#define WANT(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define BLOCKS 64
static int32_t out[BLOCKS * SND_BLOCK * 2];

/* a note of in on voice 0 from a fresh start, BLOCKS blocks of it into out (a HYPERSYN a major triad, as the
 * player would hand it: the voice alone gets only the root) */
static void play(const f8_inst_t *in, int note)
{
    static const int16_t TRIAD[3] = { 0, 4 * 256, 7 * 256 };
    snd_init();
    snd_note_on(0, in, 0, note, 0x7F);
    snd_chord(0, TRIAD, 3);
    memset(out, 0, sizeof out);
    for (int b = 0; b < BLOCKS; b++) snd_render(out + b * SND_BLOCK * 2, SND_BLOCK);
}
static uint32_t sig(void) { uint32_t h = 2166136261u; for (unsigned i = 0; i < sizeof out / 4; i++) h = (h ^ (uint32_t)out[i]) * 16777619u; return h; }
static int lr_same(void) { for (int i = 0; i < BLOCKS * SND_BLOCK; i++) if (out[2 * i] != out[2 * i + 1]) return 0; return 1; }
static int32_t peak(void) { int32_t p = 0; for (unsigned i = 0; i < sizeof out / 4; i++) { int32_t a = abs(out[i]); if (a > p) p = a; } return p; }

static void hyper_inst(f8_inst_t *in)
{
    model_inst_default(in, IT_HYPERSYN);
    in->mod[0].dest = MD_OFF;           /* (it sounds throughout) */
}

static void checks(void)
{
    f8_inst_t in;
    hyper_inst(&in);
    play(&in, 57);
    WANT(peak() > 2000, "HYPERSYN at A-4: peak %d", (int)peak());
    WANT(!lr_same(), "WIDTH 80: the channels the same");
    in.p[HP_WIDTH] = 0;
    play(&in, 57);
    WANT(lr_same(), "WIDTH 00: the channels differ");
    printf("hyper: peak %d at A-4\n", (int)peak());
    /* each knob changes the render */
    static const struct { int p; const char *name; } K[] = {
        { HP_SHIFT, "SHIFT" }, { HP_SWARM, "SWARM" }, { HP_WIDTH, "WIDTH" }, { HP_SUBOSC, "SUBOSC" } };
    hyper_inst(&in);
    play(&in, 57);
    uint32_t base = sig();
    for (int k = 0; k < 4; k++) {
        f8_inst_t t = in;
        t.p[K[k].p] = (uint8_t)(in.p[K[k].p] ^ 0xC0);
        play(&t, 57);
        WANT(sig() != base, "%s: no change in the render", K[k].name);
    }
    /* the extremes (the sanitizers watch): notes 0 and 127, every knob at 00 and FF; the engine's own output in
     * the 16-bit range (the filter off: at RES FF it rings past it on any engine, the mix's to clip), then the
     * filter and AMP at full for the sanitizers alone */
    for (int n = 0; n <= 127; n += 127)
        for (int x = 0; x <= 255; x += 255) {
            f8_inst_t t = in;
            t.p[HP_SHIFT] = t.p[HP_SWARM] = t.p[HP_WIDTH] = t.p[HP_SUBOSC] = (uint8_t)x;
            play(&t, n);
            WANT(peak() <= 32768 && peak() > 500, "note %d, knobs %02X: peak %d", n, x, (int)peak());
            t.filter = FLT_LP; t.res = 0xFF; t.amp = 0xFF;
            play(&t, n);
        }
    /* MACROSYN after HYPERSYN on one voice renders as a fresh MACROSYN (the scratch made its oscillator again):
     * CSAW (Braids' analog oscillators: the scratch's first bytes, which HYPERSYN's state overlays) and HARMONICS */
    for (int shape = 0; shape <= 24; shape += 24) {
        f8_inst_t m;
        model_inst_default(&m, IT_MACROSYN);
        m.p[XP_SHAPE] = (uint8_t)shape;
        m.mod[0].dest = MD_OFF;
        play(&m, 57);
        uint32_t fresh = sig();
        play(&in, 57);
        snd_kill(0);
        int32_t junk[SND_BLOCK * 2];
        for (int b = 0; b < 16 && snd_active(0); b++) snd_render(junk, SND_BLOCK);
        WANT(!snd_active(0), "HYPERSYN killed: still sounding");
        snd_note_on(0, &m, 0, 57, 0x7F);
        memset(out, 0, sizeof out);
        for (int b = 0; b < BLOCKS; b++) snd_render(out + b * SND_BLOCK * 2, SND_BLOCK);
        WANT(sig() == fresh, "MACROSYN %s after HYPERSYN: not as a fresh one renders", macro_shape_name(shape));
    }
}

/* the level of the note's harmonic h in the left channel, over the last BLOCKS / 2 blocks (a Hann window, so its
 * neighbors stay out) */
static double harm(double f0, int h)
{
    int n = BLOCKS / 2 * SND_BLOCK, at = BLOCKS * SND_BLOCK - n;
    double re = 0, im = 0, w = 2 * M_PI * f0 * h / PLAT_RATE;
    for (int i = 0; i < n; i++) {
        double x = out[2 * (at + i)] * (0.5 - 0.5 * cos(2 * M_PI * i / n));
        re += x * cos(w * i); im += x * sin(w * i);
    }
    return 4 * sqrt(re * re + im * im) / n;
}
static double rms(void)
{
    double s = 0;
    for (int i = 0; i < BLOCKS * SND_BLOCK; i++) s += (double)out[2 * i] * out[2 * i];
    return sqrt(s / (BLOCKS * SND_BLOCK));
}
static void play_root(const f8_inst_t *in, int note, int v)     /* (the root alone, on voice v) */
{
    snd_init();
    snd_note_on(v, in, 0, note, 0x7F);
    memset(out, 0, sizeof out);
    for (int b = 0; b < BLOCKS; b++) snd_render(out + b * SND_BLOCK * 2, SND_BLOCK);
}
/* SHAPE: SAW renders as it did before there was one; the others differ from it and from each other in their
 * harmonics, sit near its level on every voice (no pair cancels, SWARM 00 too), fold nothing loud back at high
 * notes, and run clean at the extremes */
static void shapes(void)
{
    static const uint32_t WAS[5] = { 0x85dbe119u, 0x4b39acf5u, 0x0cbea6e2u, 0x249558bcu, 0x9c706addu };  /* (82ef1f0's) */
    f8_inst_t in;
    for (int k = 0; k < 5; k++) {
        hyper_inst(&in);
        in.p[HP_WIDTH] = k == 0 ? 0 : k == 1 ? 0x80 : 0xFF;
        in.p[HP_SUBOSC] = k == 2 ? 0xC0 : 0;
        in.p[HP_SWARM] = k == 3 ? 0 : k == 4 ? 0xFF : 0x40;
        play(&in, 57);
        WANT(sig() == WAS[k], "SAW (%d) renders otherwise than before SHAPE: %08x", k, sig());
    }
    static double H[HYPER_SHAPES][12];
    hyper_inst(&in);
    in.p[HP_SWARM] = 0;
    play_root(&in, 45, 0);
    for (int s = 0; s < HYPER_SHAPES; s++) {
        in.p[HP_SHAPE] = (uint8_t)s;
        play_root(&in, 45, 0);
        double top = 0;
        for (int h = 0; h < 12; h++) { H[s][h] = harm(110, h + 1); if (H[s][h] > top) top = H[s][h]; }
        for (int h = 0; h < 12; h++) { H[s][h] = 20 * log10(H[s][h] / top + 1e-9); if (H[s][h] < -50) H[s][h] = -50; }
        for (int q = 0; q < s; q++) {
            double d = 0;
            for (int h = 0; h < 12; h++) d += (H[s][h] - H[q][h]) * (H[s][h] - H[q][h]);
            WANT(sqrt(d / 12) > 4, "SHAPE %s and %s: their harmonics %.1f dB apart", hyper_shape_name(s), hyper_shape_name(q), sqrt(d / 12));
        }
    }
    for (int width = 0; width < 256; width += 0x80)
        for (int v = 0; v <= F8_TRACKS; v++) {
            in.p[HP_WIDTH] = (uint8_t)width; in.p[HP_SHAPE] = 0; in.p[HP_SWARM] = 0x40;
            play_root(&in, 57, v);
            double saw = rms();
            in.p[HP_SWARM] = 0;
            for (int s = 1; s < HYPER_SHAPES; s++) {
                in.p[HP_SHAPE] = (uint8_t)s;
                play_root(&in, 57, v);
                double d = 20 * log10(rms() / saw);
                WANT(d > -6 && d < 8, "SHAPE %s, WIDTH %02X, voice %d: %.1f dB from SAW", hyper_shape_name(s), width, v, d);
            }
        }
    /* SWARM taken to 00 on a held note: the pair drawn into step without a jump (a SINE's steepest step no more) */
    in.p[HP_WIDTH] = 0; in.p[HP_SHAPE] = 5;
    int32_t steep[2] = { 0, 0 };
    for (int cut = 0; cut < 2; cut++)
        for (int at = 8; at < 40; at++) {
            in.p[HP_SWARM] = cut ? 0xFF : 0;            /* (the measure: in step throughout) */
            snd_init();
            snd_note_on(0, &in, 0, 57, 0x7F);
            memset(out, 0, sizeof out);
            for (int b = 0; b < BLOCKS; b++) {
                if (cut && b == at) { in.p[HP_SWARM] = 0; snd_inst_refresh(0, &in); }
                snd_render(out + b * SND_BLOCK * 2, SND_BLOCK);
            }
            for (int i = 4 * SND_BLOCK; i < BLOCKS * SND_BLOCK; i++) {
                int32_t d = out[2 * i] - out[2 * i - 2];
                if (d < 0) d = -d;
                if (d > steep[cut]) steep[cut] = d;
            }
        }
    WANT(steep[0] > 0 && steep[1] < steep[0] * 3 / 2, "SWARM to 00 on a held SINE clicks: a step of %d, %d at 00 throughout", (int)steep[1], (int)steep[0]);
    in.p[HP_SWARM] = 0;
    for (int s = 1; s < HYPER_SHAPES; s++)              /* (what is not a harmonic: the whole less the harmonics) */
        for (int n = 60; n <= 96; n += 12) {
            in.p[HP_SHAPE] = (uint8_t)s;
            play_root(&in, n, 0);
            double f0 = 440 * pow(2, (n - 69) / 12.0), in_h = 0, folded = 0;
            for (int h = 1; h * f0 < PLAT_RATE / 2; h++) in_h += pow(harm(f0, h), 2);
            for (int h = 1; h <= 40; h++) {             /* (where harmonic h lands, folded, under 15 kHz) */
                double f = fmod(h * f0, PLAT_RATE);
                if (f > PLAT_RATE / 2) f = PLAT_RATE - f; else if (h * f0 < PLAT_RATE) continue;
                double near = fmod(f, f0) / f0;
                if (f < 15000 && near > 0.2 && near < 0.8) folded += pow(harm(f, 1), 2);
            }
            WANT(folded < in_h * 1e-4, "SHAPE %s at note %d: folded back at %.0f dB", hyper_shape_name(s), n, 10 * log10(folded / in_h));
        }
    for (int s = 1; s < HYPER_SHAPES + 1; s++)          /* (one past the last: SAW) */
        for (int n = 0; n <= 127; n += 127)
            for (int x = 0; x <= 255; x += 255) {
                hyper_inst(&in);
                in.p[HP_SHIFT] = in.p[HP_SWARM] = in.p[HP_WIDTH] = in.p[HP_SUBOSC] = (uint8_t)x;
                in.p[HP_SHAPE] = (uint8_t)s;
                play(&in, n);
                WANT(peak() <= 32768 && peak() > 500, "SHAPE %d, note %d, knobs %02X: peak %d", s, n, x, (int)peak());
            }
}

/* MIDI OUT's note-ons, captured (the platform's is weak) */
static uint8_t mo_note[256]; static int mo_n;
int plat_midi_tx(const uint8_t m[3]) { if ((m[0] & 0xF0) == 0x90 && m[2] && mo_n < 256) mo_note[mo_n++] = m[1]; return 0; }
/* the voice's chord as the player handed it (HYPERSYN's state) */
static const hyper_t *hs(int v) { int fresh; return (const hyper_t *)snd_engine_mem(v, ENG_HYPER, &fresh); }
static int16_t buf16[PLAT_HALF * 2];
static void halves(int n) { for (int i = 0; i < n; i++) { app_audio(buf16, PLAT_HALF); now_ms += 6; app_poll(); } }
/* the chord a note on track 0 got: its tones' deltas in semitones x 256, compared with want (n of them) */
static int chord_is(int v, const int *want, int n)
{
    const hyper_t *h = hs(v);
    if (h->n != n) return 0;
    for (int i = 0; i < n; i++) if (h->delta[i] != want[i]) return 0;
    return 1;
}
static void show(int v) { const hyper_t *h = hs(v); printf("  (got %d:", h->n); for (int i = 0; i < h->n; i++) printf(" %d", h->delta[i]); printf(")\n"); }
/* C-4 (48) on track 0's phrase row 0, played; fx: the row's first FX column (cmd 0: none) */
static void play_row(int note, int cmd, int val)
{
    player_stop(); halves(2);
    f8_step_t *st = &prj.phrases[0].s[0];
    memset(&prj.phrases[0], 0xFF, sizeof prj.phrases[0]);
    for (int i = 0; i < F8_STEPS; i++) for (int k = 0; k < 3; k++) prj.phrases[0].s[i].fx[k].cmd = 0;
    st->note = (uint8_t)note; st->inst = 0; st->vel = 0x7F;
    st->fx[0].cmd = (uint8_t)cmd; st->fx[0].val = (uint8_t)val;
    player_play_phrase(0, 0); halves(4);
}
static void chord_layer(void)
{
    model_new();
    hyper_inst(&prj.insts[0]);
    prj.key = 0;
    /* the root: A-4 at 440 Hz (one tone, the saws together, no sub; rising zero crossings over a second) */
    {
        f8_inst_t in;
        hyper_inst(&in);
        in.p[HP_SWARM] = 0; in.p[HP_WIDTH] = 0; in.p[HP_SUBOSC] = 0;
        snd_init();
        snd_note_on(0, &in, 0, 57, 0x7F);
        int32_t b[SND_BLOCK * 2], prev = 0;
        int ups = 0, frames = 0, first = -1, last = -1;
        for (int k = 0; k < PLAT_RATE / SND_BLOCK; k++) {
            memset(b, 0, sizeof b);
            snd_render(b, SND_BLOCK);
            for (int i = 0; i < SND_BLOCK; i++, frames++) {
                int32_t x = b[2 * i];
                if (prev < 0 && x >= 0) { ups++; if (first < 0) first = frames; last = frames; }
                prev = x;
            }
        }
        double hz = (ups - 1) * (double)PLAT_RATE / (last - first);
        printf("hyper: A-4 root %.2f Hz\n", hz);
        WANT(hz > 439.0 && hz < 441.0, "A-4: %.2f Hz, not 440", hz);
    }
    /* a new HYPERSYN follows the track's scale (the M8's SCALE 00): on a CHROMATIC song CHORD 00's steps 2 4 are
     * semitones */
    prj.scale = 0;
    WANT(prj.insts[0].p[HP_SCALE] == HP_SCALE_TRACK, "a new HYPERSYN's SCALE %02X, not 00 (the track's)", prj.insts[0].p[HP_SCALE]);
    play_row(48, 0, 0);
    { static const int W[3] = { 0, 2 * 256, 4 * 256 }; WANT(chord_is(0, W, 3), "a new HYPERSYN on CHROMATIC: not 0 +2 +4"); if (!chord_is(0, W, 3)) show(0); }
    /* SCALE the track's: CHORD 00 (the triad: steps 2 4) when the row names none -- CHROMATIC counts semitones,
     * MAJOR the key's steps (C E G) */
    prj.insts[0].p[HP_SCALE] = HP_SCALE_TRACK;
    play_row(48, 0, 0);
    { static const int W[3] = { 0, 2 * 256, 4 * 256 }; WANT(chord_is(0, W, 3), "CHROMATIC: CHORD 00 not 0 +2 +4"); if (!chord_is(0, W, 3)) show(0); }
    prj.scale = 1;
    play_row(48, 0, 0);
    { static const int W[3] = { 0, 4 * 256, 7 * 256 }; WANT(chord_is(0, W, 3), "MAJOR: CHORD 00 not C E G"); if (!chord_is(0, W, 3)) show(0); }
    /* the row's CRD over the instrument's (01, the seventh: C E G B) */
    play_row(48, FX_CRD, 1);
    { static const int W[4] = { 0, 4 * 256, 7 * 256, 11 * 256 }; WANT(chord_is(0, W, 4), "CRD 01: not C E G B"); if (!chord_is(0, W, 4)) show(0); }
    /* CRD FF (no bank chord) on the row: the instrument's CHORD still (a Hypersynth always plays a chord) */
    play_row(48, FX_CRD, 0xFF);
    { static const int W[3] = { 0, 4 * 256, 7 * 256 }; WANT(chord_is(0, W, 3), "CRD FF: not CHORD 00's C E G"); if (!chord_is(0, W, 3)) show(0); }
    /* the row's CHD with the instrument's CHORD after it (CHD 12: +1 +2 steps, then the triad's, D E deduplicated) */
    play_row(48, FX_CHD, 0x12);
    { static const int W[4] = { 0, 2 * 256, 4 * 256, 7 * 256 }; WANT(chord_is(0, W, 4), "CHD 12 + CHORD 00: not C D E G"); if (!chord_is(0, W, 4)) show(0); }
    /* a transpose (chain TSP, song TRANSPOSE) moves the chord whole: on a CHROMATIC track the shape the written
     * note has in the instrument's SCALE, moved in parallel -- C E G at +1 is C# F G#, not C# E G (the transposed
     * root counted in C major, which sounded wrong from 01 to 0B). On a track in a scale, where the transpose is
     * itself the scale's (snapped), the chord stays the scale's own: D F A at +2 in C major. */
    {
        uint8_t ks = prj.scale, kh = prj.insts[0].p[HP_SCALE];
        prj.scale = 0; prj.insts[0].p[HP_SCALE] = 2;     /* (a CHROMATIC song, the instrument's SCALE 02: slot 01, MAJOR) */
        static const int W[3] = { 0, 4 * 256, 7 * 256 };
        int bad = 0;
        for (int tp = 0; tp <= 12; tp++) {
            prj.transpose = (int8_t)tp;
            play_row(48, 0, 0);
            player_view_t v; player_view(&v);
            if (!chord_is(0, W, 3) || v.note[0] != 48 + tp) { bad++; printf("  transpose %02X: root %d", tp, v.note[0]); show(0); }
        }
        WANT(!bad, "a transpose on a CHROMATIC track: %d of 13 did not move C E G whole", bad);
        prj.scale = 1; prj.insts[0].p[HP_SCALE] = HP_SCALE_TRACK;   /* (a song in C major: the transpose snapped) */
        static const int DM[3] = { 0, 3 * 256, 7 * 256 };
        prj.transpose = 2; play_row(48, 0, 0);
        WANT(chord_is(0, DM, 3), "+2 on a track in C major: not D F A"); if (!chord_is(0, DM, 3)) show(0);
        prj.transpose = 0; prj.scale = ks; prj.insts[0].p[HP_SCALE] = kh;
    }
    /* HYPERSYN and MIDI OUT are interchangeable on a phrase: a row's CRD sounds the same notes on either -- a new
     * one of each counts it in MAJOR (their SCALE, 01) and a transpose moves it whole -- on a CHROMATIC song and a
     * C major one, at transposes 00-0B, for bank chords 00 and 03 (it was C D E on MIDI OUT, C E G here) */
    {
        uint8_t ks = prj.scale;
        int bad = 0;
        for (int sc = 0; sc < 2; sc++)
            for (int tp = 0; tp < 12; tp++)
                for (int ch = 0; ch < 2; ch++) {
                    prj.scale = (uint8_t)sc; prj.transpose = (int8_t)tp;
                    int crd = ch ? 3 : 0, set_h[128] = { 0 }, set_m[128] = { 0 };
                    model_inst_default(&prj.insts[0], IT_HYPERSYN);
                    play_row(48, FX_CRD, crd);
                    { player_view_t v; player_view(&v); const hyper_t *h = hs(0);
                      for (int i = 0; i < h->n; i++) { int x = v.note[0] + h->delta[i] / 256; if (x >= 0 && x < 128) set_h[x] = 1; } }
                    model_inst_default(&prj.insts[0], IT_MIDIOUT);
                    mo_n = 0;
                    play_row(48, FX_CRD, crd);
                    for (int i = 0; i < mo_n; i++) set_m[mo_note[i] & 127] = 1;
                    if (memcmp(set_h, set_m, sizeof set_h)) {
                        bad++;
                        if (bad <= 4) {
                            printf("  %s, transpose %02X, CRD %02X: HYPERSYN", sc ? "MAJOR" : "CHROMATIC", tp, crd);
                            for (int x = 0; x < 128; x++) if (set_h[x]) printf(" %d", x);
                            printf(" / MIDI OUT"); for (int x = 0; x < 128; x++) if (set_m[x]) printf(" %d", x);
                            printf("\n");
                        }
                    }
                }
        WANT(!bad, "HYPERSYN and MIDI OUT: %d of 48 rows sounded different notes", bad);
        prj.scale = ks; prj.transpose = 0;
        hyper_inst(&prj.insts[0]);
    }
    /* HP_SCALE: 01 (slot 00, CHROMATIC) under a MAJOR project */
    prj.insts[0].p[HP_SCALE] = 1;
    play_row(48, 0, 0);
    { static const int W[3] = { 0, 2 * 256, 4 * 256 }; WANT(chord_is(0, W, 3), "HP_SCALE 01 (CHROMATIC): not 0 +2 +4"); if (!chord_is(0, W, 3)) show(0); }
    prj.insts[0].p[HP_SCALE] = HP_SCALE_TRACK;
    /* TRANSP off: no scale, semitones */
    prj.insts[0].transp = 0;
    play_row(48, 0, 0);
    { static const int W[3] = { 0, 2 * 256, 4 * 256 }; WANT(chord_is(0, W, 3), "TRANSP off: not 0 +2 +4"); if (!chord_is(0, W, 3)) show(0); }
    prj.insts[0].transp = 1;
    /* an interval's detune reaches its tone: MAJOR's E +50 cents */
    prj.scales[1].det[4] = 50;
    play_row(48, 0, 0);
    { static const int W[3] = { 0, 4 * 256 + 128, 7 * 256 }; WANT(chord_is(0, W, 3), "E +50c: its tone not +4.5"); if (!chord_is(0, W, 3)) show(0); }
    prj.scales[1].det[4] = 0;
    /* every bank chord at notes 0 and 127 (the sanitizers watch) */
    for (int c = 0; c < F8_CHORDS; c++)
        for (int n = 0; n <= 127; n += 127) {
            prj.insts[0].p[HP_CHORD] = (uint8_t)c;
            play_row(n, 0, 0);
            WANT(hs(0)->n >= 1 && snd_active(0), "CHORD %X at %d: no voice", c, n);
        }
    prj.insts[0].p[HP_CHORD] = 0;
    /* an edit to CHORD is heard on the note held: 01 (the seventh) re-chords it */
    play_row(48, 0, 0);
    prj.insts[0].p[HP_CHORD] = 1;
    player_inst_changed(0); halves(2);
    { static const int W[4] = { 0, 4 * 256, 7 * 256, 11 * 256 }; WANT(chord_is(0, W, 4), "CHORD edited to 01 while held: not C E G B"); if (!chord_is(0, W, 4)) show(0); }
    prj.insts[0].p[HP_CHORD] = 0;
    /* the keys: stopped, a key on the track's voice; playing, on the keys' own -- both the instrument's chord */
    settings.keys_on = 1;
    player_stop(); halves(2);
    player_preview_on_track(0, 0, 48); halves(2);
    { static const int W[3] = { 0, 4 * 256, 7 * 256 }; WANT(chord_is(0, W, 3), "a key, stopped: not C E G"); if (!chord_is(0, W, 3)) show(0); }
    player_preview(0, 48, 0); halves(2);
    play_row(50, 0, 0);
    player_preview(0, 48, 1); halves(2);
    { static const int W[3] = { 0, 4 * 256, 7 * 256 }; WANT(chord_is(SND_KEYS, W, 3), "a key, playing: not C E G"); if (!chord_is(SND_KEYS, W, 3)) show(SND_KEYS); }
    player_preview(0, 48, 0);
    player_stop(); halves(2);
}

/* the mono engines render as they did before HYPERSYN's stereo path (3ba5819): a note each, the filter and AMP on
 * (both of the voice path's stages), no sends; their signatures then */
static void mono_same(void)
{
    static const struct { int type, shape; uint32_t want[2]; } E[] = {   /* (want: 3ba5819's, both LIMs) */
        { IT_WAVSYNTH, WS_SAW, { 0x97cbff8du, 0xbe50933bu } }, { IT_FMSYNTH, 0, { 0x9a83e089u, 0x9c6289adu } },
        { IT_SAMPLER, 0, { 0xab293503u, 0x65785c23u } }, { IT_MACROSYN, 24, { 0x2c084253u, 0x2c47376fu } },
        { IT_DRUMSYN, 0, { 0x1c94c42bu, 0x7ff08f39u } } };
    for (unsigned i = 0; i < sizeof E / sizeof *E; i++)
        for (int lim = 0; lim < 2; lim++) {
            f8_inst_t in;
            model_inst_default(&in, E[i].type);
            in.p[0] = (uint8_t)E[i].shape;
            in.filter = FLT_LP; in.cutoff = 0x90; in.res = 0x60; in.amp = 0x40; in.lim = lim ? LIM_POSTAD : LIM_SIN;
            in.cho = in.del = in.rev = 0;
            /* (DRUMSYN's LEVEL went over whole on 2026-11-29, where it was halved: 40 is now what 80 was, so the
             * render is still 3ba5819's bit for bit -- the level the only thing that moved) */
            if (E[i].type == IT_DRUMSYN) in.p[DP_LEVEL] = 0x40;
            snd_init();
            snd_note_on(0, &in, 0, 57, 0x7F);
            memset(out, 0, sizeof out);
            for (int b = 0; b < BLOCKS; b++) snd_render(out + b * SND_BLOCK * 2, SND_BLOCK);
            WANT(sig() == E[i].want[lim], "%s (LIM %d) renders otherwise than before the stereo path: %08x",
                 f8_inst_type_name(E[i].type), lim, sig());
        }
}

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

/* PROJECT's CPU TEST number which, played: the host's seconds of app_audio per second of audio */
static double bench(int which, int *sounding, int nosends)   /* nosends: 1 the sends off, 2 the filter */
{
    ui_cpu_test(which);
    if (nosends & 4) for (int t = 0; t < F8_TRACKS; t++) prj.insts[t].p[HP_SHAPE] = 0;   /* (SAW: the song has a wave) */
    for (int t = 0; t < F8_TRACKS; t++) {
        if (nosends & 1) prj.insts[t].cho = prj.insts[t].del = prj.insts[t].rev = 0;   /* (what the effects take) */
        if (nosends & 2) prj.insts[t].filter = FLT_OFF;     /* (what the filter takes: twice, a stereo engine) */
    }
    static int16_t buf[PLAT_HALF * 2];
    int halves = 20 * PLAT_RATE / PLAT_HALF;
    double spent = 0;
    for (int h = 0; h < halves; h++) {
        double t0 = now_s();
        app_audio(buf, PLAT_HALF);
        spent += now_s() - t0;
        now_ms += 6;
        if (h % 4 == 0) app_poll();
    }
    *sounding = 0;
    for (int t = 0; t < F8_TRACKS; t++) *sounding += snd_active(t);
    return spent / 20.0;
}

int main(int argc, char **argv)
{
    boot_blank();
    if (argc > 1 && !strcmp(argv[1], "bench")) {
        static const struct { int ct; const char *name; } T[] = {
            { 1, "HARMONICS X8" }, { 2, "MACRO HEAVY X8" }, { 3, "ENGINES MIX" }, { 4, "HYPER X8" }, { -5, "  SAW" }, { 6, "USER SMP X8" },
            { -4, "  sends off" }, { -8, "  + filter off" }, { -1, "HARM filter off" } };
        double harm = 0;
        for (int r = 0; r < 2; r++)     /* (twice: the first pass warms the host up) */
            for (unsigned i = 0; i < sizeof T / sizeof *T; i++) {
                int s;
                int ct = T[i].ct == -5 ? 4 : T[i].ct < 0 ? -T[i].ct : T[i].ct, off = T[i].ct == -5 ? 4 : T[i].ct == -4 ? 1 : T[i].ct == -8 ? 3 : T[i].ct == -1 ? 2 : 0;
                double x = bench(ct == 8 ? 4 : ct, &s, off);
                if (i == 0) harm = x;
                if (r) printf("%-15s %d tracks sounding  host %.2f%% of real time  %.2fx HARMONICS  -> FM-1 ~%.0f%%\n",
                              T[i].name, s, x * 100, x / harm, 56.0 * x / harm);
            }
        return 0;
    }
    checks();
    shapes();
    chord_layer();
    mono_same();
    printf(fails ? "hyper: %d FAILED\n" : "hyper: all passed\n", fails);
    return fails ? 1 : 0;
}
