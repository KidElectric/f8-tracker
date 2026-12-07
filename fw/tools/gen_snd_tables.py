# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 F8 Tracker contributors
"""fw/core/snd/tables.h: the sound's tables (kept in the tree). See the inline generator in the project's history;
this file documents the formulas:
  SIN_Q15[1024]     sin, Q15
  NOTE_INC[128]     a MIDI note's phase increment, 2^32 a cycle, at 44,100 Hz
  FINE_Q16[256]     2^(f / 3072): a 1/256 semitone's ratio, Q16
  CUTOFF_F[256]     the SVF's f (2 sin(pi fc / 2 fs), 2x oversampled) for CUTOFF 00-FF, fc = 20 * 2^(v/255 * 9.7) Hz
  CUTOFF_G[256]     the trapezoidal (ZDF) SVF's g: tan(pi fc / fs), Q16, at 44,100 Hz, fc as CUTOFF_F's
  ENV_FRAMES[256]   an envelope time value's frames: 10 ms * 2^(v/28)
"""
