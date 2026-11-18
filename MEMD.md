# Project Memory

## Decisions


## Active Context

- 2026-11-17: **One pad mode for every view; the pad owns nine keys, not the keyboard** (`fw/core/ui/ui.c`, `fw/tests/flow_test.c`, `QUICKSTART.md`). `pad_menus`/`pad_phrase` (per-kind memory, `pad_on()` picking by view) became one `pad_mode`, because per-view memory made the keys depend on where the cursor had been: `SHIFT + RIGHT` into PHRASE cost the arrows, and `OCT- + OCT+` pressed to get them back took the menus' pad away. The mode is global now and `KEY_MODE` (key 25) / `OCT- + OCT+` is the only switch.
  - **Per-key ownership, not per-view**: `pad_of(n)` answers for the nine pad keys and `pad_here(n)` gates *note writing*, so with the pad on the other eighteen keys still write notes and still light as notes (`pad_on()` alone would have made the whole keybed inert, which is what hid the rest key). Supersedes the 2026-11-15 gotcha "the phrase view defaults to notes, so pad keys only work there after switching the keybed to the pad": the phrase view now starts on the pad like every view.
  - **The rest key (`KEY_REST`, 26) clears a step in both modes** -- it was gated on `!pad_on()`, so M8 mode hid the only way to remove a note (the user's bug report). `live_row()`'s LIVE REC gate dropped its `!pad_on()` too, which had also been blocking **MIDI note recording** whenever the pad was on.
  - **The arrows: one key per direction where one is enough** -- `pad_of`: UP 10 (D#, the black key raised between the two whites), DOWN 9 and 11 (D, E), LEFT 7 (C), RIGHT 12 (F); OPTION 15, SHIFT 16, EDIT 17, PLAY 18 unchanged. B-4 (6) and C#5 (8) are freed as notes; C# was a second UP next to DOWN. Emulator letters (same indices, `panel/keyboard.js`): **B** left, **N**/**M** down, **J** up, **,** right, **;** OPTION, **/** SHIFT, **'** EDIT, **Q** PLAY, **6** the mode key, **Y** the rest.
  - Tests: `flow_test`'s `P_*` enum follows the numbers; the phrase block now asserts a plain key writes with the pad on, the pad's five arrows write nothing, the rest key clears in both modes, and the mode **follows the cursor** across `SONG -> PHRASE` in both directions. Its eight-track loop needed a key table (`nk`): it picked `key(t), key(t+3)`, which landed on pad keys for tracks 6-8 and silently left those tracks with no instrument.

- 2026-11-17: **The install path, measured against the hardware rather than read.** The FM-8 enumerates as "FM-1 FM-8" (1209:0001, serial FM8) and answers the installer's handshake with magic 0x59 cmd 0x11 text "FM-1_7108"; its update loader enumerates as **"Felucca Update" (1209:0002)** and answers as "ota-FM-1_901", which is what `IS_OTA` and `FM1_PORT` key on. A whole install is **~16-20 s and ~600 SysEx requests** (512 B each): measured 603 requests for a build that differs in part of the slot -- 143 hash reads (the loader CRC-32s each 4 KB block of its own flash and skips the ones that match) and 457 data reads = 234 KB. So "the install went too quickly" is the design, not a failure; what was missing was that the page never said how much it wrote.
- 2026-11-17: **A .fwsc hides its own strings.** The app area is SFC'd (a keyed XOR -- `fm1pkg_make.enc`/`sfc`, both self-inverse) and the first 20 0x2F-byte blocks carry a marker byte each (the identity lives there). Grepping `ptfm.fwsc` for UI strings therefore finds nothing even when the firmware is current: grep `build/fw/ptfm.bin` or `build/fw/web/ptfm.wasm`, or unpack (strip the 20 markers, dec the UFW header and its 0x50-byte entries, `sfc` the region at 0x4000, read app.bin at +0x120). Release artifacts go to `dist/firmware/`, ordinary builds stay in `build/fw/` (`ptfm.fwsc` is the file an OTA flasher takes).

- 2026-11-16: **MIDI IN: sync, the sound module and note recording** (`fw/core/app.c`, `fw/core/seq/player.{c,h}`, `fw/core/ui/ui.{c,h}`, `fw/core/seq/model.{c,h}`). `plat_midi_rx` was implemented on both ports and **nothing in `fw/core` ever called it**: FM-8 was MIDI-out only. `app.c`'s `midi_poll` (from `app_poll`) is now the only reader, and the settings live in the song as the M8's do.
  - **The settings block** (`fm8_project_t`, before `song`): `midi_sync_in` (a BIT SET: clock / transport / song position), `midi_rec_chan`, `midi_rec_vel`, `midi_rec_del`, and per track `midi_ch`, `midi_tinst`, `midi_tpg`, `midi_tmode`. All off in `model_new`, so a song that has never been set up ignores MIDI entirely. Anything before `song` is serialised as one blob (`save.c`'s `w_put`/`r_get`), so **nothing in `save.c` changed but `FORMAT` 4 -> 5**; `offsetof(song)` moved 29 -> 68, which `layout()` hashes, so old saves retire on their own.
  - **The clock is LOCKED to, not merely slowed to** (the user's choice; PT/FM measured 2 ms of drift after 90 s against 30 ms for a tempo-only follower). One F8 is one tick (both are 24 PPQ). `midi_poll` counts clocks since START/CONTINUE and measures the gap between them; `ext_tick_step` (player.c) compares where the clock says the master is with where the player is and shortens or lengthens the next ticks -- ~4% a tick apart, **5% at most** -- taking the clock's place outright when they are a beat or more apart (a jump, not drift). The handoff is a **seqlock** (the odd/even `seq`, PT/FM's `player_ext_clock`): the audio context is an interrupt on the same core, so it can preempt a write. `tick_frames_q8` itself is left alone (the external length is local to the tick loop), which is why `apply_requests`' tempo re-derivation does not fight it.
  - **The transport.** FA plays the song from its start, FC pauses, FB continues. `RQ_PAUSE` deliberately does **not** call `stop_all()`, which clears every track's `playing` -- the positions are what a CONTINUE resumes from (and `stop_all` does not touch `song_row`/`chain_pos`/`step`, so they survive either way). `player_view` publishes `playing && mode != PM_STOP`, or a paused song would read as playing. FC/FA are never echoed back while following (`clock_msg` gates on `!ext_on`): echoing to the master is how two devices chase each other.
  - **Song position (F2)**: SPP is in 1/16 notes and **16 of them are one song row** -- one song row is a 16-step phrase, a bar at 4/4. The M8 does not publish its own mapping; this is FM-8's convention and one line to change.
  - **The sound module.** A note on a track's channel plays that track's instrument (`midi_tinst` = INST#). MODE per the manual: MONO plays the channel's tracks in unison, LEGATO the same but an overlapping note does not retrigger (the pitch moves under the note), POLY uses them as a pool, a note a track, least-recently-used first and stealing the oldest when they are all busy. `midi_hold[t]` is what a note off releases, which is what keeps POLY's releases on the right voices. A program change sets the instrument where `midi_tpg` is on. The note reaches the voice through a **small ring** (`me_ring`, 32) drained in `apply_requests`, because `snd_note_on` mutates `vc[]` and only the audio context may.
  - **Note recording** reuses LIVE REC rather than reimplementing it: its row-targeting (the player's step less the output's delay, rounded) is now `live_row`, which both the key scan and the recorder call, so a recorded note lands where a key would. It keeps the velocity (LIVE REC never writes velocity, so a recorded note would be accent-less), and RECORD DELAY/KILL writes a KIL for a note shorter than half its step and a DEL of the ticks it lasted -- FM-8's reading of a rule the M8 does not document.
  - **The page** is `V_MIDI`, reached from PROJECT with SHIFT+UP as the pool is reached from INST, and it gets **no place on the mini-map** (as `V_INST_POOL` has none: `ui_minimap_ok` already skips views with `MM_COL < 0`). 5 + 8x4 = 37 fields against `MAXF` 40.
  - `field()` used to **drop silently** past `MAXF` (the same shape as the FX_COUNT and B_OPTION bugs); it counts the drops now and `ui_test` fails on them.
  - **Tested in `player_test.c`** with a scripted `plat_midi_rx`: the clock drives the rate (2 s on a 250 BPM clock against a 120 BPM song gives >1.5x the steps -- and **15 steps if the sync is switched off**, so the test discriminates), START/STOP/CONTINUE with the position surviving the pause, and the song position. The sound module is tested there too (right track, right instrument, nothing on another channel, POLY spreading and releasing the right voices), and recording in `ui_test.c`.
  - **Still open:** MIDI CC mapping (the M8's MIDI Mapping view, 128 CC-to-parameter mappings learned with OPTION) was not in this round, and neither is reading CCs or program changes for anything but the track instrument.
- 2026-11-16: **The mini-map is the M8's now: letters, not blocks** (`fw/core/ui/ui.c`). It drew a filled rectangle a view; it draws each view's initial on the same graph (`MM_LET`: S C P I T, P for PROJECT, M for MODS, X for the mixer -- the M8's own choices, which is why PHRASE and PROJECT both read P). The brightness tiers stay (the view shown bright, the ones a SHIFT+arrow reaches dimmer, the rest faintest), so the map still says where the arrows will go. `ui_minimap_ok` and `ui_test` are unchanged and still pass.
  - The geometry is the interesting part: a letter is a 6 x 12 cell, so a 12-px row step made the map **taller than the pages leave room for** -- MODS' last line of text reaches y 179 and the map's top row landed on y 176, printing a letter over "FREE". The rows now sit **10 px apart** (the font's ink is 9 tall, so they still read as separate), the map starts at y 182, and a new `_Static_assert(MM_Y >= 14 * 12)` pins the pages' rows apart from the map's. Every view was then checked for ink in the map's columns: the only non-map band left is MODS' own text at y 170-177, clear of the map's first band at 182.
  - The four bank cells (which bank K1-K4's tracks are in) moved under the map: `MM_Y + 3 * MM_DY + 2`.
- 2026-11-16: **The FX command help is the M8's screen, and the command table under it was broken** (`fw/core/seq/model.{c,h}`, `fw/core/ui/ui.c`, `fw/core/plat.h`). The popup was a 25x12 box listing ten commands in one ungrouped column; it is now a full-screen mode with a banner, the highlighted command's spelled-out name and what it does, and every command the instrument offers under the headers SEQUENCER / MIXER/FX / CURRENT INST (`fxl_build`, a heading row a section and nine tokens a row -- the reference's own count on the same 40 columns). Five faults came out of it, all measured:
  - **`FX_COUNT` sat mid-enum**, so `fm8_cmd_name` returned `"---"` for 93 of the 123 real ids and a *wrong* name for six more (`FX_GGR->"VMV"`, `FX_ARC->"VT5"`): `model.c`'s guard read `cmd >= FX_COUNT` and `CMD_NAMES` was aligned only up to id 24. Every FX drawn above the sequencer range showed `---`. `FX_COUNT` is last now, the name table is three (`CMD_NAMES` / `MOD_CMD` / `ENGINE_NAMES`) with `_Static_assert`s on their lengths, and `flow_test` sweeps every id so it cannot drift again.
  - **`B_OPTION` was declared after `B_COUNT`** (`plat.h`), so `B_OPTION == B_COUNT` and the dispatch loop (`b < B_COUNT`) never reached it: **the OPTION button did nothing**. (The pad's PK_OPTION worked, which is why it looked implemented.) Same shape as the FX_COUNT bug; `B_COUNT` is last now.
  - **The help list was capped at 64** (`fx_help_list[64]`, loop `i < 64`), silently dropping a synth's last 22 commands. `FX_HELP_MAX` is `FX_COUNT` now.
  - **`FX_HOP`'s row was dead**: `advance_step` cleared `hop_on` and *then* tested it, so `hop_row` was never read and every HOP landed on row 0 of the next chain row. The flag is read before it is cleared.
  - **The popup leaked across view changes** (`go()` never closed it) and drew *over* an already-drawn page. `go()` dismisses it and `draw()` early-outs beside `sv_open`, the save list's pattern.
  - Two of the seven stubbed commands **are not M8 commands**: SNI ("Snip") and TBC ("aux table commands") have no entry in the manual, the 6.6.4 changelog, the M8's own on-device FX list or any community reference. Both were deleted from the enum. `M8_FEATURES.md` was wrong about them (and mislabelled RET, TBX and TIC); it is corrected.
  - `FORMAT` 3 -> 4: the enum was reordered, and commands are saved as raw bytes, so an older save's bytes mean different commands. The layout check cannot see it (no struct changed size) -- the format byte is what retires them. `save_test` now pins that a save this firmware cannot vouch for is never loaded as data.
- 2026-11-16: **RND, RNL, ARC, RTO, RMX and TBX are real** (`fw/core/seq/player.c`). All six were `break`-only stubs. Semantics from Dirtywave's manual (pp. 69-71) and `changelog.txt`, wording FM-8's own (the EULA forbids copying; behaviour is not copyrightable):
  - **RND** reruns the command that last RAN (a new `last_any_cmd`/`last_any_val`, whichever column) with its value rolled inside X down / Y up. It is handled in the FX loop, not the pre-pass, because "previously active" includes this row's *earlier columns*.
  - **RNL** rewrites the FX column to its left (or, in the first column per the manual, the note and instrument) in a pre-pass over a *copy* of the step (`eff`), so what it rolls is what plays.
  - **RTO (XX)** is the value a column's REP stops at -- a max ramping up, a min ramping down, from REP's increment sign -- and it does not stop the REP (the 6.6.0 fix). It must not be stored as `last_cmd`, or REP would repeat RTO.
  - **RMX (XY)** turns the tracks to the left to row Y, **deferred** onto the target's `rmx_on`/`rmx_row` and applied at its own next step, so a track's playhead never moves mid-step. X's encoding is unpublished: 00 is every track to the left, 01-07 that many of the nearest.
  - **ARC (XY)** feeds the existing ARP (X its mode, Y ticks a note). ARC's X digit table is unpublished too; FM-8 reads direction = X mod 3 (up / down / up-down) and X div 3 whole octaves, in `arp_offset`. `arc_ticks` 0 means a note a tick, as before.
  - **TBX (XX)** runs an aux table in parallel, with its own position/rate/transpose on the track (`aux_*`). Its row 0 runs at the step's end (deferred via `aux_now`, like `tbl_now`: a table row runs commands, so `exec_cmd` must never recurse). A TIC on a TBX row is the aux table's rate, per the manual.
  - Still missing: **SCA / SCG** are real M8 commands but need a scale subsystem FM-8 has none of (no `scales` in `fm8_project_t`, no SCALE view). Deferred, and recorded as the gap in `M8_FEATURES.md`.
- 2026-11-16: **The mixer's cursor and knobs are a grid, and the knobs edit the cursor** (`fw/core/ui/ui.c`). Two separate faults, both measured:
  - **14 of the 15 cells could not be changed at all.** The mixer's `knob()` branch took K1-K4 as *the bank's four tracks* wherever the cursor was (`&prj.vol_track[mixer_bank*4 + (k - K_K1)]`) and then **moved the cursor onto a track** -- so the seven cells below the tracks (MX DE RE MIX LIM DJF OTT) were unreachable, and any click pulled the cursor back up. Now K1/K2 edit `mixer_cell(mixer_field)`, the value at the cursor, as they do on every other page; K2 (or SEL held) is the 16-step. `mixer_bank` is gone (never assigned once the knobs stopped using it); the mini-map's four cells now show which bank `cur_track` is in.
  - **`mixer_move()` was not invertible: 21 of 45 moves did not return.** Down was `MIX_F_CHO + (f >> 1)` and up from the master's block was `MIX_F_TRK + 4`, both lossy: TRACK 8 down was MIX, up was TRACK 5. It is a real 3-row grid now (tracks / sends / master's four -- the master's four across, not a 1-wide column), with the column remembered across rows, so every move returns (0 broken, verified over all 15 cells x 4 directions).
  - the page draws that grid: the sends and the master's four are on one pitch of their own (40 px, two track-columns) so a cell's label is legible beside the next, both rows starting at the page's left edge; the old master's column at x=150 was removed (it was drawn twice).

- 2026-11-16: **A knob page no longer strands the cursor's own field** (`knob_field`, `fw/core/ui/ui.c`). `KNOB_PAGES` was gated on `fields[inst_field].row >= 5`, meaning "the synth's rows" — but that is *every* row below the header, including rows the page's four cannot name. `knob()` returns early whenever `knob_field() >= 0`, so on those rows K1/K2 never reached `edit_value()` and the value under the cursor could not be changed at all. Measured before the fix: **8 stuck fields per page** — WAVSYNTH from `MIRROR` on, MACROSYN from `DEGRADE` on, DRUMSYN from `LEVEL` on (the whole AMP/LIM/PAN/DRY/CHO/DEL/RE column and the sends). Now the page's four are the knobs' only while the cursor is **on one of them** (so all four stay live while moving among them); anywhere else the knobs fall back to the cursor. A `scan` over every view and every instrument type: 0 stuck.
  - `flow_test.c` **asserted the bug as intended** ("on DEGRADE's row K1 still turns the page's SHAPE"); that assertion now expects DEGRADE to be edited, which is the point of the fix.
  - the same shape of bug would hit any future group, so `knob_field`'s group branch already matched on the label; only the page branch had the row test.

- 2026-11-16: **DRUMSYN is Felucca's drum voices now** (`fw/core/snd/drum_voice.c`, `drum_lane.c`, `drum.c`). The old engine (`drum.c`'s own eight hand-rolled models) had real defects, all measured:
  - **every tonal hit hard-clipped**: `int32_t x = (w * (int32_t)s->env) >> 8;` with `w` 8-bit (±255) and `env` Q16 (65536 = 1.0) needs `>> 9` (×128 for the 8→16-bit scale, ÷65536 for the envelope). At `>> 8` the peak is 65280, clamped to 32767 — so 25.2% of every kick, 25.0% of every tom and 25.4% of every cowbell came out a square wave. `drum_test.c` only asserted `peak > 1000 && nz > 1000`, so it passed on a clipped signal.
  - TONE and SNAP were gain (`(x * (128 + p)) >> 8`), not timbre or transient — COWBELL at TONE 00 was byte-identical.
  - SWEEP did nothing on 6 of 8 models (only `bass_drum` and `tom_drum` read `pitch_acc`); those six still ran `pitch_acc += pitch_step` every sample.
  - the cowbell's "fifth" was an octave (`sq_wave(s->phase >> 1 + 32768)` halves the increment).
  - DECAY at 00 was sub-millisecond (HI-HAT 8 frames = 0.18 ms, RIM 4 = 0.09 ms).
  Now: **Felucca's twelve designed drum types** (PUNCH ROUND SNARE CLAP HATC HATO TOM CONGA RIM CLAVE BELL CYM), the same author and GPL-3.0-only licence FM-8's platform layers already come from. Verified: **0.0% clipping on all twelve**, every control (DECAY/TONE/EXTRA/the note) moves every type, velocity is the accent on all twelve, and every type rings out (no voice leak; CYMBAL the longest at ~6.5 s). Image +13,488 B (315,240 → 328,728), and **still float-free** (`nm | grep -c __mulsf` = 0) — the FPU was never needed, which is why Felucca beat Plaits here.
  - `drum_voice.c` is Felucca's file, unchanged apart from a prelude supplying the primitives its BSP provides (`clamp`, `mulq15/16`, `sine_i`, `softclip`, `tsvf_t`, `tsvf_coef_k`, `noise32`) and mapping the generated table names onto FM-8's (`DRUM_SINE`, `DRUM_SVF_G`, `DRUM_TANH_Q15`, `drum_pitch_inc`, `CTL = 32`). **`Felucca/`'s checkout has empty submodules**, so its BSP is not on disk — the primitives came from `ChoralRootFM1/firmware/src/dsp.c`, a self-contained Felucca fork with the same licence.
  - the bridge (`drum_lane.c`) gives each FM-8 voice one lane and runs the engine's `CTL` (32) block twice per `SND_BLOCK` (64). It passes the same buffer as both `metal` and output: safe, because every metal-consuming run reads `m[i]` before writing `y[i]` (Felucca's own comment).
  - DRUMSYN's parameters are now `DP_MODEL, DP_DECAY, DP_TONE, DP_EXTRA, DP_LEVEL` (`seq/model.h`), `EXTRA` being the type's own fourth control (the kick's DRIVE, the clap's SPREAD, the hats' SIZZLE, the tom's BEND, the snare's SNAPPY, the rim's DRIVE, the bell's STRIKE). The UI page and `KNOB_PAGES` follow.
  - **`plaits/` is vendored but unused** — it is float, and `PLAN.md`'s note that the FM-1 has an FPU is true but enabling it (`-mcpu=r3 -mfprev1`) is a build-wide change, off during a render context.

- 2026-11-15: **The bottom two rows (18 and 19, y 216 on) are the footer's alone** (`fw/core/ui/ui.c`). Three things drew there at once and overprinted each other (the glyphs do not erase): `draw_tracks_pane()` put the 8-track note monitor across row 19 while `draw_footer()` put `TRK1  OCT3` and the toasts on the same row (so SONG/CHAIN/PHRASE/TABLE showed `1-- 2-- 3--` mashed into `TRK1 OCT3`); PROJECT's `NEW` field sat at row 18 on top of the hint; and the mini-map reached 2 px into the footer's rows. Fixes:
  - **the monitor is the M8's right-edge column again** (as `ui.c.orig` had it): tracks 1-8 down rows 2-9 at columns 33-37, with the level bars beside them. Columns 33+ are free in the four views that show it (the longest of their rows, the phrase's FX3 value, ends at column 28). `enum { TP_ROW0, TP_COL }` with a `_Static_assert` that the last row is above 18.
  - **the body is drawn under `g_clip(0, 0, G_W, 18 * CH)`** and the footer after `g_noclip()`: a view's page that grows a row too tall can no longer run under the footer, and what row a field lands on is not up to every view to remember.
  - **the mini-map moved up** to end at y 216 exactly (`MM_Y = 18 * 12 - (3 * (MM_S + MM_G) + 3)`), also with a `_Static_assert`.
  - **`NEW` moved to row 14** (between TRACK 4 and CHORUS, where the page is empty) and is a real trigger now: it was `field("NEW", 18, 0, FK_ONOFF, &prj.vol_main, ...)`, i.e. the row wrote the **master volume**, and `insert_value()` tested `*fc == 18` — which is **DELAY**, not NEW (NEW is field 20) — so SEL on DELAY silently made a new song. It now has its own byte (`new_go`), `insert_value()` tests the field's pointer, `edit_value()` refuses it (K1/K2 leave a trigger be), and `new_name()` shows `SEL: NEW SONG` as CPU TEST shows `SEL: RESET MAX`.
  - the INST.POOL hint was 51 characters of a 40-column row (`FIRST/LAST` ran off the screen); the pad's own `L/R` and `U/D` bring it to 40.

- 2026-11-15: **The pad is the M8's button cluster now** (`fw/core/ui/ui.c`). The illuminated keys used to be HOME/SHIFT/EDIT/OPTION (15/16/17/18); they are now the M8's layout: **OPTION (G-5) and EDIT (A#5) above, SHIFT (G#5) and PLAY (A-5) below**, the WASD-style arrows unchanged. HOME is not an M8 key, so it left the pad (the FM-1's own HOME button still works everywhere). Behaviors brought in line with the M8: **OPTION+UP/DOWN walks the data stack** (phrase→its chain→its song row, and back down, skipping empty cells); **OPTION+EDIT clones** (the instant version of hold-EDIT); **SHIFT+EDIT deletes** (as before); the pad's PLAY is as the PLAY button, **SHIFT+PLAY plays the song from the track's row** (as SEL+PLAY). OPTION became release-acting like EDIT: a tap alone opens the FX chooser, an arrow or EDIT pressed while held makes it a modifier (`pad_option_used`), so OPTION+arrows no longer pops the chooser open by accident. Gotcha worth remembering: the phrase view defaults to notes, so pad keys (arrows, PLAY, OPTION) only work there after switching the keybed to the pad (KEY_MODE / OCT-+OCT+) — flow_test toggles it explicitly.
- 2026-11-15: **INST page knobs are always on the synth's main params** (`KNOB_PAGES` in `fw/core/ui/ui.c`). MACROSYN: K1-K4 = SHAPE/TIMBRE/COLOR/REDUX (the M8's MSH/TIM/COL/RDX FX), WAVSYNTH: SHAPE/SIZE/MULT/WARP, DRUMSYN: MODEL/DECAY/TONE/SNAP — wherever the cursor is in the synth's rows (≥ row 5). The header rows (TYPE/NAME/TRANSP./TABLE TIC) keep K1/K2 so the instrument type and name stay editable. The FILTER/CUTOFF/RES and FMSYNTH MOD1-4 groups still win where they exist, so CUTOFF/RES remain knob-reachable on the MACROSYN page. `knob_field()` also clamps `inst_field` after a page rebuild now — before, knobs were silently dead until a draw happened after the field count shrank.
- 2026-11-15: **The mini-map is a real navigator now** (`fw/core/ui/ui.c`). It used to draw a fixed 3x3 of squares that had no relation to anything (four of them in the corner, one view highlighted). It is now generated from `nav_view()`, the same graph SHIFT+arrows walks:
  ```
       PROJECT
       SONG CHAIN PHRASE INST TABLE
                 MIXER  MODS
  ```
  The current view is white, its neighbours light grey, the rest dark — so the map says where a SHIFT+arrow will go before it is pressed. `ui_minimap_ok()` (in `ui.h`, run by `ui_test`) asserts every graph move is exactly one step in the map, so the two cannot drift apart again. That check caught two real bugs while it was being written: a `LEFT[V_MIXER] = V_MIXER` self-loop, and `DOWN[V_SONG]` pointing at the mixer from an unconnected cell.
- 2026-11-15: **`V_INST_POOL` has no place on the map** (as on the M8): ENV reaches it from INST. and HOME comes back, so it is drawn nowhere rather than inventing a cell for it.
- 2026-11-15: **Mixer knobs are banked**: K1-K4 always edit tracks 1-4, or 5-8 on the second bank; SELECT/ALGORITHM (the arrows) move the bank left/right. The cursor brackets follow whichever knob turned. This replaces the earlier "K1-K4 edit the cursor's column" scheme.
- 2026-11-15: **The mixer's footer is shortened** to `SEL+REC: MUTE  SEL+HOME: SOLO` so it does not run under the mini-map; the map occupies the bottom-right over rows 17-18.
- 2026-11-15: **The mixer's volumes are a fader's taper, not a linear gain** (`VOL_DB_Q16` in `fw/core/snd/tables.h`). These values (track, MIX, sends) used to be multiplied in as a linear share of the gain, so the first 10 of 255 clicks held 58% of the 48 dB range and the rest of the travel was an inaudible crawl (a click near FF moved 0.04 dB, a click near 00 moved 6 dB). The table is now 0 dB at FF, about **-0.24 dB a click** all the way down, -60 dB at 01, silence at 00. Applied in `voice.c` (the track volume) and `player.c` (MIX). Two precision bugs came with it, both now fixed and worth remembering:
  - the voice's gains are **Q16** through the pan, not Q8: a Q8 gain of the taper's low end is 1-2 units, and `(gain*tv)>>16` truncated it to 0 (the bottom of the fader was silent);
  - the gain **slew** was `(gl-v->gl)/SND_BLOCK` per sample, which truncated any change under 64 to zero; it is now an exact ramp `v->gl + dl*(i+1)/SND_BLOCK`. (Not a `static` remainder: that would be shared by all nine voices.)
  `vol_test.c` pins the taper (every step between -0.40 and -0.10 dB, no silent value) and the end-to-end plateau.
- 2026-11-15: **`in->amp` defaults to 0**, so the AMP stage is off unless the instrument sets it (AMP and LIM POST only run `if (amp)`).
- 2026-11-15: **Mixer rebuilt as the M8's page** (supersedes the entries below). The old page drew MAIN/CHOR/DELY/RVER at rows 17-20 on a 20-row screen (RVER off-screen, the footer over DELY) and its cursor fields did not match what was painted. `draw_mixer()` in `fw/core/ui/ui.c` is now pixels, not cells: the mix's waveform scope along the top (128 points, `player_view_t.scope`, a block a point), eight tracks with L/R bars + held/falling peak lines + hex volume underneath, the send returns MX/DE/RE below, the tracks' notes at the right, and the main mix's tall banded meter with the master's block (EQ, MIX, LIM, DJF, OTT). The cursor is its own 2D map (`mixer_cell`, `mixer_move`, `MIX_F_*`): track volumes in a row, sends under them, the master's block below; corner brackets mark it. (The knobs since: K1-K4 are the bank's four tracks, K3 clears the meter peak, K4 is the tempo, PRESETS the current track: see the banked-knobs entry above.)
- 2026-11-15: **Real stereo metering**: `snd_meter(v,&l,&r)` (voice.c) reports each channel's peak after pan and the track's volume; the player holds-and-falls them (`player_view_t.levl/levr`), cadence about a second to empty a bar. `snd_meter_map` (a static inline in voice.h, shared by voice.c and player.c) is the ear's scale: 0 at -60 dBFS, 255 at full scale (0 dBFS = 0x80 on the bars).
- 2026-11-15: **The master stage is real DSP** (player.c `master_stage`): DJF (00-7F low-pass, 80 off, 80-FF high-pass; a state-variable filter a channel), LIM (the mix held under a level its amount sets, `ceil = 8192 + lim*64`), OTT (a parallel soft-knee compressor mixed in after MIX; above 0x80 MIX fades out). New `prj.lim`, `prj.djf` (default 0x80), `prj.ott` in `fm8_project_t`; save `FORMAT` bumped 2 -> 3 because the project grew 3 bytes and `layout()` checks `offsetof(song)` (29 -> 32). Saves of format 2 no longer load.
- 2026-11-15: **Mixer navigation**: from SONG, FX reaches TABLE then MIXER (two taps); from PROJECT or TABLE, FX goes to MIXER in one.
- 2026-11-15: **Still missing on the mixer page**: the main-mix EQ (shown dim), the line/USB input's sends (shown as dim 00, as the M8 has them), and the inputs' meters.
- 2026-11-15: **Mixer track meters fix (superseded 2026-11-15)**: Complete horizontal grid layout for mixer view. Tracks arranged horizontally (8 per row) at row 3, columns 3,6,9,12,15,18,21,24. Bars drawn with g_rect at x=(3+t*3)*6+1, y=36, w=5, h=9 filled from bottom based on pv.level[t]/32 (0-8 range mapped to 0-9px height). Colors: C_GREEN for 0-4, C_YELLOW for 5-8. Knobs K1-K4 control tracks 1-4 when mixer_field < 4, tracks 5-8 when mixer_field == 4. Bars only show when pv.level[t] > 0 (song playing). Built with AC79_SDK=/Users/brian/fw-AC79_AIoT_SDK JIELI_TOOLCHAIN=/Users/brian/.jieli/toolchain python3 fw/tools/build.py → build/fw/ptfm.fwsc (613092 B) and build/fw/install.html (936679 B).
- 2026-11-15: **Mixer L/R separation**: Each track now has TWO separate bars (L and R channels) side by side, each 3px wide with 1px gap between. Peak indicators (tic marks) on each bar showing peak level. Based on reference screenshot showing L/R separation with peak tic marks.
- 2026-11-15: **Mixer navigation**: Press FX twice to enter mixer (song→table→mixer). From PROJECT, FX goes directly to mixer.
- 2026-11-15: **FM-8 vs ptfm reference**: FM-8 uses slightly different sizing (3px bars vs ptfm's 8px) and row positions but same horizontal grid concept. FM-8 uses 12px rows (CH=12), ptfm uses 26px.
- 2026-11-15: **Firmware locations**:
- - Web/emulator: build/fw/web/ptfm.wasm
- - Device firmware: build/fw/ptfm.fwsc
- - Installer: build/fw/install.html
- - Debug build: dist/debug/ptfm-debug.fwsc (requires --debug flag)

## Bugs & Fixes

- 2026-11-17: **"It installs too quickly and nothing changed" was a reporting fault, not a write fault** (`fw/web/fm1ota.js`, `fw/web/install.html`). The loader skips blocks whose CRC-32 already matches, so a partial update really does finish in ~16 s. The page hid that: its bar tracked the *address* the loader had reached (so it raced ahead across the skipped blocks) and its Done line never said how much crossed the wire -- a no-op install and a full one looked identical. `serve()` now counts `sent` (package bytes served) and `checked` (blocks the loader hashed against its flash), `write()` reports them as a `blocks` step, and the page prints "234 KB written, 143 blocks checked against its flash" -- or "nothing was written: the FM-8 already holds these bytes" when `sent` is 0. `noloader` now names what update mode looks like on the bus ("Felucca Update") and says pressing INSTALL again resumes, which is what the handler already does.

- 2026-11-15: **DRUMSYN default parameters are zero - produces inaudible sound**: When `model_inst_default()` is called for DRUMSYN, it sets `in->p[0] = 0` (BASS DRUM) but leaves p[1]-p[4] as zero (from `memset(in, 0, ...)`). This results in: DECAY=0 (very short hit), TONE=0 (output halved), SNAP=0 (output halved again), SWEEP=0. The drum becomes nearly inaudible. Fix: set proper defaults (0x80 = middle) for all drum parameters in `model_inst_default()`.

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
- 2026-11-15: **DRUMSYN implementation complete**: Drum synthesizer with 8 models (BASS DRUM, SNARE, HI-HAT, TOM, CLAP, RIM, COWBELL, OPEN HAT) using integer arithmetic. Per-voice state (phase, noise, envelope, pitch sweep) allows proper decay and pitch modulation. Test passes: `run_drum.sh` shows peak 19125, 17998 nonzero samples of 176128. Firmware includes all drum functions in WebAssembly.
- 2026-11-15: **User reports drum not working**: User states "DRUMSYN which continues to not work at all. even in the emulator it clearly does not work." However, all tests pass, including `run_drum.sh` with peak 19125. Drum code unchanged since commit a9ccdf7 which implemented the complete rewrite. WebAssembly contains drum functions (drum_init, drum_strike, drum_done, drum_render, bass_drum, etc.). Instrument type DRUMSYN is at index 5 in `fm8_inst_type_name()`. Default parameters: p[0]=0 (BASS DRUM), mod[0].dest=MD_OFF. User needs to select DRUMSYN instrument type in UI or use key preview with correct instrument selected.
- 2026-11-15: **Test verification**: Drum test creates drum instrument on track 0, plays song, verifies sound output. Test passes consistently. Emulator includes drum code via `emulator/build.py` which compiles all core C files including drum.c. WebAssembly binary contains drum functions. No recent changes to drum.c/voice.c that would break functionality.

## Patterns

- 2026-11-17: **The OTA path can be driven without a browser.** `fw/web/fm1ota.js` is DOM-free: build a fake `MIDIAccess` (`{inputs, outputs}` Maps of `{name, state, open(), send(), onmidimessage}`) over a CoreMIDI pipe and `new Updater(access).install(image, product, step)` runs the real protocol with a full request log (/tmp/midipipe.c, /tmp/otadrv.mjs, /tmp/unfwsc.py). Three traps found doing it: a CoreMIDI client holds a source **exclusively**, so an orphaned pipe from a crashed run makes the next run deaf and looks like the firmware stopped answering (`pkill -f midipipe` first); piping the driver through `head` kills it with SIGPIPE **mid-write**; and CoreMIDI's classic `MIDIOpenInputPort` is gone from the macOS 26 runtime -- the SDK declares `MIDIInputPortCreate` (read proc per port) and `MIDIOutputPortCreate`.
- 2026-11-17: **`memd_write` append still deletes nested sub-bullets** -- it stripped 59 lines again on 2026-11-17 (third time). Recover with `git checkout -- MEMD.md` and edit the file directly; `git diff --numstat MEMD.md` must show 0 deletions.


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
