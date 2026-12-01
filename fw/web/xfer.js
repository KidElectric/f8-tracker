// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 FM-8 contributors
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
//   await s.readBank(p?), s.writeBank(file, p?), s.eraseBank()   the sample bank as a file (fw/core/store/bank.h)
//   F8_xfer.check(file)        -> { ok, name, bytes, crc, why }: a project file as the device will judge it
//   F8_xfer.checkBank(file)    -> { ok, count, bytes, crc, why }: a bank file the same
// Errors: an Error with .code ("timeout", "busy", "none", "big", "badfile", "flash", "badmsg", "notbegun") and a
// message the page can show.
(function (root) {
"use strict";

const PREFIX = [0xF0, 0x7D, 0x50, 0x54];
const CMD = { LIST: 0x50, LISTED: 0x51, READ: 0x52, DATA: 0x53, BEGIN: 0x54, CHUNK: 0x55, END: 0x56, ERASE: 0x57,
    CLAIM: 0x58, ACK: 0x5E, ABORT: 0x5F };
const CODE = ["ok", "badmsg", "none", "busy", "big", "badfile", "notbegun", "flash", "full", "unclaimed"];
const BANK = 0x80, BANK_DATA = 0x1000, BANK_BYTES = 0x38000, BANK_HDR = 16 + 16 * 32 + 4;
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
        return { version: b[0], playing: !!(b[1] & 1), unsaved: !!(b[1] & 2), current: b[2] === 0xFF ? -1 : b[2], writable, bank, slots };
    }
    // a file read out page by page: its bytes and the CRC of its part from `from` on
    async function readOut(slot, bytes, crc, from, progress) {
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
        if (crc32(f, from) !== crc) throw fail("badfile", "read back");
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
    // a file written in: BEGIN, its pages from `from` on, END with its first page(s) (the header)
    async function writeIn(slot, f, from, head, progress) {
        unwrap(await ask(CMD.BEGIN, [slot, ...w32(f.length)], guard(acked(CMD.BEGIN)), true, slot === BANK ? LONG : timeout));
        try {
            for (let off = from; off < f.length; off += PAGE) {   // (a page twice is the same page: a retry is safe)
                unwrap(await ask(CMD.CHUNK, [...w32(off), ...f.subarray(off, Math.min(off + PAGE, f.length))],
                    guard(acked(CMD.CHUNK))));
                if (progress) progress(Math.min(off + PAGE, f.length), f.length);
            }
            // END once only: a second after a first that worked would find nothing begun -- LIST says what happened
            try { unwrap(await ask(CMD.END, [...f.subarray(0, head)], guard(acked(CMD.END)), false)); }
            catch (e) { if (e.code !== "timeout" && e.code !== "notbegun") throw e; }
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
        await writeIn(BANK, f, BANK_DATA, BANK_HDR, progress);
        const b = (await list()).bank;
        if (!b.usable || b.crc !== c.crc || b.bytes !== f.length) throw fail("badfile", "the bank is not there after the write");
    }
    async function erase(slot) { unwrap(await ask(CMD.ERASE, [slot], guard(acked(CMD.ERASE)))); }
    async function eraseBank() { unwrap(await ask(CMD.ERASE, [BANK], guard(acked(CMD.ERASE)))); }
    async function claim(givingUp = []) {
        const lost = (await list()).slots.filter((e) => e.old && e.inRegion && e.state !== "empty" && !givingUp.includes(e.slot));
        if (lost.length) throw fail("unconfirmed", "slots " + lost.map((e) => e.slot + 1).join(", "));
        unwrap(await ask(CMD.CLAIM, [], guard(acked(CMD.CLAIM)), true, LONG));   // (again: OK)
    }
    return { list, read, write, erase, claim, readBank, writeBank, eraseBank, close: unlisten };
}

const api = { session, check, checkBank, crc32, pack7, unpack7, CMD, BANK_DATA, BANK_BYTES };
if (typeof module === "object" && module.exports) module.exports = api;
else root.F8_xfer = api;
})(typeof window !== "undefined" ? window : globalThis);
