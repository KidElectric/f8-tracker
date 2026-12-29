/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The transfer: the project slots to and from a page (F8 Tracker's one page, the emulator's page) over SysEx, while
 * the FM-1 runs -- PLAN.md, F8 TRACKER, step 1. A slot's file is its copy in the flash, the header page and the
 * stream (save.h: save_file_*), so a downloaded project is a save as written, and any save loads from it.
 *
 * THE PROTOCOL (version 1): SysEx F0 7D 50 54 cmd payload F7, the payload 7 bytes in 8 (each group of up to 7
 * bytes: a byte of their top bits, bit i the top bit of the group's byte i, then the bytes' low 7 bits; as PT/FM's
 * seed protocol, fw/web/seed.js). Numbers little-endian. The page asks; the device answers each message once:
 *   50 LIST                  -> 51 LISTED: u8 version (1), u8 flags (bit 0 playing, bit 1 edits not saved),
 *                               u8 the slot last loaded or saved (FF none), u8 slots N, u8 slots W a file may be
 *                               written into (0 .. W-1; W .. N-1 are OLD slots: read and erased, never written --
 *                               save.h); the bank (bank.h): u8 bit 0 claimed, bit 1 usable, u8 its entries, u32 its
 *                               file's bytes (0: unclaimed), u32 its data's CRC, u32 the region's bytes; then
 *                               N x 21: u8 state (bit 4: the save is in the bank's region, which CLAIM erases; low
 *                               bits 0
 *                               empty, 1 a save this firmware loads, 2 a save of another format), u32 the file's
 *                               bytes, u32 the stream's CRC-32 (zlib's), 12 bytes the project's NAME (0-padded);
 *                               then (2026-12-01 on; a LISTED without it: no library slot) the library: u8 1, u8 its
 *                               entries, u32 the CRC-32 of its file's entry pages (each 4 KB group's 15 after its header page)
 *   52 READ  u8 slot, u32 offset, u16 n (256 at most)
 *                            -> 53 DATA: u8 slot, u32 offset, the bytes (fewer at the file's end); or an ACK
 *   54 BEGIN u8 slot (under W), u32 the file's bytes (a free copy erased)            -> ACK (NONE: an old slot)
 *   55 CHUNK u32 offset (256 on, a multiple of 256), its page's bytes (256; the last fewer) -> ACK (extra: offset)
 *   56 END   the file's first bytes (its header: 40 at least; the whole first page is fine)
 *            (read back against the header's CRC; then the header, with this device's slot and next number) -> ACK
 *   57 ERASE u8 slot                                                                  -> ACK
 *   58 CLAIM the bank's region from the projects: a slot's project there moved out, then the region erased and an
 *            empty bank written (FULL: no room outside for every one, nothing done)  -> ACK
 * Slot 80 is the bank (bank.h: its file the region, header block and data) in READ, BEGIN (and the CHUNKs and END
 * after it) and ERASE (an empty bank); UNCLAIMED until a CLAIM. Slot 81 is the instruments' library (save.h: its file
 * the 8 groups' blocks, 32 KB) in READ, BEGIN, the CHUNKs from offset 0 (each group written as it completes: a
 * group's header page first), END (its payload unread: OK once every group is in) and ERASE (the library emptied).
 * Slot 82 is the custom theme (settings.h; theme page): a 60-byte file -- "F8TH", u8 1 (format), u8 16 (roles), 2 zero
 * bytes, 16 x RGB (R, G, B), u32 the CRC-32 of the 56 bytes before it -- in READ, BEGIN (total 60), a CHUNK at offset
 * 0, and END (its payload unread: the file is checked whole, then it is the custom theme, shown at once and
 * kept with the settings). Unlike the slots it is not refused while the player runs: it touches no flash here (the
 * settings' record goes a moment later, as for any change on the settings page). LISTED ends with its block: u8 1,
 * u32 the CRC-32 of the file now. A LISTED without it: no theme slot. After it (2026-12-28 on) u32 the CRC-32 of the
 * bank's header (0 unclaimed): the bank's own mark, as its data's CRC stays when a sample is renamed or taken out.
 *   59 WIPE  "WIPE" (4 bytes: no stray message erases)  -> ACK once done (seconds): the FM-1 as new -- every project,
 *            the bank (unclaimed), the library, the settings back to factory, a new song open. The app's to do
 *            (xfer_on_wipe); the install page's CLEAN INSTALL
 *   5A SUMS  u8 slot (80, the bank), u32 the bytes of the file to be written (2026-12-28 on; before: BAD_MSG)
 *                            -> 5B SUMMED: u32 a block, the CRC-32 of each 4 KB of the bank's region from its data on as the
 *                               flash has it, the last up to those bytes only; or an ACK
 *            A BEGIN of the bank may then name the blocks to write: 7 bytes after its total, bit i the i-th of them.
 *            Only those are erased, and take CHUNKs; END checks the whole bank as ever
 *   5F ABORT the write under way dropped (the slot keeps its last save)               -> ACK
 *   5E ACK   u8 the command answered, u8 result (XR_), u32 extra
 * BEGIN, CHUNK, END, ERASE, CLAIM, WIPE and SUMS are refused (BUSY) while the player runs, and a refused one drops the write under
 * way. A write cut short at any point leaves the slot's last save; another BEGIN starts over. Messages of this
 * prefix outside 50-5F are not the transfer's (the debug page's, the panel's) and get no answer from it. */
#ifndef F8_XFER_H
#define F8_XFER_H
#include <stdint.h>

#define XFER_VERSION 1
#define XFER_DATA 256                   /* a message's data at most: a page */
enum { XF_LIST = 0x50, XF_LISTED, XF_READ, XF_DATA, XF_BEGIN, XF_CHUNK, XF_END, XF_ERASE, XF_CLAIM, XF_WIPE,
       XF_SUMS, XF_SUMMED,
       XF_ACK = 0x5E, XF_ABORT = 0x5F };
enum { XR_OK, XR_BAD_MSG, XR_NONE, XR_BUSY, XR_BIG, XR_BAD_FILE, XR_NOT_BEGUN, XR_FLASH, XR_FULL, XR_UNCLAIMED };
#define XFER_BANK 0x80                  /* the slot that is the bank */
#define XFER_LIB 0x81                   /* the slot that is the instruments' library */
#define XFER_THEME 0x82                 /* the slot that is the custom theme (a 60-byte file, below) */
#define XFER_THEME_BYTES 60u
#define XFER_PLAYING 1u                 /* flags: the player runs */
#define XFER_UNSAVED 2u                 /* flags: edits not saved */

/* a SysEx (F0 .. F7, whole) of F8 Tracker's prefix; flags: XFER_*; cur: the slot last loaded or saved (-1 none).
 * Main loop only (it reads and writes the flash) */
void xfer_on_wipe(int (*fn)(void));     /* WIPE's work (app.c): 0 done, else the flash refused */
void xfer_sysex(const uint8_t *msg, uint32_t n, uint32_t flags, int cur);

#endif
