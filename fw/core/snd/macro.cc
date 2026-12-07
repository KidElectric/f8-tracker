// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 F8 Tracker contributors
// MACROSYN's oscillators (macro.h): Braids' MacroOscillator, one a voice. They live in the pool, made with
// placement new at macro_init: no C++ constructor or destructor runs at start-up or exit (the FM-1's start-up
// code runs none, and the build refuses .init_array).
#include <new>
#include "braids/macro_oscillator.h"
#include "stmlib/utils/random.h"
#include "macro.h"
#include "hyper.h"
#include "voice.h"
extern "C" {
#include "../plat.h"
}

using braids::MacroOscillator;

static uint8_t osc_mem[SND_VOICES][sizeof(MacroOscillator)] __attribute__((aligned(8))) PLAT_POOL;
static uint8_t owner[SND_VOICES];      /* who has each voice's osc_mem (ENG_*) */
static_assert(sizeof(hyper_t) <= sizeof(MacroOscillator), "HYPERSYN's state must fit MACROSYN's scratch");

static void osc_make(int v)             /* MACROSYN's oscillator, made in voice v's scratch */
{
    /* (zeroed first: placement new runs no initialiser for Braids' plain members, and Init leaves some of its
     * models' state as the memory had it -- the last song's, another engine's, or the pool's power-on contents) */
    for (unsigned i = 0; i < sizeof osc_mem[v]; i++) osc_mem[v][i] = 0;
    new (osc_mem[v]) MacroOscillator();
    reinterpret_cast<MacroOscillator *>(osc_mem[v])->Init();
    owner[v] = ENG_MACRO;
}
/* MACROSYN's oscillator for voice v: made again if another engine had the memory since (a voice that went
 * MACROSYN -> HYPERSYN -> MACROSYN would otherwise run on HYPERSYN's bytes) */
static MacroOscillator *osc(int v)
{
    if (owner[v] != ENG_MACRO) osc_make(v);
    return reinterpret_cast<MacroOscillator *>(osc_mem[v]);
}

extern "C" void *snd_engine_mem(int v, int who, int *fresh)
{
    *fresh = owner[v] != who;
    owner[v] = (uint8_t)who;
    return osc_mem[v];
}

static const char SHAPE_NAMES[MACRO_SHAPES][10] = {
    "CSAW", "MORPH", "SAW/SQR", "SIN/TRI", "BUZZ", "SQR SUB", "SAW SUB", "SQR SYNC", "SAW SYNC",
    "SAW X3", "SQR X3", "TRI X3", "SIN X3", "RING X3", "SAW SWARM", "SAW COMB", "TOY",
    "ZLPF", "ZPKF", "ZBPF", "ZHPF", "VOSIM", "VOWEL", "VOW FOF", "HARMONICS",
    "FM", "FB FM", "CHAOS FM", "PLUCKED", "BOWED", "BLOWN", "FLUTED", "BELL", "DRUM", "KICK", "CYMBAL", "SNARE",
    "WAVETABLE", "WAVE MAP", "WAVE LINE", "WAVE X4", "NOISE FLT", "NOISE TWN", "NOISE CLK", "CLOUD", "PARTICLE",
    "QPSK",
};

extern "C" void macro_init(int voices)
{
    /* Braids' noise (stmlib's Random) is one state for every oscillator, and nothing else sets it: seeded here,
     * every init starts the same stream -- the same song renders the same twice (cmds_test compares renders) */
    stmlib::Random::Seed(0x21);
    for (int v = 0; v < voices && v < SND_VOICES; v++) osc_make(v);
}

extern "C" void macro_strike(int v) { osc(v)->Strike(); }

extern "C" void macro_render(int v, int shape, int pitch_q7, int timbre, int color, int16_t *out, int n)
{
    static const uint8_t sync[16] = { 0 };
    MacroOscillator *o = osc(v);
    if (shape < 0) shape = 0;
    if (shape >= MACRO_SHAPES) shape = MACRO_SHAPES - 1;
    if (pitch_q7 < 0) pitch_q7 = 0;
    if (pitch_q7 > 127 * 128) pitch_q7 = 127 * 128;
    o->set_shape(static_cast<braids::MacroOscillatorShape>(shape));
    o->set_pitch(static_cast<int16_t>(pitch_q7));
    o->set_parameters(static_cast<int16_t>(timbre), static_cast<int16_t>(color));
    for (int i = 0; i + 16 <= n; i += 16) o->Render(sync, out + i, 16);   // (Braids renders 24 at most)
}

extern "C" const char *macro_shape_name(int shape)
{
    return shape >= 0 && shape < MACRO_SHAPES ? SHAPE_NAMES[shape] : "?";
}
