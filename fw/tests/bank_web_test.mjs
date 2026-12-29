// SPDX-License-Identifier: GPL-3.0-only
// The sample bank's page side (fw/web/bank.js) in node: the ADPCM against the tone it encodes, a bank built, checked
// (bank.js's and xfer.js's checks, as bank.c judges it), parsed back and built again byte for byte, an empty slot
// between used ones, the room, names, slices, auto slices.
//   node fw/tests/bank_web_test.mjs                 the checks
//   node fw/tests/bank_web_test.mjs --saw FILE      (run_sampler.sh) the integer saw sampler_test encodes, as bank.js
//                                                   encodes it, into FILE: the two encoders compared byte for byte
import fs from "fs";
import { createRequire } from "module";
const require = createRequire(import.meta.url);
const B = require("../web/bank.js"), X = require("../web/xfer.js");

// sampler_test.c's saw_pcm: integers only, the same in C and here
const saw = (n) => Int16Array.from({ length: n }, (_, i) => ((i * 37) % 2000) * 16 - 16000);
if (process.argv[2] === "--saw") { fs.writeFileSync(process.argv[3], B.encode(saw(12000))); process.exit(0); }

let checks = 0, fails = 0;
const want = (c, what) => { checks++; if (!c) { fails++; console.log("FAIL: " + what); } };

// the codec: a tone back within its error; the length in blocks; the last block's padding
const tone = Int16Array.from({ length: 10000 }, (_, i) => Math.round(16000 * Math.sin(2 * Math.PI * 220 * i / 22050)));
const a = B.encode(tone);
want(a.length === Math.ceil(10000 / 128) * 68, "encoded length " + a.length);
const back = B.decode(a, tone.length);
let err = 0, pw = 0;
for (let i = 0; i < tone.length; i++) { err += (back[i] - tone[i]) ** 2; pw += tone[i] ** 2; }
want(err / pw < 0.002, "ADPCM noise " + (err / pw).toFixed(5) + " of the tone");
want(a[2] === 0 && a[68 + 3] === 0 && a[68 + 2] <= 88, "a block's header (index 0..88, its fourth byte 0)");

// a bank: slot 1 a tone, slot 2 empty, slot 3 a saw in 4 slices, slot 5 sliced at given frames
const slots = new Array(16).fill(null);
slots[0] = { name: "Tone", rate: 22050, frames: tone.length, adpcm: a, slices: [] };
slots[2] = { name: "saw loop", rate: 44100, frames: 12000, adpcm: B.encode(saw(12000)), slices: [0, 3000, 6000, 9000] };
slots[4] = { name: "brk!", rate: 16000, frames: 5000, adpcm: B.encode(saw(5000)), slices: [4000, 1000, 1000, 99999] };
const f = B.build(slots);
want(B.check(f).ok, "bank.js's check: " + B.check(f).why);
want(X.checkBank(f).ok, "xfer.js's check: " + X.checkBank(f).why);
want(f[5] === 5, "count " + f[5] + " (the highest slot used + 1)");
want(f.length === 0x1000 + B.bytesFor(10000, 0) + B.bytesFor(12000, 4) + B.bytesFor(5000, 3),
     "the file's length is the slots' bytes: " + f.length);
want(f.subarray(532, 0x1000).every((b) => b === 0xFF), "the header block's rest erased (as readBank gives it back)");
const p = B.parse(f);
want(p.slots[1] === null && p.slots[3] === null && p.slots[0].name === "TONE" && p.slots[2].name === "SAW LOOP" && p.slots[4].name === "BRK!",
     "names / empty slots: " + JSON.stringify(p.slots.map((s) => s && s.name)));
want(JSON.stringify(p.slots[2].slices) === "[0,3000,6000,9000]", "slices " + p.slots[2].slices);
want(JSON.stringify(p.slots[4].slices) === "[1000,4000,4999]", "slices cleaned (sorted, under the end; the first anywhere): " + p.slots[4].slices);
want(p.slots[0].id === B.sampleId(a) && p.slots[0].id !== 0, "the id: the blocks' CRC-16");
const f2 = B.build(p.slots);
want(f2.length === f.length && f2.every((b, i) => b === f[i]), "build(parse(file)) is not the file byte for byte");
// a renamed, re-sliced sample keeps its bytes and its id
p.slots[0].name = "other"; p.slots[0].slices = [0, 5000];
const p3 = B.parse(B.build(p.slots));
want(p3.slots[0].id === B.sampleId(a) && p3.slots[0].adpcm.every((b, i) => b === a[i]), "renamed: its audio or id changed");
// a damaged byte, a bad table: refused by both checks
const d = f.slice(); d[0x1000 + 10] ^= 1;
want(!B.check(d).ok && !X.checkBank(d).ok, "a damaged byte passed");
// the room
want(B.ROOM === 0x37000 && B.bytesFor(128, 0) === 68 && B.bytesFor(129, 3) === 136 + 12, "the room's sums");
let threw = false;
try { B.build([{ name: "BIG", rate: 44100, frames: 500000, adpcm: new Uint8Array(Math.ceil(500000 / 128) * 68) }]); } catch (e) { threw = true; }
want(threw, "a bank over the room was built");
want(B.cleanName("hello world 123") === "HELLO WORL" && B.cleanName("a~b") === "A_B", "names: " + B.cleanName("hello world 123"));
// auto slices: four hits in silence, found where they start
const hits = new Float32Array(44100);
for (const at of [0, 9000, 20000, 33000]) for (let i = 0; i < 3000; i++) hits[at + i] = Math.exp(-i / 600) * Math.sin(i * 0.3);
const o = B.onsets(hits, 44100, 0.5);
const quiet = new Float32Array(44100);      // a noise of its own before the first hit: not slice 00
for (let i = 0; i < quiet.length; i++) quiet[i] = (i < 8000 ? 0.02 * Math.sin(i * 1.7) : 0) + (i >= 8000 ? hits[(i + 1000) % 44100] : 0);
const oq = B.onsets(quiet, 44100, 0.5);
want(oq.length === 4 && Math.abs(oq[0] - 8000) < 300, "onsets after a quiet noise " + oq);
want(o.length === 4 && o.every((v, k) => Math.abs(v - [0, 9000, 20000, 33000][k]) < 300), "onsets " + o);
// PER CUT: every cut at full level from its first frame, a near-silent one raised 24 dB at most, no step at a cut
{
  const rate = 22050, len = 22050, starts = [0, 5000, 10000, 15000], amp = [0.9, 0.1, 0.3, 0.0001], x = new Float32Array(len);
  for (let k = 0; k < 4; k++) for (let i = starts[k]; i < (starts[k + 1] || len); i++) x[i] = amp[k] * Math.cos(2 * Math.PI * 220 * (i - starts[k]) / rate);
  const was = x.slice(), y = B.levelCuts(x, starts, rate), pk = starts.map((a, k) => { let p = 0; for (let i = a; i < (starts[k + 1] || len) - 100; i++) p = Math.max(p, Math.abs(y[i])); return p; });
  want(pk.slice(0, 3).every((p) => Math.abs(p - 0.98) < 0.002), "per cut: peaks " + pk);
  want(starts.slice(0, 3).every((a) => Math.abs(y[a] - 0.98) < 0.002), "per cut: a cut's first frame is not at its level");
  want(Math.abs(pk[3] - 0.0001 * 16 * 0.98 / 0.9) < 1e-5, "per cut: a near-silent cut at " + pk[3]);
  want(y.every((v) => Math.abs(v) <= 0.9801) && x.every((v, i) => v === was[i]), "per cut: over full level, or its input changed");
  const flat = new Float32Array(len); for (let i = 0; i < len; i++) flat[i] = i < 10000 ? 0.05 : 0.1;
  flat[2000] = 0.5; const z = B.levelCuts(flat, [0, 10000], rate); let step = 0;
  for (let i = 9000; i < 9999; i++) step = Math.max(step, Math.abs(z[i + 1] - z[i]));
  want(step < 0.02, "per cut: the gain jumps by " + step + " before a cut");
  // a loud cut before a quiet one's comes down to it; a quiet one never swells into the louder gain after it
  const sw = new Float32Array(20000); for (let i = 0; i < 20000; i++) sw[i] = i < 10000 ? 0.5 : 0.05;
  sw[1000] = 0.9; const up = B.levelCuts(sw, [0, 10000], rate);
  for (let i = 2000; i < 9999; i++) if (up[i + 1] > up[i] + 1e-6) { want(false, "per cut: a swell at " + i); break; }
  want(Math.abs(up[9999] - up[5000]) < 1e-6 && up[10000] > 0.7, "per cut: the end before a louder gain " + up[9999] + ", then " + up[10000]);
  const one = B.levelCuts(new Float32Array([0, 0.5, -0.25]), [], rate);
  want(Math.abs(one[1] - 0.98) < 1e-6 && Math.abs(one[2] + 0.49) < 1e-6, "per cut: no slices is not the whole normalized");
  const late = B.levelCuts(flat, [5000, 10000], rate);
  want(late[4000] > 0.05 && late.every((v) => Math.abs(v) <= 0.9801) && Math.abs(late[7000] - 0.98) < 0.01, "per cut: the sound before the first slice " + late[4000] + ", in it " + late[7000]);
  want(B.levelCuts(new Float32Array(100), [0, 50], rate).every((v) => v === 0), "per cut: silence");
}
// built over the bank the FM-1 has: what is in it stays put, so few blocks change
{
  let seed = 7;
  const rnd = (n) => (seed = (Math.imul(seed, 1103515245) + 12345) >>> 0, (seed >>> 8) % n);
  const sound = (frames) => { const p = new Int16Array(frames); let v = 0; for (let i = 0; i < frames; i++) p[i] = v = Math.max(-20000, Math.min(20000, v + rnd(4001) - 2000)); return { name: "S" + rnd(1000), rate: 22050, frames, adpcm: B.encode(p), slices: [] }; };
  const blocks = (x, y) => { let n = 0; for (let a = 0x1000; a < y.length; a += 4096) { const e = Math.min(a + 4096, y.length); if (e > x.length || Buffer.compare(Buffer.from(x.subarray(a, e)), Buffer.from(y.subarray(a, e)))) n++; } return n; };
  const eq = (sl, file) => { const q = B.parse(file).slots; return sl.every((s, i) => s ? q[i] && q[i].name === B.cleanName(s.name) && q[i].rate === s.rate && q[i].frames === s.frames && Buffer.compare(Buffer.from(q[i].adpcm), Buffer.from(s.adpcm)) === 0 && q[i].slices.join() === B.cleanSlices(s.slices, s.frames).join() : !q[i]); };
  const apart = (file) => { const v = []; for (let i = 0; i < file[5]; i++) { const d = new DataView(file.buffer, 16 + i * 32); if (!d.getUint32(20, true)) continue; v.push([d.getUint32(12, true), d.getUint32(16, true)]); if (file[16 + i * 32 + 10]) v.push([d.getUint32(24, true), 4 * file[16 + i * 32 + 10]]); } v.sort((x, y) => x[0] - y[0]); return v.every((x, i) => !i || v[i - 1][0] + v[i - 1][1] <= x[0]); };
  let sl = new Array(16).fill(null);
  for (let i = 0; i < 8; i++) sl[i] = sound(20000 + rnd(9000));
  let f0 = B.build(sl), g;
  want(blocks(f0, B.build(sl, f0)) === 0 && B.build(sl, f0).length === f0.length, "the same slots over their own bank: another file");
  sl[3].name = "RENAMED"; g = B.build(sl, f0);
  want(blocks(f0, g) === 0 && eq(sl, g) && Buffer.compare(Buffer.from(g), Buffer.from(f0)), "a rename changes blocks: " + blocks(f0, g));
  f0 = g; const out = sl[2]; sl[2] = null; g = B.build(sl, f0);
  want(blocks(f0, g) === 0 && eq(sl, g), "a sample taken out changes blocks: " + blocks(f0, g));
  f0 = g; sl[2] = sound(out.frames - 500); g = B.build(sl, f0);
  want(blocks(f0, g) <= Math.ceil(sl[2].adpcm.length / 4096) + 1 && eq(sl, g), "a new sample in the room of an old one: " + blocks(f0, g));
  f0 = g; [sl[0], sl[5]] = [sl[5], sl[0]]; sl[4].slices = [100, 900, 5000]; g = B.build(sl, f0);
  want(blocks(f0, g) <= 2 && eq(sl, g), "two swapped and one sliced: " + blocks(f0, g));
  let bad = 0, whole = 0;
  for (let t = 0; t < 400; t++) {
    f0 = g; const i = rnd(16), w = rnd(5), keep = sl.slice();
    if (w === 0) sl[i] = null;
    else if (w === 1) sl[i] = sound(300 + rnd(30000));
    else if (w === 2 && sl[i]) sl[i] = { ...sl[i], slices: Array.from({ length: rnd(40) }, () => rnd(sl[i].frames)) };
    else if (w === 3) { const k = rnd(16);[sl[i], sl[k]] = [sl[k], sl[i]]; } else if (sl[i]) sl[i] = { ...sl[rnd(16)] || sl[i], name: "T" + t };
    if (sl.reduce((n, s) => n + (s ? B.bytesFor(s.frames, B.cleanSlices(s.slices, s.frames).length) : 0), 0) > B.ROOM) { sl = keep; continue; }
    g = B.build(sl, f0);
    if (!B.check(g).ok || !X.checkBank(g).ok || !eq(sl, g) || !apart(g)) bad++;
    if (Buffer.compare(Buffer.from(g), Buffer.from(B.build(sl))) === 0) whole++;
  }
  want(!bad, `${bad} of 400 changes gave a bank that is not the slots`);
  want(eq(sl, B.build(sl, f0.subarray(0, 5000))), "a damaged base: not packed");
}
console.log(`bank (page side): ${checks} checks, ${fails ? "FAILED" : "all passed"}`);
process.exit(fails ? 1 : 0);
