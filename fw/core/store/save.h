/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* Projects in the flash: SAVE_SLOTS of them, PROJECT_001 to PROJECT_008, and a library of INST_SLOTS instruments
 * (save.c says how). Main loop only (the
 * flash's erase and program borrow the screen's buffer and hold the audio off while they run: a save makes a gap
 * in the sound). */
#ifndef F8_SAVE_H
#define F8_SAVE_H
#include <stdint.h>
#include "seq/model.h"

/* SAVE_SLOTS is where a project is saved: 8 (PLAN.md, F8 TRACKER step 2: the room for the sample bank comes from the
 * projects', and the page keeps the rest on the computer). Before 2026-11-30 there were 22: a save may still name
 * slot 9-22 -- an OLD slot, which loads, deletes and downloads as any but takes no new save. SAVE_SLOTS_ALL is every
 * slot a save may name, the lists' size */
#define SAVE_SLOTS 8
#define SAVE_SLOTS_ALL 22

typedef struct {
    uint8_t used;                       /* a save is there */
    uint8_t ok;                         /* this firmware can load it (0: another format: listed, not loadable) */
    char name[F8_NAME];                /* its project's NAME */
} save_slot_t;

enum { SAVE_OK, SAVE_E_BIG = -1, SAVE_E_FLASH = -2, SAVE_E_NONE = -3, SAVE_E_FORMAT = -4, SAVE_E_BAD = -5 };

void save_scan(save_slot_t out[SAVE_SLOTS_ALL]);   /* what each slot holds, the old ones too */
int save_write(int slot);               /* the project (prj) into slot (0 .. SAVE_SLOTS - 1): SAVE_OK, SAVE_E_BIG (it does not fit a
                                         * slot: nothing written), SAVE_E_FLASH (a write failed: the slot's last
                                         * save stands) */
int save_load(int slot);                /* slot into prj: SAVE_OK, or an error and prj as it was */
int save_delete(int slot);              /* slot emptied: SAVE_OK or SAVE_E_FLASH */
void save_wipe(void);                   /* every slot's every copy erased (FACTORY RESET's half) */
int save_boot(void);                    /* at start-up: the last project opened (the settings' last_slot; its newest
                                         * save, or a new project in the slot with none), else the newest save;
                                         * -1 with neither (prj as it is) */
/* PREVIEW (the LOAD list's PLAY): another slot's project in prj to listen to, the open one waiting. With edits to
 * keep, it waits in the held song -- the free copy, under a header slot no list shows -- and comes back whole from
 * it; with none, the caller loads its slot again. save_preview changes neither the open slot nor the last one. */
int save_hold(void);                    /* prj into the free copy: SAVE_OK, SAVE_E_FLASH (no free copy, or a failed write),
                                         * SAVE_E_BIG */
int save_hold_restore(void);            /* the held song into prj, the open slot as it was, the hold erased: SAVE_OK,
                                         * SAVE_E_NONE (none held), SAVE_E_BAD (prj as it was, the hold kept) */
void save_hold_drop(void);              /* the hold erased (the previewed song taken instead) */
int save_hold_exists(void);
int save_preview(int slot);             /* slot into prj: SAVE_OK, SAVE_E_NONE (empty), SAVE_E_FORMAT, SAVE_E_BAD */
int save_recovered(void);               /* 1: this boot found a held song (a preview the power cut) and gave it back:
                                         * the edits in it are not saved anywhere else */
/* The demo song (demo_song.h) is PROJECT_008 while nothing is saved there: it loads and previews as a save does, takes
 * no flash, and a save into the slot replaces it (that save deleted, it is back). save_scan lists what the flash
 * holds, so not it: save_is_demo says so */
#define SAVE_DEMO_SLOT (SAVE_SLOTS - 1)
#define SAVE_DEMO_NAME "F8-DEMO"
int save_is_demo(int slot);
int save_demo(void);                    /* the demo song into prj, whatever the slot holds */
int save_current(void);                 /* the slot last loaded or saved, or -1 */
uint32_t save_size(void);               /* the bytes prj takes in a slot (its room: SAVE_ROOM) */
#define SAVE_ROOM (0x4000u - 256u)

/* a slot as a file (the transfer's, store/xfer.c): its copy's bytes, the header page (256 B) and the stream, so a
 * file is any save as written. Writing: begin (a free copy erased), the stream's pages (offsets 256 on, each a
 * whole page but the last), end with the file's header (read back against its CRC, then the header with this
 * slot and the next sequence number). Cut short: the slot keeps its last save. Main loop only, as the rest */
int save_file_info(int slot, uint32_t *total, uint32_t *crc, int *ok);   /* 1: a file there (its bytes, the
                                         * stream's CRC, 1 if this firmware loads it) */
int save_file_read(int slot, uint32_t off, uint8_t *out, uint32_t n);   /* SAVE_OK, SAVE_E_NONE, SAVE_E_BAD */
int save_file_begin(int slot, uint32_t total);   /* SAVE_OK, SAVE_E_BIG (over a copy), SAVE_E_FLASH */
int save_file_page(uint32_t off, const uint8_t *data, uint32_t n);
int save_file_end(const uint8_t *head, uint32_t n);   /* SAVE_OK, SAVE_E_BAD (not a save, or pages missing) */
void save_file_abort(void);
int save_region_free(void);             /* bank.c's: the slots' projects out of the bank's region */
int save_file_in_region(int slot);      /* 1: its save is in the bank's region, not yet claimed */

/* the instruments' library: an instrument with its own table (tables 00-7F: the instrument's of that number) */
#define INST_SLOTS 120
typedef struct {
    uint8_t used, type;                 /* type: IT_ */
    char name[F8_NAME];
} inst_slot_t;
void inst_lib_scan(inst_slot_t out[INST_SLOTS]);
int inst_lib_write(int slot, int inst);   /* instrument inst (and table inst) into slot: SAVE_OK or SAVE_E_FLASH (the
                                         * slot's last stands) */
int inst_lib_peek(int slot, f8_inst_t *out);   /* slot's instrument, as inst_lib_scan last found it: SAVE_OK or SAVE_E_NONE */
int inst_lib_load(int slot, int inst);   /* slot into instrument inst and its table: SAVE_OK, SAVE_E_NONE, SAVE_E_BAD */
int inst_lib_delete(int slot);          /* slot emptied (power-cut safe as a save) */
void inst_lib_wipe(void);               /* every block erased (FACTORY RESET's half) */
/* the library as a file (the transfer's): INST_LIB_FILE bytes, each group's newest block (8 x 4 KB; a group with none
 * all FF), written group by group (each group as a save: a cut leaves it as it was). page: 256 bytes at a multiple of
 * 256, in order (the last again: a retry). end: SAVE_OK once every group is in, SAVE_E_BAD if any is missing */
#define INST_LIB_FILE (8u * 4096u)
uint32_t inst_lib_file_crc(int *entries);   /* the CRC-32 (zlib's) of the file's entry pages (each group's 15 after
                                         * its header: the headers' sequence numbers are the device's own), and the
                                         * entries it holds */
int inst_lib_file_read(uint32_t off, uint8_t *out, uint32_t n);
int inst_lib_file_begin(uint32_t total);
int inst_lib_file_page(uint32_t off, const uint8_t *data, uint32_t n);
int inst_lib_file_end(void);
void inst_lib_file_abort(void);

/* (save_test's) the stream in memory, the command ids, what the stream covers */
uint32_t save_encode_mem(uint8_t *out, uint32_t cap);   /* prj's stream: its length, 0 no room */
int save_decode_mem(const uint8_t *in, uint32_t n);     /* into prj over model_new: SAVE_OK or SAVE_E_BAD */
extern int save_decode_rev;             /* the REVISION save_decode_mem reads its stream as (its default: today's) */
int save_cmd_id(int cmd);               /* a command's id in a save (0: none) */
int save_cmd_of(int id);                /* an id's command (FX_NONE: unknown) */
uint32_t inst_lib_entry_size(int inst); /* instrument inst's library page's bytes (over 256: too big) */
const uint8_t *save_prj_covered(uint32_t *n);

#endif
