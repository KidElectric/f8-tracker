// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 F8 Tracker contributors
// The transfer's page side (fw/core/store/xfer.h has the protocol): the FM-1's project slots listed, read out as
// files, written back and erased, over any transport that carries SysEx -- Web MIDI to the FM-1, or the emulator's
// web_sysex_push / web_sysex_out. A classic script (pages open from file://): window.F8_xfer, or module.exports.
//
//   const s = F8_xfer.session({ send(bytes), listen(fn) -> unlisten })   send: a whole SysEx (F0 .. F7);
//                                                                        listen: fn(bytes) for each one received
//   await s.list()             -> { version, playing, unsaved, current, writable, bank: { claimed, usable, count,
//                                  bytes, crc, room }, slots: [{ slot, state: "empty" | "ok" | "other", bytes, crc,
//                                  name, old, inRegion }] }   (writable: the slots a file may be written into,
//                                  0 .. writable-1, the others old: read and erased only; inRegion: the save is in
//                                  the bank's region, which claim() erases -- a writable slot's is moved first)
//   await s.read(slot, p?)     -> Uint8Array, the slot's file (p(done, total) as it comes)
//   await s.write(slot, file, p?)   the file into the slot; checked after against LIST's CRC
//   await s.erase(slot)
//   await s.claim(givingUp)    the bank's region from the projects. Old slots' saves in the region are LOST: the
//                              caller names each one it knowingly gives up (downloaded, or the user said so) in
//                              givingUp, an array of slot numbers; any it does not name and claim() refuses
//                              ("unconfirmed"), sending nothing
//   await s.wipe()             the FM-1 as new: every project, the samples, the library, the settings; checked by LIST after
//   await s.readBank(p?), s.writeBank(file, p?), s.eraseBank()   the sample bank as a file (fw/core/store/bank.h).
//                              writeBank sends only the 4 KB blocks the FM-1 does not have already (firmware 0.1.7 on; an
//                              earlier one: all of it) and returns the bytes of samples sent; its p counts those
//   F8_xfer.sameBank(l.bank, file)    the FM-1's bank (LIST's) is this file
//   await s.readLib(p?), s.writeLib(file, p?), s.eraseLib()      the instruments' library as a file (save.h: 32 KB,
//                              its 8 groups' blocks); list().library null when the firmware has no library slot
//   await s.readTheme(p?), s.writeTheme(file, p?)    the custom theme as a file (60 bytes: "F8TH", 1, 16, 0, 0, sixteen
//                              RGBs, a CRC-32); list().theme null when the firmware has no theme slot. Not refused
//                              while the FM-1 plays. F8_xfer.checkTheme(file) -> { ok, colors: [[r, g, b] x 16], why }
//   await F8_xfer.backup(s, p?)        -> Uint8Array, a .f8bak: every slot with a file (the old ones too), the bank
//                                         (claimed), the library (when it has one)
//   F8_xfer.unpackBackup(bytes)        -> { ok, why, info, projects: [{ slot, file, name }], bank, library, theme }
//   F8_xfer.restorePlan(list, b, { emptyOthers })  -> [{ what: "write" | "erase" | "same" | "skip" | "bank" |
//                                         "library" | "theme" | "claim", slot, name, why }]: what restore() will do, nothing sent
//   await F8_xfer.restore(s, b, { emptyOthers, claim(list) -> bool, progress(text, done, total) })   the plan done,
//                                         returned (the bank's step a "skip" if claim() said no)
//   F8_xfer.check(file)        -> { ok, name, bytes, crc, why }: a project file as the device will judge it
//   F8_xfer.renamed(file, name) -> a copy of a project file under another NAME (its header's and its NAME record's,
//                              as the FM-1 writes them: 11 characters of " A-Z0-9-.", padded with "-"), the CRCs
//                              made again; F8_xfer.cleanName(text) -> the name as the FM-1 takes it
//   F8_xfer.showName(name)     -> a name without the FM-1's padding (its trailing "-" and spaces)
//   F8_xfer.checkBank(file)    -> { ok, count, bytes, crc, why }: a bank file the same
// Errors: an Error with .code ("timeout", "busy", "none", "big", "badfile", "flash", "badmsg", "notbegun") and a
// message the page can show.
(function (root) {
"use strict";

const PREFIX = [0xF0, 0x7D, 0x50, 0x54];
const CMD = { LIST: 0x50, LISTED: 0x51, READ: 0x52, DATA: 0x53, BEGIN: 0x54, CHUNK: 0x55, END: 0x56, ERASE: 0x57,
    CLAIM: 0x58, WIPE: 0x59, SUMS: 0x5A, SUMMED: 0x5B, ACK: 0x5E, ABORT: 0x5F };
const CODE = ["ok", "badmsg", "none", "busy", "big", "badfile", "notbegun", "flash", "full", "unclaimed"];
const BANK = 0x80, BANK_DATA = 0x1000, BANK_BYTES = 0x38000, BANK_HDR = 16 + 16 * 32 + 4, BLOCK = 4096;
const LIB = 0x81, LIB_BYTES = 8 * 4096;
const THEME = 0x82, THEME_BYTES = 60;
// the library's check, as LIST gives it: its entry pages (each 4 KB group's 15 after its header page: the headers'
// sequence numbers are the device's own, new at every write)
function libCrc(f) { let c = 0xFFFFFFFF; for (let g = 0; g < 8; g++) for (let i = g * 4096 + PAGE; i < (g + 1) * 4096; i++) c = CRC_T[(c ^ f[i]) & 0xFF] ^ (c >>> 8); return (c ^ 0xFFFFFFFF) >>> 0; }
const TEXT = {
    timeout: "the FM-1 did not answer",
    busy: "the FM-1 is playing: stop it first",
    none: "that slot is empty (or an old slot, which takes no new project)",
    big: "the file is bigger than a slot",
    badfile: "not a whole F8 Tracker project (or a page was lost on the way): nothing was changed",
    flash: "the FM-1's flash refused a write: the slot keeps its last save",
    full: "no room for the projects outside the bank's region: delete an old slot or two first",
    unclaimed: "the FM-1 has no sample bank yet: claim its room first",
    unconfirmed: "old projects are in the room the samples need: download them (or say they can go) first",
    nolib: "this FM-1's firmware cannot send its instrument library: update it",
    notheme: "this FM-1's firmware has no custom theme to send: update it",
    badmsg: "the FM-1 did not understand a message (an older firmware?)",
    notbegun: "the write was not under way any more (the FM-1 restarted?)",
};
const PAGE = 256, HDR = 40, COPY = 0x4000, NAME = 12;

function fail(code, detail) { const e = new Error(TEXT[code] + (detail ? ` (${detail})` : "")); e.code = code; return e; }

function pack7(d) {                     // 7 bytes in 8: a group's top bits, then the low 7 bits
    const out = [];
    for (let i = 0; i < d.length; i += 7) {
        const g = d.slice(i, i + 7);
        let top = 0;
        g.forEach((b, j) => { top |= (b >> 7) << j; });
        out.push(top, ...g.map((b) => b & 0x7F));
    }
    return out;
}
function unpack7(p) {
    const out = [];
    for (let i = 0; i < p.length;) {
        const top = p[i++];
        for (let j = 0; j < 7 && i < p.length; j++, i++) out.push((p[i] & 0x7F) | (((top >> j) & 1) << 7));
    }
    return Uint8Array.from(out);
}
const r32 = (b, o) => (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;
const w32 = (v) => [v & 255, (v >>> 8) & 255, (v >>> 16) & 255, (v >>> 24) & 255];
const CRC_T = (() => { const t = new Uint32Array(256); for (let i = 0; i < 256; i++) { let c = i; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; t[i] = c >>> 0; } return t; })();
function crc32(b, from = 0, to = b.length) { let c = 0xFFFFFFFF; for (let i = from; i < to; i++) c = CRC_T[(c ^ b[i]) & 0xFF] ^ (c >>> 8); return (c ^ 0xFFFFFFFF) >>> 0; }
const text = (b, o, n) => { let s = ""; for (let i = 0; i < n && b[o + i]; i++) s += String.fromCharCode(b[o + i]); return s; };

// a file as the device will judge it: the header whole (magic, its CRC), its length the file's, the stream's CRC
function check(f) {
    const bad = (why) => ({ ok: false, why });
    if (!f || f.length < PAGE + 8) return bad("too short to be a project");
    if (f.length > COPY) return bad("bigger than a slot");
    if (text(f, 0, 4) !== "FM8P") return bad("not an F8 Tracker project");
    if (crc32(f, 0, 36) !== r32(f, 36)) return bad("its header is damaged");
    // (hdr_t, save.c: magic 0, format 4, slot 5, REVISION 6, seq 8, len 12, the stream's CRC 16, layout 20, name 24,
    // its own CRC 36 over the 36 before it)
    const len = r32(f, 12);
    if (PAGE + len !== f.length) return bad("its length is not the file's: cut short?");
    if (crc32(f, PAGE, f.length) !== r32(f, 16)) return bad("damaged: its contents do not match its check");
    return { ok: true, name: text(f, 24, NAME), bytes: f.length, crc: r32(f, 16), format: f[4], revision: f[6] };
}
// a project's NAME: 11 characters of the FM-1's (ui.c's NAME_CHARS), the rest "-" as a new project's, then a 0
const NAME_CHARS = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.";
function cleanName(t) { return [...String(t || "").toUpperCase()].filter((c) => NAME_CHARS.includes(c)).join("").slice(0, NAME - 1); }
function showName(n) { return String(n || "").replace(/[-\s]+$/, ""); }
const T_NAME = 0x0101;                  // (save.c: T_PRJ + PRJ_F's id 1, the project's name, F8_NAME bytes)
function renamed(f, name) {
    const c = check(f);
    if (!c.ok) throw Object.assign(new Error(c.why), { code: "badfile" });
    const n = cleanName(name);
    if (!n.trim()) throw new Error("a name needs a letter or a number");
    const bytes = new Uint8Array(NAME);
    for (let i = 0; i < NAME - 1; i++) bytes[i] = (i < n.length ? n : "-".repeat(NAME)).charCodeAt(i < n.length ? i : 0);
    const out = f.slice();
    let at = -1;
    for (let o = PAGE; o + 4 <= out.length;) {          // (the stream: records of a u16 tag, a u16 length, the bytes)
        const tag = out[o] | (out[o + 1] << 8), len = out[o + 2] | (out[o + 3] << 8);
        if (tag === T_NAME && len === NAME) { at = o + 4; break; }
        o += 4 + len;
    }
    if (at < 0) throw Object.assign(new Error("its NAME record was not found (a save of another format?)"), { code: "badfile" });
    out.set(bytes, at);
    out.set(bytes, 24); out[24 + NAME - 1] = 0;
    out.set(w32(crc32(out, PAGE)), 16);
    out.set(w32(crc32(out, 0, 36)), 36);
    return out;
}
// a bank file (bank.h's bank_hdr_t: magic 0, version 4, count 5, total 8, the data's CRC 12, 16 entries of 32 from
// 16 -- name 10, slices, flags, off, len, frames, slice_at, rate u16, id u16 --, its own CRC at 528 over the 528
// before it), as bank.c judges it
function checkBank(f) {
    const bad = (why) => ({ ok: false, why });
    if (!f || f.length < BANK_DATA) return bad("too short to be a sample bank");
    if (f.length > BANK_BYTES) return bad("bigger than the FM-1's room for samples");
    if (text(f, 0, 4) !== "FM8S" || f[4] !== 1) return bad("not an F8 Tracker sample bank");
    if (crc32(f, 0, BANK_HDR - 4) !== r32(f, BANK_HDR - 4)) return bad("its header is damaged");
    if (r32(f, 8) !== f.length) return bad("its length is not the file's: cut short?");
    if (f[5] > 16) return bad("more than 16 samples");
    for (let i = 0; i < f[5]; i++) {                    // (bank.c's entries_ok: an empty slot's numbers unread)
        const e = 16 + i * 32, off = r32(f, e + 12), len = r32(f, e + 16), frames = r32(f, e + 20), sa = r32(f, e + 24);
        if (!frames) continue;
        if (off < BANK_DATA || len > f.length || off > f.length - len) return bad(`slot ${i + 1}: its data is outside the file`);
        if (Math.ceil(frames / 128) * 68 > len) return bad(`slot ${i + 1}: shorter than its frames`);
        if (sa && ((sa & 3) || sa < BANK_DATA || sa > f.length || f.length - sa < 4 * f[e + 10])) return bad(`slot ${i + 1}: its slices are outside the file`);
    }
    if (crc32(f, BANK_DATA, f.length) !== r32(f, 12)) return bad("damaged: its contents do not match its check");
    return { ok: true, count: f[5], bytes: f.length, crc: r32(f, 12) };
}

// LIST's bank is this file: its bytes, its data's CRC and its header's own (the data's stays when a sample is renamed or
// taken out). A firmware from before the header's mark: the first two alone, or no answer to sure
function sameBank(b, f, sure = false) {
    if (!b.claimed || !b.usable || b.bytes !== f.length || b.crc !== r32(f, 12)) return false;
    return b.hcrc === undefined ? !sure : b.hcrc === r32(f, BANK_HDR - 4);
}

function session(transport, opts = {}) {
    const timeout = opts.timeout || 2000, tries = opts.tries || 3;
    let waiting = null;
    const unlisten = transport.listen((m) => {
        if (!waiting || m.length < 6 || m[0] !== 0xF0 || m[1] !== 0x7D || m[2] !== 0x50 || m[3] !== 0x54) return;
        const cmd = m[4];
        if (cmd < 0x50 || cmd > 0x5F) return;           // (not the transfer's)
        const w = waiting;
        if (w.accept(cmd, unpack7(m.slice(5, m.length - 1)))) { waiting = null; clearTimeout(w.timer); w.resolve(w.got); }
    });
    // one message, its answer: accept(cmd, body) returns true when it is the one (and keeps it in w.got)
    // (a CLAIM, or the bank's BEGIN, erases up to 55 blocks of the flash before it answers: seconds on the FM-1)
    const LONG = opts.longTimeout || 20000;
    function once(cmd, payload, accept, wait = timeout) {
        return new Promise((resolve, reject) => {
            const w = { resolve, got: null, accept: (c, b) => { const r = accept(c, b); if (r !== undefined) { w.got = r; return true; } return false; } };
            w.timer = setTimeout(() => { if (waiting === w) waiting = null; reject(fail("timeout")); }, wait);
            waiting = w;
            transport.send(Uint8Array.from([...PREFIX, cmd, ...pack7(payload), 0xF7]));
        });
    }
    async function ask(cmd, payload, accept, retry = true, wait = timeout) {
        for (let t = 1; ; t++) {
            try { return await once(cmd, payload, accept, wait); }
            catch (e) { if (e.code !== "timeout" || !retry || t >= tries) throw e; }
        }
    }
    // an ACK for cmd: its result OK, else thrown
    const acked = (cmd) => (c, b) => {
        if (c !== CMD.ACK || b[0] !== cmd) return undefined;
        if (b[1] !== 0) throw fail(CODE[b[1]] || "badmsg");
        return b.length >= 6 ? r32(b, 2) : 0;
    };
    const guard = (accept) => (c, b) => { try { return accept(c, b); } catch (e) { return { error: e }; } };
    const unwrap = (r) => { if (r && r.error) throw r.error; return r; };

    async function list() {
        const b = unwrap(await ask(CMD.LIST, [], guard((c, b) => c === CMD.LISTED ? b : undefined)));
        const n = b[3], writable = b[4], slots = [];
        const bank = { claimed: !!(b[5] & 1), usable: !!(b[5] & 2), count: b[6], bytes: r32(b, 7), crc: r32(b, 11), room: r32(b, 15) };
        for (let s = 0; s < n; s++) {
            const o = 19 + s * 21;
            slots.push({ slot: s, state: ["empty", "ok", "other"][b[o] & 15] || "other", bytes: r32(b, o + 1), crc: r32(b, o + 5),
                name: text(b, o + 9, NAME), old: s >= writable, inRegion: !!(b[o] & 0x10) });
        }
        const lo = 19 + n * 21;             // (the library: firmware of 2026-12-01 on)
        const library = b.length >= lo + 6 && b[lo] === 1 ? { entries: b[lo + 1], crc: r32(b, lo + 2), bytes: LIB_BYTES } : null;
        const theme = b.length >= lo + 11 && b[lo + 6] === 1 ? { crc: r32(b, lo + 7), bytes: THEME_BYTES } : null;   // (the custom theme: firmware of 2026-12-07 on)
        if (b.length >= lo + 15) bank.hcrc = r32(b, lo + 11);      // (its header's own CRC: firmware of 2026-12-28 on)
        return { version: b[0], playing: !!(b[1] & 1), unsaved: !!(b[1] & 2), current: b[2] === 0xFF ? -1 : b[2], writable, bank, library, theme, slots };
    }
    // a file read out page by page: its bytes and the CRC of its part from `from` on
    async function readOut(slot, bytes, crc, from, progress, sum) {
        const e = { bytes };
        const f = new Uint8Array(e.bytes);
        for (let off = 0; off < e.bytes; off += PAGE) {
            const d = unwrap(await ask(CMD.READ, [slot, ...w32(off), PAGE & 255, PAGE >> 8], guard((c, b) => {
                if (c === CMD.DATA && b[0] === slot && r32(b, 1) === off) return b.subarray(5);
                if (c === CMD.ACK && b[0] === CMD.READ) return acked(CMD.READ)(c, b);
                return undefined;
            })));
            if (!(d instanceof Uint8Array) || d.length !== Math.min(PAGE, e.bytes - off)) throw fail("badmsg", "a short page");
            f.set(d, off);
            if (progress) progress(off + d.length, e.bytes);
        }
        if ((sum ? sum(f) : crc32(f, from)) !== crc) throw fail("badfile", "read back");
        return f;
    }
    async function read(slot, progress) {
        const e = (await list()).slots[slot];
        if (!e || e.state === "empty") throw fail("none");
        return readOut(slot, e.bytes, e.crc, PAGE, progress);
    }
    async function readBank(progress) {
        const b = (await list()).bank;
        if (!b.claimed) throw fail("unclaimed");
        return readOut(BANK, b.bytes, b.crc, BANK_DATA, progress);
    }
    // which 4 KB blocks of the bank's data the FM-1 does not have as f has them: a Set of their numbers, from 0; null:
    // a firmware from before SUMS (it answers that it does not know the message), which takes a bank whole
    async function changedBlocks(f) {
        let b;
        try {
            b = unwrap(await ask(CMD.SUMS, [BANK, ...w32(f.length)], guard((c, p) => (c === CMD.SUMMED ? p : acked(CMD.SUMS)(c, p))), true, LONG));
        } catch (e) { if (e.code === "badmsg") return null; throw e; }
        const n = Math.ceil((f.length - BANK_DATA) / BLOCK), out = new Set();
        if (!(b instanceof Uint8Array) || b.length !== 4 * n) throw fail("badmsg", "the blocks' sums");
        for (let i = 0; i < n; i++) {
            const at = BANK_DATA + i * BLOCK;
            if (crc32(f, at, Math.min(at + BLOCK, f.length)) !== r32(b, 4 * i)) out.add(i);
        }
        return out;
    }
    // a file written in: BEGIN, its pages from `from` on, END with its first page(s) (the header)
    // only: (the bank's) the blocks to write, changedBlocks' Set; null: all
    async function writeIn(slot, f, from, head, progress, only = null) {
        const map = only ? new Uint8Array(7) : [], pages = [];
        if (only) for (const i of only) map[i >> 3] |= 1 << (i & 7);
        for (let off = from; off < f.length; off += PAGE) if (!only || only.has(Math.floor((off - from) / BLOCK))) pages.push(off);
        const total = pages.reduce((n, off) => n + Math.min(PAGE, f.length - off), 0);
        let done = 0;
        if (progress) progress(0, total || 1);
        unwrap(await ask(CMD.BEGIN, [slot, ...w32(f.length), ...map], guard(acked(CMD.BEGIN)), true, slot === BANK ? LONG : timeout));
        try {
            for (const off of pages) {   // (a page twice is the same page: a retry is safe)
                unwrap(await ask(CMD.CHUNK, [...w32(off), ...f.subarray(off, Math.min(off + PAGE, f.length))],
                    guard(acked(CMD.CHUNK))));
                done += Math.min(PAGE, f.length - off);
                if (progress) progress(done, total);
            }
            // END once only: a second after a first that worked would find nothing begun -- LIST says what happened
            try { unwrap(await ask(CMD.END, [...f.subarray(0, head)], guard(acked(CMD.END)), false)); }
            catch (e) { if (e.code !== "timeout" && e.code !== "notbegun") throw e; }
            if (progress && !total) progress(1, 1);
            return total;
        } catch (e) {
            try { await once(CMD.ABORT, [], (cc, b) => (cc === CMD.ACK && b[0] === CMD.ABORT ? 0 : undefined)); } catch (_) { /* */ }
            throw e;
        }
    }
    async function write(slot, f, progress) {
        const c = check(f);
        if (!c.ok) throw Object.assign(new Error(c.why), { code: "badfile" });
        await writeIn(slot, f, PAGE, PAGE, progress);
        const after = (await list()).slots[slot];
        if (!after || after.state === "empty" || after.crc !== c.crc || after.bytes !== f.length)
            throw fail("badfile", "not there after the write");
    }
    async function writeBank(f, progress) {
        const c = checkBank(f);
        if (!c.ok) throw Object.assign(new Error(c.why), { code: "badfile" });
        if (sameBank((await list()).bank, f, true)) return 0;       // (there already)
        const sent = await writeIn(BANK, f, BANK_DATA, BANK_HDR, progress, await changedBlocks(f));
        if (!sameBank((await list()).bank, f)) throw fail("badfile", "the bank is not there after the write");
        return sent;
    }
    async function readLib(progress) {
        const lb = (await list()).library;
        if (!lb) throw fail("nolib");
        return readOut(LIB, LIB_BYTES, lb.crc, 0, progress, libCrc);
    }
    async function writeLib(f, progress) {
        if (!f || f.length !== LIB_BYTES) throw Object.assign(new Error("not an instrument library (32 KB)"), { code: "badfile" });
        if (!(await list()).library) throw fail("nolib");
        await writeIn(LIB, f, 0, 0, progress);
        const lb = (await list()).library;
        if (!lb || lb.crc !== libCrc(f)) throw fail("badfile", "the library is not as sent after the write");
    }
    async function readTheme(progress) {
        const t = (await list()).theme;
        if (!t) throw fail("notheme");
        return readOut(THEME, THEME_BYTES, t.crc, 0, progress, (f) => crc32(f, 0, 56));
    }
    async function writeTheme(f, progress) {
        const c = checkTheme(f);
        if (!c.ok) throw Object.assign(new Error(c.why), { code: "badfile" });
        if (!(await list()).theme) throw fail("notheme");
        await writeIn(THEME, f, 0, 0, progress);
        const t = (await list()).theme;
        if (!t || t.crc !== r32(f, 56)) throw fail("badfile", "the theme is not as sent after the write");
    }
    async function eraseLib() { unwrap(await ask(CMD.ERASE, [LIB], guard(acked(CMD.ERASE)))); }
    async function erase(slot) { unwrap(await ask(CMD.ERASE, [slot], guard(acked(CMD.ERASE)))); }
    async function eraseBank() { unwrap(await ask(CMD.ERASE, [BANK], guard(acked(CMD.ERASE)))); }
    async function claim(givingUp = []) {
        const lost = (await list()).slots.filter((e) => e.old && e.inRegion && e.state !== "empty" && !givingUp.includes(e.slot));
        if (lost.length) throw fail("unconfirmed", "slots " + lost.map((e) => e.slot + 1).join(", "));
        unwrap(await ask(CMD.CLAIM, [], guard(acked(CMD.CLAIM)), true, LONG));   // (again: OK)
    }
    async function wipe() {                             // (again: the same end, so a retry is safe)
        unwrap(await ask(CMD.WIPE, [...new TextEncoder().encode("WIPE")], guard(acked(CMD.WIPE)), true, LONG));
        const l = await list();
        if (l.slots.some((e) => e.state !== "empty") || l.bank.claimed || (l.library && l.library.entries))
            throw fail("flash", "something is still there after the erase");
    }
    return { list, read, write, erase, claim, wipe, readBank, writeBank, eraseBank, readLib, writeLib, eraseLib, readTheme, writeTheme, close: unlisten };
}

// ---- the backup (.f8bak): one file of a device's projects, bank and library ----
// "F8BK", u16 version 1, u16 sections, u32 the file's bytes, u32 the CRC-32 of everything after these 16; then each
// section: u8 type, u8 slot, u16 0, u32 its bytes, the bytes, padded to 4. Types: 1 a project slot's file, 2 the
// sample bank's, 3 the instruments' library's, 4 what made it (JSON: made, from, firmware). A reader skips a type it
// does not know (a later one), never refuses the file for it.
const BK = { PROJECT: 1, BANK: 2, LIBRARY: 3, INFO: 4, THEME: 5 };
function packBackup(parts) {            // parts: { projects: [{ slot, file }], bank, library, info }
    const secs = [];
    if (parts.info) secs.push([BK.INFO, 0, new TextEncoder().encode(JSON.stringify(parts.info))]);
    for (const p of parts.projects || []) secs.push([BK.PROJECT, p.slot, p.file]);
    if (parts.bank) secs.push([BK.BANK, 0, parts.bank]);
    if (parts.library) secs.push([BK.LIBRARY, 0, parts.library]);
    if (parts.theme) secs.push([BK.THEME, 0, parts.theme]);
    const total = 16 + secs.reduce((n, [, , d]) => n + 8 + ((d.length + 3) & ~3), 0);
    const f = new Uint8Array(total);
    f.set([0x46, 0x38, 0x42, 0x4B, 1, 0, secs.length & 255, secs.length >> 8, ...w32(total)]);
    let o = 16;
    for (const [type, slot, d] of secs) { f.set([type, slot, 0, 0, ...w32(d.length)], o); f.set(d, o + 8); o += 8 + ((d.length + 3) & ~3); }
    f.set(w32(crc32(f, 16)), 12);
    return f;
}
function unpackBackup(f) {
    const bad = (why) => ({ ok: false, why });
    if (!f || f.length < 16 || text(f, 0, 4) !== "F8BK") return bad("not an F8 Tracker backup");
    if (f[4] !== 1) return bad("a backup of a later version: update this page");
    if (r32(f, 8) !== f.length) return bad("its length is not the file's: cut short?");
    if (crc32(f, 16) !== r32(f, 12)) return bad("damaged: its contents do not match its check");
    const out = { ok: true, info: {}, projects: [], bank: null, library: null, theme: null };
    let o = 16;
    for (let i = 0, n = f[6] | (f[7] << 8); i < n; i++) {
        if (o + 8 > f.length) return bad("a section past its end");
        const type = f[o], slot = f[o + 1], len = r32(f, o + 4), d = f.slice(o + 8, o + 8 + len);
        if (o + 8 + len > f.length) return bad("a section past its end");
        if (type === BK.PROJECT) { const c = check(d); if (!c.ok) return bad(`project slot ${slot + 1}: ${c.why}`); out.projects.push({ slot, file: d, name: c.name, crc: c.crc }); }
        else if (type === BK.BANK) { const c = checkBank(d); if (!c.ok) return bad("its sample bank: " + c.why); out.bank = d; }
        else if (type === BK.LIBRARY) { if (len !== LIB_BYTES) return bad("its library is not 32 KB"); out.library = d; }
        else if (type === BK.THEME) { const c = checkTheme(d); if (!c.ok) return bad("its custom theme: " + c.why); out.theme = d; }
        else if (type === BK.INFO) { try { out.info = JSON.parse(new TextDecoder().decode(d)); } catch (_) { /* (only words) */ } }
        o += 8 + ((len + 3) & ~3);
    }
    return out;
}
async function backup(s, progress, info = {}) {
    const p = progress || (() => {});
    const l = await s.list();
    const projects = [];
    for (const e of l.slots) {
        if (e.state === "empty") continue;
        p(`reading slot ${e.slot + 1}${e.name ? " (" + e.name + ")" : ""}`, 0, 1);
        projects.push({ slot: e.slot, file: await s.read(e.slot, (d, t) => p(`reading slot ${e.slot + 1}`, d, t)) });
    }
    let bank = null, library = null;
    if (l.bank.claimed) { p("reading the sample bank", 0, 1); bank = await s.readBank((d, t) => p("reading the sample bank", d, t)); }
    if (l.library) { p("reading the instrument library", 0, 1); library = await s.readLib((d, t) => p("reading the instrument library", d, t)); }
    let theme = null;
    if (l.theme) { p("reading the custom theme", 0, 1); theme = await s.readTheme(); }
    return packBackup({ projects, bank, library, theme, info: Object.assign({ made: new Date().toISOString() }, info) });
}
// what a restore does, from the device's LIST and an unpacked backup: nothing sent
function restorePlan(l, b, opt = {}) {
    const plan = [], inB = new Map(b.projects.map((p) => [p.slot, p]));
    for (const e of l.slots) {
        const p = inB.get(e.slot);
        if (e.old) {
            if (p) plan.push({ what: "skip", slot: e.slot, name: p.name, why: "an old slot (from before 8 slots): it takes no new project -- upload it into a slot by hand" });
            continue;
        }
        if (p) plan.push(e.state !== "empty" && e.crc === p.crc && e.bytes === p.file.length ? { what: "same", slot: e.slot, name: p.name }
                                                                                              : { what: "write", slot: e.slot, name: p.name, over: e.state !== "empty" ? e.name : null });
        else if (e.state !== "empty" && opt.emptyOthers) plan.push({ what: "erase", slot: e.slot, name: e.name });
    }
    for (const p of b.projects) if (p.slot >= l.slots.length) plan.push({ what: "skip", slot: p.slot, name: p.name, why: "no such slot on this FM-1" });
    if (b.bank) {
        if (!l.bank.claimed) plan.push({ what: "claim" });
        if (sameBank(l.bank, b.bank, true)) plan.push({ what: "same", slot: BANK, name: "the sample bank" });
        else plan.push({ what: "bank", name: "the sample bank" });
    }
    if (b.library) {
        if (!l.library) plan.push({ what: "skip", slot: LIB, name: "the instrument library", why: "this firmware has no library transfer: update it" });
        else if (l.library.crc === libCrc(b.library)) plan.push({ what: "same", slot: LIB, name: "the instrument library" });
        else plan.push({ what: "library", name: "the instrument library" });
    }
    if (b.theme) {
        if (!l.theme) plan.push({ what: "skip", slot: THEME, name: "the custom theme", why: "this firmware has no theme transfer: update it" });
        else if (l.theme.crc === r32(b.theme, 56)) plan.push({ what: "same", slot: THEME, name: "the custom theme" });
        else plan.push({ what: "theme", name: "the custom theme" });
    }
    return plan;
}
async function restore(s, b, opt = {}) {
    const p = opt.progress || (() => {});
    let l = await s.list();
    if (l.playing) throw fail("busy");
    const plan = restorePlan(l, b, opt), byslot = new Map(b.projects.map((x) => [x.slot, x]));
    let noRoom = false;
    for (const a of plan) {
        if (a.what === "bank" && noRoom) { a.what = "skip"; a.why = "the FM-1's room for samples was not made"; continue; }
        if (a.what === "write") { p(`writing slot ${a.slot + 1} (${a.name || "PROJECT"})`, 0, 1); await s.write(a.slot, byslot.get(a.slot).file, (d, t) => p(`writing slot ${a.slot + 1}`, d, t)); }
        else if (a.what === "erase") { p(`emptying slot ${a.slot + 1}`, 0, 1); await s.erase(a.slot); }
        else if (a.what === "claim") {
            l = await s.list();
            noRoom = !opt.claim || !(await opt.claim(l));   // (declined: the rest restored, the bank skipped)
        } else if (a.what === "bank") { p("writing the sample bank", 0, 1); await s.writeBank(b.bank, (d, t) => p("writing the sample bank", d, t)); }
        else if (a.what === "library") { p("writing the instrument library", 0, 1); await s.writeLib(b.library, (d, t) => p("writing the instrument library", d, t)); }
        else if (a.what === "theme") { p("writing the custom theme", 0, 1); await s.writeTheme(b.theme); }
    }
    return plan;
}

// a theme file as the device will judge it: "F8TH", format 1, 16 roles, the CRC-32 of the 56 bytes before the CRC
function checkTheme(f) {
    const bad = (why) => ({ ok: false, why });
    if (!f || f.length !== THEME_BYTES) return bad("not a theme file (60 bytes)");
    if (f[0] !== 0x46 || f[1] !== 0x38 || f[2] !== 0x54 || f[3] !== 0x48) return bad("not an F8 Tracker theme file");
    if (f[4] !== 1 || f[5] !== 16) return bad("a theme of another version");
    if (crc32(f, 0, 56) !== r32(f, 56)) return bad("damaged: its contents do not match its check");
    const colors = [];
    for (let k = 0; k < 16; k++) colors.push([f[8 + k * 3], f[9 + k * 3], f[10 + k * 3]]);
    return { ok: true, colors };
}
const api = { session, check, checkBank, sameBank, checkTheme, THEME_BYTES, crc32, pack7, unpack7, CMD, BANK_DATA, BANK_BYTES, LIB_BYTES,
    packBackup, unpackBackup, backup, restorePlan, restore, libCrc, renamed, cleanName, showName };
if (typeof module === "object" && module.exports) module.exports = api;
else root.F8_xfer = api;
})(typeof window !== "undefined" ? window : globalThis);
