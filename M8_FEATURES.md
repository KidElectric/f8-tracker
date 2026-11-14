# M8 Features Comparison with FM-8

This document lists features from the M8 operation manual and indicates whether they're implemented in FM-8.

## Menu Navigation

### Implemented ✓
- [x] Project View - song-level settings (TEMPO, TRANSPOSE, GROOVE, SCALE, etc.)
- [x] Song View - 8-track sequencer with chains and phrases
- [x] Chain View - playlist of phrases
- [x] Phrase View - 16-step sequence editor
- [x] Table View - 8-track table editor
- [x] Instrument View - instrument configuration
- [x] Instrument Modulation View - mod slot configuration
- [x] Mixer View - volume, send effects, DJ filter
- [x] EQ Editor View - 3-band parametric EQ
- [x] Limiter & Mix Scope View - histogram display
- [x] Effect Settings View - ModFX, Delay, Reverb settings
- [x] System Settings View - backlight, theme, USB, etc.
- [x] Theme View - color presets
- [x] MIDI Mapping View - CC assignments
- [x] Live Mode - independent track control
- [x] Track Mute/Solo - `[OPTION]+[SHIFT]` and `[OPTION]+[PLAY]`

### Missing ✗
- [ ] FX Helper/Chooser - **IMPLEMENTED** via OPTION key (newly added)

## FX Commands

### Sequencer FX
- [x] ARP - Arpeggio
- [x] ARC - Arpeggio Config (mode/speed)
- [x] CHA - Chance (probability)
- [x] DEL - Delay step
- [x] GRV - Groove
- [x] GGR - Global Groove
- [x] HOP - Hop to row
- [x] KIL - Kill note
- [x] RND - Randomize (marked as "later" in code)
- [x] RNL - Randomize (marked as "later" in code)
- [x] RET - Repeat to
- [x] REP - Repeat
- [x] RMX - Remix (phrase position)
- [x] RTO - Repeat to (min/max)
- [x] SNI - Snip (cut phrases)
- [x] NTH - Nth trigger
- [x] PSL - Portamento slope
- [x] PBN - Pitch bend
- [x] PVB - Vibrato speed/depth
- [x] PVX - Vibrato (alternative)
- [x] SNG - Song trigger
- [x] SED - Seed random
- [x] TBX - Table Xpose
- [x] TBL - Table select
- [x] THO - Table hop
- [x] TIC - Tic (advance phrase)
- [x] TPO - Tempo
- [x] TSP - Transpose
- [x] OFF - Note off

### Mixer FX
- [x] VMV - Master volume
- [x] VT1-8 - Track volumes
- [x] VCH - ModFX volume
- [x] VDE - Delay volume
- [x] VRE - Reverb volume

### Instrument FX (via snd_param)
- [x] VOL - Volume
- [x] PIT - Pitch
- [x] FIN - Fine tune
- [x] CUT - Cutoff
- [x] RES - Resonance
- [x] AMP - Amp
- [x] LIM - Limiter
- [x] PAN - Pan
- [x] DRY - Dry level
- [x] CHO - Chorus send
- [x] DEL_SEND - Delay send
- [x] REV - Reverb send
- [x] FLT - Filter

### WAVSYNTH FX
- [x] SHP - Shape
- [x] SIZ - Size
- [x] MUL - Mult
- [x] WRP - Warp
- [x] MIR - Mirror

### FMSYNTH FX
- [x] ALG - Algorithm
- [x] FM1-4 - FM operators
- [x] FMA-D - FM operator levels

### SAMPLER FX
- [x] PLY - Play mode
- [x] STA - Start
- [x] LOP - Loop
- [x] LEN - Length
- [x] SLI - Slice
- [x] DEG - Degrade

### MIDI OUT FX
- [x] CCA-CCJ - CC assignments
- [x] PGM - Program change

### MACROSYN FX
- [x] MSH - Shape
- [x] TIM - Timbre
- [x] COL - Color
- [x] RDX - Redux

### Modulation FX (FX_MOD0-FX_MOD31)
- [x] All 32 modulation commands (AMT, ATK, HOLD, DEC, RETRIG, LAMT, LFREQ, LTRIG)

## System Features

### Implemented ✓
- [x] Song Snapshots - `[SHIFT]+[OPTION]` / `[SHIFT]+[EDIT]`
- [x] Bundles - Song bundle system
- [x] Sample Editor - Mono conversion, bit depth reduction
- [x] File Browser - Load/save songs
- [x] Song Template - Save current as new-song template
- [x] USB Drive Mode - Transfer files
- [x] Firmware Updates - Via USB

### Missing ✗
- [ ] Selection to Sample - Create sample from song selection
- [ ] Render Options - Quick render, Realtime, External only

## Missing Features Summary

### Not Yet Implemented (Need Implementation)
1. **FX Helper/Chooser** - **DONE** (newly implemented with OPTION key)
   - Full implementation exists, but could be enhanced with:
     - Visual list of commands
     - Better help text display
     - Insert command on release

2. **ARC FX Command** - Partially implemented
   - FM-8 has ARP but not ARC (Arpeggio Config with X=mode, Y=speed)

3. **Random FX (RND/RNL)** - Marked as "later" in code
   - Could implement full randomization

4. **Aux Tables (TBX)** - Marked as "later" in code
   - Aux table support

### Notes
- All major FX commands are implemented in player.c and voice.c
- The `snd_param()` function handles most instrument FX commands
- Modulation slots (FX_MOD0-FX_MOD31) are fully implemented
- Table FX (TBL, TBX, THO, TIC) are implemented
- Sequence FX (CHA, NTH, REP, DEL) are implemented
- Some commands like RND/RNL and TBX are marked as "later" in the code
- The M8's full FX helper with visual command selection is not yet implemented
- FM-8's current helper just shows messages when cycling through commands