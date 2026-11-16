# FM-8 against the M8: the remaining gaps, ranked

A survey of what the M8 does that FM-8 does not, made 2026-11-16 against the M8 operation manual
(v20260421), Dirtywave's `changelog.txt` (1350 lines back to V1.0.3; the M8 is at 6.6.4) and the tree.
It exists to answer one question: what is worth building next, and what is it blocked on.

## How to read this

The **FM-8 side** is checked against the code and cited `file:line`. The **M8 side** is a reading of the
manual and the changelog; the inventories are confident but were not re-checked line by line, so treat a
specific parameter range or FX command list as a lead rather than as gospel.

Three claims in this document were verified by hand rather than taken from the survey that raised them,
because they carry the ranking: the flash budget, the absent effects, and the dead FM MOD macros. Two
earlier surveys got the budget wrong (see below), which is why it is stated first.

**Not in this document:** the FX command set. That was surveyed and finished separately (`M8_FEATURES.md`
now records it), including the two commands — SNI and TBC — that turned out not to be M8 commands at all.

## First, the budget: there is room

```
image 332616 B of 577724 (245108 B left: FWS's free part, the room to grow)
```

**245 KB free, about 42%** (`build/fw/ptfm.bin`; `BODY_LEN` in `fw/tools/build.py:69`). The build fails
the link if the body outgrows its room, so this is enforced, not incidental.

Two surveys independently concluded these gaps are "flash-blocked" — one put the headroom at ~4 KiB, the
other sized the image at 578 KB. Both read `build/fw/app.bin`, which is **the slot padded to its full
length with `0xFF`**, not the image. The caveat matters because it changes the answer: a filesystem, a
scale model and a WAV writer all fit. Only one item below is genuinely too big for the current budget
(the full wave-table set), and it is called out where it appears.

## The gaps

### 1. The three send effects have no DSP — the largest single gap

The M8 has three global sends — **ModFX** (chorus/phaser/flanger/comb), a ping-pong **Delay**, and a
**Reverb** with shimmer — each with input EQ, plus per-instrument send levels and three return volumes
(manual pp.36–37, and the mixer section).

FM-8 has **all of the plumbing and none of the processing**. Per-instrument send fields (`cho`, `del`,
`rev`, `fw/core/seq/model.h:67`), the FX commands that set them, the return volumes (`prj.vol_cho` /
`vol_del` / `vol_rev`, written at `fw/core/seq/player.c:434-436`, edited by the UI at `fw/core/ui/ui.c:501-503`)
and the mixer fields all exist. A grep for reverb/chorus/delay/flanger/phaser/comb/allpass **processing**
across `fw/core/snd/` and `player.c` returns nothing but those names. `PLAN.md` says it: *"the sends
exist, nothing processes them."*

**Size:** a subsystem — three DSP blocks, a send bus in the render path, delay-line memory in the pool,
and an Effect Settings screen. **Not blocked**, and unusually for this list there is a **porting lead in
the family**: the sibling PT/FM firmware runs REVERB / DELAY / CHORUS / DJFILTERS stages, and
`fw/device/app.ld` already reserves room for "the effects' object". The tight item is delay-line RAM
(a few seconds of stereo delay is hundreds of KB); the reverb and ModFX are small.

### 2. There is no filesystem, and no card slot to put one on — **deferred**

> **Settled 2026-11-16: the FM-1 has no card slot.** So this whole tier is not "unbuilt", it is
> **out of reach on this hardware**, and it is deferred rather than pending. The one path worth
> revisiting later — after FM-8 is solid without much sampling — is whether a USB-C drive (the device
> is a USB peripheral today; MSC would make it a mass-storage *device*) could serve some of it in some
> contexts. That is a large effort and a question of its own.

FM-8 stores songs and instruments in **fixed flash slots** — 22 project slots and a 120-slot instrument
library (`fw/core/store/save.c`), opened as a flat list from the SAVE button. The M8's storage model is a
microSD card, and everything downstream of it is absent here: songs and samples **as files**, the **file
browser**, **bundles**, **song templates**, **USB drive (MSC) mode**, **render/export to WAV**, and the
**sample editor**. `app_sysex()` is still the "project transfer over SysEx: later" stub.

Two consequences worth stating plainly, since they remove work from the list rather than adding it:

- **Sample loading, recording and the sample editor are not gaps to close.** Without a card there is
  nowhere for user samples to live, and the FM-1 has no audio input either (see the hardware limits
  below), so recording is doubly out. FM-8's fifteen built-in samples in flash are the sample story
  here, and the SAMPLER's play modes are already complete.
- **Render/export to a file** has nowhere to write. It would become reachable only alongside the USB-C
  question above.

Everything else on this list needs no card and no filesystem, which is why the ranking below does not
begin here.

### 3. MIDI IN — **done 2026-11-16** (sync, sound module, note recording)

`plat_midi_rx` existed, implemented on both ports, and nothing in `fw/core` called it: FM-8 was MIDI-**out**
only. It is wired up now — clock/transport/song-position in, per-track MIDI note input (FM-8 as a sound
module), and MIDI note recording into a phrase. A MIDI settings page on PROJECT (SHIFT+UP) holds it, all of
it starting off. See the entry in `MEMD.md` for the mechanisms; the clock is *locked* to the incoming clock
rather than following its tempo, which is what keeps the rows on the beat over minutes.

Still open on this side, and deliberately so: **MIDI CC mapping** (the M8's MIDI Mapping view, up to 128
CC-to-parameter mappings learned with OPTION) was not in this round. MIDI **program change and CC in** for
anything other than the track instrument are likewise not read yet.

### 4. Scales — no model at all

The M8 has a Scale View (manual pp.28–29): up to 16 project scales plus factory scales, a global key,
per-interval enable and detune, and per-track override; scales quantise transpose, note entry, ARP and
more, and drive the `SCA`/`SCG` FX commands.

FM-8 has **nothing** — no `scale` member in `fm8_project_t`, no Scale view, no `SCA`/`SCG` in the FX enum.
This is the same missing subsystem that blocks **Hypersynth's SCALE parameter** (gap 5).

**Size:** a subsystem — data model, view, save format, note quantisation.

### 5. Engines that are absent or reduced

| engine | M8 | FM-8 |
|---|---|---|
| **Hypersynth** | 6-note saw chord synth: 16 chord banks, SWARM/WIDTH/SHIFT, SUBOSC, a SCALE and a 12-value Shape | **absent** — not in the instrument enum at all |
| **WAVSYNTH** | 9 shapes **plus 61 wave tables**, each 64 waveforms morphed by **SCAN** | the pre-6.x engine: the old `MIRROR`/`OVERFLOW` set, **no wave tables and no SCAN** (`wave_build`, `fw/core/snd/voice.c`) |
| **FMSYNTH** | 12 algorithms, 12 op shapes (incl. NOISE and the wave tables), **per-operator MOD slots** | 12 algorithms ✓, but **10 op shapes** (no SW6, no NOISE) and **no per-op modulation slots** |

**The one genuinely space-limited item:** the full 61 wave tables at full fidelity are roughly 250 KB
against 245 KB free. A reduced set, a generated set, or a subset per shape would fit; the whole thing will
not. The wave tables also **unblock FMSYNTH's wavetable op shapes**, so the two are worth sequencing
together.

Hypersynth's SCALE is blocked on gap 4; the rest is not blocked.

### 6. No EQ anywhere

The M8 has a 3-band parametric EQ — LOW/MID/HIGH with gain, freq, Q and type (including allpass), and
STEREO/MID/SIDE/L/R modes — **per instrument, on the main mix, and on each of the three effect returns**,
with 128 assignable banks (manual pp.32–33).

FM-8 has nothing. The only trace is a dim grey `"EQ"` label painted in the mixer (`fw/core/ui/ui.c:842`);
there is no EQ slot in `fm8_inst_t` and no bank in the project. A word-boundary grep for `EQ` across
`fw/core` finds only that label and comments.

`M8_FEATURES.md` marks an "EQ Editor View" as implemented. It does not exist.

**Size:** medium-large — a biquad bank, the banks, a page, save format. Not blocked.

### 7. No rendering or export

The M8 renders a song (or stems) to a `.wav` in `/Renders`, with row range, per-track and per-effect
selection, and 16- or 32-bit output; plus "selection to sample" which can render offline.

FM-8 has no render, no WAV writer, no offline bounce. **Blocked** on a file/export layer (gap 2).
Note this is also the gate on "selection to sample", since FM-8 has no selection mode either.

### 8. Tier two — smaller, still audible

Each of these is contained; none is blocked.

- **DJ filter**: cutoff only. The M8 has three mixed types (LP/HP, LP/BS, BS/HP), adjustable resonance, and
  the `DJC`/`DJR`/`DJT` commands. FM-8 has a fixed `k` per side and no type or commands
  (`master_stage`, `fw/core/seq/player.c`).
- **Limiter**: fixed attack/release, no SOFT CLIP parameter (the M8 has ATK 0–100 ms, REL 4–1000 ms with
  00 = auto, and a soft-clip stage).
- **OTT**: single-band, amount only — no TIME or COLOR.
- **Filter types**: OFF / LP / HP / BP / BS only; no LP>HP, no ZDF. And no WAVSYNTH "WAV LP/HP/BP/BS"
  waveform-baked modes.
- **Limiter modes**: six of nine — no POST:W1/W2/W3.
- **LFO**: the ten base shapes, but not the ten "T" tick-rate variants; Tracking has no VELOCITY TAKEOVER.
- **Effect and mixer FX commands**: the `XMT`/`XMM`/`XMF`/`XMW`/`XMR` (ModFX), `XDT`/`XDF`/`XDW`/`XDR`
  (delay), `XRS`/`XRD`/`XRM`/`XRF`/`XRW`/`XRZ` (reverb), `EQM`/`EQI`, and the input-mixer block have no
  counterpart in FM-8's enum. The effect ones depend on gap 1. Naming nit: FM-8 calls the ModFX volume
  `VCH` where the M8 uses `VMX`.
- **System settings view**: no backlight / metronome / count-in / note-preview / key-delay settings, and
  no real-time clock or file date.
- **Snapshots, undo, copy-paste, bundles, templates, live-mode cueing**: all absent. Snapshots and undo are
  the two that need no new subsystem.

## Dead code: values the UI writes and nothing reads

These are bugs, not gaps, and they share a shape worth watching for — a field that is stored, drawn,
defaulted, and never consumed. Three were found and fixed this session (`FX_COUNT` mid-enum, `B_OPTION`
declared past `B_COUNT`, `FX_HOP`'s dead row). Two more are live:

- **FMSYNTH's MOD1–4 macros do nothing.** `FX_FM1`–`FX_FM4` store them (`fw/core/snd/voice.c:857`), the UI
  edits them (`fw/core/ui/ui.c:369-372`) and the model defaults them — but `render_fm` reads only RATIO,
  LEVEL, FB and SHAPE from each operator (`voice.c:379-395`). `FP_MOD` never appears in the render path at
  all. Four knobs on the FMSYNTH page are inert.
- **`prj.quantize` ("LIVE QUANTIZE") is set and never read.** Written by the project view
  (`fw/core/ui/ui.c:493`), declared at `fw/core/seq/model.h:104`, and the player has no quantise logic.

Both are small fixes. Both are also user-visible lies — the UI offers a control that does nothing.

## Where FM-8 is not behind

Worth recording so the list is not read as one-sided:

- **DRUMSYN is an FM-8 addition.** The M8 has no DrumSynth engine — its instrument types are Wavsynth,
  Macrosynth, Sampler, FM Synth, Hypersynth, MIDI Out and External Instrument. FM-8's DRUMSYN (Felucca's
  twelve voices) is *beyond* the M8, so "kit mode" is not a gap. If anything FM-8 is ahead here.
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

It has been corrected for the FX command set, but its other halves still mark capabilities as implemented
that do not exist: the **EQ Editor**, the **File Browser**, **Song Template**, **Bundles**, **USB Drive
Mode**, the **Sample Editor**, and **Song Snapshots**. It also mislabels some M8 semantics (RET, TBX, TIC)
and calls DRUMSYN an M8 feature. Treat its checkmarks as "a byte or a label exists", not as "the
behaviour exists". `MEMD.md` and `PLAN.md` are the more accurate record.

## Suggested order

**Decided 2026-11-16: MIDI IN first, then DSP.** MIDI IN is done; DSP is next. Neither needs a card.

1. ~~**Wire up MIDI IN.**~~ **Done** — see gap 3.
2. **The send effects (DSP).** The single largest musical gap. Several sibling FM-1 projects in
   `../` are the place to draw the implementations from — PT/FM runs REVERB / DELAY / CHORUS / DJFILTERS
   stages and `fw/device/app.ld` already reserves room for "the effects' object"; `ChoralRootFM1/`,
   `Felucca/`, `sloop-fm1/` and `hortator/` are the same hardware family and worth mining for the
   Delay/Reverb/ModFX blocks. Sequence the Effect Settings screen with it.
3. **Fix the two dead-code reads.** Small, and both remove a lie from the UI.
4. **Scales**, which also unblocks Hypersynth's SCALE.
5. **MIDI CC mapping** and the rest of the M8's MIDI-in surface (gap 3's note).
6. Then the contained wins: DJ filter type/resonance, limiter ATK/REL/soft clip, OTT bands, filter types,
   the missing FX commands, snapshots and undo.
7. **Deferred, not queued:** the filesystem/sampling tier (no card slot — see gap 2), and with it
   render/export. Revisit only as the USB-C question.
