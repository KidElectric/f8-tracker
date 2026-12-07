# F8 Tracker: WAV from a USB drive (planned 2026-11-23)

The ask: put a `.wav` on a USB flash drive, plug it into the FM-1's USB-C (through a **powered** dongle), and
have F8 Tracker stream it -- and first, **a test of reading speed / streaming**, to know whether it can work at all.

This is separate from the sample bank (`PLAN.md`, DIRTYVAVE F8 Tracker): the bank is samples written into the
FM-1's flash over SysEx from the page; this is the FM-1 reading a drive *itself*, with no computer.

## What has to be true (none of it is known yet)

F8 Tracker today is only ever a USB **device** (`fw/hal/fm1_usb.h`: "USB0 full-speed device controller"). To read a
drive the FM-1 must be the **host**. Four questions, each a possible stop:

1. **Can the controller be a host?** The SIE is MUSB-style (`fm1_usb.h`: "SIE (MUSB byte map)"); MUSB cores
   have a host mode (DEVCTL's session bit, host-side CSRs). The JieLi AC79 SDK (`AC79_SDK`, which the build
   already reads for its packaging) is the place to look: the chip family ships in "story" players
   (`fm1pkg_make.py`'s PID `AC791N_STORY`) that play from U-disks, so a host driver is likely there to read --
   registers and sequence only, nothing linked in (F8 Tracker is bare metal on its own HAL).
2. **Is the board wired for it?** The FM-1's USB-C is a sink (it is powered by the port). A host must give the
   drive power: hence the **powered dongle** (a powered USB hub, or a C-to-A adapter plus a self-powered
   drive). Whether the dongle passes data with the FM-1 not presenting the CC pull-up a host normally does is
   empirical -- several dongle types get tried (a plain C-to-A OTG adapter, a powered USB-A hub behind it, a
   USB-C hub with PD-in).
3. **Is full speed fast enough?** The controller is full speed (12 Mbit/s): a drive over mass storage gives
   roughly 0.6-1 MB/s. A 44.1 kHz WAV needs 88 KB/s mono 16-bit, 176 KB/s stereo: on paper 4-10x headroom.
   The real question is the **worst-case latency**: flash drives stall (wear levelling, a page program) for tens
   of milliseconds, sometimes more.
4. **Is there RAM to ride out a stall?** This is the likely blocker. The spare zone has about 1.4 KB over its
   8 KB floor once the scales are in; 50 ms of stereo is 8.8 KB. Places RAM can come from, to measure: the USB
   *device* side's buffers (the audio-out ring, the SysEx ring -- unused while the port is a host, so a union
   with the stream's buffer costs nothing); the undo journal (6 + 3 + 3 KB, which could be lent to the stream
   while it plays); playing mono or 8-bit.

## Phase 0 -- read before building (no device risk)

- The AC79 SDK's USB host code: mode switch, connect detection, reset, control transfers, bulk IN/OUT,
  the registers `fm1_usb.h` does not yet name. Written up in `specs/` style next to `fm1_usb.h`'s.
- What the FM-1's port does with CC and VBUS (from the board, the ptfm `specs/hardware.md` notes, a meter).
- The RAM the device-side USB buffers hold (the build's map: the union's size).
- **Go / no-go**: if the SDK has no host mode for this USB0, stop here and say so.

## Phase 1 -- the test the user asked for: USB DRIVE TEST

A tool on the SETTINGS page beside CPU TEST, **opt-in and temporary**. No filesystem: raw sectors only.

- **Safety first.** The port is a host only while the test runs; leaving the test, or any restart (the power
  switch, the watchdog, a crash), puts it back to a device. **Never a host at boot**, so the install page can
  always reach the FM-1. While it is a host there is no USB MIDI, no USB audio, no install (the screen says so).
  A 60-second limit ends the test by itself.
- **What it shows, step by step** (each line PASS / FAIL with its number, so a photo of the screen is the
  report): VBUS present; a device attached; enumerated (VID:PID, class 08 / subclass 06 / protocol 50 = mass
  storage, bulk-only); INQUIRY (vendor, product); READ CAPACITY (size); **sequential read** of 4 MB in 512 B,
  4 KB and 16 KB requests -> KB/s each; **2000 random 4 KB reads** -> mean, 99th percentile and worst latency
  (ms); **a streaming rehearsal**: 30 s of reads paced at 176 KB/s into a ring of the size the RAM allows, the
  number of underruns and the deepest the ring ran.
- **The verdict line**: STREAM STEREO OK / MONO ONLY / NO (a stall longer than the ring holds).
- Tests: host tests of the mass-storage layer (command and status wrappers, SCSI replies, a stall, a
  disconnect mid-read) against a fake drive; the register sequence can only be tried on the FM-1.
- `fw/build.sh` for the RAM check, as always.

Only if Phase 1 says OK (or MONO ONLY) does the rest happen.

## Phase 2 -- FAT32 and WAV, read only

- **FAT32 only** (drives up to 32 GB formatted FAT32; exFAT is larger and patent-encumbered, NTFS out): read
  only, one open file, the root folder (and one level of folders), long names shown truncated. A small reader
  of F8 Tracker's own, no library.
- **WAV**: PCM 16-bit (and 8-bit, 24-bit truncated), mono or stereo, any rate (played at its rate through the
  sampler's own resampling); `data` found past other chunks; cue markers read as slices.
- A **DRIVE** page (or the SAMPLER's SAMPLE field going past the bank to the drive's files): the list, its
  sizes and lengths.
- Tests: host tests on FAT32 images made by `mkfs.fat` (fragmented files, long names, a full root folder) and
  WAVs of each kind.

## Phase 3 -- streaming into the SAMPLER

- A drive file is one more entry in the SAMPLER's index space (after the bank's: `PLAN.md` step 2b), played
  **forward only**: FWD and FWD LOOP (a loop is a seek back, refilled ahead of time), START/STA as a seek.
  Reverse, ping-pong, the oscillator modes and slices-out-of-order need random access a stream cannot promise
  -- those modes say NOT ON A STREAM.
- **One stream** first (a stereo pair = one stream), two if Phase 1's numbers allow. The main loop fills the
  ring from the drive; the audio reads it; an underrun plays silence and counts (the counter on the SETTINGS
  page).
- Pitch up reads faster: a note above the stream's headroom is clamped (and says so), never stalls the audio.
- The drive pulled out: the stream stops silently, the song plays on.

## Phase 4 (may be the better prize) -- import from the drive into the bank

Copying a WAV from the drive into the flash sample bank on the FM-1 itself (encoded to ADPCM there) needs no
streaming deadline at all -- only Phase 1's enumeration and Phase 2's reading. If Phase 1 says streaming will
not fit in RAM, this is still worth having.

## Order and checkpoints

Phase 0 (a write-up and a go/no-go) -> Phase 1 (a device build to try; the user runs it with their drives and
dongles and sends the screen) -> decide -> Phase 2 -> Phase 3 or Phase 4.
