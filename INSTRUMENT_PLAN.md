# Instruments: plan

State at 2026-11-17, `main` at `cb986c9`. Not started. Line numbers are against `cb986c9`; `fw/core/ui/ui.c` has
other uncommitted work in the tree, so they will drift — go by the function names.

The goal: the M8's instrument model as the M8 has it. A song's 128 instruments, any of which any track can play;
the phrase's I column choosing one per step; an instrument page that edits one chosen instrument and only changes
which on purpose; and an instrument pool that lists them and hands one to the phrase or the instrument page.

## What the M8 does (operation manual v20260421, pp. 4, 14-17, 22-23, 29)

- **Instruments are the song's, not a track's.** "Each track can play one single note at a time using any one of
  up to 128 instruments in the song." Two tracks may play one instrument. The mixer applies an instrument's volume
  settings to the outputs of whichever track triggered it.
- **The step is the unit of assignment.** The phrase's "I" column is the instrument number for that row; a phrase
  can change instrument every row. There is no per-phrase or per-track instrument. (The only track-wide references
  are MIDI input's `INST#` and the trig envelope's `SRC 80-87`.)
- **An empty I is not "the one above, again".** "Leaving it empty ('--') allow notes to be changed without the
  instrument retriggering."
- **What a new I cell gets:** EDIT on an empty cell inserts "the last edited or deleted value". EDIT EDIT gives a
  new unused instrument; SHIFT+OPTION then EDIT clones the cell's instrument to a new number. From the pool,
  SHIFT+LEFT goes to the phrase and sets that default to the highlighted instrument.
- **Instrument view (and MODS):** OPTION+LEFT/RIGHT previous/next instrument, OPTION+UP/DOWN +/-16. Changing it
  changes what is edited, never the phrase.
- **Instrument pool:** every slot (name, plus per-instrument mixer columns); reached with SHIFT+UP from MODS, from
  PROJECT, or EDIT+DOWN on instrument `00` in the phrase. Arrows move a cursor; OPTION+L/R first/last page,
  OPTION+U/D +/-8. SHIFT+RIGHT opens the highlighted one in the instrument view, SHIFT+LEFT goes to the phrase
  with it as the default. EDIT on an empty slot loads; copy/paste; EDIT+UP/DOWN on the name reorders; EDIT+OPTION
  on the name clears; PLAY previews while stopped.

## What F8 Tracker already has (keep)

- Model: `FM8_INSTS` 128 (`fw/core/seq/model.h:21`), `fm8_step_t.inst` per step (`model.h:32`).
- Player: a row's I sets the track's instrument and it stays (`fw/core/seq/player.c:464`), so per-step switching
  already plays.
- Phrase editing of I: K1/EDIT (`edit_value`, `ui.c:1298`), SEL SEL a new instrument (`insert_new`,
  `ui.c:1410`), keys fill I from the rows above (`key`, `ui.c:2155`).

## What is broken

1. **Unmapped knobs fall through.** On INST./MODS, `knob()` (`ui.c:2291`) offers K1-K4 to `knob_field()`; when it
   returns -1 they go to the general switch: K3 -> `move_item` -> `inst_follow = 0; inst_num += 1` (`ui.c:1539`),
   K4 -> tempo. That is the case on TYPE, NAME, TRANSP., MIRROR, the AMP/PAN/send rows, and the FILTER group's
   empty fourth slot (`KNOB_GROUPS`, `ui.c:1010`). Turn a "parameter" knob, the instrument changes.
2. **Two selectors that disagree.** `cur_inst()` (`ui.c:244`) is `inst_at_cursor()` while `inst_follow`, else
   `inst_num`. `inst_at_cursor()` reads `cur_track`'s phrase, and PRESETS steps `cur_track` (`ui.c:2311`), so
   PRESETS looks like it steps INST. 01, 02 ... until K3 clears `inst_follow`, after which it does nothing visible.
3. **The footer contradicts itself.** It says `K3: NEXT INSTRUMENT` (`draw_footer`, `ui.c:1165`), but on any
   knob-mapped field the line is replaced by the knob labels and K3 edits a parameter.
4. **The pool cannot pick.** `draw_inst_pool` (`ui.c:916`) always draws `inst_num` on the top line (no cursor,
   only scrolling); SELECT/K1 do nothing (no fields); leaving with ENV runs `go(V_INST)` (`ui.c:1553`), which sets
   `inst_follow = 1; inst_num = inst_at_cursor()` and throws the pick away.
5. **Viewing changes the default.** `go(V_INST)` writes `last_inst = inst_num` (`ui.c:1556`). On the M8 the
   default inserted instrument changes only by editing/clearing an I cell or the pool's SHIFT+LEFT.
6. **An empty I retriggers.** Every note goes through `trigger()` (`player.c:299`): `snd_note_on` and the
   instrument's table restart, whether or not the row names an instrument. The M8 does not retrigger there.

## Decisions

- **PRESETS on INST., MODS and the pool steps the instrument** (the M8's OPTION+LEFT/RIGHT), never the track, and
  the footer says so (decided 2026-11-17). Elsewhere PRESETS stays the track.
- **K3/K4 never change the instrument or the tempo on INST./MODS.** An unmapped knob does nothing.
- **The pool stays where F8 Tracker has it** (ENV from INST.), plus a way in from PROJECT; it does not move above MODS
  on the mini-map (that would reshape the map and `ui_minimap_ok`).
- **`track_inst()` stays as a safety net, behind `last_inst`.** It is an F8 Tracker addition (`ui.c:225`), not the
  M8's: a note on a phrase with no I uses `last_inst` first; only if that instrument is playing on another track
  does it fall back to the track's own or a free one, so a new track never retypes another track's sound.
- **A drum kit is a bank of instruments, not one instrument** (decided 2026-11-17). One DRUMSYN instrument per
  drum, in an aligned bank of 16 (`x0`-`xF`); the keys play the bank. This supersedes `PLAN.md`'s DRUMSYN "KIT
  mode" (a model a key, one instrument). Why:
  - It is the M8's model: per-step instrument switching already exists; a kit is a numbering convention.
  - Each drum keeps a whole instrument: its own mods, table, filter, sends, name. A one-instrument kit shares them.
  - It fits: `inst.p` is 32 bytes; 12 drums x 4-5 settings is ~60 (which is why `PLAN.md` cut it to 8 x 4).
  - Neither is polyphonic: a track plays one note at a time either way, so a kick and a hat on one row need two
    tracks in both designs. The kit is about entry speed on one track, not voices.
- **Kits are made on request, not automatically.** `MAKE KIT` fills a bank; setting TYPE to DRUMSYN creates
  nothing else (twelve instruments appearing unasked would spend slots and scramble the user's numbering).
- **The keys follow the phrase cursor's column.** N: notes (unchanged). I: the 16 instruments of a bank. V and FX
  values: the hex digits 0-F. FX commands: not mapped — there are more commands than keys, which ones exist
  depends on the instrument type (`fm8_cmd_for`), and the keys carry no labels; the help (OPTION) is that chooser.
- **Exactly 16 keys are free in pad mode** (`pad_of`, `ui.c:1600`): the pad owns 7, 9-12, 15-18; KEY_MODE (25) and
  KEY_REST (26) are fixed; that leaves 0-6, 8, 13, 14, 19-24. They are split around the pad, so the order is
  learnable but not obvious: they are lit and the footer names them while they mean something other than notes.
  With the pad off, keys 0-15 in a run.

## Steps

**Progress (2026-11-17): steps 1-3 committed (`861d38b`); steps 5 and 6 built after it** (`run_flow.sh`,
`run_ui.sh` and `fw/build.sh` pass). Step 4 dropped: the M8 changes instrument on its instrument view only with
OPTION + LEFT/RIGHT (manual p. 17), which F8 Tracker now has beside PRESETS; an editable INST. field above TYPE would be
one more place the cursor lands where K1 changes the instrument — the confusion steps 1-3 removed.

Steps 5-6 as built:
- The pool: a cursor (`inst_num`) and a page that follows it; a row is number, NAME, TYPE (`--` empty) and the
  tracks whose phrases name it (`model_inst_tracks`, one pass over the song). SELECT / UP-DOWN one, ALG / LEFT-RIGHT
  a page of 16, OPTION + UP/DOWN 8, OPTION + LEFT/RIGHT first/last, PRESETS 1 (SEL held 16). SEL (and the pad's
  EDIT tap) or ENV: INST. on it; SHIFT + RIGHT: INST.; the EDIT button or SHIFT + LEFT: the phrase, the pick the
  default for new notes (`INST 09 FOR NEW NOTES`). A key plays the highlighted instrument (an empty one: silent).
- INST. and MODS: OPTION + LEFT/RIGHT step the instrument as PRESETS does, OPTION + UP/DOWN 16; the footer says
  `PRESETS/OPT+L/R: INST`.
- A default chosen on purpose (an I cell edited, SEL SEL's new instrument, the pool's pick: `inst_picked`) is what
  new notes on a phrase naming none take, whichever track plays it — the M8's "last edited". Without one, F8 Tracker's
  track logic stands (the track's own; else the last, if no other track plays it; else a free one).
- The phrase: on the I column the footer names the cell's instrument (`INST 05 WAVSYNTH  NAME`; `--`: "the
  instrument playing goes on"); EDIT held + DOWN on an I of `00` opens the pool there.
- Not done from step 5: the pool's clone / clear / mixer columns / reorder (listed there as later).
- Also: K1 / K2 / EDIT + L/R in the pool set the highlighted instrument's TYPE (`inst_retype`, shared with
  INST.'s TYPE field); PROJECT names the firmware (`F8 Tracker 0.1 DEV`, `BUILD <code>`).

Steps 8-10 as built (2026-11-17, after `cca87bd`):
- `key16(n)` counts the keys neither the pad nor KEY_MODE / KEY_REST own, so the map follows the pad's. With the
  pad on (its nine keys since `7a9487d`) they are 0-6, 8, 13, 14, 19-24.
- The I column: a key writes `bank + digit` (the bank the cell's high digit, or `last_inst`'s), fills an empty
  note with `last_note`, makes it the default, plays it (an empty slot: written, said, not made), cursor down;
  LIVE REC as notes. Other note keys write nothing there (the pad off: keys 16 on). LEDs: the bank's sixteen,
  the cell's own brightest, empty slots faint. Footer: `KEYS 30-3F  35 DRUMSYN SNARE`.
- MAKE KIT: a `KIT  SEL: MAKE` row on DRUMSYN's page (row 11, under LEVEL). `model_free_bank()` (all sixteen
  empty and named by no phrase); `x0`-`xB` the twelve models, named; `xC`-`xF` left free; the bank the default;
  toast `KIT MADE AT 10-1B`.
- Not done: the footer's `KEYS:` note for V/FX (step 11, hex entry), a `player_test.c` case for a kit played on
  one track, and step 12 (kits in the library).

Steps 1-3 as built differ from the text below in these ways:
- `cur_inst()` was not split into two functions: it returns `inst_num` on INST./MODS/pool and the cursor's
  instrument elsewhere, which gives every caller the right one without touching them.
- `go()` still writes `last_inst`, but only when the phrase names no instrument yet (`flow_test`'s "ENV first"
  depends on it: the free instrument ENV shows on a new track's empty phrase is the one its notes then take).
  Looking at an instrument a phrase already names no longer changes the default.
- TABLE: entered from an instrument page it shows that instrument's table, and INST. entered from TABLE shows the
  table's instrument (00-7F); the FX columns and their help in TABLE take the table's instrument's commands
  (`cmd_inst`), not the phrase cursor's.
- PRESETS with SEL held steps 16 (the M8's OPTION + UP/DOWN).
Tests: the block "Which instrument INST. edits" in `fw/tests/flow_test.c`; `ui_inst()` added to `ui.h` for it.

### 1. One edited instrument (fixes 2, 4's last part, 5)

- Remove `inst_follow`. `inst_num` is *the* instrument INST., MODS and the pool edit.
- `go(V_INST | V_MODS | V_INST_POOL)` sets `inst_num = inst_at_cursor()` only when arriving from SONG, CHAIN or
  PHRASE; from the pool, MODS, INST. or TABLE it keeps `inst_num`. The "another one: from TYPE" cursor reset stays.
- Split `cur_inst()` into:
  - `inst_edited()` = `inst_num`: `build_fields`, the header (`ui.c:692`), `fm_grid_col`, `knob_field`,
    `mod_dest_name_cur`, the INST. hints (`ui.c:1091-1113`), the instrument library's save/load (`il_inst`,
    `ui.c:1976`), key preview on INST./MODS/pool (`ui.c:2135, 2171`).
  - `inst_at_cursor()`: the phrase/table side — the command list `edit_value` and the FX help use
    (`ui.c:1254, 1719`), `cur_table()`'s default, key preview on the other views.
- `go()` no longer writes `last_inst`.

### 2. No fall-through on INST./MODS (fixes 1)

- In `knob()`, on V_INST/V_MODS, after `knob_field()` returns -1: K1/K2 edit the cursor's field (as now, via
  `edit_value`); K3 and K4 return without doing anything.
- Delete the V_INST/V_MODS case from `move_item`.

### 3. PRESETS steps the instrument, and says so (fixes 3)

- `knob()`: on V_INST, V_MODS and V_INST_POOL, `K_PRESETS` steps `inst_num` +/-1 within 00-7F (in the pool it
  moves the cursor, which is `inst_num`), resets the field cursor as `go()` does for "another one", and redraws.
- `draw_footer()`:
  - Row 19 on those three views: `PRESETS:INST 05 WAVSYNTH` (label grey, number and type white; `EMPTY` for
    `IT_NONE`), `OCT n` and the unsaved `*` kept to its right. Other views keep `TRK n`.
  - Row 18 when no knob is mapped: `PRESETS: INSTRUMENT  REC: DEFAULT` (INST.), `PRESETS: INSTRUMENT` (MODS),
    replacing the K3 text. The knob labels keep the whole row when they are shown.
  - A PRESETS turn onto an empty slot toasts `INST 06 - EMPTY` (K1 on TYPE picks one).

### 4. An editable INST. field (the M8's header number)

- First field of `inst_fields` and `mods_fields`: `INST.` (FK_HEX, 00-7F) over a byte shadow of `inst_num`;
  editing it sets `inst_num` and rebuilds. Type and name beside it. K1 / EDIT+arrows browse; it never touches the
  phrase. PRESETS and this field are one value, so they cannot disagree.

### 5. A working pool (fixes 4)

- A cursor (`inst_num`) and a separate scroll (`pool_scroll`), kept so the cursor stays on screen.
- A row: number, type, name, and which tracks' phrases use it — a new `model_inst_tracks(i)` bitmask in
  `fw/core/seq/model.c` (`model_inst_on_other_track` is the one-track version). Drop the copied track-number
  header from `draw_song`.
- Keys: SELECT / UP-DOWN move; OPTION+L/R first/last, OPTION+U/D +/-8 (the footer's current text, finally true);
  PRESETS +/-1.
- Leaving:
  - SEL, EDIT or ENV: INST. with `inst_num` (step 1 keeps it).
  - "Use in phrase" (the M8's SHIFT+LEFT; on F8 Tracker SHIFT+LEFT pad, or EDIT held + LEFT if that is taken):
    `last_inst = inst_num`, go to PHRASE.
- Keyboard notes preview the cursor's instrument (no longer "C-3 = instrument 0").
- Later, not in this step: SEL held clone to a free slot, REC held clear, per-instrument mixer columns, reorder
  (reorder must renumber every phrase I cell, the trig envelopes' `src` and the MIDI `midi_tinst` that name it).

### 6. Phrase side

- On the I column the footer shows the instrument's type and name (`--`: "KEEPS THE TRACK'S LAST").
- Keys on a phrase with no I above use `last_inst` first (Decisions), not `track_inst()` first.
- A way into the pool from the phrase, as the M8's EDIT+DOWN on `00`: EDIT held + DOWN on an I cell of `00`.

### 7. Empty I does not retrigger (fixes 6) — after 1-6, and separately

- In `player.c`, a note on a row whose I is empty changes pitch without `snd_note_on`'s restart and without the
  table restart, when the track's voice is still sounding; with no voice sounding it triggers as now.
- Check the M8's exact behaviour first (envelopes, table, velocity) on hardware or `../M8HeadlessFirmware`
  before writing it: the manual says only "without the instrument retriggering". This changes how existing
  songs sound, so it gets its own commit and a `player_test.c` case.

### 8. The sixteen keys (shared by 9 and 11)

- `key16(n)`: the digit 0-F key `n` stands for, or -1. Pad on: the free keys in key order (0-6, 8, 13, 14, 19-24
  -> 0-F); pad off: keys 0-15. One table, so the lights, the footer and the input cannot drift apart.
- `key()` (`ui.c:2121`): in V_PHRASE, by `ph_col`, a `key16` key goes to the column's handler (9 or 11) instead of
  writing a note. KEY_MODE and KEY_REST keep their meaning (REST still clears the step). The note column is
  unchanged. The pad's own keys stay the pad.
- `leds()`: while the cursor is on I, V or an FX value, the 16 keys are lit (the current value's key brighter);
  the other note keys dark.
- Footer row 18 says what they are: I `KEYS: INST 30-3F` (the bank) and, on the row, the name of the key's
  instrument as it is pressed; V/FX value `KEYS: HEX  1 PRESS LEVEL, 2 EXACT`.

### 9. Keys in the I column play a bank of instruments

- The bank: the high digit of the cell's value; on an empty cell, of `last_inst`. K1 and EDIT+arrows still edit
  the value as now (EDIT+UP/DOWN +/-16 moves to the next bank).
- Key `k`: `I = bank + k`; if the row has no note, `note = last_note` (a row with an instrument and no note
  plays nothing); `last_inst` = it; preview it (as a note key does, `player_preview_on_track` when stopped);
  the cursor down a row, as note entry does (LIVE REC: the row heard, through `live_row`, as notes).
- An empty slot (`IT_NONE`): written, not previewed, toast `INST 3C - EMPTY`.
- Works for any instrument type: a bank of synth patches plays the same way.

### 10. MAKE KIT (DRUMSYN)

- A trigger field `MAKE KIT` on a DRUMSYN instrument's page (as PROJECT's NEW, `new_go`) and an action in the
  pool. It fills the first aligned bank of 16 that is wholly `IT_NONE` and named by no phrase:
  - `x0`-`xB`: DRUMSYN with MODEL 0-11 in `drum_model_name` order, each named after its model, the designed
    settings (`model_inst_default(..., IT_DRUMSYN)` then MODEL); `xC`-`xF` left free for the user's own.
  - `last_inst = x0`; toast `KIT AT 30-3B`; no free bank: `NO FREE BANK FOR A KIT`, nothing changed.
- It never overwrites: the instrument it was made from is untouched (it may sit in another bank).
- Helper in `model.c`: `model_free_bank()` (the first aligned 16 with no type and no phrase naming them), beside
  `model_free_inst`.
- Later: `MAKE KIT` from the pool on an empty bank's row; a kit's bank shown as one group in the pool.

### 11. Hex entry on V and FX values (not instruments; its own commit)

- With the cursor on V or an FX command's value, key `k`:
  - first press: the value is `k x 0x11` (00, 11, ... FF) — a level at once, K1 to trim;
  - a second press on the same cell within ~1 s: the low digit, so two presses give an exact value (`37` for an
    ARP, `4C` for a table); then the cursor goes down a row. A first press with no second moves down after the
    window (or at once, if that reads better on the device: decide when it is in hand).
  - V: one press `k x 8 + 7` (07, 0F, ... 7F), two presses exact and clamped at 7F.
- An empty FX command: the value is written under `last_cmd`, as EDIT on an empty cell inserts it.
- FX command cells: keys are not mapped (Decisions); the help is the chooser.

### 12. Kits in the library: save and load a single drum or a whole kit

The library (`fw/core/store/save.c:350`) is already 8 groups of 15 slots, each group one 4 KB flash block written
in one power-cut-safe step (copied to the free block with the changed pages, the header last, the old erased).
A kit is one group.

- The four actions:
  | | single instrument | kit |
  |---|---|---|
  | SAVE | as now: one instrument and its table into one slot | `SAVE KIT`: the bank's members `x0`-`xE` (up to 15) into one group, in one block write |
  | LOAD | as now: one slot into the instrument shown — a kit's member is a slot like any other, so one drum can be taken out of a kit | `LOAD KIT`: the group into the first free bank (`model_free_bank()`, step 10) |
- Format, no bump (every existing library still loads):
  - the kit mark in `ihdr_t.rsv` (zero in every save so far);
  - the kit's name and the bank it was saved from in the header page after `ihdr_t`, with their own CRC.
- `SAVE KIT`:
  - into an empty group, or over one with a confirm (`OVERWRITE KIT x?` / `REPLACES n INSTRUMENTS`);
  - empty bank members (`IT_NONE`) are saved as empty pages; `xF` is never saved (a group holds 15) — MAKE KIT uses
    only `x0`-`xB`, so this bites only past three extras of the user's own; the footer says so on `xF`.
- `LOAD KIT`:
  - member `i` -> `new_bank + i`, with its own table (as a single load);
  - modulation `src` that pointed inside the saved bank (TRIG from another member) renumbered to the new bank;
  - a member using a free table (`TBL`/`TBX` 80-FF in its table) gets a toast `KIT USES TABLES 80+: NOT SAVED`,
    as single saves already leave them out; no free bank: `NO FREE BANK FOR A KIT`, nothing changed.
- A single SAVE into a kit's group: allowed — over a member it replaces that piece (tweak the snare, save it back),
  into one of its empty pages it adds a piece; the group stays a kit. A confirm on overwrite, as now.
- Deleting: REC on a kit row deletes the whole group (confirm); REC on a member clears that one slot.
- The lists (`inst_open`, `draw_save`): a kit group is one row `KIT <name> (n)`; SEL on it in LOAD opens its
  members (the single-load list, filtered to that group) with `LOAD ALL` as the first row.
- **Preview before loading, both kinds.** Nothing is loaded into the project to be heard: both go through
  `player_audition` (`player.h:35`, an instrument copied, not the project's), as the LOAD list's keys already do
  (`il_prev`, `ui.c:1887-2108`).
  - Single drum (a loose instrument's row, or a member's row in an opened kit): as now — any key plays the
    highlighted instrument at that key's note.
  - Kit (a `KIT` row, or the `LOAD ALL` row): the sixteen keys (`key16`, step 8) play the kit's members, key `k`
    member `k`, at `last_note` (the note step 9 writes), so the whole kit can be played as pads before it is
    loaded. Each press reads that member with `inst_lib_peek(group x 15 + k)` into `il_prev` and auditions it; a
    key on an empty member is silent. The keys are lit for the members present and the footer says
    `KEYS: PLAY THE KIT`; on a member's row it says `KEYS: PLAY <name>`.
  - The audition is one voice, as now: a second key cuts the first (as one track would). Polyphonic kit preview
    is not planned.
- Where from: SHIFT+SAVE on INST./MODS of any bank member offers `SAVE KIT` beside the instrument save; the pool,
  on a bank's row, `SAVE KIT` / `LOAD KIT`.
- Room: a kit takes a whole group — at most 8 kits, each in place of 15 single slots. The library's region
  (0xD7000-0xE0000) is full; more room means taking flash from elsewhere, a separate decision, not now.
- The song needs nothing new: a kit in the song is its instruments, saved with the project. The library is for
  using a kit in another song.

## Tests (`fw/tests/ui_test.c` unless said)

- INST. with the cursor on TYPE: K3 and K4 change neither the instrument shown nor the tempo.
- INST. on WAVSYNTH's SHAPE: K1-K4 turn SHAPE SIZE MULT WARP (unchanged behaviour).
- PRESETS on INST.: 05 -> 06; `cur_track` unchanged; no phrase cell changed. On PHRASE: still the track.
- Footer row 19: `PRESETS:INST 06` on INST./MODS/pool; `TRK` on PHRASE.
- Pool: cursor to 05, ENV -> INST. shows 05 and keeps it; MODS and back keeps it.
- Pool "use in phrase", then a key on an empty phrase: the row's I is 05.
- Opening INST. from the phrase does not change `last_inst` (a following SEL on an empty I cell inserts the
  previous default).
- `player_test.c`: a phrase with I 00, 01, --, 00 sounds instruments 00, 01, 01, 00 (if not already covered).
- Step 7 only: a note on an empty-I row does not restart the table.
- `ui_minimap_ok` still passes; screenshots for INST. and the pool updated.
- `key16`: pad on, exactly 16 keys map, to 0-F in key order, none of them a pad key, KEY_MODE or KEY_REST; pad
  off, keys 0-15.
- I column, bank 30, the row with no note: key for 5 writes I 35 and note `last_note`, `last_inst` 35, cursor down.
- I column on an empty cell with `last_inst` 12: key for 0 writes 10.
- Note column: keys still write notes (unchanged).
- MAKE KIT with 00-2F in use: 30-3B are DRUMSYN, models 0-11, named; 3C-3F `IT_NONE`; nothing else changed. With
  no free bank: nothing changed, the toast.
- A phrase on one track with I 30, 32, 30, 36 sounds those four drums in turn (`player_test.c`).
- Hex: V one press `07`..`7F`; FX value one press `k x 0x11`; two presses `3`,`7` -> `37`; a second press after
  the window starts a new value.
- `leds()`: on I, the 16 lit; on N, the usual notes.
- `save_test.c`: SAVE KIT of bank 30 (12 drums) into group 2, LOAD KIT into a project whose free bank is 50:
  50-5B equal 30-3B with their tables; a TRIG mod with src 31 becomes 51; the name and kit mark read back.
- `save_test.c`: a single LOAD of slot 2 x 15 + 3 gives the kit's fourth drum; a single SAVE over it replaces it
  and the group is still a kit; a single SAVE into its page 13 adds a member.
- `save_test.c`: a library written before kits (rsv 0, no kit page) scans and loads unchanged.
- LOAD list preview: on a `KIT` row, the key for 3 auditions the kit's member 3 (its type and settings) and no
  project instrument changes; on a member's row, any key auditions that member; on a loose instrument's row, as
  now; a key on an empty member is silent.
- `save_test.c`: a power cut at each step of SAVE KIT (`fake_flash.h`) leaves the old group whole.

## Order

1 and 2 together (the bug as seen), then 3 (the decided PRESETS behaviour), then 4, 5, 6. Then 8 and 9 (the keys
and the I column), 10 (MAKE KIT), 12 (kits in the library: `save.c` first, with its tests, then the lists), and
11 (hex entry) in its own commit. 7 separately, after the M8's behaviour is
confirmed. Wait for the other uncommitted `ui.c` work to land before starting.
