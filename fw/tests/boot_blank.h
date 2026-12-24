/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* app_init for the tests: a power-on, but a new song and not the demo song (save.h's save_demo) where no project is
 * saved, so a test starts from what model_new makes */
#ifndef F8_BOOT_BLANK_H
#define F8_BOOT_BLANK_H
#include "seq/model.h"
#include "store/save.h"
#include "store/settings.h"
void app_init(void);
/* PAD LAYOUT CENTER: the suites' pad keys are that layout's (flow_test's own checks cover WIDE, the default) */
static void boot_blank(void) { app_init(); settings.pad_layout = 0; if (save_current() < 0) model_new(); }
#endif
