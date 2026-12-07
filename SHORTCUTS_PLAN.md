# Shortcut Dictionary + In-Device Popup Plan

## Goal

1. **A machine-readable dictionary of every shortcut** in F8 Tracker, one source of truth.
2. **A popup screen** brought up on the device that lists all shortcuts relevant to the *current view/page*, so the user never has to memorize them or leave the instrument.

## Existing popup infrastructure to reuse

`fw/core/ui/ui.c` already has modal popups:
- `fx_help` — the FX command help popup (opened by OPTION on an FX column, or EDIT + UP/DOWN)
- `splash_open` — power-on splash
- `about_open`, `erase_open` — system settings pages

The `fx_help` popup is the template: it opens over the current view, draws a grid of commands from `fxl_build()`, handles cursor movement, and closes on SEL/EDIT tap. A new `shortcut_help` popup would follow the same shape.

## Button map (from `fw/core/plat.h`)

```
enum { B_OCTM, B_OCTP, B_FX, B_SEL, B_ENV, B_LFO, B_EDIT, B_GLO, B_HOME, B_SAVE,
       B_ARP, B_SEQ, B_PLAY, B_REC, B_OPTION, B_COUNT };   /* 15 buttons */
```

## Pad keys (from `fw/core/ui/ui.c`)

```
enum { PK_NONE, PK_UP, PK_DOWN, PK_LEFT, PK_RIGHT, PK_EDIT, PK_SHIFT, PK_OPTION, PK_PLAY, PK_COUNT };
```

## Views (from `fw/core/ui/ui.c`)

```
enum { V_SONG, V_CHAIN, V_PHRASE, V_TABLE, V_INST, V_MODS, V_INST_POOL, V_PROJECT,
       V_MIXER, V_MIDI, V_FX, V_EQ, V_SETTINGS, V_GROOVE, V_SCALE, V_CHORDS, V_LIMIT,
       V_MAPS, V_COUNT };   /* 18 views */
```

## Part 1: The shortcut dictionary

**File:** `fw/core/ui/shortcuts.json` (or a generated `.h`/`.c` from it)

Structure: one entry per (view, trigger) pair, with:
- `view` — which view the shortcut is active in (or `*` for all views)
- `trigger` — the key/chord (e.g. "PLAY", "SEL+PLAY", "OPTION+REC", "PK_SHIFT+PK_PLAY")
- `action` — human-readable description
- `led` — optional LED feedback hint
- `modal` — whether it opens a popup

The dictionary would be extracted from the existing code (ui.c's `tap()`, `pad_act()`, `key()`, `draw_footer()`) and from GAPS.md/PLAN.md documentation. It becomes the single source of truth: the popup draws from it, and a test (`shortcuts_test`) sweeps it to assert every listed trigger has a handler.

## Part 2: The popup screen

**Trigger:** A held combination not currently used — e.g. **HOME held** (currently `B_HOME` tap navigates; HOME held does nothing distinct), or **SEL + HOME** (currently solo). Alternatively, a dedicated entry in the SYSTEM SETTINGS view.

**Design:**
- Modal overlay like `fx_help`, drawn over the current view
- Title: "KEYS: <view name>" or "SHORTCUTS"
- One line per shortcut: trigger → action
- Grouped by category: navigation, playback, editing, selection, system
- Scrollable if more than ~16 lines (K3/K4 or pad up/down)
- Closes on any key/tap, or HOME

**Code:**
- `fw/core/ui/shortcuts.h` / `fw/core/ui/shortcuts.c` — new files
- `shortcut_open()` — builds the list for the current view from the dictionary
- `shortcut_draw()` — renders the popup grid
- `shortcut_input()` — handles cursor movement and close
- Hook into `ui_poll()` alongside `fx_help`, `splash_open`, `about_open`, `erase_open`

## Order of work

1. **Dictionary first:** catalog every existing shortcut in JSON, view by view, from the code. This is the audit.
2. **Popup code:** new files, the `shortcut_*` functions, hook into `ui_poll()`.
3. **Trigger:** choose and wire the chord that opens it (candidate: HOME held 500ms, or a new combination).
4. **Test:** `shortcuts_test.c` sweeps the dictionary and asserts handlers exist.
5. **Build & commit:** `fw/build.sh` for the RAM check, then commit.
