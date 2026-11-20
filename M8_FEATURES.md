# M8 Features Comparison with FM-8

This document lists features from the M8 operation manual and indicates whether they're implemented in FM-8.

**This is a checklist, not a reliable source.** Several "Implemented ✓" lines mark capabilities that do not
exist in the code (the EQ Editor, the File Browser, Song Template, Bundles, USB Drive Mode, the Sample
Editor, Song Snapshots), and some M8 semantics are mislabelled (RET, TBX, TIC; SNI and TBC are not M8
commands at all). Read a checkmark as "a byte or a label exists", not as "the behaviour exists".
`PLAN.md` is the more accurate record, and the commit messages say what each change found. (`MEMD.md`, the project's
memory file, is more accurate still where it exists -- but it is a local file, kept out of the repo.)

For what is missing and what it is worth building next, see **[GAPS.md](GAPS.md)** — a ranked survey of
the remaining gaps against the manual and Dirtywave's changelog, with the flash budget and the
blocked-on-hardware items spelled out.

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
- [x] System Settings View - theme, keys note preview (on/off, volume, octave), ERASE DATA, ABOUT; reached with two GLOs (the second from PROJECT). No backlight control: its line is the keys' enable (on always)
- [x] Theme View - the sixteen palettes, stepped in the settings' THEME
- [x] MIDI Mapping View - CC assignments
- [x] Live Mode - independent track control
- [x] Track Mute/Solo - `[OPTION]+[SHIFT]` and `[OPTION]+[PLAY]`

### Missing ✗
- [ ] FX Helper/Chooser - **IMPLEMENTED** via OPTION key (newly added)

## FX Commands

*(Corrected 2026-11-16 against Dirtywave's manual and changelog. Several entries here were wrong: RET is
the retrigger (not "repeat to"), TBX is the aux table (not "table xpose"), TIC sets a table's rate (not
an "advance phrase"), and SNI and TBC are not M8 commands at all — they had no entry in the manual, the
changelog, the M8's own on-device FX list, or any community reference — so both were deleted from the
enum. Treat this file as a checklist, not as a semantics source.)*

### Sequencer FX
- [x] ARP - Arpeggio (3 notes: base, +X, +Y)
- [x] ARC - Arpeggio config (X: direction and octaves, Y: ticks a note). X's digit table is not
      published by Dirtywave; FM-8 reads it as direction = X mod 3 (up / down / up-down) plus X div 3
      whole octaves
- [x] CHA - Chance (probability)
- [x] DEL - Delay step
- [x] GRV - Groove
- [x] GGR - Global groove (every track)
- [x] HOP - Hop (row Y of the next phrase; FF stops the track)
- [x] KIL - Kill note
- [x] RND - Random: reruns the command that last ran, its value rolled inside X down / Y up
- [x] RNL - Randomize left: the FX column to its left (or, in the first column, the note and instrument)
- [x] RET - Retrigger with a volume ramp
- [x] REP - Repeat the last FX, incrementing by XX a step
- [x] RMX - Remix: turn the tracks to the left to row Y. X (which tracks) is not published; FM-8 reads
      00 as every track to the left and 01-07 as that many of the nearest
- [x] RTO - Repeat to: the value an active REP stops at (it does not stop the REP)
- [x] NTH - Nth trigger
- [x] PSL - Portamento slope
- [x] PBN - Pitch bend
- [x] PVB - Vibrato speed/depth
- [x] PVX - Vibrato (alternative)
- [x] SNG - Song hop
- [x] SED - Seed the random draws
- [x] TBX - Aux table: table XX plays alongside the instrument's; 00 stops it, and a TIC on its row is
      the aux table's own rate
- [x] TBL - Table select
- [x] THO - Table hop
- [x] TIC - Table ticks a row (with a TBX on the row: the aux table's)
- [x] TPO - Tempo
- [x] TSP - Transpose
- [x] OFF - Note off

### Not in FM-8
- [ ] SCA - Track scale (key signature + scale number): needs a scale model FM-8 does not have
- [ ] SCG - Global scale (the same for the song)
- (SNI and TBC were once listed here as "snip" and "aux table commands". Neither is an M8 command -- no
      entry in the manual, the changelog, the M8's on-device FX list or any community reference -- so
      both were removed from the enum on 2026-11-16. TBX is the aux-table command.)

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

### Not Yet Implemented
1. **SCA / SCG (scales)** - the one real gap in the FX set. Both need a scale model FM-8 does not have:
   a set of scales with per-interval enables and detunes, a key signature, and a per-track override.
   That is a subsystem (data model, a SCALE view, the save format, note quantisation), not two commands.

2. **Selection to Sample / Render Options** - see the system features above.

### Notes
- The FX help (OPTION on an FX column, or SHIFT/EDIT with UP/DOWN) is now the M8's screen: a banner, the
  highlighted command's spelled-out name and what it does, and every command the instrument offers under
  the headings SEQUENCER, MIXER/FX and CURRENT INST.
- `fm8_cmd_name` (three letters), `fm8_cmd_name_full` (spelled out, the popup's title) and `fm8_cmd_desc`
  (what it does, one line) are all in `fw/core/seq/model.c`, indexed by the command id, with static
  asserts that their lengths match the enum's blocks. `flow_test` sweeps every id, so a command added
  without a name or a description fails the build's tests.
- RND/RNL, ARC, RTO, RMX and TBX were `break`-only stubs until 2026-11-16; all five work now.