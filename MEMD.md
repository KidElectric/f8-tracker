# Project Memory

## Decisions


## Active Context

- 2026-11-15: **Mixer track meters fix (2026-11-15)**: Complete horizontal grid layout for mixer view. Tracks arranged horizontally (8 per row) at row 3, columns 3,6,9,12,15,18,21,24. Bars drawn with g_rect at x=(3+t*3)*6+1, y=36, w=5, h=9 filled from bottom based on pv.level[t]/32 (0-8 range mapped to 0-9px height). Colors: C_GREEN for 0-4, C_YELLOW for 5-8. Knobs K1-K4 control tracks 1-4 when mixer_field < 4, tracks 5-8 when mixer_field == 4. Bars only show when pv.level[t] > 0 (song playing). Built with AC79_SDK=/Users/brian/fw-AC79_AIoT_SDK JIELI_TOOLCHAIN=/Users/brian/.jieli/toolchain python3 fw/tools/build.py → build/fw/ptfm.fwsc (613092 B) and build/fw/install.html (936679 B).
- 2026-11-15: **Mixer L/R separation**: Each track now has TWO separate bars (L and R channels) side by side, each 3px wide with 1px gap between. Peak indicators (tic marks) on each bar showing peak level. Based on reference screenshot showing L/R separation with peak tic marks.
- 2026-11-15: **Mixer navigation**: Press FX twice to enter mixer (song→table→mixer). From PROJECT, FX goes directly to mixer.
- 2026-11-15: **FM-8 vs ptfm reference**: FM-8 uses slightly different sizing (3px bars vs ptfm's 8px) and row positions but same horizontal grid concept. FM-8 uses 12px rows (CH=12), ptfm uses 26px.
- 2026-11-15: **Firmware locations**:
- - Web/emulator: build/fw/web/ptfm.wasm
- - Device firmware: build/fw/ptfm.fwsc
- - Installer: build/fw/install.html
- - Debug build: dist/debug/ptfm-debug.fwsc (requires --debug flag)

## Bugs & Fixes


## Changelog

- 2026-11-14: **OPTION button**: Added B_OPTION (bit 14), PK_OPTION mapped to key 14 (F3 white key next to SHIFT), fx_chooser() function shows FX commands with OPTION + DIRECTION keys
- 2026-11-14: **M8 FX commands**: Added FX_GGR, FX_RTO, FX_RMX, FX_TBC, FX_SNI, FX_ARC to enum with arc_mode/arc_ticks fields for ARC command
- 2026-11-14: **FX Helper/Chooser**: fx_chooser() cycles through ARP, CHA, DEL, GRV, HOP, KIL, RND, REP, TBL, TIC, TSP, OFF
- 2026-11-14: **Bug fixes**: ADSR modulation release fix (voice_block check all modulators done + sended), drum notes fix (sdone marking)
- 2026-11-14: **M8_FEATURES.md**: Documents all M8 features and implementation status in FM-8
- 2026-11-14: **Instrument Pool view**: Added V_INST_POOL accessed via B_ENV when already in V_INST. Shows all instrument slots with type. Notes select instruments.
- 2026-11-14: **M8 FX commands**: Added FX_GGR, FX_RTO, FX_RMX, FX_TBC, FX_SNI, FX_ARC to enum with arc_mode/arc_ticks fields
- 2026-11-14: **OPTION button**: Added B_OPTION (bit 14), PK_OPTION mapped to key 14 (F3 white key next to SHIFT), fx_chooser() function
- 2026-11-14: **FX Command Help/Chooser**: fx_chooser() cycles through FX commands with OPTION + DIRECTION keys
- 2026-11-14: **Bug fixes**: ADSR modulation release fix, drum notes fix
- 2026-11-15: Mixer track volumes applied: voice_block multiplies the gain by prj.vol_track[t] (the mixer's track volume now changes the output; FX_VT1-8 work)
- 2026-11-15: DRUMSYN fixed: per-voice drum state (phase/noise/env), envelope Q16, loud models, plays out over its decay; keyboard preview makes sound (peak ~19k)
- 2026-11-15: FX Command Help popup: opens with SHIFT+UP/DOWN (or EDIT+UP/DOWN, or OPTION) on an FX column in phrase/table; lists commands, selects with DIRECTION, inserts on release
- 2026-11-15: **Mixer track meters**: Changed from sparse 8 single-pixel columns to wider 5px vertical bars that are filled from bottom; changed mixer layout from vertical (8 tracks per column) to horizontal grid layout (8 tracks per row) like ptfm reference; added knob mapping for K1-K4 to tracks 1-4 in mixer view; cleaned up footer to remove redundant info
- 2026-11-15: **Mixer track meters**: Changed from sparse 8 single-pixel columns to wider 5px vertical bars that are filled from bottom; changed mixer layout from vertical (8 tracks per column) to horizontal grid layout (8 tracks per row) like ptfm reference; added knob mapping for K1-K4 to tracks 1-4 in mixer view; cleaned up footer to remove redundant info
- 2026-11-15: **Mixer horizontal layout fix**: Mixer now shows 8 tracks per row (horizontal) instead of 8 tracks per column (vertical). Tracks arranged at row 3, columns 3,6,9,12,15,18,21,24. Bars drawn with g_rect at x=(3+t*3)*6+1, y=36, w=5, h=9 filled from bottom. Level from pv.level[t]/32 gives 0-8, mapped to 0-9px height. Verified in emulator with FX twice to enter mixer while song playing.
- 2026-11-15: **Mixer bar visibility**: Bars only show when pv.level[t] > 0, which requires voices to be active (song playing). When song stops, bars go to 0. This is correct behavior - meters reflect live audio levels.
- 2026-11-15: **Firmware build**: Use AC79_SDK=/Users/brian/fw-AC79_AIoT_SDK JIELI_TOOLCHAIN=/Users/brian/.jieli/toolchain JIELI_DOCKER=0 python3 fw/tools/build.py. Output at build/fw/ptfm.fwsc (613092 B) and build/fw/install.html. The emulator uses a separate build via python3 -I emulator/build.py --debug.
- 2026-11-15: **Mixer track meters**: Changed from sparse 8 single-pixel columns to wider 5px vertical bars that are filled from bottom; changed mixer layout from vertical (8 tracks per column) to horizontal grid layout (8 tracks per row) like ptfm reference; added knob mapping for K1-K4 to tracks 1-4 in mixer view; cleaned up footer to remove redundant info
- 2026-11-15: **Mixer horizontal layout fix**: Mixer now shows 8 tracks per row (horizontal) instead of 8 tracks per column (vertical). Tracks arranged at row 3, columns 3,6,9,12,15,18,21,24. Bars drawn with g_rect at x=(3+t*3)*6+1, y=36, w=5, h=9 filled from bottom. Level from pv.level[t]/32 gives 0-8, mapped to 0-9px height. Verified in emulator with FX twice to enter mixer while song playing.
- 2026-11-15: **Mixer bar visibility**: Bars only show when pv.level[t] > 0, which requires voices to be active (song playing). When song stops, bars go to 0. This is correct behavior - meters reflect live audio levels.
- 2026-11-15: **Firmware build**: Use AC79_SDK=/Users/brian/fw-AC79_AIoT_SDK JIELI_TOOLCHAIN=/Users/brian/.jieli/toolchain JIELI_DOCKER=0 python3 fw/tools/build.py. Output at build/fw/ptfm.fwsc (613092 B) and build/fw/install.html. The emulator uses a separate build via python3 -I emulator/build.py --debug.
- 2026-11-15: **M8 reference layout**: In ptfm reference, draw_mixer() uses horizontal grid: 8 tracks per row, each track's LVL as vertical bar at x=30+k*26 (k=0-7), y=Y0+30+j*26 where j is parameter row. Bars drawn with g_rect(x+6, y+20-hgt, 8, hgt, col) - 8px wide, variable height. FM-8 uses similar but slightly different sizing (5px bars).
- 2026-11-15: **Mixer navigation**: Press FX button twice to enter mixer from any view: FX (song→table), FX (table→mixer). From PROJECT view, FX also goes to mixer directly.
- 2026-11-15: **Mixer knob mapping**: K1-K4 control tracks 1-4 when mixer_field < 4. When mixer_field == 4 (track 4 cursor), K1-K4 control tracks 5-8. This matches M8 behavior where knobs edit the track at cursor position.
- 2026-11-15: **Mixer track meters**: Changed from sparse 8 single-pixel columns to wider 5px vertical bars that are filled from bottom; changed mixer layout from vertical (8 tracks per column) to horizontal grid layout (8 tracks per row) like ptfm reference; added knob mapping for K1-K4 to tracks 1-4 in mixer view; cleaned up footer to remove redundant info
- 2026-11-15: **Mixer horizontal layout fix**: Mixer now shows 8 tracks per row (horizontal) instead of 8 tracks per column (vertical). Tracks arranged at row 3, columns 3,6,9,12,15,18,21,24. Bars drawn with g_rect at x=(3+t*3)*6+1, y=36, w=5, h=9 filled from bottom. Level from pv.level[t]/32 gives 0-8, mapped to 0-9px height. Verified in emulator with FX twice to enter mixer while song playing.
- 2026-11-15: **Mixer bar visibility**: Bars only show when pv.level[t] > 0, which requires voices to be active (song playing). When song stops, bars go to 0. This is correct behavior - meters reflect live audio levels.
- 2026-11-15: **Firmware build**: Use AC79_SDK=/Users/brian/fw-AC79_AIoT_SDK JIELI_TOOLCHAIN=/Users/brian/.jieli/toolchain JIELI_DOCKER=0 python3 fw/tools/build.py. Output at build/fw/ptfm.fwsc (613092 B) and build/fw/install.html. The emulator uses a separate build via python3 -I emulator/build.py --debug.
- 2026-11-15: **M8 reference layout**: In ptfm reference, draw_mixer() uses horizontal grid: 8 tracks per row, each track's LVL as vertical bar at x=30+k*26 (k=0-7), y=Y0+30+j*26 where j is parameter row. Bars drawn with g_rect(x+6, y+20-hgt, 8, hgt, col) - 8px wide, variable height. FM-8 uses similar but slightly different sizing (5px bars).
- 2026-11-15: **Mixer navigation**: Press FX button twice to enter mixer from any view: FX (song→table), FX (table→mixer). From PROJECT view, FX also goes to mixer directly.
- 2026-11-15: **Mixer knob mapping**: K1-K4 control tracks 1-4 when mixer_field < 4. When mixer_field == 4 (track 4 cursor), K1-K4 control tracks 5-8. This matches M8 behavior where knobs edit the track at cursor position.
- 2026-11-15: **Mixer needs L/R separation**: The reference shows separate L and R channel bars for each track, not just a single merged bar. Each track should have two vertical bars side by side (L and R).
- 2026-11-15: **Mixer needs peak indicators**: Small tic marks showing peak audio level on each bar.

## Patterns


## Design

- DRUMSYN implementation plan (from PLAN.md):
- 1. Add Plaits drums to third_party:
- Vendor plaits/dsp/drums from Mutable Dreams
- Plaits uses floats, needs -mfprev1 for FPU
- 2. Create drum_engines.h/.c:
- Analog bass drum
- Synthetic bass drum
- Analog snare
- Synthetic snare
- Hi-hat
- Tom (bass tuned up)
- Clap
- Rim
- Cowbell
- 3. Create drum.cc/.h:
- C wrapper for FM-8 (extern "C")
- Render 64 samples at a time
- Parameters: MODEL, DECAY, TONE, SNAP, SWEEP, DRIVE
- Note tunes, velocity accents
- 4. Instrument definition:
- IT_DRUMSYN in enum
- 32 parameter bytes (8 drums x 4 settings each in KIT mode)
- UI page with MODEL dropdown and knobs
- 5. FPU handling:
- Enable -mfprev1 for audio context
- No FPU state save/restore (audio only)
- Check no soft-float helpers linked
- 6. Test:
- Verify no floats in non-audio code
- Test all drum models
- CPU measurement
- DRUMSYN implementation plan (from PLAN.md):
- 1. Add Plaits drums to third_party:
- Vendor plaits/dsp/drums from Mutable Dreams
- Plaits uses floats, needs -mfprev1 for FPU
- 2. Create drum_engines.h/.c:
- Analog bass drum
- Synthetic bass drum
- Analog snare
- Synthetic snare
- Hi-hat
- Tom (bass tuned up)
- Clap
- Rim
- Cowbell
- 3. Create drum.cc/.h:
- C wrapper for FM-8 (extern "C")
- Render 64 samples at a time
- Parameters: MODEL, DECAY, TONE, SNAP, SWEEP, DRIVE
- Note tunes, velocity accents
- 4. Instrument definition:
- IT_DRUMSYN in enum
- 32 parameter bytes (8 drums x 4 settings each in KIT mode)
- UI page with MODEL dropdown and knobs
- 5. FPU handling:
- Enable -mfprev1 for audio context
- No FPU state save/restore (audio only)
- Check no soft-float helpers linked
- 6. Test:
- Verify no floats in non-audio code
- Test all drum models
- CPU measurement
- ## Decisions
- **Simpler integer-based drum synth first**: Since Plaits uses floats extensively and the FPU needs careful handling (audio-only context, no state save/restore), I'll create an initial integer-based drum synthesizer that mimics the sounds without floats. This can be upgraded to Plaits later if needed.
- **Instrument type placement**: MIDI OUT is now last in the instrument enum (IT_MACROSYN=4, IT_MIDIOUT=5, IT_COUNT=6)
- **Parameter layout**: 32 bytes per instrument, matching Braids' macro.cc pattern
- **Rendering**: 64-sample blocks at 44.1 kHz, matching FM-8's audio block size
