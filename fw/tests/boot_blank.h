/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* app_init for the tests: a power-on, but a new song and not the demo song (save.h's save_demo) where no project is
 * saved, so a test starts from what model_new makes */
#ifndef F8_BOOT_BLANK_H
#define F8_BOOT_BLANK_H
#include "seq/model.h"
#include "store/save.h"
void app_init(void);
static void boot_blank(void) { app_init(); if (save_current() < 0) model_new(); }
#endif
