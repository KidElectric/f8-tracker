/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors; after PT/FM's txt.c, Copyright (C) 2026 Vasily Kazantsev */
/* F8 Tracker keeps its texts as plain strings (no packed table): txt.h's API over them. */
#include <string.h>
#include "txt.h"

const char *ui_txt_s(const char *s) { return s; }
const char *ui_txt_n(int id) { (void)id; return ""; }
int txt_unpack(int id, char *dst, int max) { (void)id; if (max > 0) dst[0] = 0; return 0; }
const uint16_t TXT_COUNT = 0;
const txt_help_t TXT_HELP[1] = { { "", 0, 0 } };
const uint8_t TXT_HELP_N = 0;
const uint16_t TXT_HELP_PAGES[1] = { 0 };
const uint16_t TXT_HELP_SHARED = 0;
const uint8_t TXT_HELP_SHARED_N = 0;

static char rot[4][48];
static int nrot;
const char *ui_txt_v(const char *t, const char *v)
{
    char *b = rot[nrot++ & 3];
    int n = 0;
    int done = 0;
    for (; *t && n < 47; t++) {
        if (*t == '#' && !done) {
            done = 1;
            for (const char *p = v; *p && n < 47; p++) b[n++] = *p;
        } else
            b[n++] = *t;
    }
    b[n] = 0;
    return b;
}
