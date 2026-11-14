/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* The app (app.h): the project, the sound, the player and the screens, tied to the platform (plat.h). */
#include <string.h>
#include "app.h"
#include "store/save.h"
#include "plat.h"
#include "seq/model.h"
#include "seq/player.h"
#include "snd/voice.h"
#include "ui/ui.h"

void app_init(void)
{
    model_new();
    save_boot();                        /* (the newest save, if any) */
    snd_init();
    player_init();
    ui_init();
}

void app_poll(void)
{
    ui_poll();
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
    (void)msg; (void)n;                 /* (project transfer over SysEx: later) */
}

uint32_t app_unsaved(void) { return ui_unsaved(); }
