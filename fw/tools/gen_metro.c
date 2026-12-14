/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* fw/core/snd/metro.h: SETTINGS' METRONOME's two hits, rendered here from DRUMSYN's own RIM (drum_lane.c, the
 * designed settings) so the metronome is the instrument's sound: the bar's first beat at C-5, the rest at C-4.
 * Kept in the tree, as click.h; the same build gives the same bytes: sh fw/tools/gen_metro.sh
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "snd/drum_lane.h"
#include "snd/voice.h"
#include "plat.h"

/* the platform, for the link alone: the core is linked whole, as the host tests do, and only the drum lane runs */
uint32_t plat_ms(void) { return 0; }
uint32_t plat_us(void) { return 0; }
void plat_input(plat_input_t *in) { memset(in, 0, sizeof *in); }
uint32_t plat_notes(void) { return 0; }
void plat_led(int id, uint8_t level) { (void)id; (void)level; }
void plat_lcd_rows(int y, int h, const uint16_t *px) { (void)y; (void)h; (void)px; }
int plat_screen_lost(void) { return 0; }
void plat_cpu(plat_cpu_t *c, int reset) { memset(c, 0, sizeof *c); (void)reset; }
void plat_output(int mono, int db) { (void)mono; (void)db; }
void plat_usb_gain(int db) { (void)db; }
const uint8_t *plat_flash_ptr(uint32_t a) { (void)a; return 0; }
int plat_flash_read(uint32_t a, void *d, uint32_t n) { (void)a; (void)d; (void)n; return -1; }
int plat_flash_erase(uint32_t a) { (void)a; return -1; }
int plat_flash_prog(uint32_t a, const void *s, uint32_t n) { (void)a; (void)s; (void)n; return -1; }
uint32_t plat_fw_end(void) { return 0x50000; }
int plat_sysex_send(const uint8_t *m, uint32_t n) { (void)m; (void)n; return 0; }
int plat_battery(void) { return -1; }
void plat_fault(const char *why) { fprintf(stderr, "FAULT: %s\n", why); exit(2); }

#define MAX_N 4096                      /* 93 ms at most: the rim is shorter */

static int render(int note, int16_t *out)
{
    static int32_t acc[MAX_N];
    int16_t blk[SND_BLOCK];
    drum_lane_init();
    drum_lane_strike(0, DR_RIM, note, 100, 128, 128, 128, 128);
    int n = 0;
    while (n < MAX_N && !drum_lane_done(0)) {
        drum_lane_render(0, blk, SND_BLOCK);
        for (int i = 0; i < SND_BLOCK && n < MAX_N; i++) acc[n++] = blk[i];
    }
    int peak = 1;
    for (int i = 0; i < n; i++) peak = abs(acc[i]) > peak ? abs(acc[i]) : peak;
    int last = 0;                       /* (the tail under 1/256 of the peak: cut, then a 64-frame fade) */
    for (int i = 0; i < n; i++) if (abs(acc[i]) * 256 > peak) last = i;
    n = last + 1;
    for (int i = 0; i < n; i++) {
        int32_t v = acc[i] * 16384 / peak;   /* (peak 16384, half scale: as the pad click, so one gain table) */
        if (n - i < 64) v = v * (n - i) / 64;
        out[i] = (int16_t)v;
    }
    return n;
}

static void emit(const char *name, const int16_t *s, int n)
{
    printf("#define %s_N %d\n", name, n);
    printf("static const int16_t %s[%s_N] PLAT_C2_RO = {", name, name);
    for (int i = 0; i < n; i++) printf("%s%d,", i % 12 ? " " : "\n    ", s[i]);
    printf("\n};\n\n");
}

int main(void)
{
    static int16_t hi[MAX_N], lo[MAX_N];
    int nh = render(72, hi), nl = render(60, lo);   /* C-5, C-4 */
    printf("/* SPDX-License-Identifier: GPL-3.0-only\n * Copyright (C) 2026 F8 Tracker contributors */\n");
    printf("/* SETTINGS' METRONOME: DRUMSYN's RIM, designed settings, made by fw/tools/gen_metro.c (do not edit):\n"
           " * 44.1 kHz, int16, peak 16384 (half scale, as the pad click). METRO_HI: the bar's first beat (C-5);\n"
           " * METRO_LO: the others (C-4). Read in place from the flash. */\n");
    printf("#ifndef F8_METRO_H\n#define F8_METRO_H\n#include <stdint.h>\n#include \"../plat.h\"\n\n");
    emit("METRO_HI", hi, nh);
    emit("METRO_LO", lo, nl);
    printf("#endif\n");
    return 0;
}
