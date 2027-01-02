/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The voices (voice.h): WAVSYNTH, FMSYNTH, SAMPLER, MACROSYN, HYPERSYN, DRUMSYN and MIDI OUT, the modulation slots, the filter, the mix. Integer only. */
#include <string.h>
#include "voice.h"
#include "tables.h"
#include "samples.h"
#include "macro.h"
#include "hyper.h"
#include "drum.h"
#include "../fx/fx.h"
#include "../store/bank.h"
#include "../plat.h"

#define Q15 32767

typedef struct {
    uint8_t stage;                      /* 0 rest, 1 attack, 2 hold, 3 decay, 4 sustain, 5 release, 6 done */
    int32_t v;                          /* Q15: 0..32767, or bipolar for an LFO / TRIG */
    int32_t step;                       /* the stage's change a frame, Q15 (times SND_BLOCK a block) */
    uint32_t left;                      /* frames left in a timed stage */
    uint32_t ph;                        /* an LFO's phase, 2^32 a cycle */
    int32_t rnd, rnd_to;                /* RANDOM / DRUNK */
    uint32_t seed;
    uint8_t cycles;                     /* an LFO's cycles done (HOLD / ONCE) */
    uint16_t rate;                      /* its time's pace, Q8 (256 as set; 0 the same): the slot before it, on
                                         * MOD RATE, sets it a block at a time */
} mod_state_t;

/* a SAMPLER voice's window on a bank sample (IMA ADPCM, store/bank.h): UWIN + 1 frames decoded from f0 (the one
 * past the window for the interpolation), and the decoder's state to go on from (next: the frame it decodes next).
 * Keyed by the slot and the bank's generation: either changed, it starts again. Forward play decodes a frame a frame;
 * a window behind (reverse, ping-pong, a jump) decodes from its block's start, at most 128 + UWIN. */
#define UWIN 32
typedef struct {
    int16_t x[UWIN + 1];
    int32_t f0, next;                   /* -1: none */
    int16_t pred;
    uint8_t idx, slot, gen;
} ucache_t;

typedef struct {
    uint8_t on, inst_num, killing;
    uint8_t vt;                         /* the track whose fader it answers to (snd_vol_track); F8_NONE none */
    f8_inst_t in;
    int note, vel, tvel;
    int32_t pitch_q8;
    uint32_t phase;
    /* WAVSYNTH's cycle, or SAMPLER's window on a bank sample (a voice plays one type at a time: snd_note_on sets
     * the one it needs, wave_key rebuilt and the window keyed afresh) */
    union { int8_t wave[256]; ucache_t uc; };
    uint16_t wave_len;
    uint8_t wave_key[5];
    uint32_t lfsr;
    /* FMSYNTH */
    uint32_t fph[4];
    int32_t fprev[4];
    /* SAMPLER */
    int64_t spos;                       /* where it plays: frames into the sample, Q16 */
    int8_t sdir;                        /* +1 forward, -1 backward */
    uint8_t sseek;                      /* to the start at the next block (a trigger, RET, STA, SLI) */
    uint8_t sdone;                      /* a one-shot's end reached */
    uint8_t sended;                     /* the voice stopped there (RET and SLI start it again) */
    uint8_t soff;                       /* let go (a one-shot playing out): not started again at its end */
    uint8_t eended;                     /* its volume envelopes ended it (RET starts it again) */
    /* MIDI OUT */
    uint8_t mheld, mnote, mch;          /* a note sent and not yet ended: its number and channel (0-15) */
    uint8_t scue;                       /* SLI's slice, or F8_NONE */
    uint8_t shold;                      /* DEGRADE: frames left to hold sheld */
    int32_t sheld;
    /* the filter (lp2, bp2: the right channel's, for a stereo engine: HYPERSYN) */
    int32_t lp, bp, hp1;                /* (hp1: LP>HP's one-pole) */
    int32_t lp2, bp2, hp12;
    /* the modulators */
    mod_state_t m[4];
    /* the output */
    int32_t gl, gr;                     /* the gains in use, Q15, slewed a block */
    int32_t sgl, sgr;                   /* the sends' (before DRY), the same */
    int32_t fade;                       /* a kill's fade, Q15 */
    uint8_t level;
    uint8_t wob_on;                     /* (it was in the filter the block before) */
    int16_t wob_d;                      /* how far the performance wobble has its filter closed, 0-256 (0, none held: out of it) */
    uint8_t levl, levr;                 /* the channels' meters, 0-255: the loudest sample of the last block (the
                                         * M8's: a full-scale peak sits at 0x80, and goes on up into the clip's red) */
} voice_t;

static voice_t vc[SND_VOICES] PLAT_POOL;
static uint32_t tick_frames_q8 = 919u << 8;
/* 2^40 / tick_frames_q8, so the LFOs and the sampler's REPITCH multiply: no 64-bit divide in the sound's code (a
 * slow call, a bit at a time, on the FM-1). Made with 32-bit divides when the tempo changes. */
static uint32_t tick_recip = (uint32_t)((1ull << 40) / (919u << 8));
static uint32_t recip40(uint32_t d)     /* 2^40 / d, d kept to 257 .. 2^24 - 1 (tempos of about 1.7 BPM and up; the player keeps 20 to 400) */
{
    if (d < 257u) d = 257u;
    if (d > 0xFFFFFFu) d = 0xFFFFFFu;
    uint32_t q = 0xFFFFFFFFu / d, r = 0xFFFFFFFFu - q * d + 1u;    /* 2^32 = q d + r */
    if (r == d) { q++; r = 0; }
    return (q << 8) + (r << 8) / d;
}

/* ---- MIDI OUT: notes, CCs and programs over USB-MIDI; no sound ----
 * All of it is sent from the audio context, each message at the frame of the block it was made in (snd_midi_frame).
 * A message the platform's queue cannot take waits in a backlog, and so does every message after it (in order: a
 * note's end never passes the next note's start); the backlog goes first at the next half. CC values a note sends
 * go only when they differ from the last sent on that channel; snd_midi_reset (the transport starting) forgets
 * what was sent, so a play sends the bank, program and CC values again. */
static uint8_t midi_bank_sent[16], midi_prog_sent[16];   /* the last sent on each channel (MIDI_OFF: none yet) */
static uint8_t midi_cc_sent[16][128] PLAT_POOL;          /* the last value sent (MIDI_OFF: none yet) */
/* The backlog holds what the port would not take. Its depth is a stuck-note question, not a throughput one: a
 * message dropped here can be a note's end, and a note whose end was lost rings on the receiver until its
 * channel is reset. The heaviest step a song can write is measured in fw/tests/player_test.c's chords(): eight
 * tracks of MIDI OUT each sounding the seven tones three CHD columns fill, the row's own chord ending as the new
 * one starts -- 112 messages in the one audio half that made them. What shares that half is a table's sends and
 * a program change or two, so the ring holds twice the measured burst. */
#define MBL 256u
static uint32_t midi_bl[MBL];           /* the backlog: status, data 1, data 2 */
static uint32_t midi_bl_r, midi_bl_w, midi_bl_lost;
static int midi_at;                     /* the frame of the half being made the messages are for */
static int midi_tx(uint32_t e)
{
    uint8_t m[3] = { (uint8_t)e, (uint8_t)(e >> 8), (uint8_t)(e >> 16) };
    return plat_midi_tx_at(m, midi_at);
}
void snd_midi_flush(void)
{
    while (midi_bl_r != midi_bl_w && midi_tx(midi_bl[midi_bl_r % MBL]) == 0) midi_bl_r++;
}
void snd_midi_frame(int frame) { midi_at = frame; }
void snd_midi_send(int a, int b, int c)
{
    uint32_t e = (uint32_t)(a & 0xFF) | (uint32_t)(b & 0x7F) << 8 | (uint32_t)(c & 0x7F) << 16;
    if (midi_bl_r == midi_bl_w && midi_tx(e) == 0) return;
    if (midi_bl_w - midi_bl_r < MBL) midi_bl[midi_bl_w++ % MBL] = e;
    else midi_bl_lost++;                /* (a backlog of 128 full: dropped) */
}
void snd_midi_reset(void)
{
    memset(midi_bank_sent, MIDI_OFF, sizeof midi_bank_sent);
    memset(midi_prog_sent, MIDI_OFF, sizeof midi_prog_sent);
    memset(midi_cc_sent, MIDI_OFF, sizeof midi_cc_sent);
}
uint32_t snd_midi_lost(void) { return midi_bl_lost; }
static void midi3(int a, int b, int c) { snd_midi_send(a, b, c); }
static void midi_cc(int ch, int cc, int val)
{
    midi3(0xB0 | ch, cc, val);
    midi_cc_sent[ch][cc & 0x7F] = (uint8_t)(val & 0x7F);
}
static void midi_release(voice_t *v)    /* the held note's end */
{
    if (v->mheld) { midi3(0x80 | v->mch, v->mnote, 0); v->mheld = 0; }
}
static void midi_start(voice_t *v)      /* a note: its bank and program when they changed, its CC values, the note */
{
    const uint8_t *p = v->in.p;
    int ch = (p[MP_CHAN] - 1) & 15;
    if (p[MP_BANK] != MIDI_OFF && p[MP_BANK] != midi_bank_sent[ch]) {
        midi3(0xB0 | ch, 0, p[MP_BANK]);
        midi_bank_sent[ch] = p[MP_BANK];
        midi_prog_sent[ch] = MIDI_OFF;  /* (a new bank: the program again) */
    }
    if (p[MP_PROG] != MIDI_OFF && p[MP_PROG] != midi_prog_sent[ch]) {
        midi3(0xC0 | ch, p[MP_PROG], 0);
        midi_prog_sent[ch] = p[MP_PROG];
    }
    for (int i = 0; i < MIDI_CCS; i++)
        if (p[MP_CCV + i] != MIDI_OFF && midi_cc_sent[ch][p[MP_CC + i] & 0x7F] != (p[MP_CCV + i] & 0x7F))
            midi_cc(ch, p[MP_CC + i], p[MP_CCV + i]);
    int note = v->note < 0 ? 0 : v->note > 127 ? 127 : v->note, vel = v->vel < 1 ? 1 : v->vel > 127 ? 127 : v->vel;
    midi3(0x90 | ch, note, vel);
    v->mheld = 1; v->mnote = (uint8_t)note; v->mch = (uint8_t)ch;
    v->level = (uint8_t)(vel * 2);
}

void snd_init(void)
{
    memset(vc, 0, sizeof vc);
    macro_init(SND_VOICES);
    drum_init(SND_VOICES);
    fx_init();
    snd_midi_reset();
    midi_bl_r = midi_bl_w = 0;
}
const int16_t *snd_sin_tab(void) { return SIN_Q15; }
void snd_tick_frames(uint32_t frames_q8)
{
    if (!frames_q8) frames_q8 = 256u;
    if (frames_q8 != tick_frames_q8) tick_recip = recip40(frames_q8);
    tick_frames_q8 = frames_q8;
}

static uint32_t rnd_next(uint32_t *s)
{
    uint32_t x = *s ? *s : 0x2545F491u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}

/* ---- the modulators ---- */
static void mod_start(voice_t *v, int i)
{
    const f8_mod_t *m = &v->in.mod[i];
    mod_state_t *s = &v->m[i];
    switch (m->type) {
    case MT_AHD: case MT_DRUM:
        s->stage = 1; s->v = 0; s->left = ENV_FRAMES[m->a];
        s->step = (int32_t)(Q15 / (s->left ? s->left : 1));
        if (m->type == MT_DRUM) { s->v = Q15; s->stage = 3; s->left = ENV_FRAMES[m->a]; s->step = (Q15 / 2) / (int32_t)(s->left ? s->left : 1); }
        break;
    case MT_ADSR:
        s->stage = 1; s->v = 0; s->left = ENV_FRAMES[m->a];
        s->step = (int32_t)(Q15 / (s->left ? s->left : 1));
        break;
    case MT_LFO:
        if (m->b != LFO_FREE || !s->stage) { s->ph = 0; s->cycles = 0; }
        s->stage = 1;
        break;
    case MT_TRIG:
        s->stage = 0;                   /* waits for its source */
        break;
    case MT_TRACK: {
        int src = m->src == TRK_VEL || m->src == TRK_VELTO ? v->vel * 2 : v->note;
        int lo = m->b, hi = m->c ? m->c : 255;
        int32_t x = ((src - lo) * Q15) / (hi - lo ? hi - lo : 1);
        s->v = x < 0 ? 0 : x > Q15 ? Q15 : x;
        s->stage = 1;
        break; }
    default:
        s->stage = 0; s->v = 0;
    }
}

static void mod_release(voice_t *v, int i)
{
    const f8_mod_t *m = &v->in.mod[i];
    mod_state_t *s = &v->m[i];
    if (m->type == MT_ADSR && s->stage && s->stage < 5) {
        s->stage = 5;
        s->left = ENV_FRAMES[m->d];
        s->step = s->v / (int32_t)(s->left ? s->left : 1);
        if (s->step < 1) s->step = 1;
    }
}

/* the LFO's shapes: phase (2^32 a cycle) -> Q15 bipolar */
static int32_t lfo_shape(mod_state_t *s, int shape)
{
    uint32_t p = s->ph;
    int32_t x = (int32_t)(p >> 16);     /* 0..65535 */
    switch (shape >= LFO_TICK ? shape - LFO_TICK : shape) {   /* (a T shape: its form is the plain one's) */
    case LFO_TRI: return x < 32768 ? x * 2 - 32767 : 32767 - (x - 32768) * 2;
    case LFO_SIN: return SIN_Q15[p >> 22];
    case LFO_RAMPDN: return 32767 - x;
    case LFO_RAMPUP: return x - 32767;
    case LFO_EXPDN: { int32_t y = (65535 - x) >> 1; return (y * y >> 15) * 2 - 32767; }
    case LFO_EXPUP: { int32_t y = x >> 1; return (y * y >> 15) * 2 - 32767; }
    case LFO_SQUDN: return x < 32768 ? -32767 : 32767;
    case LFO_SQUUP: return x < 32768 ? 32767 : -32767;
    case LFO_RANDOM: return s->rnd;
    case LFO_DRUNK: return s->rnd + (int32_t)(((int64_t)(s->rnd_to - s->rnd) * x) >> 16);
    }
    return 0;
}

/* a block's worth of modulation: the slot's value after SND_BLOCK frames */
static int32_t mod_block(voice_t *v, int i)
{
    const f8_mod_t *m = &v->in.mod[i];
    mod_state_t *s = &v->m[i];
    if (!s->stage || m->type == MT_OFF) return 0;
    const uint32_t rate = s->rate ? s->rate : 256;   /* (MOD RATE's: the frames this block is worth to the slot) */
    switch (m->type) {
    case MT_AHD: case MT_TRIG: case MT_ADSR: case MT_DRUM:
        for (int n = 0; n < 2; n++) {   /* (two half-blocks: a stage change mid-block lands nearer) */
            uint32_t fr = (SND_BLOCK / 2 * rate) >> 8;
            if (fr < 1) fr = 1;
            if (s->stage == 4 || s->stage == 6 || !s->stage) break;
            if (s->left <= fr) {
                s->left = 0;
                if (s->stage == 1) {    /* attack done */
                    s->v = Q15;
                    if (m->type == MT_ADSR) { s->stage = 3; s->left = ENV_FRAMES[m->b];
                        int32_t sus = m->c * Q15 / 255; s->step = (Q15 - sus) / (int32_t)(s->left ? s->left : 1); }
                    else { s->stage = 2; s->left = ENV_FRAMES[m->b]; }
                } else if (s->stage == 2) {     /* hold done */
                    s->stage = 3; s->left = ENV_FRAMES[m->c];
                    s->step = (m->type == MT_DRUM ? s->v : Q15) / (int32_t)(s->left ? s->left : 1);
                } else if (s->stage == 3) {     /* decay done */
                    if (m->type == MT_ADSR) { s->v = m->c * Q15 / 255; s->stage = 4; }
                    else if (m->type == MT_DRUM && s->left == 0 && s->v > Q15 / 2) { s->v = Q15 / 2; s->stage = 2;
                        s->left = ENV_FRAMES[m->b]; }
                    else { s->v = 0; s->stage = 6; }
                } else if (s->stage == 5) { s->v = 0; s->stage = 6; }
            } else {
                s->left -= fr;
                if (s->stage == 1) s->v += s->step * (int32_t)fr;
                else if (s->stage == 3 || s->stage == 5) s->v -= s->step * (int32_t)fr;
                if (s->v > Q15) s->v = Q15;
                if (s->v < 0) s->v = 0;
            }
        }
        return s->v;
    case MT_LFO: {
        /* FREQ: cycles a step = c / 256 (a T shape: a tick, the M8's tick rate -- six times as fast at six ticks
         * a step) */
        uint32_t inc = (uint32_t)(((uint64_t)m->c * tick_recip) >> 8);   /* (c << 32) / tick frames: a frame, 2^32 a cycle */
        if (m->a < LFO_TICK) inc /= 6;
        uint32_t was = s->ph;
        uint64_t adv = ((uint64_t)inc * SND_BLOCK * rate) >> 8;
        s->ph += (uint32_t)(adv > 0xFFFFFFF0u ? 0xFFFFFFF0u : adv);   /* (at most a cycle a block: one wrap seen) */
        if (s->ph < was) {              /* a cycle done */
            s->cycles++;
            s->rnd = s->rnd_to;
            s->rnd_to = (int32_t)(rnd_next(&s->seed) >> 17) - 16384;
            s->rnd_to *= 2;
            if (m->b == LFO_ONCE) { s->stage = 2; return 0; }
            if (m->b == LFO_HOLD) { s->stage = 3; s->ph = was; }
        }
        if (s->stage == 2) return 0;
        if (s->stage == 3) return lfo_shape(s, m->a);
        return lfo_shape(s, m->a);
    }
    case MT_TRACK:
        return s->v;
    }
    return 0;
}

/* ---- WAVSYNTH's table ---- */
static void wave_build(voice_t *v, const uint8_t *p)
{
    int shape = p[WP_SHAPE] % WS_SHAPES, size = p[WP_SIZE], mult = p[WP_MULT], warp = p[WP_WARP], mirror = p[WP_MIRROR];
    int len = size ? size + 1 : 256;
    int reps = 1 + mult / 32;
    int w = 128 + warp / 2;             /* the skew's knee: 128 (none) .. 255 */
    int mir = mirror;                   /* the mirror's place in the 256-wide cycle, 0 none: the M8's "0 to 200%",
                                         * 80 (100%) the middle -- a saw folds to a triangle -- and FF the end, as
                                         * good as none. (It was mirror * 2, so 80 up was past the cycle: dead) */
    uint32_t seed = 0xACE1u;
    v->wave_len = (uint16_t)len;
    memcpy(v->wave_key, p, 5);
    for (int i = 0; i < len; i++) {
        int q = (i * 256 / len * reps) & 255;
        if (w > 128) q = q < w ? q * 128 / w : 128 + (q - w) * 128 / (256 - w);
        if (mir && q > mir) { q = 2 * mir - q; if (q < 0) q = 0; }
        int s;
        switch (shape) {
        case WS_PULSE12: s = q < 32 ? 127 : -128; break;
        case WS_PULSE25: s = q < 64 ? 127 : -128; break;
        case WS_PULSE50: s = q < 128 ? 127 : -128; break;
        case WS_PULSE75: s = q < 192 ? 127 : -128; break;
        case WS_SAW: s = q - 128; break;
        case WS_TRI: s = q < 128 ? q * 2 - 128 : 383 - q * 2; break;
        case WS_SINE: s = SIN_Q15[(q * 4) & 1023] >> 8; break;
        case WS_NOISE_PITCHED: case WS_NOISE: s = (int)(rnd_next(&seed) >> 24) - 128; break;
        default: s = ((q * 3 + 64) & 255) - 128; break;   /* OVERFLOW: a wrapped, folded ramp */
        }
        v->wave[i] = (int8_t)s;
    }
}

/* ---- the engines: a block of mono samples, 16-bit scale ---- */
static void render_wav(voice_t *v, int32_t *out, uint32_t inc, int noise)
{
    uint32_t ph = v->phase;
    uint32_t step = (uint32_t)(((uint64_t)inc * v->wave_len) >> 8);   /* the table: len * 2^24 a cycle */
    if (noise) {
        uint32_t l = v->lfsr ? v->lfsr : 0xBEEFu;
        for (int i = 0; i < SND_BLOCK; i++) {
            l ^= l << 13; l ^= l >> 17; l ^= l << 5;
            out[i] = ((int32_t)(l >> 17) - 16384) * 2;
        }
        v->lfsr = l;
        return;
    }
    for (int i = 0; i < SND_BLOCK; i++) {
        out[i] = (int32_t)v->wave[ph >> 24] * 256;
        ph += step;
        if ((ph >> 24) >= v->wave_len) ph -= (uint32_t)v->wave_len << 24;
    }
    v->phase = ph;
}

/* the FM operators' shapes: phase -> Q15 (saved by number: append only -- SW6 and NOISE came after IMP) */
#define FM_SHAPES 12
static inline int32_t op_wave(int shape, uint32_t ph, uint32_t *rng)
{
    int32_t s = SIN_Q15[ph >> 22];
    switch (shape % FM_SHAPES) {
    case 0: return s;
    case 1: return s < 0 ? -s : s;                          /* SW2: rectified */
    case 2: return (int32_t)(((int64_t)s * (s < 0 ? -s : s)) >> 15);   /* SW3 */
    case 3: return s > 0 ? s : 0;                            /* SW4: half */
    case 4: return (int32_t)(((int64_t)s * s) >> 15) * (s < 0 ? -1 : 1);   /* SW5 */
    case 5: { int32_t x = (int32_t)(ph >> 16); return x < 32768 ? x * 2 - 32767 : 32767 - (x - 32768) * 2; }
    case 6: return (int32_t)(ph >> 16) - 32768;              /* SAW */
    case 7: return ph < 0x80000000u ? 32767 : -32767;        /* SQU */
    case 8: return ph < 0x40000000u ? 32767 : -32767;        /* PUL */
    case 9: return ph < 0x08000000u ? 32767 : 0;             /* IMP */
    case 10: return ph < 0x80000000u ? SIN_Q15[(ph >> 21) & 1023] : 0;   /* SW6: a sine at twice the rate, its
                                                              * first half-cycle only (the classic FM W5) */
    default: {                                               /* NOISE: white, a sample a draw (the phase unheard) */
        uint32_t x = *rng ? *rng : 0xBEEFu;
        x ^= x << 13; x ^= x >> 17; x ^= x << 5; *rng = x;
        return (int32_t)(x >> 16) - 32768; }
    }
}

/* the algorithms: for each operator, the bits of the operators that modulate it; and the carriers */
static const uint8_t ALG_MOD[12][4] = {
    { 0, 1, 2, 4 }, { 0, 0, 3, 4 }, { 0, 1, 0, 6 }, { 0, 1, 1, 6 }, { 0, 0, 0, 7 }, { 0, 1, 2, 2 },
    { 0, 1, 0, 4 }, { 0, 1, 1, 1 }, { 0, 1, 1, 0 }, { 0, 1, 0, 0 }, { 0, 0, 0, 0 }, { 0, 1, 2, 0 },
};
static const uint8_t ALG_CAR[12] = { 8, 8, 8, 8, 8, 12, 10, 14, 14, 14, 15, 12 };

static uint32_t note_inc(int32_t pq);
static inline int clampu8(int x);

/* pq: the note's pitch, Q8 semitones (modulated); mods: MOD1-4 as modulated now (0..255 each). Each operator's two
 * MOD slots (FP_OPMOD) pick one of MOD1-4 and what it drives on that operator, as the M8's: LEV scales its level
 * from 0 to its own, RAT adds 0 to +16.00 to its ratio, PIT adds 0 to +12 semitones, FBK scales its feedback
 * from 0 to its own. With every slot OFF (a new FMSYNTH, a song from before them) the operators are as set. */
static void render_fm(voice_t *v, int32_t *out, int32_t pq, const int *mods)
{
    const uint8_t *p = v->in.p;
    int alg = p[FP_ALGO] % 12;
    uint32_t oinc[4];
    int32_t lev[4], fb[4];
    int ncar = 0;
    for (int o = 0; o < 4; o++) {
        const uint8_t *op = p + FP_OP + o * FP_OP_SIZE;
        int32_t ratio = op[FP_OP_RATIO], semi_q8 = 0;   /* (ratio: 1/16ths, 10 = 1.00) */
        lev[o] = op[FP_OP_LEVEL]; fb[o] = op[FP_OP_FB];
        for (int k = 0; k < 2; k++) {
            const int s = p[FP_OPMOD + o * 2 + k];
            if (s <= 0 || s >= FM_OPMOD_COUNT) continue;
            const int32_t mv = clampu8(mods[(s - 1) / FMT_COUNT]);
            switch ((s - 1) % FMT_COUNT) {
            case FMT_LEV: lev[o] = lev[o] * mv / 255; break;
            case FMT_RAT: ratio += mv * 256 / 255; break;
            case FMT_PIT: semi_q8 += mv * 12 * 256 / 255; break;
            default: fb[o] = fb[o] * mv / 255; break;
            }
        }
        oinc[o] = (uint32_t)(((uint64_t)note_inc(pq + semi_q8) * (uint32_t)ratio) >> 4);
        if (ALG_CAR[alg] & (1 << o)) ncar++;
    }
    for (int i = 0; i < SND_BLOCK; i++) {
        int32_t y[4], mix = 0;
        for (int o = 0; o < 4; o++) {
            const uint8_t *op = p + FP_OP + o * FP_OP_SIZE;
            /* the modulation in: each modulator's output at its own level (an operator's LEV is its volume, the
             * M8's -- as a modulator, its depth). It was the sum at the receiver's level, so a modulator's own
             * LEV did nothing: A's, a modulator in 11 of the 12 algorithms, was dead (cmds_test, FMA) */
            int64_t m = 0;
            for (int k = 0; k < o; k++)
                if (ALG_MOD[alg][o] & (1 << k)) m += (int64_t)y[k] * lev[k];
            m *= 256;
            m += ((int64_t)v->fprev[o] * fb[o]) * 64;
            int32_t s = op_wave(op[FP_OP_SHAPE], v->fph[o] + (uint32_t)m, &v->lfsr);
            v->fprev[o] = s;
            v->fph[o] += oinc[o];
            y[o] = s;
            if (ALG_CAR[alg] & (1 << o)) mix += (s * lev[o]) >> 8;
        }
        out[i] = mix / ncar;
    }
}

static inline int32_t clamp16(int32_t x) { return x > 32767 ? 32767 : x < -32768 ? -32768 : x; }
static inline int clampu8(int x) { return x < 0 ? 0 : x > 255 ? 255 : x; }

/* ---- SAMPLER ---- */
/* what each play mode does with the region: the REP and BPM modes play as FWD, REV or FWD PP at a locked speed */
enum { SB_FWD, SB_REV, SB_FWDLOOP, SB_REVLOOP, SB_FWDPP, SB_REVPP, SB_OSC, SB_OSCREV, SB_OSCPP };
static const uint8_t SM_BASE[SM_MODES] = { SB_FWD, SB_REV, SB_FWDLOOP, SB_REVLOOP, SB_FWDPP, SB_REVPP, SB_OSC,
                                           SB_OSCREV, SB_OSCPP, SB_FWD, SB_REV, SB_FWDPP, SB_FWD, SB_REV, SB_FWDPP };
#define SMP_ROOT    48                  /* C-4 plays a sample at its rate */
#define SMP_SLICE0  53                  /* F-4, the lowest key at the default OCT 3, plays slice 00 */
#define SMP_MAXSTEP (64 << 16)          /* a frame's step at most: 64 of the sample's frames */

#define SMP_UMAXSTEP (8 << 16)          /* a bank sample's: 8 frames a frame -- ADPCM decodes every frame it passes,
                                         * so this is its cost: 16 measured ~2.3x HARMONICS X8 on the host's CPU TEST
                                         * with all eight at the cap, 8 about half that (3 octaves over C-4 for a
                                         * 44.1 kHz sample, 4 for 22 kHz; past that the pitch stops rising) */
/* a bank sample's kstep (as smp_info_t's): its rate times this, >> 32 (no divide in the sound) */
#define SMP_KRATE ((uint64_t)SMP_ROOT_RECIP * 4294967296ull / PLAT_RATE)

/* ---- the sample bank (store/bank.h): published from the main loop (snd_bank_set), read in place ---- */
static const bank_hdr_t *volatile ubank;    /* the one played (null: none) */
static const uint8_t *volatile ubase;       /* its entries' offsets count from here */
static volatile uint8_t ugen;               /* + 1 at each publish: a voice's window keyed to it */
static const bank_hdr_t *ureal;             /* bank.c's (snd_bank_set) */
static uint8_t ubench;                      /* the CPU TEST's stand-in in its place (snd_bank_bench) */
/* the CPU TEST's bank when it plays user samples: eight entries over the built-in samples' bytes read as ADPCM (a
 * noise, but a decoder's every cost: the CPU's figure is the point) */
#define UB_BLOCKS ((uint32_t)sizeof SMP_DATA / BANK_BLOCK_BYTES)
#define UB_E(n, i) { n, 0, 0, 0, UB_BLOCKS * BANK_BLOCK_BYTES, UB_BLOCKS * BANK_BLOCK_FRAMES, 0, 44100, 0xBE00 + i }
static const bank_hdr_t UBENCH = { "FM8S", 1, 8, { 0, 0 }, 0, 0,
    { UB_E("TEST 1", 1), UB_E("TEST 2", 2), UB_E("TEST 3", 3), UB_E("TEST 4", 4),
      UB_E("TEST 5", 5), UB_E("TEST 6", 6), UB_E("TEST 7", 7), UB_E("TEST 8", 8) }, 0 };
static void upublish(void)              /* (the audio reads ugen, ubank, ubase, ugen: a change between is seen) */
{
    const bank_hdr_t *h = ubench ? &UBENCH : ureal;
    ubank = 0;
    ugen++;
    ubase = ubench ? SMP_DATA : (const uint8_t *)ureal;
    ubank = h;
}
void snd_bank_set(const bank_hdr_t *h) { ureal = h; upublish(); }
void snd_bank_bench(int on) { if (ubench != !!on) { ubench = (uint8_t)!!on; upublish(); } }

/* (main loop) bank slot u's entry, if it holds a sample */
static const bank_entry_t *uentry(int u)
{
    const bank_hdr_t *h = ubank;
    if (!h || u < 0 || u >= SMP_BANK_SLOTS || u >= h->count || !h->e[u].frames) return 0;
    return &h->e[u];
}
_Static_assert(SMP_COUNT == SMP_GONE && SMP_GONE + 1 == SMP_BANK_FIRST, "the built-ins, the gone one, the bank");
int snd_sample_count(void) { return SMP_BANK_FIRST + SMP_BANK_SLOTS; }
int snd_sample_builtin(int i) { return i >= 0 && i < SMP_BANK_FIRST; }
const char *snd_sample_name(int i)
{
    if (i >= 0 && i < SMP_COUNT) return SMP_INFO[i].name;
    if (i == SMP_GONE) return "----";
    if (i < 0 || i >= SMP_BANK_FIRST + SMP_BANK_SLOTS) return "?";
    static char b[2][4 + BANK_NAME + 1];
    static uint8_t n;
    char *s = b[n++ & 1];
    int u = i - SMP_BANK_FIRST, k = 0;
    s[0] = 'U'; s[1] = (char)('0' + (u + 1) / 10); s[2] = (char)('0' + (u + 1) % 10); s[3] = ' ';
    const bank_entry_t *e = uentry(u);
    if (!e) { memcpy(s + 4, "----", 5); return s; }
    for (; k < BANK_NAME && e->name[k]; k++) {   /* (the page's bytes: upper case, the font's, else '?') */
        char c = e->name[k];
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        s[4 + k] = c >= ' ' && c <= 'Z' ? c : c == '_' || c == '-' ? c : '?';
    }
    while (k && s[3 + k] == ' ') k--;
    s[4 + k] = 0;
    return s;
}
int snd_sample_slices(int i)
{
    if (i >= 0 && i < SMP_COUNT) return SMP_INFO[i].nslices;
    const bank_entry_t *e = uentry(i - SMP_BANK_FIRST);
    return e ? e->slices : 0;
}
uint16_t snd_sample_id(int i)
{
    const bank_entry_t *e = uentry(i - SMP_BANK_FIRST);
    return e ? e->id : 0;
}
int snd_sample_missing(const f8_inst_t *in)
{
    int i = in->p[SP_SAMPLE];
    if (in->type != IT_SAMPLER || i < SMP_COUNT) return 0;
    const bank_entry_t *e = uentry(i - SMP_BANK_FIRST);
    uint16_t sid = (uint16_t)(in->p[SP_SID] | in->p[SP_SID + 1] << 8);
    return !e || (sid && e->id != sid);
}

static uint32_t note_inc(int32_t pq)
{
    if (pq < 0) pq = 0;
    if (pq > 127 * 256) pq = 127 * 256;
    return (uint32_t)(((uint64_t)NOTE_INC[pq >> 8] * FINE_Q16[pq & 255]) >> 16);
}
uint32_t snd_note_inc(int32_t pq) { return note_inc(pq); }

/* the region a note plays (frames into the sample): its start, loop start and end (exclusive); start < end, and
 * start <= loop < end */
typedef struct { int32_t start, loop, end; } smp_region_t;
/* what a note plays from: a built-in sample (mu-law) or a bank one (ADPCM) */
typedef struct {
    const uint8_t *data;
    int32_t len;                        /* frames */
    int nslices;
    const uint32_t *slices;             /* the built-ins' markers */
    const uint8_t *utab;                /* a bank sample's slices' table (u32, little-endian), or null: even ones */
    uint32_t kstep;
    uint8_t user;
} smp_src_t;
/* a slice's first frame: the built-ins' as written; a bank sample's clamped into it (the page's numbers) */
static int32_t smp_slice(const smp_src_t *s, int k)
{
    if (!s->user) return (int32_t)s->slices[k];
    if (!s->utab) return (int32_t)((uint32_t)s->len * (uint32_t)k / (uint32_t)s->nslices);   /* (len < 2^19, k < 2^8) */
    const uint8_t *q = s->utab + 4 * k;
    uint32_t f = q[0] | q[1] << 8 | q[2] << 16 | (uint32_t)q[3] << 24;
    return f < (uint32_t)s->len ? (int32_t)f : s->len - 1;
}
static void smp_region(const voice_t *v, const smp_src_t *si, int st, int lp, int ln, smp_region_t *r)
{
    int32_t r0 = 0, r1 = si->len;
    /* a slice: SLI's, else with SLICE on the note's (F-4 the first, wrapping); a sample without markers is one */
    if (si->nslices && (v->scue != F8_NONE || v->in.p[SP_SLICE])) {
        int k = (v->scue != F8_NONE ? v->scue : v->note - SMP_SLICE0) % si->nslices;
        if (k < 0) k += si->nslices;
        r0 = smp_slice(si, k);
        r1 = k + 1 < si->nslices ? smp_slice(si, k + 1) : si->len;
        if (r1 <= r0) r1 = r0 + 1;      /* (a bank's markers out of order: a frame) */
    }
    int32_t n = r1 - r0;
    r->start = r0 + (int32_t)(((int64_t)n * st) >> 8);
    r->end = r0 + (int32_t)(((int64_t)n * (ln + 1)) >> 8);
    if (r->end <= r->start) r->end = r->start + 1;
    r->loop = r->start + (int32_t)(((int64_t)(r->end - r->start) * lp) >> 8);
}

/* IMA ADPCM (the standard tables) */
static const int16_t IMA_STEP[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
    5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
    27086, 29794, 32767 };
static const int8_t IMA_IDX[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
/* frame f decoded from the state (*pr, *ix): a block's first frame takes its state from the block (clamped: the
 * bytes are the page's) */
static inline int32_t ima_frame(const uint8_t *d, int32_t f, int32_t *pr, int *ix)
{
    const uint8_t *b = d + (uint32_t)(f >> 7) * BANK_BLOCK_BYTES;
    if (!(f & 127)) { *pr = (int16_t)(b[0] | b[1] << 8); *ix = b[2] > 88 ? 88 : b[2]; }
    int n = b[4 + ((f & 127) >> 1)];
    if (f & 1) n >>= 4;
    int32_t st = IMA_STEP[*ix], df = st >> 3;
    if (n & 4) df += st;
    if (n & 2) df += st >> 1;
    if (n & 1) df += st >> 2;
    int32_t y = *pr + (n & 8 ? -df : df);
    *pr = y = clamp16(y);
    int k = *ix + IMA_IDX[n & 7];
    *ix = k < 0 ? 0 : k > 88 ? 88 : k;
    return y;
}
/* the window from f0 (UWIN-aligned, under len) decoded into v->uc */
static void uwin(voice_t *v, const smp_src_t *s, int32_t f0)
{
    ucache_t *c = &v->uc;
    int32_t f = c->next, pr = c->pred;
    int ix = c->idx;
    if (f < 0 || f > f0 || (f >> 7) != (f0 >> 7)) f = f0 & ~127;   /* (its block's start: the state from there) */
    for (; f < f0; f++) ima_frame(s->data, f, &pr, &ix);
    int k = 0;
    for (; k < UWIN && f < s->len; k++, f++) c->x[k] = (int16_t)ima_frame(s->data, f, &pr, &ix);
    c->pred = (int16_t)pr; c->idx = (uint8_t)ix; c->next = f;
    if (k == UWIN && f < s->len) { c->x[k] = (int16_t)ima_frame(s->data, f, &pr, &ix); k++; }   /* (state kept) */
    for (; k <= UWIN; k++) c->x[k] = c->x[k - 1];   /* past the end: the last frame (k >= 1: f0 < len) */
    c->f0 = f0;
}
/* frames idx and idx + 1 of a bank sample (the last again past its end) */
static inline const int16_t *uat(voice_t *v, const smp_src_t *s, int32_t idx)
{
    int32_t f0 = idx & ~(UWIN - 1);
    if (v->uc.f0 != f0) uwin(v, s, f0);
    return &v->uc.x[idx - f0];
}

/* the note's sample: a built-in, or a bank slot holding the sample SP_SID names, or any, SP_SID 0 (else 0: it plays
 * nothing) */
static int smp_src(voice_t *v, smp_src_t *s)
{
    const uint8_t *p = v->in.p;
    int i = p[SP_SAMPLE];
    if (i < SMP_COUNT) {
        const smp_info_t *si = &SMP_INFO[i];
        s->data = SMP_DATA + si->off; s->len = (int32_t)si->len; s->nslices = si->nslices;
        s->slices = SMP_SLICES + si->slice0; s->utab = 0; s->kstep = si->kstep; s->user = 0;
        return 1;
    }
    uint8_t g = ugen;
    const bank_hdr_t *h = ubank;
    const uint8_t *base = ubase;
    if (ugen != g || !h) return 0;      /* (published while read: none this block) */
    int u = i - SMP_BANK_FIRST;
    if (u < 0 || u >= SMP_BANK_SLOTS || u >= h->count) return 0;
    const bank_entry_t *e = &h->e[u];
    uint16_t sid = (uint16_t)(p[SP_SID] | p[SP_SID + 1] << 8);
    if (!e->frames || (sid && e->id != sid)) return 0;   /* (SID 0: set on an empty slot, whatever fills it) */
    s->data = base + e->off; s->len = (int32_t)e->frames; s->nslices = e->slices; s->slices = 0;
    s->utab = e->slice_at ? base + e->slice_at : 0;
    s->kstep = (uint32_t)(((uint64_t)e->rate * SMP_KRATE) >> 32);
    s->user = 1;
    if (v->uc.slot != i || v->uc.gen != g) { v->uc.slot = (uint8_t)i; v->uc.gen = g; v->uc.f0 = v->uc.next = -1; }
    return 1;
}

static void render_smp(voice_t *v, int32_t *out, int32_t pq, const int *ep)
{
    const uint8_t *p = v->in.p;
    smp_src_t src;
    const smp_src_t *si = &src;
    if (!smp_src(v, &src)) {            /* no such sample: silence, and the voice done (as at a one-shot's end) */
        memset(out, 0, SND_BLOCK * sizeof *out);
        v->sdone = 1; v->killing = 1; v->sended = !v->soff;
        return;
    }
    const uint8_t *data = si->data;
    int mode = p[SP_PLAY] % SM_MODES, base = SM_BASE[mode];
    smp_region_t r;
    smp_region(v, si, clampu8(ep[0]), clampu8(ep[1]), clampu8(ep[2]), &r);
    int deg = clampu8(ep[3]);

    if (v->sseek) {
        v->sseek = 0; v->sdone = 0; v->shold = 0;
        int back = base == SB_REV || base == SB_REVLOOP || base == SB_REVPP || base == SB_OSCREV;
        int32_t at = back ? r.end - 1 : base == SB_OSC || base == SB_OSCPP ? r.loop : r.start;
        v->spos = (int64_t)at << 16;
        v->sdir = (int8_t)(back ? -1 : 1);
    }
    if (v->sdone) { memset(out, 0, SND_BLOCK * sizeof *out); return; }

    /* the step: a frame's advance in the sample, Q16 */
    pq += (int32_t)p[SP_DETUNE] - 128;  /* DETUNE: +-1/2 semitone */
    int nonote = p[SP_SLICE] || v->scue != F8_NONE || mode >= SM_REPBPM;   /* the note picks a slice / is ignored */
    if (nonote) pq += (SMP_ROOT - v->note) * 256;
    int64_t step;
    if (base >= SB_OSC) {               /* the loop region a cycle of the note's pitch */
        step = ((int64_t)(r.end - r.loop) * note_inc(pq)) >> 16;
        if (base == SB_OSCPP) step *= 2;
    } else if (mode >= SM_REPITCH) {    /* the region over STEPS steps (6 ticks a step) */
        uint32_t steps = p[SP_STEPS] ? p[SP_STEPS] : 1u;
        uint64_t x = ((uint64_t)(uint32_t)(r.end - r.start) * tick_recip) >> 16;    /* len 2^24 / tick frames Q8 */
        if (x > 0xFFFFFFFFu) x = 0xFFFFFFFFu;
        step = (uint32_t)x / (6u * steps);
        step = (step * (int64_t)(((uint64_t)note_inc(pq) * SMP_ROOT_RECIP) >> 32)) >> 16;   /* the note's ratio */
    } else {
        step = (int64_t)(((uint64_t)note_inc(pq) * si->kstep) >> 32);   /* rate / PLAT_RATE at C-4 */
    }
    if (step < 1) step = 1;
    if (step > SMP_MAXSTEP) step = SMP_MAXSTEP;
    if (si->user && step > SMP_UMAXSTEP) step = SMP_UMAXSTEP;

    const int64_t startq = (int64_t)r.start << 16, loopq = (int64_t)r.loop << 16, endq = (int64_t)r.end << 16;
    const int64_t lenq = endq - loopq;
    const int32_t last = si->len - 1;
    int hold = 1 + (deg >> 5);
    int32_t mask = ~((1 << (deg / 24)) - 1);
    int64_t pos = v->spos;
    int dir = v->sdir;
    int i = 0;
    for (; i < SND_BLOCK; i++) {
        int32_t idx = (int32_t)(pos >> 16);
        if (idx < 0) idx = 0;
        if (idx > last) idx = last;
        int32_t x, y;
        if (si->user) { const int16_t *q = uat(v, si, idx); x = q[0]; y = q[1]; }
        else { x = SMP_ULAW[data[idx]]; y = 0; }
        if (!deg) {                     /* linear between this frame and the next */
            if (!si->user) y = SMP_ULAW[data[idx < last ? idx + 1 : idx]];
            x += (int32_t)(((int64_t)(y - x) * (pos & 0xFFFF)) >> 16);
        } else {                        /* DEGRADE: no interpolation, held frames, fewer bits */
            if (!v->shold) { v->sheld = x & mask; v->shold = (uint8_t)hold; }
            v->shold--;
            x = v->sheld;
        }
        out[i] = x;
        pos += dir > 0 ? step : -step;
        switch (base) {
        case SB_FWD:
            if (pos >= endq) v->sdone = 1;
            break;
        case SB_REV:
            if (pos < startq) v->sdone = 1;
            break;
        case SB_FWDLOOP: case SB_OSC:   /* (the overshoot is under a step, 2^22: a 32-bit remainder, seldom) */
            if (pos >= endq) { int64_t d = pos - endq; if (d >= lenq) d = (int32_t)d % (int32_t)lenq; pos = loopq + d; }
            break;
        case SB_REVLOOP: case SB_OSCREV:
            if (pos < loopq) { int64_t d = loopq - pos - 1; if (d >= lenq) d = (int32_t)d % (int32_t)lenq; pos = endq - 1 - d; }
            break;
        default:                        /* the ping-pongs, between LOOP ST and the end */
            if (dir > 0 && pos >= endq) { pos = 2 * endq - pos - 1; dir = -1; if (pos < loopq) pos = loopq; }
            else if (dir < 0 && pos < loopq) { pos = 2 * loopq - pos; dir = 1; if (pos >= endq) pos = endq - 1; }
        }
        if (v->sdone) { i++; break; }
    }
    for (; i < SND_BLOCK; i++) out[i] = 0;
    v->spos = pos;
    v->sdir = (int8_t)dir;
    if (v->sdone) { v->killing = 1; v->sended = !v->soff; }   /* the end: the voice is done */
}

/* ---- MACROSYN: Braids' oscillator (macro.h), then REDUX (held samples) and DEGRADE (fewer bits), as Braids'
 * own RATE and BITS settings do outside its oscillator ---- */
static void render_macro(voice_t *v, int32_t *out, int32_t pq, const int *ep)
{
    int16_t s[SND_BLOCK];
    const uint8_t *p = v->in.p;
    macro_render((int)(v - vc), p[XP_SHAPE] % MACRO_SHAPES, pq >> 1, clampu8(ep[0]) << 7, clampu8(ep[1]) << 7, s,
                 SND_BLOCK);
    int redux = clampu8(ep[2]), deg = clampu8(ep[3]);
    if (!redux && !deg) {
        for (int i = 0; i < SND_BLOCK; i++) out[i] = s[i];
        return;
    }
    int hold = 1 + (redux >> 3);        /* 1 .. 32 samples */
    int32_t mask = ~((1 << (deg / 18)) - 1);   /* down to 2 bits */
    for (int i = 0; i < SND_BLOCK; i++) {
        if (!v->shold) { v->sheld = s[i] & mask; v->shold = (uint8_t)hold; }
        v->shold--;
        out[i] = v->sheld;
    }
}

/* ---- the voice's block ---- */

/* a block's loudest sample as the meters show it: 0-255 of the 16-bit scale, so 0 dB (a full-scale peak) is
 * 0xFF and a bar's height is its amplitude (the M8's: a mix at -6 dB stands at half the meter) */
/* a block's channel's meter: 0-255 of the 16-bit scale, so full scale (0 dBFS) is the bar's 0x80 and a signal
 * over it goes on up (the mixer's red). A signal at -6 dB stands at half the bar. */
#define meter_map(a) snd_meter_map(a)   /* (voice.h: the meters' scale, by the ear) */


/* AMP and LIM before the filter (CLIP, SIN, FOLD, WRAP), g its gain (Q8) */
static void amp_pre(int32_t *buf, int32_t g, int lim)
{
    for (int i = 0; i < SND_BLOCK; i++) {
        int32_t x = (buf[i] * g) >> 8;
        switch (lim) {
        case LIM_SIN: x = SIN_Q15[((uint32_t)(x + 32768) >> 6) & 1023]; break;
        case LIM_FOLD: while (x > 32767 || x < -32768) x = x > 32767 ? 65534 - x : -65536 - x; break;
        case LIM_WRAP: x = (int16_t)x; break;
        default: x = clamp16(x);
        }
        buf[i] = x;
    }
}
/* ZDF LP / HP: the trapezoidal state-variable filter (Zavalishin's / Simper's), stable at any cutoff and resonance
 * without oversampling; its two integrators' state in *lpp and *bpp, as the other kind's */
static void filter_zdf(int32_t *buf, int hp, int cutoff, int res, int32_t *lpp, int32_t *bpp)
{
    int32_t g = (int32_t)CUTOFF_G[cutoff];
    int32_t k = 65536 - res * 250;      /* Q16 damping, as the other kind's: 1 .. ~0.03 */
    if (k < 1500) k = 1500;
    uint32_t den = 65536u + (uint32_t)(((int64_t)g * (g + k)) >> 16);   /* (at most ~0.5e6: 32 bits) */
    int32_t a1 = (int32_t)(0xFFFFFFFFu / den), a2 = (int32_t)(((int64_t)g * a1) >> 16), a3 = (int32_t)(((int64_t)g * a2) >> 16);
    int32_t s1 = *bpp, s2 = *lpp;
    for (int i = 0; i < SND_BLOCK; i++) {
        int32_t x = buf[i] * 256;        /* Q8 inside */
        int32_t v3 = x - s2;
        int32_t v1 = (int32_t)(((int64_t)a1 * s1 + (int64_t)a2 * v3) >> 16);
        int32_t v2 = s2 + (int32_t)(((int64_t)a2 * s1 + (int64_t)a3 * v3) >> 16);
        s1 = 2 * v1 - s1; s2 = 2 * v2 - s2;
        if (s1 > (1 << 27)) s1 = 1 << 27;
        if (s1 < -(1 << 27)) s1 = -(1 << 27);
        if (s2 > (1 << 27)) s2 = 1 << 27;
        if (s2 < -(1 << 27)) s2 = -(1 << 27);
        int32_t o = hp ? x - (int32_t)(((int64_t)k * v1) >> 16) - v2 : v2;
        buf[i] = o >> 8;
    }
    *bpp = s1; *lpp = s2;
}
/* the filter: a 2x oversampled state-variable filter, its state *lpp and *bpp (and LP>HP's one-pole, *hpp) */
static void filter_block(int32_t *buf, int type, int cutoff, int res, int32_t *lpp, int32_t *bpp, int32_t *hpp)
{
    if (type == FLT_ZLP || type == FLT_ZHP) { filter_zdf(buf, type == FLT_ZHP, cutoff, res, lpp, bpp); return; }
    int32_t f = CUTOFF_F[cutoff];       /* Q16 */
    int32_t q = 65536 - res * 250;      /* Q16 damping: 1 .. ~0.03 */
    if (q < 1500) q = 1500;
    /* LP>HP: the low-pass without resonance, RES the one-pole high-pass's cutoff after it (CUTOFF's curve, its
     * coefficient a share of the way a sample: under one, so it stays a filter at the top) */
    int32_t ha = 0, h1 = hpp ? *hpp : 0;
    if (type == FLT_LPHP) { q = 65536; ha = CUTOFF_F[res] * 2; if (ha > 58000) ha = 58000; }
    int32_t lp = *lpp, bp = *bpp;
    for (int i = 0; i < SND_BLOCK; i++) {
        int32_t x = buf[i] * 256, hp = 0, o = 0;    /* Q8 inside */
        for (int k = 0; k < 2; k++) {
            lp += (int32_t)(((int64_t)f * bp) >> 16);
            hp = x - lp - (int32_t)(((int64_t)q * bp) >> 16);
            bp += (int32_t)(((int64_t)f * hp) >> 16);
            if (lp > (1 << 26)) lp = 1 << 26;
            if (lp < -(1 << 26)) lp = -(1 << 26);
            if (bp > (1 << 26)) bp = 1 << 26;
            if (bp < -(1 << 26)) bp = -(1 << 26);
        }
        switch (type) {
        case FLT_LP: o = lp; break;
        case FLT_HP: o = hp; break;
        case FLT_BP: o = bp; break;
        case FLT_LPHP: h1 += (int32_t)(((int64_t)(lp - h1) * ha) >> 16); o = lp - h1; break;
        default: o = x - bp;
        }
        buf[i] = o >> 8;
    }
    *lpp = lp; *bpp = bp;
    if (hpp) *hpp = h1;
}
/* AMP after the filter (POST, POST:AD) */
static void amp_post(int32_t *buf, int32_t g, int lim)
{
    for (int i = 0; i < SND_BLOCK; i++) {
        int32_t x = (buf[i] * g) >> 8;
        switch (lim) {
        case LIM_POSTAD: {              /* soft: x - x^3 / 3 on a 1.5x range */
            int32_t y = x * 2 / 3;
            if (y > 32767) y = 32767;
            if (y < -32768) y = -32768;
            x = y - (int32_t)(((int64_t)y * y >> 15) * y / 3 >> 15);
            x = x * 3 / 2;
            break; }
        case LIM_POSTW1:                /* a fold at full scale (the reflection, as FOLD's before the filter) */
            while (x > 32767 || x < -32768) x = x > 32767 ? 65534 - x : -65536 - x;
            break;
        case LIM_POSTW2:                /* a sine fold: full scale a quarter of the sine, more gain more folds */
            x = SIN_Q15[(uint32_t)(x >> 7) & 1023];
            break;
        case LIM_POSTW3:                /* a double fold: the reflections at half scale, twice as dense, then up */
            while (x > 16383 || x < -16384) x = x > 16383 ? 32766 - x : -32768 - x;
            x *= 2;
            break;
        }
        buf[i] = clamp16(x);
    }
}

static int16_t wob_t[F8_TRACKS] = { -1, -1, -1, -1, -1, -1, -1, -1 };   /* a track's wobble (snd_wob) */
static uint8_t send_max[F8_TRACKS];     /* a track's sends held at max (snd_send_max) */
static uint8_t chopped;                 /* the tracks the performance chop has silent now (snd_chop) */
static void voice_block(voice_t *v, int32_t *lr, int32_t (*send)[2 * SND_BLOCK])   /* send: its core's sends */
{
    const f8_inst_t *in = &v->in;
    if (in->type == IT_MIDIOUT) {       /* no sound: the meter falls while the note is held */
        v->level = (uint8_t)(v->level - (v->level >> 4));
        v->levl = v->levr = 0;
        return;
    }
    int32_t mc[4];
    int32_t volmod = 0, pit_q8 = 0;
    int volmodded = 0;                  /* (a slot on VOL: the volume is theirs. It was volmod -1 for "none", so a
                                         * sum below zero -- an LFO or a TRIG pulling down -- read as none: full) */
    int cutoff = in->cutoff, res = in->res, amp = in->amp, pan = in->pan;
    int ep[4] = { in->p[1], in->p[2], in->p[3], in->p[4] };    /* the engine's modulated parameters */
    if (in->type == IT_FMSYNTH)         /* (FMSYNTH's four are MOD1-4, which its operators' MOD slots read) */
        for (int k = 0; k < 4; k++) ep[k] = in->p[FP_MOD + k];
    for (int i = 0; i < 4; i++) {       /* each slot's value this block, at its own depth: -255..255 */
        const f8_mod_t *m = &in->mod[i];
        int32_t x = mod_block(v, i);
        int32_t amt = m->type == MT_TRIG || m->type == MT_LFO ? (int8_t)m->amt * 2 : m->amt;
        mc[i] = (int32_t)(((int64_t)x * amt) >> 15);
    }
    /* modulating modulators (the M8's: 1 acts on 2, 2 on 3, 3 on 4, 4 on 1). MOD AMT: the slot's value, 0..100%,
     * scales the next one's depth this block (a slot that is itself scaled hands its scaled value on, in slot
     * order). MOD RATE: its value paces the next one's time from the next block -- x1 at rest, up to x8 at full,
     * down to x1/8 when it swings negative (an LFO). MOD BOTH: the two at once. MOD BINV: both, the rate flipped
     * (the M8's changelog: a full value slows the next slot to x1/8 instead) */
    for (int i = 0; i < 4; i++) v->m[i].rate = 256;
    for (int i = 0; i < 4; i++) {
        const int j = (i + 1) & 3, c = mc[i], d = in->mod[i].dest;
        if (in->mod[i].type == MT_OFF) continue;
        if (d == MD_MOD_AMT || d == MD_MOD_BOTH || d == MD_MOD_BINV) mc[j] = mc[j] * (c < 0 ? 0 : c) / 255;
        if (d == MD_MOD_RATE || d == MD_MOD_BOTH || d == MD_MOD_BINV) {
            int r = 256 + c * 7;
            r = r < 32 ? 32 : r > 2048 ? 2048 : r;
            if (d == MD_MOD_BINV) r = 65536 / r;            /* (the reciprocal: x8 becomes x1/8) */
            v->m[j].rate = (uint16_t)r;
        }
    }
    for (int i = 0; i < 4; i++) {
        const f8_mod_t *m = &in->mod[i];
        const int32_t c = mc[i];
        switch (m->dest) {
        case MD_VOL: volmod += c; volmodded = 1; break;
        case MD_PIT: pit_q8 += c * 16; break;
        case MD_FINE: pit_q8 += c; break;
        case MD_CUTOFF: cutoff += c; break;
        case MD_RES: res += c; break;
        case MD_AMP: amp += c; break;
        case MD_PAN: pan += c; break;
        default:
            if (m->dest >= MD_ENGINE && m->dest < MD_ENGINE + 4) ep[m->dest - MD_ENGINE] += c;
        }
    }
    int32_t vol = !volmodded ? 255 : volmod < 0 ? 0 : volmod > 255 ? 255 : volmod;
    cutoff = clampu8(cutoff); res = clampu8(res); amp = clampu8(amp); pan = clampu8(pan);

    /* the pitch: note Q8 -> phase increment */
    int32_t pq = v->pitch_q8 + pit_q8;
    if (pq < 0) pq = 0;
    if (pq > 127 * 256) pq = 127 * 256;
    uint32_t inc = (uint32_t)(((uint64_t)NOTE_INC[pq >> 8] * FINE_Q16[pq & 255]) >> 16);

    int32_t buf[SND_BLOCK], bufr[SND_BLOCK];
    int32_t *rbuf = buf;                /* the right channel: buf itself (a mono engine), or bufr (a stereo one) */
    if (in->type == IT_WAVSYNTH) {
        uint8_t key[5] = { in->p[0], (uint8_t)clampu8(ep[0]), (uint8_t)clampu8(ep[1]), (uint8_t)clampu8(ep[2]),
                           (uint8_t)clampu8(ep[3]) };
        if (memcmp(key, v->wave_key, 5)) wave_build(v, key);
        render_wav(v, buf, inc, in->p[WP_SHAPE] == WS_NOISE);
    } else if (in->type == IT_FMSYNTH) {
        render_fm(v, buf, pq, ep);
    } else if (in->type == IT_SAMPLER) {
        render_smp(v, buf, v->pitch_q8 + pit_q8, ep);
    } else if (in->type == IT_MACROSYN) {
        render_macro(v, buf, pq, ep);
    } else if (in->type == IT_HYPERSYN) {
        /* SHIFT SWARM WIDTH SUBOSC (ep: p[1..4]); WIDTH 00 (as modulated) mono: one channel, one filter */
        int width = clampu8(ep[2]);
        hyper_render((int)(v - vc), pq, in->p[HP_SHAPE], clampu8(ep[0]), clampu8(ep[1]), width, clampu8(ep[3]), buf,
                     width ? bufr : 0);
        if (width) rbuf = bufr;
    } else if (in->type == IT_DRUMSYN) {
        if (!v->sdone) {
            int16_t db[SND_BLOCK];
            /* the modulated pitch and DECAY TONE EXTRA LEVEL (ep: p[1..4], DP_DECAY..DP_LEVEL), into the hit */
            drum_mod((int)(v - vc), pit_q8 + (v->pitch_q8 - v->note * 256), ep[0], ep[1], ep[2], ep[3]);
            drum_render((int)(v - vc), db, SND_BLOCK);
            for (int i = 0; i < SND_BLOCK; i++) buf[i] = db[i];
            if (drum_done((int)(v - vc))) { v->sdone = 1; v->killing = 1; v->sended = !v->soff; }
        } else {
            memset(buf, 0, SND_BLOCK * sizeof *buf);
        }
    } else {
        memset(buf, 0, sizeof buf);
    }

    /* AMP and LIM before the filter (CLIP, SIN, FOLD, WRAP), or after (POST, POST:AD); a stereo engine's right
     * channel the same, through its own filter state */
    int32_t g = 256 + amp * 8;          /* Q8: 1x .. 9x */
    int post = in->lim >= LIM_POST, stereo = rbuf != buf;
    if (!post && amp) {
        amp_pre(buf, g, in->lim);
        if (stereo) amp_pre(rbuf, g, in->lim);
    }
    /* the performance wobble closes the track's own filter from where its cutoff stands (a low-pass down, a high-pass
     * up); an instrument with none takes a low-pass for as long as it is held. Closing, and let go, the filter moves at
     * most 40 a block, so a late press or a release has no click; the beat's opening is at once */
    int flt = in->filter;
    const int wob = v->vt < F8_TRACKS ? wob_t[v->vt] : -1;
    if (wob >= 0 || v->wob_d) {
        const int to = wob < 0 ? 0 : wob;
        if (to > v->wob_d + 40) v->wob_d = (int16_t)(v->wob_d + 40);
        else if (wob < 0 && v->wob_d > 40) v->wob_d = (int16_t)(v->wob_d - 40);
        else v->wob_d = (int16_t)to;
        if (flt == FLT_OFF) {
            flt = FLT_LP; cutoff = 255; res = 0x40;
            if (!v->wob_on) v->lp = v->bp = v->hp1 = v->lp2 = v->bp2 = v->hp12 = 0;
        }
        if (flt == FLT_HP || flt == FLT_ZHP) { if (cutoff < 0xC0) cutoff += (0xC0 - cutoff) * v->wob_d / 256; }
        else cutoff -= cutoff * v->wob_d * 5 / (8 * 256);
        v->wob_on = 1;
    } else v->wob_on = 0;
    if (flt != FLT_OFF) {
        filter_block(buf, flt, cutoff, res, &v->lp, &v->bp, &v->hp1);
        if (stereo) filter_block(rbuf, flt, cutoff, res, &v->lp2, &v->bp2, &v->hp12);
    }
    if (post && amp) {
        amp_post(buf, g, in->lim);
        if (stereo) amp_post(rbuf, g, in->lim);
    }

    /* the gains: velocity, the table's, the modulated volume, pan, the track's; slewed over the block. DRY takes
     * the dry's share of it only: the sends are taken before DRY (as the M8's: DRY 00 and a send is the effect
     * alone -- they were taken after it, so DRY 00 silenced every send and C0, the default, cut them a quarter) */
    int gvel = v->vel;                  /* (VEL TAKEOVER: a Tracking slot has the velocity, the volume does not) */
    for (int k = 0; k < 4; k++) if (in->mod[k].type == MT_TRACK && in->mod[k].src == TRK_VELTO) gvel = 127;
    int32_t gain = (int32_t)((uint32_t)gvel * (uint32_t)v->tvel * (uint32_t)vol / (127u * 255u));
                                        /* 0..255 */
    /* the mixer's track volume: its value through the fader's taper (tables.h: 0 dB at FF, a quarter dB a step),
     * not a linear share of the gain (that put half the range in the first tenth of the travel); and kept at Q16
     * until the pan, since a Q8 gain of the low end of the taper is a couple of units, or none. A track's voice
     * its own track's; the keys' voice the track the keys play for (it was always 0 dB, so a key played louder
     * than the same note from its track, and a fader pulled down left the keys where they were) */
    int32_t tv = v->vt < F8_TRACKS ? (int32_t)VOL_DB_Q16[prj.vol_track[v->vt]] : 65536;
    int32_t sg16 = (int32_t)(((int64_t)gain * tv) >> 8);   /* the gain with the track volume, Q16: the sends' */
    if (v->killing || (v->vt < F8_TRACKS && chopped >> v->vt & 1)) sg16 = 0;   /* (the slew takes the click off) */
    int32_t tg16 = (int32_t)(((int64_t)sg16 * in->dry) / 255);   /* ... and DRY's share of it: the dry's */
    /* pan: a channel's share, Q8 -- 128 each at the middle (the gains' own scale), the far side falling to 0 at
     * either end: 00 is all left, FF all right. (It was 256 - 2 pan on the left past the middle, which went
     * negative -- FF put the left out of phase and louder than the middle -- and 2 pan on the right below it,
     * which reached twice the middle's: PAN moved nothing the way it said.) */
    int32_t pl = pan <= 128 ? 128 : (255 - pan) * 128 / 127, prr = pan >= 128 ? 128 : pan;
    int32_t gl = (int32_t)(((int64_t)tg16 * pl) >> 8), gr = (int32_t)(((int64_t)tg16 * prr) >> 8);   /* Q16 */
    int32_t sl = (int32_t)(((int64_t)sg16 * pl) >> 8), sr = (int32_t)(((int64_t)sg16 * prr) >> 8);   /* the sends' */
    /* the sends (fx/fx.c): what the instrument sends to MOD FX, DELAY and REVERB, taken after the pan and after
     * the track's volume -- as the M8's are, so a fader takes its sends with it. The instruments' own bytes were
     * written by MFX/DEL/REV and read by nothing until here. A voice that sends nothing, which is nearly all of
     * them nearly always, costs one test. */
    int s_mo = in->cho, s_de = in->del, s_re = in->rev;
    if (v->vt < F8_TRACKS && send_max[v->vt]) {
        const int m = send_max[v->vt];
        if (m & 1) s_mo = 255;
        if (m & 2) s_de = 255;
        if (m & 4) s_re = 255;
    }
    int sends = s_mo | s_de | s_re;
    /* the gains reach their new values over the block, one exact ramp from the last block's (an incremental
     * divide by SND_BLOCK truncated a small move to nothing: the low end of a fader's taper, where a click moves
     * the gain by a unit or two, would have stood still) */
    int32_t dl = gl - v->gl, dr = gr - v->gr;
    int32_t cl = v->gl, cr = v->gr;
    const int32_t dsl = sl - v->sgl, dsr = sr - v->sgr;
    uint32_t peakl = 0, peakr = 0, peak = 0;
    for (int i = 0; i < SND_BLOCK; i++) {
        cl = v->gl + dl * (i + 1) / SND_BLOCK;   /* (SND_BLOCK a power of two: a shift) */
        cr = v->gr + dr * (i + 1) / SND_BLOCK;
        int32_t s = buf[i], s2 = rbuf[i];
        int32_t l = (int32_t)(((int64_t)s * cl) >> 15), r = (int32_t)(((int64_t)s2 * cr) >> 15);
        lr[2 * i] += l;
        lr[2 * i + 1] += r;
        if (sends) {                    /* (before DRY: its own gains, slewed as the dry's) */
            int32_t ql = v->sgl + dsl * (i + 1) / SND_BLOCK, qr = v->sgr + dsr * (i + 1) / SND_BLOCK;
            int32_t xl = (int32_t)(((int64_t)s * ql) >> 15), xr = (int32_t)(((int64_t)s2 * qr) >> 15);
            send[FXE_MOD][2 * i] += (xl * s_mo) >> 8;
            send[FXE_DEL][2 * i] += (xl * s_de) >> 8;
            send[FXE_REV][2 * i] += (xl * s_re) >> 8;
            send[FXE_MOD][2 * i + 1] += (xr * s_mo) >> 8;
            send[FXE_DEL][2 * i + 1] += (xr * s_de) >> 8;
            send[FXE_REV][2 * i + 1] += (xr * s_re) >> 8;
        }
        uint32_t a = (uint32_t)(s < 0 ? -s : s), a2 = (uint32_t)(s2 < 0 ? -s2 : s2);
        if (a > peak) peak = a;
        if (a2 > peak) peak = a2;
        uint32_t al = (uint32_t)(l < 0 ? -l : l), ar = (uint32_t)(r < 0 ? -r : r);
        if (al > peakl) peakl = al;
        if (ar > peakr) peakr = ar;
    }
    v->gl = gl; v->gr = gr; v->sgl = sl; v->sgr = sr;
    {   /* the meter's level: the block's loudest, at the post-gain scale */
        int32_t lv = (int32_t)(((int64_t)(peak >> 8) * tg16) >> 16);
        v->level = (uint8_t)(lv > 255 ? 255 : lv);
    }
    /* the channels' meters, as the mixer shows them: the block's loudest sample of each, 0-255 (a 16-bit
     * sample's top 8 bits, so full scale on the bass is 127: the meter's 0x80) */
    v->levl = meter_map(peakl);
    v->levr = meter_map(peakr);
    if (v->killing && !gl && !gr && !dl && !dr) { v->on = 0; v->killing = 0; }
    /* a voice whose volume envelopes have all ended is done. A sample or a drum hit: when it has played out
     * too (sended). Any other: when it has a volume envelope (AHD, ADSR, DRUM) and every one of them has ended --
     * a short fade (killing), as its volume is already nothing; RET brings it back. (It used to wait for sended
     * on every engine, which only the sampler and the drum set: a MACROSYN, WAVSYNTH or FMSYNTH note released to
     * silence went on as a voice, lit on the keys and counted as playing, for ever.) */
    {
        int vol_done = 1, env = 0, env_done = 1;
        for (int i = 0; i < 4; i++) {
            const f8_mod_t *m = &in->mod[i];
            if (m->dest != MD_VOL || m->type == MT_OFF) continue;
            if (v->m[i].stage && v->m[i].stage != 6) vol_done = 0;
            if (m->type == MT_AHD || m->type == MT_ADSR || m->type == MT_DRUM) {
                env = 1;
                if (v->m[i].stage != 6) env_done = 0;
            }
        }
        if (vol_done && v->sended) v->on = 0;
        else if (env && env_done && !v->killing) { v->killing = 1; v->eended = 1; }
    }
}

/* ---- the API ---- */
void snd_inst_refresh(int inst, const f8_inst_t *in)
{
    for (int k = 0; k < SND_VOICES; k++) {
        voice_t *v = &vc[k];
        if (!v->on || v->inst_num != inst) continue;
        if (v->in.type != in->type) { snd_note_off(k); continue; }   /* (retyped: its engine's state is the old one) */
        for (int i = 0; i < 4; i++)     /* a slot made another kind, or pointed elsewhere: from its start */
            if (v->in.mod[i].type != in->mod[i].type) { v->in.mod[i] = in->mod[i]; mod_start(v, i); }
        v->in = *in;
    }
}
void snd_note_on(int vi, const f8_inst_t *in, int inst, int note, int vel)
{
    voice_t *v = &vc[vi];
    midi_release(v);                    /* (a MIDI note this voice held ends: the next note, of any type) */
    if (in->type == IT_NONE) { snd_kill(vi); return; }
    v->in = *in;
    v->levl = v->levr = 0;
    v->inst_num = (uint8_t)inst;
    v->vt = (uint8_t)(vi < F8_TRACKS ? vi : F8_NONE);   /* (the keys': snd_vol_track, after) */
    v->note = note; v->vel = vel; v->tvel = 255;
    v->pitch_q8 = note * 256;
    v->on = 1; v->killing = 0;
    v->wob_d = vi < F8_TRACKS && wob_t[vi] > 0 ? wob_t[vi] : 0;   /* (the note starts where the wobble is, or clear of the last) */
    v->phase = 0; v->lp = v->bp = 0; v->lp2 = v->bp2 = 0; v->hp1 = v->hp12 = 0;
    memset(v->fph, 0, sizeof v->fph); memset(v->fprev, 0, sizeof v->fprev);
    v->wave_key[0] = 0xFF;              /* (rebuilt at the first block) */
    v->sseek = 1; v->sdone = 0; v->sended = 0; v->soff = 0; v->scue = F8_NONE; v->shold = 0; v->eended = 0;
    if (in->type == IT_SAMPLER) { v->uc.slot = 0xFF; v->uc.f0 = v->uc.next = -1; }   /* (over wave: wave_key above) */
    if (in->type == IT_MACROSYN) macro_strike(vi);
    if (in->type == IT_HYPERSYN) hyper_start(vi);
    /* DRUMSYN: MODEL picks the drum, the note its pitch, the velocity the accent, then DECAY TONE EXTRA LEVEL */
    if (in->type == IT_DRUMSYN)
        drum_strike(vi, v->in.p[DP_MODEL], v->note, vel, v->in.p[DP_DECAY], v->in.p[DP_TONE],
                    v->in.p[DP_EXTRA], v->in.p[DP_LEVEL]);
    for (int i = 0; i < 4; i++) {
        if (v->in.mod[i].type == MT_LFO && v->in.mod[i].b == LFO_FREE && v->m[i].stage) continue;
        mod_start(v, i);
    }
    /* TRIG envelopes listening for this instrument or this track, on any voice */
    for (int k = 0; k < SND_VOICES; k++) {
        voice_t *o = &vc[k];
        if (!o->on) continue;
        for (int i = 0; i < 4; i++) {
            const f8_mod_t *m = &o->in.mod[i];
            if (m->type != MT_TRIG) continue;
            if (m->src == inst || (m->src >= 0x80 && m->src - 0x80 == vi)) {
                mod_state_t *s = &o->m[i];
                s->stage = 1; s->v = 0; s->left = ENV_FRAMES[m->a];
                s->step = Q15 / (int32_t)(s->left ? s->left : 1);
            }
        }
    }
    if (in->type == IT_MIDIOUT) midi_start(v);
}
void snd_note_off(int vi)
{
    voice_t *v = &vc[vi];
    v->sended = 0; v->eended = 0;
    if (v->in.type == IT_MIDIOUT) { midi_release(v); v->on = 0; return; }
    if (!v->on) return;
    int any = 0;
    for (int i = 0; i < 4; i++) {
        if (v->in.mod[i].type == MT_ADSR && v->in.mod[i].dest == MD_VOL) any = 1;
        mod_release(v, i);
    }
    if (!any && v->in.type == IT_SAMPLER) {   /* a one-shot plays out (as a drum machine's); a loop stops */
        int b = SM_BASE[v->in.p[SP_PLAY] % SM_MODES];
        if (b == SB_FWD || b == SB_REV) { v->soff = 1; return; }
    }
    if (!any && v->in.type == IT_DRUMSYN) {   /* a drum hit plays out (as a one-shot) */
        v->soff = 1; return;
    }
    if (!any) v->killing = 1;           /* no release to play: a short fade */
}
void snd_kill(int vi)
{
    voice_t *v = &vc[vi];
    v->sended = 0; v->eended = 0;
    if (v->in.type == IT_MIDIOUT) { midi_release(v); v->on = 0; return; }
    if (v->on) v->killing = 1;
}
static void smp_revive(voice_t *v)      /* a sample that played to its end, from its start again */
{
    if (v->on && !v->killing) return;
    if (!v->sended) return;
    v->on = 1; v->killing = 0; v->sended = 0;
}
void snd_retrig(int vi, int vel)
{
    voice_t *v = &vc[vi];
    smp_revive(v);
    if (v->eended) { v->on = 1; v->killing = 0; v->eended = 0; }   /* (its envelopes ended it: again, as RET) */
    if (!v->on) return;
    v->vel = vel < 0 ? 0 : vel > 127 ? 127 : vel;
    if (v->in.type == IT_MIDIOUT) {     /* RET: the note again (its end, then a new one at vel) */
        midi_release(v);
        int ch = v->mch, note = v->note < 0 ? 0 : v->note > 127 ? 127 : v->note;
        midi3(0x90 | ch, note, v->vel < 1 ? 1 : v->vel);
        v->mheld = 1; v->mnote = (uint8_t)note;
        v->level = (uint8_t)(v->vel * 2);
        return;
    }
    v->phase = 0;
    v->sseek = 1;
    if (v->in.type == IT_MACROSYN) macro_strike(vi);
    for (int i = 0; i < 4; i++)
        if (v->in.mod[i].type != MT_LFO || v->in.mod[i].b == LFO_RETRIG) mod_start(v, i);
}
void snd_pitch(int vi, int32_t note_q8) { vc[vi].pitch_q8 = note_q8; }
void snd_chord(int vi, const int16_t *delta_q8, int n)
{
    if (vc[vi].on && vc[vi].in.type == IT_HYPERSYN) hyper_chord(vi, delta_q8, n);
}
int snd_inst(int vi) { return vc[vi].on ? vc[vi].inst_num : -1; }
void snd_chord_keep(int vi, const int8_t *steps, int n, int crd, int t)
{
    if (vc[vi].on && vc[vi].in.type == IT_HYPERSYN) hyper_keep(vi, steps, n, crd, t);
}
int snd_chord_kept(int vi, int8_t *steps, int *crd, int *t)
{
    return vc[vi].on && vc[vi].in.type == IT_HYPERSYN ? hyper_kept(vi, steps, crd, t) : 0;
}
void snd_note_set(int vi, int note) { vc[vi].note = (uint8_t)note; }
void snd_wob(int track, int depth) { wob_t[track] = (int16_t)depth; }
int snd_wob_at(int track) { return wob_t[track]; }
void snd_send_max(int track, int sends) { send_max[track] = (uint8_t)sends; }
int snd_send_max_at(int track) { return send_max[track]; }
void snd_chop(uint8_t tracks) { chopped = tracks; }
void snd_vol_track(int vi, int t) { vc[vi].vt = (uint8_t)(t >= 0 && t < F8_TRACKS ? t : F8_NONE); }
void snd_vol(int vi, int vel, int tvel) { vc[vi].vel = vel; vc[vi].tvel = tvel == 0xFF ? 255 : tvel; }
const f8_inst_t *snd_voice_inst(int vi) { return &vc[vi].in; }
int snd_active(int vi) { return vc[vi].on; }
#ifdef F8_STEMS
static uint8_t tap_struck[SND_VOICES];
const f8_inst_t *snd_tap(int vi, int *slice, int *vel, int *again)
{
    const voice_t *v = &vc[vi];
    *again = tap_struck[vi] || (v->in.type == IT_SAMPLER && v->sseek);
    tap_struck[vi] = 0;
    *vel = v->vel;
    *slice = -1;
    if (v->in.type != IT_SAMPLER) return &v->in;
    const int n = snd_sample_slices(v->in.p[SP_SAMPLE]), one = v->scue != F8_NONE || v->in.p[SP_SLICE];
    if (one || v->in.p[SP_PLAY] >= SM_REPBPM) *slice = -2;      /* (sampler()'s nonote) */
    if (n && one) {
        int k = (v->scue != F8_NONE ? v->scue : v->note - SMP_SLICE0) % n;     /* (smp_region's) */
        *slice = k < 0 ? k + n : k;
    }
    return &v->in;
}
#endif
int snd_note(int vi) { return vc[vi].on ? vc[vi].note : -1; }
int32_t snd_pitch_q8(int vi) { return vc[vi].pitch_q8; }   /* (for player_test: the pitch a voice was set, Q8) */
uint8_t snd_level(int vi) { return vc[vi].on ? vc[vi].level : 0; }
/* (nothing from a voice that has ended: its last block's level stays in it, as nothing renders it again -- a drum or a
 * one-shot, which ends by playing out, left its track's bar standing at that level, the song stopped or not) */
void snd_meter(int vi, uint8_t *l, uint8_t *r) { *l = vc[vi].on ? vc[vi].levl : 0; *r = vc[vi].on ? vc[vi].levr : 0; }
int snd_voice_track(int vi) { return vc[vi].on && vc[vi].vt < F8_TRACKS ? vc[vi].vt : -1; }

int snd_param(int vi, int cmd, int val)
{
    voice_t *v = &vc[vi];
    f8_inst_t *in = &v->in;
    switch (cmd) {
    case FX_VOL: v->vel = (v->vel * (val + 1)) >> 8; return 1;   /* (an offset in the M8; here a scale) */
    case FX_CUT: in->cutoff = (uint8_t)val; return 1;
    case FX_RES: in->res = (uint8_t)val; return 1;
    case FX_AMP: in->amp = (uint8_t)val; return 1;
    case FX_LIM: in->lim = (uint8_t)(val % LIM_COUNT); return 1;
    case FX_PAN: in->pan = (uint8_t)val; return 1;
    case FX_DRY: in->dry = (uint8_t)val; return 1;
    case FX_CHO: in->cho = (uint8_t)val; return 1;
    case FX_DEL_SEND: in->del = (uint8_t)val; return 1;
    case FX_REV: in->rev = (uint8_t)val; return 1;
    case FX_FLT: in->filter = (uint8_t)(val % FLT_COUNT); return 1;
    case FX_SHP: in->p[WP_SHAPE] = (uint8_t)(val % WS_SHAPES); return 1;
    case FX_DMD:                       /* DRUMSYN's MODEL: its twelve, and a hit that is sounding struck again as
                                         * the new one (the model is the strike's: beside its note, the command
                                         * came after the strike and was never heard) */
        in->p[DP_MODEL] = (uint8_t)(val % DRUM_MODES);
#ifdef F8_STEMS
        tap_struck[v - vc] = v->on && !v->sdone && !v->killing;
#endif
        if (v->on && !v->sdone && !v->killing)
            drum_strike((int)(v - vc), in->p[DP_MODEL], v->note, v->vel, in->p[DP_DECAY], in->p[DP_TONE],
                        in->p[DP_EXTRA], in->p[DP_LEVEL]);
        return 1;
    case FX_DDC: in->p[DP_DECAY] = (uint8_t)val; return 1;
    case FX_DTN: in->p[DP_TONE] = (uint8_t)val; return 1;
    case FX_DEX: in->p[DP_EXTRA] = (uint8_t)val; return 1;
    case FX_DLV: in->p[DP_LEVEL] = (uint8_t)val; return 1;
    case FX_SIZ: in->p[WP_SIZE] = (uint8_t)val; return 1;
    case FX_MUL: in->p[WP_MULT] = (uint8_t)val; return 1;
    case FX_WRP: in->p[WP_WARP] = (uint8_t)val; return 1;
    case FX_MIR: in->p[WP_MIRROR] = (uint8_t)val; return 1;
    case FX_ALG: in->p[FP_ALGO] = (uint8_t)(val % 12); return 1;
    case FX_FM1: case FX_FM2: case FX_FM3: case FX_FM4: in->p[FP_MOD + cmd - FX_FM1] = (uint8_t)val; return 1;
    case FX_FMA: case FX_FMB: case FX_FMC: case FX_FMD:
        in->p[FP_OP + (cmd - FX_FMA) * FP_OP_SIZE + FP_OP_LEVEL] = (uint8_t)val; return 1;
    case FX_PLY: in->p[SP_PLAY] = (uint8_t)(val % SM_MODES); return 1;
    case FX_STA: in->p[SP_START] = (uint8_t)val; v->sseek = 1; return 1;   /* (a sample offset: from there now) */
    case FX_LOP: in->p[SP_LOOP] = (uint8_t)val; return 1;
    case FX_LEN: in->p[SP_LENGTH] = (uint8_t)val; return 1;
    case FX_SLI: v->scue = (uint8_t)val; v->sseek = 1; smp_revive(v); return 1;
    case FX_DEG: in->p[SP_DEGRADE] = (uint8_t)val; return 1;
    case FX_CCA: case FX_CCB: case FX_CCC: case FX_CCD: case FX_CCE:
    case FX_CCF: case FX_CCG: case FX_CCH: case FX_CCI: case FX_CCJ:
        if (in->type == IT_MIDIOUT)
            midi_cc((in->p[MP_CHAN] - 1) & 15, in->p[MP_CC + cmd - FX_CCA], val);
        return 1;
    case FX_MSH: in->p[XP_SHAPE] = (uint8_t)(val % MACRO_SHAPES); return 1;
    case FX_HSF: in->p[HP_SHIFT] = (uint8_t)val; return 1;
    case FX_HSW: in->p[HP_SWARM] = (uint8_t)val; return 1;
    case FX_HWD: in->p[HP_WIDTH] = (uint8_t)val; return 1;
    case FX_HSB: in->p[HP_SUBOSC] = (uint8_t)val; return 1;
    case FX_TIM: in->p[XP_TIMBRE] = (uint8_t)val; return 1;
    case FX_COL: in->p[XP_COLOR] = (uint8_t)val; return 1;
    case FX_RDX: in->p[XP_REDUX] = (uint8_t)val; return 1;
    case FX_PGM:
        if (in->type == IT_MIDIOUT) {
            int ch = (in->p[MP_CHAN] - 1) & 15;
            midi3(0xC0 | ch, val, 0);
            midi_prog_sent[ch] = (uint8_t)(val & 0x7F);
        }
        return 1;
    }
    if (cmd >= FX_MOD0 && cmd < FX_MOD_END) {
        int k = cmd - FX_MOD0, slot = k >> 3;
        f8_mod_t *m = &in->mod[slot];
        switch (k & 7) {
        case FX_MOD_AMT: case FX_MOD_LAMT: m->amt = (uint8_t)val; break;
        case FX_MOD_ATK: {              /* (an attack under way: the rest of it timed by the new ATK, from where it
                                         * is -- the row's commands come after its note started the envelope, so
                                         * without this an ATK beside a note never reached that note) */
            mod_state_t *s = &v->m[slot];
            const uint32_t was = ENV_FRAMES[m->a], now = ENV_FRAMES[(uint8_t)val];
            m->a = (uint8_t)val;
            if ((m->type == MT_AHD || m->type == MT_ADSR || m->type == MT_TRIG) && s->stage == 1) {
                const uint32_t done = was > s->left ? was - s->left : 0;
                s->left = now > done ? now - done : 1;
                s->step = (Q15 - s->v) / (int32_t)s->left;
            }
            break; }
        case FX_MOD_HOLD: m->b = (uint8_t)val; break;
        case FX_MOD_DEC: m->c = (uint8_t)val; break;
        case FX_MOD_LFREQ: m->c = (uint8_t)val; break;
        case FX_MOD_RETRIG:             /* (a voice its envelopes ended: back, as RET brings it) */
            if (val) { if (v->eended) { v->on = 1; v->killing = 0; v->eended = 0; } mod_start(v, slot); }
            break;
        case FX_MOD_LTRIG: mod_start(v, slot); v->m[slot].ph = (uint32_t)val << 24; break;
        }
        return 1;
    }
    return 0;
}

/* The voices are split between the cores (plat.h: the voice job): core 2 renders some of the tracks into its own mix
 * and sends while core 1 renders the rest and the keys, then core 1 waits and adds them in. Run from the image (core 2
 * may run this one job from the flash). A voice's state is its own and its engine's per-voice state too; what the
 * engines share is read-only, but Braids' noise (stmlib's one Random), which two cores step at once only to more noise.
 * So a track may change cores from one block to the next: its job is always waited for before the next split.
 *
 * Which tracks: by what each one's block took to render (voice_us, by the core that rendered it), so that the later of
 * the two cores is done soonest. What core 1 does after the voices (the effects, the master) waits for both and is no
 * part of it; that core 2 may start late, on the reverb of the block before, is (v2_lag). The split stands until
 * another is clearly better. With no times to go by (a host's timer stands still in a half): tracks 5-8 on core 2. */
#define V2_FIXED 0xF0u                  /* tracks 5-8 */
#define COST_NEW (100u << 4)            /* a voice not timed yet, us << 4: anything but nothing, so that new ones spread */
static int32_t v2_mix[2 * SND_BLOCK] PLAT_C2_BSS;
static int32_t v2_send[FXE_COUNT][2 * SND_BLOCK] PLAT_C2_BSS;
static uint32_t voice_us[SND_VOICES];   /* the last block's, written by the core that rendered the voice */
static uint32_t v2_began;               /* when core 2 came to its voices */
static uint32_t v_cost[SND_VOICES], type_cost[IT_COUNT];   /* smoothed, us << 4 (core 1's alone; 0: not timed yet) */
static uint8_t v_type[SND_VOICES];      /* the type v_cost was timed on */
static uint32_t v2_lag;                 /* us << 4, smoothed */
static uint8_t v2_now = V2_FIXED, v2_timed;
int snd_split_test = -1;

#ifdef F8_STEMS                          /* (player.h: one track's stem. The others render too, into nothing) */
extern int player_stem;
static int32_t stem_mix[2 * SND_BLOCK], stem_send[FXE_COUNT][2 * SND_BLOCK];
#define voice_block(v, lr, send) do { const int away = player_stem >= 0 && player_stem < 8 && (v) != &vc[player_stem]; \
    (voice_block)(v, away ? stem_mix : (lr), away ? stem_send : (send)); } while (0)
#endif
static void pl_v2_job(uint32_t j)       /* j: PLAT_C2_VOICE_JOB and the tracks, a bit each */
{
    memset(v2_mix, 0, sizeof v2_mix);
    memset(v2_send, 0, sizeof v2_send);
    uint32_t t = PLAT_FAR(plat_c2_us)();
    v2_began = t;
    for (int i = 0; i < F8_TRACKS; i++)
        if (j >> i & 1u) {
            voice_block(&vc[i], v2_mix, v2_send);
            const uint32_t n = PLAT_FAR(plat_c2_us)();
            voice_us[i] = n - t;
            t = n;
        }
}

/* the later core's time with the tracks of m on core 2 */
static uint32_t split_end(const uint32_t *cost, uint32_t on, uint32_t m, uint32_t keys, uint32_t lag)
{
    uint32_t a = keys, b = lag;
    for (int i = 0; i < F8_TRACKS; i++)
        if (on >> i & 1u) { if (m >> i & 1u) b += cost[i]; else a += cost[i]; }
    return a > b ? a : b;
}
uint32_t snd_split(const uint32_t *cost, uint32_t on, uint32_t keys, uint32_t lag, uint32_t was)
{
    uint32_t left = on, m = 0, a = keys, b = lag;
    while (left) {                      /* the dearest first, each to the core that is free sooner */
        int k = -1;
        for (int i = 0; i < F8_TRACKS; i++)
            if ((left >> i & 1u) && (k < 0 || cost[i] > cost[k])) k = i;
        left &= ~(1u << k);
        if (b < a) { b += cost[k]; m |= 1u << k; } else a += cost[k];
    }
    const uint32_t end = a > b ? a : b, old = split_end(cost, on, was, keys, lag);
    if (end + old / 16u >= old) return was;
    return (was & ~on) | m;             /* (a silent track keeps its place) */
}
static uint32_t split_now(uint32_t on)
{
    if (snd_split_test >= 0) return (uint32_t)snd_split_test & 0xFFu;
    if (!v2_timed) return V2_FIXED;
    uint32_t cost[SND_VOICES];
    for (int i = 0; i < SND_VOICES; i++) {
        const int ty = vc[i].in.type < IT_COUNT ? vc[i].in.type : 0;
        cost[i] = v_cost[i] && v_type[i] == ty ? v_cost[i] : type_cost[ty] ? type_cost[ty] : COST_NEW;
    }
    v2_now = (uint8_t)snd_split(cost, on, vc[SND_KEYS].on ? cost[SND_KEYS] : 0, v2_lag, v2_now);
    return v2_now;
}
static uint32_t smooth(uint32_t was, uint32_t us)   /* (a quarter of the way: an interrupt in one block's time passes) */
{
    us = (us > 4000u ? 4000u : us) << 4;
    const uint32_t c = was ? was + us / 4u - was / 4u : us;
    return c ? c : 1u;
}
static void split_times(uint32_t did, uint32_t c2, uint32_t posted)   /* the block's times, both cores done */
{
    uint32_t sum = 0;
    for (int i = 0; i < SND_VOICES; i++) if (did >> i & 1u) sum += voice_us[i];
    if (!sum) return;                   /* (a timer that stands still) */
    v2_timed = 1;
    for (int i = 0; i < SND_VOICES; i++) {
        if (!(did >> i & 1u)) continue;
        const int ty = vc[i].in.type < IT_COUNT ? vc[i].in.type : 0;
        v_cost[i] = smooth(v_type[i] == ty ? v_cost[i] : 0, voice_us[i]);
        v_type[i] = (uint8_t)ty;
        type_cost[ty] = v_cost[i];
    }
    if (c2) v2_lag = smooth(v2_lag, v2_began - posted);
    else v2_lag -= (v2_lag + 31u) / 32u;   /* (not seen with nothing handed over: forgotten bit by bit, so that a late
                                         * spell does not leave core 2 out for good) */
}

uint32_t snd_us_voices, snd_us_fx;
void snd_render(int32_t *lr, int frames)
{
    /* A block at a time: the voices into the mix, then the three send effects, whose returns land in the same
     * block. So the effects hear exactly what the block just played, and the master's stage (seq/player.c) finds
     * the returns already in the mix it works on. */
    for (int at = 0; at + SND_BLOCK <= frames; at += SND_BLOCK) {
        uint32_t t0 = plat_us();
        fx_send_clear();
        uint32_t on = 0;
        for (int i = 0; i < SND_VOICES; i++) if (vc[i].on) on |= 1u << i;
        const uint32_t tracks = on & ((1u << F8_TRACKS) - 1u);
        const uint32_t v2 = tracks ? tracks & split_now(tracks) : 0;   /* (set once a block: both cores go by it) */
        uint32_t t = plat_us();
        const uint32_t posted = t;
        if (v2) {                       /* (core 1 runs it at once when core 2 is not taking the half: the same sound
                                         * either way) */
            plat_c2_post(pl_v2_job, PLAT_C2_VOICE_JOB | v2);
            t = plat_us();
        }
        for (int i = 0; i < SND_VOICES; i++)
            if ((on & ~v2) >> i & 1u) {
                voice_block(&vc[i], lr + 2 * at, fx_send);
                const uint32_t n = plat_us();
                voice_us[i] = n - t;
                t = n;
            }
        if (v2) {                       /* core 2's share of the voices: done, and into the mix and the sends */
            plat_c2_wait();
            int32_t *o = lr + 2 * at;
            for (int i = 0; i < 2 * SND_BLOCK; i++) o[i] += v2_mix[i];
            for (int e = 0; e < FXE_COUNT; e++)
                for (int i = 0; i < 2 * SND_BLOCK; i++) fx_send[e][i] += v2_send[e][i];
        }
        if (on) split_times(on, v2, posted);
        uint32_t t1 = plat_us();
        fx_run(lr + 2 * at);
        snd_us_voices += t1 - t0;
        snd_us_fx += plat_us() - t1;
    }
}
