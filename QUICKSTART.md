# F8 Tracker quick start

F8 Tracker is an M8-inspired tracker. Notes live only in **phrases**. A **chain** is a list of phrases, and the **song** is a
grid of chains, one column per track. Write a phrase once and reuse it anywhere.

```
SONG (SEQ)            CHAIN (ARP)           PHRASE (EDIT)
row  1  2  3 ..       row  PH  TSP          step  N    V  I  FX1   FX2   FX3
00   00 01 --         0    00  00           0     C-4  64 00 ARP37 ---00 ---00
01   00 02 --         1    00  07           1     ---  -- -- ---00 ---00 ---00
02   -- -- --         2    03  00           2     E-4  -- -- ---00 ---00 ---00
```

## Your first beat in seven presses

With no project saved, F8 Tracker opens an empty song and says where the help is: **hold HOME**. The demo song,
F8-DEMO, is PROJECT_008 in the load list (**SAVE** held) until you save over it.

1. **SEQ** opens the SONG view. The cursor is on track 1, row 00.
2. **SEL** puts a new chain there (`00` for the first).
3. **ARP** opens that chain. **SEL** puts a new phrase in its first row.
4. **EDIT** opens the phrase. **Play the piano keys**: each key writes a note on the cursor's row and moves down. The last white key (lit in this view) types a rest: it clears the step and moves on.
   Instrument `00` is a WAVSYNTH that is there from the start.
5. **PLAY** loops the phrase. **PLAY** again stops it.
6. **SEQ**, then **PLAY** plays the whole song from the cursor's row.

Shorter: on an empty song cell, **EDIT** alone makes the chain and its phrase and opens the phrase (steps 2-4 in
one press). On a chain row with no phrase, **EDIT** makes the phrase.

## The controls

| Control | Does |
|---|---|
| SELECT / ALGORITHM | the cursor: rows / columns |
| K1-K4 | on a page of settings (INST., MODS, PROJECT, MIDI, FX, EQ, LIMITER, SETTINGS, the mixer): **K1 is the setting at the cursor, K2-K4 the next three down** — move the cursor one row and all four move with it. Their labels turn green and the footer names them. Hold SEL for bigger steps |
| K1 / K2 | in SONG, CHAIN, PHRASE, TABLE and GROOVE: the value under the cursor, small / big steps (hold SEL for bigger) |
| K3 / K4 | there: the previous / next item (phrase in the chain, chain in the song, table, groove) / the tempo |
| PRESETS | the track, 1 to 8 -- and nothing on the global pages (PROJECT, MIDI, FX, EQ, LIMITER, SETTINGS, MAPS, CHORDS). On INST. and MODS the instrument is the INST field, the page's top row; the pad's OPTION + LEFT / RIGHT steps it too |
| SEQ, ARP, EDIT | the SONG, CHAIN and PHRASE views (EDIT makes a missing chain / phrase on the way) |
| FX, ENV, LFO, GLO | the TABLE, INSTRUMENT, MODS and PROJECT views |
| HOME | to the song, from any page (from the song: PROJECT; SHIFT + arrows step a level at a time) |
| SEL | in an empty song or chain cell: a **new** chain or phrase (never one another track plays); elsewhere the last value. **SEL twice**: the last chain or phrase instead (to reuse it), a new instrument in the instrument column |
| REC | clear the cell; on an empty note it writes OFF |
| SEL held (½ s) | **copy**: in CHAIN, the row's phrase becomes a copy with a new number (edit it, the original stays); in SONG, the cell's chain becomes a copy playing the same phrases (as the M8's clone; held again at once, the deep clone). It acts when the half second is up, while still held |
| SHIFT + REC (the pad's SHIFT), or REC held (½ s) in PHRASE | **recording on / off**, SHIFT + REC from any page: off, the keys only play (nothing written); the REC LED is lit while on |
| REC held (½ s) elsewhere | in TABLE: **empty** it (a phrase: select all and cut, below); in CHAIN: **delete** the row's phrase (emptied, its number free again; if another row or chain plays it, only taken out of this row); in SONG: delete the cell's chain and its phrases no other chain plays (if another cell plays it, only taken out) |
| PLAY | play / stop what the view shows; **SEL + PLAY**: the song from the song cursor's row, from any view — stopped: at once; playing: it takes over in time, where PROJECT's LIVE QUANT says — `00` at the end of the chain playing, else every that many steps (a queued song's row flashes in SONG until then). A track with no chain on that row starts at the top of its chains above it, the ones it would be looping there (not past a row empty on every track: that is another section) |
| SEL + REC | mute the track (on the mixer: the strip under the cursor); solo is OPTION + PLAY |
| HOME held / SEL + HOME | the shortcuts for the screen shown (the pad's SHIFT + HOME too). The arrows scroll, SHIFT + RIGHT or EDIT explains the one picked, SHIFT + LEFT goes back, HOME closes the list |
| SEL on MIX / LIM / DJF / OTT | in the mixer: the **LIMITER** page — SOFT CLIP, the limiter's ATK and REL (00 AUTO), the DJ filter's TYPE (LP/HP, LP/BS, BS/HP) and RES. HOME goes back |
| OPTION + REC / OPTION + SEL | **undo** / **redo** the last change (a run of K1 turns on one value is one step; loading a project or NEW forgets the history) |
| SAVE / SAVE held | the project list: save / load (see below) |
| SEL + SAVE / held | in INST. or MODS: the instrument library: save / load |
| OCT- / OCT+ | the keys' octave |
| the last black key (F#6), or OCT- + OCT+ together | the keys of this kind, in turn: the **M8 pad**, notes, or **chords** (KEYS: CHORD -- each key a root playing the chord in force on the track: the cursor row's CHD/ADD, else the track's last; the footer shows it). One switch for the whole F8 Tracker, not one per view: what you set is what every view uses. That key is always lit and never plays |
| the last white key (G-6) | in the phrase view: a rest (the row's note and instrument deleted, and down a row; a later note that took its instrument from that row is given the number, so it sounds the same); on the song page: a **rest chain** (a gray chain of blank phrases in the cell, and down a row: as many phrases as the longest chain beside it on that row, 4 if none, so the track stays in step; the same chain is reused every time, and the chain page edits its length); on the chain page: the row's phrase taken out of the chain and down a row; with the pad's SHIFT held, on both: **solos** the cursor's track; lit **in both key modes**; on every other page it does nothing (it never plays a note). It and the switch key click on press (SETTINGS' PAD CLICK) while the song is stopped |

**The M8 pad** (lit keys; by position, the screen's names at OCT 3; OCT does not move them). The four arrows are
at the left end: **G-4 left, A-4 down, B-4 right**, and the black key **OP3** up. The other four are at the right end:
OPTION and EDIT are the black keys **MONO** and **POLY**, SHIFT and PLAY the whites right of each:

```
 black:           OP3                    MONO   POLY
                   ^                     OPT    EDIT
 white:   G-4   A-4   B-4      ...          D-6    E-6
           <     v     >                    SHF    PLAY
```

The keys between and around them are still notes: the pad takes eight keys, not the keyboard.

**PAD LAYOUT** (SETTINGS): **WIDE**, the default, is the above. **CENTER** has the pad together in the middle: C-5 left,
D-5 down, E-5 right and the black key between D-5 and E-5 up; OPTION and EDIT on **OP6** and **PIT**, SHIFT and PLAY on the
whites right of each (G-5, A-5). An FM-1 that already has settings saved keeps its layout when it is updated. With WIDE the
instrument column's sixteen keys are every key the pad leaves on the left (F-4, F#-4, G#-4) and the middle (C-5 to C-6),
with no OCT window.

| Pad | Does |
|---|---|
| arrows | move the cursor (held: repeat) |
| SHIFT + arrows | the views, as the M8's map: SONG, CHAIN, PHRASE, INST., TABLE across; PROJECT above SONG and CHAIN, GROOVE (then SCALE) above PHRASE, MODS (then the INST. POOL) above INST.; the MIXER below every one of them (up again goes back where you were), the EFFECTS below the mixer, EQ right of the effects. PLAY on the mixer, effects and PROJECT pages plays the song |
| EDIT | as SEL (in PHRASE, stopped: the row plays as you press; twice: as SEL twice); EDIT + arrows: the value, left/right 1, up/down 16; EDIT + ALG: the value by 1, EDIT + SELECT: by 16 |
| SHIFT + OPTION | **selection mode** (SONG, CHAIN, PHRASE, TABLE): the arrows widen it; SHIFT + OPTION again: whole columns, then everything; HOME leaves it |
| PHRASE selection mode, every row selected | **rotation**: EDIT + UP/DOWN (or K1) rotates the selected columns in place, row 0 going round to 15 (up) or 15 to 0 (down); select every column (SHIFT + OPTION a third time) to rotate the whole phrase, notes and effects together. Played a phrase in late? Rotate it up until its first note is on row 0 |
| OPTION in selection mode | **copy** the selection |
| EDIT + OPTION | **cut**: in selection mode the selection; else the value under the cursor (an empty note: a note-off) |
| SHIFT + EDIT | **paste** at the cursor (in the columns it came from when the cursor's do not hold the same kind) |
| SHIFT + OPTION, then EDIT | **clone**: in CHAIN / SONG, the row's phrase or the cell's chain copied to a new number (a chain's copy plays the same phrases) — or the pair, released, then a quick EDIT (holding all three is a mouthful). In SONG a **double tap** of EDIT instead is the M8's **deep clone**: the chain's phrases copied too |
| OPTION | on an FX column: the command help — its arrows pick, OPTION again (or SEL, or EDIT, or SHIFT + LEFT) takes it |
| OPTION + up / down | the data's stack: a phrase to its chain, a chain to its song row, and back down |
| OPTION, then SHIFT | **mute / unmute** the cursor's track — on the mixer, the strip under the cursor (release OPTION first to hold it; SHIFT first: only while held). OPTION: the pad's key or the button |
| OPTION + PLAY | **solo** the cursor's track, or the mixer's (release OPTION first to hold it; PLAY first: only while held). OPTION and PLAY: the pad's keys or the buttons |
| OPTION + SHIFT + PLAY | clear every mute and the solo |
| PLAY | as PLAY; SHIFT + PLAY or EDIT + PLAY (EDIT is the pad's SEL): as SEL + PLAY — the song from the song row |
| any pad key | the pad click — a short tap into the speaker (SETTINGS' **PAD CLICK**, 0-0F, its level), while the song is stopped |

(These last three are the M8's, in the M8's orders: the *other* order of OPTION and SHIFT enters selection mode.)

With the pad on, the keys it does not own still write notes in the phrase view and still light as notes; switch
to notes when you want them as the top of the keyboard. The rest key works in both modes. In the emulator the
computer keyboard has the pad to itself, **W A S D** (or the arrows) and **U I** over **J K** (OPTION EDIT, SHIFT PLAY),
and the letters around it are always keys: **Z** to **/** the white ones from F-4, **E R F**, **H Y**, **L G T** the
black ones in order (on the I column, the bank's sixteen instruments), **Q** the rest key and **6** the mode key. **TAB**
turns it into a piano of all 27 keys, the pad on them as on the FM-1 (there **Y** is the rest key), and back.

**The phrase's I column: the keys are instruments.** On the I column the keys play and write a bank's instruments
(a kit made with MAKE KIT on a DRUMSYN, or any 16 of your own) instead of notes. Which sixteen is the **KEYS block**:
in the instrument pool, **OPTION** on an instrument makes the keys play it and the fifteen after it (the pool's `K`
column shows each one's key; OPTION on the block's first again turns it off), and MAKE KIT sets it to the new kit. So
the kit stays on the keys whatever instrument a row names. With no block the keys follow the bank of the row's
instrument. The footer says which (`KEYS* 10-19`, the `*` for a block). Each key writes its instrument (a row with
no note gets the last one), plays it and moves down. The instrument keys are not lit, so the pad stays easy to see.
- **M8 pad on:** with PAD LAYOUT WIDE, all sixteen, on the keys the pad leaves (above), so the arrows and the drums work
  together. With CENTER, ten keys: six below the pad (F-4 to A#4) and four above it, with a dead key between them and the
  pad; OCT- / OCT+ move them along the bank (x0-x9, x6-xF).
- **Notes:** the first sixteen keys (F-4 up) are x0-xF side by side.

**Recording on / off:** the pad's SHIFT + REC on any page, or hold REC in the phrase view. Off, the keys only play -- the I column's
instruments, or the row's instrument at the key's note, the same sound as with recording on -- and nothing is written; the footer says `REC OFF` and the
REC LED goes dark. The same again to record.

Every view follows the cursor: CHAIN shows the chain under the song cursor, PHRASE the phrase under the chain
cursor, INSTRUMENT the instrument of the step under the phrase cursor.

## Shaping the sound

- **ENV** opens the instrument. The top row, **INST**, is the slot being edited -- K1 steps it, held at `00` and
  `7F` (PRESETS is the track). K1 on TYPE picks WAVSYNTH, FMSYNTH, SAMPLER, MIDI OUT, MACROSYN, DRUMSYN or HYPERSYN; SHAPE, FILTER, CUTOFF and RES are
  the quick wins. Values are hex: `00` to `FF`.
- **SAMPLER** plays the built-in sounds: thirteen drum hits and `KIT` (all of them,
  a slice each). A new SAMPLER starts as `KIT` with SLICE ON, so the keys play the drums: the lowest key (F-4 at the default OCT 3) is the kick, then a hit a key
  (KICK, KICK 808, SNARE, CLAP, RIM, CL HAT, OP HAT, TOM LO, TOM HI, CRASH, COWBELL, SHAKER, CLAVE). PLAY has the
  M8's modes: FWD and REV one-shots, loops and ping-pongs from LOOP ST to the end, OSC (the loop as a pitched
  wave), and REPITCH / BPM, which stretch the sample over STEPS steps of the tempo (REP modes still follow the
  note; BPM modes do not). Commands: `PLY` play mode, `STA` start (plays from there now), `LOP` loop start,
  `LEN` length, `SLI` a slice now, `DEG` degrade. One-shots (FWD, REV, REPITCH, BPM) play to their end after the key
  is let go or an `OFF`; loops stop. `KIL` cuts anything.
- **MACROSYN** is Mutable Instruments' Braids (47 models: CSAW to QPSK, as on the M8): SHAPE picks the model,
  TIMBRE and COLOR are its two knobs, REDUX lowers the sample rate and DEGRADE the bits. The modulation slots reach
  TIMBRE, COLOR, REDUX and DEGRADE. Commands: `MSH` shape, `TIM`, `COL`, `RDX`, `DEG`.
- **DRUMSYN** is a synthesised drum, twelve designed voices (Felucca's): KICK, KICK SOFT, SNARE, CLAP, HAT CL,
  HAT OP, TOM, CONGA, RIM, CLAVE, BELL and CYMBAL. MODEL picks the voice, the note its pitch and the velocity its
  accent; DECAY, TONE, EXTRA (the voice's own fourth control: the kick's drive, the snare's snap, the hats'
  sizzle ...) and LEVEL shape it, `80` each being the designed sound. A hit plays out after `OFF` (`KIL` stops it).
  Turning an instrument's TYPE to DRUMSYN asks **MAKE A DRUM KIT?** (SEL or EDIT: yes, HOME: just the one); KIT on its page (SEL) does the same any time: a whole bank of them, one voice each, for the I column's keys. Commands: `MDL`
  model, `DEC`, `TON`, `EXT`, `LEV`.
- **HYPERSYN** plays a chord a note: up to seven tones, each two oscillators. **SHAPE** is their wave, the timbre:
  SAW, SOFT SAW, DARK SAW, SQUARE SOFT, TRIANGLE, SINE and six more sines (3X, FB, FOLD, RING, HALF, ORGAN: the M8's
  names, F8 Tracker's own waves). SWARM detunes each pair (`00`: steady; the plain sines beat slowly as it opens),
  WIDTH spreads it left and right, SUBOSC adds a square under the root (up to `7F` two octaves down, from `81` one).
  CHORD picks a chord of the song's bank (SEL on it edits them), its steps counted in SCALE: the song's scale unless
  set, and under CHROMATIC a step is a semitone. SHIFT fades from the chord's first three added tones to its last
  three. FILTER starts OFF: pick a type for CUTOFF and RES to work. Commands: `SHF`, `SWM`, `WID`, `SUB`, `CRD`.
- **MIDI OUT** plays other gear over USB-MIDI: CHANNEL, BANK and PROGRAM (sent when they change), and ten CC slots
  (A-J: a controller number and a value; a value of OFF, one past `7F`, is not sent). A note ends at the track's next
  note, `OFF`, `KIL` or STOP. Commands: `CCA`-`CCJ` send a slot's value now, `PGM` a program change. ARP, PIT and
  table transposes do not change a note already sent. Each play sends the bank, program and CC values again; after
  that a CC value goes only when it changes. The MIDI channel belongs to the instrument: tracks playing other
  instruments send no MIDI.
- **Live recording**: while the phrase shown plays on the cursor's track, a key writes its note on the step you
  hear (the nearest; the output's delay allowed for), not at the cursor, and the cursor jumps there. Play along and
  the phrase fills in where you played; the rest key clears the step you hear. Stopped, keys write at the cursor and
  it moves down. No switch: REC (SHIFT + REC, or held in PHRASE) decides whether the keys and MIDI IN write at all.
  **Recording across phrases**: with the song or chain playing (started from the SONG or CHAIN page) and the
  phrase page open, the page follows the playing phrase down the chain (and the song down its rows), so notes go
  into whichever phrase sounds. Play started from the phrase page (SEL + PLAY) keeps the page on the phrase
  entered instead.
- **MIDI IN** (PROJECT, then SHIFT + UP: the MIDI page), all off in a new song. SYNC IN follows another
  device's CLOCK, its TRANSPORT (START / STOP / CONTINUE) and its song position (SPP: a row a bar), in any combination. A
  song position moves a playing song at once; a stopped one waits there for CONTINUE (TRANSPORT on). REC NOTE
  CH records the notes arriving on that channel into the phrase playing, on the step they land on (REC VELOCITY
  keeps their velocity; REC DEL/KIL their timing: DEL, the ticks a note came after its step, and KIL, the ticks it was
  held). Each track can also answer notes on its own channel as a sound module: TRKn sets the
  channel, IN the instrument it plays, PG lets a program change pick the instrument, and MD how tracks sharing a
  channel share the notes (MONO, LEGATO, or POLY: a note each). SONGROW CUE CH: a note on it cues the song row of
  its number (queued while playing).
- **MIDI mappings**: a knob on a MIDI controller drives any setting. Put the cursor on the setting (INST., MODS, the
  mixer, LIMITER, FX, EQ, PROJECT ...), hold OPTION and turn the knob: learned (CONTROL MAP CH, on the MIDI page,
  is the channel they listen on; OFF, the first knob learned sets it). MAPPINGS on the MIDI page (SEL) lists them:
  CC, MIN and MAX (the range the knob sweeps, backwards too) and the setting; K1 changes, REC deletes. Up to 128,
  saved with the song.
- **CLOCK OUT** (PROJECT, ON at first): MIDI clock (24 a quarter), START and STOP over USB-MIDI while F8 Tracker plays, so
  other gear can follow its tempo.
- **BLUETOOTH** (SETTINGS; off at first): MIDI without the cable, both ways, to a Mac, iPad, iPhone or anything else that
  connects to Bluetooth MIDI devices. Everything above works over it: notes, CCs, mappings, clock and transport, MIDI OUT.
  Turn it ON, then switch the FM-1 off and on: the radio starts only at power-on. The row then says WAITING, with the name
  to look for, F8 TRACKER and four characters. Connect from the music side, not the system's Bluetooth settings: on a Mac,
  Audio MIDI Setup > MIDI Studio > the Bluetooth button; on an iPad or iPhone, the app's own Bluetooth MIDI list. The first
  time the two pair, without a code; after that they know each other. While connected, HEARD is how much of the
  connection arrives (near 100% is a good one), BAD the damaged packets, LOST the connections lost since power-on. CPU TEST's RUN ALL
  shows the three on its own page too, for its run alone.
  **SEL** on PAIRING forgets the pairing: remove the FM-1 on the other side too, or it is REFUSED. Clock over Bluetooth
  arrives later and less even than over USB: use the cable where timing matters. The page's SAMPLES and PROJECTS tabs
  work over it too, slower than over the cable: connect the FM-1 to the computer over Bluetooth, then CONNECT on the page
  (Chrome or Edge; on an iPhone the Web MIDI Browser app, connected to the FM-1 in the app). It has one connection at a time, so disconnect it from other apps and devices first. Firmware updates go over USB.
- **LFO** opens its four modulation slots. Put the cursor on a slot's ATK and K1-K4 are ATK DEC SUS REL (an
  ADSR), or on SHAPE and they are the synth's four on INST. -- the same rule everywhere: K1 the cursor's setting,
  K2-K4 the next three down. MOD1 is an envelope on VOLUME: raise DEC for longer notes, or set the slot to ADSR ENV
  for notes that hold until OFF. Point an LFO at CUTOFF for movement.
- **FX columns** in a phrase: move the cursor onto `---`, turn K1 to pick a command, move right and turn K1 for
  its value. The footer explains the command. Try `ARP37` (a chord arpeggio), `RET83` (a roll), `OFF04` (a short
  note), `PVB48` (vibrato), `TPO8C` (tempo 140).
- **FX** opens the instrument's table: a 16-row mini sequencer that runs under every note, with a transpose
  column. Put `00 04 07` in N for an arpeggio, and set TABLE TIC in the instrument to its speed.
- **GROOVE** (SHIFT + UP from a phrase, or EDIT again in the phrase view) sets the ticks each step takes: 06 06 is
  straight, and the footer sums a phrase's ticks (96 straight). K1 on row 0 moves rows 0 and 1 together, so one
  turn makes 07 05 (swing; 08 04 is heavier). `--` ends the groove (it loops), `00` skips a step; REC held makes it
  06 06 again, K3 picks another groove, and a phrase's `GRVxx` puts its track on groove xx.

## Scales

- **PROJECT** has a SCALE field (hex 00-0F, its name the slot's). SELECT on it opens **V_SCALE**: the Scale View (HOME comes back).
- V_SCALE shows one scale: the scale and the KEY (the global tonic, C..B), then twelve interval rows, each the note against the key (KEY D: D, D#, ...), EN on/off and DET in centi-semitones (+SS.CC / -SS.CC).
- The scale itself is the page's own field (row 1, under K1-K4); **PRESETS** is the track, as everywhere. The pad's **OPTION + LEFT/RIGHT** step previous/next (wrapping); **OPTION + UP/DOWN** goes first/last. **EDIT + OPTION** resets the slot to its factory scale.
- **K1-K4** as on every page: K1 the field at the cursor, K2-K4 the next three below it (SELECT/ALG walk the rows). At an EN row K1 toggles it once per detent, at a DET row it turns a cent (SEL held 100).
- The song's scale affects note entry (quantized at write, when the track's TRANSP is on) and playback (the written note's own detune, and the transposes' and the PIT/ARP/table offsets' snap). The song's default is 00 CHROMATIC (no quantization).
- **SCA** is the track's scale (key and scale number: SCA 01 = C MAJOR, 06 = C MIN PENT); **SCG** is the song's, one for every track. A track's SCA wins over the song's SCG, which wins over the project's scale. 0xFF clears to what is under (the song's SCG, then the project's).

## Chords

- Chords sound on **MIDI OUT** (every other engine is one voice a track and plays the root). Offsets count in the active scale's steps: in C major `CHD 24` on D is D F A; under 00 CHROMATIC they are semitones (`CHD 47` the major triad).
- **CHD XY** adds two notes, X and Y steps up; **ADD XX** one more, `00`-`7F` up, `80`-`FF` down. Up to seven notes a step.
- **CRD 0X** puts bank chord X on the track's notes, and every note after it, until the next CRD or the track starts again; `CRD FF` stops it.
- **PROJECT** has a CHORDS field: SEL on it opens the **CHORDS** page (HOME comes back) -- one of the song's sixteen bank chords, its six offsets and the notes each makes from the key under the cursor track's scale. K3 picks the chord, K1 moves an offset a step, K2 seven, REC clears one (`---`), SEL starts an empty one at 00, REC held puts the factory chord back. The keys play the chord shown.
- **KEYS: CHORD** (the keys' switch, its third stop) makes each key a root for the chord in force: the cursor row's CHD/ADD/CRD, else the last chord the track played.

## Performance

- **Performance mode** is a mode, not a page: **hold SEL, or the pad's SHIFT, and press the keys' switch** (KEY_MODE, the last black key), on any page. The header shows `PERF`; the pair again turns it off, from any page.
- On, the keys are performance controls -- they write no step -- and they act **where the cursor is**: navigate to the phrase or track as usual and the keys perform on it. The SELECT and ALGORITHM knobs move the cursor. Every effect key is **lit** while the mode is on: full while its key is held, dim while free -- and the bottom line **names the effects held** (joined, so a retrig and a send read together), or the mode's help when nothing is: `PERF: OCT- OCT+ SAVE  OP1 RECALL`.
- **The M8 pad is off** in the mode, so every effect has its key. The keys' switch alone brings the pad back over some of them, to navigate, and puts it away again. Leaving the mode puts the keys back as they were.
- **The snapshot is saved the moment the mode turns on** -- the whole set (tempo, transpose, mutes/solo, key/scale, master stage, scales, rotations, the mixer and effects, and the instruments in use with their params and modulation slots) -- so RECALL always has the state at entry to go back to. **the bottom left key, held half a second, saves** over it (it saves while still held; a press that lets go sooner saves nothing), as does **OCT- + OCT+ together** (in performance mode the octave pair saves; outside, it's the keys' switch as ever), and **OP1** (the left black key) **recalls**.
- The rest of the keys are the held effects. **G-3** holds the track's send to **DELAY** at max, **G#-3** to **REVERB**, **A-3** to **CHORUS** (each back where it was on release); the **pitch** effects are next to them: **A#-3 / B-3** transpose **two octaves down / up**, **C-4 / C#-4** **bend** down / up (it springs back) and **D-4** plays the **scale above**; **D#-4 / E-4 / F-4** are **reverse, gate, mute** (a momentary mute: the track goes silent while held, its cursor runs on); **F#-4 / G-4** close a **low-pass / high-pass** over the whole mix in one bar; **G#-4 / A-4 / A#-4** are the **wobble**, the **track's own filter** opening on every **1/4, 1/8 or 1/16** and closing by the next (the instrument's filter, or a low-pass when it has none), so a bass can wobble under clean drums; **B-4** is the **chop**, the track on and off every **1/16**, tails and all, while delay and reverb ring on. The wobble and the chop **follow the song's beat**, not the moment of the press, so a late press is still in time. And the row above the pad's -- **C-5 to F-5** -- are the **retrigs**: at the rate, the phrase loops under a **time-window of that rate's length** from the row the key went down on -- a 1/4 retrig plays a quarter note's worth of rows (4 steps at the default step length), a 1/32 re-hits the row every three ticks -- striking the slice's first row again at every wrap. Pressed on a row with **no note**, a retrig **waits**: the phrase plays on as normal until it reaches a row with a note, and the slice starts there, so you can press anywhere in the gap before the note you want to repeat. A second rate pressed while one is sounding keeps the same slice and changes only the rate. The phrase's own playhead runs on underneath, silent, so the release lands where it would have been had the key never been held -- the retrig stutters over the song instead of derailing it. **Reverse** works the same way: the notes walk back through the phrase while the real playhead runs on forward, silent, so letting go lands where the song would have been. More than one effect can be held at a time (a send and an octave, say; one retrig sounds a track at a time).
- **Commands carry over, as on the M8:** a parameter command (`REV`, `CUT`, `PAN`, `PIT`, `FIN` ...) stays on the track's later notes that have **no instrument number** in the I column; a note **with** an instrument number starts from the instrument's own settings again. So `REV FF` once is enough until a row sets it back or names the instrument.
- **Recording a performance:** hold **REC**, or press it with the key where the pad has SHIFT held -- `PERF REC` -- and the keys' presses and releases write into the row being played (the live row when the song runs, the cursor's row stopped): the sends (`SMX`: 01 chorus, 02 delay, 04 reverb, added up), the octaves, reverse, gate, the bend (`BND`), the filter sweeps (`FLS`: held, the master filter runs from open to its low-pass or high-pass setting over one bar of the song's tempo, and lets go on the release; `1x`, `2x`, `3x` are the wobble at 1/4, 1/8, 1/16), the chop (`GTG` 02) and the scale (`SCU`) as commands of their own, in the row's FX lanes. The **retrigs** record too (`RTG` 01-06 the rate, FF off). A key let go on the row it was pressed on writes its off on the next row, so a **quick tap lasts a row**. Each row keeps the last of a command, so more passes over a loop do not fill its lanes. On a row with all three lanes taken, the command goes to the next row that has room. Only the mute does not record (with its off edited out it would silence the track for good). It saves with the project and plays back through the same mechanism the keys use; the phrase view shows and edits it like anything else. Hold REC again to stop. The **snapshot** carries the recorded phrases' rows too: the mode's entry saves it before you record, so **OP1** undoes a recording session whole.

## Good to know

- **Themes** (SETTINGS, the THEME row: K1 / K2 pick one of the sixteen presets or **CUSTOM**; **SEL** on the row opens
  the **theme page**, as the M8's Theme View). The page shows a live swatch for each of the sixteen color roles
  (the palette as it is now), **PRESET** (the same pick), **ROLE** (the color under edit, outlined) and its **RED /
  GREEN / BLUE** -- K1 the field at the cursor, K2 and K3 the next two (SEL held, bigger steps). Editing a color
  while a preset is shown **copies that preset into CUSTOM and switches to it**; picking a preset again leaves CUSTOM
  as it was. The theme is the system's, not the song's: it is kept in the settings and never lights the SAVE star.
  The page's **Projects** tab (the FM-1 connected) lists **the custom theme** beside the library: **DOWNLOAD** a
  `.f8theme` file, or **UPLOAD** one -- it becomes CUSTOM and the FM-1 shows it at once, even while playing. (Each
  color change is written to the flash a moment later, so a song may dip for an instant as you edit. BACK UP EVERYTHING includes the custom theme, and RESTORE puts it back.)
- **The pad click** (SETTINGS): a pad key's press plays a short click into the speaker and the jack, at
  PAD CLICK 0-0F (0: none, 0F the loudest; default 09) -- after MASTER and LINE GAIN, so neither scales it, and
  only while the song is stopped (a pause counts as stopped). PLAY, and EDIT (SEL) on a phrase's row, do not click:
  what they play is what you hear. The keyboard's switch key (the last black key) and
  the rest key (the last white key) click too. The USB audio the computer hears never has it.
- **The metronome** (SETTINGS' **METRONOME**, 0-0F; 0: off): while the song plays, a DRUMSYN rim hit on every beat,
  the bar's first an octave higher (C-5, then C-4 three times). Like the pad click, it goes to the speaker and the
  jack after MASTER, never into USB audio.
- **SAVE** opens the list of projects, PROJECT_001 to PROJECT_008 (`*`: filled, with its NAME; `< NOW`: the one
  loaded). SELECT, or the pad's up and down, picks one; SEL or SAVE saves there. A filled one asks first: SEL or SAVE
  again saves over it, HOME goes back. HOME closes the list. The SAVE light is on while there are changes not
  saved. At power-on the last project opened loads (even if it was not saved since; the newest save, with none
  opened). Saves stay through firmware updates. Saving stops the sound for a
  moment.
- **PROJECT_008** is the demo song, F8-DEMO, while nothing of yours is saved there (no `*`). It loads and previews as
  any project does. Save over it to use the slot; delete that save and the demo is back.
- **SAVE held** (half a second) opens the same list to **load**: SEL or SAVE loads the project picked (with changes
  not saved, it asks first; SEL or SAVE again loads). Loading stops the playing.
- **PLAY in the load list** (or the pad's PLAY) **previews** the project under the cursor: it loads and plays,
  marked `< HEARD`, and the song you had open waits. With edits not saved, they are **held** in the flash's spare
  project copy for the preview (a short stop of the sound, as a save); with none, the song comes back from its slot.
  PLAY on the one heard stops and starts it; the cursor on another one and PLAY hears that one. **HOME** brings your
  song back exactly as it was, edits and all; **SEL** loads the one heard instead (it asks first when edits would
  be lost). If the power goes under a preview, the next start gives your held song back, as unsaved, with a note.
  A held song needs the spare copy: with none free, PLAY says to save first.
- **REC** in any of these lists deletes the slot under the cursor (it asks first: REC, SEL or SAVE again deletes,
  HOME keeps it). Saves made before 2026-11-14 show as (OLDER FORMAT): they cannot load; delete them this way.
- **Instruments** (in INST. or MODS): **SEL + SAVE** (or the pad's SHIFT + SAVE) opens the instrument library,
  INST_001 to INST_120: SEL or SAVE saves the instrument shown there, with its table (a filled one asks first).
  **SEL + SAVE held** lists the saved instruments of the shown one's type (any type, if it has none yet): SEL or SAVE
  loads one into it. While that list is open the keys **play the highlighted one** (nothing is loaded until SEL; the
  pad's keys still move and pick; OCT- / OCT+ change the octave). HOME closes either list.
- An empty chain cell ends a track's song; the track loops back to the top of its run of chains.
- Notes without an instrument number play the track's last instrument, so one at the top is enough. A new track's
  first note gets the track's own instrument: a new one if the last instrument belongs to another track.
