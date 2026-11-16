/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* DRUMSYN's drum engines (drum.h): integer-based drum synthesizer models.
 * This is a simpler alternative to Plaits' float-based drums.
 * Models: bass_drum, snare_drum, hi_hat, tom, clap, rim, cowbell, open_hat */

#include <string.h>
#include "drum.h"
#include "voice.h"
#include "tables.h"
#include "../plat.h"

/* The sound: a hit's state is held per voice (phase, noise, envelope, pitch sweep), so a block renders its
 * SND_BLOCK frames and the next block continues where it left off. The envelope is Q16 (65536 = 1.0); the
 * waveform phase and the noise LFSR are full 32-bit. All integer. */

#define DRUM_MODES 8

typedef struct {
    uint32_t phase, noise;            /* the waveform's phase, the noise LFSR */
    uint32_t env, step;               /* the hit's envelope, Q16, and its decay per sample */
    uint32_t len, total_len;          /* frames left in the hit, and the hit's length */
    int32_t pitch_acc, pitch_step;    /* the pitch's sweep, Q16, and its change per sample */
    uint8_t model, done;
} drum_state_t;

static drum_state_t st[SND_VOICES] PLAT_POOL;

static inline int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

/* the pitch's phase increment, Q16 (NOTE_INC at the note, in tables.h) */
static uint32_t pitch_inc_q16(int pitch)
{
    if (pitch < 0) pitch = 0;
    if (pitch > 127) pitch = 127;
    return NOTE_INC[pitch];
}

/* a sine -255..255 from a Q16 phase (SIN_Q15, in tables.h) */
static int32_t sin_wave(uint32_t ph)
{
    return (int32_t)SIN_Q15[(ph >> 16) >> 6 & 1023] >> 7;
}

/* a square -255..255 from a Q16 phase */
static int32_t sq_wave(uint32_t ph)
{
    return (ph >> 16) < 32768 ? 255 : -255;
}

/* the hit's length in frames: the model's base plus the decay parameter */
static uint32_t hit_len(int model, int decay)
{
    static const uint16_t LEN_BASE[DRUM_MODES] = { 64, 32, 8, 64, 8, 4, 128, 32 };
    static const uint16_t LEN_MUL[DRUM_MODES] = { 64, 32, 8, 64, 8, 4, 128, 32 };
    return LEN_BASE[model] + (uint32_t)decay * LEN_MUL[model];
}

/* the pitch's sweep: the note plus the sweep parameter's offset, over the hit */
static int pitch_end(int pitch, int sweep)
{
    int pe = pitch + (sweep - 128) / 8;
    return clampi(pe, 0, 127);
}

/* the noise LFSR's next value (Galois) */
static uint32_t noise_next(uint32_t *noise)
{
    uint32_t n = *noise;
    uint32_t bit = ((n >> 0) ^ (n >> 1) ^ (n >> 3) ^ (n >> 12)) & 1;
    *noise = (n >> 1) | (bit << 31);
    return *noise;
}

/* A simple bandpass-like effect using difference of consecutive noise samples */
static inline int32_t bpf_noise(uint32_t *noise)
{
    /* Difference of consecutive samples creates highpass, effectively bandpassing the noise */
    int32_t n1 = (int32_t)((noise_next(noise) & 0xFF) - 128);
    int32_t n2 = (int32_t)((noise_next(noise) & 0xFF) - 128);
    return (n1 - n2) >> 1;
}

/* Bass drum: a decaying sine at the pitch, the tone tuning it a little, snap the punch */
static void bass_drum(drum_state_t *s, int pitch, int tone, int snap, int16_t *out, int n)
{
    int32_t p = pitch + (tone - 128) / 16;
    for (int i = 0; i < n; i++) {
        int cur = s->pitch_acc >> 16;   /* the pitch's sweep position */
        int32_t w = sin_wave(s->phase);
        int32_t x = (w * (int32_t)s->env) >> 8;
        x = (x * (128 + snap)) >> 8;
        x = (x * (128 + tone)) >> 8;
        out[i] = (int16_t)clampi(x, -32767, 32767);
        s->phase += pitch_inc_q16(p + cur);
        s->pitch_acc += s->pitch_step;
        if (s->env > s->step) s->env -= s->step; else { s->env = 0; s->done = 1; }
    }
}

/* Snare: noise with a little of the pitch's ring, tone the ring, snap the noise */
static void snare_drum(drum_state_t *s, int pitch, int tone, int snap, int16_t *out, int n)
{
    int32_t p = pitch + (tone - 128) / 16;
    for (int i = 0; i < n; i++) {
        int32_t noise = (int32_t)((noise_next(&s->noise) & 0xFF) - 128);
        int32_t ring = sin_wave(s->phase);
        int32_t x = (noise * snap + ring * tone) >> 8;
        x = (x * (int32_t)s->env) >> 8;
        out[i] = (int16_t)clampi(x, -32767, 32767);
        s->phase += pitch_inc_q16(p);
        s->pitch_acc += s->pitch_step;
        if (s->env > s->step) s->env -= s->step; else { s->env = 0; s->done = 1; }
    }
}

/* Hi-hat: short noise, tone the brightness, snap the attack */
static void hi_hat(drum_state_t *s, int pitch, int tone, int snap, int16_t *out, int n)
{
    (void)pitch;
    for (int i = 0; i < n; i++) {
        int32_t noise = (int32_t)((noise_next(&s->noise) & 0xFF) - 128);
        int32_t x = (noise * (128 + tone)) >> 8;
        x = (x * snap) >> 8;
        x = (x * (int32_t)s->env) >> 8;
        out[i] = (int16_t)clampi(x, -32767, 32767);
        s->pitch_acc += s->pitch_step;
        if (s->env > s->step) s->env -= s->step; else { s->env = 0; s->done = 1; }
    }
}

/* Tom: a bass drum tuned up by the tone */
static void tom_drum(drum_state_t *s, int pitch, int tone, int snap, int16_t *out, int n)
{
    int32_t p = pitch + 12 + (tone - 128) / 16;
    for (int i = 0; i < n; i++) {
        int cur = s->pitch_acc >> 16;
        int32_t w = sin_wave(s->phase);
        int32_t x = (w * (int32_t)s->env) >> 8;
        x = (x * (128 + snap)) >> 8;
        x = (x * (128 + tone)) >> 8;
        out[i] = (int16_t)clampi(x, -32767, 32767);
        s->phase += pitch_inc_q16(p + cur);
        s->pitch_acc += s->pitch_step;
        if (s->env > s->step) s->env -= s->step; else { s->env = 0; s->done = 1; }
    }
}

/* Clap: white noise through a simulated bandpass filter, with sharp attack and quick decay */
static void clap_drum(drum_state_t *s, int pitch, int tone, int snap, int16_t *out, int n)
{
    (void)pitch; (void)tone;
    for (int i = 0; i < n; i++) {
        /* Bandpass noise using difference of consecutive noise samples */
        int32_t nb = bpf_noise(&s->noise);
        /* Sharp attack with quick decay */
        int32_t x = (nb * (128 + snap)) >> 8;
        x = (x * (int32_t)s->env) >> 8;
        /* Tone parameter adds slight resonance */
        x = (x * (128 + tone)) >> 8;
        out[i] = (int16_t)clampi(x, -32767, 32767);
        s->pitch_acc += s->pitch_step;
        if (s->env > s->step) s->env -= s->step; else { s->env = 0; s->done = 1; }
    }
}

/* Rim: a very short sharp noise click with some pitch */
static void rim_drum(drum_state_t *s, int pitch, int tone, int snap, int16_t *out, int n)
{
    int32_t p = pitch + (tone - 128) / 8;  /* rim has a more defined pitch */
    for (int i = 0; i < n; i++) {
        int32_t noise = (int32_t)((noise_next(&s->noise) & 0xFF) - 128);
        int32_t ring = sin_wave(s->phase);
        /* Rim is a mix of noise and a brief ringing tone */
        int32_t x = (noise * snap + ring * 64) >> 8;
        x = (x * (int32_t)s->env) >> 8;
        out[i] = (int16_t)clampi(x, -32767, 32767);
        s->phase += pitch_inc_q16(p);
        s->pitch_acc += s->pitch_step;
        if (s->env > s->step) s->env -= s->step; else { s->env = 0; s->done = 1; }
    }
}

/* Cowbell: two square waves at the pitch and its fifth */
static void cowbell_drum(drum_state_t *s, int pitch, int tone, int snap, int16_t *out, int n)
{
    int32_t p = pitch + (tone - 128) / 16;
    (void)p; (void)pitch; (void)tone;  /* p5 is calculated but pitch_step handles tuning */
    for (int i = 0; i < n; i++) {
        int32_t w1 = sq_wave(s->phase);
        int32_t w2 = sq_wave((s->phase >> 1) + 32768);  /* second square at p5 (shift by ~1 semitone extra for 7 semitones) */
        int32_t x = ((w1 + w2) * snap) >> 8;
        x = (x * (int32_t)s->env) >> 8;
        out[i] = (int16_t)clampi(x, -32767, 32767);
        s->phase += pitch_inc_q16(p);
        if (s->env > s->step) s->env -= s->step; else { s->env = 0; s->done = 1; }
    }
}

/* Open hat: a longer hi-hat */
static void open_hat_drum(drum_state_t *s, int pitch, int tone, int snap, int16_t *out, int n)
{
    (void)pitch;
    for (int i = 0; i < n; i++) {
        int32_t noise = (int32_t)((noise_next(&s->noise) & 0xFF) - 128);
        int32_t x = (noise * (128 + tone)) >> 8;
        x = (x * snap) >> 8;
        x = (x * (int32_t)s->env) >> 8;
        out[i] = (int16_t)clampi(x, -32767, 32767);
        s->pitch_acc += s->pitch_step;
        if (s->env > s->step) s->env -= s->step; else { s->env = 0; s->done = 1; }
    }
}

static void (*const drum_funcs[DRUM_MODES])(drum_state_t *, int, int, int, int16_t *, int) = {
    bass_drum, snare_drum, hi_hat, tom_drum, clap_drum, rim_drum, cowbell_drum, open_hat_drum
};

static const char MODEL_NAMES[DRUM_MODES][12] = {
    "BASS DRUM", "SNARE", "HI-HAT", "TOM", "CLAP", "RIM", "COWBELL", "OPEN HAT"
};

void drum_init(int voices)
{
    (void)voices;
}

void drum_strike(int v, int model, int pitch, int decay, int tone, int snap, int sweep)
{
    drum_state_t *s = &st[v];
    memset(s, 0, sizeof *s);
    if (model < 0 || model >= DRUM_MODES) model = 0;
    s->model = (uint8_t)model;
    s->phase = 0;
    s->noise = 0x9E3779B9u ^ (uint32_t)v * 0x85EBCB6Bu ^ (uint32_t)pitch * 0xC6C1D1E9u;
    s->env = 65536;
    s->total_len = hit_len(model, decay);
    s->len = s->total_len;
    s->step = (65536 + s->total_len - 1) / s->total_len;
    s->pitch_acc = 0;
    s->pitch_step = (int32_t)(pitch_end(pitch, sweep) - pitch) * 65536 / (int32_t)s->total_len;
    s->done = 0;
}

int drum_done(int v)
{
    return st[v].done;
}

void drum_render(int v, int model, int pitch, int decay, int tone, int snap, int sweep, int16_t *out, int n)
{
    drum_state_t *s = &st[v];
    (void)pitch; (void)decay; (void)sweep;
    if (model < 0 || model >= DRUM_MODES) model = 0;
    if (s->model != (uint8_t)model) {   /* the model changed mid-hit: restart the waveform's phase */
        s->model = (uint8_t)model;
        s->phase = 0;
        s->noise = 0x9E3779B9u ^ (uint32_t)v * 0x85EBCB6Bu ^ (uint32_t)(pitch_end(pitch, sweep)) * 0xC6C1D1E9u;
    }
    if (s->done) { memset(out, 0, n * sizeof *out); return; }
    drum_funcs[model](s, pitch, tone, snap, out, n);
    if (s->len > (uint32_t)n) s->len -= (uint32_t)n; else s->len = 0;
    if (s->done || s->len == 0) s->done = 1;
}

const char *drum_model_name(int model)
{
    return model >= 0 && model < DRUM_MODES ? MODEL_NAMES[model] : "?";
}