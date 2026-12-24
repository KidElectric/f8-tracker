# F8 Tracker against the M8: the remaining gaps, ranked

A survey of what the M8 does that F8 Tracker does not, made 2026-11-16 against the M8 operation manual
(v20260421), Dirtywave's `changelog.txt` (1350 lines back to V1.0.3; the M8 is at 6.6.4) and the tree.
It exists to answer one question: what is worth building next, and what is it blocked on.

Every F8 Tracker claim below was re-checked against HEAD (`0c4a175`) on 2026-11-16, with the citations re-pointed
after the MIDI IN and mixer work moved the lines; the eight host test runners pass there. What used to be a
gap and no longer is lives in **Closed since the survey started**; the **Scoreboard** is the one-screen
answer.

## How to read this

The **F8 Tracker side** is checked against the code and cited `file:line`. The **M8 side** is a reading of the
manual and the changelog; the inventories are confident but were not re-checked line by line, so treat a
specific parameter range or FX command list as a lead rather than as gospel.

Three claims in this document were verified by hand rather than taken from the survey that raised them,
because they carry the ranking: the flash budget, the absent effects, and the dead FM MOD macros. Two
earlier surveys got the budget wrong (see below), which is why it is stated first.

**Not in this document:** the FX command set. That was surveyed and finished separately (`M8_FEATURES.md`
now records it), including the two commands — SNI and TBC — that turned out not to be M8 commands at all.

## Scoreboard (re-checked 2026-11-25)

One line each, so the shape of the list is visible without reading it. **Open** = buildable now, not
built. **Deferred** = needs a card the hardware does not have. **Blocked** = needs another item here.

| # | gap | status | waiting on |
|---|---|---|---|
| 1 | The three send effects (ModFX / Delay / Reverb) have no DSP | **done 2026-11-16** — DSP and their screen | per-send input EQ (§1) |
| 2 | No filesystem (files, browser, bundles, templates, MSC, user samples) | **deferred — hardware** | no card slot |
| 3 | MIDI IN: sync, sound module, note recording, SONGROW CUE CH, MIDI mappings + CONTROL MAP CH (2026-11-25) | **done** | — |
| 4 | Scales — no model, no view, no `SCA`/`SCG` | **closed** (step 3b, `458a8b3`) | the two open questions below, to check on an M8 |
| 5 | Engines: **Hypersynth done 2026-11-25** (PLAN steps 1-4); WAVSYNTH has no wave tables/SCAN; FMSYNTH 10 of 12 op shapes | open | flash (the full wave-table set) |
| 6 | EQ: the main mix's is done (2026-11-19: three bands, the EQ page right of the effects'); none yet on the instruments or the returns | open | nothing |
| 7 | No render / export to WAV | blocked | gap 2 |
| 8 | Tier two: OTT TIME/COLOR, filter types, LFO tick shapes, `EQM`/`EQI`, snapshots (undo done 2026-11-23; DJ filter, limiter ATK/REL/SOFT CLIP, the X and DJ commands done 2026-11-25) | open | snapshots: RAM (flash instead); `EQM`/`EQI`: EQ banks |   (system settings + themes closed 2026-11-18 — the **System Settings View**)

Plus two things that are **not gaps** but keep getting listed as ones, because the hardware cannot do
them at all: any audio input (line-in, mic, USB audio in, External Instrument) and anything needing
user storage. See *Two hardware limits*.

And one thing that is a bug rather than a gap: **fields and tables the firmware carries and nothing
consumes** — see *Dead code*. All three are small, and all three are user-visible lies.

## First, the budget: flash has room, RAM does not

```
2026-11-25 (BUILD 9FAE7092):
image 383436 B of 577724 (194288 B left: FWS's free part, the room to grow)
RAM   data region 449536 B = pool 393076 (the effects' 242646 at its bottom) + variables 48148 + spare zone 8288
      (the build's floor is 8192: 96 B above it). Core 2's own 40 KB room: 24152 B left.
2026-11-16:
image 342172 B of 577724 (235552 B left)
RAM   data region 449536 B = pool 392044 (the effects' 241758 at its bottom) + variables 29120 + spare 28368
```

**Later the same day: 28.8 KB bought back** — the screen is drawn in four bands of 60 rows instead of two of
120 (`gfx.h` `G_STRIP`), the strip 28,800 B instead of 57,600, for twice the drawing; every test screenshot is
pixel-identical. The spare zone is 36,992 B (28,800 over its floor).

**RAM was effectively full (2026-11-25, before that).** Variables grew 19 KB since the survey (undo's 6 KB history, the
UAC FIR, the CPU split's buffers, MIDI OUT's CC memory), and the spare zone is at its floor. Anything new that
holds state has to be bought: the biggest movable items are the screen strip (`gfx.c`, 57,600 B, half the
screen: drawing in eight bands instead of two frees ~43 KB for about 4x the redraw work) and core 2's free
room (~24 KB, shared with its code's growth). The project (92,588 B), MACROSYN/HYPERSYN's voices (79,308 B) and
the effects (242,646 B) are not. This is also why BLE MIDI (about 69 KB in fm1-loom's measurement) is shelved.

The 2026-11-16 figures: **230 KB free, about 41%** — 59% used. Measured with the send effects built in, against
`build/fw/ptfm.bin`; `BODY_LEN = APP_SLOT - 0xEE0 - 32` in `fw/tools/build.py:69`. The build fails the
link if the body outgrows its room (`build.py:353`), so this is enforced, not incidental.

**Flash is not what runs out first — RAM does.** The effects took 241,758 B of the pool when they were
added (two 57,344 B delay lines and a 27,176 B reverb), and that is what fixed the ping-pong delay at
650 ms rather than the "several seconds" the M8 manages. Read the RAM line above before sizing anything
that holds audio.

Two surveys independently concluded these gaps are "flash-blocked" — one put the headroom at ~4 KiB, the
other sized the image at 578 KB. Both read `build/fw/app.bin`, which is **the slot padded to its full
length with `0xFF`**, not the image. The caveat matters because it changes the answer: a filesystem, a
scale model and a WAV writer all fit. Only one item below is genuinely too big for the current budget
(the full wave-table set), and it is called out where it appears.

## The gaps

### 1. The three send effects — DSP done 2026-11-16; the screen is what is left

> **Closed as to processing.** `fw/core/fx/fx.c` is the subsystem: a ping-pong delay whose TIME is
> beats, an FDN reverb of eight lines with shimmer, and ModFX (chorus / flanger / phaser). The send
> bus is in the render path (`voice.c:718-723` fills `fx_send`, `snd_render` clears and runs it at
> `voice.c:923-926`), the lines are in the pool, and `fw/tests/fx_test.c` (`sh fw/tests/run_fx.sh`,
> 55 checks, ASan+UBSan) measures each claim. All of it was **unrun before that**: the file also did
> not compile for the device (below), so nothing here had ever executed.

What the measurements now pin:

- **Delay.** `TIME 10` is a beat: 22,050 frames at 120 BPM, 500 ms, and the first repeat comes back in
  the *other* channel, the second back where it started, each quieter. `TIME 14`/`18` are a beat and a
  quarter / and a half (625 / 750 ms). Ceiling 650 ms: `FXD_LN` is 28,672 frames and `fx_delay_ms`
  reports what it settled on rather than the beats that were asked for.
- **Reverb.** Pre-delay 16 ms at `SIZE 00` against 33 ms at `FF` (the lines are 743 and 1,486 frames),
  tail −40 dB at 65 ms with `DECAY 00` against over 2 s at `FF`; a full-scale square at every setting
  open stays inside full scale.
- **Shimmer** really is an octave up, which is measurable because a *sine* has no second harmonic and a
  linear network cannot invent one: at four pitches, 2f is absent from the tail with `SHIMMER 00` and
  present at 0.016–0.14 of the tail's own level at `FF`, with the tail's level unchanged between them.
- **Cost:** 6.7 µs a block on the host at −O1 for all three at once, against 1,451 µs of audio in a
  block. No soft-float calls in `fx.o`.

**RAM, which is what the ceiling is made of:** the effects take 241,758 B of the 392,044 B pool —
`dly_l` + `dly_r` are 57,344 B each, `rv_mem` 27,176 B. The data region has 28,368 B of spare zone
left. So a longer echo than 650 ms is not a constant edit; it has to be bought from the reverb.

**Still open in this gap:**

- **Per-send input EQ** (the M8 has one on each of the three), which is part of gap 6.
- **The `X**` FX commands** that set these from a step (`XMT`/`XMM`/`XMF`/`XMW`/`XMR`,
  `XDT`/`XDF`/`XDW`/`XDR`, `XRV`…) — listed under gap 8, and now unblocked.

**Closed 2026-11-16: the Effect Settings page (`V_FX`).** `prj.fx_p` was defaulted, saved and heard,
and `ui.c` did not name it once. There is a page now: `FX` from the mixer (so PROJECT → FX → FX) or
SHIFT+RIGHT from it, ALG walks the three sends, and each shows only what its effect reads — MOD FX
TYPE/DEPTH/FREQ/WIDTH/TO REV, DELAY TIME L/TIME R/FEEDBK/WIDTH/TO REV, REVERB SIZE/DECAY/SHIMMR/
DEPTH/FREQ/WIDTH (nothing sends on from the reverb, so it has no TO REV row, and the delay has no
size, the reverb no feedback). RETURN is the mixer's own byte again, so either page turns the same
return; a send with work is marked by `fx_active()`, whose bit falling redraws its own mark.

The delay's TIME is beats, so the row shows what it comes to — `fx_delay_ms()` beside the hex, and
**`649 MS MAX` in yellow when the line's ceiling bites**, which is the case a raw byte made
invisible. The ceiling flag comes from `fx.c` (`fx_delay_cut()`, set in `time_frames()`) rather than
being recomputed in `ui.c`, so the two cannot drift apart. `flow_test` drives the page as a user
would: reaches it, walks the three sends, edits DEPTH / TIME R / SHIMMER into `prj.fx_p`, and pins
649 ms + cut against 500 ms + fits at 120 BPM.

The build had been broken by `fx.c` since it was added: a `_Static_assert` that indexed a `static
const` array. The host compiler accepted it, the device's would not, and because no test links the
device image it passed nine host runners first. The lesson is in *Patterns* of `MEMD.md` -- the project's memory
file, which stays on the developer's disk and is not committed, so it may not be here.

### 2. There is no filesystem, and no card slot to put one on — **deferred**

> **Settled 2026-11-16: the FM-1 has no card slot.** So this whole tier is not "unbuilt", it is
> **out of reach on this hardware**, and it is deferred rather than pending. The one path worth
> revisiting later — after F8 Tracker is solid without much sampling — is whether a USB-C drive (the device
> is a USB peripheral today; MSC would make it a mass-storage *device*) could serve some of it in some
> contexts. That is a large effort and a question of its own.

F8 Tracker stores songs and instruments in **fixed flash slots** — 22 project slots and a 120-slot instrument
library (`fw/core/store/save.c`), opened as a flat list from the SAVE button. The M8's storage model is a
microSD card, and everything downstream of it is absent here: songs and samples **as files**, the **file
browser**, **bundles**, **song templates**, **USB drive (MSC) mode**, **render/export to WAV**, and the
**sample editor**. `app_sysex()` is still the "project transfer over SysEx: later" stub.

Two consequences worth stating plainly, since they remove work from the list rather than adding it:

- **Sample loading, recording and the sample editor are not gaps to close.** Without a card there is
  nowhere for user samples to live, and the FM-1 has no audio input either (see the hardware limits
  below), so recording is doubly out. F8 Tracker's fifteen built-in samples in flash are the sample story
  here, and the SAMPLER's play modes are already complete.
- **Render/export to a file** has nowhere to write. It would become reachable only alongside the USB-C
  question above.

Everything else on this list needs no card and no filesystem, which is why the ranking below does not
begin here.

### 3. MIDI IN — **done 2026-11-16** (sync, sound module, note recording)

`plat_midi_rx` existed, implemented on both ports, and nothing in `fw/core` called it: F8 Tracker was MIDI-**out**
only. It is wired up now — clock/transport/song-position in, per-track MIDI note input (F8 Tracker as a sound
module), and MIDI note recording into a phrase. A MIDI settings page on PROJECT (SHIFT+UP) holds it, all of
it starting off. `MEMD.md` (local, not committed) holds the mechanisms; the clock is *locked* to the incoming clock
rather than following its tempo, which is what keeps the rows on the beat over minutes.

**SONGROW CUE CH added 2026-11-25** (`prj.midi_cue_chan`, FORMAT 12): a note on it cues the song row of its
number — stopped at once, playing queued as SEL + PLAY does — and the channel does nothing else (`player_test`).

**MIDI CC mapping added 2026-11-25** (the M8's MIDI Mapping view, and CONTROL MAP CH): OPTION + a CC learns it
onto the cursor's setting; the MIDI MAPS page edits CC / MIN / MAX and deletes; 128 a song, saved as a count and the
used ones (FORMAT 14). What follows is how it stood before.

Formerly open on this side: **MIDI CC mapping** (the M8's MIDI Mapping view, up to 128
CC-to-parameter mappings learned with OPTION) was not in this round. Note the shape of what is left: CC
bytes arrive and are **dropped** — `midi_channel_msg` (`fw/core/app.c:15`) dispatches 0x90, 0x80 and 0xC0
and has no `0xB0` case, so a controller does nothing at all, and nothing is learned. Program change in
**is** read, but only as the track's instrument (`player_midi_program`). So the CC work is one dispatch
case plus a mapping table and its view, not a rewrite. The M8's **CONTROL MAP CHAN** belongs with it (it is
the channel the mappings listen on) and is not on the MIDI page until they exist: alone it would be a dead field.
RAM (above) is now part of the sizing: 128 mappings at 4-6 B each is 0.5-0.8 KB, more than the spare zone has.

### 4. Scales — no model at all

The M8 has a Scale View (manual pp.28–29): up to 16 project scales plus factory scales, a global key,
per-interval enable and detune, and per-track override; scales quantise transpose, note entry, ARP and
more, and drive the `SCA`/`SCG` FX commands.

F8 Tracker now has **all of it** (steps 1-3b, `fe78107` → `458a8b3`): 16 scales in `f8_project_t.scales[16]`, `prj.key` and
`prj.scale` before song (FORMAT 8), the factory sixteen compiled in, V_SCALE (fifteenth view, no mini-map place;
the page is fields — the scale, the KEY, the twelve intervals' EN and DET in centi-semitones, drawn +SS.CC / -SS.CC),
PROJECT's SCALE field (SEL on it opens the page), SCA/SCG at the enum tail (126/127), `track_pitch` for playback
quantization, note entry quantization, and the format-7 migration. The knobs follow the page's rule (K1 the field at
the cursor, K2-K4 the next three below; PRESETS the scale, the pad's OPTION + arrows per the manual's p. 29, EDIT +
OPTION the factory reset).

**Open questions, to check on an M8:** since step 2 the transposes apply continuously, not at note start, so a TSP
or a new chain row's transpose retunes a note still ringing; and whether the M8's ARP steps the scale by *degrees*
or by *semitones snapped* (chosen for now: by semitones, each to its nearest scale note). The instrument's TRANSP
field is named SCALE+TRP (f9e159e): the M8's option gates the scale and the transpose together. This unblocks
**Hypersynth's SCALE parameter** (gap 5).

**Size:** a subsystem — data model, view, save format, note quantisation.

### 5. Engines that are absent or reduced

| engine | M8 | F8 Tracker |
|---|---|---|
| **Hypersynth** | 6-note saw chord synth: 16 chord banks, SWARM/WIDTH/SHIFT, SUBOSC, a SCALE and a 12-value Shape | **done 2026-11-25** (`IT_HYPERSYN`, `fw/core/snd/hyper.c`): seven tones of two band-limited saws, stereo WIDTH, SWARM, SHIFT, SUBOSC, CHORD from the song's sixteen banks, SCALE; mods and FX `SHF SWM WID SUB`; voices 5-8 on core 2. SHAPE added 2026-12-23: the M8's twelve by name (firmware 6.6.0), the waves F8 Tracker's own (`fw/tools/gen_hyper.py`). Not checked against an M8: those waves and SUBOSC's levels |
| **WAVSYNTH** | 9 shapes **plus 61 wave tables**, each 64 waveforms morphed by **SCAN** | the pre-6.x engine: the old `MIRROR`/`OVERFLOW` set, **no wave tables and no SCAN** (`wave_build`, `fw/core/snd/voice.c`) |
| **FMSYNTH** | 12 algorithms, 12 op shapes (incl. NOISE and the wave tables), **per-operator MOD slots** | 12 algorithms ✓, per-op MOD slots ✓ (2026-11-19), but **10 op shapes** (no SW6, no NOISE) |

**The one genuinely space-limited item:** the full 61 wave tables at full fidelity are roughly 250 KB
against 241 KB free. A reduced set, a generated set, or a subset per shape would fit; the whole thing will
not. The wave tables also **unblock FMSYNTH's wavetable op shapes**, so the two are worth sequencing
together.

(Hypersynth's SCALE was blocked on gap 4; both are done.) The rest is not blocked, but the wave tables need
flash *and* the RAM above if they are generated rather than stored.

**Flagged, unconfirmed (2026-11-23): "SYNCUSSION".** Seen in a video as an M8 drum instrument; not yet found
in the manual (v6.0.0 could not be read as text here), and it may have been a third-party or user setup
rather than an M8 engine. If it is real, compare it with DRUMSYN (twelve designed voices: MODEL / DECAY /
TONE / EXTRA / LEVEL) before building anything.

### 6. EQ — the main mix's done (`V_EQ`); per instrument and per send still to come

The M8 has a 3-band parametric EQ — LOW/MID/HIGH with gain, freq, Q and type (including allpass), and
STEREO/MID/SIDE/L/R modes — **per instrument, on the main mix, and on each of the three effect returns**,
with 128 assignable banks (manual pp.32–33).

**The main mix's is done (2026-11-19):** `prj.eq_*`, `fw/core/snd/eq.c`, the EQ page right of the effects'
(seven types including allpass, five modes), `eq_test` (37 checks). **Open:** per instrument, per send return,
and the 128 banks. An instrument's 32 B of parameters has no room for one, so per-instrument EQ means banks in
the project (the M8's way) — and each live band is filter state per voice, against a RAM budget that is at its
floor (above).

**Size:** medium — the DSP exists; the banks, their assignment, and the RAM are the work.

### 7. No rendering or export

The M8 renders a song (or stems) to a `.wav` in `/Renders`, with row range, per-track and per-effect
selection, and 16- or 32-bit output; plus "selection to sample" which can render offline.

F8 Tracker has no render, no WAV writer, no offline bounce. **Blocked** on a file/export layer (gap 2).
Note this is also the gate on "selection to sample", since F8 Tracker has no selection mode either.

### 8. Tier two — smaller, still audible

Each of these is contained; none is blocked.

- **Done 2026-11-25 — the DJ filter, the limiter's ATK / REL, SOFT CLIP, and the send effects' and DJ filter's
  commands** (the LIMITER page, `V_LIMIT`, SEL on the mixer's master row; `XMT`..`XRZ`, `DJC` `DJR` `DJT`, and
  `VCH` renamed `VMX`). The DJ filter was **broken** until then: its cutoff was a few hertz at every setting, so the
  low-pass cut everything 24-50 dB and the high-pass did nothing; it is a trapezoidal SVF now, 20 Hz-20 kHz a half,
  and `vol_test` measures its response. `XRZ` freezes the reverb (`fx_test`). Still open from this list: OTT's
  `EQM` / `EQI` (need EQ banks). **Done later the same day:** OTT TIME and COLOR (two bands), the filter types
  LP>HP / ZDF LP / ZDF HP, LIM POST:W1-W3, FMSYNTH SW6 and NOISE, the LFO's T shapes, Tracking's VEL TAKEOVER.
- ~~**DJ filter**: one type and fixed resonance.~~ The M8 has three mixed types (LP/HP, LP/BS, BS/HP),
  adjustable resonance, and the `DJC`/`DJR`/`DJT` commands. F8 Tracker's is a single state-variable filter —
  low-pass below 80, high-pass above — with `q` hard-wired per side (`0x5000` / `0x6800`,
  `master_stage`, `fw/core/seq/player.c:71-91`) and no commands at all.
- **Limiter**: fixed attack/release, no SOFT CLIP parameter (the M8 has ATK 0–100 ms, REL 4–1000 ms with
  00 = auto, and a soft-clip stage).
- **OTT**: single-band, amount only — no TIME or COLOR.
- **Filter types**: OFF / LP / HP / BP / BS only; no LP>HP, no ZDF. And no WAVSYNTH "WAV LP/HP/BP/BS"
  waveform-baked modes.
- **Limiter modes**: six of nine — no POST:W1/W2/W3.
- **LFO**: the ten base shapes, but not the ten "T" tick-rate variants; Tracking has no VELOCITY TAKEOVER.
- **Effect and mixer FX commands**: the `XMT`/`XMM`/`XMF`/`XMW`/`XMR` (ModFX), `XDT`/`XDF`/`XDW`/`XDR`
  (delay), `XRS`/`XRD`/`XRM`/`XRF`/`XRW`/`XRZ` (reverb), `EQM`/`EQI`, and the input-mixer block have no
  counterpart in F8 Tracker's enum. The effect ones depend on gap 1. Naming nit: F8 Tracker calls the ModFX volume
  `VCH` where the M8 uses `VMX`.
- **System settings — the rest of the M8's page.** The view exists now (the **System Settings View**,
  closed 2026-11-18): the theme (all sixteen palettes, one step at a time, the page's palette at once),
  the keys' note preview (on/off, its velocity, the octave) and ERASE DATA, and the M8 has more the FM-1
  cannot give: backlight dimming or off (the backlight's line is the key matrix's enable — PA2, driven low
  once at boot and never toggled, `fw/hal/fm1_lcd_hw.h` — so "on always" is hardware, not a choice), and
  no metronome / count-in / key-delay / real-time clock to offer.
- **Snapshots, bundles, templates, Live Mode's per-track cueing.** **Undo and redo are done (2026-11-23):**
  OPTION + REC / OPTION + SEL, `fw/core/ui/undo.c` — each input's changes to what its view shows (a phrase, a
  table, an instrument, the song grid with the cursor's chain and phrases, a groove, the project's settings),
  kept as byte ranges in a 6 KB history (3 KB of redo; RAM allows no more: the device's spare zone keeps its 8 KB with 2 KB over); a run of K1 turns on one cell is one step; a load or a new song clears
  it. Copy-paste exists (selection mode). **SEL + PLAY queues** the song, a chain or a phrase to take over in time
  (2026-11-21, LIVE QUANTIZE says where), the first of Live Mode; per-track start/stop and cueing several tracks
  are not. The M8's **snapshot** (a temporary copy of the whole song, saved and recalled from the mixer) is
  open: the song is 92 KB and RAM has about 2 KB to spare after undo, so it would live in the flash.

## Dead code: values the UI writes and nothing reads

These are bugs, not gaps, and they share a shape worth watching for — a field that is stored, drawn,
defaulted, and never consumed. Three were found and fixed (`FX_COUNT` mid-enum, `B_OPTION` declared past
`B_COUNT`, `FX_HOP`'s dead row — see *Closed since the survey started*). One more is live, re-verified
against HEAD on 2026-11-16:

- (**FMSYNTH's MOD1–4** are no longer dead, 2026-11-19: each operator has the M8's two MOD slots, routing one
  of MOD1–4 to its LEV, RAT, PIT or FBK, and `mods_test` checks all four. The same sweep found and closed the
  rest of this shape on the MODS page: DRUMSYN's PITCH/FINETUNE and its engine four, MOD AMT and MOD RATE on
  every engine, and WAVSYNTH MIRROR from 80 up. **`fw/tests/run_mods.sh` is the guard against this shape for
  modulation now** — every destination the page offers, on every engine, must change the sound.)
- (**`prj.quantize`** is no longer dead, 2026-11-23: it is the M8's LIVE QUANTIZE, where a queued SEL + PLAY
  takes over — `00` the playing chain's end, else every that many steps; `player_test` checks both.)
(The third — the sixteen themes — is no longer dead: the **System Settings View**'s THEME field steps
  all sixteen, `g_theme` applied at once and the choice kept in the settings' record. Closed 2026-11-18.)

All three are small fixes, and all three are user-visible lies — the UI offers a control that does
nothing, or a look the user cannot ask for.

## Closed since the survey started (2026-11-14 → 16)

Things that were gaps and are not any more, with what proves them. Recorded so the list above is not
re-lit from scratch:

| closed | what | evidence |
|---|---|---|
| 2026-11-16 | **MIDI IN** — clock-locked sync, transport, song position, per-track note input (F8 Tracker as a sound module), MIDI note recording with DEL/KIL | `player_test.c` (37 checks + 1138 scripted MIDI messages): a 250 BPM clock driven into a 120 BPM song for 2 s must give more than 24 steps where the song's own tempo gives about 16, so the test cannot pass by ignoring the clock; START/STOP/CONTINUE with the position surviving the pause; SPP 64 lands track 1 on song row 4 |
| 2026-11-16 | **The FX command set** — RND, RNL, ARC, RTO, RMX, TBX were `break`-only stubs and all six run now; SNI and TBC were deleted as not-M8 commands | `M8_FEATURES.md` records the set; `flow_test` sweeps every id through name/description tables |
| 2026-11-16 | **Three shipping command-table bugs** — `FX_COUNT` parked mid-enum (`f8_cmd_name` said `---` for 93 of the 123 real ids and a wrong name for six more), `B_OPTION` declared past `B_COUNT` (the OPTION button did nothing at all), `FX_HOP`'s dead row | `flow_test` sweeps every id; `ui_test` (the help popup's tallest page is 19 rows against its 20-row budget) |
| 2026-11-16 | **DRUMSYN** — Felucca's twelve designed drum voices, replacing F8 Tracker's own eight models (which hard-clipped 25% of every tonal hit) | all twelve render and ring out (`drum_models_test` covers eight; measured by hand 2026-11-16 across twelve: peaks 9,826–20,592 of 32,767, so none clips today); `drum_test`, `drum_key_test` |
| 2026-11-15 | **The master stage is real DSP** — DJF, LIM and OTT in the render path, plus MIX | `player.c:60-120` `master_stage`; `vol_test` (limiter peak 17226, OTT's floor moves 25692 → 22732) |
| 2026-11-15 | **Stereo metering and the fader taper** — per-channel held-and-falling meters, and the M8's −0.24 dB/click taper in place of a linear gain that spent 58% of the travel inaudibly | `vol_test` pins every step between −0.40 and −0.10 dB and no silent value |
| 2026-11-15 | **The mixer page** — the M8's layout with the scope, bars, sends and master block, and a cursor that actually moves (its old `mixer_move` was not invertible: 21 of 45 moves did not return) | `ui_test`; all 15 cells × 4 directions verified |
| 2026-11-15 | **The mini-map, the pad's button cluster, the FX help screen** — the map is generated from the navigation graph, the pad is OPTION/EDIT/SHIFT/PLAY, the help is the M8's full-screen list | `ui_minimap_ok` asserts every graph move is one map step |
| 2026-11-29 | **Levels and the send effects, heard on headphones**: the keys' voice takes the cursor's track's fader (it was 0 dB whatever the mixer said); DRUMSYN's LEVEL goes over whole (80 was halved to 64, 4 dB under Felucca's design: a kick 8 dB under a HYPERSYN chord and the KIT; now 6 dB up); the chorus moves (5 ms + up to 6, from 0.25 Hz: at FREQ 20 / DEPTH 40 it swung a quarter of a cent, a static comb), the flanger sweeps 0.2-5 ms and the phaser's notches 2 kHz-200 Hz with DEPTH, its wet the swept less the dry (it swept 11 kHz and up and its wet carried half the dry: a tone moved 0.1 dB), both from 0.125 Hz; the reverb works 18 dB under the mix with a soft knee at its lines' top (a chord sent near FF, or a few instruments lower, clipped inside the loop), quantised once a trip and toward zero so a tail reaches silence (DECAY C0's stuck at -57 dBFS, FF's at -52, and never went idle), SHIMMER added with the feedback held under .97 / (1 + it) (from SHIMMER 30 at a long DECAY it ran away, held at -6 dBFS for ever), and XRZ rounding to nearest (holds within 1-3 dB over 20 s; it grew 14 dB before) | `flow_test` (a key silent with its track's fader at 00), `fx_test` (a 700 Hz tone beside its dry swings over 6 dB under the flanger and the phaser: 17 / 29 dB, 8.5 / 0.1 at HEAD), `hyper_test` (DRUMSYN at LEVEL 40 is 3ba5819's render bit for bit), `fx_test` (re-derived: the worst case bounded under the network's ceiling and no longer growing; a chained wet lights the reverb in any block, not the last), `player_test` (the chorus's smoothness against the note at DRY FF -- it never caught the old newer-neighbor read, at HEAD either) |
| 2026-11-23 | **Undo / redo** (OPTION + REC / SEL), **LIVE QUANTIZE** wired to the queue, the drum tests made real and run, DRUMSYN and MIDI IN documented | `ui_test` (K1 runs, key notes, an instrument field, a song cell's delete, a new song), `player_test` (QUANTIZE 04 and 00), `run_drum_models.sh` (12 voices, none at full scale) |
| 2026-11-23 | **The instrument's mixer and the sends**: PAN's law (it went negative past the middle), sends taken before DRY, the chorus's and the reverb's reads toward the older frame, the reverb's two sides balanced (within 0.2 dB over two octaves), and edits reaching a sounding note | `player_test`: PAN 00/40/80/FF, every send at DRY 00, the chorus's smoothness, the reverb's balance, PAN / AMP+LIM / DEL under a held note |
| 2026-11-21 | **Groove view** (over PHRASE; PPQ fixed at 24 for now), **SEL + PLAY queues** the song, a chain or a phrase, envelopes end their voices, a phrase-view key releases its note | `ui_test`, `player_test` |
| 2026-11-18 | **System Settings View** — the M8's page as the FM-1 can give it: THEME (all sixteen palettes, stepped, the screen's at once), the keys' note preview (KEYS on/off, KEYS VEL, KEYS OCT — applied at once, the preview silent or loud accordingly), ERASE DATA (the M8's factory reset: every project slot and library block wiped, the settings to factory), and ABOUT. Two GLOs from anywhere reach it (the second from PROJECT, where the first leads; GLO or HOME comes back). The record lives at 0xFD000 in two 4 KB blocks, power-cut safe across every write and firmware update (it is outside the image's range), out of the projects' files: `settings_test` (28 checks: defaults, cycle, a cut at each of the four writes, three corruptions, the clamp of a wider record, the flush's 300 ms / 2 s cadence) + `flow_test`'s settings section (theme/keys through the knobs, a power-on keeping them, the wipe, a factory power-on after) |
| 2026-11-16 | **The three send effects' DSP** — ping-pong delay with TIME in beats, an eight-line FDN reverb with a shimmer that measures an octave up, and ModFX; the send bus in the render path. Six defects came out of running it for the first time: a Hadamard scale that overflowed int32, the reverb's feedback table read as Q15 where it was built as Q16 (loop gain 1.13, so a tail that slammed its own clamp), fractional reads interpolating toward the *newest* sample (a leak: a click answered at frame 1 as well as at 743), the shimmer walking backwards through the tail instead of at twice the rate, a `beat_q8` multiplied by 24 twice (every TIME clamped to 650 ms), and a `_Static_assert` the device compiler refused, which is why none of it had ever been built | `fx_test`, 55 checks under ASan+UBSan: echo timing and channel, FB bounded, tail monotonic in DECAY and SIZE, DEPTH does something, WIDTH 00 mono, 2f appears only with SHIMMER, and a note's send heard after its voice is gone |

**Closed 2026-11-23:** `drum_models_test` covers all twelve voices and fails any whose own engine output reaches full scale (knobs at 80 and both ends, a low and a high note); it and `drum_key_test` have runners (`run_drum_models.sh`, `run_drum_key.sh`). The findings, as they were:

**Housekeeping, not a gap — the drum tests are weaker than they look.** Three findings, all verified
2026-11-16:

- `drum_models_test.c:29` loops `m < 8`, so **four of the twelve voices are rendered by no test**. Raising
  the bound to `DRUM_TYPE_COUNT` covers them; measured that way, all twelve sound (peaks 9,826–20,592 of
  32,767 — nothing clips today).
- **Nothing in the suite asserts a drum does not clip** — no `clip`, `32767` or saturation check exists in
  any test file. That is exactly the defect the old engine shipped with (25% of every kick, tom and cowbell
  came out a square wave), and it passed then for the same reason: the test only asked "is there sound".
  One assertion per model — `peak < 32767`, or `samples_at_full_scale == 0` — closes it.
- `drum_models_test.c` and `drum_key_test.c` have no `run_*.sh` and so are not run by the suite at all.

All nine existing runners pass as of 2026-11-16 against HEAD: flow, player, ui, save, vol, render, sampler,
drum, fx.

## Docs drift: the user-facing pages are behind the firmware — **closed 2026-11-23** (DRUMSYN and MIDI IN in README / QUICKSTART)

Not gaps in the product, but the same kind of lie: the printed help does not mention things that work.
Checked 2026-11-16, all three verified by grep:

- **DRUMSYN is undocumented.** `README.md:9` lists the voices as "WAVSYNTH, FMSYNTH, SAMPLER, MIDI OUT,
  MACROSYN" and `QUICKSTART.md:76` says "K1 on TYPE picks WAVSYNTH, FMSYNTH, SAMPLER, MIDI OUT or
  MACROSYN" — both list five of the six (`IT_COUNT` is 7 with `IT_NONE`, `fw/core/seq/model.h:40`). Its page
  (MODEL / DECAY / TONE / EXTRA / LEVEL, twelve types) appears in no user doc, even though it is the engine
  most drum work now goes through. (`README.md:42` credits Felucca for it, so the file knows it exists — the
  feature lists did not catch up.)
- **MIDI IN is undocumented.** `QUICKSTART.md` explains MIDI OUT (§ "MIDI OUT") and CLOCK OUT and then
  stops: no SYNC IN, no record channel, no mention that PROJECT + SHIFT+UP opens a MIDI page (the view enum
  has `V_MIDI`, `fw/core/ui/ui.c:27`). A user cannot discover from paper the round trip the firmware now
  does.
- `QUICKSTART.md:78`'s "thirteen drum hits" for SAMPLER is **correct**, incidentally, and should not be
  "fixed": `SMP_COUNT` is 14 = thirteen single hits + `KIT` (`fw/core/snd/samples.h`; `BREAK`, a drum loop, was
  removed 2026-12-23 and its number, 14, stays empty).

These are thirty lines of prose, and they are what makes the closed gaps above visible to anyone who has
not read this document.

## Where F8 Tracker is not behind

Worth recording so the list is not read as one-sided:

- **DRUMSYN is an F8 Tracker addition.** The M8 has no DrumSynth engine — its instrument types are Wavsynth,
  Macrosynth, Sampler, FM Synth, Hypersynth, MIDI Out and External Instrument. F8 Tracker's DRUMSYN (Felucca's
  twelve voices) is *beyond* the M8, so "kit mode" is not a gap. If anything F8 Tracker is ahead here.
- **MACROSYN is complete** — all 47 Braids models, with TIMBRE / COLOR / REDUX / DEGRADE, a superset of the
  44 the manual lists.
- **The modulation slot types match** (AHD, ADSR, Drum, LFO, Trig, Tracking).
- **All fifteen sampler play modes match.**
- **The track / send / master structure matches**: eight tracks, per-track volume, three sends and returns,
  MIX / LIM / DJF / OTT in the project — and the fader taper is already the M8's (0 dB at FF, −60 dB at 01).
- **The sample rate matches** (44.1 kHz), so nothing here is a rate problem.
- **Firmware update over USB works** (the browser installer and the M-UPGRADE protocol).

## Two hardware limits worth knowing

- The FM-1's **only ADC is the master pot and the battery divider** (`fw/hal/fm1_adc.h:16`:
  `FM1_ADC_BATT`, `FM1_ADC_MASTER`). The TRS jack is **MIDI IN only**, and USB audio is a producer. So
  line-in, USB audio in, a microphone, the External Instrument's audio return, and sample-editor
  *recording* are **hardware-blocked**, not merely unbuilt. This is also why "External Instrument" is not
  on the list of things to build: there is no audio return path to filter and amp.
- **No card slot** (confirmed 2026-11-16), so there is nowhere for user samples, song files or renders to
  live. Same section: gap 2.

## `M8_FEATURES.md` is not a reliable checklist

It has been corrected for the FX command set, and it now points here, but its *Menu Navigation* and
*System Features* halves still tick boxes for things that do not exist: the **EQ Editor**, the **File
Browser**, **Song Template**, **Bundles**, **USB Drive Mode**, the **Sample Editor**, **Song Snapshots**,
the **MIDI Mapping View** and **Live Mode** (F8 Tracker has LIVE REC and mute/solo, which are not it). Its PROJECT line also claims SCALE,
which belongs to gap 4. It mislabels some M8 semantics (RET, TBX, TIC) and once called DRUMSYN an M8
feature. Treat its checkmarks as "a byte or a label exists", not as "the behavior exists". `PLAN.md` is the more
accurate record of the repo, and the commit messages carry what each change found (`MEMD.md`, when a developer has
it beside this checkout, is the running log of it all).

## Suggested order

**Decided 2026-11-16: MIDI IN first, then DSP.** Both are done — MIDI IN on 2026-11-16 (gap 3) and the
send effects' DSP the same day (gap 1), with their **Effect Settings page** (`V_FX`) the same day too,
so the DSP no longer only ever runs on its defaults.

1. ~~**Wire up MIDI IN.**~~ **Done** — see gap 3.
2. ~~**The send effects (DSP).**~~ **Done 2026-11-16** — see gap 1. It was written fresh rather than ported,
   and the delay is 650 ms rather than "several seconds" because the pool has 241 KB of its 392 KB spoken
   for. ~~The Effect Settings screen~~ **done the same day** — `V_FX`, reached with FX from the mixer.
3. ~~**The last dead read.**~~ **Done 2026-11-23** (LIVE QUANTIZE). `prj.quantize` — small, it takes a lie out of the box. (`FP_MOD` went
   2026-11-19: FMSYNTH's operator MOD slots.)
   (The third, the themes, went with the **System Settings View**, closed 2026-11-18.)
4. ~~**Scales**~~ **done** (gap 4), then ~~**chords and Hypersynth**~~ **done 2026-11-25** (gap 5).
5. **MIDI CC mapping** and the rest of the M8's MIDI-in surface (gap 3's note: one dispatch case, a mapping
   table, a view).
6. Then the contained wins: DJ filter type/resonance, limiter ATK/REL/soft clip, OTT bands, filter types,
   the missing FX commands, snapshots and undo.
7. ~~**Housekeeping, whenever convenient:**~~ **Done 2026-11-23.** the drum tests (a `m < 12` bound, a no-clipping assertion, two
   runner scripts — see *Closed since the survey started*), and bringing `README.md` / `QUICKSTART.md` up to
   date (DRUMSYN and MIDI IN are both missing from them — see *Docs drift*).
8. **RAM before anything that holds state** (2026-11-25): the spare zone is at its floor, so MIDI mapping,
   per-instrument EQ, generated wave tables and snapshots each need room bought first (the screen strip is the
   one large, cheap source; see *the budget*).
9. **Deferred, not queued:** the filesystem/sampling tier (no card slot — see gap 2), and with it
   render/export. Revisit only as the USB-C question.
