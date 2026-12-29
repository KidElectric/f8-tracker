/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The sample bank: the user's own samples for the SAMPLER, in the flash at 0x93000-0xCB000 (224 KB), uploaded from
 * the page while the FM-1 runs (PLAN.md, F8 TRACKER step 2). The region was the projects' (save.c's copies 0-13):
 * it becomes the bank's when CLAIMED -- bank_claim moves a project saved in a slot there to a copy outside it, then
 * erases the region and writes an empty bank. Until then the region is the projects', as before.
 *
 * THE BANK (version 1), the region as a file: its first block the header (bank_hdr_t; the block's rest erased),
 * then the samples' data from offset 0x1000 on. Each entry: its name, where its data is and how long, its frames,
 * its rate, a 16-bit id (the CRC of its data, for an instrument to know the sample it was made with) and its
 * slices (0: none; a table of u32 frame starts at slice_at, 4-aligned, or, slice_at 0, that many even ones). The
 * data is IMA ADPCM (the standard step table and index changes) in blocks of BANK_BLOCK_FRAMES frames, each block
 * the decoder's state first -- i16 the predictor and u8 the step index (0-88) *before* the block's first frame, u8 0
 * -- then the block's 128 nibbles, low nibble first: 128 frames a block (not WAV's 129: its header sample is a frame
 * of its own, here it is only the state), any frame a block's decoding away. The id is never 0 (0: an instrument
 * with no bank sample chosen). The header's CRC covers the header; its `crc` the data from 0x1000 to `total`. A CRC
 * says the bytes are what the page wrote, not that they are sane: the player clamps what it reads (an index over
 * 88, a slice past the end).
 *
 * Claimed: a header whole and right (magic, version, its CRC). Usable: claimed and its data's CRC right too -- a
 * bank whose data is not (an upload cut short) is no samples, never a crash. Main loop only, as save.c. */
#ifndef F8_BANK_H
#define F8_BANK_H
#include <stdint.h>

#define BANK_AT 0x93000u
#define BANK_END 0xCB000u
#define BANK_BYTES (BANK_END - BANK_AT)         /* 224 KB, its header block included */
#define BANK_DATA 0x1000u                       /* where the data starts, from BANK_AT */
#define BANK_ENTRIES 16
#define BANK_NAME 10
#define BANK_BLOCK_FRAMES 128
#define BANK_BLOCK_BYTES (4u + BANK_BLOCK_FRAMES / 2u)   /* the state, then 64 bytes of nibbles */

typedef struct {                        /* 32 bytes: the header must fit one message (xfer.h's END, 640 on the wire) */
    char name[BANK_NAME];
    uint8_t slices, flags;
    uint32_t off, len, frames;          /* its data: from BANK_AT; bytes; samples */
    uint32_t slice_at;                  /* the slices' table (u32 frame starts), from BANK_AT; 0: even slices */
    uint16_t rate, id;                  /* Hz; the CRC-16 (CCITT) of its data */
} bank_entry_t;
typedef struct bank_hdr_s {
    char magic[4];                      /* "FM8S" */
    uint8_t version, count, rsv[2];
    uint32_t total, crc;                /* the file's bytes (header block included); the data's CRC-32 */
    bank_entry_t e[BANK_ENTRIES];
    uint32_t hcrc;                      /* the bytes before it */
} bank_hdr_t;
typedef char bank_entry_is_32[sizeof(bank_entry_t) == 32 ? 1 : -1];
typedef char bank_hdr_is_532[sizeof(bank_hdr_t) == 532 ? 1 : -1];

enum { BANK_OK, BANK_E_FLASH = -1, BANK_E_FULL = -2, BANK_E_BAD = -3, BANK_E_UNCLAIMED = -4, BANK_E_NONE = -5 };

void bank_init(void);                   /* at start-up: claimed? usable? */
int bank_claimed(void);                 /* 1: the region is the bank's (save.c leaves it alone) */
const bank_hdr_t *bank_usable(void);    /* the header, if the bank is usable; else null */
int bank_claim(void);                   /* BANK_OK, BANK_E_FULL (no room outside for a slot's project: nothing
                                         * changed), BANK_E_FLASH. Old slots' saves in the region are lost: the
                                         * page offers them first */
/* the bank as a file (the transfer's): bank_file_total (0: unclaimed), read, and written as save.h's are: begin
 * (an empty bank written, the data's blocks erased), the data's pages (offsets BANK_DATA on), end with the header */
uint32_t bank_file_total(uint32_t *crc);
uint32_t bank_hcrc(void);               /* its header's own CRC (0: unclaimed): the data's alone does not tell two banks
                                         * apart, as a renamed or deleted sample leaves the data as it was */
/* what is in the flash now, whatever the header says (after an upload cut short it says nothing): out[i] the CRC-32 of
 * the 4 KB block at BANK_DATA + i * 4 KB, the last one's up to total only. Their number, or BANK_E_* */
#define BANK_BLOCKS ((BANK_BYTES - BANK_DATA) / 0x1000u)
int bank_file_sums(uint32_t total, uint32_t out[BANK_BLOCKS]);
int bank_file_read(uint32_t off, uint8_t *out, uint32_t n);
#define BANK_MAP ((BANK_BLOCKS + 7u) / 8u)
int bank_file_begin(uint32_t total, const uint8_t *map);   /* map: BANK_MAP bytes, bit i the data's block i, to be erased and
                                         * written again; the others stay as they are, and take no page. Null: all */
int bank_file_page(uint32_t off, const uint8_t *data, uint32_t n);
int bank_file_end(const uint8_t *head, uint32_t n);
void bank_file_abort(void);
int bank_erase(void);                   /* an empty bank (still claimed): BANK_OK or BANK_E_FLASH */
uint32_t bank_crc32(uint32_t c, const uint8_t *p, uint32_t n);
/* the sound's view: fn is told the bank to play (its header, read in place; null: none) whenever that changes --
 * null *before* anything in the region is erased or written (the audio never reads a block being rewritten), the
 * header again once the bank is read back usable. app.c's hands it to snd_bank_set. bank_drop: null now (save_wipe's,
 * before it erases the region) */
void bank_on_change(void (*fn)(const bank_hdr_t *h));
void bank_drop(void);

#endif
