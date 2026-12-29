/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The shortcuts popup: lists every shortcut relevant to the current view.
 * The dictionary is transcribed from fw/core/ui/shortcuts.json (the source of
 * truth). A test sweeps it to assert every listed trigger has a handler. */
#include <string.h>
#include "ui.h"
#include "gfx.h"
#include "shortcuts.h"
#include "../plat.h"
#include "../seq/model.h"

#define CW 6      /* character cell width, as in ui.c */
#define CH 12     /* character cell height, as in ui.c */
#define SCREEN_COLS 40
#define SC_FIRST_ROW 2      /* first shortcut row (below the header) */
#define SC_DIAG_ROWS 4      /* the pad's diagram, frozen above the list: its title and three rows */
#define SC_EXPL_COLS (SCREEN_COLS - 2)   /* the explanation wraps inside its border: a column each side */
#define SC_EXPL_LINES 5    /* OPTION's explanation under it: the entry's trigger, this many lines of text, a gap -- a fixed
                             * height, so the list under it does not move as the cursor goes from one entry to the next */
#define SC_LAST_ROW 19      /* last shortcut row */

/* ---- the dictionary: one entry per (view, trigger) pair (transcribed from shortcuts.json) ---- */
const shortcut_t shortcut_dict[] = {
/* Every note is a few words: the screen is 240 px, a long note would wrap and the list would drown in
 * line breaks (the test holds each entry to one line). The full description lives in shortcuts.json.
 * Checked against ui.c's handlers 2026-12-03: tap(), knob(), ui_poll()'s chords, pad_act(), pad_arrow(), key(). */

/* --- performance mode (listed first while it is on; key names are the keys at OCT 3) --- */
{ S_Perf, "F-3 (held)", "Save snapshot", "Held half a second, it saves the snapshot (while still held); a shorter press saves nothing. OCT- + OCT+ saves too." },
{ S_Perf, "F#-3", "Recall snapshot", "Puts the saved snapshot back (the state as performance mode was entered, unless saved over)." },
{ S_Perf, "G-3 (held)", "Delay send max", "The track's send to DELAY at max while held, back on release." },
{ S_Perf, "G#-3 (held)", "Reverb send max", "The track's send to REVERB at max while held, back on release." },
{ S_Perf, "A-3 (held)", "Chorus send max", "The track's send to CHORUS at max while held, back on release." },
{ S_Perf, "A#-3 (held)", "Octave down x2", "Two octaves down while held." },
{ S_Perf, "B-3 (held)", "Octave up x2", "Two octaves up while held." },
{ S_Perf, "C-4 (held)", "Bend down", "Glides the pitch down while held; it springs back on release." },
{ S_Perf, "C#-4 (held)", "Bend up", "Glides the pitch up while held; it springs back on release." },
{ S_Perf, "D-4 (held)", "Scale above", "Holds the track on the scale above the one active." },
{ S_Perf, "D#-4 (held)", "Reverse", "The notes walk back through the phrase while held; the playhead runs on, silent, so the release lands in time." },
{ S_Perf, "E-4 (held)", "Gate", "Strikes the track's note again every 1/32 while held." },
{ S_Perf, "F-4 (held)", "Mute track", "A momentary mute: the track is silent while held, its cursor runs on." },
{ S_Perf, "F#-4 (held)", "Filter low", "Closes a low-pass over the mix in one bar, while held." },
{ S_Perf, "G-4 (held)", "Filter high", "Raises a high-pass over the mix in one bar, while held." },
{ S_Perf, "G#-4 (held)", "Wobble 1/4", "The track's own filter opens on every 1/4 and closes by the next, on the beat. With no filter on the instrument, a low-pass." },
{ S_Perf, "A-4 (held)", "Wobble 1/8", "The track's own filter opens on every 1/8 and closes by the next, on the beat. With no filter on the instrument, a low-pass." },
{ S_Perf, "A#-4 (held)", "Wobble 1/16", "The track's own filter opens on every 1/16 and closes by the next, on the beat. With no filter on the instrument, a low-pass." },
{ S_Perf, "B-4 (held)", "Chop 1/16", "The track goes on and off on every 1/16, on the beat, while held: long notes and tails too. Delay and reverb ring on." },
{ S_Perf, "C-5 (held)", "Retrig 1/32", "Re-hits the row at 1/32 under a time window, while held." },
{ S_Perf, "C#-5 (held)", "Retrig 1/16", "Re-hits the row at 1/16 under a time window, while held." },
{ S_Perf, "D-5 (held)", "Retrig 1/8", "Re-hits the row at 1/8 under a time window, while held." },
{ S_Perf, "D#-5 (held)", "Retrig 1/8T", "Re-hits the row at 1/8 triplets under a time window, while held." },
{ S_Perf, "E-5 (held)", "Retrig 1/4", "Re-hits the row at 1/4 under a time window, while held." },
{ S_Perf, "F-5 (held)", "Retrig 1/4T", "Re-hits the row at 1/4 triplets under a time window, while held." },
{ S_Perf, "REC held", "Perf REC on / off", "SHIFT + REC too. The keys' presses and releases write their commands into the row being played, retrigs too (all but mute). A tap lasts a row." },
{ S_Perf, "KEYMODE", "Pad on / off", "The last black key: the M8 pad back on the keys, to move about, and off again. The mode starts with it off, so every effect has its key." },
{ S_Perf, "SEL + KEYMODE", "Performance off", "Leaves performance mode, from any page. The pair that began it, SHIFT + KEYMODE, does too (SHIFT where the pad has it)." },
{ S_Perf, "OCT- + OCT+", "Save snapshot", "Both octave buttons together save the snapshot (outside performance mode they switch the keys)." },

/* --- global (every view) --- */
{ S_All, "PLAY", "Play / stop", "Starts the song, or stops it. On the chain and phrase pages it plays that chain or phrase on the cursor's track instead." },
{ S_All, "SEL + PLAY", "Song from cursor row", "The song from the song cursor's row; while playing, queued to take over when the playing phrase ends" },
{ S_All, "OPTION + PLAY", "Solo (held: momentary)", "Solo the cursor's track; let go of PLAY with OPTION still held and the solo is undone (momentary); let go of OPTION first and it stays" },
{ S_All, "SEL + REC", "Mute track", "Mutes or unmutes the cursor's track. A muted track keeps running silently, so it stays in time when it comes back." },
{ S_All, "OPTION + REC", "Undo", "Undoes the last edit, step by step. OPTION + SEL redoes it." },
{ S_All, "OPTION + SEL", "Redo", "Redoes what OPTION + REC undid." },
{ S_All, "SAVE", "Save list", "The SAVE list (project slots); SEL or SAVE saves, HOME back" },
{ S_All, "SAVE held", "Load list", "Held half a second: the LOAD list" },
{ S_All, "HOME", "To SONG (or back)", "To SONG from most views; SONG, SETTINGS and SCALE go to PROJECT; CHORDS back where it came from; LIMITER to MIXER; MAPPINGS to MIDI. In selection mode: leaves it" },
{ S_All, "OCT- / OCT+", "Octave", "Moves the keybed's octave down or up. It sets which notes the keys play and write." },
{ S_All, "OCT- + OCT+", "Keys: pad/notes/chord", "Switches the keybed between the M8 pad, plain notes and chord entry, as the last black key does. In performance mode the pair saves the snapshot instead." },
{ S_All, "last black key (F#6)", "Keys mode", "Keys mode: pad / notes / chord (chord only on an instrument that can sound one). With SEL or the pad's SHIFT held: performance mode on / off" },
{ S_All, "SEL/SHIFT + F#6", "Performance on / off", "Performance mode on or off, from any page: SEL + the last black key, or the pad's SHIFT + it (SHIFT is a key only while the keys are the pad; the emulator's J in any mode)" },
{ S_All, "SHIFT + REC", "Rec on / off", "REC on / off from any page: keys and MIDI IN write into the phrase, or only play. In performance mode: the effects' recording. (SHIFT: the pad's. SEL + REC mutes)" },
{ S_All, "PRESETS", "Track", "The track (1-8); on INST., MODS and the pool the instrument; on SCALE the scale" },
{ S_All, "SEL + a knob", "Bigger step", "The bigger step (the pad's SHIFT too): x16 on hex values, x10 on large numbers, to the first / last on PRESETS in SCALE" },
{ S_All, "pad arrows", "Move (held: repeat)", "The pad's four arrows move the cursor. Hold one and it repeats after about a third of a second." },
{ S_All, "SHIFT + arrows (pad)", "Views (map)", "Moves over the views' map: SONG, CHAIN, PHRASE, INST., TABLE across; PROJECT above SONG; MODS above INST.; MIXER below. On a PHRASE or TABLE FX column, up/down opens the FX help." },
{ S_All, "EDIT tap (pad)", "As SEL", "A quick press of the pad's EDIT does what the SEL button does." },
{ S_All, "EDIT held (pad)", "As SEL held", "As SEL held: clones in SONG and CHAIN" },
{ S_All, "EDIT + arrows (pad)", "Value 1 / 16", "The value: left/right by 1, up/down by the big step (16 on hex). EDIT + ALG / SELECT the same, by knob" },
{ S_All, "OPTION + up/down (pad)", "Data stack", "The data's stack: up from a phrase to its chain, a chain to SONG; down the other way" },
{ S_All, "OPTION, then SHIFT (pad)", "Mute track", "Press the pad's OPTION, then SHIFT while it is held: the cursor's track is muted or unmuted, as SEL + REC does." },
{ S_All, "OPTION + PLAY (pad)", "Solo", "Solos the cursor's track from the pad's keys. The other tracks go silent." },
{ S_All, "OPT+SHIFT+PLAY (pad)", "All tracks on", "Clear every mute and the solo" },
{ S_All, "SHIFT/EDIT+PLAY (pad)", "Song from row", "As SEL + PLAY: the song from the song cursor's row" },

/* --- opening this list itself (kept together) --- */
{ S_All, "SEL + HOME", "This list", "Opens this list for the page you are on." },
{ S_All, "SHIFT + HOME (pad)", "This list", "The same list from the pad: HOME pressed with the pad's SHIFT held." },
{ S_All, "HOME held 0.5 s", "This list", "Hold HOME for half a second to open this list." },
{ S_All, "arrows", "Scroll", "In this list: scroll one entry (with the pad on, keys 9 / 10 as well)" },
{ S_All, "any button", "Close", "In this list: closes it; nothing else happens" },

/* --- song --- */
{ V_SONG, "ARP", "Chain", "Opens the chain under the cursor on the chain page." },
{ V_SONG, "EDIT", "Phrase (made if none)", "Opens the cursor's chain's first phrase on the phrase page, making a phrase if the chain has none." },
{ V_SONG, "SEL (empty cell)", "New chain", "On an empty song cell SEL puts in a new, unused chain. SEL twice on a filled cell brings back the previous chain." },
{ V_SONG, "SEL SEL", "Last chain instead", "A double tap on the same cell: the last chain used instead of a new one" },
{ V_SONG, "SEL held", "Clone chain", "The cell's chain copied to a new number, its phrases too" },
{ V_SONG, "REC", "Clear", "Clears the song cell under the cursor." },
{ V_SONG, "REST (last key)", "Rest chain", "Puts a rest chain in the cell and moves down a row: blank phrases, as many as the longest chain beside it on the row (4 if none), the same chain every time. Gray; CHAIN edits its length." },
{ V_SONG, "SHIFT + REST (pad)", "Solo track", "Solos the cursor's track (the others go silent), or ends the solo. The pad's SHIFT is held with the rest key." },
{ V_CHAIN, "REST (last key)", "Rest", "Takes the row's phrase out of the chain (the phrase itself is kept) and moves down a row: the chain ends there." },
{ V_CHAIN, "SHIFT + REST (pad)", "Solo track", "Solos the cursor's track (the others go silent), or ends the solo. The pad's SHIFT is held with the rest key." },
{ V_SONG, "REC held", "Delete chain", "The cell's chain deleted with the phrases no other chain plays (only taken out of the cell if another cell plays it)" },
{ V_SONG, "K1 / K2", "Value / big step", "K1 changes the value under the cursor by one, K2 by a big step." },
{ V_SONG, "K3", "Track", "The cursor's track" },
{ V_SONG, "K4", "Tempo", "Sets the song's tempo." },
{ V_SONG, "SHIFT + OPTION (pad)", "Select", "Selection mode: arrows widen; again: whole columns, then everything" },
{ V_SONG, "OPTION (selecting)", "Copy", "With a selection made (SHIFT + OPTION on the pad), OPTION copies it and leaves selection mode." },
{ V_SONG, "HOME (selecting)", "Leave select", "Leaves selection mode without copying anything." },
{ V_SONG, "OPTION + EDIT (pad)", "Cut", "Cuts the selection, or the cell under the cursor when nothing is selected: it is copied, then cleared." },
{ V_SONG, "SHIFT + EDIT (pad)", "Paste", "Pastes what was copied or cut at the cursor, in the columns it came from unless they line up with the cursor's." },
{ V_SONG, "OPT+SHIFT, EDIT (pad)", "Clone chain", "Clone: OPTION + SHIFT held, then EDIT (or release them and tap EDIT within 0.8 s)" },

/* --- chain --- */
{ V_CHAIN, "SEQ", "Song", "Back to the song page." },
{ V_CHAIN, "EDIT", "Phrase (made if none)", "Opens the row's phrase on the phrase page, making one if the row has none." },
{ V_CHAIN, "SEL (empty row)", "New phrase", "On an empty chain row SEL puts in a new, unused phrase. SEL twice on a filled row brings back the previous phrase." },
{ V_CHAIN, "SEL SEL", "Last phrase instead", "A double tap on the same row: the last phrase used instead of a new one" },
{ V_CHAIN, "SEL held", "Clone phrase", "The row's phrase copied to a new number" },
{ V_CHAIN, "REC", "Clear", "Clears the cell under the cursor." },
{ V_CHAIN, "REC held", "Delete phrase", "The row's phrase deleted, its number free (only taken out of the row if used elsewhere)" },
{ V_CHAIN, "K1 / K2", "Value / big step", "K1 changes the value under the cursor by one, K2 by a big step." },
{ V_CHAIN, "K3", "Prev / next chain", "The previous / next chain of the track in the song" },
{ V_CHAIN, "K4", "Tempo", "Sets the song's tempo." },
{ V_CHAIN, "SHIFT + OPTION (pad)", "Select", "Starts a selection from the cursor. Press again to widen it to whole columns, then to everything." },
{ V_CHAIN, "OPTION (selecting)", "Copy", "With a selection made, OPTION copies it and leaves selection mode." },
{ V_CHAIN, "HOME (selecting)", "Leave select", "Leaves selection mode without copying anything." },
{ V_CHAIN, "OPTION + EDIT (pad)", "Cut", "Cuts the selection, or the cell under the cursor when nothing is selected: it is copied, then cleared." },
{ V_CHAIN, "SHIFT + EDIT (pad)", "Paste", "Pastes what was copied or cut at the cursor, in the columns it came from unless they line up with the cursor's." },
{ V_CHAIN, "OPT+SHIFT, EDIT (pad)", "Clone phrase", "Clone the row's phrase (as SEL held)" },

/* --- phrase --- */
{ V_PHRASE, "EDIT", "Groove", "Opens the groove page." },
{ V_PHRASE, "SEL", "Play the row", "Plays the row under the cursor in place while stopped. It never fills a cell (the knobs do). SEL twice on an I column makes a new instrument, on a TBL value a new table." },
{ V_PHRASE, "SEL (filled cell)", "Hear the row", "The row played in place" },
{ V_PHRASE, "SEL SEL (I col)", "New instrument", "A new WAVSYNTH instrument in the row" },
{ V_PHRASE, "SEL SEL (TBL value)", "New table", "A new free table for the TBL command; elsewhere SEL SEL plays the row again" },
{ V_PHRASE, "REC", "Clear (empty: OFF)", "Clear the cell; on an empty note cell: OFF" },
{ V_PHRASE, "REC held", "Rec on / off", "REC on / off: keys and MIDI IN write into the phrase, or only play. SHIFT + REC does it too, on any page. (Emptying the phrase is the pad's SHIFT + EDIT held, as REC held elsewhere)" },
{ V_PHRASE, "keys", "Write note, go down", "Write a note and move down: at the cursor when stopped, on the step heard while the phrase plays; on the I column the keys are the KEYS block's instruments (set in the pool with OPTION)" },
{ V_PHRASE, "last white key (G-6)", "Rest", "Rest: clear the step and move down (works with REC off too)" },
{ V_PHRASE, "K1 / K2", "Value / big step", "K1 changes the value under the cursor by one, K2 by a big step." },
{ V_PHRASE, "K3", "Prev / next phrase", "The previous / next phrase of the chain" },
{ V_PHRASE, "K4", "Tempo", "Sets the song's tempo." },
{ V_PHRASE, "OPTION (FX col)", "FX help", "On a command column OPTION opens the FX help: every command this instrument offers, with what it does. EDIT or SEL takes the highlighted one." },
{ V_PHRASE, "SHIFT+up/dn (pad, FX)", "FX help", "On an FX column: the FX help" },
{ V_PHRASE, "EDIT+down (pad, I 00)", "Inst. pool", "On instrument 00 in the I column: the instrument pool" },
{ V_PHRASE, "SHIFT + OPTION (pad)", "Select", "Starts a selection from the cursor. Press again to widen it to whole columns, then to everything." },
{ V_PHRASE, "OPTION (selecting)", "Copy", "With a selection made, OPTION copies it and leaves selection mode." },
{ V_PHRASE, "HOME (selecting)", "Leave select", "Leaves selection mode without copying anything." },
{ V_PHRASE, "EDIT+up/dn (selecting)", "Move rows", "In selection mode: the selected rows move one row, wrapping round the phrase; with every row selected the selected columns rotate in place" },
{ V_PHRASE, "K1 (selecting)", "Move rows", "In selection mode: the selected rows move (clockwise: down)" },
{ V_PHRASE, "OPTION + EDIT (pad)", "Cut", "Cuts the selection, or the cell under the cursor when nothing is selected. An FX command goes with its value." },
{ V_PHRASE, "SHIFT + EDIT (pad)", "Paste", "Pastes what was copied or cut at the cursor, in the columns it came from unless they line up with the cursor's." },

/* --- table --- */
{ V_TABLE, "FX", "Mixer", "Opens the mixer page." },
{ V_TABLE, "SEL (empty cell)", "Last value", "On an empty cell SEL fills in the last value used there." },
{ V_TABLE, "REC", "Clear", "Clears the cell under the cursor." },
{ V_TABLE, "REC held", "Clear the table", "The table emptied" },
{ V_TABLE, "K1 / K2", "Value / big step", "K1 changes the value under the cursor by one, K2 by a big step." },
{ V_TABLE, "K3", "Table", "The table number" },
{ V_TABLE, "K4", "Tempo", "Sets the song's tempo." },
{ V_TABLE, "OPTION (FX col)", "FX help", "On a command column OPTION opens the FX help: every command this instrument offers, with what it does. EDIT or SEL takes the highlighted one." },
{ V_TABLE, "SHIFT + OPTION (pad)", "Select", "Starts a selection from the cursor. Press again to widen it to whole columns, then to everything." },
{ V_TABLE, "OPTION (selecting)", "Copy", "With a selection made, OPTION copies it and leaves selection mode." },
{ V_TABLE, "HOME (selecting)", "Leave select", "Leaves selection mode without copying anything." },
{ V_TABLE, "OPTION + EDIT (pad)", "Cut", "Cuts the selection, or the cell under the cursor when nothing is selected. An FX command goes with its value." },
{ V_TABLE, "SHIFT + EDIT (pad)", "Paste", "Pastes what was copied or cut at the cursor, in the columns it came from unless they line up with the cursor's." },

/* --- instrument --- */
{ V_INST, "ENV", "Pool", "Opens the instrument pool." },
{ V_INST, "K1-K4", "Field + next 3", "The field at the cursor and the next three down" },
{ V_INST, "REC", "Field to default", "The field at the cursor back to its default (not the whole instrument)" },
{ V_INST, "SEL on NAME", "Next letter", "Steps the name's cursor to the next letter." },
{ V_INST, "SEL on KIT", "Make a kit", "Makes a kit: a bank of drum instruments, one for each drum model." },
{ V_INST, "TYPE to DRUMSYN", "Kit question", "Rest TYPE on DRUMSYN and it asks: SEL (or EDIT) makes a whole kit, HOME keeps just the one." },
{ V_INST, "SEL on CHORD", "Chords page", "HYPERSYN's CHORD field: the CHORDS page at that chord" },
{ V_INST, "PRESETS", "Instrument", "Steps through the instruments while you are on the instrument pages." },
{ V_INST, "OPTION+arrows (pad)", "Inst 1 / 16", "The instrument: left/right 1, up/down 16" },
{ V_INST, "SEL + SAVE", "Inst. library", "The instruments' library, to save the instrument in (the pad's SHIFT + SAVE too)" },
{ V_INST, "SEL + SAVE held", "Load an instrument", "The saved instruments of its type, to load into it" },

/* --- mods --- */
{ V_MODS, "K1-K4", "Field + next 3", "The four knobs edit the cursor's field and the three after it." },
{ V_MODS, "REC", "Field to default", "Sets the field under the cursor back to its default." },
{ V_MODS, "PRESETS", "Instrument", "Steps through the instruments while you are on the instrument pages." },
{ V_MODS, "OPTION+arrows (pad)", "Inst 1 / 16", "With the pad on, OPTION with left or right changes the instrument by one, with up or down by sixteen." },
{ V_MODS, "SEL + SAVE", "Inst. library", "Opens the instrument library to save the instrument." },
{ V_MODS, "SEL + SAVE held", "Load an instrument", "Hold SAVE with SEL to open the instrument library's load list." },

/* --- pool --- */
{ V_INST_POOL, "SEL / ENV", "Open instrument", "Opens the highlighted instrument on its page." },
{ V_INST_POOL, "EDIT", "Use for new notes", "The highlighted instrument becomes the one new notes take; back to PHRASE" },
{ V_INST_POOL, "K1 / K2", "Type", "The highlighted instrument's TYPE (an empty slot made one)" },
{ V_INST_POOL, "PRESETS", "Instrument", "Steps through the instruments." },
{ V_INST_POOL, "OPTION+up/dn (pad)", "Step 8", "Up / down 8 instruments" },
{ V_INST_POOL, "OPTION+L/R (pad)", "First / last", "The first / the last instrument" },
{ V_INST_POOL, "keys", "Hear it", "Play the highlighted instrument" },
{ V_INST_POOL, "OPTION", "KEYS block", "The phrase's I column keys play the highlighted instrument and the fifteen after it (the K column); OPTION on the block's first again: off, the keys follow the row's bank" },

/* --- project --- */
{ V_PROJECT, "FX", "Mixer", "Opens the mixer page." },
{ V_PROJECT, "GLO", "System settings", "Opens the system settings." },
{ V_PROJECT, "K1-K4", "Field + next 3", "The four knobs edit the cursor's field and the three after it." },
{ V_PROJECT, "REC", "Field to default", "Sets the field under the cursor back to its default." },
{ V_PROJECT, "SEL on NEW", "New song (no ask)", "A new song at once, without asking; the undo history is cleared too (save first)" },
{ V_PROJECT, "SEL on SCALE", "Scale page", "Opens the scale page." },
{ V_PROJECT, "SEL on CHORDS", "Chords page", "Opens the chords page." },
{ V_PROJECT, "SEL on CPU TEST", "Run it", "RUN ALL the CPU tests (or reset CPU MAX)" },

/* --- midi --- */
{ V_MIDI, "K1-K4", "Field + next 3", "The four knobs edit the cursor's field and the three after it." },
{ V_MIDI, "REC", "Field to default", "Sets the field under the cursor back to its default." },
{ V_MIDI, "SEL on MAPPINGS", "Mappings page", "Opens the mappings page." },

/* --- mixer --- */
{ V_MIXER, "FX", "Effects page", "Opens the effects page." },
{ V_MIXER, "K1-K4", "Cell + next 3", "The cell at the cursor and the next three in order (tracks, CHO DEL REV, MIX LIM DJF OTT); ALG / SELECT walk the grid" },
{ V_MIXER, "SEL (MIX-OTT row)", "Limiter", "On the master row: the LIMITER page" },
{ V_MIXER, "SEL + REC", "Mute cursor's track", "Mutes or unmutes the track under the cursor." },
{ V_MIXER, "PLAY", "Song", "Starts the song." },

/* --- fx --- */
{ V_FX, "ALG", "Send", "Between the three sends (chorus, delay, reverb)" },
{ V_FX, "SELECT / up-down", "Row", "The SELECT knob, or the pad's up and down, picks the row." },
{ V_FX, "K1-K4", "Field + next 3", "The four knobs edit the cursor's field and the three after it." },
{ V_FX, "FX", "Table", "Goes to TABLE (the FX button's default) -- not back to the mixer" },

/* --- eq --- */
{ V_EQ, "ALG", "Band", "Picks the EQ band." },
{ V_EQ, "SELECT / up-down", "Row", "The SELECT knob, or the pad's up and down, picks the row." },
{ V_EQ, "K1-K4", "Field + next 3", "The four knobs edit the cursor's field and the three after it." },

/* --- limiter --- */
{ V_LIMIT, "SELECT / up-down", "Row", "The SELECT knob, or the pad's up and down, picks the row." },
{ V_LIMIT, "K1-K4", "Field + next 3", "The four knobs edit the cursor's field and the three after it." },
{ V_LIMIT, "HOME", "Mixer", "Back to the mixer page." },

/* --- settings --- */
{ V_SETTINGS, "GLO / HOME", "Project", "Back to the project page." },
{ V_SETTINGS, "K1-K4", "Field + next 3", "The four knobs edit the cursor's field and the three after it." },
{ V_SETTINGS, "REC", "Field to default", "Sets the field under the cursor back to its default." },
{ V_SETTINGS, "SEL on THEME", "Theme page", "Opens the theme page: the presets, a live swatch a color, and the custom theme." },
{ V_SETTINGS, "SEL on ERASE", "Erase page", "Opens the erase page. SEL or REC there erases; HOME backs out." },
{ V_SETTINGS, "SEL on ABOUT", "About page", "Opens the about page." },
{ V_SETTINGS, "SEL on PAIRING", "Forget pairing", "Forgets the computer or phone paired over Bluetooth. Remove the FM-1 on its side too." },

/* --- groove --- */
{ V_GROOVE, "EDIT", "Phrase", "Back to the phrase page." },
{ V_GROOVE, "K1 / K2", "Value / big step", "A row and the next move together, opposite ways (06 06 to 07 05 is swing)" },
{ V_GROOVE, "K3", "Groove", "Picks which groove you are editing." },
{ V_GROOVE, "REC", "Clear (groove ends)", "Clear the row (-- : the groove ends there)" },
{ V_GROOVE, "REC held", "Straight 06 06", "Holding REC sets the groove back to straight timing, 06 06." },

/* --- scale --- */
{ V_SCALE, "PRESETS", "Scale", "Steps through the scales." },
{ V_SCALE, "SEL + PRESETS", "First / last", "Jumps to the first or last scale." },
{ V_SCALE, "OPTION+L/R (pad)", "Prev / next (wraps)", "With the pad on, OPTION with left or right goes to the previous or next scale, wrapping at the ends." },
{ V_SCALE, "OPTION+up/dn (pad)", "First / last", "With the pad on, OPTION with up or down jumps to the first or last scale." },
{ V_SCALE, "OPTION, then EDIT (pad)", "Reset", "The slot back to its factory scale (OPTION held first; EDIT then OPTION is a cut)" },
{ V_SCALE, "K1-K4", "Field + next 3", "The four knobs edit the cursor's field and the three after it." },
{ V_SCALE, "HOME", "Project", "Back to the project page." },

/* --- chords --- */
{ V_CHORDS, "K1", "Step 1", "The offset at the cursor, one scale step" },
{ V_CHORDS, "K2", "Step 7 (octave)", "Seven scale steps (a seven-note scale's octave)" },
{ V_CHORDS, "K3", "Chord", "Picks which chord you are editing." },
{ V_CHORDS, "REC", "Clear", "Clears the cell under the cursor." },
{ V_CHORDS, "REC held", "Factory chord", "The chord back to the factory's" },
{ V_CHORDS, "keys", "Play the chord", "Play the chord shown" },
{ V_CHORDS, "HOME", "Back", "Back to the page you came from." },

/* --- theme --- */
{ V_THEME, "K1-K3", "Value", "K1 is the field at the cursor, K2 and K3 the next two: on RED, K1 red, K2 green, K3 blue. SEL held takes bigger steps." },
{ V_THEME, "PRESET", "Pick a theme", "The sixteen presets and CUSTOM. Picking one leaves the custom colors as they were." },
{ V_THEME, "ROLE", "Color to edit", "The color role under edit: its swatch is outlined. Editing a color while a preset is shown copies that preset to CUSTOM first." },
{ V_THEME, "HOME", "Settings", "Back to the settings page." },

/* --- maps --- */
{ V_MAPS, "K1 / K2", "Value / big step", "K1 changes the value under the cursor by one, K2 by a big step." },
{ V_MAPS, "REC", "Delete mapping", "Deletes the mapping under the cursor." },
{ V_MAPS, "HOME", "MIDI page", "Back to the MIDI page." },
};

#define SHORTCUT_DICT_COUNT (sizeof shortcut_dict / sizeof shortcut_dict[0])
const int shortcut_dict_count = SHORTCUT_DICT_COUNT;

/* ---- the popup state ---- */
static uint8_t sc_open;                 /* 1 while the popup covers the screen */
static int sc_view;                     /* the view the popup was opened for */
static int sc_list[96];                 /* indices into shortcut_dict, filtered for this view */
static int sc_count;                    /* how many entries in the list */
static int sc_cursor;                   /* cursor within the list (entry index) */
static int sc_scroll;                   /* index of first entry to show */

/* how many screen rows entry i needs (trigger + wrapped action) */
static int sc_rows_needed(int i)
{
    const shortcut_t *s = &shortcut_dict[sc_list[i]];
    int tlen = (int)strlen(s->trigger);
    int x = tlen < 12 ? 12 : tlen + 2;
    if (x > 30) x = 30;
    int cont_avail = SCREEN_COLS - x;   /* columns for continuation lines */
    int alen = (int)strlen(s->action);
    int rows = 1;
    int pos = 0;
    /* first line: limited space after trigger */
    int first_avail = SCREEN_COLS - x;
    if (alen <= first_avail) {
        return 1;                       /* fits on one line */
    }
    int brk = -1;
    for (int j = 0; j < first_avail; j++) {
        if (s->action[j] == ' ') brk = j;
    }
    if (brk >= 0) {
        pos = brk + 1;                  /* skip the space */
    } else {
        pos = first_avail;
    }
    rows++;
    /* continuation lines: each advances pos */
    while (pos < alen) {
        rows++;
        int remaining = alen - pos;
        int take = remaining < cont_avail ? remaining : cont_avail;
        if (take < remaining) {
            int b2 = -1;
            for (int j = 0; j < take; j++) {
                if (s->action[pos + j] == ' ') b2 = j;
            }
            if (b2 >= 0) take = b2;
        }
        pos += take;
        if (pos < alen && s->action[pos] == ' ') pos++; /* skip space */
    }
    return rows;
}

/* the clipboard's entries, which lead the list on the views that have them (select, copy, cut, paste, in that
 * order): the gestures people look for first, otherwise 40 rows down under the globals */
static const char *const SC_CLIP[] = { "Select", "Copy", "Cut", "Paste" };
static int sc_clip_rank(const shortcut_t *s)
{
    if (s->view == S_All) return -1;
    for (int k = 0; k < 4; k++) if (!strcmp(s->action, SC_CLIP[k])) return k;
    return -1;
}

/* the two things a player must find first on any page, ahead of everything: the navigation (SHIFT + the pad's
 * arrows: the views' map) and the way the keys switch between pad, notes and chord */
static const char *const SC_LEAD[] = { "SHIFT + arrows (pad)", "OCT- + OCT+", "last black key (F#6)" };
static int sc_is_lead(const shortcut_t *s)
{
    if (s->view != S_All) return 0;
    for (int k = 0; k < 3; k++) if (!strcmp(s->trigger, SC_LEAD[k])) return 1;
    return 0;
}

/* rebuild the list for the current view: the navigation and the keys' mode first, then the clipboard's
 * entries, then the global entries, then the view-specific ones */
static void sc_rebuild(int view)
{
    int n = 0;
    if (ui_perf_on())
        for (int i = 0; i < SHORTCUT_DICT_COUNT && n < 96; i++)
            if (shortcut_dict[i].view == S_Perf) sc_list[n++] = i;
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < SHORTCUT_DICT_COUNT && n < 96; i++) {
            const shortcut_t *s = &shortcut_dict[i];
            if (s->view == S_All && !strcmp(s->trigger, SC_LEAD[k])) sc_list[n++] = i;
        }
    for (int k = 0; k < 4; k++)
        for (int i = 0; i < SHORTCUT_DICT_COUNT && n < 96; i++) {
            const shortcut_t *s = &shortcut_dict[i];
            if (s->view == view && sc_clip_rank(s) == k && !sc_is_lead(s)) sc_list[n++] = i;
        }
    for (int i = 0; i < SHORTCUT_DICT_COUNT && n < 96; i++) {
        const shortcut_t *s = &shortcut_dict[i];
        if ((s->view == S_All || s->view == view) && sc_clip_rank(s) < 0 && !sc_is_lead(s))
            sc_list[n++] = i;
    }
    sc_count = n;
    sc_cursor = 0;
    sc_scroll = 0;
}

/* make sure the cursor entry is visible */
static int sc_expl;                     /* OPTION's explanation is showing (the list below it is shorter) */
/* the selected entry's explanation, wrapped on spaces to the screen's width: its detail, or where it has none
 * the action alone; the lines (up to SC_EXPL_LINES) and how many */
static int sc_expl_text(char out[SC_EXPL_LINES][SCREEN_COLS + 1])
{
    const shortcut_t *s = shortcuts_entry(sc_cursor);
    if (!s) return 0;
    const char *t = s->detail ? s->detail : s->action;
    int pos = 0, len = (int)strlen(t), n = 0;
    while (pos < len && n < SC_EXPL_LINES) {
        int take = len - pos < SC_EXPL_COLS ? len - pos : SC_EXPL_COLS;
        if (pos + take < len) {                      /* (break at the last space that fits) */
            int b = -1;
            for (int j = 0; j < take; j++) if (t[pos + j] == ' ') b = j;
            if (b > 0) take = b;
        }
        memcpy(out[n], t + pos, (size_t)take);
        out[n++][take] = 0;
        pos += take;
        if (pos < len && t[pos] == ' ') pos++;
    }
    return n;
}
static int sc_expl_rows(void)           /* rows the explanation takes: the trigger, its lines, a gap -- 0 when closed, and
                                         * the same for every entry (a height that followed the text made the list jump) */
{
    return sc_expl ? 1 + SC_EXPL_LINES + 1 : 0;
}
static int sc_list_first(void) { return SC_FIRST_ROW + SC_DIAG_ROWS + sc_expl_rows(); }
static void sc_clamp(void)
{
    if (sc_cursor < 0) sc_cursor = 0;
    if (sc_cursor >= sc_count) sc_cursor = sc_count - 1;
    int first = sc_list_first();
    int visible_rows = SC_LAST_ROW - first + 1;
    /* if sc_scroll is past the cursor, move it back to the cursor */
    if (sc_scroll > sc_cursor) { sc_scroll = sc_cursor; return; }
    /* rows from sc_scroll up to (not including) the cursor entry */
    int rows_to_cursor = 0;
    for (int i = sc_scroll; i < sc_cursor; i++) rows_to_cursor += sc_rows_needed(i);
    int cursor_start = first + rows_to_cursor;
    int cursor_end = cursor_start + sc_rows_needed(sc_cursor) - 1;
    /* if the cursor runs past the bottom, advance sc_scroll until it fits */
    while (cursor_end > first + visible_rows - 1 && sc_scroll < sc_cursor) {
        rows_to_cursor -= sc_rows_needed(sc_scroll);
        sc_scroll++;
        cursor_start = first + rows_to_cursor;
        cursor_end = cursor_start + sc_rows_needed(sc_cursor) - 1;
    }
}

void shortcuts_open(void)
{
    if (sc_open) return;
    sc_open = 1;
    sc_expl = 0;
    sc_view = ui_view();
    sc_rebuild(sc_view);
    sc_clamp();
}

/* the keys' names (key 0 at OCT 3: F-3), as the performance entries' triggers start */
static const char *const SC_KEYN[25] = { "F-3", "F#-3", "G-3", "G#-3", "A-3", "A#-3", "B-3", "C-4", "C#-4", "D-4",
    "D#-4", "E-4", "F-4", "F#-4", "G-4", "G#-4", "A-4", "A#-4", "B-4", "C-5", "C#-5", "D-5", "D#-5", "E-5", "F-5" };
int shortcuts_pick_key(int n)
{
    if (!sc_open || !ui_perf_on() || n < 0 || n >= 25) return 0;
    size_t l = strlen(SC_KEYN[n]);
    for (int i = 0; i < sc_count; i++) {
        const shortcut_t *s = &shortcut_dict[sc_list[i]];
        if (s->view == S_Perf && !strncmp(s->trigger, SC_KEYN[n], l) && (s->trigger[l] == ' ' || !s->trigger[l])) {
            sc_cursor = i; sc_expl = 1; sc_clamp();
            return 1;
        }
    }
    return 0;
}

void shortcuts_close(void) { sc_open = 0; sc_expl = 0; }
void shortcuts_option(void) { if (!sc_open) return; sc_expl = !sc_expl; sc_clamp(); }
int shortcuts_is_open(void) { return sc_open; }
int shortcuts_explained(void) { return sc_expl; }
int shortcuts_cursor(void) { return sc_cursor; }
int shortcuts_count(void) { return sc_count; }

/* a tiny decimal writer (dec() in ui.c is static) */
static void sc_dec(char *b, int v)
{
    char t[8]; int n = 0, neg = v < 0;
    if (neg) v = -v;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    int i = 0;
    if (neg) b[i++] = '-';
    while (n) b[i++] = t[--n];
    b[i] = 0;
}

/* draw one entry starting at start_row; returns the next free row */
/* the list's entry i: the dictionary's, through the view's filter (i is a place in the list, not in the
 * dictionary -- drawing shortcut_dict[i] showed SONG's and CHAIN's entries below the globals in every view) */
const shortcut_t *shortcuts_entry(int i)
{
    return i >= 0 && i < sc_count ? &shortcut_dict[sc_list[i]] : 0;
}
static int sc_draw_entry(int idx, int selected, int start_row)
{
    const shortcut_t *s = shortcuts_entry(idx);
    int c = selected ? C_LCYAN : C_WHITE;
    int tlen = (int)strlen(s->trigger);
    int x = tlen < 12 ? 12 : tlen + 2;
    if (x > 30) x = 30;

    /* g_text takes pixels: the trigger's columns times the cell width (the first version passed the
     * column number as a pixel, so every action was drawn on top of its trigger). */
    int xa = x * CW;
    g_text(0, start_row * CH, &FONT_T, s->trigger, c);

    /* draw the action, wrapping to fit (the notes are one or two words, so this rarely wraps) */
    const char *action = s->action;
    int alen = (int)strlen(action);
    int row = start_row;

    /* first line: limited space after trigger */
    int first_avail = SCREEN_COLS - x;
    if (alen <= first_avail) {
        g_text(xa, row * CH, &FONT_T, action, selected ? C_LGREEN : C_WHITE);
        return start_row + 1;
    }
    int brk = -1;
    for (int j = 0; j < first_avail; j++) {
        if (action[j] == ' ') brk = j;
    }
    int pos;
    if (brk >= 0) {
        char chunk[41];
        memcpy(chunk, action, brk);
        chunk[brk] = 0;
        g_text(xa, row * CH, &FONT_T, chunk, selected ? C_LGREEN : C_WHITE);
        pos = brk + 1;
    } else {
        char chunk[41];
        int n = first_avail < 40 ? first_avail : 40;
        memcpy(chunk, action, n);
        chunk[n] = 0;
        g_text(xa, row * CH, &FONT_T, chunk, selected ? C_LGREEN : C_WHITE);
        pos = first_avail;
    }
    row++;

    /* continuation lines */
    int cont_avail = SCREEN_COLS - x;
    while (pos < alen && row <= SC_LAST_ROW) {
        int remaining = alen - pos;
        int take = remaining < cont_avail ? remaining : cont_avail;
        if (take < remaining) {
            int b2 = -1;
            for (int j = 0; j < take; j++) {
                if (action[pos + j] == ' ') b2 = j;
            }
            if (b2 >= 0) take = b2;
        }
        char chunk[41];
        memcpy(chunk, action + pos, take);
        chunk[take] = 0;
        g_text(xa, row * CH, &FONT_T, chunk, selected ? C_LGREEN : C_WHITE);
        pos += take;
        if (pos < alen && action[pos] == ' ') pos++;
        row++;
    }
    return row;
}

/* the pad's diagram, the M8's layout: the arrows on the left, the four held keys on the right -- OPTION over
 * SHIFT and EDIT over PLAY -- the names every "(pad)" trigger below refers to. SC_DIAG_ROWS rows from `row` */
static uint16_t sc_pad_mask;             /* the pad's keys held now (PAD_* bits): cyan in the diagram */
void shortcuts_pad_held(uint16_t mask) { sc_pad_mask = mask; }
static void sc_pad_label(int x, int row, const char *t, int bit)   /* yellow; cyan while that key is held */
{
    int held = sc_pad_mask >> bit & 1;
    g_text(x * CW, row * CH, &FONT_T, t, held ? C_LCYAN : C_YELLOW);   /* (green beside yellow did not read on
                                         * the screen; this does, in the one-color themes too) */
}
static void sc_draw_pad(int row)
{
    g_text(0, row * CH, &FONT_T, "THE PAD (M8 LAYOUT):", C_LCYAN);
    sc_pad_label(8, row + 1, "UP", 0);
    sc_pad_label(2, row + 2, "LEFT", 2);
    sc_pad_label(11, row + 2, "RIGHT", 3);
    sc_pad_label(7, row + 3, "DOWN", 1);
    /* the keys, two rows of three: OPTION EDIT KEYMODE over SHIFT PLAY REST (KEYMODE the keyboard switch, the
     * last black key; REST the last white key, a step cleared in PHRASE) */
    sc_pad_label(18, row + 1, "OPTION", 6);
    sc_pad_label(26, row + 1, "EDIT", 4);
    sc_pad_label(32, row + 1, "KEYMODE", 8);
    sc_pad_label(18, row + 2, "SHIFT", 5);
    sc_pad_label(26, row + 2, "PLAY", 7);
    sc_pad_label(32, row + 2, "REST", 9);
}

/* OPTION's explanation, under the pad: the selected entry's trigger, then its text */
static void sc_draw_expl(int row)
{
    const shortcut_t *s = shortcuts_entry(sc_cursor);
    if (!s) return;
    char l[SC_EXPL_LINES][SCREEN_COLS + 1];
    int n = sc_expl_text(l);
    g_box(0, row * CH, SCREEN_COLS * CW, (1 + SC_EXPL_LINES) * CH, C_YELLOW);   /* (a border: this is OPTION's panel,
                                                                                 * not the list) */
    g_text(CW, row * CH + 1, &FONT_T, s->trigger, C_LCYAN);
    for (int i = 0; i < n; i++) g_text(CW, (row + 1 + i) * CH, &FONT_T, l[i], C_WHITE);
}

void shortcuts_draw(void)
{
    if (!sc_open) return;
    /* the header: the title and the view's name on the left (the name is at most nine columns,
     * "MIDI MAPS", so nothing can run together), "HOME: BACK" on the right, the position
     * counter under it. No corner hints: they can run into a wrapped line. */
    g_text(0, 0, &FONT_T, "SHORTCUTS: ", C_LCYAN);
    g_text(11 * CW, 0, &FONT_T, ui_view_name(sc_view), C_WHITE);
    g_text(30 * CW, 0, &FONT_T, "HOME: BACK", C_WHITE);
    char n[16];
    sc_dec(n, sc_cursor + 1); strcat(n, "/"); sc_dec(n + strlen(n), sc_count);
    g_text((SCREEN_COLS - (int)strlen(n)) * CW, 1 * CH, &FONT_T, n, C_WHITE);

    g_text(0, 1 * CH, &FONT_T, sc_expl ? "EDIT: CLOSE" : "EDIT: EXPLAIN", C_WHITE);

    /* the pad's diagram stays where it is while the list scrolls under it; OPTION's explanation of the selected
     * entry sits below it, and the list below that */
    sc_draw_pad(SC_FIRST_ROW);
    if (sc_expl) sc_draw_expl(SC_FIRST_ROW + SC_DIAG_ROWS);
    int row = sc_list_first();
    for (int i = sc_scroll; i < sc_count && row <= SC_LAST_ROW; i++) {
        row = sc_draw_entry(i, i == sc_cursor, row);
    }
}

void shortcuts_input(uint32_t pressed, uint32_t released, int pad_up, int pad_down, int note_up, int note_down)
{
    if (!sc_open) return;
    int up = pad_up || note_up;
    int down = pad_down || note_down;
    if (up) {
        if (sc_cursor > 0) { sc_cursor--; sc_clamp(); }
    }
    if (down) {
        if (sc_cursor + 1 < sc_count) { sc_cursor++; sc_clamp(); }
    }
    (void)pressed; (void)released;
}
