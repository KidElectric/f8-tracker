# Version history

What each version of F8 Tracker adds and fixes. Update from [the installer](https://kidelectric.github.io/f8-tracker/#install)
or The Firmware Hub: your songs, samples and settings are kept.

## 0.1.8 (2027-01-01)

**Take a song to Ableton Live**
- PROJECTS has **ABLETON** beside each saved project: it downloads the song as a Live Set, for Live 12.1 or later, Intro
  included.
- Each F8 track is in the Set twice: as sound, the way the FM-1 plays it, and as notes on a muted MIDI track.
- Drums and sliced samples play in a Drum Rack, each pad a recording of that F8 sound. A sample played at several pitches
  is in a Simpler. Synths play one of Live's.
- The Arrangement has the whole song, the Session view a scene for each different row, and a mix comes beside the Set as a WAV.

The export is all in the web page, so it works with an FM-1 on 0.1.7 too. On the FM-1 itself, nothing else has changed.

## 0.1.7 (2026-12-29)

**Changed shortcuts**
- Performance mode has one shortcut on every page: hold SEL, or the pad's SHIFT, and press the keys' switch (the last black key). In a phrase, that pair used to switch recording.
- SHIFT + REC turns recording on and off, from any page, and records a performance in performance mode. Holding REC in a
  phrase or in performance mode still does it.

**Samples**
- Only what changed is sent: adding or renaming one sample no longer sends the whole bank again.
- Fixed: a sample edited on the page (trimmed, normalized, cut again) showed as MISSING in the instruments that used it.
- Slice points can be deleted, slice 00 included, so a slice that starts on noise can go.
- TRIM has START and STOP handles with their times.

**The web page**
- Fixed: SAMPLES and PROJECTS could not connect in an iPhone's Web MIDI Browser app.
- Fixed: SAMPLES made no sound on an iPhone with the ring switch on silent.
- CONNECT says what it is waiting for, and which MIDI ports it tried when no FM-1 answered.

## 0.1.6 (2026-12-28)

- **Bluetooth MIDI**, both ways, over the FM-1's own radio: SETTINGS, BLUETOOTH (off at first).
- Samples and projects can be sent and backed up over Bluetooth too.
- SAMPLES: RECORD takes a sound from the microphone into an empty slot.
- The FM-1's two cores share the eight tracks by what each one costs, so heavy songs have more room.
- HYPERSYN costs less to play.
- The emulator fits a phone, and phones' file pickers take any file.
- CLEAN INSTALL's erase goes over USB only.
- Removed: AMEN, the built-in loop.

## 0.1.5 (2026-12-24)

- Performance mode: beat-locked wobbles on the track's own filter, a chop, and the effect keys in groups.
- Performance mode: retrigs are recorded too, and the M8 pad is off while the mode is on.
- Fixed: the first row of a song was a tick short.
- Fixed: MIDI IN read the song position's bytes the wrong way round; it now also waits for CONTINUE.
- MIDI recording can keep when a note came and how long it was held (REC DEL/KIL).

## 0.1.4 (2026-12-24)

- A new FM-1 opens an empty song that says where the help is. The demo song is PROJECT_008 until you save over it.
- Help list: SHIFT + RIGHT explains a shortcut, SHIFT + LEFT goes back.

## 0.1.3 (2026-12-24)

- SAMPLES: PER CUT no longer swells into a louder cut.

## 0.1.2 (2026-12-24)

- Fixed: the shortcuts list scrolls with PAD LAYOUT WIDE.

## 0.1.1 (2026-12-24)

- CLEAN INSTALL erases the FM-1's projects, instruments, samples and settings.
- PAD LAYOUT: WIDE is the default; the other is CENTER.
- SONG shows the project's name.

## 0.1 (2026-12-23)

- The first release.
