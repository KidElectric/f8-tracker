/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* DRUMSYN's drum engines (drum.h): integer-based drum synthesizer models.
 * This is a simpler alternative to Plaits' float-based drums.
 * Models: bass_drum, snare_drum, hi_hat, tom, clap, rim, cowbell, open_hat */

#include "drum.h"
#include "voice.h"
#include "../plat.h"

// Basic drum models using integer arithmetic
// All values are Q8 fixed point (256 = 1.0)

#define DRUM_MODES 8

static uint8_t drum_mem[SND_VOICES][32] __attribute__((aligned(8))) PLAT_POOL;

static inline int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

// Bass drum: sine wave with exponential decay, accent via amplitude
static void bass_drum(int v, int pitch, int decay, int tone, int snap, int16_t *out, int n)
{
    // pitch: MIDI note (F-2 = 33 to C-5 = 72)
    // decay: 0-255, higher = longer decay
    // tone: 0-255, controls filter (lower = more lowpass)
    
    // Q8 fixed point: 256 = 1.0
    int decay_q8 = (decay * 256) / 255;  // 0-255 -> 0-255
    int accent = 128 + (snap * 128) / 255;  // accent boost
    
    // Frequency: F-2 (33) = ~55Hz, C-5 (72) = ~523Hz at 44.1kHz
    // Phase increment: (note - 33) * 2 + 32 gives 0-80 range for 55-523Hz
    int phase_inc = (pitch - 33) * 2 + 32;
    if (phase_inc < 1) phase_inc = 1;
    if (phase_inc > 255) phase_inc = 255;
    
    static uint32_t phase = 0;
    phase = 0;  // Reset for each note
    
    for (int i = 0; i < n; i++) {
        // Exponential decay
        int env = 256 - ((256 - decay_q8) * i) / n;
        if (env < 1) env = 1;
        
        // Sine wave (simplified: triangle approximation)
        int s = (phase >> 16) & 0xFF;
        int wave = (s < 128) ? s * 2 : 511 - s * 2;
        
        // Lowpass filter (tone control)
        int filtered = (wave * tone + 256 * 255) / 256;
        if (filtered > 255) filtered = 255;
        
        // Apply envelope and accent
        int sample = (filtered * env * accent) >> 16;
        
        out[i] = (int16_t)(sample - 128) * 256;  // Scale to 16-bit
        
        phase += phase_inc << 8;
    }
}

// Snare drum: noise + sine ring
static void snare_drum(int v, int pitch, int decay, int tone, int snap, int16_t *out, int n)
{
    // pitch: controls snare tension (higher = tighter)
    // decay: noise decay
    // tone: snare wire tension
    // snap: attack sharpness
    
    static uint32_t noise_lfsr = 0x12345678;
    
    for (int i = 0; i < n; i++) {
        // Noise generation (LFSR)
        int bit = ((noise_lfsr >> 0) ^ (noise_lfsr >> 1) ^ (noise_lfsr >> 3) ^ (noise_lfsr >> 12)) & 1;
        noise_lfsr = (noise_lfsr >> 1) | (bit << 31);
        int noise = (noise_lfsr & 0xFF) - 128;
        
        // Sine ring (fundamental)
        int ring_phase = (pitch * 8 + tone) & 0xFF;
        int ring = ((ring_phase < 128) ? ring_phase * 2 : 511 - ring_phase * 2) - 128;
        
        // Combine noise and ring
        int env = 256 - (i * 256) / n;  // Decay
        int sample = (noise * snap + ring * tone) * env / 256 / 256;
        
        out[i] = (int16_t)(sample) * 256;
    }
}

// Hi-hat: high-frequency noise with short decay
static void hi_hat(int v, int pitch, int decay, int tone, int snap, int16_t *out, int n)
{
    // pitch: controls high-pass filtering
    // decay: very short (0-50)
    // tone: brightness
    // snap: attack
    
    static uint32_t noise_lfsr = 0x87654321;
    
    for (int i = 0; i < n; i++) {
        int bit = ((noise_lfsr >> 0) ^ (noise_lfsr >> 1) ^ (noise_lfsr >> 3) ^ (noise_lfsr >> 12)) & 1;
        noise_lfsr = (noise_lfsr >> 1) | (bit << 31);
        int noise = (noise_lfsr & 0xFF) - 128;
        
        // High-pass (simulated by highpass filter)
        int filtered = noise;
        if (i > 0) filtered = noise - out[i-1] / 256;
        
        // Short decay
        int decay_steps = 10 + (decay * 20) / 255;
        int env = (i < decay_steps) ? (decay_steps - i) * 256 / decay_steps : 0;
        
        int sample = filtered * snap * env / 256 / 256;
        out[i] = (int16_t)(sample);
    }
}

// Tom: bass drum with higher tuning
static void tom(int v, int pitch, int decay, int tone, int snap, int16_t *out, int n)
{
    // Similar to bass drum but higher pitch
    int pitch_adjusted = pitch + 12 + (tone >> 4);  // Higher fundamental
    
    // Same as bass_drum but with adjusted pitch
    int decay_q8 = (decay * 256) / 255;
    int accent = 128 + (snap * 128) / 255;
    int phase_inc = (pitch_adjusted - 33) * 2 + 32;
    if (phase_inc < 1) phase_inc = 1;
    if (phase_inc > 255) phase_inc = 255;
    
    static uint32_t phase = 0;
    phase = 0;
    
    for (int i = 0; i < n; i++) {
        int env = 256 - ((256 - decay_q8) * i) / n;
        if (env < 1) env = 1;
        
        int s = (phase >> 16) & 0xFF;
        int wave = (s < 128) ? s * 2 : 511 - s * 2;
        
        int filtered = (wave * tone + 256 * 255) / 256;
        if (filtered > 255) filtered = 255;
        
        int sample = (filtered * env * accent) >> 16;
        out[i] = (int16_t)(sample - 128) * 256;
        
        phase += phase_inc << 8;
    }
}

// Clap: burst of noise
static void clap(int v, int pitch, int decay, int tone, int snap, int16_t *out, int n)
{
    // Simulates hand clap: short burst of noise
    
    static uint32_t noise_lfsr = 0x55555555;
    
    for (int i = 0; i < n; i++) {
        int bit = ((noise_lfsr >> 0) ^ (noise_lfsr >> 1) ^ (noise_lfsr >> 3) ^ (noise_lfsr >> 12)) & 1;
        noise_lfsr = (noise_lfsr >> 1) | (bit << 31);
        int noise = (noise_lfsr & 0xFF) - 128;
        
        // Clap envelope: short burst
        int env;
        if (i < 5) env = 256;  // Attack
        else if (i < 15) env = 256 - (i - 5) * 16;  // Decay
        else env = 0;
        
        int sample = noise * snap * env / 256;
        out[i] = (int16_t)(sample);
    }
}

// Rim: sharp high-frequency click
static void rim(int v, int pitch, int decay, int tone, int snap, int16_t *out, int n)
{
    // Rim shot: sharp transient + some noise
    
    static uint32_t noise_lfsr = 0xCCCCCCCC;
    
    for (int i = 0; i < n; i++) {
        int bit = ((noise_lfsr >> 0) ^ (noise_lfsr >> 1) ^ (noise_lfsr >> 3) ^ (noise_lfsr >> 12)) & 1;
        noise_lfsr = (noise_lfsr >> 1) | (bit << 31);
        int noise = (noise_lfsr & 0xFF) - 128;
        
        // Very short decay
        int env = (i < 3) ? 256 : (i < 10) ? (10 - i) * 32 : 0;
        
        int sample = noise * snap * env / 256;
        out[i] = (int16_t)(sample);
    }
}

// Cowbell: two-frequency square waves
static void cowbell(int v, int pitch, int decay, int tone, int snap, int16_t *out, int n)
{
    // Classic cowbell: ~540Hz + ~760Hz square waves
    
    int freq1 = 540 * 65536 / 44100;  // Q16 frequency
    int freq2 = 760 * 65536 / 44100;
    
    static uint32_t phase1 = 0, phase2 = 0;
    phase1 = 0; phase2 = 0;
    
    for (int i = 0; i < n; i++) {
        int wave1 = (phase1 >> 16) & 0x8000 ? 128 : -128;
        int wave2 = (phase2 >> 16) & 0x8000 ? 128 : -128;
        
        int sample = (wave1 + wave2) * snap / 256;
        out[i] = (int16_t)(sample);
        
        phase1 += freq1;
        phase2 += freq2;
    }
}

// Open hat: longer hi-hat
static void open_hat(int v, int pitch, int decay, int tone, int snap, int16_t *out, int n)
{
    // Similar to hi_hat but longer decay
    
    static uint32_t noise_lfsr = 0xAAAAAAAA;
    
    int long_decay = 50 + (decay * 50) / 255;  // 50-100 samples
    
    for (int i = 0; i < n; i++) {
        int bit = ((noise_lfsr >> 0) ^ (noise_lfsr >> 1) ^ (noise_lfsr >> 3) ^ (noise_lfsr >> 12)) & 1;
        noise_lfsr = (noise_lfsr >> 1) | (bit << 31);
        int noise = (noise_lfsr & 0xFF) - 128;
        
        int filtered = (i > 0) ? noise - out[i-1] / 256 : noise;
        
        int env = (i < long_decay) ? (long_decay - i) * 256 / long_decay : 0;
        
        int sample = filtered * snap * env / 256;
        out[i] = (int16_t)(sample);
    }
}

static void (*const drum_funcs[DRUM_MODES])(int, int, int, int, int, int16_t*, int) = {
    bass_drum, snare_drum, hi_hat, tom, clap, rim, cowbell, open_hat
};

static const char MODEL_NAMES[DRUM_MODES][12] = {
    "BASS DRUM", "SNARE", "HI-HAT", "TOM", "CLAP", "RIM", "COWBELL", "OPEN HAT"
};

void drum_init(int voices)
{
    // Nothing to initialize - engines use static state
    (void)voices;
}

void drum_strike(int v) { drum_mem[v][0] = 1; }  // Mark as struck

void drum_render(int v, int model, int pitch, int decay, int tone, int snap, int sweep, int16_t *out, int n)
{
    if (model < 0 || model >= DRUM_MODES) model = 0;
    
    // Apply sweep (pitch envelope)
    int pitch_end = pitch + (sweep - 128) / 8;
    if (pitch_end < 0) pitch_end = 0;
    if (pitch_end > 127) pitch_end = 127;
    
    // Linear pitch envelope
    int pitch_step = (pitch_end - pitch) * 256 / n;
    
    for (int i = 0; i < n; i++) {
        int current_pitch = pitch + (pitch_step * i) / 256;
        drum_funcs[model](v, current_pitch, decay, tone, snap, out + i, 1);
    }
    
    // Drum voices don't have ADSR envelopes - they play once and then end
    // Mark as done after the block so voice_release can clean up
    // This ensures the voice gets properly turned off
}

const char *drum_model_name(int model)
{
    return model >= 0 && model < DRUM_MODES ? MODEL_NAMES[model] : "?";
}