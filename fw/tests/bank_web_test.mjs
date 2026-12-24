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
want(f.length === 0x1000 + B.bytesFor(10000, 0) + B.bytesFor(12000, 4) + B.bytesFor(5000, 4),
     "the file's length is the slots' bytes: " + f.length);
want(f.subarray(532, 0x1000).every((b) => b === 0xFF), "the header block's rest erased (as readBank gives it back)");
const p = B.parse(f);
want(p.slots[1] === null && p.slots[3] === null && p.slots[0].name === "TONE" && p.slots[2].name === "SAW LOOP" && p.slots[4].name === "BRK!",
     "names / empty slots: " + JSON.stringify(p.slots.map((s) => s && s.name)));
want(JSON.stringify(p.slots[2].slices) === "[0,3000,6000,9000]", "slices " + p.slots[2].slices);
want(JSON.stringify(p.slots[4].slices) === "[0,1000,4000,4999]", "slices cleaned (sorted, from 0, under the end): " + p.slots[4].slices);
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
  want(B.levelCuts(new Float32Array(100), [0, 50], rate).every((v) => v === 0), "per cut: silence");
}
console.log(`bank (page side): ${checks} checks, ${fails ? "FAILED" : "all passed"}`);
process.exit(fails ? 1 : 0);
