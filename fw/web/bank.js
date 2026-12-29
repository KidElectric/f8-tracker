// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 F8 Tracker contributors
// The sample bank as a file (fw/core/store/bank.h has the format), made and read in the page: IMA ADPCM encoded and
// decoded as the FM-1 decodes it (snd/voice.c's ima_frame), the header and its CRCs, the slots. No DOM: a classic
// script (window.F8_bank) or module.exports, tested in node (fw/tests/bank_web_test.mjs).
//
//   F8_bank.encode(Int16Array pcm) -> Uint8Array          the blocks (BLOCK_FRAMES frames each, BLOCK_BYTES bytes)
//   F8_bank.decode(Uint8Array adpcm, frames) -> Int16Array what the FM-1 plays from them
//   F8_bank.build(slots, base?) -> Uint8Array                    a whole bank file. slots: 16 entries, each null (empty) or
//        { name, rate, frames, adpcm, id?, slices: [frame starts] }  -- adpcm as encode() made it (or as parse() read
//        it: kept byte for byte, and its id with it, so an instrument set to it still finds it); slices sorted, the
//        one anywhere (under two: none; the sound before the first is heard only with SLICE off)
//        base: the bank file the FM-1 has. Every sound that is in it stays where it is there, the others go into the room
//        between and after, and what a sound left behind stays as it was: so little of the file differs from base, and
//        xfer.js sends only that. Without it, or when the pieces of room are too small: packed, in slot order
//   F8_bank.parse(file) -> { slots, crc, bytes }           a bank file back into slots (throws on a damaged one)
//   F8_bank.bytesFor(frames, nslices), ROOM               a slot's bytes in the bank; the bank's room for them
//   F8_bank.cleanName(s)                                  a name as the FM-1 shows it (10 letters, its font's)
//   F8_bank.check(file)                                   -> { ok, why }: as the FM-1's bank.c judges it
//   F8_bank.levelCuts(Float32Array, starts, rate)      each cut at full level by its own peak (the page's PER CUT)
//   F8_bank.onsets(Float32Array, rate, sensitivity 0..1)  frame starts of the hits found (auto slices)
(function (root) {
"use strict";

const SLOTS = 16, NAME = 10, BLOCK_FRAMES = 128, BLOCK_BYTES = 68, DATA = 0x1000, BYTES = 0x38000;
const HDR = 16 + SLOTS * 32 + 4, ENTRY = 16;          // (bank_hdr_t: 532 bytes; its entries from 16, 32 each)
const ROOM = BYTES - DATA;
const STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88,
    97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
    5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
    27086, 29794, 32767];
const IDX = [-1, -1, -1, -1, 2, 4, 6, 8];
const clamp16 = (y) => (y > 32767 ? 32767 : y < -32768 ? -32768 : y);
const clampIx = (k) => (k < 0 ? 0 : k > 88 ? 88 : k);

// a nibble's change to the state (the decoder's arithmetic: the FM-1's exactly)
function step(st, n) {
    const s = STEP[st.ix];
    let d = s >> 3;
    if (n & 4) d += s;
    if (n & 2) d += s >> 1;
    if (n & 1) d += s >> 2;
    st.pr = clamp16(st.pr + (n & 8 ? -d : d));
    st.ix = clampIx(st.ix + IDX[n & 7]);
    return st.pr;
}
// each block: the state before its first frame (i16 the predictor, u8 the step index, u8 0), then its 128 nibbles,
// low nibble first; the last block padded with silence
function encode(pcm) {
    const blocks = Math.ceil(pcm.length / BLOCK_FRAMES), out = new Uint8Array(blocks * BLOCK_BYTES);
    const st = { pr: 0, ix: 0 };
    for (let b = 0; b < blocks; b++) {
        const o = b * BLOCK_BYTES;
        out[o] = st.pr & 255; out[o + 1] = (st.pr >> 8) & 255; out[o + 2] = st.ix; out[o + 3] = 0;
        for (let j = 0; j < BLOCK_FRAMES; j++) {
            const f = b * BLOCK_FRAMES + j, x = f < pcm.length ? pcm[f] : 0;
            let d = x - st.pr, n = 0, s = STEP[st.ix];
            if (d < 0) { n = 8; d = -d; }
            if (d >= s) { n |= 4; d -= s; }
            s >>= 1;
            if (d >= s) { n |= 2; d -= s; }
            s >>= 1;
            if (d >= s) n |= 1;
            step(st, n);
            out[o + 4 + (j >> 1)] |= j & 1 ? n << 4 : n;
        }
    }
    return out;
}
function decode(a, frames) {
    const out = new Int16Array(frames), st = { pr: 0, ix: 0 };
    for (let f = 0; f < frames; f++) {
        const o = (f >> 7) * BLOCK_BYTES;
        if (!(f & 127)) { st.pr = (a[o] | (a[o + 1] << 8)) << 16 >> 16; st.ix = a[o + 2] > 88 ? 88 : a[o + 2]; }
        let n = a[o + 4 + ((f & 127) >> 1)];
        if (f & 1) n >>= 4;
        out[f] = step(st, n & 15);
    }
    return out;
}

const CRC_T = (() => { const t = new Uint32Array(256); for (let i = 0; i < 256; i++) { let c = i; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; t[i] = c >>> 0; } return t; })();
function crc32(b, from = 0, to = b.length) { let c = 0xFFFFFFFF; for (let i = from; i < to; i++) c = CRC_T[(c ^ b[i]) & 0xFF] ^ (c >>> 8); return (c ^ 0xFFFFFFFF) >>> 0; }
// a sample's id: the CRC-16 (CCITT) of its blocks; never 0 (0: an instrument with no bank sample chosen)
function sampleId(a) {
    let c = 0xFFFF;
    for (let i = 0; i < a.length; i++) { c ^= a[i] << 8; for (let k = 0; k < 8; k++) c = c & 0x8000 ? ((c << 1) ^ 0x1021) & 0xFFFF : (c << 1) & 0xFFFF; }
    return c || 1;
}
const r32 = (b, o) => (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;
const r16 = (b, o) => b[o] | (b[o + 1] << 8);
function w32(b, o, v) { b[o] = v & 255; b[o + 1] = (v >>> 8) & 255; b[o + 2] = (v >>> 16) & 255; b[o + 3] = (v >>> 24) & 255; }
function w16(b, o, v) { b[o] = v & 255; b[o + 1] = (v >>> 8) & 255; }

function cleanName(s) {
    let o = "";
    for (const ch of String(s || "").toUpperCase()) {
        if (o.length >= NAME) break;
        o += (ch >= " " && ch <= "Z") || ch === "_" || ch === "-" ? ch : "_";
    }
    return o.trimEnd();
}
const bytesFor = (frames, nslices) => (frames ? Math.ceil(frames / BLOCK_FRAMES) * BLOCK_BYTES + 4 * (nslices > 1 ? nslices : 0) : 0);
// a slot's slices as the bank keeps them: none (fewer than 2), else sorted, distinct, under frames
function cleanSlices(sl, frames) {
    const v = [...new Set((sl || []).map((x) => Math.max(0, Math.min(frames - 1, Math.round(x)))))].sort((a, b) => a - b);
    return v.length > 1 ? v.slice(0, 255) : [];
}

const same = (a, b) => { if (a.length !== b.length) return false; for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) return false; return true; };
// where each part goes when base's stay put: p.off, p.sliceAt set; the end, or 0 when they do not all fit so
function layOut(parts, base) {
    const taken = [], old = [], todo = [];
    const free = (a, n) => taken.every(([x, y]) => a + n <= x || a >= y);
    const take = (a, n) => { taken.push([a, a + n]); taken.sort((x, y) => x[0] - y[0]); };
    for (let i = 0; i < base[5]; i++) {
        const e = ENTRY + i * 32;
        if (r32(base, e + 20)) old.push({ i, off: r32(base, e + 12), len: r32(base, e + 16), n: base[e + 10], sa: r32(base, e + 24) });
    }
    const has = (at, bytes) => !(at & 3) && at + bytes.length <= base.length && free(at, bytes.length) && same(base.subarray(at, at + bytes.length), bytes);
    for (const own of [true, false]) for (const p of parts) {        // (its own slot's first: two slots may hold one sound)
        if (p.off) continue;
        const o = old.find((x) => (x.i === p.i) === own && x.len === p.s.adpcm.length && has(x.off, p.s.adpcm));
        if (o) { p.off = o.off; p.old = o; take(o.off, o.len); }
    }
    for (const p of parts) {
        if (!p.off) todo.push({ n: p.s.adpcm.length, put: (a) => { p.off = a; } });
        if (!p.table.length) continue;
        if (p.old && p.old.sa && p.old.n === p.slices.length && has(p.old.sa, p.table)) { p.sliceAt = p.old.sa; take(p.old.sa, p.table.length); }
        else todo.push({ n: p.table.length, put: (a) => { p.sliceAt = a; } });
    }
    todo.sort((a, b) => b.n - a.n);
    for (const t of todo) {                              // the largest first, each in the first room it fits
        let a = DATA;
        for (const [x, y] of taken) { if (a + t.n <= x) break; a = Math.max(a, (y + 3) & ~3); }
        if (a + t.n > BYTES) return 0;
        t.put(a); take(a, t.n);
    }
    return taken.length ? taken[taken.length - 1][1] : DATA;
}
function build(slots, base = null) {
    let at = DATA;
    const parts = [];
    let count = 0;
    for (let i = 0; i < SLOTS; i++) {
        const s = slots[i];
        if (!s || !s.frames) continue;
        if (!s.adpcm || s.adpcm.length !== Math.ceil(s.frames / BLOCK_FRAMES) * BLOCK_BYTES) throw new Error(`slot ${i + 1}: its audio is not ${s.frames} frames`);
        const slices = cleanSlices(s.slices, s.frames);
        const p = { i, s, off: 0, slices, sliceAt: 0, table: new Uint8Array(4 * slices.length) };
        slices.forEach((v, k) => w32(p.table, 4 * k, v));
        at += s.adpcm.length + p.table.length;
        parts.push(p);
        count = i + 1;
    }
    if (at > BYTES) throw new Error(`the samples take ${at - DATA} bytes, over the FM-1's ${ROOM}`);
    const kept = base && check(base).ok ? layOut(parts, base) : 0;
    if (kept) at = kept;
    else {
        at = DATA;
        for (const p of parts) {                         // (68 a block: the table after it stays 4-aligned)
            p.off = at; at += p.s.adpcm.length;
            p.sliceAt = p.table.length ? at : 0; at += p.table.length;
        }
    }
    const f = new Uint8Array(at);
    if (kept) f.set(base.subarray(DATA, Math.min(at, base.length)), DATA);
    f.fill(0xFF, HDR, DATA);                             // (the header block's rest as the flash holds it: erased)
    f.set([0x46, 0x4D, 0x38, 0x53, 1, count, 0, 0]);     // "FM8S", version 1, count
    for (let i = 0; i < count; i++) w32(f, ENTRY + i * 32 + 12, DATA);   // (an empty slot's numbers: in the file)
    for (const p of parts) {
        const e = ENTRY + p.i * 32, name = cleanName(p.s.name);
        for (let k = 0; k < name.length; k++) f[e + k] = name.charCodeAt(k);
        f[e + 10] = p.slices.length; f[e + 11] = 0;
        w32(f, e + 12, p.off); w32(f, e + 16, p.s.adpcm.length); w32(f, e + 20, p.s.frames); w32(f, e + 24, p.sliceAt);
        w16(f, e + 28, p.s.rate); w16(f, e + 30, p.s.id || sampleId(p.s.adpcm));
        f.set(p.s.adpcm, p.off);
        if (p.table.length) f.set(p.table, p.sliceAt);
    }
    w32(f, 8, at);
    w32(f, 12, crc32(f, DATA, at));
    w32(f, HDR - 4, crc32(f, 0, HDR - 4));
    return f;
}

// as bank.c's hdr_ok, entries_ok and its data CRC
function check(f) {
    const bad = (why) => ({ ok: false, why });
    if (!f || f.length < DATA) return bad("too short to be a sample bank");
    if (f.length > BYTES) return bad("bigger than the FM-1's room for samples");
    if (String.fromCharCode(f[0], f[1], f[2], f[3]) !== "FM8S" || f[4] !== 1) return bad("not an F8 Tracker sample bank");
    if (crc32(f, 0, HDR - 4) !== r32(f, HDR - 4)) return bad("its header is damaged");
    const total = r32(f, 8), count = f[5];
    if (total !== f.length) return bad("its length is not the file's: cut short?");
    if (count > SLOTS) return bad("more than 16 samples");
    for (let i = 0; i < count; i++) {
        const e = ENTRY + i * 32, off = r32(f, e + 12), len = r32(f, e + 16), frames = r32(f, e + 20), sa = r32(f, e + 24), n = f[e + 10];
        if (!frames) continue;
        if (off < DATA || len > total || off > total - len) return bad(`slot ${i + 1}: its data is outside the file`);
        if (Math.ceil(frames / BLOCK_FRAMES) * BLOCK_BYTES > len) return bad(`slot ${i + 1}: shorter than its frames`);
        if (sa && ((sa & 3) || sa < DATA || sa > total || total - sa < 4 * n)) return bad(`slot ${i + 1}: its slices are outside the file`);
    }
    if (crc32(f, DATA, f.length) !== r32(f, 12)) return bad("damaged: its contents do not match its check");
    return { ok: true, count, bytes: total, crc: r32(f, 12) };
}

function parse(f) {
    const c = check(f);
    if (!c.ok) throw new Error(c.why);
    const slots = new Array(SLOTS).fill(null);
    for (let i = 0; i < f[5]; i++) {
        const e = ENTRY + i * 32, frames = r32(f, e + 20);
        if (!frames) continue;
        let name = "";
        for (let k = 0; k < NAME && f[e + k]; k++) name += String.fromCharCode(f[e + k]);
        const off = r32(f, e + 12), len = r32(f, e + 16), n = f[e + 10], sa = r32(f, e + 24);
        const used = Math.ceil(frames / BLOCK_FRAMES) * BLOCK_BYTES;
        const slices = [];
        for (let k = 0; k < n; k++) slices.push(sa ? r32(f, sa + 4 * k) : Math.floor(frames * k / n));   // (sa 0: even)
        slots[i] = { name, rate: r16(f, e + 28), frames, adpcm: f.slice(off, off + Math.min(len, used)), id: r16(f, e + 30), slices };
    }
    return { slots, crc: c.crc, bytes: c.bytes };
}

// each cut (from one start to the next) brought to full level by its own peak: a copy. A cut is raised at most 24 dB
// over what the whole sound would be (a near-silent tail stays a tail, not its noise at full level). The gain comes
// down to a quieter next cut's over the last 3 ms before it; to a louder one's it steps at the cut, under its hit (a ramp
// up was heard as a fade-in before every hit)
function levelCuts(x, starts, rate, to = 0.98) {
    const n = x.length, out = new Float32Array(n), sl = cleanSlices(starts, n), at = sl.length ? sl : [0];
    const peak = (a, b) => { let p = 0; for (let i = a; i < b; i++) p = Math.max(p, Math.abs(x[i])); return p; };
    const all = peak(0, n), lead = at[0];                // (before the first cut: with its gain, or less so as not to clip)
    if (!all) return out;
    const g = at.map((a, k) => Math.min(to / Math.max(peak(a, k + 1 < at.length ? at[k + 1] : n), 1e-9), 16 * to / all));
    if (lead) { const h = Math.min(g[0], to / Math.max(peak(0, lead), 1e-9)); for (let i = 0; i < lead; i++) out[i] = x[i] * h; }
    for (let k = 0; k < at.length; k++) {
        const a = at[k], b = k + 1 < at.length ? at[k + 1] : n, next = Math.min(g[k], k + 1 < at.length ? g[k + 1] : g[k]);
        const r = Math.min(Math.round(0.003 * rate), (b - a) >> 1);
        for (let i = a; i < b; i++) {
            const t = i < b - r ? 0 : (i - (b - r) + 1) / (r + 1);
            out[i] = Math.max(-to, Math.min(to, x[i] * (g[k] + (next - g[k]) * t)));
        }
    }
    return out;
}

// the hits in a sound: where its short-term level jumps over the level just before (sensitivity 0..1: more found). The
// first is the sound's start when it sounds from there; after silence or a quiet noise it is the first hit
function onsets(x, rate, sensitivity = 0.5) {
    const hop = Math.max(64, Math.round(rate / 200)), n = Math.floor(x.length / hop), e = new Float32Array(n);
    let peak = 0;
    for (let k = 0; k < n; k++) {
        let s = 0;
        for (let i = k * hop; i < (k + 1) * hop; i++) s += x[i] * x[i];
        e[k] = Math.sqrt(s / hop);
        if (e[k] > peak) peak = e[k];
    }
    const floor = peak * (0.12 - 0.1 * sensitivity), ratio = 3.2 - 2.4 * sensitivity, gap = Math.round(0.06 * rate / hop);
    const starts = n < 2 || Math.max(e[0], e[1]) > Math.max(floor, peak * 0.1);
    const out = starts ? [0] : [];
    let last = starts ? 0 : -gap;                        // (the start is a hit: none counted within the gap of it)
    for (let k = 2; k < n; k++) {
        const before = Math.max(1e-6, (e[k - 1] + e[k - 2]) / 2);
        if (e[k] > floor && e[k] / before > ratio && k - last >= gap) {
            let at = (k - 1) * hop;                       // (the hit's start: the quiet frame before its rise)
            for (let i = (k - 1) * hop; i < (k + 1) * hop && i < x.length; i++) if (Math.abs(x[i]) > e[k] * 0.5) { at = i; break; }
            if (!out.length || at - out[out.length - 1] > hop) out.push(at);
            last = k;
        }
    }
    return out;
}

const api = { encode, decode, build, parse, check, bytesFor, cleanName, cleanSlices, levelCuts, onsets, sampleId, crc32,
    SLOTS, NAME, ROOM, BYTES, DATA, BLOCK_FRAMES, BLOCK_BYTES };
if (typeof module === "object" && module.exports) module.exports = api;
else root.F8_bank = api;
})(typeof window !== "undefined" ? window : globalThis);
