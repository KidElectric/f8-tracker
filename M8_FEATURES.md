# M8 Features Comparison with F8 Tracker

This document lists features from the M8 operation manual and indicates whether they're implemented in F8 Tracker.

**Reconciled against HEAD (`4f89c14`, 2026-11-23): every mark below was looked for in the code, and a partial
line says on its own line which part is missing.** Three states:

| mark | means |
|---|---|
| `[x]` | the behaviour exists |
| `[~]` | part of it exists — the line names the part and what is left |
| `[ ]` | not implemented |

What changed in that pass, so the history is on the record: the **MIDI Mapping View**, **Song Snapshots**,
**Bundles**, **Sample Editor**, **File Browser**, **Song Template** and **USB Drive Mode** were ticked and
exist nowhere in `fw/core`; **Live Mode** was ticked and F8 Tracker has only its first piece; the **EQ Editor** now
has a right to its tick (`V_EQ`, `fw/core/snd/eq.c`), which it did not have when this file carried the warning
it used to. The M8 semantics this file once mislabelled (RET, TBX, TIC; SNI and TBC, which are not M8 commands
at all) are corrected under *FX Commands*.

`PLAN.md` and the commit messages carry the detail of how each of these was built; the FX commands' behaviour
is pinned by `fw/tests/run_cmds.sh` (every command an instrument offers must change the render), the
modulation destinations by `run_mods.sh`, the views and pages by `run_ui.sh` and `run_flow.sh`.

For what is missing and what it is worth building next, see **[GAPS.md](GAPS.md)** — a ranked survey of
the remaining gaps against the manual and Dirtywave's changelog, with the flash budget and the
blocked-on-hardware items spelled out.

## Views

F8 Tracker's whole view set is `V_SONG, V_CHAIN, V_PHRASE, V_TABLE, V_INST, V_MODS, V_INST_POOL, V_PROJECT, V_MIXER,
V_MIDI, V_FX, V_EQ, V_SETTINGS, V_GROOVE` (`fw/core/ui/ui.c:45`) — fourteen, and the mini-map is generated from
the same graph the SHIFT+arrows walk (`ui_minimap_ok` asserts the two agree).

### Implemented ✓
- [x] Project View - NAME, TEMPO, TRANSPOSE, LIVE QUANT, SWING A/B, CLOCK OUT, CPU TEST, MAIN, the eight track volumes, the three send returns, SCALE (hex 00-0F, SEL opens V_SCALE), NEW (`proj_fields`).
- [x] Song View - 8-track sequencer with chains and phrases
- [x] Chain View - playlist of phrases
- [x] Phrase View - 16-step sequence editor
- [x] Table View - 8-track table editor
- [x] Groove View - the M8's, over PHRASE (UP from it, DOWN back): 32 grooves, sixteen rows each, the ticks a phrase step takes in turn. PPQ is fixed at 24 rather than per-groove
- [x] Instrument View - instrument configuration
- [x] Instrument Modulation View - mod slot configuration (four slots; every destination on every engine is checked by `run_mods.sh`)
- [x] Instrument Pool View - every slot with its type, reached from INST. with ENV
- [x] Mixer View - the tracks' volumes and stereo meters, the three send returns and the master's MIX / LIM / DJF / OTT. The DJ filter is there but is one type with fixed resonance (GAPS.md §8)
- [~] EQ Editor View - 3-band parametric EQ **on the main mix only** (`V_EQ`, `fw/core/snd/eq.c`): seven band types including allpass, STEREO/MID/SIDE/L/R, the response curve plotted live, in the render path before the limiter. Left: the instruments' EQs, the three returns', and the M8's 128 assignable banks
- [~] Limiter & Mix Scope View - not a view of its own here: the mix's scope, the meters and LIM/DJF/OTT live on the mixer page. And the scope is the waveform, not the M8's histogram, while the limiter has no attack/release or soft-clip stage
- [x] Effect Settings View - ModFX, Delay, Reverb settings (`V_FX`, one send a screen, only the parameters that send reads)
- [x] System Settings View - theme, keys note preview (on/off, volume, octave), ERASE DATA, ABOUT; reached with two GLOs (the second from PROJECT). No backlight control: its line is the keys' enable (on always)
- [x] Theme View - a page of its own (`V_THEME`, SEL on the settings' THEME): the sixteen presets, a live swatch for each of the sixteen colour roles, per-role RED / GREEN / BLUE editing (an edit copies the preset into the CUSTOM slot), and CUSTOM downloaded as a `.f8theme` file, uploaded, and kept in `.f8bak` backups from the Projects page. No hue shift, no brightness/font (the M8's other Theme View fields)
- [x] Track Mute/Solo - `[OPTION]+[SHIFT]` mutes, `[OPTION]+[PLAY]` solos, all three held clears both; in every view
- [x] FX Helper/Chooser - the M8's full-screen help: OPTION on an FX column (or SHIFT/EDIT with UP/DOWN), the command's name spelled out, what it does, and every command the instrument offers under SEQUENCER / MIXER/FX / CURRENT INST
- [x] MIDI page - `V_MIDI`, UP from PROJECT: SYNC IN (clock / transport / song position), the record channel, REC VELOCITY, REC DEL/KIL, CLOCK OUT, and per track the channel, the instrument it answers, PG and MODE

### Missing ✗
- [x] MIDI Mapping View - CC assignments (2026-11-25): OPTION + a CC learns onto the cursor's setting, CONTROL MAP CH, the MIDI MAPS page (CC / MIN / MAX / the setting by name; REC deletes), 128 a song, saved with it (`ui.c` `ui_midi_cc`; `ui_test`, `save_test`). No touchscreen axis: the FM-1 has none
- [ ] Live Mode - independent track control. F8 Tracker has the first piece only: LIVE REC, mute/solo, and SEL + PLAY queueing the song, a chain or a phrase to take over in time (LIVE QUANTIZE says where). Per-track start/stop, and cueing several tracks against each other, are not there

## FX Commands

*(Corrected 2026-11-16 against Dirtywave's manual and changelog. Several entries here were wrong: RET is
the retrigger (not "repeat to"), TBX is the aux table (not "table xpose"), TIC sets a table's rate (not
an "advance phrase"), and SNI and TBC are not M8 commands at all — they had no entry in the manual, the
changelog, the M8's own on-device FX list, or any community reference — so both were deleted from the
enum. Treat this file as a checklist, not as a semantics source.)*

### Sequencer FX
- [x] ARP - Arpeggio (3 notes: base, +X, +Y)
- [x] ARC - Arpeggio config (X: direction and octaves, Y: ticks a note). X's digit table is not
      published by Dirtywave; F8 Tracker reads it as direction = X mod 3 (up / down / up-down) plus X div 3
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
- [x] RMX - Remix: turn the tracks to the left to row Y. X (which tracks) is not published; F8 Tracker reads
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

### Not in F8 Tracker
- [x] SCA - Track scale (key signature + scale number): step 2: `FX_SCA` per track, runtime (0xFF clears to the song's SCG, then the project's); step 3b: V_SCALE page
- [x] SCG - Global scale (the same for the song): step 2: `FX_SCG` song-wide (0xFF clears to the project's); step 3b: V_SCALE page
- [x] CHD - Chord: two offsets in the scale's steps, both upward (`CHD 24` the triad): step 2, MIDI OUT. See
      *Chords* in Notes for what F8 Tracker does differently.
- [x] ADD - One more note, its one byte signed (`00`-`7F` up, `80`-`FF` down, `FF` one step down): step 2,
      MIDI OUT
- [x] CRD - Hypersynth's chord pick (`CRD 0X`): step 4, on MIDI OUT (Hypersynth is step 5). F8 Tracker's bank is the
      **song's** (`prj.chords`, sixteen of six offsets, the CHORDS page), not the instrument's as the M8's is: an
      F8 Tracker instrument has 32 B of parameters. Sticky until the next CRD or the track's start; `FF` (any value past
      `0F`) stops it. On MIDI OUT it is F8 Tracker's own: the M8 offers CRD on Hypersynth only.
- [ ] The commands that set the three send effects, the main mix's EQ and the DJ filter from a step: the
      `X**` block (ModFX / delay / reverb parameters), `EQM`/`EQI`, and `DJC`/`DJR`/`DJT`. None of them are in
      F8 Tracker's enum, so the effects, the EQ and the filter can be set from their pages but not from a row.
      **These spellings are a lead, not a verified list** — the manual's text was not in this checkout to
      check them against, and Dirtywave does not publish the set in one place (GAPS.md §8 records the same
      reading). The M8's own device list is the thing to check them against.
- [ ] The input-mixer commands (the line/USB input's sends). Not a gap to close: the FM-1 has no audio input
      at all, so there is no signal to mix in — see *Two hardware limits* in GAPS.md
- (Naming, not a gap: F8 Tracker calls the ModFX's return volume `VCH` where the M8 uses `VMX`.)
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
- [x] DEG - Degrade (the same command as the SAMPLER's)

### DRUMSYN FX
*(F8 Tracker's own engine, so these are F8 Tracker's own names; `MDL DEC TON EXT LEV`, added 2026-11-20.)*
- [x] MDL - Model (the twelve drum types)
- [x] DEC - Decay
- [x] TON - Tone
- [x] EXT - Extra (the type's own fourth control: the kick's DRIVE, the hats' SIZZLE, the snare's SNAPPY …)
- [x] LEV - Level
      (A drum phrase saved before 2026-11-19 holds WAVSYNTH's `SHP`..`MIR` in these five places; `snd_param`
      reads those on a drum as these, so old phrases still play.)

### Modulation FX (FX_MOD0-FX_MOD31)
- [x] All 32 modulation commands: `EA AT HO DE ET LA LF LT` (env amount, attack, hold, decay, retrigger, LFO
      amount, LFO freq, LFO trigger), one set per slot numbered 1-4 — `EA1`..`EA4`, `AT1`..`AT4` and so on,
      grouped by slot in the help's list. `run_mods.sh` requires every one of them to change the sound.

## System Features

### Implemented ✓
- [x] Firmware update over USB - the browser installer (`build/fw/install.html`) and the M-UPGRADE protocol; recovery by holding OCT- at power-on into the update loader ("Felucca Update", 1209:0002)
- [x] Project storage - 22 slots in the flash, `PROJECT_001`-`PROJECT_022`, SAVE held for the list, the newest loading at power-on (`fw/core/store/save.c`, `run_save.sh`)
- [x] Instrument library - 120 slots in the flash, power-cut safe, reached from the pool view
- [x] System settings kept apart from the song - two 4 KB blocks at 0xFD000, written out of place and read back before the old one is erased, so a power cut or a firmware update cannot lose them (`fw/core/store/settings.c`, `run_settings.sh`)
- [x] Copy / cut / paste / clone - selection mode (`[SHIFT]+[OPTION]` in, EDIT for a clone, `[OPTION]+[EDIT]` cut, `[SHIFT]+[EDIT]` paste/delete) over the phrase, table, chain, song and groove grids
- [x] Undo / redo - `[OPTION]+[REC]` / `[OPTION]+[SEL]` (`fw/core/ui/undo.c`): each input's changes to what its view shows, kept as byte ranges; a run of knob turns on one cell is one step; a load or a new song clears the history
- [x] MIDI IN - clock-locked sync, transport, song position, per-track note input (F8 Tracker as a sound module), and note recording with DEL/KIL
- [x] MIDI OUT - the instrument type, its CC slots and program changes, and CLOCK OUT

### Missing ✗
- [ ] Song Snapshots - a temporary copy of the whole song, saved and recalled from the mixer. There is no such
      code; what `[SHIFT]+[OPTION]` and `[SHIFT]+[EDIT]` actually do is selection mode (copy / cut / paste). The
      song is 92 KB against about 28 KB of spare RAM, so a snapshot would have to live in the flash
- [ ] Bundles - no filesystem, and no card slot to put one on (GAPS.md §2)
- [ ] Song Template - no code. `[SHIFT]+[OPTION]` is selection mode, `[OPTION]+[SHIFT]` is the mute
- [ ] File Browser - F8 Tracker has a **slot list**, not a browser: 22 fixed project slots and a 120-slot instrument
      library in the flash, opened as a flat list. No paths, no directories, no files
- [ ] Sample Editor - nothing of it exists. The fifteen samples are compiled into the flash; `DEG` is a
      playback parameter, not an editor, and there is no input to record from
- [ ] USB Drive Mode (MSC) - the FM-1 is a USB peripheral that produces audio and MIDI; it is not a mass-storage
      device, and there is no card behind it to expose
- [ ] Selection to Sample - no renderer, no sample recording, and no sample storage
- [ ] Render Options - no render path and nowhere to write a file (GAPS.md §7, blocked on §2)

## Missing Features Summary

### Not yet implemented, ranked (the full reasoning is in GAPS.md)
1. **Scales** - DONE (steps 1-3b, `fe78107` → `458a8b3`): `f8_scale_t` × 16 + `prj.key`/`prj.scale` before song (FORMAT 8); factory sixteen compiled in; quantizer core (scale_nearest, scale_note, scale_off); format-7 migration; playback (track_pitch, SCA/SCG commands, note entry quantization); the V_SCALE page as fields (PROJECT's SCALE field, SEL opens it: the scale and the KEY, the twelve intervals' EN and DET in centi-semitones; K1-K4 the page's rule, K1 the field at the cursor; PRESETS the scale, SEL held first/last; the pad's OPTION + arrows per p. 29; EDIT + OPTION the factory reset; undo the scale and the two bytes); SCA/SCG at enum tail (126/127); SCA clears on stop. Open questions, to check on an M8: a TSP or a chain row's transpose retunes a note still ringing; ARP by degrees or by semitones snapped (chosen: semitones).

2. **MIDI CC** - one dispatch case (`0xB0`) plus a mapping table and its view; program change is read, but only
   as the track's instrument.

3. **EQ beyond the main mix** - the instruments' EQs, the three returns', the 128 banks. `fw/core/snd/eq.c`
   already gives the biquads, the coefficient rebuild and the curve plotter.

4. **Engines** - Hypersynth absent; WAVSYNTH has no wave tables and no SCAN; FMSYNTH's operator shapes have no
   SW6. The full 61-table set is the one item genuinely too big for the flash budget.

5. **Tier two** - the DJ filter's types and resonance, the limiter's attack/release and soft clip, OTT's TIME
   and COLOR, the filter types, the LFO's tick-rate shapes and VELOCITY TAKEOVER, the effect/EQ/DJ-filter FX
   commands above, and song snapshots.

6. **The storage tier, deferred on hardware** - filesystem, file browser, bundles, templates, MSC, the sample
   editor, and with them render/export: the FM-1 has no card slot.

### Notes
- **Chords, step 2 -- CHD and ADD on MIDI OUT** (`fw/core/seq/chord.c` for the tones, `fw/core/seq/player.c` for
  the sounding ones, `fw/tests/player_test.c`'s `chords()` for the behaviour). Where F8 Tracker differs from the M8, and
  what was measured rather than assumed:
  - **Only MIDI OUT sounds more than one note.** Every F8 Tracker engine is one voice a track, so on WAVSYNTH,
    FMSYNTH, SAMPLER, MACROSYN and DRUMSYN CHD and ADD do nothing -- `run_cmds` prints that reason instead of
    counting them dead. Hypersynth (step 5) is the second path the layer serves. The tones themselves come from
    `chord_tones`, which knows nothing about instruments, so an engine that grows polyphonic needs no new chord
    maths.
  - **`ADD`'s byte is signed, not two nibbles.** The M8's documentation (the manual names the command only in
    passing on p. 28) does not say how the offset is encoded, and a nibble cannot reach `+24` under chromatic nor
    go below the root at all. `CHD XY` keeps two nibbles, both upward, as the tutorial describes.
  - **A tone already sounding is not sent twice.** A note-on for a note a receiver already holds opens a second
    voice there, which one note-off cannot close -- so a chord whose offsets agree on one tone (`CHD 11`, or two
    columns agreeing, or a scale that steps back onto the root) sends that tone once.
  - **No chord tone is detuned on MIDI OUT**, because no note is: a MIDI OUT voice sends no pitch bend at all
    (voice.c), so a scale's detune cannot reach one voice of a chord any more than it reaches the root.
  - **Every way a note ends ends the whole chord**: a new note, `OFF` as a row and as a command, KILL, a retrigger
    (each voice ended and struck again, never struck over itself), mute, solo, stop, pause, a restart, the
    instrument's channel changing mid-chord (the voices keep the channel they went out on), and a `CHD` row with no
    note, which starts no chord and ends nothing -- the notes still ringing keep ringing. The M8's changelog needed
    a "hanging note issue with CHD command for MIDIOUT" fix; one pair of helpers (`track_note_off`,
    `track_note_kill`) is what keeps F8 Tracker out of it, and `chords()` counts each channel's note-ons against its
    note-offs after every one of those endings.
  - **The MIDI backlog went from 128 messages to 256** (voice.c's `MBL`, 512 B of RAM). Measured: the heaviest step
    a song can write -- eight tracks of MIDI OUT, seven tones each, the old chord ending as the new one starts --
    is 112 messages in the one audio half that ran the step, and a table's sends share that half. A message
    dropped there can be a note's end, which is a stuck note on the receiver, and the drop is silent.
- **Chords, step 3 -- KEYS: CHORD** (not the M8's: its keys play one note). The keys' switch (the last black key,
  or OCT- + OCT+) has a third stop after M8 PAD and NOTES: each key is a root playing the chord in force on the
  cursor's track -- the row's CHD/ADD, else the last one the track played -- in the track's scale, so C major and
  `CHD 24` make the keyboard play the key's diatonic triads. It sounds on MIDI OUT only (a mono engine plays the
  root), live, stopped or playing, and a MIDI IN note on the cursor's track is a root too. A written note on a row
  with no chord takes the chord into its free FX lanes (all of it, or the root alone and `NO FREE FX`).
- The FX help (OPTION on an FX column, or SHIFT/EDIT with UP/DOWN) is now the M8's screen: a banner, the
  highlighted command's spelled-out name and what it does, and every command the instrument offers under
  the headings SEQUENCER, MIXER/FX and CURRENT INST.
- `f8_cmd_name` (three letters), `f8_cmd_name_full` (spelled out, the popup's title) and `f8_cmd_desc`
  (what it does, one line) are all in `fw/core/seq/model.c`, indexed by the command id, with static
  asserts that their lengths match the enum's blocks. `flow_test` sweeps every id, so a command added
  without a name or a description fails the build's tests.
- RND/RNL, ARC, RTO, RMX and TBX were `break`-only stubs until 2026-11-16; all five work now.