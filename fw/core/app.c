/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The app (app.h): the project, the sound, the player and the screens, tied to the platform (plat.h). */
#include <string.h>
#include "app.h"
#include "store/save.h"
#include "store/settings.h"
#include "store/xfer.h"
#include "store/bank.h"
#include "plat.h"
#include "seq/model.h"
#include "seq/player.h"
#include "snd/voice.h"
#include "ui/ui.h"

/* the channel messages: a track's notes and the program change that picks its instrument (the player resolves
 * which tracks answer, from the song's per-track MIDI settings). The note recorder hangs off the same two. */
static void midi_channel_msg(uint8_t st, uint8_t d1, uint8_t d2)
{
    int chan = (st & 0x0Fu) + 1;
    if (prj.midi_cue_chan && chan == prj.midi_cue_chan) {   /* SONGROW CUE CH: the note's number is the song row */
        if ((st & 0xF0u) == 0x90u && d2 && d1 < F8_SONG_ROWS) player_queue_song(d1);
        return;                                 /* (the channel is the cue's alone) */
    }
    switch (st & 0xF0u) {
    case 0x90u:                                 /* note on (a velocity of 0 is a note off, by convention) */
        if (d2) { player_midi_note(chan, d1, d2, 1); ui_midi_record_note(chan, d1, d2, 1); }
        else { player_midi_note(chan, d1, 0, 0); ui_midi_record_note(chan, d1, 0, 0); }
        break;
    case 0x80u:
        player_midi_note(chan, d1, 0, 0);
        ui_midi_record_note(chan, d1, 0, 0);
        break;
    case 0xB0u:                                 /* a CC: the MIDI mappings' (ui.c: learned and applied there) */
        ui_midi_cc(chan, d1 & 0x7F, d2 & 0x7F);
        break;
    case 0xC0u:
        player_midi_program(chan, d1);
        break;
    }
}

static void midi_channel_msg(uint8_t st, uint8_t d1, uint8_t d2);
void midi_poll(void);

/* the page's CLEAN INSTALL (xfer.h's WIPE): ERASE DATA, then as a first power-on -- a new song, and the welcome. The settings'
 * record written now, not a moment later: the page says Done on this answer, and the FM-1 may be switched off */
static int wipe(void)
{
    ui_factory_reset();
    ui_welcome();
    return settings_write();
}

void app_init(void)
{
    xfer_on_wipe(wipe);
    model_new();
    bank_on_change(snd_bank_set);       /* (the sound told of the bank: off it before any rewrite, on it after) */
    bank_init();                        /* (before the saves: a claimed bank's region is not theirs) */
    settings_boot();                    /* (the system settings: a first power-on is the defaults) -- before the
                                         * saves: the record's last_slot is the project the boot reopens */
    plat_bt_boot(settings.bt_on, settings.bt);   /* (before the saves: it may read what one would write over) */
    int first = save_boot() < 0;        /* (the last project opened, else the newest save, else a new song) */
    snd_init();
    player_init();
    ui_init();
    if (first) ui_welcome();
}

void app_poll(void)
{
    midi_poll();
    ui_poll();
}

/* ---- MIDI IN (plat.h's plat_midi_rx) ----
 * The platform queues what arrives on USB and on the MIDI IN jack; this is the only place in the core that reads
 * it. It runs in the main loop, so anything the audio context needs goes through the player's own handoffs
 * (player_ext_clock, and the note queue) rather than being touched here. */
static uint32_t clk_n;                  /* clocks since START or CONTINUE (what the player counts from) */
static uint32_t clk_last_ms;            /* the last clock's arrival */
static uint8_t clk_follow;              /* 1: a clock has arrived and we are following it */
static uint8_t clk_lost;                /* (the toast is said once a loss, not every pass) */

static void midi_sync_in(void)          /* the player follows the song's setting, each pass (cheap, idempotent) */
{
    int on = (prj.midi_sync_in & MS_CLOCK) != 0;
    player_ext_sync(on);
    if (!on) { clk_n = 0; clk_follow = 0; clk_lost = 0; }
}

void midi_poll(void)
{
    plat_midi_t e;
    midi_sync_in();
    /* a bounded drain: a flood must not starve the screen */
    for (int i = 0; i < 64 && plat_midi_rx(&e); i++) {
        uint8_t st = e.m[0];
        if (st >= 0xF8u) {                          /* realtime: one byte, and they may come between any others */
            if (st == 0xF8u) {                      /* clock */
                if (prj.midi_sync_in & MS_CLOCK) {
                    uint32_t per = clk_follow ? (e.ms - clk_last_ms) * 1000u : 0u;
                    clk_last_ms = e.ms;
                    clk_follow = 1; clk_lost = 0;
                    player_ext_clock(++clk_n, e.ms, per);
                }
            } else if (st == 0xFAu) {               /* START */
                if (prj.midi_sync_in & MS_TRANSPORT) {
                    clk_n = 0; clk_follow = 0; clk_lost = 0; clk_last_ms = e.ms;
                    player_play_song(0);            /* the master starts the song from its start */
                }
            } else if (st == 0xFBu) {               /* CONTINUE */
                if (prj.midi_sync_in & MS_TRANSPORT) {
                    clk_n = 0; clk_follow = 0; clk_lost = 0; clk_last_ms = e.ms;   /* (counted from here, as START's) */
                    if (prj.midi_sync_in & MS_CLOCK) player_ext_clock(0, e.ms, 0);
                    player_continue();          /* (from the song position, where one came since the stop) */
                }
            } else if (st == 0xFCu) {               /* STOP */
                if (prj.midi_sync_in & MS_TRANSPORT) player_pause();
            }
        } else if (st == 0xF2u) {                   /* song position: in 1/16 notes, the low seven bits first */
            if (prj.midi_sync_in & MS_SPP) {
                uint32_t spp = e.m[1] | ((uint32_t)e.m[2] << 7);
                /* one song row is a 16-step phrase, i.e. one bar at 4/4, so 16 sixteenths. (The M8 does not
                 * publish its own mapping; this is F8 Tracker's convention, and this division is the one line to
                 * change if it should be another.) */
                uint32_t row = spp / 16u;
                if (row >= F8_SONG_ROWS) row = F8_SONG_ROWS - 1;
                player_song_pos((int)row);      /* (stopped: CONTINUE's place, and silent till then) */
            }
        } else if (st >= 0x80u && st < 0xF0u) {     /* a channel message: notes, CCs, program change */
            midi_channel_msg(e.m[0], e.m[1], e.m[2]);
        }
    }
    /* the clock stopped coming: play on at the last tempo, and say so once */
    if ((prj.midi_sync_in & MS_CLOCK) && clk_follow && !clk_lost && plat_ms() - clk_last_ms > 500u) {
        clk_lost = 1; clk_follow = 0;
        ui_say("CLOCK LOST");
    }
}

void app_audio(int16_t *lr, int frames)
{
    plat_c2_wait();
    player_audio(lr, frames);
}

void app_audio_out(void (*out)(const int32_t *lr, int at, int n)) { player_out = out; }
void app_audio_usb(void (*usb)(const int32_t *lr, const int16_t *click, int n)) { player_usb = usb; }

void app_sysex(const uint8_t *msg, uint32_t n)
{
    /* the transfer (store/xfer.h): the project slots to and from a page */
    player_view_t v;
    player_view(&v);
    xfer_sysex(msg, n, (v.mode != PM_STOP ? XFER_PLAYING : 0u) | (ui_unsaved() ? XFER_UNSAVED : 0u), save_current());
}

uint32_t app_unsaved(void) { return ui_unsaved(); }
