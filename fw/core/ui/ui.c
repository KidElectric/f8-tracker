/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The screens (ui.h).
 *
 * The FM-1's controls on the M8's grammar:
 *   SELECT / ALGORITHM   the cursor, rows and columns          PRESETS   the track (1-8), and nothing on the
 *                        global pages -- PROJECT, MIDI, FX, EQ, SETTINGS, LIMIT, MAPS, CHORDS
 *   K1-K4                on a page of settings (knob_page): K1 the cursor's setting, K2-K4 the next three down;
 *                        any knob with SEL or the pad's SHIFT held: the big step (as EDIT + UP / DOWN on the pad)
 *   K1 / K2              in SONG, CHAIN, PHRASE, TABLE, GROOVE: the value at the cursor, small / big steps
 *   K3 / K4              there: the previous / next item (phrase in the chain, chain in the song, table) / tempo
 *   SEQ ARP EDIT FX ENV LFO GLO   SONG, CHAIN, PHRASE, TABLE, INSTRUMENT, MODS, PROJECT
 *   HOME                 to the song, from any page (SONG: PROJECT; SHIFT + arrows step a level at a time)
 *   SEL                  insert the last value (the M8's EDIT); twice: a new unused chain / phrase / instrument;
 *                        in PHRASE, the song stopped: the row heard, from any column
 *   REC                  clear the value (an empty note becomes OFF)
 *   PLAY                 play / stop what the view shows; SEL + PLAY, from any view: the song from the song
 *                        cursor's row (playing: queued, taking over when the playing phrase ends)
 *   OCT- / OCT+          the keys' octave; the keys write notes in the PHRASE view and play the instrument */
#include <string.h>
#include "ui.h"
#include "gfx.h"
#include "undo.h"
#include "shortcuts.h"
#include "../plat.h"
#include "../seq/model.h"
#include "../seq/player.h"
#include "../seq/chord.h"
#include "../snd/eq.h"
#include "../store/save.h"

/* forward declarations for views defined later in this file */
static void eq_fields(void);
static void draw_eqpage(void);
static const char *scale_slot_name(int i);
static void scale_fields(void);
static void limit_fields(void);
static void draw_scale(void);
static void draw_maps(void);
static void map_edit(int delta, int coarse);
static int map_delete(int i);
static void go(int v);                     /* the view move (insert_value's way to the scale page) */
#include "../store/settings.h"
#include "../snd/voice.h"
#include "../snd/macro.h"
#include "../snd/hyper.h"
#include "../snd/drum.h"
#include "../fx/fx.h"                   /* the effects' own page: what a TIME comes to, and which sends have work */

/* what PROJECT says is running: fw/VERSION's number ("0.1 DEV") and the build's code, the one the installer and the
 * red screens print (fw/tools/build.py passes both; the emulator its version and EMULATOR; the host tests neither) */
#ifndef F8_VERSION
#define F8_VERSION "HOST"
#endif
#ifndef F8_BUILD
#define F8_BUILD "--------"
#endif

static const char *VIEW_NAMES[V_COUNT] = { "SONG", "CHAIN", "PHRASE", "TABLE", "INST.", "INST.MODS", "INST.POOL", "PROJECT", "MIXER", "MIDI", "FX", "EQ", "SETTINGS", "GROOVE", "SCALE", "CHORDS", "LIMITER", "MIDI MAPS", "THEME" };

/* the mixer's cursor cells, in the page's order: the eight tracks' volumes, the three send returns, and the
 * master's block (MIX, LIM, DJF, OTT) */
enum { MIX_F_TRK, MIX_F_CHO = MIX_F_TRK + F8_TRACKS, MIX_F_DEL, MIX_F_REV, MIX_F_MAIN, MIX_F_LIM, MIX_F_DJF,
       MIX_F_OTT, MIX_F_COUNT };

static int view = V_SONG;
static int cur_track;
static int song_row, song_scroll;
static int chain_row, chain_col;
static int ph_row, ph_col;
static int tb_row, tb_col, tb_num = -1;
static int gr_row, gr_num;            /* GROOVE: the cursor's row, and the groove shown (0-1F) */
static int ch_row, ch_num;            /* CHORDS: the cursor's offset (0-5), and the bank chord shown (0-F) */
static uint8_t ch_back = V_PROJECT;     /* the page CHORDS goes back to (HOME): PROJECT's, or INST.'s (a HYPERSYN's
                                         * CHORD field opened it) */
static int inst_num;                    /* the instrument INST., MODS and the pool edit: chosen on the way in (go),
                                         * then changed only on purpose (the INST field, the pool's arrows, the
                                         * pad's OPTION + arrows, PRESETS re-deriving it on a track change) */
static int inst_shown = -1;             /* the one their field cursors were last on (another: from TYPE) */
static int inst_field, mods_field, proj_field, mixer_field, midi_field, fx_field, settings_field, scale_field, limit_field, theme_field, name_pos;
static uint8_t fx_sel;                      /* which send the FX page shows (the page's own state, not the song's) */
static uint8_t eq_band;                       /* which band the EQ page shows (the page's own state) */
static int fx_time_row[2];                  /* where TIME L and TIME R landed, for the milliseconds beside them */
static uint8_t rec_on = 1;              /* REC: the phrase's keys write (on) or only play (off); REC held in PHRASE
                                         * switches it, the REC LED and the footer show it */
static int play_from = -1;              /* the view the last play command came from (play_tap): CHAIN REC's follow
                                         * follows the playing phrase only for a start from the song or chain page */
static int octave = 3;
static int last_chain, last_phrase, last_inst, last_note = 60, last_vel = F8_VEL_DEFAULT, last_cmd = FX_ARP;
static int prev_chain, prev_phrase;     /* the last ones before SEL made a new one (SEL SEL puts them back) */
static uint32_t unsaved;
static char toast[40];
static uint32_t toast_t;
static uint8_t welcome;                 /* a power-on with nothing saved: SONG says where the help is, until the help or a
                                         * project is opened (and only over an empty song) */
static player_view_t pv;
enum { KM_PAD, KM_NOTES, KM_CHORD, KM_COUNT };   /* the keys' mode (pad_switch, below) */
static uint8_t keys_mode;
static uint8_t perf_on;                 /* PERFORMANCE mode (the pad's SHIFT, or SEL, + the keys' switch: perf_toggle):
                                        * the keys are the performance controls, wherever the cursor is */
static uint8_t perf_key_tr[32];         /* the track each held effect's key was pressed on (its release lets
                                        * go of that track's, wherever the cursor has moved since) */
static uint32_t perf_save_t;            /* when the snapshot key (key 0) went down, and whether it is still to save */
static uint8_t perf_save_armed;
static uint32_t perf_held;              /* a bit a key: held now (the footer names the effects, the keys light) */
static uint8_t perf_rec;                /* PERF REC (REC held in the mode): the keys' presses and releases write
                                        * their commands into the row being played -- the recorded performance */
/* the performance keys and the effect each holds: the footer's name line reads them, and the LED pass lights
 * every one while the mode is on -- full while its key is held, dim when it is free */
static const struct { const char *nm; uint32_t bit; uint8_t rt; } PERF_KEYS[25] = {      /* (by the key's number) */
    { "SAVE", 0, 0 }, { "RECALL", 0, 0 },                                                       /* F-3, F#-3 */
    { "DELAY", PERF_DEL, 0 }, { "REVERB", PERF_REV, 0 }, { "CHORUS", PERF_CHO, 0 },             /* G-3 .. A-3: the sends */
    { "OCT DN", PERF_OCTDN, 0 }, { "OCT UP", PERF_OCTUP, 0 },                                   /* A#-3 .. D-4: the pitch */
    { "BEND -", PERF_BENDDN, 0 }, { "BEND +", PERF_BENDUP, 0 }, { "SCALE", PERF_SCALE, 0 },
    { "REVERSE", PERF_REVR, 0 }, { "GATE", PERF_GATE, 0 }, { "MUTE", PERF_MUTE, 0 },            /* D#-4 .. F-4: the track */
    { "LPF", PERF_LPF, 0 }, { "HPF", PERF_HPF, 0 },                                             /* F#-4, G-4: the filter */
    { "WOB 1/4", PERF_WOB4, 0 }, { "WOB 1/8", PERF_WOB8, 0 }, { "WOB 1/16", PERF_WOB16, 0 },    /* G#-4 .. B-4: on the beat */
    { "CHOP", PERF_CHOP, 0 },
    { "RT 1/32", 0, PERF_RT32 }, { "RT 1/16", 0, PERF_RT16 }, { "RT 1/8", 0, PERF_RT8 },        /* C-5 .. F-5: the retrigs */
    { "RT 1/8T", 0, PERF_RT8T }, { "RT 1/4", 0, PERF_RT4 }, { "RT 1/4T", 0, PERF_RT4T },
};
static int perf_key(int n) { return n >= 0 && n < 25; }
static int keys_chord_of(int row, f8_fx_t *out);
static int dirty = 1;
static uint32_t last_draw;
static plat_input_t in, last;
static uint32_t btn_t[B_COUNT];
static uint8_t btn_used[B_COUNT];
static uint32_t sel_tap_t;
static int sel_tap_at = -1;             /* (the cell SEL's first tap was on: a double tap is on the same one) */
static int sel_tap_view = -1;         /* the view SEL was last tapped in */
static int preview_note = -1;
/* the FX command help popup (M8: OPTION on an FX column, or holding EDIT or SHIFT with UP/DOWN on one) */
static uint8_t fx_help;                 /* 1: the popup is open */
static int fx_help_idx, fx_help_view, fx_help_col;
static uint8_t fx_help_list[FX_HELP_MAX];
static uint8_t fx_help_count;
/* the settings page's two full screens (the M8's): ABOUT (what the firmware is), and ERASE DATA's question. */
/* The splash: the name, the version and the build, at power-on for SPLASH_MS (ui.h) or until anything is pressed (the
 * press only closes it). Where PROJECT's foot had the version, until CHORDS took its row */
static uint8_t splash_open;
static uint32_t splash_until;
/* KIT's question (kit_ask_open): an instrument just turned to DRUMSYN is asked whether a whole kit is wanted. It
 * opens once the TYPE has rested on DRUMSYN a moment (kit_ask_at), so a turn on through the types never stops on it */
static uint8_t kit_ask_open;
static uint32_t kit_ask_at;             /* when to ask (0: not due) */
static int kit_ask_inst = -1;           /* the instrument that was turned */
static uint8_t about_open, erase_open, erase_busy;   /* erase_busy: the ERASING page is out, the wipe runs next pass */
/* the grid the list is drawn on: nine tokens a row (the reference's count on the same 40 columns), a heading
 * row over each section. Laid out when the popup opens, so the draw and the cursor agree on where a command
 * is. The reference's own pitch is four columns a token, starting at column 2, which leaves the right margin
 * these have (ten a row would fill the screen edge to edge). */
#define FXL_X0 0                        /* the first token's column: with ten a row (the recorded performance's
                                        * five commands took the grid past the screen, 2026-12-04), the tokens
                                        * start at the margin -- the last three-letter name ends at column 38 */
#define FXL_COLS 10
#define FXL_ROW0 3                      /* the first heading's row, right under the banner and the help's two (it
                                         * was 4, a blank row between: the mixer's X and DJ commands, 2026-11-25,
                                         * took the grid to 21 rows; ten a row is that room, taken 2026-12-04 --
                                         * after this, a scroll) */
static uint8_t fxl_row[FX_HELP_MAX], fxl_col[FX_HELP_MAX], fxl_head_at[FXC_COUNT], fxl_rows;
static const char *const FXC_NAMES[FXC_COUNT] = { "SEQUENCER", "MIXER/FX", "CURRENT INST" };
static int fx_help_col_of(int v);
static void fx_help_open(void);
static void fx_help_move(int dx, int dy);
static void fx_help_insert(void);
static void fx_help_draw(void);
static int live_row(int *ahead);
static int live_at(int *ahead, int *late);   /* (key() records through it; the MIDI recorder does too) */


uint32_t ui_unsaved(void) { return unsaved; }
int ui_view(void) { return view; }
const char *ui_view_name(int v) { return v >= 0 && v < V_COUNT ? VIEW_NAMES[v] : "?"; }
int ui_theme(void) { return g_theme_now(); }
int ui_octave(void) { return octave; }
static int inst_page(int v);
static int cur_inst(void);
static void inst_empty_say(int n);   /* (the empty-slot toast, field_edit's INST field's and inst_step's) */
/* a change to the song. On an instrument's pages it is that instrument's: the notes it is sounding take it now */
static void changed(void) { unsaved++; dirty = 1; if (inst_page(view)) player_inst_changed(cur_inst()); }
static void say(const char *s) { strncpy(toast, s, sizeof toast - 1); toast[sizeof toast - 1] = 0; toast_t = plat_ms(); dirty = 1; }
void ui_welcome(void) { welcome = 1; view = V_SONG; dirty = 1; }
int ui_welcome_shown(void)              /* (not over the cursor: gone while that is down there) */
{
    if (!welcome || view != V_SONG || song_row - song_scroll >= 5) return 0;
    for (int r = 0; r < F8_SONG_ROWS; r++) for (int t = 0; t < F8_TRACKS; t++) if (prj.song[r][t] != F8_NONE) return 0;
    return 1;
}
void ui_say(const char *s) { say(s); }   /* (app.c's MIDI poll: CLOCK LOST, and the like) */

/* ---- small formatting ---- */
static const char HEX[] = "0123456789ABCDEF";
static char fbuf[8][16];
static int fn;
static const char *hex2(int v) { char *b = fbuf[fn++ & 7]; b[0] = HEX[(v >> 4) & 15]; b[1] = HEX[v & 15]; b[2] = 0; return b; }
static const char *hex1(int v) { char *b = fbuf[fn++ & 7]; b[0] = HEX[v & 15]; b[1] = 0; return b; }
/* the cents' figure, for FK_CENTS and its test: +SS.CC / -SS.CC, a sign and two semitone digits always
 * (a space in the sign's place at zero, so the decimals line up with the signed figures) */
static const char *cents_str(int c)
{
    static char b[8];
    int a = c < 0 ? -c : c, i = 0;
    b[i++] = c > 0 ? '+' : (c < 0 ? '-' : ' ');
    b[i++] = (char)('0' + a / 1000); b[i++] = (char)('0' + a / 100 % 10);   /* the semitones, two digits */
    b[i++] = '.'; b[i++] = (char)('0' + a / 10 % 10); b[i++] = (char)('0' + a % 10);   /* the cents */
    b[i] = 0;
    return b;
}
const char *ui_cents_str(int c) { return cents_str(c); }   /* (the DET's figure, for ui_test) */
static const char *dec(int v)
{
    char *b = fbuf[fn++ & 7], t[12]; int n = 0, neg = v < 0;
    if (neg) v = -v;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    int i = 0;
    if (neg) b[i++] = '-';
    while (n) b[i++] = t[--n];
    b[i] = 0;
    return b;
}
static const char *shex(int v) { char *b = fbuf[fn++ & 7]; int8_t s = (int8_t)v; b[0] = s < 0 ? '-' : s > 0 ? '+' : ' '; int a = s < 0 ? -s : s; b[1] = HEX[(a >> 4) & 15]; b[2] = HEX[a & 15]; b[3] = 0; return b; }

/* the battery, 7 x 10 at x, 2: standing, its nub on top; inside, three bars lit from the bottom; with none left, its
 * shell red. Charging (a USB host has the FM-1 connected and powers it: no charger line tells more; or no battery
 * reading), the bars fill from the bottom in turn, light blue, a step every half second */
static void battery(int x)
{
    int bat = plat_battery(), usb = bat < 0 || plat_usb_power(), bars = bat >= 67 ? 3 : bat >= 34 ? 2 : bat >= 10 ? 1 : 0;
    if (usb) bars = 1 + (int)(plat_ms() / 500u % 3u);
    int bcol = usb ? C_LBLUE : bars >= 2 ? C_GREEN : C_YELLOW, shell = !usb && !bars ? C_RED : C_LGREY;
    g_rect(x + 2, 2, 3, 1, shell);
    g_box(x, 3, 7, 9, shell);
    for (int i = 0; i < 3; i++) g_rect(x + 2, 9 - 2 * i, 3, 1, i < bars ? bcol : C_DGREY);
}

enum { NAV_U, NAV_D, NAV_L, NAV_R };    /* (a direction, as the mini-map and the pad name them) */
/* The M8's view map (its manual's page 6, "View Layout"), which SHIFT + arrows walk and the mini-map draws:
 *      SCALE        INST.POOL
 *      PROJECT      GROOVE    MODS
 *      SONG  CHAIN  PHRASE    INST   TABLE
 *      MIXER ------------------------------   (under every column)
 *      EFFECTS ----------------------------   (under the mixer, every column)
 * PROJECT spans SONG's and CHAIN's columns, the mixer and the effects all five: down into them, and up out of the
 * mixer back to the column it came from (nav_col). Off the map, reached otherwise: the MIDI page (UP from PROJECT),
 * the system settings (two GLOs), EQ (RIGHT from the effects), LIMITER (SEL on the
 * mixer's master row), CHORDS and SCALE from PROJECT's fields, MIDI MAPS from the MIDI page. (Until 2026-11-25 the
 * mixer hung under PHRASE alone, the effects to its right and MODS under INST.: not the M8's.) */
static int nav_col;                     /* the column the map was last in: SONG 0 .. TABLE 4 */
static int nav_view(int v, int dir)
{
    static const int8_t ROW2[5] = { V_SONG, V_CHAIN, V_PHRASE, V_INST, V_TABLE };
    const int nc = nav_col < 0 ? 0 : nav_col > 4 ? 4 : nav_col;
    switch (v) {
    case V_SONG:   return dir == NAV_U ? V_PROJECT : dir == NAV_D ? V_MIXER : dir == NAV_R ? V_CHAIN : -1;
    case V_CHAIN:  return dir == NAV_U ? V_PROJECT : dir == NAV_D ? V_MIXER : dir == NAV_L ? V_SONG : V_PHRASE;
    case V_PHRASE: return dir == NAV_U ? V_GROOVE : dir == NAV_D ? V_MIXER : dir == NAV_L ? V_CHAIN : V_INST;
    case V_INST:   return dir == NAV_U ? V_MODS : dir == NAV_D ? V_MIXER : dir == NAV_L ? V_PHRASE : V_TABLE;
    case V_TABLE:  return dir == NAV_D ? V_MIXER : dir == NAV_L ? V_INST : -1;
    case V_PROJECT: return dir == NAV_D ? (nc == 1 ? V_CHAIN : V_SONG) : dir == NAV_R ? V_GROOVE : dir == NAV_U ? V_MIDI : -1;
    case V_GROOVE: return dir == NAV_U ? V_SCALE : dir == NAV_D ? V_PHRASE : dir == NAV_L ? V_PROJECT : V_MODS;
    case V_MODS:   return dir == NAV_U ? V_INST_POOL : dir == NAV_D ? V_INST : dir == NAV_L ? V_GROOVE : -1;
    case V_SCALE:  return dir == NAV_D ? V_GROOVE : dir == NAV_R ? V_INST_POOL : -1;
    case V_INST_POOL: return dir == NAV_D ? V_MODS : dir == NAV_L ? V_SCALE : -1;
    case V_MIXER:  return dir == NAV_U ? ROW2[nc] : dir == NAV_D ? V_FX : -1;
    case V_FX:     return dir == NAV_U ? V_MIXER : dir == NAV_R ? V_EQ : -1;
    case V_EQ:     return dir == NAV_L ? V_FX : dir == NAV_U ? V_MIXER : -1;
    case V_MIDI:   return dir == NAV_D ? V_PROJECT : -1;
    case V_SETTINGS: return dir == NAV_L ? V_PROJECT : -1;
    case V_THEME:  return dir == NAV_L ? V_SETTINGS : -1;     /* (the pages off the map: LEFT goes back out, as HOME does) */
    case V_LIMIT:  return dir == NAV_L ? V_MIXER : -1;
    case V_MAPS:   return dir == NAV_L ? V_MIDI : -1;
    case V_CHORDS: return dir == NAV_L ? ch_back : -1;
    }
    return -1;
}
static void nav_note(int v)             /* a view entered: the map's column it is in, if it has one */
{
    switch (v) {
    case V_SONG: nav_col = 0; break;
    case V_CHAIN: nav_col = 1; break;
    case V_PHRASE: case V_GROOVE: case V_SCALE: nav_col = 2; break;
    case V_INST: case V_MODS: case V_INST_POOL: nav_col = 3; break;
    case V_TABLE: nav_col = 4; break;
    }
}
/* ---- the mini-map: the views as the arrows walk them, bottom right ----
 * The M8's shape, three of its rows (SCALE and the pool above, and the effects below, have no room):
 *      P   G M      PROJECT (over SONG and CHAIN)  GROOVE (over PHRASE)  MODS (over INST.)
 *      S C P I T    SONG CHAIN PHRASE INST TABLE
 *      X            the MIXER, under every column: drawn under the one it would go up to
 * the view shown brightest, the ones a SHIFT + arrow reaches from it dimmer, the rest faintest. */
enum { MM_DX = 6, MM_DY = 10 };         /* (a letter: the pattern font's cell is 6 x 12, so the rows sit 10
                                         * apart -- the glyphs' own ink is 9 tall, and a 12-px step would put the
                                         * map's top row over the pages' own text: MODS' last line reaches y 179) */
/* bottom right, and wholly above the footer: rows 18 and 19 (y 216 on) are the footer's, the hint's row and the
 * status', and nothing else draws there (a view's fields, the monitor, a toast) */
enum { MM_X = 240 - 5 * MM_DX - 2, MM_Y = 18 * 12 - 3 * MM_DY - 6 };
_Static_assert(MM_Y + 3 * MM_DY + 6 <= 18 * 12, "the mini-map runs into the footer's rows");
_Static_assert(MM_Y >= 14 * 12, "the mini-map runs into the pages' own rows");
/* a view's place: its row and the columns it spans (0: none). The letter is drawn at the span's column nav_col is
 * in, else its first. ui_minimap_ok (ui_test) fails if a move in nav_view is not one step in it. */
static int mm_place(int v, int *c0, int *c1, int *r, char *let)
{
    switch (v) {
    case V_SONG: *c0 = *c1 = 0; *r = 1; *let = 'S'; return 1;
    case V_CHAIN: *c0 = *c1 = 1; *r = 1; *let = 'C'; return 1;
    case V_PHRASE: *c0 = *c1 = 2; *r = 1; *let = 'P'; return 1;
    case V_INST: *c0 = *c1 = 3; *r = 1; *let = 'I'; return 1;
    case V_TABLE: *c0 = *c1 = 4; *r = 1; *let = 'T'; return 1;
    case V_PROJECT: *c0 = 0; *c1 = 1; *r = 0; *let = 'P'; return 1;
    case V_GROOVE: *c0 = *c1 = 2; *r = 0; *let = 'G'; return 1;
    case V_MODS: *c0 = *c1 = 3; *r = 0; *let = 'M'; return 1;
    case V_MIXER: *c0 = 0; *c1 = 4; *r = 2; *let = 'X'; return 1;
    }
    return 0;
}
int ui_minimap_ok(void)
{
    const int keep = nav_col;
    int ok = 1;
    for (int nc = 0; nc < 5 && ok; nc++) {
        nav_col = nc;
        for (int v = 0; v < V_COUNT && ok; v++) {
            int a0, a1, ar; char al;
            if (!mm_place(v, &a0, &a1, &ar, &al)) continue;
            for (int d = 0; d < 4; d++) {
                int w = nav_view(v, d), b0, b1, br; char bl;
                if (w < 0 || !mm_place(w, &b0, &b1, &br, &bl)) continue;
                int overlap = a0 <= b1 && b0 <= a1;
                if (d == NAV_U) ok &= br == ar - 1 && overlap;
                if (d == NAV_D) ok &= br == ar + 1 && overlap;
                if (d == NAV_L) ok &= br == ar && b1 + 1 == a0;
                if (d == NAV_R) ok &= br == ar && a1 + 1 == b0;
            }
        }
    }
    nav_col = keep;
    return ok;
}
static void minimap(void)
{
    for (int v = 0; v < V_COUNT; v++) {
        int c0, c1, r; char let;
        if (!mm_place(v, &c0, &c1, &r, &let)) continue;
        int c = nav_col >= c0 && nav_col <= c1 ? nav_col : c0;
        int on = v == view;
        int near = nav_view(v, NAV_R) == view || nav_view(v, NAV_L) == view ||
                   nav_view(v, NAV_U) == view || nav_view(v, NAV_D) == view;
        char s[2] = { let, 0 };
        g_text(MM_X + c * MM_DX, MM_Y + r * MM_DY, &FONT_T, s, on ? C_WHITE : near ? C_LGREY : C_DGREY);
    }
    /* under the map: which bank the current track is in (tracks 1-4 or 5-8), as the M8 shows it -- the keys
     * and the note monitor work on cur_track, so where it sits is worth seeing. */
    for (int i = 0; i < 4; i++) {
        int on = view == V_MIXER && ((cur_track >= 4 ? i >= 2 : i < 2));
        g_rect(MM_X + i * 5, MM_Y + 3 * MM_DY + 2, 4, 3, on ? C_WHITE : C_DGREY);
    }
}

/* ---- the grid ---- */
#define CW 6
#define CH 12
static void put(int col, int row, const char *s, int c) { g_text(col * CW, row * CH, &FONT_T, s, c); }
static void cell(int col, int row, const char *s, int c, int sel)   /* (sel: 1 the cursor, 2 in a selection) */
{
    int w = (int)strlen(s);
    if (sel == 2) {
        g_rect(col * CW, row * CH, w * CW, CH, C_DGREY);
        g_text(col * CW, row * CH, &FONT_T, s, c == C_DGREY ? C_LGREY : c);
    } else if (sel) {
        g_rect(col * CW, row * CH, w * CW, CH, C_WHITE);
        g_text(col * CW, row * CH, &FONT_T, s, C_BLACK);
    } else
        g_text(col * CW, row * CH, &FONT_T, s, c);
}

/* ---- what the cursor points at ---- */
static int cur_chain(void) { return prj.song[song_row][cur_track]; }
static int cur_phrase(void)
{
    int c = cur_chain();
    return c == F8_NONE ? F8_NONE : prj.chains[c].phrase[chain_row];
}
/* last_inst was chosen on purpose: an I cell edited, SEL SEL's new instrument, the pool's pick. (Otherwise it is
 * only what ENV showed an empty phrase, or what the keys last filled in.) */
static uint8_t inst_picked;
/* the instrument for a phrase that names none yet: the one picked on purpose (the M8's "last edited", as the
 * pool's EDIT / SHIFT + LEFT sets it), whichever track plays it; else the track's own; else the last one, if no
 * other track plays it; else a free one (so ENV on a new track's new phrase never opens, and retypes, another
 * track's instrument) */
static int track_inst(void)
{
    if (inst_picked) return last_inst;
    int i = model_track_inst(cur_track);
    if (i >= 0) return i;
    if (!model_inst_on_other_track(last_inst, cur_track)) return last_inst;
    int f = model_free_inst();
    return f >= 0 ? f : last_inst;
}
/* The note a key or a recorded MIDI note will write (the M8's note entry, one of the events a scale quantizes):
 * snapped against the cursor's track's active scale -- its SCA, else the song's SCG, else the project's, the
 * player's resolution, published -- and only with the instrument the note takes on TRANSP (TRANSP off takes the
 * scale with it, as no transpose). What is stored is on the scale; nothing later rewrites it. */
static int note_inst(void);
static int note_entry(int p, int row, int note, int *inst_out)   /* inst_out: the instrument it plays, or -1 (none) */
{
    int inst = -1;
    for (int r = row; r >= 0 && inst < 0; r--)
        if (prj.phrases[p].s[r].inst != F8_NONE) inst = prj.phrases[p].s[r].inst & 0x7F;
    if (inst < 0) inst = note_inst();   /* (none above: the one the note will be written with) */
    if (inst_out) *inst_out = inst;
    if (inst < 0 || prj.insts[inst].type == IT_NONE || !prj.insts[inst].transp)
        return note;
    int d;
    scale_note(note, pv.sc_key[cur_track], &prj.scales[pv.sc_scale[cur_track]], &note, &d);
    return note < 0 ? 0 : note > 127 ? 127 : note;
}
static int inst_at_cursor(void)
{
    int p = cur_phrase();
    if (p == F8_NONE) return track_inst();
    for (int r = ph_row; r >= 0; r--)
        if (prj.phrases[p].s[r].inst != F8_NONE) return prj.phrases[p].s[r].inst & 0x7F;
    for (int r = ph_row + 1; r < F8_STEPS; r++)    /* (above the first one named: that one) */
        if (prj.phrases[p].s[r].inst != F8_NONE) return prj.phrases[p].s[r].inst & 0x7F;
    return track_inst();
}
static int inst_page(int v) { return v == V_INST || v == V_MODS || v == V_INST_POOL; }
/* the instrument in hand: on INST., MODS and the pool the one being edited (inst_num); elsewhere the phrase
 * cursor's. (The slot edited on the instrument pages is the INST field's now -- a normal parameter under the
 * knobs -- and PRESETS is the track everywhere, re-deriving the one shown when it moves.) */
static int cur_inst(void) { return inst_page(view) ? inst_num : inst_at_cursor(); }

/* PERF REC: the performance keys' presses and releases written as commands into the row being played (the cursor's when
 * stopped), in the FX lanes beside what is typed there. Each command says all its family holds, so keys held together
 * are right whichever goes first. The writes wait in a queue (perf_rec_poll) and go in order, a family's one after the
 * other, each as soon as it can: a key's off not on the row of its on (both on one row would play as neither: a tap
 * lasts a row), and none on a row with no lane free, but on the next that has one -- an off is never dropped, as its
 * effect would stick */
static uint8_t perf_key_p[25][2], perf_key_row[25][2], perf_key_gen[25];   /* where each key's press was written
                                                    * (F8_NONE: it was not): its last two, as an off may wait past the next press */
static uint8_t perf_live_p[F8_TRACKS], perf_live_row[F8_TRACKS], perf_live_next[F8_TRACKS];   /* where each track last
                                                    * played, and the phrase that comes after that one */
typedef struct { uint8_t n, gen, down, fresh, live, t, cmd, val, tries, row; } perf_wait_t;
static perf_wait_t perf_wait[48];
static int perf_waits;
enum { PK_NONE, PK_UP, PK_DOWN, PK_LEFT, PK_RIGHT, PK_EDIT, PK_SHIFT, PK_OPTION, PK_PLAY, PK_COUNT };   /* (EDIT: SEL; from it on, held keys;
                                         * PK_x is plat.h's PAD_x + 1: the input's own pad, bit by bit) */
static int pad_role(int n);
static struct { uint8_t p, row; f8_fx_t had[3], put[3]; } perf_shift_put;   /* the last press recorded of the key in
                                                    * SHIFT's place: its row's lanes before and after (perf_rec_drop) */
/* fresh: a retrig or a reverse begun on the row the last one ended on: its off stays, before it, so the row starts
 * a new slice. Else the row holds one of a command, the last: more passes over a phrase do not fill its lanes.
 * 0: no lane */
static int perf_rec_put(int p, int row, int cmd, int val, int fresh)
{
    f8_fx_t *fx = prj.phrases[p].s[row].fx;
    int at = -1, was = -1;
    for (int k = 2; k >= 0; k--) {
        if (fx[k].cmd == FX_NONE) at = k;
        else if (fx[k].cmd == cmd) was = k;
    }
    if (was >= 0 && at >= 0 && fresh && fx[was].val == 0xFF) {
        if (at < was) { fx[at] = fx[was]; at = was; }          /* (the off first: the lanes run in order) */
    } else if (was >= 0) {
        at = was;
        for (int k = was + 1; k < 3; k++) if (fx[k].cmd == cmd) fx[k].cmd = FX_NONE, fx[k].val = 0;
    }
    if (at < 0) return 0;
    fx[at].cmd = (uint8_t)cmd; fx[at].val = (uint8_t)val;
    changed();                                     /* (a recorded performance is an edit: the SAVE light and the
                                                    * unsaved warnings know it) */
    return 1;
}
/* the command a performance key writes, and its value: all its family holds now */
static int perf_rec_says(int n, int t, int *val)
{
    const uint32_t held = (uint32_t)player_perf_bits(t);
    int v = 0, cmd = FX_NONE;
    switch (PERF_KEYS[n].bit) {
    case PERF_DEL: case PERF_REV: case PERF_CHO: cmd = FX_SMX; v = (int)(held & (PERF_CHO | PERF_DEL | PERF_REV)); break;
    case PERF_OCTDN: case PERF_OCTUP: cmd = FX_OCT; v = player_oct(t) & 0xFF; break;   /* (E8 two down, 18 two up, 00 none
                                                     * or both) */
    case PERF_REVR: cmd = FX_RVR; v = held & PERF_REVR ? 1 : 0xFF; break;
    case PERF_BENDUP: case PERF_BENDDN:
        cmd = FX_BND; v = (held & PERF_BENDUP ? 1 : 0) | (held & PERF_BENDDN ? 2 : 0);
        if (v == 3) v = 0;                           /* (both: no bend) */
        break;
    case PERF_SCALE: cmd = FX_SCU; v = held & PERF_SCALE ? 1 : 0; break;
    case PERF_GATE: case PERF_CHOP:
        cmd = FX_GTG; v = (held & PERF_GATE ? 1 : 0) | (held & PERF_CHOP ? 2 : 0);
        if (!v) v = 0xFF;
        break;
    case PERF_LPF: case PERF_HPF: case PERF_WOB4: case PERF_WOB8: case PERF_WOB16:
        cmd = FX_FLS;
        v = (held & PERF_LPF ? 1 : held & PERF_HPF ? 2 : 0) |
            (held & PERF_WOB16 ? 0x30 : held & PERF_WOB8 ? 0x20 : held & PERF_WOB4 ? 0x10 : 0);
        break;
    /* (MUTE is not recorded: a replayed hold with its release edited out would silence the track for good) */
    default:                                       /* (a retrig: the rate sounding now, of those held. The cursor runs
                                                    * on under it and reads its rows' commands, so its off is reached) */
        if (PERF_KEYS[n].rt) { cmd = FX_RTG; v = player_rt(t); if (!v) v = 0xFF; }
    }
    *val = v;
    return cmd;
}
/* the phrase track t plays after the one it is in: its chain's next, the song's next row's first (or the top of its
 * block's), round again; itself where a phrase loops alone */
static uint8_t perf_next_phrase(int t)
{
    const int c = pv.chain[t], k = pv.chain_pos[t] + 1;
    if (pv.mode == PM_PHRASE || c >= F8_CHAINS) return pv.phrase[t];
    if (k < F8_STEPS && prj.chains[c].phrase[k] != F8_NONE) return prj.chains[c].phrase[k];
    if (pv.mode == PM_CHAIN) return prj.chains[c].phrase[0];
    int r = pv.song_row[t] + 1;
    if (r >= F8_SONG_ROWS || prj.song[r][t] == F8_NONE)
        for (r = pv.song_row[t]; r > 0 && prj.song[r - 1][t] != F8_NONE; r--) { }
    const int n = prj.song[r][t];
    return n < F8_CHAINS ? prj.chains[n].phrase[0] : pv.phrase[t];
}
/* one write, if it can go now: 1 it is done with */
static int perf_rec_try(perf_wait_t *w)
{
    const int t = w->t;
    uint8_t *const kp = &perf_key_p[w->n][w->gen], *const kr = &perf_key_row[w->n][w->gen];
    const int playing = pv.mode != PM_STOP && pv.playing[t];
    int p, row;
    if (!w->down && *kp == F8_NONE) return 1;        /* (its press was not written: nothing to let go) */
    if (playing) { p = pv.phrase[t]; row = pv.step[t]; }
    else if (w->live) { p = perf_live_p[t]; row = perf_live_row[t]; }   /* (stopped since: on from where it was) */
    else if (t == cur_track) { p = cur_phrase(); row = ph_row; }
    else { p = *kp; row = *kr; }         /* (the cursor on another track by now: from the press) */
    if (p >= F8_PHRASES || row >= F8_STEPS) return !playing;
    const int rows = playing || (w->down && !w->live) ? 1 : F8_STEPS;
    for (int k = 0; k < rows; k++, row = (row + 1) & 15) {
        if (k && !row && !playing && w->live && perf_live_next[t] < F8_PHRASES) p = perf_live_next[t];
        if (!w->down && p == *kp && row == *kr) continue;
        f8_fx_t had[3];
        memcpy(had, prj.phrases[p].s[row].fx, sizeof had);
        if (!perf_rec_put(p, row, w->cmd, w->val, w->fresh)) continue;
        if (w->down && pad_role(w->n) == PK_SHIFT) {
            perf_shift_put.p = (uint8_t)p; perf_shift_put.row = (uint8_t)row;
            memcpy(perf_shift_put.had, had, sizeof had);
            memcpy(perf_shift_put.put, prj.phrases[p].s[row].fx, sizeof had);
        }
        if (w->down) { *kp = (uint8_t)p; *kr = (uint8_t)row; }
        return 1;
    }
    if (playing) {
        if (w->row != row) { w->row = (uint8_t)row; w->tries++; }
        if (w->tries < 34) return 0;
    }
    /* no lane anywhere: a press is not recorded; an off takes its on away with it */
    if (!w->down) {
        f8_fx_t *fx = prj.phrases[*kp].s[*kr].fx;
        for (int k = 0; k < 3; k++) if (fx[k].cmd == w->cmd) fx[k].cmd = FX_NONE, fx[k].val = 0;
    }
    say("ROW FULL: NO FX LANE");
    return 1;
}
static void perf_rec_poll(void)
{
    int kept = 0;
    for (int i = 0; i < perf_waits; i++) {
        int after = 0;
        for (int k = 0; k < kept; k++) after |= perf_wait[k].t == perf_wait[i].t && perf_wait[k].cmd == perf_wait[i].cmd;
        /* an off that waited, and nothing of its family after it: what is held by now. (Over a recorded pass the row it
         * comes to may just have let go another of the family, held when the key was: that must not come back) */
        int later = 0, now = 0;
        for (int k = i + 1; k < perf_waits; k++) later |= perf_wait[k].t == perf_wait[i].t && perf_wait[k].cmd == perf_wait[i].cmd;
        if (!perf_wait[i].down && !later) { perf_rec_says(perf_wait[i].n, perf_wait[i].t, &now); perf_wait[i].val = (uint8_t)now; }
        if (after || !perf_rec_try(&perf_wait[i])) perf_wait[kept++] = perf_wait[i];
    }
    perf_waits = kept;
    for (int t = 0; t < F8_TRACKS; t++)
        if (pv.mode != PM_STOP && pv.playing[t]) {
            perf_live_p[t] = pv.phrase[t]; perf_live_row[t] = pv.step[t]; perf_live_next[t] = perf_next_phrase(t);
        }
}
static void perf_rec_key(int n, int down)
{
    if (!perf_key(n)) return;
    if (down) { perf_key_gen[n] ^= 1; perf_key_p[n][perf_key_gen[n]] = F8_NONE; }   /* (with the recording off too: a
                                                     * key held as it starts has no press to let go of) */
    if (!perf_rec) return;
    int fresh = 0;
    const int t = perf_key_tr[n];                  /* (the track the key was pressed on) */
    int val = 0;
    const int cmd = perf_rec_says(n, t, &val);
    if (PERF_KEYS[n].bit == PERF_REVR) fresh = down;
    if (PERF_KEYS[n].rt) {
        fresh = down;
        for (int k = 0; k < 25; k++)
            if (k != n && PERF_KEYS[k].rt && perf_held >> k & 1 && perf_key_tr[k] == t) fresh = 0;
    }
    if (cmd == FX_NONE) return;
    if (perf_waits == (int)(sizeof perf_wait / sizeof perf_wait[0])) return;
    static uint8_t live[25];
    if (down) live[n] = pv.mode != PM_STOP && pv.playing[t];
    perf_wait[perf_waits++] = (perf_wait_t){ (uint8_t)n, perf_key_gen[n], (uint8_t)down, (uint8_t)fresh, live[n], (uint8_t)t, (uint8_t)cmd, (uint8_t)val, 0, F8_NONE };
    perf_rec_poll();
}
/* the key in SHIFT's place turned out to be SHIFT (SHIFT + REC, SHIFT + the keys' switch): its press out of the take,
 * the row's lanes as they were, and its release writes nothing */
static void perf_rec_drop(int n)
{
    if (!(perf_held >> n & 1)) return;
    uint8_t *const kp = &perf_key_p[n][perf_key_gen[n]];
    int kept = 0;
    for (int i = 0; i < perf_waits; i++)
        if (perf_wait[i].n != n || perf_wait[i].gen != perf_key_gen[n]) perf_wait[kept++] = perf_wait[i];
    perf_waits = kept;
    if (*kp == perf_shift_put.p && *kp < F8_PHRASES && perf_key_row[n][perf_key_gen[n]] == perf_shift_put.row) {
        f8_fx_t *fx = prj.phrases[*kp].s[perf_shift_put.row].fx;
        for (int k = 0; k < 3; k++)              /* (lane by lane: another key's, written since, stays) */
            if (fx[k].cmd == perf_shift_put.put[k].cmd && fx[k].val == perf_shift_put.put[k].val) fx[k] = perf_shift_put.had[k];
        changed();
    }
    *kp = F8_NONE;
}
static int cur_table(void) { return tb_num >= 0 ? tb_num : cur_inst(); }
/* the instrument whose commands the cell takes (the FX columns and their help): in TABLE an instrument's own table
 * (00-7F) that instrument's, else the instrument in hand */
static int cmd_inst(void) { int t = view == V_TABLE ? cur_table() : -1; return t >= 0 && t < F8_INSTS ? t : cur_inst(); }

/* ---- the grids (SONG, CHAIN, PHRASE, TABLE) as rows and columns of bytes, for the M8's selection mode, copy, cut
 * and paste (operation manual p. 7: SHIFT + OPTION select, OPTION copy, EDIT + OPTION cut, SHIFT + EDIT paste) ----
 * A column is one byte of a row: SONG a track's chain; CHAIN the phrase, TSP; PHRASE note, vel, inst, then each FX
 * command and value; TABLE transpose, vel, then each FX command and value. */
static int grid_view(int v) { return v == V_SONG || v == V_CHAIN || v == V_PHRASE || v == V_TABLE; }
static int grid_rows(void) { return view == V_SONG ? F8_SONG_ROWS : F8_STEPS; }
static int grid_cols(void) { return view == V_SONG ? F8_TRACKS : view == V_CHAIN ? 2 : view == V_PHRASE ? 9 : 8; }
static int grid_row(void) { return view == V_SONG ? song_row : view == V_CHAIN ? chain_row : view == V_PHRASE ? ph_row : tb_row; }
static int grid_col(void) { return view == V_SONG ? cur_track : view == V_CHAIN ? chain_col : view == V_PHRASE ? ph_col : tb_col; }
/* selection mode: an anchor and the cursor; wider (SHIFT + OPTION again) 1 every row of those columns, 2 all */
static uint8_t sel_mode, sel_wide;
static uint32_t sel_chord_t;   /* when the way-in's keys let go: a quick EDIT after it is the M8's clone */
static uint8_t sel_chord_live;  /* the way-in's two keys are still being held */
static int sel_r0, sel_c0;
/* a selection shifted across the phrase's top or bottom (sel_shift): its rows wrap, sel_bk of them from sel_bt
 * (-1: none); valid while the cursor stays on sel_brow -- moved, the selection is plain again from its top */
static int sel_bt = -1, sel_bk, sel_brow;
static void sel_wrap_check(void)
{
    if (sel_bt < 0) return;
    if (!sel_mode || view != V_PHRASE) { sel_bt = -1; return; }
    if (ph_row != sel_brow) { sel_r0 = sel_bt; sel_bt = -1; }
}
static void sel_box(int *r0, int *r1, int *c0, int *c1)
{
    sel_wrap_check();
    int r = grid_row(), c = grid_col();
    *r0 = r < sel_r0 ? r : sel_r0; *r1 = r < sel_r0 ? sel_r0 : r;
    *c0 = c < sel_c0 ? c : sel_c0; *c1 = c < sel_c0 ? sel_c0 : c;
    if (sel_wide >= 1) { *r0 = 0; *r1 = grid_rows() - 1; }
    if (sel_wide >= 2) { *c0 = 0; *c1 = grid_cols() - 1; }
}
static int in_sel(int r, int c)
{
    if (!sel_mode || !grid_view(view)) return 0;
    int r0, r1, c0, c1;
    sel_box(&r0, &r1, &c0, &c1);
    if (sel_bt >= 0) return ((r - sel_bt) & 15) < sel_bk && c >= c0 && c <= c1;
    return r >= r0 && r <= r1 && c >= c0 && c <= c1;
}
static int cmode(int r, int c, int cur) { return cur ? 1 : in_sel(r, c) ? 2 : 0; }   /* (cell's sel: 1 the cursor, 2 selected) */

/* ---- the FX commands' help ----
 * The text is the model's (f8_cmd_desc, beside the names): the footer draws a description alone, and the
 * help popup draws the spelled-out name and its description over it. */
static const char *cmd_help(int cmd) { return f8_cmd_desc(cmd); }

/* the i-th of the commands an instrument offers, and a command's index there */
static int cmd_index(int type, int cmd)
{
    for (int i = 0; ; i++) {
        int c = f8_cmd_for(type, i);
        if (c < 0) return -1;
        if (c == cmd) return i;
    }
}
static int cmd_step(int type, int cmd, int delta)
{
    int i = cmd_index(type, cmd);
    if (i < 0) i = 0;
    i += delta;
    if (i < 0) i = 0;
    for (;;) {
        int c = f8_cmd_for(type, i);
        if (c >= 0) return c;
        i--;
    }
}

/* ---- fields (INST, MODS, PROJECT) ---- */
/* (FK_CDB: an int16 in centi-dB, shown as dB to a tenth, a click 0.1 dB and SEL held 1 dB; FK_HZ: a uint16 in
 * hertz, a click ~3% of it -- a constant pitch step, so 20 hz to 20 khz is not 20,000 clicks -- SEL held 8 times;
 * FK_CENTS: an int16 in centi-semitones (-2400..2400), shown +SS.CC / -SS.CC, a click 1 cent and SEL held 100) */
enum { FK_HEX, FK_SHEX, FK_ENUM, FK_ONOFF, FK_NAME, FK_TYPE, FK_U16, FK_DEC, FK_CDB, FK_HZ, FK_DEST, FK_CENTS,
       FK_INST };   /* (FK_INST: the instrument slot INST. and MODS edit -- inst_num itself, not a byte of the
                     * instrument; the field's pointer is a placeholder, never dereferenced) */
/* (FK_DEST: a modulation destination, stepped through the MODS page's list in the M8's order, f8_mod_dest_at,
 * and shown as its place in it -- the numbers stored are not in that order) */
typedef struct {
    const char *label;
    int row, col;
    int kind;
    uint8_t *p;
    int lo, hi;
    const char *(*name)(int);
    int def;
    int vc;                             /* the value's column; 0: after the label */
    uint8_t name_only;                  /* 1: the value drawn as its name alone, no number (a tight row) */
} field_t;
#define MAXF 48                          /* (40 until 2026-11-25: FMSYNTH's page, its operators' MOD slots
                                         * added, needed 43 and lost CHO, DEL and REV off its end) */
static field_t fields[MAXF];
static int nfields;
static int fields_dropped;              /* a page past MAXF: its rows vanish silently, so the tests count them */
int ui_fields_dropped(void) { return fields_dropped; }
int ui_inst(void) { return cur_inst(); }
int ui_track(void) { return cur_track; }
static void field(const char *label, int row, int col, int kind, void *p, int lo, int hi, const char *(*name)(int), int def)
{
    if (nfields >= MAXF) { fields_dropped++; return; }
    field_t *f = &fields[nfields++];
    f->label = label; f->row = row; f->col = col; f->kind = kind; f->p = p; f->lo = lo; f->hi = hi; f->name = name; f->def = def;
    f->vc = 0; f->name_only = 0;
}
static void field_vc(int vc) { if (nfields) fields[nfields - 1].vc = vc; }   /* the last field's value at vc */
static void field_name_only(void) { if (nfields) fields[nfields - 1].name_only = 1; }   /* ... as its name alone */

static const char *onoff_name(int v) { return v ? "ON" : "OFF"; }
static const char *mod_dest_name_cur(int d) { return f8_mod_dest_name(prj.insts[cur_inst()].type, d); }
static const char *fm_shape_name(int s)
{
    static const char *N[] = { "SIN", "SW2", "SW3", "SW4", "SW5", "TRI", "SAW", "SQU", "PUL", "IMP", "SW6", "NOI" };
    return N[s % 10];
}
static const char *fm_algo_name(int a)
{
    static const char *N[] = { "A>B>C>D", "[A+B]>C>D", "[A>B+C]>D", "[A>B+A>C]>D", "[A+B+C]>D", "[A>B>C]+[A>B>D]",
                               "[A>B]+[C>D]", "[A>B]+[A>C]+[A>D]", "[A>B]+[A>C]+D", "[A>B]+C+D", "A+B+C+D", "[A>B>C]+D" };
    return N[a % 12];
}
static const char *smp_name(int i) { return snd_sample_name(i); }
static const char *midi_off_name(int v) { return v == MIDI_OFF ? "OFF" : ""; }
static const char *macro_name(int s) { return macro_shape_name(s); }

/* HYPERSYN's CHORD: the bank chord's offsets beside its number ("+02 +04", scale steps; edited on CHORDS, SEL
 * there), and its SCALE: a song scale's name, or the track's */
static const char *hyper_chord_name(int c)
{
    static char b[28];
    int n = 0;
    for (int i = 0; i < F8_CHORD_N && c >= 0 && c < F8_CHORDS; i++) {
        int o = prj.chords[c][i];
        if (o == F8_CHORD_OFF) continue;
        int a = o < 0 ? -o : o;
        b[n++] = o < 0 ? '-' : '+';
        b[n++] = HEX[(a >> 4) & 15]; b[n++] = HEX[a & 15];
        b[n++] = ' ';
    }
    if (!n) return "ROOT ALONE";
    b[n - 1] = 0;
    return b;
}
static const char *hyper_scale_name(int v) { return v >= 1 && v <= HP_SCALE_SLOTS ? prj.scales[v - 1].name : "TRACK'S"; }

static uint8_t kit_go;                  /* (DRUMSYN's KIT row: a trigger, nothing reads it) */
static const char *kit_name(int v) { (void)v; return "SEL: MAKE"; }   /* (ends at 19: CHO is at 21) */
static void inst_fields(f8_inst_t *in)
{
    nfields = 0;
    /* the slot edited: a normal parameter at the page's top (row 1, under the header), as any field. PRESETS is
     * the track now, so the instrument needed a knob of its own. */
    field("INST", 1, 0, FK_INST, (uint8_t *)&inst_num, 0, F8_INSTS - 1, 0, 0);
    field("TYPE", 2, 0, FK_TYPE, &in->type, 0, IT_COUNT - 1, f8_inst_type_name, IT_NONE);
    field("NAME", 3, 0, FK_NAME, in->name, 0, 0, 0, 0);
    field("SCALE+TRP", 4, 0, FK_ONOFF, &in->transp, 0, 1, onoff_name, 1);   /* (the M8's TRANSP: the scale's own on/off, and the transpose's) */
    field("TABLE TIC", 4, 18, FK_HEX, &in->tic, 0, 255, 0, 1);
    if (in->type == IT_NONE) return;
    if (in->type == IT_WAVSYNTH) {
        field("SHAPE", 6, 0, FK_ENUM, &in->p[WP_SHAPE], 0, WS_SHAPES - 1, f8_shape_name, WS_PULSE50);
        field("SIZE", 7, 0, FK_HEX, &in->p[WP_SIZE], 0, 255, 0, 0);
        field("MULT", 8, 0, FK_HEX, &in->p[WP_MULT], 0, 255, 0, 0);
        field("WARP", 9, 0, FK_HEX, &in->p[WP_WARP], 0, 255, 0, 0);
        field("MIRROR", 10, 0, FK_HEX, &in->p[WP_MIRROR], 0, 255, 0, 0);
    } else if (in->type == IT_MACROSYN) {
        field("SHAPE", 6, 0, FK_ENUM, &in->p[XP_SHAPE], 0, MACRO_SHAPES - 1, macro_name, 0);
        field("TIMBRE", 7, 0, FK_HEX, &in->p[XP_TIMBRE], 0, 255, 0, 0x80);
        field("COLOR", 8, 0, FK_HEX, &in->p[XP_COLOR], 0, 255, 0, 0x80);
        field("REDUX", 9, 0, FK_HEX, &in->p[XP_REDUX], 0, 255, 0, 0);
        field("DEGRADE", 10, 0, FK_HEX, &in->p[XP_DEGRADE], 0, 255, 0, 0);
    } else if (in->type == IT_HYPERSYN) {
        /* SHAPE: the tones' wave; CHORD: the bank chord a note plays when its row names none (SEL: the CHORDS
         * page, at it); then SHIFT SWARM WIDTH SUBOSC, and the SCALE its offsets count in */
        field("SHAPE", 5, 0, FK_ENUM, &in->p[HP_SHAPE], 0, HYPER_SHAPES - 1, hyper_shape_name, 0);
        field("CHORD", 6, 0, FK_HEX, &in->p[HP_CHORD], 0, F8_CHORDS - 1, hyper_chord_name, 0);
        field("SHIFT", 7, 0, FK_HEX, &in->p[HP_SHIFT], 0, 255, 0, 0);
        field("SWARM", 8, 0, FK_HEX, &in->p[HP_SWARM], 0, 255, 0, 0x40);
        field("WIDTH", 9, 0, FK_HEX, &in->p[HP_WIDTH], 0, 255, 0, 0x80);
        field("SUBOSC", 10, 0, FK_HEX, &in->p[HP_SUBOSC], 0, 255, 0, 0);
        field("SCALE", 11, 0, FK_HEX, &in->p[HP_SCALE], 0, HP_SCALE_SLOTS, hyper_scale_name, HP_SCALE_TRACK);
    } else if (in->type == IT_DRUMSYN) {
        field("MODEL", 6, 0, FK_ENUM, &in->p[DP_MODEL], 0, DRUM_MODES - 1, drum_model_name, 0);
        field("DECAY", 7, 0, FK_HEX, &in->p[DP_DECAY], 0, 255, 0, 0x80);
        field("TONE", 8, 0, FK_HEX, &in->p[DP_TONE], 0, 255, 0, 0x80);
        /* the type's own fourth control (the kick's DRIVE, the clap's SPREAD, the hats' SIZZLE, the tom's BEND,
         * the snare's SNAPPY, the rim's DRIVE, the bell's STRIKE): EXTRA, as its meaning is the type's */
        field("EXTRA", 9, 0, FK_HEX, &in->p[DP_EXTRA], 0, 255, 0, 0x80);
        field("LEVEL", 10, 0, FK_HEX, &in->p[DP_LEVEL], 0, 255, 0, 0x80);
        field("KIT", 11, 0, FK_ONOFF, &kit_go, 0, 1, kit_name, 0);   /* (a trigger, as PROJECT's NEW: SEL makes a
                                                                     * kit in the first free bank; this one stays.
                                                                     * Row 11, under LEVEL: the cursor's next row
                                                                     * down, its column the nearest -- on 12 the
                                                                     * mixer column's CHO came first) */
    } else if (in->type == IT_MIDIOUT) {
        /* (no sound: no filter, mixer or modulation; the ten CC slots in two columns, A-E and F-J) */
        static const char *CCN[MIDI_CCS] = { "CC A", "CC B", "CC C", "CC D", "CC E",
                                             "CC F", "CC G", "CC H", "CC I", "CC J" };
        field("CHANNEL", 5, 0, FK_DEC, &in->p[MP_CHAN], 1, 16, 0, 1);
        field("BANK", 6, 0, FK_HEX, &in->p[MP_BANK], 0, MIDI_OFF, midi_off_name, MIDI_OFF);
        field("PROGRAM", 7, 0, FK_HEX, &in->p[MP_PROG], 0, MIDI_OFF, midi_off_name, MIDI_OFF);
        field("SCALE", 8, 0, FK_HEX, &in->p[MP_SCALE], 0, HP_SCALE_SLOTS, hyper_scale_name, HP_SCALE_TRACK);   /* (its chords',
                                                                     * as HYPERSYN's SCALE) */
        for (int i = 0; i < MIDI_CCS; i++) {
            int row = 10 + i % 5, col = i < 5 ? 0 : 21;
            field(CCN[i], row, col, FK_HEX, &in->p[MP_CC + i], 0, 127, 0, MIDI_CC_DEFAULT[i]);
            field("", row, col + 11, FK_HEX, &in->p[MP_CCV + i], 0, MIDI_OFF, midi_off_name, MIDI_OFF);
        }
        return;
    } else if (in->type == IT_SAMPLER) {
        int m = in->p[SP_PLAY] % SM_MODES;
        field("SAMPLE", 5, 0, FK_ENUM, &in->p[SP_SAMPLE], 0, snd_sample_count() - 1, smp_name, 13);
        field("PLAY", 6, 0, FK_ENUM, &in->p[SP_PLAY], 0, SM_MODES - 1, f8_play_name, SM_FWD);
        if (m >= SM_REPITCH) field("STEPS", 6, 21, FK_HEX, &in->p[SP_STEPS], 1, 255, 0, 0x10);
        field("SLICE", 7, 0, FK_ONOFF, &in->p[SP_SLICE], 0, 1, onoff_name, 1);
        field("START", 8, 0, FK_HEX, &in->p[SP_START], 0, 255, 0, 0);
        field("LOOP ST", 9, 0, FK_HEX, &in->p[SP_LOOP], 0, 255, 0, 0);
        field("LENGTH", 10, 0, FK_HEX, &in->p[SP_LENGTH], 0, 255, 0, 0xFF);
        field("DETUNE", 11, 0, FK_HEX, &in->p[SP_DETUNE], 0, 255, 0, 0x80);
        field("DEGRADE", 12, 0, FK_HEX, &in->p[SP_DEGRADE], 0, 255, 0, 0);
    } else {
        field("ALGO", 5, 0, FK_ENUM, &in->p[FP_ALGO], 0, 11, fm_algo_name, 0);
        static const char *OPN[4] = { "A", "B", "C", "D" };
        for (int o = 0; o < 4; o++) {
            uint8_t *op = &in->p[FP_OP + o * FP_OP_SIZE];
            field(OPN[o], 7 + o, 0, FK_ENUM, &op[FP_OP_SHAPE], 0, 11, fm_shape_name, 0);
            field("", 7 + o, 9, FK_HEX, &op[FP_OP_RATIO], 1, 255, 0, 0x10);
            field("", 7 + o, 13, FK_HEX, &op[FP_OP_LEVEL], 0, 255, 0, 0x80);
            field("", 7 + o, 17, FK_HEX, &op[FP_OP_FB], 0, 255, 0, 0);
            /* its two MOD slots: which of MOD1-4 drives its LEV, RAT, PIT or FBK (the M8's; below them) */
            field("", 7 + o, 22, FK_ENUM, &in->p[FP_OPMOD + o * 2], 0, FM_OPMOD_COUNT - 1, f8_opmod_name, 0);
            field_vc(22);
            field("", 7 + o, 29, FK_ENUM, &in->p[FP_OPMOD + o * 2 + 1], 0, FM_OPMOD_COUNT - 1, f8_opmod_name, 0);
            field_vc(29);
        }
        field("MOD1", 11, 0, FK_HEX, &in->p[FP_MOD], 0, 255, 0, 0xFF);
        field("MOD2", 11, 11, FK_HEX, &in->p[FP_MOD + 1], 0, 255, 0, 0); field_vc(16);
        field("MOD3", 12, 0, FK_HEX, &in->p[FP_MOD + 2], 0, 255, 0, 0);
        field("MOD4", 12, 11, FK_HEX, &in->p[FP_MOD + 3], 0, 255, 0, 0); field_vc(16);
    }
    field("FILTER", 13, 0, FK_ENUM, &in->filter, 0, FLT_COUNT - 1, f8_filter_name, 0);
    field("CUTOFF", 14, 0, FK_HEX, &in->cutoff, 0, 255, 0, 255);
    field("RES", 15, 0, FK_HEX, &in->res, 0, 255, 0, 0);
    /* the mixer's column, on the right: beside the engine's rows -- FMSYNTH's under its grid, whose MOD A / B
     * columns take the right half of rows 7-10 (they were drawn over each other there) */
    const int mr = in->type == IT_FMSYNTH ? 11 : 7;
    field("AMP", mr, 21, FK_HEX, &in->amp, 0, 255, 0, 0);
    field("LIM", mr + 1, 21, FK_ENUM, &in->lim, 0, LIM_COUNT - 1, f8_lim_name, 0);
    field("PAN", mr + 2, 21, FK_HEX, &in->pan, 0, 255, 0, 0x80);
    field("DRY", mr + 3, 21, FK_HEX, &in->dry, 0, 255, 0, 0xC0);
    field("CHO", mr + 4, 21, FK_HEX, &in->cho, 0, 255, 0, 0);
    field("DEL", mr + 5, 21, FK_HEX, &in->del, 0, 255, 0, 0);
    field("REV", mr + 6, 21, FK_HEX, &in->rev, 0, 255, 0, 0);
}

static void mods_fields(f8_inst_t *in)
{
    nfields = 0;
    field("INST", 1, 0, FK_INST, (uint8_t *)&inst_num, 0, F8_INSTS - 1, 0, 0);   /* (as INST.'s: the slot edited) */
    static const char *SLOT[4] = { "MOD1", "MOD2", "MOD3", "MOD4" };
    for (int i = 0; i < 4; i++) {
        f8_mod_t *m = &in->mod[i];
        int row = i & 1 ? 10 : 2, col = i >= 2 ? 21 : 0;
        field(SLOT[i], row, col, FK_ENUM, &m->type, 0, MT_COUNT - 1, f8_mod_type_name, MT_OFF);
        field("DEST", row + 1, col, FK_DEST, &m->dest, 0, MD_OFFERED - 1, mod_dest_name_cur, MD_OFF);
        switch (m->type) {
        case MT_AHD:
            field("AMT", row + 2, col, FK_HEX, &m->amt, 0, 255, 0, 255);
            field("ATK", row + 3, col, FK_HEX, &m->a, 0, 255, 0, 0);
            field("HOLD", row + 4, col, FK_HEX, &m->b, 0, 255, 0, 0);
            field("DEC", row + 5, col, FK_HEX, &m->c, 0, 255, 0, 0x80);
            break;
        case MT_ADSR:
            field("AMT", row + 2, col, FK_HEX, &m->amt, 0, 255, 0, 255);
            field("ATK", row + 3, col, FK_HEX, &m->a, 0, 255, 0, 0);
            field("DEC", row + 4, col, FK_HEX, &m->b, 0, 255, 0, 0x80);
            field("SUS", row + 5, col, FK_HEX, &m->c, 0, 255, 0, 0x80);
            field("REL", row + 6, col, FK_HEX, &m->d, 0, 255, 0, 0x80);
            break;
        case MT_DRUM:
            field("AMT", row + 2, col, FK_HEX, &m->amt, 0, 255, 0, 255);
            field("PEAK", row + 3, col, FK_HEX, &m->a, 0, 255, 0, 0x20);
            field("BODY", row + 4, col, FK_HEX, &m->b, 0, 255, 0, 0x40);
            field("DEC", row + 5, col, FK_HEX, &m->c, 0, 255, 0, 0x80);
            break;
        case MT_LFO:
            field("AMT", row + 2, col, FK_SHEX, &m->amt, -128, 127, 0, 0x7F);
            field("OSC", row + 3, col, FK_ENUM, &m->a, 0, LFO_SHAPES - 1, f8_lfo_shape_name, 0);
            field("TRIG", row + 4, col, FK_ENUM, &m->b, 0, LFO_TRIGS - 1, f8_lfo_trig_name, 0);
            field("FREQ", row + 5, col, FK_HEX, &m->c, 0, 255, 0, 0x10);
            break;
        case MT_TRIG:
            field("AMT", row + 2, col, FK_SHEX, &m->amt, -128, 127, 0, 0x7F);
            field("SRC", row + 3, col, FK_HEX, &m->src, 0, 0x87, 0, 0);
            field("ATK", row + 4, col, FK_HEX, &m->a, 0, 255, 0, 0);
            field("HOLD", row + 5, col, FK_HEX, &m->b, 0, 255, 0, 0);
            field("DEC", row + 6, col, FK_HEX, &m->c, 0, 255, 0, 0x80);
            break;
        case MT_TRACK:
            field("AMT", row + 2, col, FK_HEX, &m->amt, 0, 255, 0, 255);
            field("SRC", row + 3, col, FK_ENUM, &m->src, 0, TRK_SRCS - 1, f8_track_src_name, TRK_NOTE);
            field("LVAL", row + 4, col, FK_HEX, &m->b, 0, 255, 0, 0);
            field("HVAL", row + 5, col, FK_HEX, &m->c, 0, 255, 0, 255);
            break;
        }
    }
}

/* ---- the CPU test (PROJECT): the audio interrupt's load (the platform's figures: app_audio's time against a
 * half's 5.8 ms), and projects that load it. SEL on the row runs what K1 picked: MAX reset (to read an own song's), or
 * RUN ALL, every test in turn (they replace the project). ---- */
static uint8_t cpu_pick;                /* 0 RESET MAX, 1 RUN ALL */
static uint32_t cpu_drawn, cpu_reset_at;   /* (cpu_reset_at: MAX reset once the test has played half a second) */
enum { CT_NONE, CT_HARMONICS, CT_MACRO_HEAVY, CT_ENGINES, CT_HYPER, CT_HARM_FX, CT_USER, CT_HYPER4, CT_COUNT };
static const char *cpu_pick_name(int t) { return t ? "SEL: RUN ALL" : "SEL: RESET MAX"; }
static void cpu_test_load(int which)
{
    /* HYPER TRK1-4: HYPER X8's first four tracks alone, a song all on one side: the cores share it (snd_split) */
    const int four = which == CT_HYPER4;
    if (four) which = CT_HYPER;
    /* MACRO HEAVY: the eight costliest MACROSYN models on the host (PLAN.md): HARMONICS, SQR X3, SIN/TRI, CYMBAL,
     * WAVE X4, PLUCKED, VOW FOF (the deepest stack), SAW SWARM */
    static const uint8_t HEAVY[8] = { 24, 10, 3, 35, 40, 28, 23, 14 };
    player_stop();
    model_new();
    undo_clear();
    snd_bank_bench(which == CT_USER);   /* (USER SMP: the stand-in bank, ADPCM over the built-ins' bytes, until
                                         * another song comes in: NEW, LOAD, a reset) */
    memcpy(prj.name, "CPU TEST", 8);
    prj.tempo = 140;
    if (which == CT_HYPER) {            /* HYPERSYN's worst case: a bank chord of all six offsets */
        static const int8_t SIX[F8_CHORD_N] = { 2, 4, 6, 8, 10, 12 };
        memcpy(prj.chords[0x0F], SIX, sizeof SIX);
    }
    for (int t = 0; t < (four ? 4 : F8_TRACKS); t++) {
        f8_inst_t *in = &prj.insts[t];
        int type = which == CT_HYPER ? IT_HYPERSYN : which == CT_USER ? IT_SAMPLER : which != CT_ENGINES ? IT_MACROSYN :
                   t < 3 ? IT_SAMPLER : t < 5 ? IT_FMSYNTH : t < 7 ? IT_WAVSYNTH : IT_MACROSYN;
        model_inst_default(in, type);
        memcpy(in->name, "CPU TEST", 8);
        in->mod[0].dest = MD_OFF;       /* (no envelope closes a voice: every track sounds all the time) */
        in->filter = FLT_LP; in->cutoff = 0xA0; in->res = 0x40;
        if (type == IT_MACROSYN) {
            in->p[XP_SHAPE] = which == CT_HARMONICS || which == CT_HARM_FX ? 24 : HEAVY[t];
            if (which == CT_HARM_FX) in->cho = in->del = in->rev = 0x40;   /* (HARMONICS X8 with the three sends:
                                                                         * the effects' share, the reverb's on core 2) */
            in->mod[2].dest = MD_ENGINE;    /* an LFO on TIMBRE */
            in->mod[2].amt = 0x40;
        }
        if (type == IT_HYPERSYN) {      /* HYPERSYN's worst case: seven tones, all of them heard, both channels,
                                         * the sub, and the sends on */
            in->p[HP_SHAPE] = 1;        /* (a wave: a little dearer than SAW) */
            in->p[HP_CHORD] = 0x0F;     /* bank chord 0F made six offsets below: seven tones */
            in->p[HP_SHIFT] = 0x80;
            in->p[HP_SWARM] = 0x80;
            in->p[HP_WIDTH] = 0xFF;
            in->p[HP_SUBOSC] = 0x40;
            in->cho = in->del = in->rev = 0x40;
        }
        if (which == CT_USER) {         /* a bank sample's worst cases, the ADPCM's: half the tracks reverse
                                         * ping-pong (a window behind: decoded from its block's start), half OSC
                                         * over the whole sample (the step at its cap, 8 frames a frame) */
            int u = SMP_BANK_FIRST + t;
            in->p[SP_SAMPLE] = (uint8_t)u;
            in->p[SP_SID] = (uint8_t)snd_sample_id(u); in->p[SP_SID + 1] = (uint8_t)(snd_sample_id(u) >> 8);
            in->p[SP_SLICE] = 0;
            in->p[SP_PLAY] = t < 4 ? SM_REVPP : SM_OSC;
        }
        if (type == IT_FMSYNTH) in->p[FP_OP + FP_OP_FB] = 0x40;
        if (type == IT_WAVSYNTH) in->p[WP_SHAPE] = WS_SAW;
        prj.song[0][t] = (uint8_t)t;
        prj.chains[t].phrase[0] = (uint8_t)t;
        for (int s = 0; s < F8_STEPS; s++)   /* (USER SMP: an octave up, the reverse ones' step past 2) */
            prj.phrases[t].s[s].note = (uint8_t)(41 + (which == CT_USER ? 12 : 0) + t * 3 + (s * 7) % 12);
        prj.phrases[t].s[0].inst = (uint8_t)t;
    }
    changed();
    player_play_song(0);                /* (it plays at once; MAX starts over once it is under way) */
    cpu_reset_at = plat_ms() + 500u;
    if (!cpu_reset_at) cpu_reset_at = 1;
}
void ui_cpu_test(int which)             /* (ui.h: for the tests) */
{
    if (which > CT_NONE && which < CT_COUNT) cpu_test_load(which);
}

/* RUN ALL: stopped, then each test, RA_MS apiece (MAX reset half a second in, as one alone), the figures kept;
 * then a page of them all (any key closes it). One flash, one look. */
#define RA_MS 8000u
#define RA_N 8
static const uint8_t RA_TEST[RA_N] = { CT_NONE, CT_HARMONICS, CT_MACRO_HEAVY, CT_ENGINES, CT_HARM_FX, CT_HYPER,
                                       CT_HYPER4, CT_USER };
static uint8_t ra_step, ra_show;        /* ra_step: 1 + the test running (0: none) */
static uint32_t ra_t;
static struct { uint16_t max, c2, late; uint8_t c2_on; uint16_t st[5]; } ra_res[RA_N];
static plat_bt_t ra_bt;                 /* Bluetooth over the whole run (at its start, until it ends) */
static void ra_start(int i)
{
    if (!i) plat_bt(&ra_bt);
    ra_step = (uint8_t)(i + 1);
    ra_t = plat_ms();
    if (RA_TEST[i] == CT_NONE) {        /* stopped: what runs with nothing playing */
        player_stop();
        cpu_reset_at = plat_ms() + 500u;
        if (!cpu_reset_at) cpu_reset_at = 1;
    } else cpu_test_load(RA_TEST[i]);
    say("RUN ALL: WAIT ~65 S");
}
static void ra_poll(uint32_t now)
{
    if (!ra_step || now - ra_t < RA_MS) return;
    int i = ra_step - 1;
    plat_cpu_t c;
    plat_cpu(&c, 0);
    player_view_t v;
    player_view(&v);
    uint32_t h = c.half_us ? c.half_us : 5804;
    ra_res[i].max = (uint16_t)(c.max_us * 100 / h);
    ra_res[i].c2 = (uint16_t)(c.c2_max_us * 100 / h);
    ra_res[i].c2_on = c.c2_state == PLAT_C2_ON;
    ra_res[i].late = (uint16_t)(c.late > 999 ? 999 : c.late);
    for (int k = 0; k < 5; k++) ra_res[i].st[k] = (uint16_t)(v.st_max[k] * 100 / h);
    if (i + 1 < RA_N) { ra_start(i + 1); return; }
    ra_step = 0;
    player_stop();
    snd_bank_bench(0);                  /* (the last test's stand-in bank: the real one again) */
    plat_bt_t b;
    plat_bt(&b);
    if (b.lost == ra_bt.lost && b.events >= ra_bt.events) {   /* (the same connection: the run's part of its figures) */
        b.events -= ra_bt.events; b.heard -= ra_bt.heard; b.bad -= ra_bt.bad;
    }
    b.lost -= ra_bt.lost;
    ra_bt = b;
    ra_show = 1;
    dirty = 1;
}
/* a connection: how many of its turns were heard, the packets that came damaged, the connections lost */
static void bt_figures(int x, int y, const plat_bt_t *b)
{
    uint32_t q = !b->events || b->heard >= b->events ? 100u : b->events > 40000000u ?
                 b->heard / (b->events / 100u) : b->heard * 100u / b->events;
    put(x, y, "HEARD", C_DGREY); put(x + 6, y, dec((int)q), C_LGREY); put(x + 6 + (int)strlen(dec((int)q)), y, "%", C_DGREY);
    put(x + 12, y, "BAD", C_DGREY); put(x + 16, y, dec((int)(b->bad > 99999u ? 99999u : b->bad)), C_LGREY);
    put(x + 23, y, "LOST", C_DGREY); put(x + 28, y, dec((int)(b->lost > 9999u ? 9999u : b->lost)), C_LGREY);
}
static void draw_runall(void)
{
    put(0, 0, "CPU: RUN ALL", C_WHITE);
    put(20, 0, "BUILD " F8_BUILD, C_DGREY);
    put(0, 2, "TEST          MAX C2  LATE VO FX", C_DGREY);
    static const char *N[RA_N] = { "STOPPED", "HARMONICS X8", "MACRO HEAVY", "ENGINES MIX", "HARM+FX X8", "HYPER X8",
                                   "HYPER TRK1-4", "USER SMP X8" };
    for (int i = 0; i < RA_N; i++) {
        int r = 3 + i * 2;
        put(0, r, N[i], C_LGREY);
        put(14, r, dec(ra_res[i].max), ra_res[i].max >= 100 || ra_res[i].late ? C_LCYAN : C_WHITE);
        put(18, r, ra_res[i].c2_on ? dec(ra_res[i].c2) : "OFF", ra_res[i].c2_on ? C_WHITE : C_LCYAN);
        put(22, r, dec(ra_res[i].late), ra_res[i].late ? C_LCYAN : C_WHITE);
        put(27, r, dec(ra_res[i].st[0]), C_LGREY);
        put(30, r, dec(ra_res[i].st[1]), C_LGREY);
    }
    put(0, 1, "WORST HALF, %. C2: CORE 2", C_DGREY);
    if (ra_bt.state >= PLAT_BT_JOINING && ra_bt.state <= PLAT_BT_READY) {   /* (one photo has it all) */
        put(0, 18, "BT", C_LGREEN);
        bt_figures(3, 18, &ra_bt);
    } else if (ra_bt.state != PLAT_BT_NONE) {
        put(0, 18, ra_bt.state <= PLAT_BT_FAILED ? "BLUETOOTH OFF" : "BLUETOOTH NOT CONNECTED", C_LGREY);
        if (ra_bt.lost) { put(26, 18, "LOST", C_DGREY); put(31, 18, dec((int)(ra_bt.lost > 9999u ? 9999u : ra_bt.lost)), C_LGREY); }
    }
    put(0, 19, "ANY KEY: BACK", C_LGREEN);
}

static uint8_t new_go;                  /* (the PROJECT page's NEW row: nothing reads it) */
static const char *new_name(int v) { (void)v; return "SEL: NEW SONG"; }   /* (as CPU TEST's "SEL: RESET MAX") */
static uint8_t ver_go;                  /* (the settings' VERSION row: read-only, nothing reads it) */
static const char *version_name(int v)  /* ("0.1 AE63194A": no stdio on the device, so the join by hand) */
{
    static char s[24];
    int i = 0, k = 0;
    while (F8_VERSION[i] && i < 10) { s[i] = F8_VERSION[i]; i++; }
    s[i++] = ' ';
    while (F8_BUILD[k] && i < (int)sizeof s - 1) { s[i] = F8_BUILD[k]; i++; k++; }
    s[i] = 0;
    return s;
}
static uint8_t chords_go;               /* (the PROJECT page's CHORDS row: a way in, as NEW's) */
static const char *chords_name(int v) { (void)v; return "SEL: EDIT"; }
/* LIVE QUANTIZE: where SEL + PLAY's queue takes over (player.c: q_due_at_end) */
static const char *live_quant_name(int v) { return v ? "STEPS" : "CHAIN END"; }
static void proj_fields(void)
{
    nfields = 0;
    field("NAME", 2, 0, FK_NAME, prj.name, 0, 0, 0, 0);
    field("TEMPO", 3, 0, FK_U16, &prj.tempo, 20, 400, 0, 120);
    field("TRANSPOSE", 4, 0, FK_SHEX, &prj.transpose, -128, 127, 0, 0);
    field("LIVE QUANT", 5, 0, FK_HEX, &prj.quantize, 0, 16, live_quant_name, 0);
    field("SWING A", 6, 0, FK_HEX, &prj.grooves[0].t[0], 1, 24, 0, 6);
    field("SWING B", 7, 0, FK_HEX, &prj.grooves[0].t[1], 1, 24, 0, 6);
    field("CLOCK OUT", 6, 14, FK_ONOFF, &prj.clock_out, 0, 1, onoff_name, 1);
    field("MAIN", 9, 0, FK_HEX, &prj.vol_main, 0, 255, 0, 255);
    static const char *TN[8] = { "TRACK 1", "TRACK 2", "TRACK 3", "TRACK 4", "TRACK 5", "TRACK 6", "TRACK 7", "TRACK 8" };
    for (int t = 0; t < 8; t++) field(TN[t], 10 + (t & 3), t < 4 ? 0 : 14, FK_HEX, &prj.vol_track[t], 0, 255, 0, 255);
    field("CHORUS", 15, 0, FK_HEX, &prj.vol_cho, 0, 255, 0, 255);
    field("DELAY", 16, 0, FK_HEX, &prj.vol_del, 0, 255, 0, 255);
    field("REVERB", 17, 0, FK_HEX, &prj.vol_rev, 0, 255, 0, 255);
    field("SCALE", 17, 14, FK_HEX, &prj.scale, 0, 15, scale_slot_name, 0);   /* (SEL: open V_SCALE) */
    field("CHORDS", 16, 14, FK_ONOFF, &chords_go, 0, 1, chords_name, 0);   /* (SEL: open V_CHORDS, the bank) */
    field("NEW", 14, 0, FK_ONOFF, &new_go, 0, 1, new_name, 0);   /* (a trigger, not a value: SEL makes the song; its
                                                                  * own byte, so no knob or REC upsets a real setting,
                                                                  * and the pointer says which field it is; the name
                                                                  * says what SEL does, as CPU TEST's does. Row 18 is
                                                                  * the footer's) */
}

static int *field_cursor_of(int v) { return v == V_INST ? &inst_field : v == V_MODS ? &mods_field : v == V_MIXER ? &mixer_field : v == V_MIDI ? &midi_field : v == V_FX ? &fx_field : v == V_SETTINGS ? &settings_field : v == V_SCALE ? &scale_field : v == V_LIMIT ? &limit_field : v == V_THEME ? &theme_field : &proj_field; }
static int maps_row, maps_col, maps_top; /* the MIDI MAPS page's cursor: the mapping, CC / MIN / MAX, the first shown */
static uint8_t maps_go;                 /* (the MIDI page's MAPPINGS row: a way in, as PROJECT's CHORDS) */
static const char *maps_go_name(int v);
static void midi_fields(void)
{
    static const char *TRK[F8_TRACKS] = { "TRK1", "TRK2", "TRK3", "TRK4", "TRK5", "TRK6", "TRK7", "TRK8" };
    nfields = 0;
    field("SYNC IN", 1, 0, FK_ENUM, &prj.midi_sync_in, 0, 7, f8_sync_in_name, 0); field_vc(15);
    field("REC NOTE CH", 2, 0, FK_ENUM, &prj.midi_rec_chan, 0, 16, f8_midi_chan_name, 0); field_vc(15);
    field("REC VELOCITY", 3, 0, FK_ONOFF, &prj.midi_rec_vel, 0, 1, onoff_name, 0); field_vc(15);
    field("REC DEL/KIL", 4, 0, FK_ONOFF, &prj.midi_rec_del, 0, 1, onoff_name, 0); field_vc(15);
    field("CONTROL MAP CH", 5, 0, FK_ENUM, &prj.midi_map_chan, 0, 16, f8_midi_chan_name, 0); field_vc(15);
    field("SONGROW CUE CH", 6, 0, FK_ENUM, &prj.midi_cue_chan, 0, 16, f8_midi_chan_name, 0); field_vc(15);
    field("CLOCK OUT", 7, 0, FK_ONOFF, &prj.clock_out, 0, 1, onoff_name, 1); field_vc(15);
    /* a track a row: the channel it answers on, the instrument it plays, whether a program change picks it,
     * and how the tracks sharing a channel share the notes */
    for (int t = 0; t < F8_TRACKS; t++) {
        int r = 8 + t;
        /* (TRK1 OFF  IN --  PG OFF  MD MONO: the names alone, the numbers beside them ran into the next label) */
        field(TRK[t], r, 0, FK_ENUM, &prj.midi_ch[t], 0, 16, f8_midi_chan_name, 0); field_vc(5); field_name_only();
        field("IN", r, 10, FK_HEX, &prj.midi_tinst[t], 0, 0xFF, 0, F8_NONE); field_vc(13);
        field("PG", r, 17, FK_ONOFF, &prj.midi_tpg[t], 0, 1, onoff_name, 0); field_vc(20); field_name_only();
        field("MD", r, 25, FK_ENUM, &prj.midi_tmode[t], 0, MM_POLY, f8_tmode_name, MM_MONO); field_vc(28); field_name_only();
    }
    field("MAPPINGS", 16, 0, FK_ONOFF, &maps_go, 0, 1, maps_go_name, 0); field_vc(15);   /* (SEL: V_MAPS) */
}

static const char *fxe_name(int e) { return e == FXE_DEL ? "DELAY" : e == FXE_REV ? "REVERB" : "MOD FX"; }
static const char *fx_type_name(int t) { return t == MX_FLANGER ? "FLANGER" : t == MX_PHASER ? "PHASER" : "CHORUS"; }
/* The three sends' own settings (prj.fx_p), one send a screen: only what its effect reads, so no parameter is ever
 * shown dead -- MOD FX has no time or decay, the delay no size, the reverb no feedback (its DECAY is its feedback)
 * and nothing sends on from the reverb. Which send is shown is the page's own state, not the song's, so it is
 * picked with the arrows (knob(), below) and never a field: turning it must not mark the song unsaved. The
 * defaults here are model.c's own, so DEFAULT puts a send back as a new song has it. */
static void fx_fields(void)
{
    if (fx_sel >= FXE_COUNT) fx_sel = 0;
    uint8_t *p = prj.fx_p[fx_sel];
    int r = 3;
    nfields = 0;
    field("RETURN", r++, 0, FK_HEX, fx_sel == FXE_MOD ? &prj.vol_cho : fx_sel == FXE_DEL ? &prj.vol_del : &prj.vol_rev,
          0, 0xFF, 0, 0xFF);                                  /* the mixer's own return: the same byte, here again */
    if (fx_sel == FXE_MOD) {
        field("TYPE", r++, 0, FK_ENUM, &p[FXP_TYPE], 0, MX_COUNT - 1, fx_type_name, MX_CHORUS);
        field("DEPTH", r++, 0, FK_HEX, &p[FXP_DEPTH], 0, 0xFF, 0, 0x40);
        field("FREQ", r++, 0, FK_HEX, &p[FXP_FREQ], 0, 0xFF, 0, 0x20);
        field("WIDTH", r++, 0, FK_HEX, &p[FXP_WIDTH], 0, 0xFF, 0, 0x80);
        field("TO REV", r++, 0, FK_HEX, &p[FXP_RSEND], 0, 0xFF, 0, 0);
    } else if (fx_sel == FXE_DEL) {
        field("TIME L", r++, 0, FK_HEX, &p[FXP_TIME_L], 0, 0xFF, 0, 0x10);
        fx_time_row[0] = r - 1;
        field("TIME R", r++, 0, FK_HEX, &p[FXP_TIME_R], 0, 0xFF, 0, 0x10);
        fx_time_row[1] = r - 1;
        field("FEEDBK", r++, 0, FK_HEX, &p[FXP_FB], 0, 0xFF, 0, 0x60);
        field("WIDTH", r++, 0, FK_HEX, &p[FXP_WIDTH], 0, 0xFF, 0, 0xC0);
        field("TO REV", r++, 0, FK_HEX, &p[FXP_RSEND], 0, 0xFF, 0, 0);
    } else {
        field("SIZE", r++, 0, FK_HEX, &p[FXP_SIZE], 0, 0xFF, 0, 0x60);
        field("DECAY", r++, 0, FK_HEX, &p[FXP_DECAY], 0, 0xFF, 0, 0x70);
        field("SHIMMR", r++, 0, FK_HEX, &p[FXP_SHIM], 0, 0xFF, 0, 0);
        field("DEPTH", r++, 0, FK_HEX, &p[FXP_DEPTH], 0, 0xFF, 0, 0x20);
        field("FREQ", r++, 0, FK_HEX, &p[FXP_FREQ], 0, 0xFF, 0, 0x10);
        field("WIDTH", r++, 0, FK_HEX, &p[FXP_WIDTH], 0, 0xFF, 0, 0x80);
    }
}

/* The 3-band EQ page (the M8's EQ Editor, slice A: the mix only, no banks yet). A band is a RBJ biquad with
 * settings: GAIN (centi-dB, signed), FREQ (Hz), Q (byte/32), TYPE (7), MODE (5). The page shows the combined
 * curve (eq_db()) and a 3×5 grid for the three bands' five parameters each. */


/* The system settings (the M8's System Settings, as the FM-1 can give them): the theme (the sixteen the
 * firmware carries, one a palette: g_theme), the keys' preview (its sound and its volume: the player reads
 * the settings where it plays them), and the octave at power-on. None of it is the song's: a change applies
 * at once and goes to the settings' own record in the flash (settings.c), not to the project's save -- so a
 * theme never lights the SAVE star, and one project's theme is every project's. (The M8's own has a backlight
 * setting; the FM-1 cannot: the backlight's line enables the key matrix, and switching it freezes the keys --
 * the page says so rather than offer a control that would.)
 * The tools' rows are triggers, as PROJECT's NEW and the instrument page's KIT: their bytes nothing reads, and
 * SEL acts where the name says. */
static uint8_t erase_go, about_go, bt_go;           /* (triggers: nothing reads them) */
static int settings_trigger(const field_t *f) { return f->p == &erase_go || f->p == &about_go || f->p == &bt_go; }
static plat_bt_t bts;                               /* Bluetooth as bt_poll read it last */
static const char *bt_pair_name(int v) { (void)v; return bts.paired ? "SEL: FORGET" : "NONE"; }
static const char *theme_name(int v) { return g_theme_name(v); }
static const char *erase_name(int v) { (void)v; return "SEL: ERASE"; }
static const char *about_name(int v) { (void)v; return "SEL: OPEN"; }
static const char *layout_name(int v) { return v ? "WIDE" : "CENTER"; }
static const char *click_name(int v) { return v ? "" : "OFF"; }   /* (0: the hex 00 reads OFF; 1-0F: the level) */
static void settings_fields(void)
{
    nfields = 0;
    field("THEME", 2, 0, FK_ENUM, &settings.theme, 0, G_THEME_CUSTOM, theme_name, 0);
    field("KEYS", 3, 0, FK_ONOFF, &settings.keys_on, 0, 1, onoff_name, 1);
    field("KEYS VEL", 4, 0, FK_HEX, &settings.keys_vol, 0x01, 0x7F, 0, 0x60);
    field("KEYS OCT", 5, 0, FK_DEC, &settings.keys_oct, 0, 7, 0, 3);
    field("PAD CLICK", 6, 0, FK_HEX, &settings.pad_click, 0, 15, click_name, 9);
    field("PAD LAYOUT", 7, 0, FK_ENUM, &settings.pad_layout, 0, SET_PAD_LAYOUTS - 1, layout_name, 1);
    field("METRONOME", 8, 0, FK_HEX, &settings.metro, 0, 15, click_name, 0);   /* (a hit a beat while playing: the
                                                * bar's first higher; the analog out alone, never USB audio) */
    field("ERASE DATA", 10, 0, FK_ONOFF, &erase_go, 0, 1, erase_name, 0);
    field("ABOUT", 11, 0, FK_ONOFF, &about_go, 0, 1, about_name, 0);
    field("VERSION", 12, 0, FK_ONOFF, &ver_go, 0, 0, version_name, 0);
    field_name_only();                        /* (the firmware's own version and build, read-only: ABOUT's short form) */
    field("CPU TEST", 13, 0, FK_ENUM, &cpu_pick, 0, 1, cpu_pick_name, 0);   /* (PROJECT's, moved: the
                                                * page of load figures and the runs belong with the settings) */
    if (bts.state != PLAT_BT_NONE) {          /* (under the CPU's figures, left of the mini-map; draw_fields' bt_draw
                                               * says how it stands beside and below them) */
        field("BLUETOOTH", 15, 0, FK_ONOFF, &settings.bt_on, 0, 1, onoff_name, 0);
        field("PAIRING", 16, 0, FK_ONOFF, &bt_go, 0, 1, bt_pair_name, 0);
    }
}

/* A settings' change: step it (held at its ends, as a hex's: no wrap -- a theme a step at a time through the
 * sixteen), apply the one that applies (the theme at once: the palette; the volume where the player plays it),
 * and make the record due. It never touches the song: changed()'s star is the project's own. */
static void settings_apply(field_t *f)
{
    if (f->p == &settings.theme) g_theme(settings.theme);        /* (it rebuilds the palette and invalidates the screen) */
    else if (f->p == &settings.keys_vol) player_preview_vol(settings.keys_vol);
    else if (f->p == &settings.keys_oct) octave = settings.keys_oct;   /* (at once: the keys move, the value says why) */
    else if (f->p == &settings.pad_click) {   /* (the old byte kept in step, for an older build; and heard at once) */
        static const uint8_t OLD[16] = { 0, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 4, 4, 5 };
        settings.click = OLD[settings.pad_click & 15];
        plat_pad_click(settings.pad_click);
    } else if (f->p == &settings.metro) player_metronome(settings.metro);
    else if (f->p == &settings.bt_on) {       /* (OFF at once; ON for the next power-on, unless the radio runs) */
        plat_bt_set(settings.bt_on);
        plat_bt(&bts);
        if (bts.state == PLAT_BT_NEXT) say("ON AT THE NEXT POWER-ON");
    }
    settings_dirty();
    dirty = 1;
}
/* Bluetooth, watched from the main loop (plat.h's plat_bt): who came and went, said once; and what the platform wants
 * kept (a pairing, the radio's trims) into the settings' record, the song stopped: a write holds the sound a moment */
static void bt_poll(uint32_t now)
{
    static uint32_t at;
    static uint8_t was;
    if (now - at < 100u && at) return;
    at = now | 1u;
    plat_bt(&bts);
    if (bts.state != was) {
        if (bts.state == PLAT_BT_READY) say("BLUETOOTH CONNECTED");
        else if (was == PLAT_BT_READY && bts.state != PLAT_BT_OFF) say("BLUETOOTH LOST");
        was = bts.state;
        dirty = 1;
    }
    if (pv.mode == PM_STOP && plat_bt_kept(settings.bt)) settings_dirty();
}
static void bt_draw(void)
{
    static const char *const ST[] = { "", "", "NOT YET", "NOT STARTED", "WAITING", "JOINING", "CONNECTED", "REFUSED" };
    if (bts.state <= PLAT_BT_OFF || bts.state > PLAT_BT_REFUSED) return;
    put(17, 15, ST[bts.state], bts.state == PLAT_BT_READY ? C_LGREEN : C_LCYAN);
    if (bts.state == PLAT_BT_NEXT) put(0, 17, "SWITCH THE FM-1 OFF AND ON", C_LGREY);
    else if (bts.state == PLAT_BT_FAILED) put(0, 17, "SWITCH THE FM-1 OFF AND ON AGAIN", C_LGREY);
    else if (bts.state == PLAT_BT_REFUSED) put(0, 17, "FORGET THE FM-1 ON THE OTHER SIDE", C_LGREY);
    else if (bts.state == PLAT_BT_VISIBLE) put(0, 17, bts.name, C_LGREY);
    else {                              /* the link: how many of its turns were heard, the packets that came damaged,
                                         * the connections lost since power-on */
        bt_figures(0, 17, &bts);
    }
}
static void settings_edit(field_t *f, int d)
{
    if (settings_trigger(f)) return;    /* (SEL's alone) */
    int v = *f->p + d;
    if (v < f->lo) v = f->lo;
    if (v > f->hi) v = f->hi;
    if (v == *f->p) return;
    *f->p = (uint8_t)v;
    settings_apply(f);
}

/* ---- the theme page (V_THEME; the M8's Theme View as the FM-1 can give it): the presets and a live swatch a
 * role, and the CUSTOM theme's colors edited a role at a time (R, G, B). Editing a color while a preset is
 * shown first copies that preset into the custom slot and switches to it; picking a preset again leaves the
 * custom one as it was. The custom colors are the settings' (settings.custom), never the song's. ---- */
static uint8_t theme_role, theme_rgb[3];            /* the role at the cursor, and its color as shown */
static const char *const ROLE_N[16] = { "GROUND", "BLUE", "GREEN", "CYAN", "RED", "MAGENTA", "BROWN", "LGREY",
                                        "DGREY", "LBLUE", "LGREEN", "LCYAN", "LRED", "LMAGENTA", "YELLOW", "WHITE" };
static const char *theme_role_name(int v) { return ROLE_N[v & 15]; }
static void custom_push(void)           /* the settings' custom colors into the palette's slot (unmade: DEFAULT's, put
                                         * in the settings too, so the transfer reads real colors) */
{
    for (int k = 0; k < 16; k++) {
        if (!settings.custom_set) {
            uint32_t d = g_theme_color(0, k);
            settings.custom[k][0] = (uint8_t)(d >> 16); settings.custom[k][1] = (uint8_t)(d >> 8); settings.custom[k][2] = (uint8_t)d;
        }
        g_custom_set(k, (uint32_t)settings.custom[k][0] << 16 | (uint32_t)settings.custom[k][1] << 8 | settings.custom[k][2]);
    }
}
static void custom_begin(void)          /* before a color is edited: the theme shown becomes the custom one */
{
    if (settings.theme == G_THEME_CUSTOM && settings.custom_set) return;
    for (int k = 0; k < 16; k++) {
        uint32_t v = g_theme_color(settings.theme, k);
        settings.custom[k][0] = (uint8_t)(v >> 16); settings.custom[k][1] = (uint8_t)(v >> 8); settings.custom[k][2] = (uint8_t)v;
    }
    settings.custom_set = 1;
    settings.theme = G_THEME_CUSTOM;
    custom_push();
}
static void theme_fields(void)
{
    nfields = 0;
    if (theme_role > 15) theme_role = 0;
    uint32_t c = g_theme_color(settings.theme, theme_role);
    theme_rgb[0] = (uint8_t)(c >> 16); theme_rgb[1] = (uint8_t)(c >> 8); theme_rgb[2] = (uint8_t)c;
    field("PRESET", 2, 0, FK_ENUM, &settings.theme, 0, G_THEME_CUSTOM, theme_name, 0);
    field("ROLE", 4, 0, FK_HEX, &theme_role, 0, 15, theme_role_name, 0);
    field("RED", 5, 0, FK_HEX, &theme_rgb[0], 0, 255, 0, 0);
    field("GREEN", 6, 0, FK_HEX, &theme_rgb[1], 0, 255, 0, 0);
    field("BLUE", 7, 0, FK_HEX, &theme_rgb[2], 0, 255, 0, 0);
}
static void theme_edit(field_t *f, int d)
{
    if (f->p == &settings.theme) { settings_edit(f, d); return; }
    if (f->p == &theme_role) {
        int v = theme_role + d;
        theme_role = (uint8_t)(v < 0 ? 0 : v > 15 ? 15 : v);
        dirty = 1;
        return;
    }
    int i = (int)((uint8_t *)f->p - theme_rgb);
    if (i < 0 || i > 2) return;
    int v = theme_rgb[i] + d;
    v = v < 0 ? 0 : v > 255 ? 255 : v;
    if (v == theme_rgb[i]) return;
    custom_begin();
    theme_rgb[i] = (uint8_t)v;
    settings.custom[theme_role][i] = (uint8_t)v;
    custom_push();
    g_theme(G_THEME_CUSTOM);            /* (the palette at once; the screen is redrawn) */
    settings_dirty();
    dirty = 1;
}

static void mixer_fields(void);
static void mixer_move(int d, int across);   /* (the mixer's own cursor: the page's map) */
static int clampi(int v, int a, int b);
static void build_fields(void)
{
    if (view == V_INST) inst_fields(&prj.insts[cur_inst()]);
    else if (view == V_MODS) mods_fields(&prj.insts[cur_inst()]);
    else if (view == V_PROJECT) proj_fields();
    else if (view == V_MIDI) midi_fields();
    else if (view == V_FX) fx_fields();
    else if (view == V_EQ) eq_fields();
    else if (view == V_SCALE) scale_fields();
    else if (view == V_LIMIT) limit_fields();
    else if (view == V_THEME) theme_fields();
    else if (view == V_SETTINGS) settings_fields();
    else if (view == V_MIXER) mixer_fields();
    else nfields = 0;
    if (view == V_MIXER) {              /* (its cursor's own range, not the page's count: none to wrap) */
        if (mixer_field >= MIX_F_COUNT) mixer_field = MIX_F_COUNT - 1;
        if (mixer_field < 0) mixer_field = 0;
        return;
    }
    if (nfields && *field_cursor_of(view) >= nfields) *field_cursor_of(view) = 0;   /* (a shorter page: TYPE) */
}
static int *field_cursor(void) { return field_cursor_of(view); }

static const char NAME_CHARS[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.";
/* An instrument's TYPE stepped by delta (held at NONE and the last): a new type starts from its defaults, the
 * name kept. INST.'s TYPE field and the pool's K1 both. */
/* the order TYPE steps through: the sound engines, then MIDI OUT last (the M8's: its non-synths at the end). The
 * types' numbers are saved, so the enum stays as it is; this is the knob's order alone */
static const uint8_t TYPE_ORDER[IT_COUNT] = { IT_NONE, IT_WAVSYNTH, IT_FMSYNTH, IT_SAMPLER, IT_MACROSYN, IT_DRUMSYN,
                                              IT_HYPERSYN, IT_MIDIOUT };
static void inst_retype(f8_inst_t *in, int delta)
{
    int at = 0;
    for (int k = 0; k < IT_COUNT; k++) if (TYPE_ORDER[k] == in->type) at = k;
    at += delta;
    if (at < 0) at = 0;
    if (at >= IT_COUNT) at = IT_COUNT - 1;
    int v = TYPE_ORDER[at];
    if (v == in->type) return;
    int idx = (int)(in - prj.insts);    /* (the instrument made or retyped is the most recent: the next notes take it) */
    if (idx >= 0 && idx < F8_INSTS && v != IT_NONE) last_inst = idx;
    char name[F8_NAME];
    memcpy(name, in->name, F8_NAME);
    model_inst_default(in, v);
    memcpy(in->name, name, F8_NAME);
    if (v == IT_DRUMSYN) { kit_ask_at = plat_ms() + 500u; if (!kit_ask_at) kit_ask_at = 1; kit_ask_inst = idx; }
    else kit_ask_at = 0;                /* (turned on past it: no question) */
}
int ui_field_at(int *row, int *col)
{
    build_fields();
    int *fc = field_cursor();
    if (*fc >= nfields) return -1;
    *row = fields[*fc].row; *col = fields[*fc].col;
    return *fc;
}
static void field_edit(field_t *f, int delta)
{
    int v;
    const int was = f->p ? *f->p : 0;   /* (the byte before the edit: SAMPLE's below) */
    switch (f->kind) {
    case FK_NAME: {
        char *s = (char *)f->p;
        int i = 0;
        const char *q = strchr(NAME_CHARS, s[name_pos]);
        if (q) i = (int)(q - NAME_CHARS);
        int n = (int)sizeof NAME_CHARS - 1;
        i = ((i + delta) % n + n) % n;
        s[name_pos] = NAME_CHARS[i];
        break; }
    case FK_TYPE:
        inst_retype((f8_inst_t *)f->p, delta);   /* (type is the first byte) */
        break;
    case FK_U16: {
        uint16_t *p = (uint16_t *)f->p;
        v = *p + delta;
        if (v < f->lo) v = f->lo;
        if (v > f->hi) v = f->hi;
        *p = (uint16_t)v;
        break; }
    case FK_CDB: {
        int16_t *p = (int16_t *)f->p;
        v = *p + delta * 10;
        if (v < f->lo) v = f->lo;
        if (v > f->hi) v = f->hi;
        *p = (int16_t)v;
        break; }
    case FK_CENTS: {                    /* a click 1 cent; SEL held's 100 comes with the delta (edit_value, knob) */
        int16_t *p = (int16_t *)f->p;
        v = *p + delta;
        if (v < f->lo) v = f->lo;
        if (v > f->hi) v = f->hi;
        *p = (int16_t)v;
        break; }
    case FK_HZ: {
        uint16_t *p = (uint16_t *)f->p;
        int step = *p / 32;
        v = *p + delta * (step < 1 ? 1 : step);
        if (v < f->lo) v = f->lo;
        if (v > f->hi) v = f->hi;
        *p = (uint16_t)v;
        break; }
    case FK_SHEX:
        v = (int8_t)*f->p + delta;
        if (v < -128) v = -128;
        if (v > 127) v = 127;
        *f->p = (uint8_t)(int8_t)v;
        break;
    case FK_DEST:
        v = f8_mod_dest_index(*f->p) + delta;
        if (v < 0) v = MD_OFFERED - 1;
        if (v >= MD_OFFERED) v = 0;
        *f->p = (uint8_t)f8_mod_dest_at(v);
        break;
    case FK_INST:                   /* the slot INST. and MODS edit: the instrument shown, held at 00 and 7F */
        v = inst_num + delta;
        if (v < f->lo) v = f->lo;
        if (v > f->hi) v = f->hi;
        if (v != inst_num) {
            inst_num = inst_shown = v;
            if (prj.insts[v].type == IT_NONE) inst_empty_say(v);
        }
        break;
    case FK_ENUM: case FK_ONOFF:
        v = *f->p + delta;
        if (v < f->lo) v = f->hi;
        if (v > f->hi) v = f->lo;
        if (f->name == smp_name && v == SMP_GONE) v += delta < 0 ? -1 : 1;   /* (no sample there: stepped over) */
        *f->p = (uint8_t)v;
        break;
    default:
        v = *f->p + delta;
        if (v < f->lo) v = f->lo;
        if (v > f->hi) v = f->hi;
        *f->p = (uint8_t)v;
    }
    /* SAMPLE set: the instrument keeps which bank sample it means (SP_SID), so a bank rewritten under it is seen */
    for (int i = 0; i < F8_INSTS; i++)
        if (f->p == &prj.insts[i].p[SP_SAMPLE] && prj.insts[i].type == IT_SAMPLER) {
            uint16_t id = snd_sample_id(*f->p);
            prj.insts[i].p[SP_SID] = (uint8_t)id; prj.insts[i].p[SP_SID + 1] = (uint8_t)(id >> 8);
            /* SCALE+TRP follows the sample's kind when it crosses over: the built-ins are drums (a kit's keys are
             * its slices, and a scale snapping them picks other drums), the bank's samples are the user's own and
             * play in tune. Within a kind the user's own setting stands. */
            if (snd_sample_builtin(was) != snd_sample_builtin(*f->p)) prj.insts[i].transp = !snd_sample_builtin(*f->p);
        }
    if (f->kind == FK_INST) {       /* (the slot shown is not a byte of the song: no unsaved, but the player's
                                     * idea of the instrument follows it, as any field edit's does) */
        dirty = 1;
        if (inst_page(view)) player_inst_changed(cur_inst());
    } else changed();
}

static void field_draw(field_t *f, int sel)
{
    int lw = (int)strlen(f->label);
    if (lw) put(f->col, f->row, f->label, C_LGREY);
    int vc = f->vc ? f->vc : f->col + (lw ? (lw == 1 ? 2 : lw < 8 ? 8 : lw + 1) : 0);   /* a one-letter label (an FM operator) sits tight */
    if (f->kind == FK_NAME) {
        char s[F8_NAME];
        memcpy(s, f->p, F8_NAME - 1);
        s[F8_NAME - 1] = 0;
        put(vc, f->row, s, C_WHITE);
        if (sel) { char c[2] = { s[name_pos] ? s[name_pos] : ' ', 0 }; cell(vc + name_pos, f->row, c, C_WHITE, 1); }
        return;
    }
    if (f->name_only && f->name) { cell(vc, f->row, f->name(*f->p), C_WHITE, sel); return; }
    const char *vs;
    switch (f->kind) {
    case FK_INST: vs = hex2(inst_num); break;   /* (the slot itself, not the pointer's byte) */
    case FK_U16: case FK_HZ: vs = dec(*(uint16_t *)f->p); break;
    case FK_DEST: vs = hex2(f8_mod_dest_index(*f->p)); break;
    case FK_CDB: {                      /* +6.0, -12.0, 0.0 (no stdio: the device has no C library) */
        char *b = fbuf[fn++ & 7];
        int c = *(int16_t *)f->p, a = c < 0 ? -c : c, t = (a + 5) / 10, i = 0;
        if (c) b[i++] = c > 0 ? '+' : '-';
        if (t >= 100) b[i++] = (char)('0' + t / 100);
        b[i++] = (char)('0' + t / 10 % 10); b[i++] = '.'; b[i++] = (char)('0' + t % 10); b[i] = 0;
        vs = b;
        break; }
    case FK_CENTS: vs = cents_str(*(int16_t *)f->p); break;   /* +01.50, -24.00, 00.00 (a space at zero) */
    case FK_SHEX: vs = shex(*f->p); break;
    case FK_DEC: vs = dec(*f->p); break;
    default: vs = hex2(*f->p);
    }
    cell(vc, f->row, vs, C_WHITE, sel);
    if (f->name) put(vc + 3, f->row, f->name(*f->p), C_LCYAN);
}

/* ---- drawing ---- */
/* The M8's level meter, on every page's title row, left of the tempo: the main output, L over R, segments from teal
 * through green to yellow up to full scale and red past it, a held peak's tick falling after it. Columns 23-32: the
 * pages' titles end before (the longest, MIDI MAPS 12 OF 128, at 19). */
static uint8_t hm_l, hm_r;              /* the held peaks (peak_fall: once a frame) */
static void peak_fall(uint8_t lv, uint8_t *peak);
static void header_meter(void)
{
    enum { X = 23 * CW, SEG = 3, N = 19, H = 3 };    /* 19 segments, 2 px lit and 1 gap: 57 px, to x 195 */
    const uint8_t lv[2] = { pv.mix_l, pv.mix_r };
    uint8_t *hold[2] = { &hm_l, &hm_r };
    for (int ch = 0; ch < 2; ch++) {
        peak_fall(lv[ch], hold[ch]);
        int y = 2 + ch * (H + 1);
        int lit = lv[ch] * 16 / 0x80;              /* (full scale, 0x80, is the 16th segment: the rest is over) */
        int pk = *hold[ch] * 16 / 0x80;
        if (lit > N) lit = N;
        if (pk > N) pk = N;
        for (int i = 0; i < N; i++) {
            int c = i >= 16 ? C_LRED : i >= 12 ? C_YELLOW : i >= 6 ? C_LGREEN : C_LCYAN;
            g_rect(X + i * SEG, y, SEG - 1, H, i < lit ? c : C_DGREY);
        }
        if (pk > 0 && pk > lit) g_rect(X + (pk - 1) * SEG, y, SEG - 1, H, C_WHITE);   /* (the held peak) */
    }
}

static void draw_header(void)
{
    const char *name = VIEW_NAMES[view];
    put(0, 0, name, C_WHITE);
    header_meter();
    int col = (int)strlen(name) + 1;
    switch (view) {
    case V_SONG: {                      /* the project's name (its padding off; a new song's, all of it: nothing) */
        char s[F8_NAME];
        int n = F8_NAME - 1;
        memcpy(s, prj.name, F8_NAME - 1);
        while (n && (s[n - 1] == '-' || s[n - 1] == ' ' || !s[n - 1])) n--;
        s[n] = 0;
        put(col, 0, s, C_LCYAN);
        break; }
    case V_CHAIN: { int c = cur_chain(); put(col, 0, c == F8_NONE ? "--" : hex2(c), C_LCYAN); break; }
    case V_PHRASE: { int p = cur_phrase(); put(col, 0, p == F8_NONE ? "--" : hex2(p), C_LCYAN);
        if (p != F8_NONE && model_phrase_used_elsewhere(p, cur_chain())) put(col + 2, 0, "*", C_LGREY);
        break; }
    case V_TABLE: put(col, 0, hex2(cur_table()), C_LCYAN); break;
    case V_GROOVE: put(col, 0, hex2(gr_num), C_LCYAN); break;
    case V_CHORDS: put(col, 0, hex2(ch_num), C_LCYAN); break;
    case V_MAPS: put(col, 0, dec(prj.n_maps), C_LCYAN); put(col + (prj.n_maps > 99 ? 4 : prj.n_maps > 9 ? 3 : 2), 0, "OF 128", C_DGREY); break;
    case V_INST: case V_MODS: put(col, 0, hex2(cur_inst()), C_LCYAN); break;
    }
    if (perf_on) put(view == V_SONG ? 18 : 14, 0, "PERF", C_YELLOW);   /* (performance mode's mark, clear of SONG's name and
                                                                             * the meter at col 23) */
    put(33, 0, pv.mode != PM_STOP ? ">" : " ", C_LGREEN);
    put(34, 0, "T", C_LGREY);
    put(35, 0, dec(pv.tempo), C_WHITE);
}

/* the 8 tracks' current notes and levels: the M8's monitor down the right edge, a track a row (rows 2-9, under the
 * header's tempo and above the mini-map). Columns 33 on are clear in the four views that show it: the longest of
 * their own rows, the phrase's FX3 value, ends at column 28. Rows 18 and 19 are the footer's. */
enum { TP_ROW0 = 2, TP_COL = 33 };
_Static_assert(TP_ROW0 + F8_TRACKS - 1 < 18, "the track monitor runs into the footer's rows");
static void draw_tracks_pane(void)
{
    for (int t = 0; t < F8_TRACKS; t++) {
        int row = TP_ROW0 + t;
        char nm[4];
        model_note_name(nm, pv.note[t]);
        put(TP_COL, row, dec(t + 1), player_muted(t) ? C_RED : player_soloed(t) ? C_YELLOW : t == cur_track ? C_WHITE : C_LGREY);
        put(TP_COL + 2, row, nm, pv.note[t] == F8_NONE ? C_DGREY : C_LGREEN);
        int lv = pv.level[t] / 64;
        if (lv > 3) lv = 3;
        for (int i = 0; i < lv; i++) g_rect((TP_COL + 5) * CW + i * 4, row * CH + 3, 3, 6, C_GREEN);
    }
}

/* ---- the mixer's page (V_MIXER) ----
 * The M8's mixer on this screen's own grid (40 x 20 cells of 6 x 12): the mix's scope across the top, the eight
 * tracks' stereo meters below it with their volumes underneath, the send returns (MX, DE, RE) under those, the
 * tracks' notes at the right, and the main mix's tall meter with the master's block (EQ, MIX, LIM, DJF, OTT)
 * beside it. The cursor is the M8's: corner brackets around the value it is on, and K1 / K2 edit that value. */
enum { MIX_SCOPE_X = 3, MIX_SCOPE_Y = 12, MIX_SCOPE_W = 156, MIX_SCOPE_H = 26 };
enum { MIX_TX = 3, MIX_TW = 20, MIX_BAR_W = 8, MIX_BAR_Y = 54, MIX_BAR_H = 70 };
enum { MIX_NUM_Y = 41, MIX_VAL_Y = 130 };
/* The lower half is the same grid: a cell spans two of the tracks' columns (MIX_TW * 2 = 40 px, from MIX_TX), so
 * the sends and the master's block line up with the tracks above them and the page is one grid top to bottom.
 * A cell is its value with its name under it. (One track's 20 px is set by its stereo meters, 8 + 2 + 8, and is
 * too tight for a three-letter name to be told from the next cell's.) */
enum { MIX_LOW_X = 3, MIX_LOW_W = 40 };
enum { MIX_SND_Y = 148, MIX_MAST_Y = 184 };
enum { MIX_LIST_X = 163, MIX_LIST_Y = 54, MIX_LIST_H = 11 };
enum { MIX_USB_X = 163, MIX_USB_Y = 148 };
enum { MIX_METER_X = 196, MIX_METER_Y = 54, MIX_METER_H = 92 };

static uint8_t *mixer_cell(int f)       /* the byte the cell edits, or 0 */
{
    if (f >= MIX_F_TRK && f < MIX_F_TRK + F8_TRACKS) return &prj.vol_track[f - MIX_F_TRK];
    switch (f) {
    case MIX_F_CHO: return &prj.vol_cho;
    case MIX_F_DEL: return &prj.vol_del;
    case MIX_F_REV: return &prj.vol_rev;
    case MIX_F_MAIN: return &prj.vol_main;
    case MIX_F_LIM: return &prj.lim;
    case MIX_F_DJF: return &prj.djf;
    case MIX_F_OTT: return &prj.ott;
    }
    return 0;
}
/* ---- the cursor on the mixer's page: a grid, and the page IS that grid ----
 * The three rows of cells the page draws are the cursor's three rows, and a move goes across or down a column,
 * so where the brackets are is where the arrow goes:
 *
 *      col  0    1    2    3    4    5    6    7
 *  row 0   TRK1 TRK2 TRK3 TRK4 TRK5 TRK6 TRK7 TRK8      (the eight tracks, across)
 *  row 1   MX   DE   RE                                 (the send returns)
 *  row 2   MIX  LIM  DJF  OTT                           (the master's block, across)
 *
 * A shorter row holds the cursor at its end and remembers the column it came from, so a move down and back up
 * returns to the cell it left (the old cursor halved the index on the way down: TRACK 8 down was MIX, up was
 * TRACK 5, and the master's four were a 1-wide column, so SELECT could not come back to them either). */
static int mixer_col;                   /* the column a move comes back to (up/down keeps it) */
enum { MIX_ROWS = 3 };

static int mix_row_of(int f)
{
    if (f < MIX_F_CHO) return 0;
    if (f < MIX_F_MAIN) return 1;
    return 2;
}
static int mix_col_of(int f)
{
    if (f < MIX_F_CHO) return f - MIX_F_TRK;
    if (f < MIX_F_MAIN) return f - MIX_F_CHO;
    return f - MIX_F_MAIN;
}
static int mix_row_first(int row) { return row == 0 ? MIX_F_TRK : row == 1 ? MIX_F_CHO : MIX_F_MAIN; }
static int mix_row_count(int row) { return row == 0 ? F8_TRACKS : row == 1 ? 3 : 4; }

static void mixer_move(int d, int across)
{
    int row = mix_row_of(mixer_field);
    if (across) {
        int n = mix_row_count(row), col = clampi(mix_col_of(mixer_field) + d, 0, n - 1);
        mixer_field = mix_row_first(row) + col;
        mixer_col = col;                /* across sets the column the cursor returns to */
    } else {
        int r = clampi(row + d, 0, MIX_ROWS - 1), n = mix_row_count(r), col = clampi(mixer_col, 0, n - 1);
        mixer_field = mix_row_first(r) + col;
        /* (mixer_col stays: a shorter row holds the cursor at its end, but the column it came from is kept, so
         * a move back out of that row lands where it left) */
    }
}

static uint8_t mix_peak_l[F8_TRACKS], mix_peak_r[F8_TRACKS];   /* the tracks' meters' held peaks */
static uint8_t mix_peak_ml, mix_peak_mr;                         /* the main mix's */

/* a track's meter: its background, the level up from the bottom (green, its last rows yellow as it nears full
 * scale), and the peak's line held above it, falling */
static int draw_band;                   /* the band draw() is drawing now (gfx.h's G_BANDS) */
/* a held peak: up at once, falling two steps a frame -- once a frame, in the first band, whatever the bands
 * (it fell a step a draw call: twice a frame with two bands, and the two halves could show different peaks) */
static void peak_fall(uint8_t lv, uint8_t *peak)
{
    if (draw_band) return;
    if (lv > *peak) *peak = lv;
    else *peak = *peak > 2 ? (uint8_t)(*peak - 2) : 0;
}
static void mixer_bar(int x, int y, int w, int h, uint8_t lv, uint8_t *peak, int dim)
{
    g_rect(x, y, w, h, C_DEEP + C_DGREY);
    int n = (lv * h + 127) / 255;
    if (n && !dim) {
        int y0 = y + h - n, split = y0 + (n >= 6 ? 4 : n);      /* (the fill's last four rows: yellow) */
        if (split < y + h) g_rect(x, split, w, y + h - split, C_LGREEN);
        g_rect(x, y0, w, split - y0, lv >= 250 ? C_LRED : C_YELLOW);
    }
    peak_fall(lv, peak);
    if (*peak > lv) {
        int ph = (*peak * (h - 1)) / 255;
        g_hline(x, y + h - 1 - (ph >= h ? h - 1 : ph), w, dim ? C_DGREY : C_WHITE);
    }
}

/* the main mix's bar: a tall one, banded green, yellow, orange and red up its length (the M8's), so its height is
 * the level and its colors say how near full scale it is */
static void mixer_master(int x, uint8_t lv, uint8_t *peak)
{
    int y = MIX_METER_Y, h = MIX_METER_H;
    g_rect(x, y, 9, h, C_DEEP + C_DGREY);
    int n = (lv * h + 127) / 255;
    for (int i = 0; i < n; i++) {
        int f = (i * 100) / h;                                  /* (how far up the bar: 0 at its foot) */
        g_rect(x, y + h - 1 - i, 9, 1, f >= 92 ? C_LRED : f >= 78 ? C_BROWN : f >= 62 ? C_YELLOW : C_LGREEN);
    }
    peak_fall(lv, peak);
    if (*peak > lv) {
        int ph = (*peak * (h - 1)) / 255;
        g_hline(x, y + h - 1 - (ph >= h ? h - 1 : ph), 9, C_WHITE);
    }
}

/* the cursor's corner brackets (the M8's): four corners of 4 x 1 and 1 x 4 pixels */
static void mixer_brackets(int x, int y, int w, int h)
{
    g_rect(x, y, 4, 1, C_LCYAN);                   g_rect(x, y, 1, 4, C_LCYAN);
    g_rect(x + w - 4, y, 4, 1, C_LCYAN);           g_rect(x + w - 1, y, 1, 4, C_LCYAN);
    g_rect(x, y + h - 1, 4, 1, C_LCYAN);           g_rect(x, y + h - 4, 1, 4, C_LCYAN);
    g_rect(x + w - 4, y + h - 1, 4, 1, C_LCYAN);   g_rect(x + w - 1, y + h - 4, 1, 4, C_LCYAN);
}

static void draw_mixer(void)
{
    put(0, 0, "MIXER", C_LCYAN);

    /* the scope: the mix's waveform, a point a pixel, the newest at its right, about its silent middle line */
    {
        int mid = MIX_SCOPE_Y + MIX_SCOPE_H / 2;
        for (int i = 0; i < MIX_SCOPE_W; i++) {
            int v = pv.scope[F8_SCOPE - MIX_SCOPE_W + i];
            int y = mid - (v * (MIX_SCOPE_H / 2 - 1)) / 128;
            g_px(MIX_SCOPE_X + i, y, C_LCYAN);
        }
    }

    /* the tracks: the L and R bars, and the volume under them (the M8's: in hex, E0 .. 00) */
    for (int t = 0; t < F8_TRACKS; t++) {
        int x = MIX_TX + t * MIX_TW, mute = player_muted(t), sel = mixer_field == MIX_F_TRK + t;
        g_text(x + 5, MIX_NUM_Y, &FONT_T, dec(t + 1),
               mute ? C_RED : player_soloed(t) ? C_YELLOW : sel ? C_WHITE : C_LGREY);
        mixer_bar(x, MIX_BAR_Y, MIX_BAR_W, MIX_BAR_H, pv.levl[t], &mix_peak_l[t], mute);
        mixer_bar(x + MIX_BAR_W + 2, MIX_BAR_Y, MIX_BAR_W, MIX_BAR_H, pv.levr[t], &mix_peak_r[t], mute);
        g_text(x + 4, MIX_VAL_Y, &FONT_T, hex2(prj.vol_track[t]), sel ? C_WHITE : mute ? C_DGREY : C_LCYAN);
        if (sel) mixer_brackets(x + 2, MIX_VAL_Y - 1, 18, 13);
    }

    /* the lower half: the send returns on one row and the master's four on the next, both on one pitch and both
     * starting at the page's left edge, so they read as the grid the cursor walks. A cell is its value with its
     * name under it. */
    static const char *const SEND_N[3] = { "MX", "DE", "RE" };
    static const uint8_t SEND_F[3] = { MIX_F_CHO, MIX_F_DEL, MIX_F_REV };
    uint8_t *send_v[3] = { &prj.vol_cho, &prj.vol_del, &prj.vol_rev };
    for (int k = 0; k < 3; k++) {
        int x = MIX_LOW_X + k * MIX_LOW_W, sel = mixer_field == SEND_F[k];
        g_text(x, MIX_SND_Y, &FONT_T, hex2(*send_v[k]), sel ? C_WHITE : C_LCYAN);
        g_text(x, MIX_SND_Y + 14, &FONT_T, SEND_N[k], sel ? C_WHITE : C_LGREY);
        if (sel) mixer_brackets(x - 3, MIX_SND_Y - 2, 18, 13);
    }
    /* the master's block: MIX, LIM, DJF, OTT, across as the sends are */
    static const char *const MAST_N[4] = { "MIX", "LIM", "DJF", "OTT" };
    static const uint8_t MAST_F[4] = { MIX_F_MAIN, MIX_F_LIM, MIX_F_DJF, MIX_F_OTT };
    uint8_t *mast_v[4] = { &prj.vol_main, &prj.lim, &prj.djf, &prj.ott };
    for (int k = 0; k < 4; k++) {
        int x = MIX_LOW_X + k * MIX_LOW_W, sel = mixer_field == MAST_F[k];
        /* (MIX and the DJF are the M8's own: MIX is the master's volume, the DJF its filter) */
        g_text(x, MIX_MAST_Y, &FONT_T, hex2(*mast_v[k]), sel ? C_WHITE : C_LCYAN);
        g_text(x, MIX_MAST_Y + 14, &FONT_T, MAST_N[k], sel ? C_WHITE : C_LGREY);
        if (sel) mixer_brackets(x - 3, MIX_MAST_Y - 2, 18, 13);
    }
    /* the inputs' sends, as the M8 has them beside USB: F8 Tracker mixes no line or USB input, so these are 00, dim */
    g_text(MIX_USB_X, MIX_USB_Y, &FONT_T, "USB", C_DGREY);
    for (int k = 0; k < 3; k++) {
        g_text(MIX_USB_X, MIX_USB_Y + 15 + k * 11, &FONT_T, SEND_N[k], C_DGREY);
        g_text(MIX_USB_X + 18, MIX_USB_Y + 15 + k * 11, &FONT_T, "00", C_DGREY);
    }

    /* the tracks' notes, at the right: the numbers and what each track sounds (the current one bright) */
    for (int t = 0; t < F8_TRACKS; t++) {
        int y = MIX_LIST_Y + t * MIX_LIST_H, cur = t == cur_track;
        g_text(MIX_LIST_X, y, &FONT_T, dec(t + 1), player_muted(t) ? C_RED : cur ? C_WHITE : C_DGREY);
        char nm[4];
        model_note_name(nm, pv.note[t]);
        g_text(MIX_LIST_X + 9, y, &FONT_T, nm, pv.note[t] == F8_NONE ? C_DGREY : cur ? C_WHITE : C_LGREY);
    }

    /* the main mix: its bar a channel at the right, the peak held on top and the clip's bar over it */
    mixer_master(MIX_METER_X, pv.mix_l, &mix_peak_ml);
    mixer_master(MIX_METER_X + 11, pv.mix_r, &mix_peak_mr);
    if (pv.clip) g_rect(MIX_METER_X, MIX_METER_Y - 4, 20, 2, C_LRED);
    g_text(MIX_METER_X + 3, MIX_METER_Y + MIX_METER_H + 2, &FONT_T, "EQ", C_DGREY);
}

/* The pool: every instrument, a row each, sixteen on the page. The cursor is the instrument INST. and MODS edit
 * (inst_num), so whatever moves it -- SELECT, the arrows -- is the pick (PRESETS is the track), and SEL / ENV
 * open it. A row:
 * its number, NAME, TYPE (an empty slot "--"), and the tracks whose phrases name it (their digits). (It used to
 * draw inst_num on the top line whatever happened: a list that scrolled under a cursor that never moved.) */
static int pool_scroll;
enum { POOL_ROWS = 16 };
static void draw_inst_pool(void)
{
    static uint8_t used[F8_INSTS];
    if (inst_num < pool_scroll) pool_scroll = inst_num;
    if (inst_num >= pool_scroll + POOL_ROWS) pool_scroll = inst_num - (POOL_ROWS - 1);
    model_inst_tracks(used);
    put(3, 1, "NAME", C_LGREY); put(15, 1, "TYPE", C_LGREY); put(24, 1, "TRACKS", C_LGREY); put(33, 1, "K", C_LGREY);
    for (int i = 0; i < POOL_ROWS; i++) {
        int n = pool_scroll + i, y = 2 + i;
        if (n >= F8_INSTS) break;
        const f8_inst_t *in = &prj.insts[n];
        int empty = in->type == IT_NONE;
        cell(0, y, hex2(n), empty ? C_DGREY : C_WHITE, n == inst_num);
        if (!empty) {
            char nm[F8_NAME];
            memcpy(nm, in->name, F8_NAME - 1); nm[F8_NAME - 1] = 0;
            put(3, y, nm, C_LCYAN);
        }
        put(15, y, empty ? "--" : f8_inst_type_name(in->type), empty ? C_DGREY : C_LGREY);
        for (int t = 0; t < F8_TRACKS; t++) {
            char d[2] = { (char)(used[n] >> t & 1 ? '1' + t : '.'), 0 };
            put(24 + t, y, d, used[n] >> t & 1 ? C_WHITE : C_DGREY);
        }
        /* K: the KEYS block (OPTION): the key, x0-xF, each instrument in it is on in the I column */
        if (prj.key_base < F8_INSTS && n >= prj.key_base && n < prj.key_base + 16)
            put(33, y, hex1(n - prj.key_base), empty ? C_DGREY : C_YELLOW);
    }
}

static void draw_song(void)
{
    for (int t = 0; t < F8_TRACKS; t++) put(3 + t * 3, 1, dec(t + 1), t == cur_track ? C_WHITE : C_LGREY);
    for (int i = 0; i < 16; i++) {
        int row = song_scroll + i;
        int queued = pv.song_q == row && (plat_ms() / 250u) & 1u;   /* (the queued row's number, flashing) */
        put(0, 2 + i, hex2(row), queued ? C_YELLOW : row == song_row ? C_WHITE : C_DGREY);
        for (int t = 0; t < F8_TRACKS; t++) {
            int c = prj.song[row][t];
            int sel = row == song_row && t == cur_track;
            int playing = pv.mode == PM_SONG && pv.playing[t] && pv.song_row[t] == row;
            const char *s = c == F8_NONE ? "--" : hex2(c);
            int col = c == F8_NONE ? C_DGREY : playing ? C_LGREEN : model_chain_silent(c) ? C_LGREY : C_LBLUE;   /* (no
                                                                    * notes, a rest chain too: gray, as the M8's) */
            cell(3 + t * 3, 2 + i, s, col, cmode(row, t, sel));
        }
    }
    if (ui_welcome_shown()) {           /* (a new FM-1: where the help is, before anything else) */
        g_rect(2 * CW, 8 * CH - 6, 27 * CW, 6 * CH, C_BLACK);
        g_box(2 * CW, 8 * CH - 6, 27 * CW, 6 * CH, C_YELLOW);
        put(3, 8, "HOLD HOME: HELP", C_YELLOW);
        put(3, 9, "THE SHORTCUTS OF THE PAGE", C_LGREY);
        put(3, 11, "EDIT: WRITE A PHRASE", C_WHITE);
        put(3, 12, "HOLD SAVE: LOAD THE DEMO", C_WHITE);
    }
}

static void draw_chain(void)
{
    int c = cur_chain();
    put(2, 1, "PH", C_LGREY); put(6, 1, "TSP", C_LGREY);
    if (c == F8_NONE) { put(2, 4, "NO CHAIN HERE", C_LGREY); put(2, 5, "SEL IN SONG TO ADD ONE", C_DGREY); return; }
    for (int r = 0; r < 16; r++) {
        int p = prj.chains[c].phrase[r];
        int playing = pv.playing[cur_track] && pv.chain[cur_track] == c && pv.chain_pos[cur_track] == r;
        put(0, 2 + r, hex1(r), playing ? C_LGREEN : C_DGREY);
        cell(2, 2 + r, p == F8_NONE ? "--" : hex2(p), p == F8_NONE ? C_DGREY : model_phrase_silent(p) ? C_LGREY : C_LBLUE,
             cmode(r, 0, r == chain_row && chain_col == 0));
        cell(6, 2 + r, hex2((uint8_t)prj.chains[c].tsp[r]), C_LGREY, cmode(r, 1, r == chain_row && chain_col == 1));
    }
}

static void draw_fx(int col, int row, const f8_fx_t *f, int sel_cmd, int sel_val)
{
    cell(col, row, f->cmd ? f8_cmd_name(f->cmd) : "---", f->cmd ? C_LMAGENTA : C_DGREY, sel_cmd);
    cell(col + 3, row, f->cmd ? hex2(f->val) : "00", f->cmd ? C_WHITE : C_DGREY, sel_val);
}

static void draw_phrase(void)
{
    int p = cur_phrase();
    put(2, 1, "N", C_LGREY); put(6, 1, "V", C_LGREY); put(9, 1, "I", C_LGREY);
    put(12, 1, "FX1", C_LGREY); put(18, 1, "FX2", C_LGREY); put(24, 1, "FX3", C_LGREY);
    if (p != F8_NONE && prj.phrases[p].rot) {   /* (the rotation, when one is recorded: the loop starts there) */
        put(31, 1, "ROT", C_DGREY); put(35, 1, hex2(prj.phrases[p].rot), C_LCYAN);
    }
    if (p == F8_NONE) { put(2, 4, "NO PHRASE HERE", C_LGREY); put(2, 5, "SEL IN CHAIN TO ADD ONE", C_DGREY); return; }
    for (int r = 0; r < 16; r++) {
        const f8_step_t *s = &prj.phrases[p].s[r];
        int playing = pv.playing[cur_track] && pv.phrase[cur_track] == p && pv.step[cur_track] == r;
        char nm[4];
        model_note_name(nm, s->note);
        put(0, 2 + r, hex1(r), playing ? C_LGREEN : (r & 3) ? C_DGREY : C_LGREY);
        cell(2, 2 + r, nm, s->note == F8_NONE ? C_DGREY : s->note == F8_NOTE_OFF ? C_LRED : C_WHITE, cmode(r, 0, r == ph_row && ph_col == 0));
        cell(6, 2 + r, s->vel == F8_NONE ? "--" : hex2(s->vel), s->vel == F8_NONE ? C_DGREY : C_LCYAN, cmode(r, 1, r == ph_row && ph_col == 1));
        cell(9, 2 + r, s->inst == F8_NONE ? "--" : hex2(s->inst), s->inst == F8_NONE ? C_DGREY : C_YELLOW, cmode(r, 2, r == ph_row && ph_col == 2));
        for (int k = 0; k < 3; k++)
            draw_fx(12 + k * 6, 2 + r, &s->fx[k], cmode(r, 3 + k * 2, r == ph_row && ph_col == 3 + k * 2),
                    cmode(r, 4 + k * 2, r == ph_row && ph_col == 4 + k * 2));
    }
}

/* ---- GROOVE (the M8's, over PHRASE): a groove's sixteen rows, the ticks each phrase step takes in turn -- six a
 * step at the default 24 a quarter note, so 06 06; "--" ends it (it loops from row 0 there), and 00 skips the
 * step. Groove 00 is every track's until a GRV names another. ---- */
static int groove_len(const f8_groove_t *g) { int n = 0; while (n < F8_STEPS && g->t[n] != F8_NONE) n++; return n; }
/* the ticks a 16-step phrase takes with it (the M8's sum, under the page: 96 is the straight count) */
static int groove_total(const f8_groove_t *g)
{
    int n = groove_len(g), sum = 0;
    if (!n) return 6 * F8_STEPS;
    for (int i = 0; i < F8_STEPS; i++) sum += g->t[i % n];
    return sum;
}
static void draw_groove(void)
{
    const f8_groove_t *g = &prj.grooves[gr_num];
    put(2, 1, "TIC", C_LGREY); put(8, 1, "PPQ", C_LGREY); put(13, 1, "SWING", C_LGREY);
    put(8, 2, "24", C_WHITE);
    {   /* SWING: the first pair's share to its first step, as the M8 shows it (06 06: 50.0%) */
        int a = g->t[0], b = g->t[1];
        if (a != F8_NONE && b != F8_NONE && a + b) {
            int pm = (a * 1000 + (a + b) / 2) / (a + b);   /* (per mille, rounded) */
            char sw[8];
            strcpy(sw, dec(pm / 10)); strcat(sw, "."); strcat(sw, dec(pm % 10)); strcat(sw, "%");
            put(13, 2, sw, C_WHITE);
        } else put(13, 2, "--", C_DGREY);
    }
    int playing_row = -1;               /* the row the cursor's track is on, when it plays this groove */
    if (pv.mode != PM_STOP && pv.playing[cur_track] && pv.groove[cur_track] == gr_num) playing_row = pv.groove_row[cur_track];
    for (int r = 0; r < F8_STEPS; r++) {
        int v = g->t[r];
        put(0, 2 + r, hex1(r), r == playing_row ? C_LGREEN : C_DGREY);
        cell(2, 2 + r, v == F8_NONE ? "--" : hex2(v), v == F8_NONE ? C_DGREY : v ? C_WHITE : C_LGREY, r == gr_row);
    }
}

/* The CHORDS page (V_CHORDS): one bank chord a screen, as GROOVE's one groove. Its six offsets in the active
 * scale's steps ("--" unused), and beside each the note it makes from the key's root (octave 4) under the cursor
 * track's active scale -- so the same chord reads as the key's own chord on whatever scale is in force. The
 * chord's tones, the root first, on the line below. K3 the chord; the keys play the chord shown (ui.c's
 * keys_chord_of), on a MIDI OUT track. */
static void draw_chords(void)
{
    const int8_t *c = prj.chords[ch_num];
    int key = pv.sc_key[cur_track] % 12, scale = pv.sc_scale[cur_track] & 15;
    int root = 48 + key;
    char nm[4];
    put(2, 1, "STEP", C_LGREY); put(8, 1, "NOTE", C_LGREY);
    put(15, 1, "KEY", C_LGREY); model_note_name(nm, root); nm[1] = nm[1] == '-' ? ' ' : nm[1]; nm[2] = 0;
    put(19, 1, nm, C_WHITE);
    put(22, 1, prj.scales[scale].name, C_WHITE);
    put(0, 2, "R", C_DGREY); put(3, 2, "00", C_LGREY);
    model_note_name(nm, root); put(8, 2, nm, C_LGREY);
    int8_t steps[CHORD_MAX];
    uint8_t note[CHORD_MAX];
    int n = 0;
    steps[n++] = 0;
    for (int r = 0; r < F8_CHORD_N; r++) {
        int v = c[r];
        put(0, 3 + r, hex1(r), C_DGREY);
        if (v == F8_CHORD_OFF) { cell(2, 3 + r, "---", C_DGREY, r == ch_row); continue; }
        char t[4];
        t[0] = v < 0 ? '-' : '+'; strcpy(t + 1, hex2(v < 0 ? -v : v));
        cell(2, 3 + r, t, C_WHITE, r == ch_row);
        int8_t one[2] = { 0, (int8_t)v };
        uint8_t nn[2];
        chord_tones(root, one, 2, key, &prj.scales[scale], nn, NULL);
        model_note_name(nm, nn[1]); put(8, 3 + r, nm, C_LCYAN);
        steps[n++] = (int8_t)v;
    }
    chord_tones(root, steps, n, key, &prj.scales[scale], note, NULL);
    put(0, 10, "TONES", C_LGREY);
    for (int i = 0; i < n; i++) { model_note_name(nm, note[i]); put(6 + i * 4, 10, nm, i ? C_LCYAN : C_LGREY); }
}

static void draw_table(void)
{
    int t = cur_table();
    put(2, 1, "N", C_LGREY); put(6, 1, "V", C_LGREY);
    put(9, 1, "FX1", C_LGREY); put(15, 1, "FX2", C_LGREY); put(21, 1, "FX3", C_LGREY);
    for (int r = 0; r < 16; r++) {
        const f8_tstep_t *s = &prj.tables[t].s[r];
        int playing = pv.playing[cur_track] && pv.table_pos[cur_track] == r && pv.note[cur_track] != F8_NONE;
        put(0, 2 + r, hex1(r), playing ? C_LGREEN : C_DGREY);
        cell(2, 2 + r, hex2(s->n), s->n ? C_WHITE : C_DGREY, cmode(r, 0, r == tb_row && tb_col == 0));
        cell(6, 2 + r, s->vel == F8_NONE ? "--" : hex2(s->vel), s->vel == F8_NONE ? C_DGREY : C_LCYAN, cmode(r, 1, r == tb_row && tb_col == 1));
        for (int k = 0; k < 3; k++)
            draw_fx(9 + k * 6, 2 + r, &s->fx[k], cmode(r, 2 + k * 2, r == tb_row && tb_col == 2 + k * 2),
                    cmode(r, 3 + k * 2, r == tb_row && tb_col == 3 + k * 2));
    }
}

/* MODS: with the cursor in a slot's settings below AMT, K1-K4 turn its settings after AMT in order (ATK DEC SUS
 * REL; ATK HOLD DEC; OSC TRIG FREQ; ...), and a knob left over turns AMT; the footer says which. On the slot's MOD,
 * DEST or AMT row: none (K1 edits the cursor's field). The field knob ki (0-3) turns, or -1. (build_fields first.) */
/* FMSYNTH's operator grid (rows 7-10: A-D; columns 0 SHAPE, 9 RAT, 13 LEV, 17 FB): its fields have no labels of
 * their own (the page draws the headers), so the footer names them by these */
static const uint8_t FM_COL[4] = { 0, 9, 13, 17 };
static const char *const FM_COLN[4] = { "SHP", "RAT", "LEV", "FB" };
static int fm_grid_col(int f)           /* field f's column in the grid (0-3), or -1 */
{
    if (view != V_INST || prj.insts[cur_inst()].type != IT_FMSYNTH || f < 0 || f >= nfields) return -1;
    if (fields[f].row < 7 || fields[f].row > 10) return -1;
    for (int c = 0; c < 4; c++) if (fields[f].col == FM_COL[c]) return c;
    return -1;
}
/* The field SELECT reaches from field `from`, d rows on (+1 down, -1 up): the nearest row that way, and on it the
 * field nearest the column (no column is remembered: down then up comes back only when the rows line up). -1:
 * none that way. (build_fields first.) */
/* INST.: its two columns walked one after the other. Down the left (the engine's rows, then FILTER CUTOFF RES), on
 * from its foot to the right's head (AMP .. REV), and up the same way back: a column's gap -- WAVSYNTH ends at row
 * 10 and FILTER is at 13, beside CHO and DEL -- no longer pulls the cursor across, and down then up retrace each
 * other. (It went to the nearest row of either column: down from MIRROR landed on CHO, up from FILTER on DEL.) */
#define INST_RIGHT 20                   /* (a field at this column or past it is the right column's) */
static int field_step_inst(int from, int d)
{
    const field_t *c = &fields[from];
    const int side = c->col >= INST_RIGHT;
    int row = -1, bd = 1000;
    for (int i = 0; i < nfields; i++) {
        if ((fields[i].col >= INST_RIGHT) != side) continue;
        int dr = (fields[i].row - c->row) * d;
        if (dr > 0 && dr < bd) { bd = dr; row = fields[i].row; }
    }
    int best = -1;
    if (row >= 0) {                     /* the next row of this column: the field nearest the column */
        int bx = 1000;
        for (int i = 0; i < nfields; i++) {
            if (fields[i].row != row || (fields[i].col >= INST_RIGHT) != side) continue;
            int dx = fields[i].col - c->col; if (dx < 0) dx = -dx;
            if (dx < bx) { bx = dx; best = i; }
        }
        return best;
    }
    if (side == (d > 0)) return -1;     /* (the right's foot going down, the left's head going up: the end) */
    /* across: down from the left's foot to the right's head, up from the right's head to the left's foot (its
     * row's first field) */
    for (int i = 0; i < nfields; i++) {
        if ((fields[i].col >= INST_RIGHT) == side) continue;
        if (best < 0) { best = i; continue; }
        const field_t *f = &fields[i], *b = &fields[best];
        if (d > 0 ? (f->row < b->row || (f->row == b->row && f->col < b->col))
                  : (f->row > b->row || (f->row == b->row && f->col < b->col))) best = i;
    }
    return best;
}
static int field_step(int from, int d)
{
    if (from < 0 || from >= nfields) return -1;
    if (view == V_INST) return field_step_inst(from, d);
    const field_t *c = &fields[from];
    int row = -1, bd = 1000;
    for (int i = 0; i < nfields; i++) {
        int dr = (fields[i].row - c->row) * d;
        if (dr > 0 && dr < bd) { bd = dr; row = fields[i].row; }
    }
    if (row < 0) return -1;
    int best = -1, bx = 1000;
    for (int i = 0; i < nfields; i++) {
        if (fields[i].row != row) continue;
        int dx = fields[i].col - c->col; if (dx < 0) dx = -dx;
        if (dx < bx) { bx = dx; best = i; }
    }
    return best;
}
/* the pages whose K1-K4 are their fields: every page made of fields (and the mixer, a field a cell) */
static int knob_page(int v)
{
    return v == V_INST || v == V_MODS || v == V_PROJECT || v == V_MIDI || v == V_FX || v == V_EQ ||
           v == V_SETTINGS || v == V_MIXER || v == V_SCALE || v == V_LIMIT || v == V_THEME;
}
/* The field knob ki (0-3) turns, or -1 (build_fields first). One rule on every page of fields: K1 the cursor's
 * field, K2-K4 the next three SELECT would reach going down -- so SELECT one row, and all four move one on. The
 * mixer: the cursor's cell and the next three in its order (tracks 1-8, CHO DEL REV, MIX LIM DJF OTT).
 * (Each page had its own knob rules once -- groups that held the knobs while the cursor was in them, the
 * engine's own four, the operator grid, the MODS slot's settings after AMT, K1 / K2 the cursor's at two step
 * sizes -- and no two agreed.) */
static int knob_field(int ki)
{
    if (!knob_page(view) || ki < 0 || ki > 3) return -1;
    if (view == V_MIXER) { int f = mixer_field + ki; return f < MIX_F_COUNT ? f : -1; }
    int f = *field_cursor();
    if (f >= nfields) return -1;
    for (int k = 0; k < ki && f >= 0; k++)
        do f = field_step(f, 1);        /* (a trigger -- KIT, NEW, ERASE, ABOUT -- is SEL's, not a knob's: past it) */
        while (f >= 0 && (fields[f].p == &kit_go || fields[f].p == &new_go || fields[f].p == &erase_go ||
                          fields[f].p == &about_go || fields[f].p == &bt_go));
    return f;
}
/* a knob's field's name, for the footer: its label, or what the page draws for it where it has none */
static const char *knob_label(int f)
{
    static char kl[8];
    if (view == V_MIXER) {
        static const char *const N[MIX_F_COUNT - F8_TRACKS] = { "CHO", "DEL", "REV", "MIX", "LIM", "DJF", "OTT" };
        if (f < F8_TRACKS) { strcpy(kl, "TRK"); strcat(kl, dec(f + 1)); return kl; }
        return N[f - F8_TRACKS];
    }
    int gc = fm_grid_col(f);
    if (gc >= 0) {
        kl[0] = (char)('A' + fields[f].row - 7); kl[1] = 0; strcat(kl, FM_COLN[gc]);
        return kl;
    }
    if (fields[f].label && fields[f].label[0]) return fields[f].label;
    return "--";
}
static void mixer_fields(void)
{
    /* (the mixer's cursor is its own: mixer_move, mixer_cell. A field a cell, in the page's order, so the page's
     * keys and footer have one, as every view's; their labels are blank: the page draws its own) */
    nfields = 0;
    for (int f = 0; f < MIX_F_COUNT; f++) field(0, 0, 0, FK_HEX, mixer_cell(f), 0, 0xFF, 0, 0xFF);
}
static void draw_fields(void)
{
    build_fields();
    int *fc = field_cursor();
    if (*fc >= nfields) *fc = nfields ? nfields - 1 : 0;
    for (int i = 0; i < nfields; i++) field_draw(&fields[i], i == *fc);
    for (int k = 0; k < 4; k++) {       /* (the knobs' fields: their labels green; the footer says which knob) */
        int f = knob_field(k);
        if (f >= 0) put(fields[f].col, fields[f].row, fields[f].label, C_LGREEN);
    }
    if (view == V_INST && prj.insts[cur_inst()].type == IT_FMSYNTH) {
        int on = fm_grid_col(inst_field) >= 0;   /* (the knobs on an operator: the headers green) */
        for (int c = 1; c < 4; c++) put(FM_COL[c], 6, FM_COLN[c], on ? C_LGREEN : C_DGREY);
        put(22, 6, "MOD A", C_DGREY); put(29, 6, "MOD B", C_DGREY);
    }
    if (view == V_INST && prj.insts[cur_inst()].type == IT_NONE) put(0, 6, "K1: PICK A TYPE", C_DGREY);
    /* (PROJECT showed the firmware's version and build at the right column's foot, rows 15-16, until CHORDS
     * took row 16 there: BUILD and its code drew over CHORDS 00 SEL: EDIT, illegible, 2026-11-30. The version and
     * build are on ABOUT, in the settings) */
    if (view == V_SETTINGS) {            /* the audio interrupt's load: the last half's, the most, the dropouts
                                           * (PROJECT's, moved with CPU TEST to the settings' page) */
        plat_cpu_t c;
        plat_cpu(&c, 0);
        uint32_t h = c.half_us ? c.half_us : 5804;
        static const char *L[3] = { "CPU", "MAX", "LATE" };
        uint32_t v3[3] = { c.last_us * 100 / h, c.max_us * 100 / h, c.late > 999 ? 999 : c.late };
        for (int i = 0; i < 3; i++) {   /* (right-aligned to column 32; % after the two loads) */
            const char *n = dec((int)v3[i]);
            put(24, 2 + i, L[i], C_LGREY);
            put(32 - (int)strlen(n), 2 + i, n, i == 2 && c.late ? C_LCYAN : C_WHITE);
            if (i < 2) put(32, 2 + i, "%", C_LGREY);
        }
        /* MAX's split: the costliest half's stages, in % of a half (they add up to it; MAX, the platform's, also
         * counts what runs around the app) -- VO the voices, FX the send effects on core 1, EQ the main EQ, MS
         * the master stage and the output, ETC the rest (the ticks, the view) */
        player_view_t pv;
        player_view(&pv);
        static const char *SL[5] = { "VO", "FX", "EQ", "MS", "ETC" };
        static const uint8_t SX[5] = { 1, 7, 13, 19, 25 }, SY[5] = { 14, 14, 14, 14, 14 };   /* (row 14: PAD LAYOUT took 7,
                                                                                    * and TOOLS' rows follow) */
        for (int i = 0; i < 5; i++) {
            uint32_t pc = pv.st_max[i] * 100 / h;
            put(SX[i], SY[i], SL[i], C_DGREY);
            put(SX[i] + (int)strlen(SL[i]) + 1, SY[i], dec((int)(pc > 999 ? 999 : pc)), C_LGREY);
        }
        /* core 2's own most (the reverb's blocks, handed over), or OFF when it is not running (held after a fault,
         * kept off after a crash until a power-on, or SECOND CORE off) */
        put(32, 14, "C2", C_DGREY);
        if (c.c2_state == PLAT_C2_ON) {
            uint32_t pc = c.c2_max_us * 100 / h;
            put(35, 14, dec((int)(pc > 99 ? 99 : pc)), C_LGREY);
        } else {                        /* why not: SECOND CORE off; starting; or stopped, and what stopped it */
            static const char *WHY[6] = { "STOP", "NOANS", "MISRD", "STUCK", "FAULT", "CRASH" };
            put(35, 14, c.c2_state == PLAT_C2_STARTING ? "..." : c.c2_state == PLAT_C2_OFF ? "OFF" :
                       c.c2_why < 6 ? WHY[c.c2_why] : "STOP", C_LCYAN);
        }
        bt_draw();
    }
    if (view == V_INST && prj.insts[cur_inst()].type == IT_MIDIOUT) {
        put(8, 9, "NUM VAL", C_DGREY); put(29, 9, "NUM VAL", C_DGREY);
    }
    if (view == V_INST && prj.insts[cur_inst()].type == IT_SAMPLER) {
        /* (column 26: a bank sample's name, U01 and ten letters, runs to 24) */
        const f8_inst_t *in = &prj.insts[cur_inst()];
        int n = snd_sample_slices(in->p[SP_SAMPLE]);
        if (snd_sample_missing(in)) put(26, 5, "MISSING", C_LCYAN);
        else if (n) { put(26, 5, "SLICES", C_DGREY); put(33, 5, dec(n), C_DGREY); }   /* (a count: decimal) */
    }
}

/* The effects' own page: the send picked along the top (the one shown bright, and a mark on every one that
 * actually has work -- fx_active(): a send above zero, or a tail still ringing), its parameters, and for the delay
 * what its TIMEs come to in milliseconds. TIME is beats, so the byte alone says nothing, and the line's ceiling is
 * RAM: when it bites, the figure turns yellow and says MAX instead of lying quietly. */
static void draw_fxpage(void)
{
    int x = 0;
    for (int e = 0; e < FXE_COUNT; e++) {
        put(x, 1, fxe_name(e), e == fx_sel ? C_WHITE : C_DGREY);
        if (fx_active() & 1u << e) put(x + 7, 1, "*", C_LGREEN);
        x += 10;
    }
    draw_fields();
    static const char *NOTE[FXE_COUNT] = { "DEPTH THE SWING  FREQ ITS SPEED",
                                           "TIME: HI. BEATS  LO. 16THS OF A BEAT",
                                           "DECAY THE TAIL  SHIMMER AN OCTAVE UP" };
    put(0, 11, NOTE[fx_sel >= FXE_COUNT ? 0 : fx_sel], C_DGREY);
    if (fx_sel == FXE_DEL)
        for (int s = 0; s < 2; s++) {
            int ms = fx_delay_ms(FXE_DEL, s);          /* (this is what works out the cut flag for this side) */
            int cut = fx_delay_cut(FXE_DEL, s);
            put(14, fx_time_row[s], dec(ms), cut ? C_YELLOW : C_LCYAN);
            put(19, fx_time_row[s], cut ? "MS MAX" : "MS", cut ? C_YELLOW : C_LCYAN);
        }
}

/* The 3-band EQ page (the M8's EQ Editor, slice A: the mix only, no banks yet). A band is a RBJ biquad with
 * settings: GAIN (centi-dB, signed), FREQ (Hz), Q (byte/32), TYPE (7), MODE (5). The page shows the combined
 * curve (eq_db()) and a 3×5 grid for the three bands' five parameters each. */
static const char *eq_type_name(int t)
{
    static const char *names[EQT_COUNT] = { "LOWCUT", "LOWSHELF", "BELL", "BANDPASS", "HISHELF", "HICUT", "ALLPASS" };
    return names[t];
}

static const char *eq_mode_name(int t)
{
    static const char *names[EQM_COUNT] = { "STEREO", "MID", "SIDE", "LEFT", "RIGHT" };
    return names[t];
}

static void eq_fields(void)
{
    /* the band ALG picks (its name drawn by the page, row 1), its five settings; each one's reset (EDIT held)
     * the band's new-song value, as model_new() sets it */
    static const uint16_t DEF_HZ[EQ_BANDS] = { 50, 1547, 5000 };
    static const uint8_t DEF_Q[EQ_BANDS] = { 0x50, 0x64, 0x50 }, DEF_TYPE[EQ_BANDS] = { EQT_BELL, EQT_BELL, EQT_HISHELF };
    if (eq_band >= EQ_BANDS) eq_band = 0;
    const int b = eq_band;
    nfields = 0;
    field("GAIN", 2, 0, FK_CDB, &prj.eq_gain[b], -1200, 1200, NULL, 0);
    field("FREQ", 3, 0, FK_HZ, &prj.eq_freq[b], 20, 20000, NULL, DEF_HZ[b]);
    field("Q", 4, 0, FK_HEX, &prj.eq_q[b], 1, 127, NULL, DEF_Q[b]);
    field_vc(8);                        /* (a one-letter label sits tight: lined up with the rest instead) */
    field("TYPE", 5, 0, FK_ENUM, &prj.eq_type[b], 0, EQT_COUNT - 1, eq_type_name, DEF_TYPE[b]);
    field("MODE", 6, 0, FK_ENUM, &prj.eq_mode[b], 0, EQM_COUNT - 1, eq_mode_name, EQM_STEREO);
}

/* The LIMITER page (V_LIMIT): the M8's Limiter & Mix Scope view without its scope -- the master's own settings,
 * the mixer's four (MIX LIM DJF OTT) among them, and what the mixer has no room for: SOFT CLIP, the limiter's
 * ATK and REL, the DJ filter's TYPE and RES. SEL on MIX, LIM, DJF or OTT in the mixer opens it, HOME goes back.
 * OTT's TIME and COLOR are under it. */
static const char *lim_ms_name(int ms)
{
    static char b[2][8];
    static int n;
    char *p = b[n++ & 1];
    strcpy(p, dec(ms)); strcat(p, " MS");
    return p;
}
static const char *lim_atk_name(int v)   /* (tenths: a step is 0.4 ms) */
{
    static char b[12];
    int t = v * 1000 / 255;
    strcpy(b, dec(t / 10)); strcat(b, "."); strcat(b, dec(t % 10)); strcat(b, " MS");
    return b;
}
static const char *lim_rel_name(int v) { return v ? lim_ms_name(4 + (v - 1) * 996 / 254) : "AUTO"; }
static const char *djf_name(int v)
{
    if (v == 0x80) return "OFF";
    int t = prj.dj_type < DJT_COUNT ? prj.dj_type : DJT_LPHP, hi = v > 0x80;
    return hi ? (t == DJT_LPBS ? "BAND-STOP" : "HIGH-PASS") : (t == DJT_BSHP ? "BAND-STOP" : "LOW-PASS");
}
static const char *ott_time_name(int v)   /* its envelopes' speed as the M8 shows it: 10 % .. 1000 % */
{
    static char b[8];
    /* 10^((v - 128) / 128) x 100, from the same table's curve: 10 x 100^(v / 256), near enough on a screen */
    static const uint16_t P[17] = { 10, 13, 18, 24, 32, 42, 56, 75, 100, 133, 178, 237, 316, 422, 562, 750, 1000 };
    int i = v >> 4, p = P[i] + ((P[i + 1] - P[i]) * (v & 15)) / 16;
    strcpy(b, dec(p)); strcat(b, "%");
    return b;
}
static const char *ott_color_name(int v) { return v < 0x80 ? "BASS" : v > 0x80 ? "TREBLE" : "EVEN"; }
static void limit_fields(void)
{
    nfields = 0;
    field("MIX", 2, 0, FK_HEX, &prj.vol_main, 0, 0xFF, 0, 0xFF); field_vc(11);
    field("SOFT CLIP", 3, 0, FK_ONOFF, &prj.soft_clip, 0, 1, onoff_name, 0); field_vc(11);
    field("LIM", 5, 0, FK_HEX, &prj.lim, 0, 0xFF, 0, 0); field_vc(11);
    field("ATK", 6, 0, FK_HEX, &prj.lim_atk, 0, 0xFF, lim_atk_name, 0); field_vc(11);
    field("REL", 7, 0, FK_HEX, &prj.lim_rel, 0, 0xFF, lim_rel_name, 0); field_vc(11);
    field("DJF", 9, 0, FK_HEX, &prj.djf, 0, 0xFF, djf_name, 0x80); field_vc(11);
    field("TYPE", 10, 0, FK_ENUM, &prj.dj_type, 0, DJT_COUNT - 1, f8_djt_name, DJT_LPHP); field_vc(11);
    field("RES", 11, 0, FK_HEX, &prj.dj_res, 0, 0xFF, 0, 0x40); field_vc(11);
    field("OTT", 13, 0, FK_HEX, &prj.ott, 0, 0xFF, 0, 0); field_vc(11);
    field("TIME", 14, 0, FK_HEX, &prj.ott_time, 0, 0xFF, ott_time_name, 0x80); field_vc(11);
    field("COLOR", 15, 0, FK_HEX, &prj.ott_color, 0, 0xFF, ott_color_name, 0x80); field_vc(11);
}

/* The scale view (V_SCALE): one scale a screen. 00 CHROMATIC is the default (all twelve intervals, no
 * detune). No mini-map place (left of PROJECT would be a sixth column). The page is fields, as every page's:
 * row 1 the scale (its name from the project's scales, not the factory table) and the key, rows 2-13 the
 * twelve intervals (their note against the key, EN, DET), the hint at 14. K1-K4 follow the page's rule
 * (knob_field): K1 the field at the cursor, K2-K4 the next three down; SELECT/ALG walk them. PRESETS is the
 * track, as everywhere; the pad's OPTION + LEFT/RIGHT, UP/DOWN step the sixteen (the manual's p. 29,
 * pad_arrow); EDIT + OPTION resets the slot to its factory scale. PROJECT's SCALE field,
 * SEL on it, opens the page; HOME or GLO comes back. */
static const char *scale_slot_name(int i) { return i >= 0 && i < 16 ? prj.scales[i].name : ""; }
static const char *scale_key_name(int k)
{
    static const char N[12][3] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return N[((k % 12) + 12) % 12];
}
static void scale_fields(void)
{
    nfields = 0;
    field("SCALE", 1, 0, FK_HEX, &prj.scale, 0, 15, scale_slot_name, 0);
    field("KEY", 1, 23, FK_ENUM, &prj.key, 0, 11, scale_key_name, 0);   /* (23: WHOLE TONE / HALFWH DIM reach 20) */
    static char nn[12][3];
    for (int i = 0; i < 12; i++) {
        /* the row's name against the key: interval i is the note key + i (KEY D: D, D#, ...) */
        const char *n = scale_key_name(prj.key + i);
        nn[i][0] = n[0]; nn[i][1] = n[1]; nn[i][2] = 0;
        field(nn[i], 2 + i, 0, FK_ONOFF, &prj.scales[prj.scale].en[i], 0, 1, onoff_name, 1);
        field_vc(4);
        field("DET", 2 + i, 12, FK_CENTS, (void *)&prj.scales[prj.scale].det[i], -2400, 2400, 0, 0);
    }
}
static void draw_scale(void)
{
    draw_fields();
    put(0, 14, "OPT+L/R: SCALE  EDIT+OPT: RESET", C_DGREY);
}
/* ---- MIDI mappings (the M8's MIDI Mapping view) ----
 * A CC on CONTROL MAP CH sets a song byte (prj.maps, model.h). Learned on any page of the song's settings (INST.,
 * MODS, the mixer, LIMITER, FX, EQ, PROJECT, MIDI, SCALE): the cursor on the parameter, OPTION held, the CC
 * moved -- a parameter has one mapping (learning it again moves it to the new CC), a CC may drive many. The
 * MIDI MAPS page (SEL on the MIDI page's MAPPINGS) lists them: CC, MIN, MAX and the parameter by name; K1 / K2
 * change them, REC deletes. A byte is mappable when it is the song's and one byte wide (hex, names, on/off,
 * signed hex); 16-bit ones (TEMPO, the EQ's) and modulation destinations are not. */
static uint32_t map_off(const f8_map_t *m) { return m->off[0] | (uint32_t)m->off[1] << 8 | (uint32_t)m->off[2] << 16; }
static int map_find(uint32_t off)
{
    for (int i = 0; i < prj.n_maps; i++) if (map_off(&prj.maps[i]) == off) return i;
    return -1;
}
static int map_delete(int i)
{
    if (i < 0 || i >= prj.n_maps) return 0;
    for (int j = i; j + 1 < prj.n_maps; j++) prj.maps[j] = prj.maps[j + 1];
    prj.n_maps--;
    memset(&prj.maps[prj.n_maps], 0, sizeof prj.maps[0]);
    if (maps_row >= prj.n_maps && maps_row > 0) maps_row = prj.n_maps - 1;
    return 1;
}
/* the field's byte, if a mapping may drive it: the song's (not the maps themselves), one byte, a plain value */
static int map_target(const field_t *f, uint32_t *off)
{
    const uint8_t *b = (const uint8_t *)&prj;
    if (f->p < b || f->p >= (const uint8_t *)prj.maps) return 0;
    if (f->kind != FK_HEX && f->kind != FK_ENUM && f->kind != FK_ONOFF && f->kind != FK_DEC && f->kind != FK_SHEX) return 0;
    *off = (uint32_t)(f->p - b);
    return 1;
}
/* a mapped byte's name, as its page shows it: "I05 CUTOFF", "TRK3", "DELAY FEEDBK" -- the pages' own fields
 * looked through for the one that edits it (they are built into fields[]: never while a page's are in use) */
static const char *map_name(uint32_t off)
{
    static char nm[28];
    const uint8_t *p = (const uint8_t *)&prj + off;
    const uint8_t *ib = (const uint8_t *)prj.insts;
    nm[0] = 0;
    if (p >= ib && p < ib + sizeof prj.insts) {
        int i = (int)((p - ib) / sizeof prj.insts[0]);
        strcpy(nm, "I"); strcat(nm, hex2(i)); strcat(nm, " ");
        for (int pass = 0; pass < 2; pass++) {
            if (pass) mods_fields(&prj.insts[i]); else inst_fields(&prj.insts[i]);
            for (int f = 0; f < nfields; f++)
                if (fields[f].p == p && fields[f].label && fields[f].label[0]) { strncat(nm, fields[f].label, 18); return nm; }
        }
        strcat(nm, "+"); strcat(nm, hex2((int)((p - ib) % sizeof prj.insts[0])));
        return nm;
    }
    for (int f = 0; f < MIX_F_COUNT; f++)
        if (mixer_cell(f) == p) {
            static const char *const N[MIX_F_COUNT - F8_TRACKS] = { "MODFX VOL", "DELAY VOL", "REVERB VOL", "MIX", "LIM", "DJF", "OTT" };
            if (f < F8_TRACKS) { strcpy(nm, "TRK"); strcat(nm, dec(f + 1)); strcat(nm, " VOL"); return nm; }
            return N[f - F8_TRACKS];
        }
    const uint8_t fs = fx_sel, eb = eq_band;
    const char *pre = "";
    int found = -1;
    for (int pg = 0; pg < 9 && found < 0; pg++) {
        switch (pg) {
        case 0: limit_fields(); pre = ""; break;
        case 1: midi_fields(); pre = "MIDI "; break;
        case 2: proj_fields(); pre = ""; break;
        case 3: case 4: case 5: fx_sel = (uint8_t)(pg - 3); fx_fields(); pre = pg == 3 ? "MODFX " : pg == 4 ? "DELAY " : "REVERB "; break;
        case 6: case 7: case 8: eq_band = (uint8_t)(pg - 6); eq_fields(); pre = pg == 6 ? "EQ LOW " : pg == 7 ? "EQ MID " : "EQ HIGH "; break;
        }
        for (int f = 0; f < nfields; f++)
            if (fields[f].p == p && fields[f].label && fields[f].label[0]) { found = f; break; }
    }
    fx_sel = fs; eq_band = eb;
    if (found >= 0) { strcpy(nm, pre); strncat(nm, fields[found].label, 18); return nm; }
    if (p >= (const uint8_t *)prj.scales && p < (const uint8_t *)prj.scales + sizeof prj.scales) {
        strcpy(nm, "SCALE "); strcat(nm, hex2((int)((p - (const uint8_t *)prj.scales) / sizeof prj.scales[0])));
        return nm;
    }
    strcpy(nm, "BYTE "); strcat(nm, hex2((int)(off >> 16))); strcat(nm, hex2((int)(off >> 8))); strcat(nm, hex2((int)off));
    return nm;
}
static int map_signed(const f8_map_t *m) { return (m->cc & F8_MAP_SIGNED) != 0; }
static int map_v(const f8_map_t *m, uint8_t b) { return map_signed(m) ? (int8_t)b : b; }
/* K1 / K2 on the page: the CC 0-127, MIN and MAX inside the parameter's own range */
static void map_edit(int delta, int coarse)
{
    if (maps_row >= prj.n_maps) return;
    f8_map_t *m = &prj.maps[maps_row];
    if (maps_col == 0) {
        int cc = clampi((m->cc & 0x7F) + delta * (coarse ? 10 : 1), 0, 127);
        m->cc = (uint8_t)((m->cc & F8_MAP_SIGNED) | cc);
    } else {
        uint8_t *x = maps_col == 1 ? &m->lo : &m->hi;
        int lo = map_v(m, m->flo), hi = map_v(m, m->fhi);
        int v = clampi(map_v(m, *x) + delta * (coarse ? 16 : 1), lo < hi ? lo : hi, lo < hi ? hi : lo);
        *x = (uint8_t)v;
    }
    changed();
}
static const char *maps_go_name(int v) { (void)v; static char b[16]; strcpy(b, "SEL: "); strcat(b, dec(prj.n_maps)); strcat(b, " SET"); return b; }
static void draw_maps(void)
{
    if (prj.midi_map_chan) { put(0, 1, "CONTROL MAP CH", C_LGREY); put(15, 1, dec(prj.midi_map_chan), C_WHITE); }
    else put(0, 1, "CONTROL MAP CH OFF (THE MIDI PAGE)", C_YELLOW);
    if (!prj.n_maps) {
        put(0, 4, "NO MAPPINGS YET. TO MAKE ONE:", C_LGREY);
        put(0, 6, "PUT THE CURSOR ON A SETTING (INST.,", C_LGREY);
        put(0, 7, "MODS, MIXER, LIMITER, FX, EQ ...),", C_LGREY);
        put(0, 8, "HOLD OPTION AND MOVE A CC.", C_LGREY);
        return;
    }
    put(3, 2, "CC  MIN MAX  PARAMETER", C_DGREY);
    enum { ROWS = 14 };
    if (maps_row < maps_top) maps_top = maps_row;
    if (maps_row >= maps_top + ROWS) maps_top = maps_row - ROWS + 1;
    for (int k = 0; k < ROWS && maps_top + k < prj.n_maps; k++) {
        int i = maps_top + k, y = 3 + k, sel = i == maps_row;
        const f8_map_t *m = &prj.maps[i];
        char cc[4] = { (char)('0' + (m->cc & 0x7F) / 100), (char)('0' + (m->cc & 0x7F) / 10 % 10), (char)('0' + (m->cc & 0x7F) % 10), 0 };
        put(0, y, hex2(i), C_DGREY);
        cell(3, y, cc, C_WHITE, sel && maps_col == 0);
        cell(8, y, map_signed(m) ? shex(m->lo) : hex2(m->lo), C_WHITE, sel && maps_col == 1);
        cell(12, y, map_signed(m) ? shex(m->hi) : hex2(m->hi), C_WHITE, sel && maps_col == 2);
        put(16, y, map_name(map_off(m)), C_LCYAN);
    }
}

const char *ui_scale_row_name(int i)   /* (the interval row's name, against the key: for ui_test) */
{
    if (view != V_SCALE) return "";
    build_fields();
    return i >= 0 && i < 12 ? fields[2 + 2 * i].label : "";
}
/* The system settings (V_SETTINGS): the theme and the keys' preview, each a step at a time (K1 / K2, SEL
 * held bigger), then the two tools. The page's own rows and the footer's last say what SEL and REC do; the
 * values are the settings' (settings.c), not the song's, so changing one never lights the SAVE star. */
/* The EQ page (the M8's EQ Editor, slice A: the mix only). Shows the combined curve (eq_db()) and
 * the current band's 5 parameters: GAIN, FREQ, Q, TYPE, MODE. */
/* the curve's box, in pixels: under the fields (rows 1-6), above the mini-map (y 180 on), +-12 dB tall */
enum { EQC_X = 3, EQC_Y = 8 * 12, EQC_W = 234, EQC_H = 80 };
_Static_assert(EQC_Y + EQC_H <= MM_Y, "the EQ curve runs into the mini-map");
static int eqc_y(int cdb)                /* centi-dB to the box's row: +12 dB its top, -12 its bottom */
{
    int y = EQC_Y + (EQC_H - 1) / 2 - cdb * (EQC_H - 1) / 2400;
    return y < EQC_Y ? EQC_Y : y > EQC_Y + EQC_H - 1 ? EQC_Y + EQC_H - 1 : y;
}
static void draw_eqpage(void)
{
    static int16_t cdb[EQC_W];          /* (static: off the main loop's stack) */
    char bn[] = "BAND 1";               /* the band ALG picks */
    bn[5] = (char)('1' + eq_band);
    put(0, 1, bn, C_LCYAN);
    put(8, 1, "ALG: BAND", C_DGREY);
    static const int16_t GRID_HZ[3] = { 100, 1000, 10000 };
    for (int x = 0; x < EQC_W; x++)     /* the grid: 0 and +-6 dB across, 100 hz, 1 khz and 10 khz down */
        for (int d = -600; d <= 600; d += 600) g_px(EQC_X + x, eqc_y(d), C_DGREY);
    for (int i = 0; i < 3; i++)
        for (int y = 0; y < EQC_H; y++) g_px(EQC_X + eq_curve_x(GRID_HZ[i], EQC_W), EQC_Y + y, C_DGREY);
    eq_curve(cdb, EQC_W);               /* the combined gain, a point a pixel, joined */
    for (int x = 0; x < EQC_W; x++) {
        int y0 = eqc_y(cdb[x]), y1 = x ? eqc_y(cdb[x - 1]) : y0;
        for (int y = y0 < y1 ? y0 : y1; y <= (y0 < y1 ? y1 : y0); y++) g_px(EQC_X + x, y, C_WHITE);
    }
    for (int b = 0; b < EQ_BANDS; b++) {   /* each band's dot at its frequency on the curve, the one edited yellow */
        int x = eq_curve_x(prj.eq_freq[b], EQC_W), y = eqc_y(cdb[x]);
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++) g_px(EQC_X + x + dx, y + dy, b == eq_band ? C_YELLOW : C_LGREY);
    }
    draw_fields();
}

static void draw_theme(void)
{
    draw_fields();
    /* the swatches: a role each, in its own color as the palette now has it (live), the role's number on it; the
     * one at the cursor outlined bright. The custom colors are made by editing one. */
    for (int r = 0; r < 16; r++) {
        int x = 10 + (r & 3) * 56, y = 112 + (r >> 2) * 21;
        g_rect(x, y, 52, 18, r);
        g_box(x - 1, y - 1, 54, 20, r == theme_role ? C_WHITE : C_DGREY);
        g_text(x + 3, y + 3, &FONT_T, hex1(r), g_ink(r));
    }
    put(0, 16, "EDITING COPIES PRESET TO CUSTOM", C_DGREY);
}
static void draw_settings(void)
{
    draw_fields();
    put(0, 9, "TOOLS", C_DGREY);   /* (row 8: METRONOME) */
}

static void put_center(int y, const ui_font_t *f, const char *s, int c)
{
    g_text((G_W - (int)strlen(s) * f->w) / 2, y, f, s, c);
}
static void draw_splash(void)
{
    /* The splash is a phrase being written in, then struck: the name set down a row at a time, F8 then
     * T-R-A-C-K-E-R, the M8's cursor stepping down the phrase's rows to reveal each (the row's number lighting
     * green as it arrives); the cursor lets go, the letters pivot out of the column onto one horizontal line,
     * and a gleam runs across them, the version and build coming in beneath (the user's: "cursor going down a
     * phrase row reveals F8 T-R-A-C-K-E-R, and then they pivot horizontal / gleam"). All the one font, so the
     * pivot is only motion. Times from the splash's start, ms (SPLASH_MS in ui.h is their end). */
    enum { STEP = 170, ROWS = 8, HOLD = STEP * ROWS + 200, PIVOT = 500, GLEAM_AT = HOLD + PIVOT, GLEAM = 700,
           LY = 104, COL_X = 32, ROW_Y0 = 4, ROW_DY = 28 };
    static const char LET[9] ={ 'F', '8', 'T', 'R', 'A', 'C', 'K', 'E', 'R' };
    static const uint8_t ROW[9] = { 0, 0, 1, 2, 3, 4, 5, 6, 7 };
    static const int TX[9] = { 40, 56, 88, 104, 120, 136, 152, 168, 184 };    /* "F8 TRACKER", centerd */
    int el = (int)(plat_ms() - (splash_until - SPLASH_MS));
    int cur = el / STEP;
    if (cur > ROWS - 1) cur = ROWS - 1;
    int t = el < HOLD ? 0 : el >= HOLD + PIVOT ? 1000 : (el - HOLD) * 1000 / PIVOT;
    int e = t * t * (3000 - 2 * t) / 1000000;                   /* smoothstep, 0 .. 1000 */
    int gx = el < GLEAM_AT ? -1000 : -30 + (el - GLEAM_AT) * 300 / GLEAM;   /* the gleam's x */
    for (int i = 0; i < 9; i++) {
        if (el < HOLD && ROW[i] > cur) continue;                /* (not written yet: the cursor has not come) */
        int sx = (i == 1 ? COL_X + 16 : COL_X);
        int sy = ROW_Y0 + ROW[i] * ROW_DY;
        int x = sx + (TX[i] - sx) * e / 1000, y = sy + (LY - sy) * e / 1000;
        int d = gx - (x + 8); if (d < 0) d = -d;
        char s[2] = { LET[i], 0 };
        g_text(x, y, &FONT_L, s, d < 9 ? C_WHITE : d < 24 ? C_YELLOW : i < 2 ? C_WHITE : C_LCYAN);
    }
    if (el < HOLD) {
        for (int r = 0; r < ROWS; r++)                          /* (the phrase's own row numbers) */
            g_text(2, ROW_Y0 + r * ROW_DY + 10, &FONT_T, hex1(r), r == cur ? C_LGREEN : C_DGREY);
        int by = ROW_Y0 + cur * ROW_DY - 2, bh = ROW_DY + 4;    /* (the cursor: the M8's corner brackets, yellow) */
        g_rect(18, by, 4, 1, C_YELLOW);              g_rect(18, by, 1, 4, C_YELLOW);
        g_rect(218, by, 4, 1, C_YELLOW);             g_rect(221, by, 1, 4, C_YELLOW);
        g_rect(18, by + bh - 1, 4, 1, C_YELLOW);    g_rect(18, by + bh - 4, 1, 4, C_YELLOW);
        g_rect(218, by + bh - 1, 4, 1, C_YELLOW);   g_rect(221, by + bh - 4, 1, 4, C_YELLOW);
    } else {
        int w = 160 * e / 1000;                                 /* a rule drawn out from the middle, under */
        g_hline(120 - w / 2, LY + 44, w, C_DGREY);
        if (e > 600) {
            put_center(LY + 54, &FONT_T, "V " F8_VERSION, C_LGREY);
            put_center(LY + 70, &FONT_T, "BUILD " F8_BUILD, C_DGREY);
        }
    }
}

/* ABOUT: what the firmware is, and where the settings live (the M8's, as the FM-1 can give them). EDIT and
 * HOME both close it; nothing else acts while it is up (ui_poll's modal). */
static void draw_about(void)
{
    static const char v[] = "F8 TRACKER " F8_VERSION;
    put(0, 0, "ABOUT", C_WHITE);
    put(0, 2, sizeof v - 1 <= 24 ? v : "F8 TRACKER", C_LCYAN);
    if (sizeof v - 1 > 24) put(30, 2, F8_VERSION, C_LGREY);
    put(0, 3, "BUILD", C_LGREY);
    put(8, 3, F8_BUILD, C_LGREY);
    put(0, 6, "THE M8'S SYSTEM SETTINGS,", C_LGREY);
    put(0, 7, "AS THE FM-1 CAN GIVE THEM.", C_LGREY);
    put(0, 9, "THE THEME, THE KEYS' PREVIEW", C_LGREY);
    put(0, 10, "AND ITS VOLUME, THE OCTAVE;", C_LGREY);
    put(0, 11, "THE PAD'S CLICK, ERASE; ABOUT.", C_LGREY);
    put(0, 13, "SAVED IN THE FLASH, OUT OF", C_DGREY);
    put(0, 14, "THE SONGS, KEPT BY UPDATES.", C_DGREY);
    put(0, 19, "EDIT / HOME: BACK", C_LGREEN);
}

/* ERASE DATA's question, and the ERASING page (the wipe runs between the two; it holds the audio off, as a
 * save does). SEL or REC erases; HOME keeps everything. */
static int make_kit_bank(void);
static void draw_kit_ask(void)
{
    char s[44];
    int b = make_kit_bank();
    put(0, 3, "MAKE A DRUM KIT?", C_WHITE);
    put(0, 5, "TWELVE DRUMSYNS, ONE OF EACH DRUM", C_LGREY);
    strcpy(s, "(KICK, SNARE, HATS ...), AT ");
    strcat(s, hex2(b)); strcat(s, "-"); strcat(s, hex2(b + DRUM_MODES - 1)); strcat(s, ".");
    put(0, 6, s, C_LGREY);
    put(0, 8, "THE PHRASE'S I COLUMN KEYS PLAY", C_LGREY);
    put(0, 9, "THEM: ONE DRUM A KEY.", C_LGREY);
    strcpy(s, "INSTRUMENT "); strcat(s, hex2(kit_ask_inst)); strcat(s, " STAYS AS IT IS.");
    put(0, 11, s, C_DGREY);
    put(0, 17, "SEL / EDIT: MAKE THE KIT", C_LGREEN);
    put(0, 18, "HOME: JUST THIS ONE DRUMSYN", C_LGREY);
}

static void draw_erase(void)
{
    if (erase_busy) {
        put(0, 8, "ERASING", C_WHITE);
        put(0, 10, "(THE SOUND STOPS A MOMENT)", C_DGREY);
        return;
    }
    put(0, 3, "ERASE ALL SAVED?", C_WHITE);
    put(0, 5, "THE PROJECTS' SLOTS, AND THE", C_LGREY);
    put(0, 6, "INSTRUMENTS' LIBRARY, ARE ERASED.", C_LGREY);
    put(0, 7, "THE SETTINGS GO BACK TO", C_LGREY);
    put(0, 8, "FACTORY. IT CANNOT BE UNDONE.", C_YELLOW);
    put(0, 17, "SEL / REC: ERASE IT", C_LGREEN);
    put(0, 18, "HOME: KEEP, BACK TO THE PAGE", C_LGREY);
}

static void save_pages_drop(void);
void ui_factory_reset(void)
{
    /* The M8's FACTORY RESET, as F8 Tracker's storage: every project slot and every library block erased (a power
     * cut midway leaves the blocks not yet erased, which read as free at the next start), the settings back to
     * factory, the project new. The record that was there is gone with the rest; the new one is written as the
     * settings settle. */
    save_wipe();
    inst_lib_wipe();
    settings_default();
    plat_bt_set(0);                     /* (Bluetooth off and its pairing gone; the radio's own trims stay kept) */
    plat_bt_forget();
    plat_bt_kept(settings.bt);
    settings_dirty();
    model_new();
    snd_bank_bench(0);
    undo_clear();
    welcome = 1;                        /* (as a new FM-1 is) */
    custom_push();
    g_theme(settings.theme);
    player_preview_vol(settings.keys_vol);
    player_metronome(settings.metro);
    octave = settings.keys_oct;
    player_stop();
    song_row = song_scroll = chain_row = chain_col = ph_row = ph_col = tb_row = tb_col = 0;
    cur_track = 0; tb_num = -1; inst_num = 0; inst_shown = -1;
    last_chain = last_phrase = last_inst = 0; inst_picked = 0;
    unsaved = 0;
    save_pages_drop();                  /* (the page's WIPE can come with them open) */
    player_snap_clear();
    erase_busy = 0;
    erase_open = 0;
    say("ERASED");
    dirty = 1;
}

/* the mixer's meters still have something to show: a level, a held peak, or a scope point not yet fallen
 * (the screen redraws while they do, so they fall to silence even after the sound stops) */
static int meters_falling(void)
{
    if (pv.mix_l || pv.mix_r || pv.mix_peak) return 1;
    for (int t = 0; t < F8_TRACKS; t++)
        if (pv.levl[t] || pv.levr[t] || mix_peak_l[t] || mix_peak_r[t]) return 1;
    for (int k = 0; k < F8_SCOPE; k++) if (pv.scope[k]) return 1;
    return 0;
}

static int pad_on(void);                /* (the keys' mode, and the I column's keys: below, with the pad) */
static int key_window(void);
static int wide(void);
static int key_bank(void);
static int key_base(void);
static int key_inst_of_row(void);
static void draw_footer(void)
{
    const char *h = "";
    int p = cur_phrase();
    if (perf_on) {                       /* performance mode: the bottom line names the effects held (joined,
                                          * so a retrig and a send read together), else the two keys' help */
        static char pb[40];
        int c = 0;
        int room = perf_rec ? 35 : 39;               /* ("REC " leads the line while recording) */
        pb[0] = 0;
        for (unsigned i = 0; i < sizeof PERF_KEYS / sizeof PERF_KEYS[0]; i++) {
            if (i < 2 || !(perf_held >> i & 1)) continue;   /* (the snapshot keys'
                                                                                          toasts say theirs) */
            int l = (int)strlen(PERF_KEYS[i].nm);
            if (c + l + (c ? 3 : 0) > room) break;
            if (c) { pb[c++] = ' '; pb[c++] = '+'; pb[c++] = ' '; }
            memcpy(pb + c, PERF_KEYS[i].nm, l);
            c += l;
        }
        if (perf_rec && c) { memmove(pb + 4, pb, c + 1); memcpy(pb, "REC ", 4); }
        pb[c + (perf_rec && c ? 4 : 0)] = 0;
        h = c ? pb : (perf_rec ? "PERF REC: EFFECTS WRITE TO THE ROW" : "PERF: OCT- OCT+ SAVE  OP1 RECALL");
    }
    else if (sel_mode && grid_view(view))    /* (selection mode: two lines in turn, two seconds each -- ui_poll redraws) */
        h = (plat_ms() / 2000u) & 1u ? (view == V_PHRASE ? "EDIT+UP/DN OR K1: MOVE  SHIFT+OPT: WIDER"
                                                          : "SHIFT+OPT: WIDER  HOME: LEAVE")
                                     : "OPT COPY  EDIT+OPT CUT  SHIFT+EDIT PASTE";
    else if (view == V_PHRASE && p != F8_NONE && ph_col >= 3) h = cmd_help(prj.phrases[p].s[ph_row].fx[(ph_col - 3) / 2].cmd);
    else if (view == V_PHRASE && p != F8_NONE && ph_col == 2) {   /* the I column: the bank the keys play, and
                                                                       * what the cell names */
        static char ib[44];
        int i = prj.phrases[p].s[ph_row].inst, b = key_base();
        int lo = b + key_window(), hi = pad_on() && !wide() ? lo + 9 : b + 15;   /* (the pad: ten keys, OCT moves them) */
        if (hi > F8_INSTS - 1) hi = F8_INSTS - 1;
        strcpy(ib, prj.key_base < F8_INSTS ? "KEYS* " : "KEYS ");   /* (*: the pool's block, not the row's bank) */
        strcat(ib, hex2(lo)); strcat(ib, "-"); strcat(ib, hex2(hi)); strcat(ib, "  ");
        if (i == F8_NONE) { strcat(ib, "-- PLAYS "); strcat(ib, hex2(key_inst_of_row())); }
        else {
            const f8_inst_t *in = &prj.insts[i & 0x7F];
            strcat(ib, hex2(i & 0x7F)); strcat(ib, " ");
            strcat(ib, in->type == IT_NONE ? "EMPTY" : f8_inst_type_name(in->type));
            if (in->type != IT_NONE) {
                char nm[F8_NAME];
                memcpy(nm, in->name, F8_NAME - 1); nm[F8_NAME - 1] = 0;
                for (int k = F8_NAME - 2; k >= 0 && (nm[k] == '-' || nm[k] == ' ' || !nm[k]); k--) nm[k] = 0;   /* (the
                                                                                  * name's blank tail: the row is 40) */
                if (nm[0]) { strcat(ib, " "); strcat(ib, nm); }
            }
        }
        h = ib;
    }
    else if (view == V_TABLE && tb_col >= 2) h = cmd_help(prj.tables[cur_table()].s[tb_row].fx[(tb_col - 2) / 2].cmd);
    else if (view == V_GROOVE) {        /* the ticks a phrase takes with it (96: straight), as the M8 sums them */
        static char gb[44];
        int tot = groove_total(&prj.grooves[gr_num]);
        strcpy(gb, "TICKS "); strcat(gb, dec(tot)); strcat(gb, tot == 6 * F8_STEPS ? " (STRAIGHT)" : " (96 STRAIGHT)");
        strcat(gb, "  K3: GROOVE");
        h = gb;
    }
    else if (view == V_CHORDS) h = "K1: STEP  K2: 7  REC: CLEAR  K3: CHORD";
    else if (view == V_SONG) h = "SEL: NEW CHAIN  SEL SEL: LAST  REC: CLEAR";
    else if (view == V_CHAIN) h = "SEL: NEW PHRASE  SEL SEL: LAST  K3: NEXT";
    else if (view == V_MODS || view == V_INST || view == V_INST_POOL) {   /* (the knobs' names replace this below) */
        /* (the pad's OPTION + L/R step the instrument; PRESETS is the track, as everywhere) */
        h = view == V_INST ? "OPT+L/R: INST  REC: DEFAULT" : "OPTION+L/R: INSTRUMENT";
        if (view == V_INST_POOL) h = "K1:TYPE SEL:OPEN EDIT:NEW NOTES OPT:KEYS";
    }
    if (knob_page(view) && !(sel_mode && grid_view(view))) {   /* K1-K4: what each turns, 6 letters a name */
        static char kb[44];
        build_fields();
        if (knob_field(0) >= 0) {
            kb[0] = 0;
            for (int k = 0; k < 4; k++) {
                int f = knob_field(k);
                if (f < 0) continue;
                if (kb[0]) strcat(kb, " ");
                char nm[8];
                strncpy(nm, knob_label(f), 6); nm[6] = 0;
                strcat(kb, "K"); strcat(kb, dec(k + 1)); strcat(kb, ":"); strcat(kb, nm);
            }
            h = kb;
        }
    }
    else if (view == V_PROJECT) h = "K4: TEMPO  SAVE: SAVE THE PROJECT";
    else if (view == V_SETTINGS) h = "K1/K2: CHANGE  SEL: THEME PAGE/TOOLS";
    else if (view == V_EQ) h = "ALG: BAND  SEL/U-D: ROW  K1/K2: VALUE";
    else if (view == V_FX) h = "ALG: SEND  SEL/U-D: ROW  K1/K2: VALUE";
    else if (view == V_MIXER) {     /* 40 columns: the mini-map sits at rows 15-17, columns 35-39, so the footer's
                                     * own row is the whole width again -- and FX from here is where the returns'
                                     * settings are, which is worth saying rather than leaving to be found */
        h = mixer_field >= MIX_F_MAIN ? "SEL: LIMITER PAGE  FX: EFFECTS' SETUP"
                                      : "SEL+REC: MUTE  SEL+HOME: SOLO  FX: SETUP"; }
    else if (view == V_LIMIT) h = "SEL/U-D: ROW  K1/K2: VALUE  HOME: BACK";
    else if (view == V_THEME) h = "SEL/U-D: ROW  K1-K3: VALUE  HOME: BACK";
    else if (view == V_MAPS) h = "K1/K2: VALUE  REC: DELETE  HOME: BACK";
    if (h) put(0, 18, h, C_DGREY);
    if (plat_ms() - toast_t < 2000 && toast[0]) put(0, 19, toast, C_YELLOW);
    else {
        {   /* (the track's row on every page: PRESETS is the track everywhere now, and the instrument the INST
             * field's -- row 1 of the instrument pages, under the header) */
            put(0, 19, "TRK", C_DGREY); put(3, 19, dec(cur_track + 1), C_WHITE);
            put(6, 19, "OCT", C_DGREY); put(9, 19, dec(octave), C_WHITE);
            if (keys_mode == KM_CHORD) {   /* KEYS: CHORD, and the chord a key plays now (the cursor's row's, or
                                            * the track's last; none: single notes) */
                f8_fx_t fx[3];
                put(12, 19, "CHORD", C_LCYAN);
                if (keys_chord_of(ph_row, fx))
                    for (int k = 0; k < 2 && fx[k].cmd != FX_NONE; k++) {
                        put(18 + k * 6, 19, f8_cmd_name(fx[k].cmd), C_WHITE);
                        put(21 + k * 6, 19, hex2(fx[k].val), C_WHITE);
                    }
                else put(18, 19, "NONE", C_DGREY);
                if (view == V_PHRASE && !rec_on) put(31, 19, "REC OFF", C_YELLOW);
            }
            else if (view == V_PHRASE && !rec_on) put(12, 19, "REC OFF: KEYS ONLY PLAY", C_YELLOW);   /* (REC held) */
        }
        if (unsaved) put(39, 19, "*", C_YELLOW);
    }
}

static uint8_t sv_open;                 /* the SAVE list is open (below: the pad's section's end) */
static void draw_save(void);
static void draw(void)
{
    for (int band = 0; band < G_BANDS; band++) {
        draw_band = band;
        g_band(band);
        g_clear(C_BLACK);
        if (splash_open) { draw_splash(); g_push(); continue; }   /* power-on: the whole screen */
        if (sv_open) { draw_save(); g_push(); continue; }
        if (fx_help) { fx_help_draw(); g_push(); continue; }   /* the FX help: the whole screen, as the M8's */
        if (shortcuts_is_open()) { shortcuts_draw(); g_push(); continue; }   /* the shortcuts list: the whole screen */
        if (about_open) { draw_about(); g_push(); continue; }  /* the settings' ABOUT: the whole screen */
        if (ra_show) { draw_runall(); g_push(); continue; }    /* CPU TEST's RUN ALL: its figures, the whole screen */
        if (erase_open) { draw_erase(); g_push(); continue; }  /* its ERASE DATA's question, then the ERASING page */
        if (kit_ask_open) { draw_kit_ask(); g_push(); continue; }   /* DRUMSYN's: make a whole kit? */
        draw_header();
        battery(232);                           /* the battery: standing, 3 bars inside, 7 x 10 at 232, 2 */
        minimap();                              /* the mini-map: bottom right, view indicator */
        /* the body is clipped to rows 0-17 (y 216 is row 18), so the footer's two rows are the footer's alone: a
         * view's page that grows a row too tall cannot run under it, and what a row lands on is not up to every
         * view to remember. The footer draws below, after the clip is lifted (the mini-map, drawn above, keeps
         * itself clear of 216 by its own assertion) */
        g_clip(0, 0, G_W, 18 * CH);
        switch (view) {
        case V_SONG: draw_song(); break;
        case V_CHAIN: draw_chain(); break;
        case V_PHRASE: draw_phrase(); break;
        case V_TABLE: draw_table(); break;
        case V_INST: draw_fields(); break;
        case V_INST_POOL: draw_inst_pool(); break;
        case V_MODS: draw_fields(); break;
        case V_MIXER: draw_mixer(); break;
        case V_PROJECT: draw_fields(); break;
        case V_SCALE: draw_scale(); break;
        case V_CHORDS: draw_chords(); break;
        case V_LIMIT: draw_fields(); break;
        case V_THEME: draw_theme(); break;
        case V_MAPS: draw_maps(); break;
        case V_MIDI: draw_fields(); break;
        case V_FX: draw_fxpage(); break;
        case V_EQ: draw_eqpage(); break;
        case V_SETTINGS: draw_settings(); break;
        case V_GROOVE: draw_groove(); break;
        }
        if (view <= V_TABLE || view == V_GROOVE) draw_tracks_pane();
        g_noclip();
        draw_footer();
        g_push();
    }
}

/* ---- editing ---- */
static int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

static void edit_fx(f8_fx_t *f, int on_cmd, int delta, int type)
{
    if (on_cmd) {
        if (!f->cmd) f->cmd = (uint8_t)last_cmd;
        else f->cmd = (uint8_t)cmd_step(type, f->cmd, delta);
        last_cmd = f->cmd;
    } else {
        if (!f->cmd) { f->cmd = (uint8_t)last_cmd; }
        f->val = (uint8_t)(f->val + delta);
    }
    changed();
}

/* ---- hearing a row: the instrument and velocity a phrase row plays with -- its own, else the nearest row above
 * that names one (as the player carries them down the phrase); no instrument above, the track's ---- */
static int row_inst(int p, int row)     /* (as inst_at_cursor reads it: the screen's and SEL's the same one) */
{
    for (int r = row; r >= 0; r--) if (prj.phrases[p].s[r].inst != F8_NONE) return prj.phrases[p].s[r].inst & 0x7F;
    for (int r = row + 1; r < F8_STEPS; r++)    /* (above the first one named: that one) */
        if (prj.phrases[p].s[r].inst != F8_NONE) return prj.phrases[p].s[r].inst & 0x7F;
    return track_inst();
}
static int row_vel(int p, int row)
{
    for (int r = row; r >= 0; r--) if (prj.phrases[p].s[r].vel != F8_NONE) return prj.phrases[p].s[r].vel & 0x7F;
    return F8_VEL_DEFAULT;
}
/* a note changed by K1 / K2 (or the pad's EDIT + arrows, or SEL placing one), the song stopped: the row heard at
 * once, exactly as SEL plays it (player_play_row) -- its velocity, its instrument, its commands, a step long, on
 * the track's voice (its mixer volume and mute). (It was a preview of its own: the keys' velocity, no commands,
 * held till a moment after the last turn -- so K1 and SEL sounded the same row two ways.) While the song plays,
 * silent: the change is heard when the row comes round, not on top of the song */
static void knob_preview(int p, int row, int note)
{
    if (pv.mode != PM_STOP || note >= F8_NOTE_OFF) return;
    int i = row_inst(p, row);
    if (prj.insts[i].type == IT_NONE) return;
    player_play_row(cur_track, p, row, i, row_vel(p, row));
}
/* SEL (or the pad's EDIT) pressed in the phrase, any column, filled or not, the song stopped -- at the press, never
 * the release (the user's, 2026-12-23): the cursor's row played in place -- its note, velocity, instrument and commands, for a step -- on the track */
static void row_play(void)
{
    int p = cur_phrase();
    if (p == F8_NONE || pv.mode != PM_STOP) return;
    player_play_row(cur_track, p, ph_row, row_inst(p, ph_row), row_vel(p, ph_row));
}
static void edit_value(int delta, int coarse)
{
    int type = prj.insts[cmd_inst()].type;
    switch (view) {
    case V_SONG: {
        uint8_t *c = &prj.song[song_row][cur_track];
        if (*c == F8_NONE) {           /* the last chain; a new one if another track plays it */
            int n = last_chain;
            if (model_chain_on_other_track(n, cur_track) && (n = model_free_chain()) < 0) { say("NO FREE CHAIN"); return; }
            *c = (uint8_t)n;
        }
        else *c = (uint8_t)clampi(*c + delta * (coarse ? 16 : 1), 0, F8_CHAINS - 1);
        last_chain = *c;
        changed();
        break; }
    case V_CHAIN: {
        int c = cur_chain();
        if (c == F8_NONE) return;
        if (chain_col == 0) {
            uint8_t *p = &prj.chains[c].phrase[chain_row];
            if (*p == F8_NONE) {       /* the last phrase; a new one if another track plays it */
                int n = last_phrase;
                if (model_phrase_on_other_track(n, cur_track) && (n = model_free_phrase()) < 0) { say("NO FREE PHRASE"); return; }
                *p = (uint8_t)n;
            }
            else *p = (uint8_t)clampi(*p + delta * (coarse ? 16 : 1), 0, F8_PHRASES - 1);
            last_phrase = *p;
        } else
            prj.chains[c].tsp[chain_row] = (int8_t)clampi(prj.chains[c].tsp[chain_row] + delta * (coarse ? 12 : 1), -128, 127);
        changed();
        break; }
    case V_PHRASE: {
        int p = cur_phrase();
        if (p == F8_NONE) return;
        f8_step_t *s = &prj.phrases[p].s[ph_row];
        switch (ph_col) {
        case 0:
            if (s->note >= F8_NOTE_OFF) s->note = (uint8_t)last_note;
            else s->note = (uint8_t)clampi(s->note + delta * (coarse ? 12 : 1), 0, 127);
            last_note = s->note;
            knob_preview(p, ph_row, s->note);
            break;
        case 1:
            if (s->vel == F8_NONE) s->vel = (uint8_t)last_vel;
            else s->vel = (uint8_t)clampi(s->vel + delta * (coarse ? 16 : 1), 0, 127);
            last_vel = s->vel;
            knob_preview(p, ph_row, s->note);   /* (the row at its new velocity) */
            break;
        case 2:
            if (s->inst == F8_NONE) s->inst = (uint8_t)last_inst;
            else s->inst = (uint8_t)clampi(s->inst + delta * (coarse ? 16 : 1), 0, F8_INSTS - 1);
            last_inst = s->inst; inst_picked = 1;
            knob_preview(p, ph_row, s->note);   /* (the row on its new instrument: a kit's hits picked by ear) */
            break;
        default:
            edit_fx(&s->fx[(ph_col - 3) / 2], !((ph_col - 3) & 1), delta * (coarse ? 16 : 1), type);
            return;
        }
        changed();
        break; }
    case V_TABLE: {
        f8_tstep_t *s = &prj.tables[cur_table()].s[tb_row];
        if (tb_col == 0) s->n = (uint8_t)clampi((int8_t)s->n + delta * (coarse ? 12 : 1), -128, 127);
        else if (tb_col == 1) {
            if (s->vel == F8_NONE) s->vel = 0xFF - 1;
            s->vel = (uint8_t)clampi(s->vel + delta * (coarse ? 16 : 1), 0, 254);
        } else { edit_fx(&s->fx[(tb_col - 2) / 2], !((tb_col - 2) & 1), delta * (coarse ? 16 : 1), type); return; }
        changed();
        break; }
    case V_MAPS: map_edit(delta, coarse); break;
    case V_CHORDS: {                    /* an offset in scale steps: K1 one, K2 seven (a seven-note scale's octave);
                                         * an unused one starts at 00 */
        int8_t *o = &prj.chords[ch_num][ch_row];
        if (*o == F8_CHORD_OFF) { *o = 0; changed(); break; }
        *o = (int8_t)clampi(*o + delta * (coarse ? 7 : 1), -127, 127);
        changed();
        break; }
    case V_GROOVE: {                    /* the M8's: a row and the one after it move together, opposite ways, so
                                         * the pair keeps its length -- 06 06 to 07 05 is the swing. The last row
                                         * (the next one "--") moves alone; an empty row takes the one above's */
        f8_groove_t *g = &prj.grooves[gr_num];
        uint8_t *a = &g->t[gr_row];
        if (*a == F8_NONE) { *a = gr_row > 0 && g->t[gr_row - 1] != F8_NONE ? g->t[gr_row - 1] : 6; changed(); break; }
        int d = delta * (coarse ? 16 : 1);
        uint8_t *b = gr_row + 1 < F8_STEPS && g->t[gr_row + 1] != F8_NONE ? &g->t[gr_row + 1] : 0;
        int na = clampi(*a + d, 0, 0xFE);
        if (b) {                        /* (the pair's sum stays: as far as the partner can give) */
            int sum = *a + *b;
            na = clampi(na, sum > 0xFE ? sum - 0xFE : 0, sum < 0xFE ? sum : 0xFE);
            *b = (uint8_t)(sum - na);
        }
        *a = (uint8_t)na;
        changed();
        break; }
    case V_INST_POOL:                   /* the highlighted instrument's TYPE (K1, K2, EDIT + L/R): an empty slot made
                                         * one, as on INST. (It had no value to edit, so K1 did nothing) */
        inst_retype(&prj.insts[inst_num], delta);
        changed();
        break;
    case V_SETTINGS: {
        build_fields();
        int *fc = field_cursor();
        if (*fc < nfields) {
            field_t *f = &fields[*fc];
            if (settings_trigger(f)) return;   /* (the tools' triggers: K1 and K2 leave them be)
                                                                  *  (SEL acts on them, in insert_value) */
            int d = delta;
            if (coarse) d *= f->kind == FK_HEX ? 16 : 1;
            settings_edit(f, d);
        }
        break; }
    case V_THEME: {
        build_fields();
        int *fc = field_cursor();
        if (*fc < nfields) theme_edit(&fields[*fc], coarse && fields[*fc].kind == FK_HEX ? delta * 16 : delta);
        break; }
    default: {
        build_fields();
        int *fc = field_cursor();
        if (*fc < nfields) {
            field_t *f = &fields[*fc];
            if (f->p == &new_go || f->p == &kit_go) return;   /* (NEW and KIT are triggers, not values: K1 and K2
                                                               * leave them be) */
            int d = delta;
            if (coarse) d *= f->kind == FK_HEX || f->kind == FK_SHEX ? 16 : f->kind == FK_U16 || f->kind == FK_CDB ? 10
                        : f->kind == FK_HZ ? 8 : f->kind == FK_CENTS ? 100 : 1;
            field_edit(f, d);
        }
    }
    }
}

static void clear_value(void)
{
    switch (view) {
    case V_SONG: prj.song[song_row][cur_track] = F8_NONE; changed(); break;
    case V_CHAIN: { int c = cur_chain(); if (c == F8_NONE) return;
        if (chain_col == 0) prj.chains[c].phrase[chain_row] = F8_NONE; else prj.chains[c].tsp[chain_row] = 0;
        changed(); break; }
    case V_PHRASE: { int p = cur_phrase(); if (p == F8_NONE) return;
        f8_step_t *s = &prj.phrases[p].s[ph_row];
        if (ph_col == 0) s->note = s->note == F8_NONE ? F8_NOTE_OFF : F8_NONE;
        else if (ph_col == 1) s->vel = F8_NONE;
        else if (ph_col == 2) s->inst = F8_NONE;
        else { f8_fx_t *f = &s->fx[(ph_col - 3) / 2]; f->cmd = FX_NONE; f->val = 0; }
        changed(); break; }
    case V_GROOVE: prj.grooves[gr_num].t[gr_row] = F8_NONE; changed(); break;   /* ("--": the groove ends there) */
    case V_CHORDS: prj.chords[ch_num][ch_row] = F8_CHORD_OFF; changed(); break;   /* ("---": unused) */
    case V_MAPS: if (map_delete(maps_row)) { changed(); say("MAPPING DELETED"); } break;
    case V_TABLE: { f8_tstep_t *s = &prj.tables[cur_table()].s[tb_row];
        if (tb_col == 0) s->n = 0; else if (tb_col == 1) s->vel = F8_NONE;
        else { f8_fx_t *f = &s->fx[(tb_col - 2) / 2]; f->cmd = FX_NONE; f->val = 0; }
        changed(); break; }
    case V_SETTINGS: {
        build_fields();
        int *fc = field_cursor();
        if (*fc < nfields) {
            field_t *f = &fields[*fc];
            if (settings_trigger(f)) return;   /* (the tools' triggers: REC leaves them be) */
            *f->p = (uint8_t)f->def;
            settings_apply(f);
        }
        break; }
    default: {
        build_fields();
        int *fc = field_cursor();
        if (*fc < nfields) {
            field_t *f = &fields[*fc];
            if (f->kind == FK_NAME) memset(f->p, '-', F8_NAME - 1);
            else if (f->kind == FK_U16 || f->kind == FK_HZ) *(uint16_t *)f->p = (uint16_t)f->def;
            else if (f->kind == FK_CDB) *(int16_t *)f->p = (int16_t)f->def;
            else if (f->kind == FK_CENTS) *(int16_t *)f->p = (int16_t)f->def;
            else if (f->kind != FK_TYPE) *f->p = (uint8_t)f->def;
            changed();
        }
    }
    }
}

static void insert_new(void);
/* MAKE KIT (INSTRUMENT_PLAN.md step 10): the first free bank (model_free_bank: all empty, named by no phrase) made a
 * drum kit -- x0 on, one DRUMSYN a model in drum_model_name's order, each named after it, the designed settings;
 * the rest of the bank left free for the user's own. Nothing is overwritten, the instrument it was asked from
 * included. The bank becomes the KEYS block (prj.key_base), so the I column's keys play it at once and stay on it
 * whatever instrument a row names. */
static int make_kit_bank(void) { return model_free_bank(); }   /* (where MAKE KIT would put it; -1: nowhere) */
static void make_kit(void)
{
    int b = model_free_bank();
    if (b < 0) { say("NO FREE BANK FOR A KIT"); return; }
    for (int m = 0; m < DRUM_MODES && m < 16; m++) {
        f8_inst_t *in = &prj.insts[b + m];
        model_inst_default(in, IT_DRUMSYN);
        in->p[DP_MODEL] = (uint8_t)m;
        const char *nm = drum_model_name(m);
        for (int k = 0; nm[k] && k < F8_NAME - 1; k++) in->name[k] = nm[k];
    }
    last_inst = b; inst_picked = 1;
    prj.key_base = (uint8_t)b;          /* (the keys on the kit: the pool's KEYS block, whatever the rows name) */
    changed();
    char s[28];
    strcpy(s, "KIT MADE AT "); strcat(s, hex2(b)); strcat(s, "-");
    strcat(s, hex2(b + (DRUM_MODES < 16 ? DRUM_MODES : 16) - 1));
    say(s);
}
static void insert_value(void)
{
    switch (view) {
    /* (SEL on an empty cell: a new chain or phrase, never one another track plays; SEL SEL: the last one instead) */
    case V_SONG: if (prj.song[song_row][cur_track] == F8_NONE) { prev_chain = last_chain; insert_new(); } break;
    case V_CHAIN: { int c = cur_chain();
        if (c != F8_NONE && chain_col == 0 && prj.chains[c].phrase[chain_row] == F8_NONE) { prev_phrase = last_phrase; insert_new(); }
        break; }
    case V_PHRASE: break;               /* (SEL anywhere on a row plays the row, at its press: row_play. It used to
                                         * fill an empty cell with the last value -- an effect nobody chose. A cell is
                                         * filled with the knobs; SEL SEL still makes a new instrument or table) */
    case V_TABLE: { f8_tstep_t *s = &prj.tables[cur_table()].s[tb_row];
        if ((tb_col == 1 && s->vel == F8_NONE) || (tb_col >= 2 && !s->fx[(tb_col - 2) / 2].cmd)) edit_value(0, 0);
        break; }
    case V_GROOVE: if (prj.grooves[gr_num].t[gr_row] == F8_NONE) edit_value(0, 0); break;
    case V_CHORDS: if (prj.chords[ch_num][ch_row] == F8_CHORD_OFF) edit_value(0, 0); break;
    case V_MIXER: if (mixer_field >= MIX_F_MAIN) go(V_LIMIT); break;   /* (MIX LIM DJF OTT: the LIMITER page) */
    case V_MIDI: {
        build_fields();
        int *fc = field_cursor();
        if (*fc < nfields && fields[*fc].p == &maps_go) { maps_row = maps_top = 0; go(V_MAPS); }
        break; }
    case V_SETTINGS: {
        build_fields();
        int *fc = field_cursor();
        if (*fc >= nfields) return;
        if (fields[*fc].p == &settings.theme) { go(V_THEME); return; }   /* (the THEME row: its page) */
        if (fields[*fc].p == &erase_go) { erase_open = 1; about_open = 0; dirty = 1; return; }
        if (fields[*fc].p == &about_go) { about_open = 1; erase_open = 0; dirty = 1; return; }
        if (fields[*fc].p == &bt_go) {             /* (the other side keeps its half: it has to forget the FM-1 too) */
            if (bts.paired) { plat_bt_forget(); plat_bt(&bts); say("PAIRING FORGOTTEN"); }
            return;
        }
        if (fields[*fc].p == &cpu_pick) {          /* (PROJECT's SEL, moved with the field) */
            if (cpu_pick) ra_start(0);
            else { plat_cpu_t c; plat_cpu(&c, 1); player_cpu_reset(); say("CPU MAX RESET"); }
            return;
        }
        break; }   /* (the values: SEL inserts nothing here) */
    default:
        if (view == V_PROJECT) {
            build_fields();
            int *fc = field_cursor();
            if (*fc >= nfields) return;
            if (fields[*fc].p == &new_go) { model_new(); snd_bank_bench(0); player_snap_clear(); undo_clear(); unsaved = 0; say("NEW SONG CREATED"); return; }
            if (fields[*fc].p == &prj.scale) { go(V_SCALE); return; }   /* (the SCALE field: the scale page) */
            if (fields[*fc].p == &chords_go) { ch_back = V_PROJECT; go(V_CHORDS); return; }   /* (the bank's page) */
        }
        if (view == V_INST && prj.insts[cur_inst()].type == IT_HYPERSYN) {   /* CHORD: the CHORDS page, at it */
            build_fields();
            int *fc = field_cursor();
            if (*fc < nfields && fields[*fc].p == &prj.insts[cur_inst()].p[HP_CHORD]) {
                ch_num = prj.insts[cur_inst()].p[HP_CHORD] % F8_CHORDS;
                ch_back = V_INST;
                go(V_CHORDS);
                return;
            }
        }
        if (view == V_INST || view == V_PROJECT) {
            build_fields();
            int *fc = field_cursor();
            if (*fc < nfields && fields[*fc].p == &kit_go) { make_kit(); return; }
            if (*fc < nfields && fields[*fc].kind == FK_NAME) { name_pos = (name_pos + 1) % (F8_NAME - 1); dirty = 1; }
        }
    }
}

/* M8: FX Command Help/Chooser - accessed via OPTION key */static void insert_new(void)
{
    switch (view) {
    case V_SONG: { int c = model_free_chain(); if (c < 0) { say("NO FREE CHAIN"); return; }
        prj.song[song_row][cur_track] = (uint8_t)c; last_chain = c; changed(); break; }
    case V_CHAIN: { int c = cur_chain(); if (c == F8_NONE) return;
        int p = model_free_phrase(); if (p < 0) { say("NO FREE PHRASE"); return; }
        prj.chains[c].phrase[chain_row] = (uint8_t)p; last_phrase = p; changed(); break; }
    case V_PHRASE: { int p = cur_phrase(); if (p == F8_NONE) return;
        if (ph_col == 2) {
            int i = model_free_inst(); if (i < 0) { say("NO FREE INSTRUMENT"); return; }
            model_inst_default(&prj.insts[i], IT_WAVSYNTH);
            prj.phrases[p].s[ph_row].inst = (uint8_t)i; last_inst = i; inst_picked = 1; changed();
            say("NEW INSTRUMENT");
        } else if (ph_col >= 3 && (ph_col - 3) % 2 == 1 && prj.phrases[p].s[ph_row].fx[(ph_col - 3) / 2].cmd == FX_TBL) {
            int t = model_free_table(); if (t < 0) { say("NO FREE TABLE"); return; }
            prj.phrases[p].s[ph_row].fx[(ph_col - 3) / 2].val = (uint8_t)t; changed();
        }                               /* (SEL SEL elsewhere: the row again, at the press) */
        break; }
    }
}

/* ---- held: SEL clones, REC clears or deletes (both at their release, so SEL's and REC's combinations stay) ----
 *   SEL held   CHAIN: the row's phrase copied to a new number; SONG: the cell's chain copied (the M8's clone: the
 *              same phrases; again within 600 ms, the deep clone: its phrases copied too)
 *   REC held   PHRASE / TABLE: emptied; CHAIN: the row's phrase deleted (emptied and out: its number free again;
 *              only out of the row if another plays it); SONG: the cell's chain deleted, with its phrases no other
 *              chain plays (only out of the cell if another cell plays it). The pad's SHIFT + SEL: as REC held. */
static const char *hx(int v) { return hex2(v); }
static int clone_new = -1, clone_orig, clone_cell;   /* the last chain clone: its number, the chain it copied, the cell */
static uint32_t clone_t;                             /* and when (a second within 600 ms is the deep clone) */
static int clone_again(void)             /* SONG: the cell holds the clone just made, within 600 ms */
{
    return view == V_SONG && clone_new >= 0 && prj.song[song_row][cur_track] == clone_new &&
           (song_row << 4 | cur_track) == clone_cell && plat_ms() - clone_t <= 600;
}
static void sel_held_act(void)
{
    char msg[32];
    switch (view) {
    case V_CHAIN: {
        /* the M8's "selected phrase" is the row's, from any column of it (the old TSP-column dead-end is gone) */
        int c = cur_chain(); if (c == F8_NONE) { say("NO CHAIN TO CLONE"); return; }
        int p = prj.chains[c].phrase[chain_row]; if (p == F8_NONE) { say("NO PHRASE TO COPY"); return; }
        int q = model_clone_phrase(p); if (q < 0) { say("NO FREE PHRASE"); return; }
        prj.chains[c].phrase[chain_row] = (uint8_t)q; last_phrase = q; changed();
        strcpy(msg, "PHRASE "); strcat(msg, hx(p)); strcat(msg, " COPIED: "); strcat(msg, hx(q)); say(msg);
        return; }
    case V_SONG: {
        int c = prj.song[song_row][cur_track]; if (c == F8_NONE) { say("NO CHAIN TO COPY"); return; }
        uint32_t now = plat_ms();
        int cell = song_row << 4 | cur_track;
        if (c == clone_new && cell == clone_cell && now - clone_t <= 600) {
            /* the M8's double tap: the clone just made becomes the deep clone -- the first one taken back, the
             * chain it copied copied again with its phrases */
            int o = clone_orig;
            prj.song[song_row][cur_track] = (uint8_t)o; model_chain_clear(c);
            int n = model_clone_chain_deep(o);
            if (n < 0) {
                n = model_clone_chain(o);                         /* (not enough phrases free: the plain one stays) */
                prj.song[song_row][cur_track] = (uint8_t)n; clone_new = n; changed();
                say("NOT ENOUGH FREE PHRASES: CHAIN ONLY"); return;
            }
            prj.song[song_row][cur_track] = (uint8_t)n; last_chain = n; clone_new = -1; changed();
            strcpy(msg, "CHAIN "); strcat(msg, hx(o)); strcat(msg, " DEEP COPIED: "); strcat(msg, hx(n)); say(msg);
            return;
        }
        int n = model_clone_chain(c); if (n < 0) { say("NO FREE CHAIN"); return; }
        prj.song[song_row][cur_track] = (uint8_t)n; last_chain = n; changed();
        clone_new = n; clone_orig = c; clone_cell = cell; clone_t = now;
        strcpy(msg, "CHAIN "); strcat(msg, hx(c)); strcat(msg, " COPIED: "); strcat(msg, hx(n)); say(msg);
        return; }
    }
    say("SEL HELD: COPIES IN SONG AND CHAIN");
}
static void rec_held_act(void)
{
    switch (view) {
    case V_PHRASE: { int p = cur_phrase(); if (p == F8_NONE) return; model_phrase_clear(p); changed(); say("PHRASE CLEARED"); return; }
    case V_TABLE: model_table_clear(cur_table()); changed(); say("TABLE CLEARED"); return;
    case V_GROOVE: {                    /* back to straight: 06 06 */
        f8_groove_t *g = &prj.grooves[gr_num];
        memset(g->t, F8_NONE, sizeof g->t); g->t[0] = g->t[1] = 6;
        changed(); say("GROOVE: STRAIGHT 06 06"); return; }
    case V_CHORDS: model_chord_at(ch_num); changed(); say("CHORD: THE FACTORY'S"); return;
    case V_CHAIN: {
        int c = cur_chain(); if (c == F8_NONE || prj.chains[c].phrase[chain_row] == F8_NONE) return;
        say(model_delete_phrase_at(c, chain_row) ? "PHRASE DELETED: NUMBER FREE" : "OUT OF THE ROW (USED ELSEWHERE)");
        changed(); return; }
    case V_SONG:
        if (prj.song[song_row][cur_track] == F8_NONE) return;
        say(model_delete_chain_at(song_row, cur_track) ? "CHAIN DELETED: NUMBERS FREE" : "OUT OF THE CELL (USED ELSEWHERE)");
        changed(); return;
    }
    clear_value();                      /* (elsewhere: as REC) */
}

/* ---- selection mode, copy, cut, paste (the grids: above) ---- */
static uint8_t *grid_cell(int r, int c)     /* the byte at row r, column c of the view shown, or 0 (no chain/phrase) */
{
    switch (view) {
    case V_SONG: return &prj.song[r][c];
    case V_CHAIN: { int ch = cur_chain(); if (ch == F8_NONE) return 0;
        return c == 0 ? &prj.chains[ch].phrase[r] : (uint8_t *)&prj.chains[ch].tsp[r]; }
    case V_PHRASE: { int p = cur_phrase(); if (p == F8_NONE) return 0;
        f8_step_t *s = &prj.phrases[p].s[r];
        if (c < 3) return c == 0 ? &s->note : c == 1 ? &s->vel : &s->inst;
        return (c - 3) & 1 ? &s->fx[(c - 3) / 2].val : &s->fx[(c - 3) / 2].cmd; }
    case V_TABLE: { f8_tstep_t *s = &prj.tables[cur_table()].s[r];
        if (c < 2) return c == 0 ? &s->n : &s->vel;
        return (c - 2) & 1 ? &s->fx[(c - 2) / 2].val : &s->fx[(c - 2) / 2].cmd; }
    }
    return 0;
}
/* what a column holds (a paste lands at the cursor's column only if every column it covers holds the same kind:
 * never a note into a velocity); 3 an FX command, 4 its value */
static int grid_kind(int c)
{
    if (view == V_PHRASE) return c < 3 ? c : 3 + ((c - 3) & 1);
    if (view == V_TABLE) return c < 2 ? 10 + c : 3 + ((c - 2) & 1);
    return view == V_CHAIN ? c : 0;
}
static void grid_clear(int r, int c)        /* a cell emptied, as the view's own empty cell; a command takes its value */
{
    uint8_t *b = grid_cell(r, c);
    if (!b) return;
    int k = grid_kind(c);
    *b = view == V_CHAIN && c == 1 ? 0 : (k == 3 || k == 4 || (view == V_TABLE && c == 0)) ? 0 : F8_NONE;
    if (k == 3) { uint8_t *v = grid_cell(r, c + 1); if (v) *v = 0; }
}
static uint8_t clip[F8_SONG_ROWS * 9];     /* the copy buffer: rows of up to 9 columns */
static int clip_rows, clip_cols, clip_c0, clip_view = -1;
/* a command and its value are one FX cell to the M8: a selection or a cursor that ends on a command's column
 * takes the value's with it (else a paste put the command in over the destination's old value, and a cut kept
 * the command but cleared the value too) */
static void fx_pair(int *c1)
{
    if (grid_kind(*c1) == 3 && *c1 + 1 < grid_cols()) (*c1)++;
}
static void clip_take(int r0, int r1, int c0, int c1)
{
    clip_rows = r1 - r0 + 1; clip_cols = c1 - c0 + 1; clip_c0 = c0; clip_view = view;
    for (int r = 0; r < clip_rows; r++)
        for (int c = 0; c < clip_cols; c++) {
            const uint8_t *b = grid_cell(r0 + r, c0 + c);
            clip[r * 9 + c] = b ? *b : F8_NONE;
        }
}
static void sel_say(const char *what, int rows)
{
    char s[28];
    strcpy(s, what); strcat(s, " "); strcat(s, dec(rows)); strcat(s, rows == 1 ? " ROW" : " ROWS");
    say(s);
}
/* SHIFT + OPTION: selection mode, from the cursor; again: every row of the selected columns, then everything */
static void sel_start(void)
{
    if (!grid_view(view)) return;
    if (!sel_mode) { sel_mode = 1; sel_wide = 0; sel_r0 = grid_row(); sel_c0 = grid_col(); say("SELECT: MOVE TO WIDEN"); }
    else if (sel_wide < 2) { sel_wide++; say(sel_wide == 1 ? "SELECT: WHOLE COLUMNS" : "SELECT: ALL"); }
    dirty = 1;
}
static int sel_wrapped(void)                /* a wrapped selection copies and cuts nothing (no block of rows) */
{
    sel_wrap_check();
    if (sel_bt < 0) return 0;
    say("WRAPPED: MOVE IT OFF THE EDGE");
    return 1;
}
static void sel_copy(void)                  /* OPTION in selection mode: copied, the mode left */
{
    int r0, r1, c0, c1;
    if (sel_wrapped()) return;
    sel_box(&r0, &r1, &c0, &c1);
    fx_pair(&c1);
    clip_take(r0, r1, c0, c1);
    sel_mode = 0;
    sel_say("COPIED", clip_rows);
}
/* EDIT + OPTION: in selection mode the selection cut (copied, then emptied) and the mode left; else the cursor's
 * value cut -- copied, then cleared as REC clears it (an empty note: a note-off, as the M8's) -- and elsewhere than
 * the grids, as REC (a field to its default) */
static void grid_cut(void)
{
    if (!grid_view(view)) { clear_value(); return; }
    if (sel_mode) {
        int r0, r1, c0, c1;
        if (sel_wrapped()) return;
        sel_box(&r0, &r1, &c0, &c1);
        fx_pair(&c1);
        clip_take(r0, r1, c0, c1);
        for (int r = r0; r <= r1; r++) for (int c = c0; c <= c1; c++) grid_clear(r, c);
        sel_mode = 0;
        changed();
        sel_say("CUT", clip_rows);
        return;
    }
    int c1 = grid_col();
    fx_pair(&c1);                               /* (a command: its value with it) */
    clip_take(grid_row(), grid_row(), grid_col(), c1);
    clear_value();
}
/* SHIFT + EDIT: the copy buffer at the cursor's row; at the cursor's column if every column lines up with its kind,
 * else in the columns it came from. Rows past the grid's end are left out. Only into the kind of view it came
 * from. */
static void grid_paste(void)
{
    if (!grid_view(view)) return;
    if (clip_view != view) { say(clip_view < 0 ? "NOTHING COPIED" : "COPIED IN ANOTHER VIEW"); return; }
    sel_mode = 0;
    int c0 = grid_col();
    for (int c = 0; c < clip_cols; c++)
        if (c0 + c >= grid_cols() || grid_kind(c0 + c) != grid_kind(clip_c0 + c)) { c0 = clip_c0; break; }
    int r0 = grid_row(), n = 0;
    for (int r = 0; r < clip_rows && r0 + r < grid_rows(); r++, n++)
        for (int c = 0; c < clip_cols; c++) {
            uint8_t *b = grid_cell(r0 + r, c0 + c);
            if (b) *b = clip[r * 9 + c];
        }
    changed();
    sel_say("PASTED", n);
}

/* PHRASE, selection mode: the selected rows moved a row up (d -1) or down (+1) -- EDIT + UP / DOWN, or K1. The
 * block moves and the row it moves onto goes round to its other side (nothing is lost); past the phrase's top or
 * bottom it wraps to the other end, the selection with it. Every row selected: the selected columns rotate in
 * place -- row 0 goes to 15 (up) or 15 to 0 (down), each column on its own, every column when all are selected.
 * (It used to record the phrase's rot, a start row for the player, and move nothing: the user's "it says ROT but
 * nothing happens", 2026-12-13. A saved rot still plays; this no longer writes one.) Only the selected columns
 * move (a command and its value together). */
static void sel_shift(int d)
{
    int p = cur_phrase();
    if (!sel_mode || view != V_PHRASE || p == F8_NONE) return;
    int r0, r1, c0, c1;
    sel_box(&r0, &r1, &c0, &c1);
    int t = sel_bt >= 0 ? sel_bt : r0, k = sel_bt >= 0 ? sel_bk : r1 - r0 + 1;
    int anchor_top = sel_bt >= 0 ? 0 : sel_r0 <= ph_row;
    if (c0 >= 3 && ((c0 - 3) & 1)) c0--;             /* (a value's command with it, and a command's value) */
    if (c1 >= 3 && !((c1 - 3) & 1)) c1++;
    if (c1 > 8) c1 = 8;
    if (k >= 16) {                            /* every row: the columns rotate, the selection stays whole */
        for (int c = c0; c <= c1; c++) {
            uint8_t v[16];
            for (int i = 0; i < 16; i++) v[i] = *grid_cell(i, c);
            for (int i = 0; i < 16; i++) *grid_cell(i, c) = v[(i - d + 16) & 15];
        }
        changed();
        say(d < 0 ? "ROTATED UP" : "ROTATED DOWN");
        return;
    }
    int start = d < 0 ? (t - 1) & 15 : t, len = k + 1;
    for (int c = c0; c <= c1; c++) {
        uint8_t v[16];
        for (int i = 0; i < len; i++) v[i] = *grid_cell((start + i) & 15, c);
        for (int i = 0; i < len; i++) *grid_cell((start + i) & 15, c) = d < 0 ? v[(i + 1) % len] : v[(i + len - 1) % len];
    }
    changed();
    t = (t + d) & 15;
    if (t + k <= 16) {                  /* a plain block: anchor and cursor at its ends, as they were */
        sel_bt = -1;
        if (anchor_top) { sel_r0 = t; ph_row = t + k - 1; } else { ph_row = t; sel_r0 = t + k - 1; }
    } else { sel_bt = t; sel_bk = k; ph_row = sel_brow = (t + k - 1) & 15; }   /* (across the edge: wrapped) */
    say(d < 0 ? "ROWS UP" : "ROWS DOWN");
}

/* ---- navigation ---- */
static void move_row(int d)
{
    switch (view) {
    case V_SONG: song_row = clampi(song_row + d, 0, F8_SONG_ROWS - 1);
        if (song_row < song_scroll) song_scroll = song_row;
        if (song_row >= song_scroll + 16) song_scroll = song_row - 15;
        break;
    case V_CHAIN: chain_row = clampi(chain_row + d, 0, 15); break;
    case V_PHRASE: ph_row = clampi(ph_row + d, 0, 15); break;
    case V_TABLE: tb_row = clampi(tb_row + d, 0, 15); break;
    case V_GROOVE: gr_row = clampi(gr_row + d, 0, F8_STEPS - 1); break;
    case V_CHORDS: ch_row = clampi(ch_row + d, 0, F8_CHORD_N - 1); break;
    case V_MAPS: maps_row = clampi(maps_row + d, 0, prj.n_maps ? prj.n_maps - 1 : 0); break;
    case V_MIXER: mixer_move(d, 0); break;
    case V_INST_POOL: inst_num = clampi(inst_num + d, 0, F8_INSTS - 1); break;   /* (the page follows: draw) */
    default: {
        build_fields();
        int *fc = field_cursor();
        if (!nfields) return;
        int t = field_step(*fc, d);
        if (t >= 0) *fc = t;
    }
    }
    dirty = 1;
}
static void move_col(int d)
{
    switch (view) {
    case V_SONG: cur_track = clampi(cur_track + d, 0, F8_TRACKS - 1); break;
    case V_CHAIN: chain_col = clampi(chain_col + d, 0, 1); break;
    case V_PHRASE: ph_col = clampi(ph_col + d, 0, 8); break;
    case V_TABLE: tb_col = clampi(tb_col + d, 0, 7); break;
    case V_MIXER: mixer_move(d, 1); break;
    case V_MAPS: maps_col = clampi(maps_col + d, 0, 2); break;   /* (CC, MIN, MAX) */
    case V_INST_POOL: inst_num = clampi(inst_num + d * POOL_ROWS, 0, F8_INSTS - 1); break;   /* (a page: a bank) */
    default: {
        build_fields();
        int *fc = field_cursor();
        if (!nfields) return;
        field_t *c = &fields[*fc];
        if (c->kind == FK_NAME) { name_pos = clampi(name_pos + d, 0, F8_NAME - 2); break; }
        int best = -1, bd = 1000;       /* the next field left or right on the same row (none: stay) */
        for (int i = 0; i < nfields; i++) {
            field_t *f = &fields[i];
            int dc = (f->col - c->col) * d;
            if (f->row != c->row || dc <= 0) continue;
            if (dc < bd) { bd = dc; best = i; }
        }
        if (best >= 0) *fc = best;
    }
    }
    dirty = 1;
}
static void move_item(int d)
{
    switch (view) {
    case V_SONG: cur_track = clampi(cur_track + d, 0, 7); break;
    case V_CHAIN: {                     /* the previous / next chain of the track in the song */
        int r = song_row;
        do r += d; while (r >= 0 && r < F8_SONG_ROWS && prj.song[r][cur_track] == F8_NONE);
        if (r >= 0 && r < F8_SONG_ROWS) { song_row = r; if (song_row < song_scroll) song_scroll = song_row; if (song_row >= song_scroll + 16) song_scroll = song_row - 15; }
        break; }
    case V_PHRASE: chain_row = clampi(chain_row + d, 0, 15); break;
    case V_TABLE: tb_num = clampi((tb_num < 0 ? cur_inst() : tb_num) + d, 0, 255); break;
    case V_GROOVE: gr_num = clampi(gr_num + d, 0, F8_GROOVES - 1); break;
    case V_CHORDS: ch_num = clampi(ch_num + d, 0, F8_CHORDS - 1); break;
    /* (INST. and MODS: none. K3 stepped the instrument here once; it is the INST field's now -- a normal
     * parameter under K1-K4 -- and PRESETS is the track, re-deriving the one shown) */
    }
    dirty = 1;
}

static void keys_to_pad(void);
static void go(int v)
{
    if (v == view) return;
    int from = view;
    /* out of PHRASE (but to its GROOVE): the keys back to the M8's pad -- notes and chords are for writing a phrase;
     * elsewhere the keys move about (the user's ask, 2026-12-01: ARP to CHAIN with the keys as notes kept them so) */
    if (from == V_PHRASE && v != V_GROOVE) keys_to_pad();
    /* (before the view changes: cur_table() and cur_inst() read it) */
    int from_tb = from == V_TABLE && tb_num >= 0 && tb_num < F8_INSTS ? tb_num : -1;
    view = v;
    nav_note(v);
    if (v == V_CHAIN || v == V_PHRASE) {   /* another chain or phrase than the last shown: from its top */
        static int shown_chain = -1, shown_phrase = -1;
        if (cur_chain() != shown_chain) { chain_row = 0; chain_col = 0; shown_chain = cur_chain(); }
        if (v == V_PHRASE && cur_phrase() != shown_phrase) { ph_row = 0; ph_col = 0; shown_phrase = cur_phrase(); }
    }
    /* Into INST., MODS or the pool from elsewhere: the instrument is chosen here, once -- from TABLE its own
     * instrument's (00-7F), else the phrase cursor's. Between the three it stays: the pool's pick and the INST
     * field's steps are not undone by moving to MODS and back. */
    if (inst_page(v) && !inst_page(from)) {
        inst_num = from_tb >= 0 ? from_tb : inst_at_cursor();
        /* A phrase that names no instrument yet: the one shown is the one its notes will take (a free one, given
         * a type here), so it becomes the default. Only then: merely looking at an instrument the phrase already
         * names does not change what the next empty I cell gets (the M8: the last value edited). */
        int p = cur_phrase(), named = 0;
        if (p != F8_NONE) for (int r = 0; r < F8_STEPS; r++) if (prj.phrases[p].s[r].inst != F8_NONE) named = 1;
        if (from_tb < 0 && !named && !inst_picked) last_inst = inst_num;   /* (a pick stands: it is what was shown) */
        if (inst_num != inst_shown) { inst_field = 0; mods_field = 0; inst_shown = inst_num; }   /* another one: from TYPE */
    }
    if (v == V_TABLE) tb_num = inst_page(from) ? inst_num : -1;   /* (from an instrument page: that one's table) */
    if (v == V_CHORDS) ch_row = 0;      /* (the chord shown stays: the last one looked at) */
    if (v == V_GROOVE) {                /* the groove the cursor's track plays (00 until a GRV names another) */
        gr_num = pv.groove[cur_track] < F8_GROOVES ? pv.groove[cur_track] : 0;
        gr_row = 0;
    }
    /* The field cursor is the page type's (one each for the PROJECT, MIDI, FX, SETTINGS, INST., MODS and MIXER
     * pages; the rest share none): from a page of another type, the new one starts at its top -- an index left
     * there on a visit would land on the wrong row, or past the end. Between pages of one type it stays. */
    if (field_cursor_of(v) != field_cursor_of(from)) {
        *field_cursor_of(v) = 0;
        if (v == V_MIXER) mixer_col = 0;
    }
    /* the FX help belongs to the cell it was opened on: leaving the view dismisses it, rather than letting it
     * sit over the new one and insert into a phrase that is no longer shown */
    fx_help = 0;
    sel_mode = 0;                       /* (a selection is the view's: leaving it ends it, nothing copied) */
    dirty = 1;
}
/* The instrument edited on INST., MODS and the pool, d at a time, held at 00 and 7F (the pad's OPTION + LEFT /
 * RIGHT there, the M8's; and PRESETS re-deriving it when the track moves). Nothing in a phrase changes. The
 * field cursor stays where it is (draw_fields keeps it on the page); an empty slot is said, since it shows only
 * TYPE until K1 picks one. */
static void inst_empty_say(int n)
{
    char s[20];
    strcpy(s, "INST "); strcat(s, hex2(n)); strcat(s, " - EMPTY");
    say(s);
}
static void inst_step(int d)
{
    int n = clampi(inst_num + d, 0, F8_INSTS - 1);
    if (n == inst_num) return;
    inst_num = inst_shown = n;
    if (prj.insts[n].type == IT_NONE) inst_empty_say(n);
    dirty = 1;
}

/* PRESETS (the M8's track knob): the cursor's track, a track a step -- a fast turn's steps all count, as
 * SELECT's do. It is the track on every page a track means something on; on the global parameter pages (the
 * project's, MIDI's, the effects', the EQ's, the system's, the limiter's, the mappings', the chords') a track
 * means nothing there, and it does nothing. On the instrument pages it re-derives the instrument shown: that
 * track's, at the cursor's phrase and row (the chain the song gives the new track, the phrase its chain row
 * names). On GROOVE the groove shown follows the track, as entering the page does. */
static void presets_track(int steps)
{
    switch (view) {
    case V_PROJECT: case V_MIDI: case V_FX: case V_EQ: case V_SETTINGS: case V_LIMIT: case V_MAPS: case V_CHORDS: case V_THEME:
        return;
    }
    for (int i = 0; i < (steps < 0 ? -steps : steps); i++) {
        cur_track = clampi(cur_track + (steps > 0 ? 1 : -1), 0, F8_TRACKS - 1);
        if (view == V_GROOVE) gr_num = pv.groove[cur_track] < F8_GROOVES ? pv.groove[cur_track] : 0;
        if (inst_page(view)) inst_step(inst_at_cursor() - inst_num);
    }
    dirty = 1;
}

/* ---- playing ---- */
static void play_tap(int continue_song)
{
    if (continue_song) {                /* SEL + PLAY (the pad's SHIFT or EDIT + PLAY), from any view: the song from
                                         * the song cursor's row -- stopped, at once; playing, queued to take over
                                         * when the phrase playing ends, in time (the M8's Live Mode; the row
                                         * flashes in SONG till then). (For a while it played what the view shows,
                                         * as PLAY does: that left no way to the song from a phrase) */
        play_from = view;               /* (where the play comes from: the phrase page's follow keys on it) */
        if (pv.mode == PM_STOP) {
            char t[24];
            strcpy(t, "SONG FROM ROW "); strcat(t, hex2(song_row));
            player_play_song(song_row); say(t);
            return;
        }
        char t[28];
        strcpy(t, "SONG QUEUED: ROW "); strcat(t, hex2(song_row));
        player_queue_song(song_row); say(t);
        return;
    }
    if (pv.mode != PM_STOP) { player_stop(); play_from = -1; return; }
    switch (view) {
    case V_CHAIN: { int c = cur_chain(); if (c == F8_NONE) { say("NO CHAIN"); return; } play_from = view; player_play_chain(cur_track, c); break; }
    /* the phrase's own pages: the phrase (the M8's: PLAY plays what the view is in) */
    case V_PHRASE: case V_TABLE: case V_INST: case V_MODS: case V_INST_POOL: case V_GROOVE: case V_CHORDS:
        { int p = cur_phrase(); if (p == F8_NONE) { say("NO PHRASE"); return; } play_from = view; player_play_phrase(cur_track, p); break; }
    /* SONG, and every page under or beside it -- the mixer, the effects, EQ, LIMITER, PROJECT, MIDI, the settings:
     * the song, from the song's cursor row (PLAY in the mixer played a phrase: it hung under PHRASE then) */
    default: play_from = view; player_play_song(song_row);
    }
}

#define KEY_MODE 25                     /* the last black key (F#6 on the screen at OCT 3): notes <-> the pad, lit, always */
#define KEY_REST 26                     /* the last white key (G-6 on the screen at OCT 3): in the phrase view, a rest (the step cleared) */
static int key_note(int n) { return clampi(53 + n + (octave - 3) * 12, 0, 127); }

/* ---- the pad: the M8's buttons on the keys (by position, the screen's names at OCT 3; OCT does not move them).
 * The M8's cluster itself: C-5 left, D-5 down, D#-5 up, E-5 right -- the four of a row, the black key raised
 * between the whites (F-5 a note: one down, not two). Above and right of them OPTION (G-5) and EDIT (A#5), under
 * those SHIFT (G#5) and PLAY (A-5). (HOME is the FM-1's own button, not an M8 key: not on the pad.)
 *   arrows: move (as SELECT / ALGORITHM; held, they repeat)   SHIFT + arrows: the views (the M8's map)
 *   EDIT tap: as SEL (twice: as SEL twice)   EDIT + arrows: the value, left/right 1, up/down 16 (as K1 / K2)
 *   OPTION + up/down: the data's stack (a phrase to its chain, a chain to its song row; and back down)
 *   OPTION + EDIT: a cut   SHIFT + OPTION + EDIT: a clone (or the pair, released, then a quick EDIT)   SHIFT +
 *   OPTION: the selection mode (in it, OPTION
 *   copies)   SHIFT + EDIT: a paste   PLAY: as PLAY; SHIFT + PLAY: the song from here, all tracks from the row
 *   OPTION + SHIFT: mute the cursor's track   OPTION + PLAY: solo it   all three held: clear every mute and the
 *   solo (the M8's, every view; the orders are the M8's -- the reverse of each is a different gesture)
 *   The pad is the pad in every view. It used to be remembered per view -- the menus on, the phrase view off -- so
 *   walking SHIFT + RIGHT into a phrase cost you the arrows, and OCT- + OCT+ pressed in a menu switched the menus'
 *   own pad off: which mode you were in depended on where you had been. One switch now, everywhere -- the last
 *   black key (KEY_MODE, always lit) or OCT- and OCT+ together. With the pad on, the keys that are not the pad
 *   still write notes and still light as notes, so the pad costs eight keys rather than the keyboard; switch it off
 *   to have those eight back as the top of the keyboard. The rest key works in both modes. ---- */
#define ARROW_PAD 32                    /* arrow_key past the keys: the input's own pad's arrow (ARROW_PAD + PAD_x) */
/* The keys' mode, one switch through three (KEY_MODE, or OCT- + OCT+): the M8's pad, plain notes, and KEYS: CHORD
 * -- notes too, but each key a root that plays the chord in force on the cursor's track (keys_chord_of). */
static uint8_t keys_mode = KM_PAD;      /* every view */
static int pad_on(void) { return keys_mode == KM_PAD; }
static int pad_role(int n)              /* the pad key n is in the layout, the pad on or not (the SAVE list's places) */
{
    if (settings.pad_layout == 1) {     /* WIDE: the arrows left (UP on OP3), the four held keys on MONO / POLY */
        switch (n) {
        case 5: return PK_UP;           /* (OP3, between DOWN and RIGHT) */
        case 4: return PK_DOWN;
        case 6: return PK_RIGHT;
        case 2: return PK_LEFT;
        case 20: return PK_OPTION;      /* (MONO, over SHIFT) */
        case 21: return PK_SHIFT;
        case 22: return PK_EDIT;        /* (POLY, over PLAY) */
        case 23: return PK_PLAY;
        }
        return PK_NONE;
    }
    switch (n) {
    case 10: return PK_UP;              /* (D#-5: the black key, raised between the row's whites) */
    case 9: return PK_DOWN;             /* (D-5: the one down) */
    case 11: return PK_RIGHT;           /* (E-5) */
    case 7: return PK_LEFT;             /* (C-5) */
    case 13: return PK_OPTION;          /* (OP6, over SHIFT, as the M8's OPTION over its SHIFT) */
    case 15: return PK_EDIT;            /* (PIT) */
    case 14: return PK_SHIFT;
    case 16: return PK_PLAY;            /* (under EDIT, as the M8's PLAY) */
    }
    return PK_NONE;
}
static uint32_t keys_plain;             /* the keys down (or let go this pass) that are never the pad: plat_input_t.plain */
static int plain_key(int n) { return n >= 0 && n < 27 && (keys_plain >> n & 1); }
static int pad_of(int n) { return pad_on() && !plain_key(n) ? pad_role(n) : PK_NONE; }
static int pad_here(int n) { return pad_of(n) != PK_NONE; }    /* a key the pad owns right now */
/* ---- the I column's keys: a bank's instruments ----
 * Keyboard mode: keys 0-15 are x0-xF, side by side. Pad mode: the drums stay clear of the pad, a dead key each
 * side of it -- six below (keys 0-5, F-4 to A#4; B-4 the gap) and four above (the gap after the pad, then
 * PAD_ABOVE[]) -- so the arrows move the rows and the drums go in, in one view. Ten keys for sixteen: OCT moves them,
 * x0-x9 at OCT 3 and under, x6-xF above. The pitch is not OCT's here: a row keeps its note, an empty one takes the
 * last. -1: not an instrument key now. */
static const int8_t PAD_ABOVE[4] = { 20, 21, 22, 23 };   /* (the four above: one table, if they are a key off) */
static int wide(void) { return settings.pad_layout == 1; }
static int key_window(void) { return pad_on() && !wide() && octave > 3 ? 6 : 0; }
static int key16(int n)
{
    if (!pad_on() || plain_key(n)) return n >= 0 && n < 16 ? n : -1;
    if (wide()) {                       /* WIDE: all sixteen on the keys the pad leaves: 0, 1, 3, then 7-19 */
        if (n == 0 || n == 1) return n;
        if (n == 3) return 2;
        return n >= 7 && n <= 19 ? n - 4 : -1;
    }
    if (n >= 0 && n < 6) return n + key_window();
    for (int k = 0; k < 4; k++) if (n == PAD_ABOVE[k]) return 6 + k + key_window();
    return -1;
}
/* the phrase's I column: the sixteen keys are a bank's instruments (step 9), the bank the high digit of the
 * cursor's cell, or of the last instrument when the cell is empty */
static int keys_inst(void) { return view == V_PHRASE && ph_col == 2 && cur_phrase() != F8_NONE && !fx_help; }
/* the instrument the cursor's row plays: its own cell's, else the one it inherits (row_inst: from the rows above,
 * as the song plays it) -- what the I column's keys light, and whose bank they pick from */
static int key_inst_of_row(void)
{
    int p = cur_phrase(), c = prj.phrases[p].s[ph_row].inst;
    return c != F8_NONE ? c & 0x7F : row_inst(p, ph_row);
}
static int key_bank(void) { return key_inst_of_row() & 0x70; }
/* The KEYS block (the pool's OPTION, and MAKE KIT): the I column's sixteen keys play the sixteen instruments from
 * prj.key_base, whatever the rows name -- so a kit stays on the keys. With none set (F8_NONE) they follow the
 * row's bank, as before; that is what lost a kit: a row naming 02 put the keys on 00-0F, and the kit in 10-1B
 * seemed overwritten by the new 02 (the user's, 2026-12-13). */
static int key_base(void) { return prj.key_base < F8_INSTS ? prj.key_base : key_bank(); }
static int key_slot(int n)              /* the instrument key n plays in the I column, or -1 (no instrument key) */
{
    int d = key16(n);
    if (d < 0) return -1;
    int i = key_base() + d;
    return i < F8_INSTS ? i : -1;
}
int ui_key16(int n) { return key16(n); }
static uint8_t pad_held[PK_COUNT];   /* (by function) */
static uint32_t pad_sel_t;              /* when the pad's SEL went down */
static uint8_t pad_edit_used;           /* EDIT did something with another key: no tap at its release */
static uint8_t pad_option_used;         /* OPTION modified an arrow or EDIT: no FX chooser at its release */
static int arrow_key = -1;              /* the arrow held, and when it acts again */
static uint32_t arrow_next;
/* The pool's pick for the phrase (the M8's SHIFT + LEFT from the pool, here also the EDIT button): the
 * instrument new notes and an empty I cell take from now on, whichever track plays it; then the phrase. */
/* The pool's OPTION: the KEYS block from the highlighted instrument -- the I column's sixteen keys play it and the
 * fifteen after it (x0 the first key), whatever the phrase's rows name; OPTION on the block's first again clears it
 * (the keys follow the row's bank). The pool's K column shows each one's key. */
static void pool_keys(void)
{
    char s[28];
    if (prj.key_base == inst_num) { prj.key_base = F8_NONE; say("KEYS FOLLOW THE ROW"); }
    else {
        prj.key_base = (uint8_t)inst_num;
        int hi = inst_num + 15 < F8_INSTS ? inst_num + 15 : F8_INSTS - 1;
        strcpy(s, "KEYS PLAY "); strcat(s, hex2(inst_num)); strcat(s, "-"); strcat(s, hex2(hi));
        say(s);
    }
    changed();
}
static void pool_use(void)
{
    char s[24];
    last_inst = inst_num; inst_picked = 1;
    strcpy(s, "INST "); strcat(s, hex2(inst_num)); strcat(s, " FOR NEW NOTES");
    go(V_PHRASE);
    say(s);
}
/* The panel's EDIT from SONG or CHAIN: all the way to a phrase, making what is missing on the way. An empty song
 * cell gets a new chain (its first row the one opened); a chain row with no phrase gets a new one; then the
 * phrase view. Never one another track plays (model_free_chain / _phrase, as SEL's). From SONG it is the chain's
 * first row; a chain already there is opened as it is. */
static void edit_to_phrase(void)
{
    if (view == V_SONG) {
        if (prj.song[song_row][cur_track] == F8_NONE) {
            int c = model_free_chain();
            if (c < 0) { say("NO FREE CHAIN"); return; }
            prj.song[song_row][cur_track] = (uint8_t)c; last_chain = c;
            changed();
        }
        chain_row = 0;
    }
    int c = cur_chain();
    if (c != F8_NONE && prj.chains[c].phrase[chain_row] == F8_NONE) {
        int p = model_free_phrase();
        if (p < 0) { say("NO FREE PHRASE"); go(V_CHAIN); return; }
        prj.chains[c].phrase[chain_row] = (uint8_t)p; last_phrase = p;
        changed();
    }
    go(V_PHRASE);
}
static void pad_view(int a)              /* SHIFT + an arrow: the views, as the mini-map draws them */
{
    if (view == V_INST_POOL && (a == PK_LEFT || a == PK_RIGHT)) {   /* (the pool has no place on the map: the
                                                                     * M8's two ways out of it) */
        if (a == PK_LEFT) pool_use(); else go(V_INST);
        return;
    }
    int v = nav_view(view, a == PK_RIGHT ? NAV_R : a == PK_LEFT ? NAV_L : a == PK_UP ? NAV_U : NAV_D);
    if (v >= 0) go(v);
}
static void pad_arrow(int a, int repeat)
{
    if (fx_help) {              /* the FX help popup: the DIRECTION keys move on its grid, and SHIFT + LEFT takes
                                   the highlighted command back to the page the popup covers (checked here, because
                                   this branch owns the keys while the help is up) */
        if (pad_held[PK_SHIFT]) {
            if (a == PK_LEFT && !repeat) fx_help_insert();
            return;
        }
        fx_help_move(a == PK_LEFT ? -1 : a == PK_RIGHT ? 1 : 0, a == PK_UP ? -1 : a == PK_DOWN ? 1 : 0);
        return;
    }
    if (pad_held[PK_OPTION] && (view == V_INST || view == V_MODS)) {   /* the M8's: the previous / next instrument,
                                                                         * UP / DOWN 16 at a time */
        pad_option_used = 1;
        inst_step(a == PK_LEFT ? -1 : a == PK_RIGHT ? 1 : a == PK_UP ? -16 : 16);
        return;
    }
    if (pad_held[PK_OPTION] && view == V_INST_POOL) {   /* the M8's: +/- 8, and the first / the last */
        pad_option_used = 1;
        if (a == PK_UP || a == PK_DOWN) inst_num = clampi(inst_num + (a == PK_UP ? -8 : 8), 0, F8_INSTS - 1);
        else if (!repeat) inst_num = a == PK_LEFT ? 0 : F8_INSTS - 1;
        dirty = 1;
        return;
    }
    if (pad_held[PK_OPTION] && view == V_SCALE) {   /* OPTION+L/R: prev/next; OPTION+U/D: first/last */
        pad_option_used = 1;
        if (a == PK_LEFT)  prj.scale = (uint8_t)(prj.scale == 0 ? 15 : prj.scale - 1);
        else if (a == PK_RIGHT) prj.scale = (uint8_t)(prj.scale == 15 ? 0 : prj.scale + 1);
        else if (a == PK_UP) prj.scale = 0;
        else if (a == PK_DOWN) prj.scale = 15;
        dirty = 1; changed(); return;
    }
    if (pad_held[PK_OPTION]) {
        if (repeat) return;
        pad_option_used = 1;
        if (a == PK_UP) {       /* the data's stack, up a level: a phrase to its chain, a chain to its song row */
            if (view == V_PHRASE) go(V_CHAIN);
            else if (view == V_CHAIN) go(V_SONG);
        }
        else if (a == PK_DOWN) {    /* and back down: the song's cell to its chain, a chain's row to its phrase */
            if (view == V_SONG && cur_chain() != F8_NONE) go(V_CHAIN);
            else if (view == V_CHAIN && cur_chain() != F8_NONE &&
                     prj.chains[cur_chain()].phrase[chain_row] != F8_NONE) go(V_PHRASE);
        }
        else if (fx_help_col_of(view) >= 0)  /* OPTION + L/R on a command: the FX help (the M8's gesture) */
            fx_help_open();
        return;
    }
    if (pad_held[PK_SHIFT]) {
        if (fx_help_col_of(view) >= 0 && (a == PK_UP || a == PK_DOWN)) fx_help_open();
        else if (!repeat) pad_view(a);
        return;
    }
    if (pad_held[PK_EDIT]) {
        pad_edit_used = 1;
        if (sel_mode && view == V_PHRASE && (a == PK_UP || a == PK_DOWN)) { sel_shift(a == PK_UP ? -1 : 1); return; }
        if (a == PK_DOWN && !repeat && view == V_PHRASE && ph_col == 2 && cur_phrase() != F8_NONE &&
            prj.phrases[cur_phrase()].s[ph_row].inst == 0) { go(V_INST_POOL); return; }   /* (the M8's: EDIT + DOWN
                                                                                          * on 00, the pool) */
        if (a == PK_LEFT || a == PK_RIGHT) edit_value(a == PK_RIGHT ? 1 : -1, 0);
        else edit_value(a == PK_UP ? 1 : -1, 1);
        return;
    }
    /* (the pool: UP / DOWN the next instrument, LEFT / RIGHT a page -- move_row, move_col. They were +/- 8 and the
     * first / the last, which is OPTION's on the M8, so no arrow moved the cursor by one) */
    if (a == PK_UP || a == PK_DOWN) move_row(a == PK_UP ? -1 : 1);
    else move_col(a == PK_LEFT ? -1 : 1);
}

/* M8: FX Command Help/Chooser - accessed via OPTION key */
/* the FX command help popup: the list of commands the current instrument offers */
static int fx_help_col_of(int v)
{
    if (v == V_PHRASE && ph_col >= 3) return (ph_col - 3) / 2;
    if (v == V_TABLE && tb_col >= 2) return (tb_col - 2) / 2;
    return -1;
}
/* the commands an instrument offers, read into fx_help_list, and the grid they are drawn on: a heading row a
 * section, its commands FXL_COLS a row under it. */
static void fxl_build(int type)
{
    fx_help_count = 0;
    for (int i = 0; i < FX_HELP_MAX; i++) {
        int cmd = f8_cmd_for(type, i);
        if (cmd < 0) break;
        fx_help_list[fx_help_count++] = (uint8_t)cmd;
    }
    for (int s = 0; s < FXC_COUNT; s++) fxl_head_at[s] = 0xFF;   /* (a section with no commands is not drawn) */
    int row = FXL_ROW0, col = 0, sec = -1;
    for (int i = 0; i < fx_help_count; i++) {
        int s = f8_cmd_section(i);
        if (s != sec) {
            if (sec >= 0) row++;                /* the last row a part-full one: the heading takes a new one */
            fxl_head_at[s] = (uint8_t)row;
            row++; col = 0; sec = s;
        } else if (col == FXL_COLS) { row++; col = 0; }
        fxl_row[i] = (uint8_t)row; fxl_col[i] = (uint8_t)col; col++;
    }
    fxl_rows = fx_help_count ? (uint8_t)(fxl_row[fx_help_count - 1] + 1) : FXL_ROW0;
}
/* the rows the help needs for an instrument, for ui_test: it must fit the screen, or a command is unreachable */
int ui_fx_help_rows(int type) { fxl_build(type); return fxl_rows; }
int ui_fx_help_open(void) { return fx_help; }
int ui_fx_help_cmd(void) { return fx_help && fx_help_count ? fx_help_list[fx_help_idx] : -1; }

/* Open on the command the cell already holds, so the cursor starts where the row is. */
static void fx_help_open(void)
{
    int c = fx_help_col_of(view);
    if (c < 0) return;
    fx_help = 1; fx_help_view = view; fx_help_col = c;
    fxl_build(prj.insts[cmd_inst()].type);
    fx_help_idx = 0;
    int cur_cmd = view == V_PHRASE && cur_phrase() != F8_NONE ? prj.phrases[cur_phrase()].s[ph_row].fx[c].cmd :
                 view == V_TABLE ? prj.tables[cur_table()].s[tb_row].fx[c].cmd : 0;
    for (int i = 0; i < fx_help_count; i++) if (fx_help_list[i] == cur_cmd) { fx_help_idx = i; break; }
    dirty = 1;
}
/* the grid's cursor: left/right walk the list (wrapping), up/down go to the nearest command on the row above
 * or below, keeping the column where they can. */
static void fx_help_move(int dx, int dy)
{
    if (!fx_help_count) return;
    if (dx) {
        fx_help_idx += dx;
        if (fx_help_idx < 0) fx_help_idx = fx_help_count - 1;
        if (fx_help_idx >= fx_help_count) fx_help_idx = 0;
        dirty = 1;
        return;
    }
    if (!dy) return;
    int row = fxl_row[fx_help_idx], col = fxl_col[fx_help_idx], best = -1, best_score = 0;
    for (int j = 0; j < fx_help_count; j++) {
        if (fxl_row[j] == row) continue;
        int rd = (int)fxl_row[j] - row;
        if (dy > 0 && rd < 0) rd += fxl_rows;       /* (wrap: past the last row is the first) */
        if (dy < 0 && rd > 0) rd -= fxl_rows;
        if (dy > 0 && rd <= 0) continue;
        if (dy < 0 && rd >= 0) continue;
        int cd = (int)fxl_col[j] - col;
        if (cd < 0) cd = -cd;
        int score = (rd < 0 ? -rd : rd) * 16 + cd;  /* the nearest row, then the nearest column in it */
        if (best < 0 || score < best_score) { best_score = score; best = j; }
    }
    if (best >= 0) { fx_help_idx = best; dirty = 1; }
}
/* The encoders, on the help's grid as on every field page: SELECT walks the rows, ALGORITHM the columns.
 *  The other four are ignored here -- the help covers the page, and a turn that fell through edited the field
 *  hidden under it. */
static void fx_help_knob(int k, int steps)
{
    for (int i = 0, n = steps < 0 ? -steps : steps; i < n; i++)
        fx_help_move(k == K_ALG ? (steps > 0 ? 1 : -1) : 0, k == K_SELECT ? (steps > 0 ? 1 : -1) : 0);
}
static void fx_help_insert(void)
{
    if (!fx_help) return;
    int cmd = fx_help_list[fx_help_idx];
    if (fx_help_view == V_PHRASE && cur_phrase() != F8_NONE) {
        prj.phrases[cur_phrase()].s[ph_row].fx[fx_help_col].cmd = (uint8_t)cmd;
        last_cmd = cmd; changed();
    } else if (fx_help_view == V_TABLE) {
        prj.tables[cur_table()].s[tb_row].fx[fx_help_col].cmd = (uint8_t)cmd;
        last_cmd = cmd; changed();
    }
    say("FX: "); say(f8_cmd_name(cmd));
    fx_help = 0;
}
static void fx_help_draw(void)
{
    if (!fx_help) return;
    /* The M8's screen: a banner, the highlighted command's name and what it does, then every command the
     * instrument offers under its heading, on a grid. 240 px is 40 columns of the 6-px font, so a token and
     * its gap are 4 columns and ten fit a row; the reference draws nine on its wider screen. */
    put(0, 0, "EFFECT COMMAND HELP  SEL: TAKE", C_LCYAN);
    if (!fx_help_count) return;
    int cmd = fx_help_list[fx_help_idx];
    /* "RANDOMIZE LEFT: WHAT IT DOES", wrapped over the two rows under the banner */
    {
        char buf[88];
        int k = 0;
        for (const char *p = f8_cmd_name_full(cmd); *p && k < 34; p++) buf[k++] = *p;
        buf[k++] = ':'; buf[k++] = ' ';
        for (const char *p = cmd_help(cmd); *p && k < (int)sizeof buf - 1; p++) buf[k++] = *p;
        buf[k] = 0;
        int l1 = k > 40 ? 40 : k;
        if (k > 40) {                       /* break on a space, so a word is not split */
            int b = l1;
            while (b > 24 && buf[b] != ' ') b--;
            if (buf[b] == ' ') l1 = b;
        }
        char savec = buf[l1];
        buf[l1] = 0;
        put(0, 1, buf, C_LCYAN);
        buf[l1] = savec;
        if (k > l1) {
            const char *rest = buf + l1;
            char r2[41];
            int m = 0;
            while (*rest == ' ') rest++;
            while (rest[m] && m < 40) { r2[m] = rest[m]; m++; }
            r2[m] = 0;
            put(0, 2, r2, C_LCYAN);
        }
    }
    for (int s = 0; s < FXC_COUNT; s++)
        if (fxl_head_at[s] < 20) put(0, fxl_head_at[s], FXC_NAMES[s], C_LGREEN);
    for (int i = 0; i < fx_help_count; i++) {
        int sel = i == fx_help_idx;
        cell(FXL_X0 + fxl_col[i] * 4, fxl_row[i], f8_cmd_name(fx_help_list[i]),
             sel ? C_WHITE : C_LMAGENTA, sel);
    }
}

/* ---- mute and solo (the M8's): OPTION + SHIFT mutes the track, OPTION + PLAY solos it, OPTION + SHIFT + PLAY
 * clears them all. OPTION is the button or the pad's key; SHIFT the pad's; PLAY the button or the pad's. Release
 * OPTION first and it holds; release SHIFT (or PLAY) first and it was only while held -- undone. The track: the
 * mixer's cursor on its track strip, else the cursor's track. (SEL + REC / SEL + HOME: the same, latched.) ---- */
enum { MOM_NONE, MOM_MUTE, MOM_SOLO };
static uint8_t mom_kind;                /* the chord held, waiting to see which key comes up first */
static int8_t mom_track, mom_prev_solo; /* its track; the solo before it (-1: none) */
static int opt_held(void) { return pad_held[PK_OPTION] || ((in.buttons >> B_OPTION) & 1); }
static int chord_track(void)
{
    if (view == V_MIXER && mixer_field >= MIX_F_TRK && mixer_field < MIX_F_TRK + F8_TRACKS) return mixer_field - MIX_F_TRK;
    return cur_track;
}
static void say_track(const char *what, int t)
{
    char m[24];
    strcpy(m, "TRACK "); strcat(m, dec(t + 1)); strcat(m, what);
    say(m);
}
static void chord_mute(int held)
{
    int t = chord_track();
    player_mute(t, !player_muted(t));
    say_track(player_muted(t) ? " MUTED" : " ON", t);
    mom_kind = held ? MOM_MUTE : MOM_NONE; mom_track = (int8_t)t;
    dirty = 1;
}
static void chord_solo(int held)
{
    int t = chord_track(), prev = -1;
    for (int k = 0; k < F8_TRACKS; k++) if (player_soloed(k)) prev = k;
    player_solo(t);
    say_track(player_soloed(t) ? " SOLO" : " SOLO OFF", t);
    mom_kind = held ? MOM_SOLO : MOM_NONE; mom_track = (int8_t)t; mom_prev_solo = (int8_t)prev;
    dirty = 1;
}
static void chord_all_on(void) { player_all_on(); say("ALL TRACKS ON"); mom_kind = MOM_NONE; dirty = 1; }
static void chord_key_up(int kind)      /* SHIFT (MOM_MUTE) or PLAY (MOM_SOLO) up: OPTION still held, undone */
{
    if (mom_kind != kind) return;
    mom_kind = MOM_NONE;
    if (!opt_held()) return;
    int t = mom_track;
    if (kind == MOM_MUTE) { player_mute(t, !player_muted(t)); say_track(player_muted(t) ? " MUTED" : " ON", t); }
    else {                              /* the solo as it was */
        int now = -1;
        for (int k = 0; k < F8_TRACKS; k++) if (player_soloed(k)) now = k;
        if (mom_prev_solo >= 0) { if (now != mom_prev_solo) player_solo(mom_prev_solo); }
        else if (now >= 0) player_solo(now);
        say(mom_prev_solo >= 0 ? "SOLO BACK" : "SOLO OFF");
    }
    dirty = 1;
}

static void tap(int b);
static int pad_act(int a, int n, int down);
static int pad_key(int n, int down)     /* 1: n is a pad key (handled) */
{
    /* A key is let go as what it was when pressed: PAD LAYOUT (or the keys' mode) may have changed under a held key
     * (EDIT held, K1 turned on the setting), and its release read in the new layout would never reach pad_held. */
    static uint8_t down_as[32];
    int a;
    if (down) a = down_as[n] = (uint8_t)pad_of(n);
    else { a = down_as[n]; down_as[n] = 0; }
    if (!a) {
        if (!down && n == arrow_key) arrow_key = -1;
        return 0;
    }
    return pad_act(a, n, down);
}
/* a pad press that is there to be heard: no PAD CLICK over it (the user's rule, 2026-12-23). PLAY (not OPTION + PLAY,
 * the solo), and SEL alone on a phrase's row, which plays the row as it goes down (the button too) -- not with a key held that makes
 * it a cut, a paste, a clone or the FX help, nor in selection mode or over the help */
static int pad_sounds(int a)
{
    if (a == PK_PLAY) return !opt_held();
    return a == PK_EDIT && view == V_PHRASE && cur_phrase() != F8_NONE && !sel_mode && !fx_help && !opt_held() &&
           !pad_held[PK_SHIFT] && !pad_held[PK_UP] && !pad_held[PK_DOWN];
}
/* a pad function a (PK_*) pressed or let go: from key n, or from the input's own pad (n: ARROW_PAD + its bit) */
static int pad_act(int a, int n, int down)
{
    if (a >= PK_EDIT) pad_held[a] = (uint8_t)down;
    /* SETTINGS' PAD CLICK: a pad key's press plays the click, at the SETTINGS' level, only while the song
     * is stopped (a click during a song would be a metronome). Pause is PM_STOP, so it clicks there too. Not a
     * press that makes a sound of its own (pad_sounds). */
    if (down) plat_pad_click(pv.mode == PM_STOP && !pad_sounds(a) ? settings.pad_click : 0);
    switch (a) {
    case PK_UP: case PK_DOWN: case PK_LEFT: case PK_RIGHT:
        if (down) { pad_arrow(a, 0); arrow_key = n; arrow_next = plat_ms() + 350; }
        else if (arrow_key == n) arrow_key = -1;
        break;
    case PK_EDIT:                       /* (SHIFT + SEL: as REC held; held: as SEL held; UP/DOWN: FX help) */
        if (down) {
            if (pad_sounds(PK_EDIT)) row_play();   /* (now: its release, a tap's or a hold's, plays nothing) */
            pad_edit_used = 0; pad_sel_t = plat_ms();
            /* The help's way out is its way in: EDIT takes the highlighted command. It used to adopt the open popup
             * as its own hold, whose release branch could not then run (pad_edit_used was already set), so pressing
             * EDIT over the help did nothing at all. */
            if (fx_help) { fx_help_insert(); pad_edit_used = 1; }
            /* the M8's: SHIFT + OPTION then EDIT a clone (a copy with a new number), OPTION + EDIT a cut, SHIFT +
             * EDIT a paste (they were copy and delete, F8 Tracker's own, before it had selection mode).
             * V_SCALE: EDIT+OPTION resets the slot to factory. */
            else if (view == V_SCALE && pad_held[PK_OPTION]) {
                model_scale_at(prj.scale); say("SCALE RESET"); dirty = 1; changed(); pad_edit_used = 1; pad_option_used = 1;
            }
            else if (pad_held[PK_OPTION] && pad_held[PK_SHIFT]) { sel_mode = 0; sel_held_act(); pad_edit_used = 1; pad_option_used = 1; }
            else if (pad_held[PK_OPTION]) { grid_cut(); pad_edit_used = 1; pad_option_used = 1; }
            else if (pad_held[PK_SHIFT]) { grid_paste(); pad_edit_used = 1; }
            else if (pad_held[PK_UP] || pad_held[PK_DOWN]) { fx_help_open(); pad_edit_used = 1; }
        } else if (!pad_edit_used) {
            /* the M8's clone, the easy way: the way in, released, then a quick EDIT -- holding all three is a
             * mouthful on the keybed. On its release, not its press: an EDIT that goes on to be the cut's does
             * not end a tap. */
            if (sel_mode && plat_ms() - sel_chord_t <= 800) { sel_mode = 0; sel_held_act(); pad_edit_used = 1; }
            else if (clone_again()) { sel_held_act(); pad_edit_used = 1; }   /* (the double tap: the deep clone) */
            else if (plat_ms() - pad_sel_t < 500) tap(B_SEL);            /* (a tap: as SEL, which takes the command when the help is up) */
        }
        break;
    case PK_SHIFT:
        /* A modifier for the arrows. It used to insert at its release, which made the SHIFT + UP way in unusable:
         * the popup closed the moment SHIFT came off, before an arrow could be pressed. Out goes SHIFT + LEFT, SEL
         * or EDIT. The M8's: OPTION held, then SHIFT mutes the cursor's track -- the reverse of the selection
         * mode's way in, and its release is the latch the manual describes. */
        if (down && opt_held()) {
            pad_option_used = 1;      /* its release is not the FX chooser's way in */
            if (in.buttons >> B_OPTION & 1) btn_used[B_OPTION] = 1;
            chord_mute(1);
        } else if (!down) {
            chord_key_up(MOM_MUTE);   /* (OPTION still held: the mute was only while held) */
            if (sel_chord_live && pad_held[PK_OPTION]) { sel_chord_t = plat_ms(); sel_chord_live = 0; }
        }
        break;
    case PK_OPTION:
        if (down) {
            pad_option_used = 0;
            if (pad_held[PK_SHIFT]) { sel_start(); pad_option_used = 1; sel_chord_live = 1; }   /* SHIFT + OPTION:
                                                                                                 * selection mode */
            else if (pad_held[PK_EDIT]) { grid_cut(); pad_option_used = 1; pad_edit_used = 1; }   /* EDIT + OPTION */
            else sel_chord_live = 0;   /* (a lone press lets the old way-in's arm lapse) */
        }
        else {
            if (!opt_held()) mom_kind = MOM_NONE;   /* (OPTION up first: the mute or solo holds) */
            if (sel_chord_live && pad_held[PK_SHIFT]) { sel_chord_t = plat_ms(); sel_chord_live = 0; }
            if (!pad_option_used) tap(B_OPTION);   /* (a tap: the FX chooser; in selection mode: copy) */
        }
        break;
    case PK_PLAY:
        if (!down) { chord_key_up(MOM_SOLO); break; }   /* (OPTION still held: the solo was only while held) */
        if (down) {
            if (opt_held()) {
                pad_option_used = 1;
                if (in.buttons >> B_OPTION & 1) btn_used[B_OPTION] = 1;
                if (pad_held[PK_SHIFT]) chord_all_on();       /* the M8's: clear every mute and the solo */
                else chord_solo(1);                           /* the M8's: solo the track */
            } else {                    /* SHIFT + PLAY or EDIT + PLAY: as SEL + PLAY, what the view shows (EDIT is
                                         * the pad's SEL: held, it is SEL held, and its release no tap) */
                if (pad_held[PK_EDIT]) pad_edit_used = 1;
                play_tap(pad_held[PK_SHIFT] || pad_held[PK_EDIT]);
            }
        }
        break;
    }
    dirty = 1;
    return 1;
}
/* KEYS: CHORD only where a chord can sound: the instrument in hand MIDI OUT (its notes, sent) or HYPERSYN (its
 * voice plays them); on any other the keys are notes (one voice a track: a chord's tones would not be heard) */
int ui_keys_mode(void) { return keys_mode; }
int ui_perf_on(void) { return perf_on; }
static int keys_chord_ok(void)
{
    int i = cur_inst();
    int t = i >= 0 && i < F8_INSTS ? prj.insts[i].type : IT_NONE;
    return t == IT_MIDIOUT || t == IT_HYPERSYN;
}
static void rec_toggle(void)            /* PHRASE: the keys write (REC on) or only play (off) */
{
    rec_on = !rec_on;
    say(rec_on ? "REC ON: KEYS WRITE" : "REC OFF: KEYS ONLY PLAY");
    dirty = 1;
}
static void keys_to_pad(void)           /* (go: out of PHRASE) */
{
    if (keys_mode == KM_PAD || perf_on) return;   /* (performance mode: the keys are its own) */
    keys_mode = KM_PAD;
    memset(pad_held, 0, sizeof pad_held);
    arrow_key = -1;
    say("KEYS: M8 PAD");
}
static void pad_switch(void)            /* KEY_MODE or OCT- + OCT+: the keys, pad -> notes -> chord (every view; the
                                         * chord's stop only where it sounds) */
{
    keys_mode = (uint8_t)((keys_mode + 1) % KM_COUNT);
    if (keys_mode == KM_CHORD && (perf_on || !keys_chord_ok())) keys_mode = KM_PAD;   /* (performance mode plays no chord) */
    memset(pad_held, 0, sizeof pad_held);
    arrow_key = -1;
    say(keys_mode == KM_PAD ? "KEYS: M8 PAD" : perf_on ? "KEYS: EFFECTS" : keys_mode == KM_NOTES ? "KEYS: NOTES" : "KEYS: CHORD");
}

/* ---- SAVE: the list of slots (PROJECT_001 ...; * filled); SEL or SAVE saves (a filled one: asks first, SEL or
 * SAVE again writes), HOME back. SAVE held: the same list to load from (unsaved changes: asks first; the player
 * stops, then the project loads). In the instrument views, SEL (or the pad's SHIFT) + SAVE: the instruments'
 * library (INST_001 ...) to save the instrument shown in, and held: the saved ones of its type to load into it.
 * The list takes all the input while open (knobs, buttons, keys). ---- */
static uint8_t sv_confirm, sv_busy, sv_load, sv_pending, sv_inst;   /* sv_inst: the instruments' library */
static uint8_t sv_del;                  /* REC on a filled slot: DELETE IT? */
static int sv_cur, sv_top;
static uint8_t prev_on, prev_pending;   /* a preview is under way; a step waiting for the player to stop (1: hear the
                                         * highlighted one, 2: end it) */
static int8_t prev_how;                 /* 0: the open song is held; 1: it is its slot's (prev_open); 2: a new song */
static int prev_open, prev_slot = -1;   /* the slot that was open; the slot heard */
static save_slot_t sv_list[SAVE_SLOTS_ALL];
/* the projects' rows: PROJECT_001-008; in the LOAD list, then each OLD slot holding a save (OLD_009 ...: slots of the
 * firmware of 22, which load and delete but take no new save -- save.h) */
static uint8_t sv_map[SAVE_SLOTS_ALL];
static int sv_n;
static inst_slot_t il_list[INST_SLOTS];
static uint8_t il_rows[INST_SLOTS];     /* LOAD: the rows' slots (those of the instrument's type) */
static int il_n, il_inst;               /* their number; the instrument saved or loaded into */
static f8_inst_t il_prev;              /* LOAD: the highlighted one, for the keys to play */
static int il_prev_ok, aud_note = -1;   /* (aud_note: the key playing it) */
static void il_peek(void) { il_prev_ok = il_n && inst_lib_peek(il_rows[sv_cur], &il_prev) == SAVE_OK; }
static int sv_rows(void) { return !sv_inst ? sv_n : sv_load ? il_n : INST_SLOTS; }
static int sv_row_slot(int r) { return sv_inst ? (sv_load ? il_rows[r] : r) : sv_map[r]; }
static int sv_slot(void) { return sv_row_slot(sv_cur); }
static uint8_t sv_demo;                 /* the demo song's slot is it, not a save (save_is_demo) */
static void sv_scan(void)               /* the projects' list: the saves, and the demo song in its slot */
{
    save_scan(sv_list);
    sv_demo = (uint8_t)save_is_demo(SAVE_DEMO_SLOT);
    if (!sv_demo) return;
    save_slot_t *e = &sv_list[SAVE_DEMO_SLOT];
    e->used = e->ok = 1;
    strcpy(e->name, SAVE_DEMO_NAME);
}
static void sv_rows_make(void)          /* the projects' rows, from sv_list; the cursor on the slot it was on */
{
    int was = sv_n ? sv_map[sv_cur < sv_n ? sv_cur : sv_n - 1] : save_current();
    sv_n = 0;
    for (int sl = 0; sl < SAVE_SLOTS_ALL; sl++)
        if (sl < SAVE_SLOTS || (sv_load && sv_list[sl].used)) sv_map[sv_n++] = (uint8_t)sl;
    sv_cur = 0;
    for (int r = 0; r < sv_n; r++) if (sv_map[r] == was) sv_cur = r;
}
static const char *slot_name(int s)
{
    static char b[12];
    const char *pre = sv_inst ? "INST_" : s >= SAVE_SLOTS ? "OLD_" : "PROJECT_";
    int k = (int)strlen(pre);
    memcpy(b, pre, (size_t)k);
    s++;
    b[k] = (char)('0' + s / 100 % 10); b[k + 1] = (char)('0' + s / 10 % 10); b[k + 2] = (char)('0' + s % 10); b[k + 3] = 0;
    return b;
}
static const char *sv_name(int sl) { return sv_inst ? il_list[sl].name : sv_list[sl].name; }
static void draw_save(void)
{
    if (sv_inst) {
        put(0, 0, sv_load ? "LOAD INSTRUMENT INTO" : "SAVE INSTRUMENT", C_WHITE);
        put(sv_load ? 21 : 16, 0, hex2(il_inst), C_LCYAN);
        if (prj.insts[il_inst].type != IT_NONE) put(sv_load ? 24 : 19, 0, f8_inst_type_name(prj.insts[il_inst].type), C_LGREY);
    } else put(0, 0, sv_load ? "LOAD PROJECT" : "SAVE PROJECT", C_WHITE);
    int sl = sv_rows() ? sv_slot() : 0;
    if (sv_busy) {
        if (prev_pending == 2) { put(2, 8, "BRINGING YOUR SONG BACK", C_WHITE); return; }
        put(2, 8, sv_load ? "LOADING " : "SAVING ", C_WHITE); put(10, 8, slot_name(sl), C_LCYAN);
        if (!sv_load) put(2, 10, "(THE SOUND STOPS A MOMENT)", C_DGREY);
        return;
    }
    if (sv_del) {
        put(2, 5, "DELETE ", C_WHITE); put(9, 5, slot_name(sl), C_LCYAN); put(21, 5, "?", C_WHITE);
        put(2, 7, sv_name(sl), C_YELLOW);
        put(2, 9, "IT CANNOT BE UNDONE.", C_WHITE);
        put(0, 18, "REC / SEL / SAVE: YES, DELETE IT", C_LGREY);
        put(0, 19, "HOME: NO, BACK TO THE LIST", C_LGREY);
        return;
    }
    if (sv_confirm && sv_load) {
        put(2, 5, "THE CHANGES NOT SAVED", C_WHITE); put(2, 6, "WILL BE LOST.", C_WHITE);
        put(2, 8, "LOAD ", C_WHITE); put(7, 8, slot_name(sl), C_LCYAN); put(19, 8, "?", C_WHITE);
        put(2, 9, sv_name(sl), C_YELLOW);
        put(0, 18, "SEL / SAVE: YES, LOAD IT", C_LGREY);
        put(0, 19, "HOME: NO, BACK TO THE LIST", C_LGREY);
        return;
    }
    if (sv_confirm) {
        put(2, 5, slot_name(sl), C_LCYAN); put(sv_inst ? 11 : 14, 5, "IS FILLED:", C_WHITE);
        put(2, 7, sv_name(sl), C_YELLOW);
        if (sv_inst) put(15, 7, f8_inst_type_name(il_list[sl].type), C_LGREY);
        put(2, 9, "SAVE OVER IT?", C_WHITE);
        put(0, 18, "SEL / SAVE: YES, SAVE OVER IT", C_LGREY);
        put(0, 19, "HOME: NO, BACK TO THE LIST", C_LGREY);
        return;
    }
    if (!sv_rows()) {
        put(2, 6, "NO SAVED", C_WHITE);
        put(11, 6, f8_inst_type_name(prj.insts[il_inst].type), C_LCYAN);
        put(2, 7, "INSTRUMENTS YET", C_WHITE);
        put(0, 19, "HOME: BACK", C_LGREY);
        return;
    }
    if (sv_cur < sv_top) sv_top = sv_cur;
    if (sv_cur >= sv_top + 15) sv_top = sv_cur - 14;
    for (int i = 0; i < 15 && sv_top + i < sv_rows(); i++) {
        int r = sv_top + i, y = 2 + i, s = sv_row_slot(r);
        if (sv_inst) {
            const inst_slot_t *e = &il_list[s];
            cell(1, y, slot_name(s), e->used ? C_WHITE : C_LGREY, r == sv_cur);
            if (e->used) { put(10, y, "*", C_LRED); put(12, y, e->name, C_YELLOW); put(24, y, f8_inst_type_name(e->type), C_LGREY); }
        } else {
            const save_slot_t *e = &sv_list[s];
            cell(1, y, slot_name(s), e->used ? C_WHITE : C_LGREY, r == sv_cur);
            if (e->used) { if (!(sv_demo && s == SAVE_DEMO_SLOT)) put(13, y, "*", C_LRED); put(15, y, e->ok ? e->name : "(OLDER FORMAT)", e->ok ? C_YELLOW : C_DGREY); }
            if (prev_on && s == prev_slot) put(28, y, "< HEARD", C_LCYAN);
            else if (s == save_current() && !prev_on) put(28, y, "< NOW", C_LGREEN);
        }
    }
    put(32, 1, "* FILLED", C_DGREY);
    if (!sv_inst && !sv_load && save_current() >= SAVE_SLOTS)   /* (an old slot loaded: it takes no save) */
        put(0, 17, "AN OLD SLOT: SAVE INTO 001-008", C_YELLOW);
    put(0, 18, "SELECT/ARROWS: PICK   REC: DELETE", C_LGREY);
    if (sv_load && !sv_inst && prev_on) put(0, 17, prev_how == 0 ? "PREVIEW: YOUR EDITS ARE HELD" : "PREVIEW: YOUR SONG IS WAITING", C_YELLOW);
    put(0, 19, sv_load ? (sv_inst ? "SEL / SAVE: LOAD IT   HOME: BACK" : prev_on ? "PLAY  SEL: LOAD IT  HOME: MY SONG" : "PLAY: HEAR  SEL: LOAD  HOME: BACK")
                       : "SEL / SAVE: SAVE HERE   HOME: BACK", C_LGREY);
}
static void save_open(int load)
{
    sv_scan();
    sv_inst = 0; sv_top = 0; sv_load = (uint8_t)load; sv_n = 0;
    sv_rows_make();
    sv_confirm = 0; sv_del = 0; sv_busy = 0; sv_pending = 0; sv_open = 1; dirty = 1;
}
static void inst_open(int load)         /* the instruments' library, for the instrument shown */
{
    il_inst = cur_inst();
    inst_lib_scan(il_list);
    int type = prj.insts[il_inst].type;
    il_n = 0;
    for (int s = 0; s < INST_SLOTS; s++)
        if (il_list[s].used && (type == IT_NONE || il_list[s].type == type)) il_rows[il_n++] = (uint8_t)s;
    sv_cur = 0; sv_top = 0; sv_inst = 1;
    sv_confirm = 0; sv_del = 0; sv_busy = 0; sv_pending = 0; sv_load = (uint8_t)load; sv_open = 1; dirty = 1;
    if (load) il_peek();
}
static void save_close(void)
{
    if (aud_note >= 0) { player_audition(0, aud_note, 0); aud_note = -1; }
    sv_open = 0; sv_confirm = 0; sv_del = 0; dirty = 1;
    sel_tap_t = 0;                      /* (the SEL that saved is no tap of the view's) */
    pad_edit_used = 1; memset(pad_held, 0, sizeof pad_held); arrow_key = -1;
}
static void load_go(void)               /* SEL or SAVE in the LOAD list */
{
    const save_slot_t *e = &sv_list[sv_slot()];
    if (!e->used) {                       /* empty slot: a new project */
        if (!sv_confirm && unsaved) { sv_confirm = 1; dirty = 1; return; }
        sv_busy = 1; sv_pending = 1; dirty = 1;
        player_stop();
        return;
    }
    if (!e->ok) { say("OLDER FORMAT: CANNOT LOAD"); return; }
    if (!sv_confirm && unsaved) { sv_confirm = 1; dirty = 1; return; }
    sv_busy = 1; sv_pending = 1; dirty = 1;
    player_stop();                      /* (the load waits for the player to stop: ui_poll, load_now) */
}
static void load_now(void)              /* the player stopped: the project in */
{
    int demo = sv_demo && sv_slot() == SAVE_DEMO_SLOT;
    int rc = save_load(sv_slot());
    if (rc == SAVE_OK) snd_bank_bench(0);   /* (a CPU TEST's stand-in bank gone: the song's samples are the bank's) */
    if (rc == SAVE_OK && prev_on) {         /* the one heard taken: what was held is let go */
        if (prev_how == 0) save_hold_drop();
        prev_on = 0; prev_slot = -1;
    }
    sv_pending = 0; sv_busy = 0; sv_confirm = 0; dirty = 1;
    if (rc != SAVE_OK) { sv_scan(); say(rc == SAVE_E_FORMAT ? "OLDER FORMAT: CANNOT LOAD" : "LOAD FAILED: NOTHING CHANGED"); return; }
    song_row = song_scroll = chain_row = chain_col = ph_row = ph_col = tb_row = tb_col = 0;
    cur_track = 0; tb_num = -1; inst_num = 0; inst_shown = -1;
    last_chain = last_phrase = last_inst = 0; inst_picked = 0;
    unsaved = 0;
    player_snap_clear();                /* (nor does the performance snapshot) */
    undo_clear();                       /* (another project: this one's history does not apply) */
    welcome = 0;
    save_close();
    if (demo) view = V_SONG;            /* (where PLAY plays all of it) */
    say(demo ? "DEMO SONG: PRESS PLAY TO HEAR IT" : "LOADED");
}
/* PREVIEW (the LOAD list's PLAY): the highlighted project loaded and played, to hear it before choosing; the song that
 * was open waits -- in the held song (the flash's free copy) when it has edits that are not saved, in its own slot
 * when it has none (or, a new song never saved, as a new song) -- and HOME brings it back as it was. SEL loads the
 * one heard (asking first, as any load does, when edits would be lost). A power cut under it: the boot gives the
 * held song back (save_recovered). PLAY on the one heard stops it and starts it again. The undo history is kept:
 * the song comes back as it was, and the history is its. */
static void prev_clear(void)            /* (what a project loaded in, or out, leaves behind) */
{
    snd_bank_bench(0);
    player_snap_clear();
}
static void prev_request(int what)      /* PLAY (1) or HOME (2) in the LOAD list: the player stops first, then the step */
{
    prev_pending = (uint8_t)what; sv_busy = 1; dirty = 1;
    player_stop();
}
static void prev_hear(void)             /* PLAY: the highlighted project */
{
    if (sv_busy || sv_confirm || sv_del || !sv_rows()) return;
    int sl = sv_slot();
    const save_slot_t *e = &sv_list[sl];
    if (!e->used) { say("EMPTY: NOTHING TO HEAR"); return; }
    if (!e->ok) { say("OLDER FORMAT: CANNOT LOAD"); return; }
    if (prev_on && prev_slot == sl) {   /* the one heard: stopped or started again */
        if (pv.mode == PM_STOP) player_play_song(0); else player_stop();
        dirty = 1;
        return;
    }
    prev_request(1);
}
static void prev_step(void)             /* the player stopped: the step */
{
    prev_pending = 0;
    sv_busy = 0; dirty = 1;
}
static void prev_hear_now(void)
{
    int sl = sv_slot(), began = !prev_on;
    if (began) {                        /* where the open song waits */
        sv_busy = 1; draw();            /* (THE SOUND STOPS A MOMENT: the hold is a flash write) */
        if (unsaved) {
            if (save_hold() != SAVE_OK) { sv_busy = 0; dirty = 1; say("NO ROOM TO HOLD YOUR SONG: SAVE FIRST"); return; }
            prev_how = 0;
        } else if (save_current() >= 0) { prev_how = 1; prev_open = save_current(); }
        else prev_how = 2;
        sv_busy = 0;
    }
    int rc = save_preview(sl);
    if (rc != SAVE_OK) {
        if (began && prev_how == 0) save_hold_drop();
        dirty = 1;
        say(rc == SAVE_E_FORMAT ? "OLDER FORMAT: CANNOT LOAD" : "COULD NOT LOAD: NOTHING CHANGED");
        return;
    }
    prev_on = 1; prev_slot = sl;
    prev_clear();
    player_play_song(0);
    dirty = 1;
}
static void prev_end_now(void)          /* HOME: the open song back, the list as it was */
{
    int rc = prev_how == 0 ? save_hold_restore() : prev_how == 1 ? save_load(prev_open) : (model_new(), SAVE_OK);
    if (rc != SAVE_OK) {                /* (a held song that will not come back is kept: the next boot offers it) */
        dirty = 1;
        say("COULD NOT BRING YOUR SONG BACK: HOME TRIES AGAIN");
        return;
    }
    prev_on = 0; prev_slot = -1;
    prev_clear();
    save_close();
    say("YOUR SONG IS BACK");
}
static void save_pages_drop(void)       /* the save's pages closed and a preview forgotten: what they list is erased */
{
    prev_on = 0; prev_slot = -1; prev_pending = 0;
    sv_pending = 0; sv_busy = 0;
    if (sv_open) save_close();
}
static void inst_go(void)               /* SEL or SAVE in the instruments' library */
{
    if (!sv_rows()) return;
    int sl = sv_slot();
    if (sv_load) {
        if (inst_lib_load(sl, il_inst) != SAVE_OK) { say("LOAD FAILED: NOTHING CHANGED"); return; }
        changed(); save_close(); say("INSTRUMENT LOADED");
        return;
    }
    if (!sv_confirm && il_list[sl].used) { sv_confirm = 1; dirty = 1; return; }
    sv_busy = 1; draw();
    int rc = inst_lib_write(sl, il_inst);
    sv_busy = 0; sv_confirm = 0; dirty = 1;
    if (rc == SAVE_OK) { save_close(); say("INSTRUMENT SAVED"); return; }
    inst_lib_scan(il_list);
    say("SAVE FAILED: THE LAST SAVE STANDS");
}
static void del_go(void)                /* REC: a filled slot deleted (asks first) */
{
    if (!sv_rows()) return;
    int sl = sv_slot(), used = sv_inst ? il_list[sl].used : sv_list[sl].used;
    if (!used) { say("EMPTY: NOTHING TO DELETE"); return; }
    if (!sv_inst && sv_demo && sl == SAVE_DEMO_SLOT) { say("BUILT IN: SAVE OVER IT TO REPLACE IT"); return; }
    if (!sv_del) { sv_del = 1; sv_confirm = 0; dirty = 1; return; }
    sv_del = 0; sv_busy = 1; draw();
    int rc = sv_inst ? inst_lib_delete(sl) : save_delete(sl);
    sv_busy = 0; dirty = 1;
    if (sv_inst) {                      /* (the list again: a LOAD list loses the row) */
        int cur = sv_cur;
        inst_open(sv_load);
        sv_cur = sv_rows() ? (cur < sv_rows() ? cur : sv_rows() - 1) : 0;
        if (sv_load) il_peek();
    } else { sv_scan(); sv_rows_make(); }   /* (an old slot deleted: its row goes) */
    say(rc == SAVE_OK ? "DELETED" : "DELETE FAILED");
}
static void save_go(void)               /* SEL or SAVE */
{
    if (sv_del) { del_go(); return; }
    if (sv_inst) { inst_go(); return; }
    if (sv_load) { load_go(); return; }
    if (!sv_confirm && sv_list[sv_slot()].used) { sv_confirm = 1; dirty = 1; return; }
    sv_busy = 1; draw();
    int rc = save_write(sv_slot());
    sv_busy = 0; sv_confirm = 0; dirty = 1;
    if (rc == SAVE_OK) { unsaved = 0; settings_write(); say("SAVED"); save_close(); return; }   /* (the settings' record
                                                                                                  * rides along: ptfm's) */
    sv_scan();
    say(rc == SAVE_E_BIG ? "TOO BIG FOR A SLOT: NOT SAVED" : "SAVE FAILED: THE LAST SAVE STANDS");
}
static uint8_t save_shift;              /* SEL or the pad's SHIFT held as SAVE went down */
static void save_tap(int held)          /* SAVE: the projects; with SEL / SHIFT in the instrument views: the instruments */
{
    if (save_shift && (view == V_INST || view == V_MODS)) inst_open(held);
    else save_open(held);
    save_shift = 0;
}
static void save_move(int d)
{
    if (sv_confirm || sv_del || sv_busy || !sv_rows()) return;
    sv_cur = sv_cur + d < 0 ? 0 : sv_cur + d >= sv_rows() ? sv_rows() - 1 : sv_cur + d;
    if (sv_inst && sv_load) il_peek();
    dirty = 1;
}
static void save_back(void)
{
    if (sv_busy) return;
    if (sv_confirm || sv_del) { sv_confirm = sv_del = 0; dirty = 1; }
    else if (prev_on) prev_request(2);
    else save_close();
}
static void save_input(void)
{
    if (sv_pending) { if (pv.mode == PM_STOP) load_now(); return; }
    if (prev_pending) {
        if (pv.mode != PM_STOP) return;
        int what = prev_pending;
        prev_step();
        if (what == 1) prev_hear_now(); else prev_end_now();
        return;
    }
    if (in.knob[K_SELECT]) save_move(in.knob[K_SELECT]);
    uint32_t pressed = in.buttons & ~last.buttons, released = last.buttons & ~in.buttons;
    for (int b = 0; b < B_COUNT; b++) {
        if (released & (1u << b)) btn_used[b] = 0;
        if (!(pressed & (1u << b))) continue;
        btn_used[b] = 1;                /* (no tap at its release, should the list close first) */
        if (b == B_SEL || b == B_SAVE) save_go();
        else if (b == B_REC) del_go();
        else if (b == B_PLAY && sv_load && !sv_inst) prev_hear();
        else if (b == B_HOME) save_back();
        else if (b == B_OCTM || b == B_OCTP) { octave = clampi(octave + (b == B_OCTP ? 1 : -1), 0, 7); dirty = 1; }
        if (!sv_open) return;
    }
    /* the keys: the pad's places move and pick (with the pad on); in the instruments' LOAD list the others play
     * the one highlighted (not loaded); never a note into the project */
    uint32_t kdown = in.notes & ~last.notes, kup = last.notes & ~in.notes;
    int nav = !sv_inst || !sv_load || pad_on();
    if (aud_note >= 0 && kup) {
        for (int n = 0; n < 27; n++) if ((kup >> n & 1) && key_note(n) == aud_note) { player_audition(0, aud_note, 0); aud_note = -1; break; }
    }
    for (int n = 0; n < 27; n++) {
        if (!(kdown & (1u << n))) continue;
        plat_pad_click(pv.mode == PM_STOP ? settings.pad_click : 0);   /* (a key there is a button or an audition: it clicks) */
        if (n == KEY_MODE) { pad_switch(); continue; }
        int pr = pad_role(n), place = pr == PK_UP || pr == PK_DOWN || pr == PK_EDIT || pr == PK_OPTION || (!wide() && n == 8);
        if (sv_inst && sv_load && !(nav && place)) {
            if (il_prev_ok) { player_audition(&il_prev, key_note(n), 1); aud_note = key_note(n); }
            continue;
        }
        if (pr == PK_UP || (!wide() && n == 8)) save_move(-1);
        else if (pr == PK_DOWN) save_move(1);
        else if (pr == PK_EDIT) save_go();
        else if (pr == PK_OPTION) save_back();
        else if (pr == PK_PLAY && sv_load && !sv_inst) prev_hear();
        if (!sv_open) return;
    }
    uint32_t pdown = in.pad & ~last.pad;   /* (the input's own pad: always the places) */
    for (int b = 0; b < PAD_COUNT; b++) {
        if (!(pdown >> b & 1)) continue;
        plat_pad_click(pv.mode == PM_STOP ? settings.pad_click : 0);   /* (the places click as a key's would) */
        if (b == PAD_UP) save_move(-1);
        else if (b == PAD_DOWN) save_move(1);
        else if (b == PAD_EDIT) save_go();
        else if (b == PAD_OPTION) save_back();
        else if (b == PAD_PLAY && sv_load && !sv_inst) prev_hear();
        if (!sv_open) return;
    }
}

/* ---- KEYS: CHORD (PLAN's CHORDS, step 3) ----
 * The chord in force on the cursor's track: the row's own CHD / ADD (the phrase view; row the one the key
 * writes to), else the track's last (what it last played a chord from), else none. 1: the row's, 2: the
 * track's last, 0: none -- single notes. out is the commands, compacted. */
static f8_fx_t keys_last[3] = { { FX_CRD, 0 } };   /* the chord KEYS: CHORD falls back on (keys_chord_of) */
static uint8_t keys_last_set;           /* 1: keys_last is a row's (else MIDI OUT's CRD 00, HYPERSYN's CHORD) */
static int keys_last_phrase = -1;       /* the phrase it was seen in (HYPERSYN takes it there only) */
static int keys_chord_of(int row, f8_fx_t *out)
{
    memset(out, 0, 3 * sizeof *out);
    if (view == V_CHORDS) {             /* the CHORDS page: the keys play the chord shown, in either notes mode --
                                         * it is heard while it is edited (and never written: 1, the row's own) */
        if (pad_on()) return 0;
        out[0].cmd = FX_CRD; out[0].val = (uint8_t)ch_num;
        return 1;
    }
    if (keys_mode != KM_CHORD || !keys_chord_ok()) return 0;
    int p = cur_phrase();
    if (view == V_PHRASE && p != F8_NONE && row >= 0 && chord_cmds(prj.phrases[p].s[row].fx, out) > 0) {
        memcpy(keys_last, out, sizeof keys_last);   /* (the row's chord: the one the next empty row's key writes) */
        keys_last_set = 1; keys_last_phrase = p;
        return 1;
    }
    if (chord_cmds(pv.last_chd[cur_track], out) > 0) return 2;
    /* none on the row, none played yet on the track: the last chord the keys wrote or saw (bank chord 00 at
     * first) -- on MIDI OUT, which has no chord of its own. (HYPERSYN plays its CHORD with no CRD: a key there
     * is that chord already, and nothing need be written.) It played the root alone, and wrote nothing */
    int i = cur_inst();
    if (i >= 0 && i < F8_INSTS && prj.insts[i].type == IT_MIDIOUT) { memcpy(out, keys_last, 3 * sizeof *out); return 2; }
    /* HYPERSYN: the chord it plays with none named -- its CHORD -- written as CRD (else the last one seen on this
     * phrase's rows: a new phrase starts from the instrument's CHORD), so the
     * row carries it, and the phrase plays the same chords on a MIDI OUT (it wrote nothing: on MIDI OUT, single
     * notes) */
    if (i >= 0 && i < F8_INSTS && prj.insts[i].type == IT_HYPERSYN) {
        int here = 0;                   /* (the last seen, if a row of this phrase still has it) */
        if (keys_last_set && keys_last_phrase == p && p != F8_NONE)
            for (int r = 0; r < F8_STEPS && !here; r++) {
                f8_fx_t c[3];
                here = chord_cmds(prj.phrases[p].s[r].fx, c) > 0 && !memcmp(c, keys_last, sizeof c);
            }
        if (here) memcpy(out, keys_last, 3 * sizeof *out);
        else { memset(out, 0, 3 * sizeof *out); out[0].cmd = FX_CRD; out[0].val = prj.insts[i].p[HP_CHORD] % F8_CHORDS; }
        return 2;
    }
    return 0;
}
/* what the player plays a key (and a MIDI IN note on the cursor's track) as: kept current every poll, and set
 * again for the row a key is about to write */
static void keys_chord_push(int row)
{
    f8_fx_t fx[3];
    player_keys_chord(cur_track, keys_chord_of(row, fx) ? fx : NULL);
}
/* A note written in KEYS: CHORD on a row with no chord of its own: the chord heard (the track's last) goes in
 * the free FX lanes, in order, so the step plays what was heard. All of it or none: with too few lanes free the
 * root alone is written, and it says so. */
static void keys_chord_write(f8_step_t *s, const f8_fx_t *fx)
{
    int need = 0, avail = 0;
    for (int k = 0; k < 3; k++) { need += fx[k].cmd != FX_NONE; avail += s->fx[k].cmd == FX_NONE; }
    if (!need) return;
    if (avail < need) { say("NO FREE FX"); return; }
    for (int k = 0, i = 0; k < 3 && i < need; k++) if (s->fx[k].cmd == FX_NONE) s->fx[k] = fx[i++];
}

/* The instrument a note takes when nothing above it on the phrase names one: the most recent instrument written
 * (last_inst), else the track's own -- whichever EXISTS. None: -1, and the note is written without one. No
 * instrument is ever made for a note: they are made by TYPE, MAKE KIT and SEL SEL on an empty I cell only (a key,
 * a MIDI note and a preview each made a WAVSYNTH where the slot was empty -- instruments nobody asked for). */
static int note_inst(void)
{
    if (last_inst >= 0 && last_inst < F8_INSTS && prj.insts[last_inst].type != IT_NONE) return last_inst;
    int i = track_inst();
    return i >= 0 && i < F8_INSTS && prj.insts[i].type != IT_NONE ? i : -1;
}
/* The rest key's delete: the row's note and its instrument out (its velocity and commands stay). A typed phrase names
 * its instrument on its first note only, the rows below taking it from there: the next note that did gets the number,
 * so what is deleted is this row and the others sound as they did. */
static void step_rest(int p, int row)
{
    f8_step_t *s = prj.phrases[p].s;
    const uint8_t inst = s[row].inst;
    s[row].note = s[row].inst = F8_NONE;
    if (inst == F8_NONE) return;
    for (int r = row + 1; r < F8_STEPS && s[r].inst == F8_NONE; r++)
        if (s[r].note < F8_NOTE_OFF) { s[r].inst = inst; return; }
}
/* PERFORMANCE: an effect's key let go -- or the mode ended with it held */
static void perf_key_up(int n)
{
    if (n == 0) perf_save_armed = 0;            /* (let go before the half second: nothing saved) */
    if (!perf_key(n)) return;
    if (PERF_KEYS[n].bit) player_perf(perf_key_tr[n], PERF_KEYS[n].bit, 0);
    else if (PERF_KEYS[n].rt) player_perf_retrig(perf_key_tr[n], PERF_KEYS[n].rt, 0);
    perf_held &= ~(1u << (n & 31));
    perf_rec_key(n, 0);                             /* (PERF REC: the release -- after the effect is
                                                     * off, so a send's command carries its value back) */
}
/* The mode on or off. On, the pad is off: every key is an effect's (the keys' switch alone brings the pad back to
 * navigate). Off, the effects still held let go, as their keys do, and the keys are what they were. */
static void perf_toggle(void)
{
    static uint8_t keys_was;
    if (!perf_on) {
        keys_was = keys_mode;
        keys_mode = KM_NOTES;
        player_snap_save();             /* (the state as the mode was entered, saved at once: RECALL always has
                                         * somewhere safe to go back to) */
    } else {
        for (int n = 0; n < 27; n++) if (perf_held >> n & 1) perf_key_up(n);
        player_perf_off();
        keys_mode = keys_was;
    }
    perf_on = !perf_on;
    perf_save_armed = 0; perf_held = 0; perf_rec = 0;
    memset(pad_held, 0, sizeof pad_held);
    arrow_key = -1;
    say(perf_on ? "PERFORMANCE ON" : "PERFORMANCE OFF");
}
/* the pad's SHIFT held. (PERFORMANCE mode has the pad off: SHIFT is then its place on the keys, so the pairs that
 * work outside it work in it) */
static int shift_held(void)
{
    int shift = pad_held[PK_SHIFT];
    if (perf_on) for (int k = 0; k < 25; k++) shift |= (in.notes >> k & 1) && pad_role(k) == PK_SHIFT;
    return shift;
}
/* ... and it is SHIFT, not its effect: nothing of it in the take */
static void shift_used(void)
{
    if (perf_on) for (int k = 0; k < 25; k++) if ((in.notes >> k & 1) && pad_role(k) == PK_SHIFT) perf_rec_drop(k);
}
/* SHIFT + REC on any page, and REC held in PHRASE or the mode: recording on / off -- the effects' in PERFORMANCE mode,
 * else the keys' and MIDI IN's */
static void rec_switch(void)
{
    if (!perf_on) { rec_toggle(); return; }
    perf_rec = !perf_rec;
    say(perf_rec ? "PERF REC: EFFECTS WRITE TO THE ROW" : "PERF REC OFF");
    dirty = 1;
}
static void key(int n, int down)
{
    /* SETTINGS' PAD CLICK: the two button keys (the keyboard's switch, the rest) click as the pad's keys do:
     * at the SETTINGS' level, only while the song is stopped (a click in the music would be a metronome). */
    if (down && (n == KEY_MODE || n == KEY_REST)) plat_pad_click(pv.mode == PM_STOP ? settings.pad_click : 0);
    if (n == KEY_MODE) {                /* (always: never a note) */
        /* SHIFT (the pad's) or SEL held: PERFORMANCE mode on / off, on every page (the user's ask, 2026-12-28: in PHRASE
         * it was REC's, now SHIFT + REC). SEL then does not act on its release */
        int sel = (in.buttons >> B_SEL) & 1;
        if (down && (shift_held() || sel)) {
            if (sel) btn_used[B_SEL] = 1; else shift_used();
            perf_toggle();
        }
        else if (down) pad_switch();
        return;
    }
    if (pad_key(n, down)) return;
    /* PERFORMANCE mode (perf_toggle): the keys are performance controls, not notes -- PERF_KEYS, in groups: the
     * snapshot, the sends, the pitch, the track, the filter, what follows the beat, the retrigs. The effects act on
     * the track the cursor is on (the filter's on the mix), so the performer navigates as usual and the keys perform
     * on it -- and each key's track is remembered at its press, so moving the cursor mid-hold cannot strand the
     * effect. */
    if (perf_on && !pad_here(n)) {
        if (down) {
            const uint32_t b = perf_key(n) ? PERF_KEYS[n].bit : 0;
            const uint8_t rt = perf_key(n) ? PERF_KEYS[n].rt : 0;
            switch (n) {
            case 0:                                    /* the bottom left key: the snapshot SAVED, held half a
                                                       * second (ui_poll) -- a press that lets go first saves
                                                       * nothing, so it cannot be done by accident */
                perf_save_t = plat_ms(); perf_save_armed = 1; perf_held |= 1u;
                break;
            case 1:                                    /* OP1, the left black key: the snapshot back (the mode's
                                                       * own entry saved it, and OCT- + OCT+ saves over it) */
                if (player_snap_has()) { player_snap_load(); changed(); say("SNAPSHOT RECALLED"); }   /* (it rewrites the song) */
                else say("NO SNAPSHOT");
                break;
            }
            if (b) { perf_key_tr[n & 31] = (uint8_t)cur_track; player_perf(cur_track, b, 1); perf_held |= 1u << n; }
            else if (rt) { perf_key_tr[n & 31] = (uint8_t)cur_track; player_perf_retrig(cur_track, rt, 1); perf_held |= 1u << n; }
            perf_rec_key(n, 1);                             /* (PERF REC: the press into the row) */
        } else {
            perf_key_up(n);
        }
        return;
    }
    /* SONG and CHAIN: the rest key is a track's mute (the cursor's track -- the chain page's is its own: mute is the
     * track's, not the phrase's -- it goes, comes back on the next press), and with the pad's SHIFT held its solo:
     * the pad's chords for them (OPTION, then SHIFT; OPTION + PLAY) without the chord, under the hand that plays
     * the keys. (A rest is the keys' delete in PHRASE; here nothing is written.) */
    if (view == V_SONG && n == KEY_REST && !(pad_on() && pad_held[PK_SHIFT])) {
        /* SONG: a rest -- a chain of blank phrases in the cell (gray, as the M8's), then down a row, as
         * PHRASE's rest clears a step and moves on (the user's ask, 2026-12-07: "REST inserts an empty chain on
         * song so that stopping a track feels like a rest insert"). The track's mute is the pad's chord now. */
        if (down) {
            /* The M8's way to keep a silent track in step: a chain of empty phrases, as many as the chains beside
             * it on the row play (the longest), or 4 where nothing is beside it. One blank phrase serves every row
             * of it, and every rest of that length is the same chain; CHAIN edits it. */
            int len = 0;
            for (int t = 0; t < F8_TRACKS; t++) {
                int o = prj.song[song_row][t];
                if (t == cur_track || o == F8_NONE) continue;
                int l = model_chain_len(o);
                if (l > len) len = l;
            }
            if (!len) len = 4;
            int c = model_rest_chain(len);              /* (the rest chain of that length already made, if any) */
            if (c < 0) { say("NO FREE CHAIN OR PHRASE"); return; }
            prj.song[song_row][cur_track] = (uint8_t)c; last_chain = c;
            move_row(1);
            changed();
        }
        return;
    }
    if (view == V_CHAIN && n == KEY_REST && !(pad_on() && pad_held[PK_SHIFT])) {
        /* CHAIN: a rest -- the row's phrase taken out (the phrase itself kept: another row may play it), then down a
         * row, as PHRASE's rest clears a step and moves on (the user's ask, 2026-12-07). The chain ends there. */
        if (down) {
            int c = cur_chain();
            if (c == F8_NONE) return;
            prj.chains[c].phrase[chain_row] = F8_NONE;
            move_row(1);
            changed();
        }
        return;
    }
    if ((view == V_SONG || view == V_CHAIN) && n == KEY_REST) {
        if (down) { if (pad_on() && pad_held[PK_SHIFT]) chord_solo(0); else chord_mute(0); }
        return;
    }
    if (n == KEY_REST && view != V_PHRASE) return;   /* (the rest key is never a note: where it has no job it is silent) */
    int note = key_note(n);

    /* The pool: a key plays the highlighted instrument (the M8's PLAY there), its release below. An empty slot is
     * silent: nothing is made in it, as the other pages' keys would. (Keys used to pick an instrument by pitch,
     * C-3 the first: a cursor that jumped with every note, and nothing heard.) */
    if (view == V_INST_POOL && down) {
        if (prj.insts[inst_num].type == IT_NONE) return;
        player_preview(inst_num, note, 1);
        preview_note = note;
        return;
    }

    if (!down) {
        if (preview_note == note) { player_preview(cur_inst(), note, 0); preview_note = -1; }
        return;
    }
    int p = cur_phrase();
    /* Live: the phrase shown playing on the cursor's track (no switch: playing is live, stopped is the cursor's): the key goes to the step heard (the player's place
     * less the output's delay), rounded to the nearest; the cursor goes there. A step the player has not reached
     * yet is not sounded now (it plays it in a moment). */
    int live = -1, ahead = 0;
    live = live_row(&ahead);           /* (the phrase shown playing: where it plays; stopped, -1: the cursor's) */
    int row = live >= 0 ? live : ph_row;
    f8_fx_t kc[3];
    int kc_src = keys_chord_of(row, kc);   /* (before the row is written: a chord it has not got is the last's) */
    keys_chord_push(row);
    if (view == V_PHRASE && n == KEY_REST) {   /* a rest: the step cleared (both key modes, and REC
                                                 * off too -- the user's ask, 2026-12-01: REC off stops the keys
                                                 * writing notes, not the delete key; then at the cursor's row, as
                                                 * LIVE REC writes nothing). No phrase yet: nothing to clear, and
                                                 * never a note */
        if (p == F8_NONE) return;
        if (!rec_on) row = ph_row;
        step_rest(p, row);
        ph_row = live >= 0 && rec_on ? row : (ph_row + 1) & 15;
        changed();
        return;
    }
    /* REC off (REC held in PHRASE switches it): the keys only sound, nothing written and the cursor left where it
     * is -- the I column's keys their instrument, a note key the row's instrument at its note (the rest key still
     * clears, above). LIVE REC writes nothing either. The sound is the one REC on makes: the same instrument, the
     * note as it would be written (its scale), and stopped, the track's own voice (its transpose, the instrument's
     * table) -- a sliced SAMPLER's note is its slice, so any of them left out played another drum. */
    int demo = view == V_PHRASE && p != F8_NONE && !rec_on;
    if (demo && !pad_here(n)) {
        if (n == KEY_REST) return;
        f8_step_t *s = &prj.phrases[p].s[row];
        int i = -1, nn = note;
        if (ph_col == 2 && key_slot(n) >= 0 && prj.insts[key_slot(n)].type != IT_NONE) {
            i = key_slot(n);
            nn = s->note < F8_NOTE_OFF ? s->note : last_note;   /* (the pitch it would be written at) */
        } else if (ph_col == 2 && key_slot(n) < 0) return;
        else nn = note_entry(p, row, note, &i);   /* (the note column, or an empty slot's key: a note) */
        if (i < 0 || prj.insts[i].type == IT_NONE) { say("NO INSTRUMENT"); return; }
        if (pv.mode == PM_STOP) player_preview_on_track(cur_track, i, nn);
        else player_preview(i, nn, 1);  /* (a step still ahead too: nothing written, so the player will not play it) */
        preview_note = note;
        return;
    }
    /* The I column: a key is an instrument of the bank (key16), not a note -- a kit made by MAKE KIT, or any bank
     * of patches, played into the track. The row takes the instrument; a row with no note takes the last one (an
     * instrument alone plays nothing; a note or an OFF already there stays). Heard, then the cursor down. */
    /* An empty slot's key is a note, the cursor's column notwithstanding: written in the note column, the row's
     * instrument left to inherit, nothing made (it wrote the empty slot's number into the row: a silent step) */
    int slot_note = view == V_PHRASE && p != F8_NONE && ph_col == 2 && key_slot(n) >= 0 &&
                    prj.insts[key_slot(n)].type == IT_NONE;
    if (view == V_PHRASE && p != F8_NONE && ph_col == 2 && key_slot(n) >= 0 && !slot_note) {
        f8_step_t *s = &prj.phrases[p].s[row];
        int i = key_slot(n);            /* (the KEYS block's, or the bank of the instrument the row plays) */
        s->inst = (uint8_t)i; last_inst = i; inst_picked = 1;
        if (s->note == F8_NONE) s->note = (uint8_t)last_note;
        changed();
        int nn = s->note < F8_NOTE_OFF ? s->note : last_note;
        if (prj.insts[i].type == IT_NONE) {
            char t[20];
            strcpy(t, "INST "); strcat(t, hex2(i)); strcat(t, " - EMPTY");
            say(t);
            preview_note = -1;
        } else {
            if (pv.mode == PM_STOP) player_preview_on_track(cur_track, i, nn);
            else if (!ahead) player_preview(i, nn, 1);
            preview_note = ahead ? -1 : note;   /* (released by its key; the voice, not the pitch) */
        }
        ph_row = live >= 0 ? row : (ph_row + 1) & 15;
        return;
    }
    if (view == V_PHRASE && p != F8_NONE && ph_col == 2 && !pad_here(n) && !slot_note) return;   /* (the I column's other keys:
                                                                                   * the gaps and the dead keys
                                                                                   * among the pad's, or past x0-xF
                                                                                   * -- nothing written) */
    if (view == V_PHRASE && p != F8_NONE && pad_on() && ph_col >= 3 && !pad_here(n)) return;   /* (the pad on, the cursor
                                                 * in an FX column: a note key has no note to give the cell -- it
                                                 * wrote one into the row's note column, under the cursor's back) */
    if (view == V_PHRASE && p != F8_NONE && (!pad_here(n) || slot_note)) {   /* (the pad's own keys never write: they
                                                 * navigate -- but in the I column they are the bank's slots) */
        f8_step_t *s = &prj.phrases[p].s[row];
        int nn = note_entry(p, row, note, NULL);   /* (the scale the note will take, as it is written) */
        s->note = (uint8_t)nn;
        last_note = nn;
        if (kc_src == 2) keys_chord_write(s, kc);   /* (KEYS: CHORD: the step plays what was heard) */
        int inst = -1;
        for (int r = row; r >= 0 && inst < 0; r--) if (prj.phrases[p].s[r].inst != F8_NONE) inst = prj.phrases[p].s[r].inst & 0x7F;
        if (inst < 0 && slot_note) {    /* (an empty slot's note: none above it -- none made, the row has none) */
            changed();
            preview_note = -1;
            ph_row = live >= 0 ? row : (ph_row + 1) & 15;
            return;
        }
        if (inst < 0) {                 /* none above: the most recent instrument written, if it exists */
            int i = note_inst();
            if (i < 0) {                /* (none at all: the note alone, nothing made) */
                say("NO INSTRUMENT");
                changed();
                preview_note = -1;
                ph_row = live >= 0 ? row : (ph_row + 1) & 15;
                return;
            }
            s->inst = (uint8_t)i;
            last_inst = i;
            inst = i;
        }
        changed();
        if (pv.mode == PM_STOP) player_preview_on_track(cur_track, inst, nn);
        else if (!ahead) player_preview(inst, nn, 1);
        preview_note = ahead ? -1 : note;
        ph_row = live >= 0 ? row : (ph_row + 1) & 15;   /* (live: the cursor where it went) */
        return;
    }
    int inst = cur_inst();
    if (prj.insts[inst].type == IT_NONE) { say("NO INSTRUMENT"); return; }   /* (a preview makes none) */
    player_preview(inst, note, 1);
    preview_note = note;
}

/* Where a note played NOW lands in the phrase that is playing on the cursor's track: the player's step plus the
 * part of the step in hand, less the output's own delay, rounded to the nearest step -- so what is recorded is
 * the step the player is HEARING, not the one it has reached. -1 when nothing is playing to write into.
 * (`ahead` says the note belongs to a step the player has not reached yet.) With `late`, the step under way instead
 * of the nearest, and in *late the ticks into it (REC DEL/KIL writes them as the DEL). */
static int live_row(int *ahead) { return live_at(ahead, 0); }
static int live_at(int *ahead, int *late)
{
    int p = cur_phrase();
    *ahead = 0;
    if (!(view == V_PHRASE && p != F8_NONE && pv.mode != PM_STOP && pv.playing[cur_track] &&
          pv.phrase[cur_track] == p)) return -1;
    int st = pv.step_ticks[cur_track] ? pv.step_ticks[cur_track] : 1;
    uint32_t tf = pv.tick_frames_q8 ? pv.tick_frames_q8 : 256;
    int32_t lat_q8 = (int32_t)(((uint32_t)plat_out_delay() << 16) / tf);   /* ticks, Q8 */
    int32_t rel = pv.tick_in_step[cur_track] * 256 + pv.tick_frac - lat_q8 + (late ? 128 : st * 128);   /* (+ half a
                                         * step, or half a tick: rounds) */
    int32_t span = st * 256, idx = rel >= 0 ? rel / span : -((-rel + span - 1) / span);
    *ahead = idx > 0;
    if (late) *late = (int)((rel - idx * span) >> 8);
    return (pv.step[cur_track] + idx) & 15;
}

/* MIDI IN's note recorder (app.c's poll). The M8 wants the phrase view showing the playing phrase -- which is
 * LIVE REC's own condition -- so a recorded note lands on the same row a key would, through the same helper.
 * Recording does not sound the note: the sound module already did. */
static int rec_row = -1, rec_phr, rec_ms, rec_note;   /* what is being held, for REC DEL/KIL */
static void rec_fx(f8_step_t *s, int cmd, int val)   /* REC DEL/KIL: cmd in the row at val, in the column that has it or
                                         * the first free one (none: not written); val 0: taken out */
{
    int at = -1;
    for (int k = 2; k >= 0; k--) if (!s->fx[k].cmd) at = k;
    for (int k = 2; k >= 0; k--) if (s->fx[k].cmd == cmd) at = k;
    if (at < 0) return;
    if (val) { s->fx[at].cmd = (uint8_t)cmd; s->fx[at].val = (uint8_t)val; }
    else if (s->fx[at].cmd == cmd) { s->fx[at].cmd = FX_NONE; s->fx[at].val = 0; }
}
static void midi_record_note(int chan, int note, int vel, int on)
{
    int ahead = 0, row;
    if (!prj.midi_rec_chan || prj.midi_rec_chan != chan) return;
    int p = cur_phrase();
    if (p == F8_NONE) return;
    if (on) {
        if (!rec_on) return;            /* (REC off: nothing writes, MIDI IN's notes no more than the keys') */
        int late = 0;
        row = prj.midi_rec_del ? live_at(&ahead, &late) : live_row(&ahead);
        if (row < 0) return;
        if (late) {                     /* (its columns full, no DEL to be had: the nearest step, as without) */
            const f8_fx_t *x = prj.phrases[p].s[row].fx;
            int room = 0;
            for (int k = 0; k < 3; k++) room |= !x[k].cmd || x[k].cmd == FX_DEL;
            if (!room) { late = 0; row = live_row(&ahead); }
        }
        f8_step_t *s = &prj.phrases[p].s[row];
        f8_fx_t kc[3];
        int kc_src = keys_chord_of(row, kc);   /* (KEYS: CHORD: a note in is a root, as a key's) */
        s->note = (uint8_t)note_entry(p, row, note, NULL);   /* (the scale the note will take, as it is written) */
        if (kc_src == 2) keys_chord_write(s, kc);
        if (prj.midi_rec_vel) s->vel = (uint8_t)(vel & 0x7F);   /* (LIVE REC never writes velocity: a recorded
                                                                 * note would otherwise be accent-less) */
        if (s->inst == F8_NONE) {
            int inst = -1;
            for (int r = row; r >= 0 && inst < 0; r--)
                if (prj.phrases[p].s[r].inst != F8_NONE) inst = prj.phrases[p].s[r].inst & 0x7F;
            if (inst < 0) inst = note_inst();   /* (none above: the most recent written; none at all: none made) */
            if (inst >= 0) s->inst = (uint8_t)inst;
        }
        if (prj.midi_rec_del) { rec_fx(s, FX_KIL, 0); rec_fx(s, FX_DEL, late); }   /* (an earlier take's go) */
        last_note = s->note;
        rec_row = row; rec_phr = p; rec_ms = (int)plat_ms(); rec_note = note;   /* (rec_note the MIDI's: its release matches it) */
        changed();
        return;
    }
    /* the note let go. REC DEL/KIL writes a note as it was played: DEL, the ticks it came after its step (above, as
     * it came), and KIL, the ticks it was held -- KIL counts from the note, after the DEL. Longer than KIL can say:
     * none, and the note rings to the next. (The M8 documents the two commands, not the rule it records them by.) */
    if (rec_row < 0 || note != rec_note) return;
    if (prj.midi_rec_del) {
        uint32_t tf = pv.tick_frames_q8 >> 8, held = plat_ms() - (uint32_t)rec_ms;
        if (tf && held < 60000u) {
            uint32_t ticks = (held * (PLAT_RATE / 100u) / 10u + tf / 2u) / tf;
            if (!ticks) ticks = 1;
            if (ticks <= 255u) rec_fx(&prj.phrases[rec_phr].s[rec_row], FX_KIL, (int)ticks);
        }
        changed();
    }
    rec_note = 0; rec_row = -1;
}
void ui_midi_record_note(int chan, int note, int vel, int on) { midi_record_note(chan, note, vel, on); }
/* a CC on its way in (app.c): OPTION held, it is learned onto the cursor's setting; else, on CONTROL MAP CH, it
 * moves every byte mapped to it. (With CONTROL MAP CH off, the first CC learned sets it to its own channel.) */
void ui_midi_cc(int chan, int cc, int val)
{
    if (opt_held() && knob_page(view) && view != V_SETTINGS) {
        if (!prj.midi_map_chan) prj.midi_map_chan = (uint8_t)chan;
        if (chan != prj.midi_map_chan) return;
        build_fields();
        int *fc = field_cursor();
        uint32_t off;
        if (*fc >= nfields || !map_target(&fields[*fc], &off)) { say("THIS SETTING CANNOT BE MAPPED"); return; }
        const field_t *f = &fields[*fc];
        int i = map_find(off);
        if (i < 0) {
            if (prj.n_maps >= F8_MAPS) { say("MAPPINGS FULL (128)"); return; }
            i = prj.n_maps++;
        }
        f8_map_t *m = &prj.maps[i];
        int sg = f->kind == FK_SHEX;
        int lo = sg ? -128 : f->lo, hi = sg ? 127 : f->hi;
        if (f->kind == FK_DEC || f->kind == FK_HEX) { if (lo < 0) lo = 0; if (hi > 255) hi = 255; }
        m->cc = (uint8_t)((cc & 0x7F) | (sg ? F8_MAP_SIGNED : 0));
        m->lo = m->flo = (uint8_t)lo; m->hi = m->fhi = (uint8_t)hi;
        m->off[0] = (uint8_t)off; m->off[1] = (uint8_t)(off >> 8); m->off[2] = (uint8_t)(off >> 16);
        unsaved++; dirty = 1;
        char t[40];
        strcpy(t, "CC "); strcat(t, dec(cc)); strcat(t, " -> "); strncat(t, map_name(off), 28);
        say(t);
        return;
    }
    if (!prj.midi_map_chan || chan != prj.midi_map_chan) return;
    int hit = 0;
    for (int i = 0; i < prj.n_maps; i++) {
        const f8_map_t *m = &prj.maps[i];
        if ((m->cc & 0x7F) != cc) continue;
        uint32_t off = map_off(m);
        if (off >= (uint32_t)((const uint8_t *)prj.maps - (const uint8_t *)&prj)) continue;
        int lo = map_v(m, m->lo), hi = map_v(m, m->hi), flo = map_v(m, m->flo), fhi = map_v(m, m->fhi);
        int v = lo + ((hi - lo) * val + (hi >= lo ? 63 : -63)) / 127;
        v = clampi(v, flo < fhi ? flo : fhi, flo < fhi ? fhi : flo);
        uint8_t *p = (uint8_t *)&prj + off;
        if (*p == (uint8_t)v) continue;
        *p = (uint8_t)v;
        hit = 1;
        const uint8_t *ib = (const uint8_t *)prj.insts;
        if (p >= ib && p < ib + sizeof prj.insts) player_inst_changed((int)((p - ib) / sizeof prj.insts[0]));
    }
    if (hit) { unsaved++; dirty = 1; }
}


/* ---- the input ---- */
static void knob(int k, int steps, int coarse)
{
    if (!steps) return;
    /* the pad's EDIT held: ALG and SELECT edit, as EDIT + the arrows do -- ALG LEFT / RIGHT's small step, SELECT
     * UP / DOWN's big one (they moved the cursor whatever was held) */
    if (pad_on() && pad_held[PK_EDIT] && (k == K_ALG || k == K_SELECT)) {
        pad_edit_used = 1;
        edit_value(steps, k == K_SELECT);
        dirty = 1;
        return;
    }
    /* The mixer: K1 and K2 edit the value AT THE CURSOR, as they do on every other page, so all fifteen cells
     * are reachable -- the tracks, the sends and the master's block alike. (They used to be the bank's four
     * tracks wherever the cursor was, and they moved the cursor onto one: the seven cells below the tracks
     * could not be changed at all, and any click pulled the cursor back up.) K3 restarts the meters' peak, K4 is
     * the tempo, PRESETS the track; the arrows and SELECT walk the grid. */
    if (knob_page(view) && k >= K_K1 && k <= K_K4) {   /* K1 the cursor's field, K2-K4 the next three (knob_field) */
        build_fields();
        int f = knob_field(k - K_K1);
        if (f >= 0) {
            field_t *fl = &fields[f];
            if (fl->p == &new_go || fl->p == &kit_go || fl->p == &erase_go || fl->p == &about_go) return;   /* (triggers:
                                                                 * SEL's, never a knob's) */
            int d = steps;              /* SEL held: the bigger step, by the field's kind */
            if (coarse) d *= fl->kind == FK_HEX || fl->kind == FK_SHEX ? 16 : fl->kind == FK_U16 || fl->kind == FK_CDB ? 10
                           : fl->kind == FK_HZ ? 8 : fl->kind == FK_CENTS ? 100 : 1;
            if (view == V_SETTINGS) settings_edit(fl, d); else if (view == V_THEME) theme_edit(fl, d); else field_edit(fl, d);
        }
        dirty = 1;
        return;
    }
    if (view == V_MIXER) {
        if (k == K_ALG) { for (int i = 0; i < (steps < 0 ? -steps : steps); i++) mixer_move(steps > 0 ? 1 : -1, 1); }
        else if (k == K_SELECT) { for (int i = 0; i < (steps < 0 ? -steps : steps); i++) mixer_move(steps > 0 ? 1 : -1, 0); }
        else if (k == K_PRESETS) presets_track(steps);
        dirty = 1;
        return;
    }
    if (view == V_FX && k == K_ALG) {     /* ALG walks the three sends (held still at either end); SELECT and the
                                             arrows keep their usual meaning here, the rows, as on every field page */
        int n = (int)fx_sel + (steps > 0 ? 1 : -1);
        if (n < 0) n = 0;
        if (n >= FXE_COUNT) n = FXE_COUNT - 1;
        fx_sel = (uint8_t)n;
        dirty = 1;
        return;
    }
    /* EQ: ALG walks the three bands (held at either end), as on the effects' page; SELECT and K1-K4 keep their
     * meaning, the rows and the values. (This once read PK_UP / PK_DOWN -- the pad's enum, not the knobs': 1 and
     * 2 are K_ALG and K_K1, so K1 changed the band instead of the value.) */
    if (view == V_EQ && k == K_ALG) {
        int n = (int)eq_band + (steps > 0 ? 1 : -1);
        if (n < 0) n = 0;
        if (n >= EQ_BANDS) n = EQ_BANDS - 1;
        eq_band = (uint8_t)n;
        dirty = 1;
        return;
    }
    if (sel_mode && view == V_PHRASE && k == K_K1) {   /* (selection mode: K1 moves the selected rows) */
        for (int i = 0; i < (steps < 0 ? -steps : steps); i++) sel_shift(steps > 0 ? 1 : -1);
        return;
    }
    switch (k) {
    case K_SELECT: for (int i = 0; i < (steps < 0 ? -steps : steps); i++) move_row(steps > 0 ? 1 : -1); break;
    case K_ALG: for (int i = 0; i < (steps < 0 ? -steps : steps); i++) move_col(steps > 0 ? 1 : -1); break;
    case K_K1: edit_value(steps, coarse); break;
    case K_K2: edit_value(steps, 1); break;
    case K_K3: for (int i = 0; i < (steps < 0 ? -steps : steps); i++) move_item(steps > 0 ? 1 : -1); break;
    case K_K4: prj.tempo = (uint16_t)clampi(prj.tempo + steps * (coarse ? 10 : 1), 20, 400); changed(); break;
    case K_PRESETS: presets_track(steps); break;
    }
}

static void tap(int b)
{
    /* The help's confirms: SEL or EDIT takes the highlighted command and the popup goes, back to the page it
     *  covered. Before this, SEL inserted the *last* command used and EDIT jumped to the phrase view -- both
     *  blind, with the list still covering the screen. */
    if (fx_help && (b == B_SEL || b == B_EDIT)) { fx_help_insert(); return; }
    /* Selection mode: OPTION copies and leaves it, HOME leaves it with nothing copied, SEL and REC do nothing (no
     * insert or clear in the middle of a selection); the view buttons leave it (go). */
    if (sel_mode && grid_view(view)) {
        if (b == B_OPTION) { sel_copy(); return; }
        if (b == B_HOME) { sel_mode = 0; say("SELECTION LEFT"); return; }
        if (b == B_SEL || b == B_REC) return;
    }
    switch (b) {
    case B_SEQ: go(V_SONG); break;
    case B_ARP: go(V_CHAIN); break;
    case B_EDIT:                        /* (from the pool: with its pick; from SONG / CHAIN: made on the way) */
        if (view == V_INST_POOL) pool_use();
        else if (view == V_SONG || view == V_CHAIN) edit_to_phrase();
        else if (view == V_PHRASE) go(V_GROOVE);   /* (EDIT again: the phrase's GROOVE, as FX's TABLE / MIXER) */
        else go(V_PHRASE);
        break;
    case B_FX:
        if (view == V_PROJECT) go(V_MIXER);   /* M8: Mixer view */
        else if (view == V_TABLE) go(V_MIXER);   /* B_FX in TABLE view goes to mixer */
        else if (view == V_MIXER) go(V_FX);   /* the returns' own settings, one press further */
        else go(V_TABLE); break;
    case B_ENV:
        if (view == V_INST) go(V_INST_POOL);   /* M8: Instrument Pool */
        else go(V_INST); break;
    case B_LFO: go(V_MODS); break;
    case B_GLO:
        if (view == V_PROJECT) go(V_SETTINGS);   /* a second GLO: the system's settings, one press deeper */
        else if (view == V_SETTINGS) go(V_PROJECT);   /* GLO there: back to the project, the toggle's way out */
        else go(V_PROJECT);
        break;
    case B_HOME:
        /* home is the song: every page goes there (a level at a time is SHIFT + arrows', the M8's map); SONG
         * and SETTINGS go on to PROJECT; V_SCALE goes to PROJECT too (its only exit) */
        go(view == V_CHORDS ? ch_back : view == V_THEME ? V_SETTINGS : view == V_LIMIT ? V_MIXER : view == V_MAPS ? V_MIDI : view == V_SONG || view == V_SETTINGS || view == V_SCALE ? V_PROJECT : V_SONG);
        break;

    case B_OPTION:   /* M8: FX helper/chooser */
        if (view == V_INST_POOL && !fx_help) { pool_keys(); break; }   /* (the pool: the KEYS block, not commands) */
        if (fx_help) fx_help_insert();    /* a second OPTION, button or pad: take the selected command */
        else fx_help_open();
        break;
    case B_SEL: {
        if (view == V_INST_POOL) { go(V_INST); break; }   /* the pool: open the highlighted one (the pad's EDIT too) */
        uint32_t now = plat_ms();
        int here = grid_view(view) ? (grid_row() << 8 | grid_col() << 4 | cur_track) : -1;
        if (now - sel_tap_t < 400 && sel_tap_view == view && sel_tap_at == here) {   /* (a double tap: on one cell --
                                             * SEL, a row down, SEL fills two rows, as 2026-12-01 asked) */
            if (view == V_SONG && prj.song[song_row][cur_track] != F8_NONE) {   /* SEL SEL: the last chain */
                prj.song[song_row][cur_track] = (uint8_t)prev_chain; last_chain = prev_chain; changed(); say("LAST CHAIN");
            } else if (view == V_CHAIN && cur_chain() != F8_NONE && chain_col == 0) {   /* ... the last phrase */
                prj.chains[cur_chain()].phrase[chain_row] = (uint8_t)prev_phrase; last_phrase = prev_phrase; changed();
                say("LAST PHRASE");
            } else insert_new();
            sel_tap_t = 0;
        }
        else { insert_value(); sel_tap_t = now; sel_tap_view = view; sel_tap_at = here; }
        break; }
    case B_REC: clear_value(); break;
    case B_SAVE: save_tap(0); break;
    case B_OCTM: octave = clampi(octave - 1, 0, 7); dirty = 1; break;
    case B_OCTP: octave = clampi(octave + 1, 0, 7); dirty = 1; break;
    }
}

static void leds(void)
{
    for (int b = 0; b < B_COUNT; b++) {
        int lv = 32;
        switch (b) {
        case B_SEQ: lv = view == V_SONG ? 255 : 48; break;
        case B_ARP: lv = view == V_CHAIN ? 255 : 48; break;
        case B_EDIT: lv = view == V_PHRASE || view == V_GROOVE ? 255 : 48; break;
        case B_FX: lv = view == V_TABLE || view == V_MIXER ? 255 : 48; break;
        case B_ENV: lv = view == V_INST ? 255 : 48; break;
        case B_LFO: lv = view == V_MODS ? 255 : 48; break;
        case B_GLO: lv = view == V_PROJECT ? 255 : 48; break;
        case B_PLAY: lv = pv.mode != PM_STOP ? 255 : 48; break;
        case B_REC: lv = perf_on ? (perf_rec ? 255 : 16) : view == V_PHRASE ? (rec_on ? 255 : 16) : 32; break;   /* (PHRASE: recording on / off; the mode: PERF REC) */
        case B_SAVE: lv = unsaved ? 160 : 32; break;
        case B_OPTION: lv = 64; break;   /* OPTION LED dimmed (M8 FX helper) */
        }
        plat_led(b, (uint8_t)lv);
    }
    plat_led(LED_PLAY_G, pv.mode != PM_STOP ? 255 : 0);
    /* the phrase view with the keys as notes: the cursor row's note lit on its key, so walking the rows with
     * SELECT shows each one on the keybed (under the notes playing, which stay brightest). A note below the keys'
     * octaves flashes the lowest key, one above them the highest (the phrase view's: KEY_MODE - 1, as the last
     * two are the mode switch and the rest) */
    int cur_flash = -1;
    uint8_t cur_lit[16] = { 0 };        /* (a bit a note: the cursor row's note, and its chord's) */
    const int sk = pv.sc_key[cur_track];
    const f8_scale_t *sc = &prj.scales[pv.sc_scale[cur_track] < 16 ? pv.sc_scale[cur_track] : 0];
    if (view == V_PHRASE && !pad_on() && !fx_help && cur_phrase() != F8_NONE) {
        const f8_step_t *st = &prj.phrases[cur_phrase()].s[ph_row];
        int c = st->note;
        if (c < F8_NOTE_OFF) {
            if (c < key_note(0)) cur_flash = 0;
            else if (c > key_note(KEY_MODE - 1)) cur_flash = KEY_MODE - 1;
            /* the row's chord (CHD / ADD / CRD), as the player sounds it: every tone on its key */
            int8_t steps[CHORD_MAX];
            uint8_t tone[CHORD_MAX];
            int k = chord_tones(c, steps, chord_steps(st->fx, steps), sk, sc, tone, NULL);
            for (int i = 0; i < k; i++) cur_lit[tone[i] >> 3] |= (uint8_t)(1u << (tone[i] & 7));
        }
    }
    /* The scale on the keys, dim (its root a little brighter), where the keys write against one: the keys as notes or
     * chords, the instrument they play on TRANSP (note_entry snaps then), a scale that leaves some notes out. A key
     * off it still writes, snapped to its neighbor. (This is the keybed's only dim light: the C markers are gone.) */
    int scale_on = 0;
    if (!pad_on() && !keys_inst()) {
        int i = cur_inst(), en = 0;
        for (int j = 0; j < 12; j++) en += sc->en[j] != 0;
        scale_on = i >= 0 && i < F8_INSTS && prj.insts[i].type != IT_NONE && prj.insts[i].transp && en > 0 && en < 12;
    }
    const int flash_on = (plat_ms() / 250u) & 1u;   /* (2 Hz: a quarter second lit, a quarter dark) */
    /* Which tracks' notes light the keys: none with the pad on (the keys are buttons then: notes flashing across
     * them only confused), in CHAIN and PHRASE the tracks playing the chain / phrase shown (the song playing,
     * the other tracks' notes are not this one's), elsewhere every track. A key held lights whatever the mode. */
    uint8_t mine = 0;
    if (!pad_on())
        for (int t = 0; t < F8_TRACKS; t++) {
            if (view == V_CHAIN && (cur_chain() == F8_NONE || pv.chain[t] != cur_chain())) continue;
            if (view == V_PHRASE && (cur_phrase() == F8_NONE || pv.phrase[t] != cur_phrase())) continue;
            mine |= (uint8_t)(1u << t);
        }
    for (int n = 0; n < 27; n++) {
        int note = key_note(n);
        int lit = (in.notes >> n & 1) != 0;
        int chord = 0;
        for (int t = 0; t < F8_TRACKS; t++) if (mine >> t & 1 && pv.note[t] != F8_NONE) { chord = 1; if (pv.note[t] == note) lit = 1; }
        if (!pad_on() && (chord || (view != V_CHAIN && view != V_PHRASE)) && pv.chord_lit[note >> 3] >> (note & 7) & 1)
            lit = 1;                    /* (a chord's added tones -- the keys' and the tracks'; in CHAIN and PHRASE
                                         * while a track of these sounds, as the lit set is not per track) */
        if (n == KEY_MODE) { plat_led(LED_NOTE(n), 204); continue; }   /* (80%: the keys' mode switch) */
        if (n == KEY_REST) { plat_led(LED_NOTE(n), 128); continue; }   /* (the rest key, lit in both modes and every view: it was
                                                                         * PHRASE's alone, which left it dark elsewhere) */
        if (pad_here(n)) {              /* the pad's keys, lit (a held SEL, SHIFT, HOME: full). The rest of the
                                           keybed still lights as notes, because it still writes them */
            int a = pad_of(n);
            plat_led(LED_NOTE(n), a >= PK_EDIT && pad_held[a] ? 255 : 128);
            continue;
        }
        if (perf_on && perf_key(n)) {   /* performance mode: the effect keys marked -- a faint 64 while free
                                         * (the OPTION's dim; a half-bright 128 read as lit for no reason on the
                                         * hardware, the user's), full only while the key is held */
            plat_led(LED_NOTE(n), perf_held >> n & 1 ? 255 : 64);
            continue;
        }
        if (keys_inst()) {              /* the I column: the instrument keys dark. They were lit (the bank's sixteen,
                                           the row's brightest, an empty slot faint), at the pad's own level, so the
                                           pad could not be told from them -- "it makes the M8 pad disappear" (the
                                           user's, 2026-12-13). The screen's KEYS line says what they play */
            plat_led(LED_NOTE(n), 0);
            continue;
        }
        if (n == cur_flash && !lit) { plat_led(LED_NOTE(n), flash_on ? 160 : 0); continue; }
        int r = floormod(note - sk, 12);
        plat_led(LED_NOTE(n), lit ? 255 : cur_lit[note >> 3] >> (note & 7) & 1 ? 160 :
                              scale_on && sc->en[r] ? (r == 0 ? 96 : 40) : 0);
    }
}

void ui_init(void)
{
    custom_push();                        /* (the custom colors first: the theme may be them) */
    g_theme(settings.theme);              /* the theme the flash holds (a first power-on: DEFAULT) */
    player_preview_vol(settings.keys_vol);
    player_metronome(settings.metro);
    octave = settings.keys_oct;
    memset(&in, 0, sizeof in);
    memset(&last, 0, sizeof last);
    plat_input(&last);
    splash_open = 1; splash_until = plat_ms() + SPLASH_MS;
    welcome = 0;
    if (save_recovered()) { unsaved = 1; say("RECOVERED YOUR UNSAVED SONG"); }   /* (a preview the power cut: the edits
                                         * it held are the open song again, and not saved anywhere) */
    draw();
}

/* ---- undo (ui/undo.c): before an input, what the view shows that it may change; after it, what did ----
 * The phrase view its phrase, a table its table, the instrument pages the instrument and its table, SONG the
 * grid with the cursor's chain and its phrases (REC held deletes them), CHAIN the chain and the row's phrase, the
 * project's pages its settings (and groove 00, PROJECT's SWING). */
static void undo_watch_view(void)
{
    switch (view) {
    case V_SONG: {                      /* (the rows around the cursor: what an edit, a cut or a paste reaches from
                                         * there; the whole grid is 2 KB the device cannot spare) */
        int r0 = song_row > 15 ? song_row - 15 : 0, r1 = song_row + 16 < F8_SONG_ROWS ? song_row + 16 : F8_SONG_ROWS;
        undo_watch(prj.song[r0], (uint32_t)(r1 - r0) * F8_TRACKS);
        int c = prj.song[song_row][cur_track];
        if (c != F8_NONE && c < F8_CHAINS) {
            undo_watch(&prj.chains[c], sizeof prj.chains[c]);
            for (int r = 0; r < F8_STEPS; r++) {
                int p = prj.chains[c].phrase[r];
                if (p != F8_NONE && p < F8_PHRASES) undo_watch(&prj.phrases[p], sizeof prj.phrases[p]);
            }
        }
        break; }
    case V_CHAIN: {
        int c = cur_chain();
        if (c == F8_NONE) break;
        undo_watch(&prj.chains[c], sizeof prj.chains[c]);
        int p = prj.chains[c].phrase[chain_row];
        if (p != F8_NONE && p < F8_PHRASES) undo_watch(&prj.phrases[p], sizeof prj.phrases[p]);
        break; }
    case V_PHRASE: { int p = cur_phrase(); if (p != F8_NONE) undo_watch(&prj.phrases[p], sizeof prj.phrases[p]); break; }
    case V_TABLE: undo_watch(&prj.tables[cur_table()], sizeof prj.tables[0]); break;
    case V_GROOVE: undo_watch(&prj.grooves[gr_num], sizeof prj.grooves[0]); break;
    case V_CHORDS: undo_watch(&prj.chords[ch_num], sizeof prj.chords[0]); break;
    case V_MAPS: undo_watch(prj.maps, sizeof prj.maps); undo_watch(&prj.n_maps, 1); break;
    case V_INST: case V_MODS: case V_INST_POOL: {
        int i = cur_inst();
        undo_watch(&prj.insts[i], sizeof prj.insts[i]);
        undo_watch(&prj.tables[i], sizeof prj.tables[i]);
        break; }
    case V_SETTINGS: case V_THEME: break;   /* (the system's settings, not the song's) */
    case V_SCALE:                      /* (the scale shown: 48 B, plus key and scale: 2 B, not the 770 B block) */
        undo_watch(&prj.scales[prj.scale], sizeof prj.scales[0]);
        undo_watch(&prj.key, sizeof prj.key);
        undo_watch(&prj.scale, sizeof prj.scale);
        break;
    default:                            /* PROJECT, MIXER, MIDI, FX, EQ: the song's settings, before the scales
                                         * (their 770 B are V_SCALE's to watch: a mixer or project edit must not
                                         * copy them into every step); the two bytes after key's, not watched by
                                         * the span above it: PROJECT's SCALE field edits prj.scale (and KEY's, on
                                         * any page that gets one) */
        undo_watch(&prj, (uint32_t)((const uint8_t *)&prj.key - (const uint8_t *)&prj));
        undo_watch(&prj.key, 2);
        undo_watch(&prj.grooves[0], sizeof prj.grooves[0]);
    }
}
/* OPTION + REC: undo; OPTION + SEL: redo. What came back is the song's again: saved changes, and the notes its
 * instruments are sounding told */
static void undo_do(int redo)
{
    uint32_t lo = 0, hi = 0;
    int n = redo ? undo_redo(&lo, &hi) : undo_undo(&lo, &hi);
    if (!n) { say(redo ? "NOTHING TO REDO" : "NOTHING TO UNDO"); return; }
    const uint32_t i0 = (uint32_t)((const uint8_t *)prj.insts - (const uint8_t *)&prj);
    for (int i = 0; i < F8_INSTS; i++) {
        uint32_t a = i0 + (uint32_t)i * sizeof prj.insts[0], b = a + sizeof prj.insts[0];
        if (a < hi && b > lo) player_inst_changed(i);
    }
    unsaved++; dirty = 1;
    char t[24];
    strcpy(t, redo ? "REDO" : "UNDO"); strcat(t, "  ("); strcat(t, dec(undo_depth())); strcat(t, " LEFT)");
    say(t);
}

void ui_poll(void)
{
    uint32_t now = plat_ms();
    perf_rec_poll();
    if ((view == V_PROJECT || view == V_SETTINGS) && now - cpu_drawn >= 250) { cpu_drawn = now; dirty = 1; }   /* (the CPU figures, live) */
    /* CHAIN REC: REC on, the chain (or the song) playing on the cursor's track, PHRASE showing its chain --
     * PHRASE follows the playing phrase down the chain (and the song down its rows), so live notes go into
     * whichever phrase plays, not one phrase looped. Only when the play was started from the song or chain page
     * (play_tap's play_from): SEL + PLAY from PHRASE starts the song from there, and the page stays on the phrase
     * entered -- one the song does not play, which following would leave behind mid-recording. PLAY from PHRASE
     * loops the one phrase, as before. */
    if (view == V_PHRASE && rec_on && !sel_mode && (pv.mode == PM_CHAIN || pv.mode == PM_SONG) &&
        pv.playing[cur_track] && (play_from == V_CHAIN || play_from == V_SONG)) {
        int sr = pv.song_row[cur_track];
        if (pv.mode == PM_SONG && sr != song_row && sr < F8_SONG_ROWS && prj.song[sr][cur_track] == pv.chain[cur_track]) {
            song_row = sr; dirty = 1;
        }
        if (cur_chain() == pv.chain[cur_track] && pv.chain_pos[cur_track] != chain_row &&
            prj.chains[cur_chain()].phrase[pv.chain_pos[cur_track]] != F8_NONE) { chain_row = pv.chain_pos[cur_track]; dirty = 1; }
    }
    {   /* the selection's footer, its two lines in turn */
        static uint32_t sel_line;
        if (sel_mode && grid_view(view) && now / 2000u != sel_line) { sel_line = now / 2000u; dirty = 1; }
    }
    if (cpu_reset_at && (int32_t)(now - cpu_reset_at) >= 0) { plat_cpu_t c; plat_cpu(&c, 1); player_cpu_reset(); cpu_reset_at = 0; }
    if (keys_mode == KM_CHORD && !keys_chord_ok()) { keys_mode = KM_NOTES; dirty = 1; }   /* (the cursor moved to an
                                         * instrument that cannot sound a chord: the keys are notes there) */
    ra_poll(now);
    memset(&in, 0, sizeof in);
    plat_input(&in);
    keys_plain = in.plain | last.plain;
    player_view(&pv);
    if (shortcuts_is_open()) welcome = 0;       /* (the help is found) */
    if (erase_busy) ui_factory_reset();         /* (the ERASING page was out; the wipe runs here, and the page behind) */
    bt_poll(now);
    settings_flush();                   /* (the settings' record, if a change is due: one write a moment) */
    {   /* a custom theme the transfer put in (xfer.c): its colors into the palette, the theme shown, the screen */
        static uint32_t seen_loaded;
        if (settings_loaded != seen_loaded) {
            seen_loaded = settings_loaded;
            custom_push(); g_theme(settings.theme);
            say("THEME LOADED");
        }
    }
    {   /* an input this pass: what it may change, watched for the undo (undo_end at poll_tail) */
        int any = in.buttons != last.buttons || in.notes != last.notes || in.pad != last.pad || arrow_key >= 0;
        for (int k = 0; k < K_COUNT; k++) any |= in.knob[k] != 0;
        if (any && !splash_open && !sv_open && !about_open && !erase_open && !kit_ask_open) { undo_begin(); undo_watch_view(); }
    }
    if (splash_open) {                  /* the splash: its time, or anything pressed, closes it -- and does only that
                                         * (a button's release then no tap; a key or knob held on is not the view's) */
        uint32_t pressed = in.buttons & ~last.buttons;
        int any = pressed || (in.notes & ~last.notes) || (in.pad & ~last.pad);
        for (int k = 0; k < K_COUNT; k++) any |= in.knob[k] != 0;
        for (int b = 0; b < B_COUNT; b++) if (pressed & (1u << b)) { btn_t[b] = now; btn_used[b] = 1; }
        if (any || (int32_t)(now - splash_until) >= 0) { splash_open = 0; dirty = 1; }
        goto poll_tail;
    }
    if (sv_open) save_input(); else {
    int sel_held = (in.buttons >> B_SEL) & 1;
    if (ra_show) {                      /* RUN ALL's figures: any key back */
        uint32_t pressed = in.buttons & ~last.buttons;
        for (int b = 0; b < B_COUNT; b++)
            if (pressed & (1u << b)) { btn_t[b] = now; btn_used[b] = 1; ra_show = 0; dirty = 1; }
        goto poll_tail;
    }
    if (kit_ask_at && (int32_t)(now - kit_ask_at) >= 0) {   /* the TYPE rested on DRUMSYN: ask, if a kit can be made */
        kit_ask_at = 0;
        if ((view == V_INST || view == V_INST_POOL) && kit_ask_inst >= 0 && kit_ask_inst < F8_INSTS &&
            prj.insts[kit_ask_inst].type == IT_DRUMSYN && make_kit_bank() >= 0) { kit_ask_open = 1; dirty = 1; }
    }
    if (kit_ask_open) {                 /* KIT's question, modal: SEL (or the pad's EDIT) makes the kit, anything else
                                         * pressed keeps the one DRUMSYN. Knobs do nothing here. A key or button that
                                         * answers is spent: its release taps nothing */
        uint32_t pressed = in.buttons & ~last.buttons, kdown = in.notes & ~last.notes, pdown = in.pad & ~last.pad;
        int yes = 0, no = 0;
        for (int b = 0; b < B_COUNT; b++) {
            if (!(pressed & (1u << b))) continue;
            btn_t[b] = now; btn_used[b] = 1;
            if (b == B_SEL) yes = 1; else no = 1;
        }
        for (int n = 0; n < 27; n++) if (kdown >> n & 1) { if (pad_of(n) == PK_EDIT) yes = 1; else no = 1; }
        for (int b = 0; b < PAD_COUNT; b++) if (pdown >> b & 1) { if (b + 1 == PK_EDIT) yes = 1; else no = 1; }
        if (kdown || pdown) { pad_edit_used = 1; pad_option_used = 1; }
        if (yes) { kit_ask_open = 0; make_kit(); dirty = 1; }
        else if (no) { kit_ask_open = 0; say("JUST THIS ONE DRUMSYN"); dirty = 1; }
        goto poll_tail;
    }
    if (about_open || erase_open) {   /* the pages are modal: their confirms, and nothing else. A knob or key
                                        * held under them does not count as the view's (last holds it: no tap) */
        uint32_t pressed = in.buttons & ~last.buttons;
        for (int b = 0; b < B_COUNT; b++) {
            if (!(pressed & (1u << b))) continue;
            btn_t[b] = now; btn_used[b] = 1;
            if (b == B_HOME) { about_open = 0; erase_open = 0; dirty = 1; }
            else if (erase_open && (b == B_SEL || b == B_REC)) { erase_busy = 1; dirty = 1; }   /* (SEL or REC: erase it) */
        }
        goto poll_tail;
    }
    if (shortcuts_is_open()) {   /* the shortcuts list: any press closes it, arrows scroll */
        /* the modal swallows the pad's edge handling below, so a key released under it would leave its
         * pad_held stale (a later HOME with pad SHIFT "held" would re-open this list instead of going home).
         * Keep pad_held honest with what the pad actually shows. */
        for (int b = 0; b < PAD_COUNT; b++) if (b + 1 >= PK_EDIT) pad_held[b + 1] = (uint8_t)(in.pad >> b & 1);
        {   /* the diagram lights what is held: the input's own pad, and the keys that are the pad when it is on */
            uint16_t held = in.pad;
            if (in.notes >> KEY_MODE & 1) held |= 1u << 8;        /* (the keyboard switch, in either key mode) */
            if (in.notes >> KEY_REST & 1) held |= 1u << 9;        /* (the rest key) */
            if (pad_on())
                for (int n = 0; n < 27; n++) if ((in.notes >> n & 1) && pad_of(n)) held |= (uint16_t)(1u << (pad_of(n) - 1));
            static uint16_t held_was;
            shortcuts_pad_held(held);
            if (held != held_was) { held_was = held; dirty = 1; }
        }
        /* the keys' switch works here too: with the pad off (notes mode, as in performance mode) the list has no
         * arrows, and this brings the pad back to scroll it */
        if ((in.notes & ~last.notes) >> KEY_MODE & 1) { plat_pad_click(pv.mode == PM_STOP ? settings.pad_click : 0); pad_switch(); dirty = 1; }
        /* performance mode: a performance key pressed shows the help for that key, and does nothing else (the
         * modal swallows the key: no effect, no snapshot) */
        if (perf_on) {
            uint32_t kd = in.notes & ~last.notes;
            for (int n = 0; n < 27; n++)
                if ((kd >> n & 1) && !pad_here(n) && perf_key(n) && shortcuts_pick_key(n)) { dirty = 1; break; }
        }
        uint32_t pressed = in.buttons & ~last.buttons;
        for (int b = 0; b < B_COUNT; b++) {
            if (!(pressed & (1u << b))) continue;
            btn_t[b] = now; btn_used[b] = 1;
            if (b == B_OPTION || b == B_EDIT) {   /* OPTION or EDIT: the selected entry's explanation shows; again, it goes */
                plat_pad_click(pv.mode == PM_STOP ? settings.pad_click : 0);
                shortcuts_option(); dirty = 1;
                continue;
            }
            shortcuts_close(); dirty = 1; goto poll_tail;
        }
        int pad_up = 0, pad_down = 0;
        uint32_t pdown = in.pad & ~last.pad;
        for (int b = 0; b < PAD_COUNT; b++) {
            if (pdown >> b & 1) { if (b == PAD_UP) pad_up = 1; else if (b == PAD_DOWN) pad_down = 1; }
        }
        if ((pdown >> PAD_OPTION | pdown >> PAD_EDIT) & 1) { shortcuts_option(); dirty = 1; }   /* (the pad's OPTION or
                                         * EDIT: the explanation) */
        int shift = in.pad >> PAD_SHIFT & 1, left = pdown >> PAD_LEFT & 1, right = pdown >> PAD_RIGHT & 1;
        /* the FM-1's keys as arrows when the pad is on: the layout's own UP and DOWN (PAD LAYOUT, pad_of)
         * edge-triggered: only on the press, not while held */
        int note_up = 0, note_down = 0, click = pdown != 0 || ((in.notes & ~last.notes) & (1u << KEY_MODE | 1u << KEY_REST));
        if (pad_on()) {
            uint32_t kdown = in.notes & ~last.notes;
            for (int n = 0; n < 27; n++)
                if (kdown >> n & 1) { if (pad_of(n) == PK_UP) note_up = 1; else if (pad_of(n) == PK_DOWN) note_down = 1; }
            for (int n = 0; n < 27; n++) if ((kdown >> n & 1) && pad_of(n)) click = 1;
            for (int n = 0; n < 27; n++)
                if ((kdown >> n & 1) && (pad_of(n) == PK_OPTION || pad_of(n) == PK_EDIT)) { shortcuts_option(); dirty = 1; }
            for (int n = 0; n < 27; n++) {
                if ((in.notes >> n & 1) && pad_of(n) == PK_SHIFT) shift = 1;
                if ((kdown >> n & 1) && pad_of(n) == PK_LEFT) left = 1;
                if ((kdown >> n & 1) && pad_of(n) == PK_RIGHT) right = 1;
            }
        }
        /* the modal returns before pad_act, which is where a pad key's click sounds: a press of any pad key
         * clicks here too, as it does on every page (SETTINGS' PAD CLICK, the song stopped only) */
        if (click) plat_pad_click(pv.mode == PM_STOP ? settings.pad_click : 0);
        /* SHIFT + RIGHT into the entry's explanation, SHIFT + LEFT back: to the list, then out of it (as the pages' map) */
        if (shift && right && !shortcuts_explained()) { shortcuts_option(); dirty = 1; }
        else if (shift && left) {
            dirty = 1;
            if (shortcuts_explained()) shortcuts_option(); else { shortcuts_close(); goto poll_tail; }
        }
        /* held: again after 350 ms, then every 70 ms, as the pad's arrows repeat on the pages */
        static int sc_rep_dir;
        static uint32_t sc_rep_next;
        int held_up = in.pad >> PAD_UP & 1, held_down = in.pad >> PAD_DOWN & 1;
        for (int n = 0; n < 27; n++)       /* (pad_of: none with the pad off) */
            if (in.notes >> n & 1) { if (pad_of(n) == PK_UP) held_up = 1; else if (pad_of(n) == PK_DOWN) held_down = 1; }
        int dir = pad_up || note_up ? -1 : pad_down || note_down ? 1 : 0;
        if (dir) { sc_rep_dir = dir; sc_rep_next = now + 350; }
        else if ((sc_rep_dir < 0 && held_up) || (sc_rep_dir > 0 && held_down)) {
            if ((int32_t)(now - sc_rep_next) >= 0) { dir = sc_rep_dir; sc_rep_next = now + 70; }
        }
        else sc_rep_dir = 0;
        if (dir) { shortcuts_input(0, 0, dir < 0, dir > 0, 0, 0); dirty = 1; }
        goto poll_tail;
    }
    /* knobs */
    for (int k = 0; k < K_COUNT; k++)
        if (in.knob[k]) {
            if (fx_help) fx_help_knob(k, in.knob[k]);   /* the help is modal: its cursor, and nothing else */
            else knob(k, in.knob[k], sel_held || (pad_on() && pad_held[PK_SHIFT]));   /* (the big step: SEL held,
                                         * or the pad's SHIFT -- as EDIT + UP / DOWN's on the pad) */
            if (sel_held) btn_used[B_SEL] = 1;
            dirty = 1;
        }
    /* buttons */
    uint32_t pressed = in.buttons & ~last.buttons, released = last.buttons & ~in.buttons;
    for (int b = 0; b < B_COUNT; b++) {
        if (pressed & (1u << b)) {
            btn_t[b] = now; btn_used[b] = 0;
            if (b == B_SEL && pad_sounds(PK_EDIT)) row_play();   /* (PHRASE: the row, at the press) */
            if ((b == B_OCTM || b == B_OCTP) && (in.buttons >> (b == B_OCTM ? B_OCTP : B_OCTM)) & 1) {
                btn_used[B_OCTM] = btn_used[B_OCTP] = 1;   /* (both: the keys' mode, no octave change -- or,
                                                            * in performance mode, the snapshot saved: the
                                                            * octave pair is the save there) */
                if (perf_on) { player_snap_save(); say("SNAPSHOT SAVED"); }
                else pad_switch();
            } else if (b == B_SAVE) {       /* (acts at its release, or held: save_shift says which library) */
                save_shift = (uint8_t)(sel_held || pad_held[PK_SHIFT]);
                if (sel_held) btn_used[B_SEL] = 1;
            } else if ((b == B_REC || b == B_SEL) && opt_held()) {   /* OPTION + REC: undo; OPTION + SEL: redo */
                btn_used[b] = 1;
                if (in.buttons >> B_OPTION & 1) btn_used[B_OPTION] = 1;
                if (pad_held[PK_OPTION]) pad_option_used = 1;
                undo_do(b == B_SEL);
            } else if (b == B_REC && !sel_held && shift_held()) {   /* SHIFT + REC: recording on / off (SEL + REC mutes) */
                btn_used[B_REC] = 1;
                shift_used();
                rec_switch();
            } else if (b == B_PLAY && opt_held()) {   /* OPTION (the button or the pad's) + PLAY: solo; + SHIFT: all on */
                btn_used[B_PLAY] = 1;
                if (in.buttons >> B_OPTION & 1) btn_used[B_OPTION] = 1;
                if (pad_held[PK_OPTION]) pad_option_used = 1;
                if (pad_held[PK_SHIFT]) chord_all_on(); else chord_solo(1);
            } else if (b == B_PLAY) {
                if ((in.buttons >> B_REC) & 1) btn_used[B_REC] = 1;   /* (REC held under it: its release no act) */
                if (sel_held || pad_held[PK_EDIT] || pad_held[PK_SHIFT]) {   /* (SEL, or the pad's EDIT or SHIFT,
                                                                              * held: the song from here) */
                    if (sel_held) btn_used[B_SEL] = 1;
                    if (pad_held[PK_EDIT]) pad_edit_used = 1;
                    play_tap(1);
                }
                else play_tap(0);
                dirty = 1;
            } else if (b == B_HOME && (sel_held || pad_held[PK_SHIFT])) {   /* SEL/SHIFT + HOME: shortcuts popup */
                shortcuts_open(); btn_used[B_HOME] = 1; dirty = 1;
            } else if (sel_held && b != B_SEL) {
                btn_used[B_SEL] = 1;
                btn_used[b] = 1;
                if (b == B_REC) chord_mute(0);
                else if (b == B_HOME) chord_solo(0);
                else tap(b);
            }
        }
        if (released & (1u << b)) {
            if (b == B_PLAY) chord_key_up(MOM_SOLO);           /* (OPTION still held: only while held) */
            if (b == B_OPTION && !opt_held()) mom_kind = MOM_NONE;   /* (OPTION up first: it holds) */
            if (!btn_used[b] && b != B_PLAY) {
                /* (SEL, REC held half a second have acted already, while held: this is a tap) */
                tap(b);
                dirty = 1;
            }
            btn_used[b] = 0;
        }
    }
    /* SEL and REC held half a second: their held action, while still held (not on release: the hand would sit
     * there waiting for something to happen) */
    for (int i = 0; i < 2; i++) {
        int b = i ? B_REC : B_SEL;
        if (!((in.buttons >> b) & 1) || btn_used[b] || now - btn_t[b] < 500) continue;
        btn_used[b] = 1; dirty = 1;
        undo_begin(); undo_watch_view();          /* (no input changed this pass: the undo's step opens here) */
        if (b == B_SEL) sel_held_act();
        else if (perf_on || view == V_PHRASE) rec_switch();   /* REC held in the mode (any page) or in PHRASE: recording
                                                  * on / off (emptying the phrase stays the pad's SHIFT + EDIT) */
        else rec_held_act();
    }
    /* the pad's EDIT held half a second: as SEL held, while still held (a chord it is part of, or selection mode's
     * EDIT + arrows, has taken it: pad_edit_used) */
    if (pad_held[PK_EDIT] && !pad_edit_used && !sel_mode && now - pad_sel_t >= 500) {
        pad_edit_used = 1; dirty = 1; undo_begin(); undo_watch_view(); sel_held_act();
    }
    /* PERFORMANCE's snapshot key held half a second: saved, while still held */
    if (perf_on && perf_save_armed && now - perf_save_t >= 500) {
        perf_save_armed = 0; player_snap_save(); say("SNAPSHOT SAVED"); dirty = 1;
    }
    /* SAVE held half a second: the LOAD list (its release then no tap) */
    if ((in.buttons >> B_SAVE) & 1 && !btn_used[B_SAVE] && now - btn_t[B_SAVE] >= 500) { btn_used[B_SAVE] = 1; save_tap(1); }
    /* HOME held half a second: shortcuts popup, while still held (not on release) */
    if (!shortcuts_is_open() && (in.buttons >> B_HOME) & 1 && !btn_used[B_HOME] && now - btn_t[B_HOME] >= 500) {
        btn_used[B_HOME] = 1; shortcuts_open(); dirty = 1;
    }
    /* keys */
    keys_chord_push(ph_row);            /* (the chord a key or a MIDI IN note plays, as the cursor and the track's
                                         * last chord move) */
    uint32_t kdown = in.notes & ~last.notes, kup = last.notes & ~in.notes;
    for (int n = 0; n < 27; n++) {
        if (kdown & (1u << n)) { key(n, 1); dirty = 1; }
        if (kup & (1u << n)) key(n, 0);
    }
    {   /* the input's own pad (the emulator's computer keyboard): the pad's functions, whatever the keys' mode */
        uint32_t pdown = in.pad & ~last.pad, pup = last.pad & ~in.pad;
        for (int b = 0; b < PAD_COUNT; b++) {
            if (pdown >> b & 1) { pad_act(b + 1, ARROW_PAD + b, 1); dirty = 1; }
            if (pup >> b & 1) pad_act(b + 1, ARROW_PAD + b, 0);
        }
    }
    if (arrow_key >= 0) {               /* an arrow held: again every 70 ms */
        int own = arrow_key >= ARROW_PAD;
        int a = own ? arrow_key - ARROW_PAD + 1 : pad_of(arrow_key);
        int held = own ? in.pad >> (arrow_key - ARROW_PAD) & 1 : in.notes >> arrow_key & 1;
        if (!a || a > PK_RIGHT || !held) arrow_key = -1;
        else if ((int32_t)(now - arrow_next) >= 0) { pad_arrow(a, 1); arrow_next = now + 70; dirty = 1; }
    }
    }
poll_tail:
    {   /* what the input changed: a step to undo (nothing watched, nothing). Knob turns alone are keyed by the cell
         * they turned, so a run of them on it is one step */
        int knobs = 0;
        for (int k = 0; k < K_COUNT; k++) knobs |= in.knob[k] != 0;
        uint32_t key = 0;
        if (knobs && in.buttons == last.buttons && in.notes == last.notes && in.pad == last.pad) {
            int r = 0, c = 0;
            switch (view) {
            case V_SONG: r = song_row; c = cur_track; break;
            case V_CHAIN: r = chain_row; c = chain_col; break;
            case V_PHRASE: r = ph_row; c = ph_col; break;
            case V_TABLE: r = tb_row; c = tb_col; break;
            case V_GROOVE: r = gr_row; break;
            case V_CHORDS: r = ch_row; c = ch_num; break;
            case V_MAPS: r = maps_row; c = maps_col; break;
            case V_MIXER: r = mixer_field; break;
            default: r = *field_cursor(); c = cur_inst();
            }
            key = 1u + ((uint32_t)view << 24 | (uint32_t)(r & 0xFFF) << 12 | (uint32_t)(c & 0xFFF));
        }
        undo_end(now, key);
    }
    last = in;
    /* the screen: on a change, while something plays, and while the mixer's meters are still falling (they fall
     * on after the sound stops: the page shows that, then settles) */
    static uint32_t fx_mark;            /* which sends the effects' page marked as having work at the last draw */
    uint32_t fx_now = fx_active();
    if (fx_now != fx_mark) { fx_mark = fx_now; if (view == V_FX) dirty = 1; }   /* a tail ending has no other reason
                                                                                    * to redraw, and its mark has to
                                                                                    * go with it */
    if (dirty || (splash_open && now - last_draw >= 40) ||   /* (the splash moves with the time) */
        (pv.mode != PM_STOP && now - last_draw >= 40) || (view == V_MIXER && meters_falling() && now - last_draw >= 40) ||
        ((pv.mix_l || pv.mix_r || hm_l || hm_r) && now - last_draw >= 40) ||   /* (the title row's meter, falling) */
        (toast[0] && now - toast_t < 2100 && now - last_draw >= 200)) {
        if (plat_screen_lost()) g_invalidate();
        draw();
        dirty = 0;
        last_draw = now;
    }
    leds();
}

