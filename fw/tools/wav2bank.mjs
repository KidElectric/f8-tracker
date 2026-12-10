#!/usr/bin/env node
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 F8 Tracker contributors
// WAV files into a sample bank file (.f8smp) from the command line, as the SAMPLES page makes one (fw/web/bank.js):
// each WAV mixed to mono, resampled (windowed sinc), normalized, encoded; sliced evenly or at its hits. The bank opens
// in the SAMPLES page (OPEN BANK FILE), which writes it to the FM-1 or the emulator.
//
//   node fw/tools/wav2bank.mjs OUT.f8smp SPEC...
//   SPEC: file.wav[,name=NAME][,rate=22050][,slices=16|hits|hits:0.6|none][,slot=1-16]
//   e.g.  node fw/tools/wav2bank.mjs amen.f8smp amen.wav,name=AMEN,slices=16 amen.wav,name=AMEN HITS,slices=hits
import fs from "fs";
import { createRequire } from "module";
const B = createRequire(import.meta.url)("../web/bank.js");

// a WAV's frames, mono, -1..1: PCM 8/16/24/32-bit or float 32/64
function readWav(path) {
  const b = fs.readFileSync(path), v = new DataView(b.buffer, b.byteOffset, b.byteLength);
  if (b.toString("ascii", 0, 4) !== "RIFF" || b.toString("ascii", 8, 12) !== "WAVE") throw new Error(`${path}: not a WAV`);
  let fmt = null, data = null;
  for (let i = 12; i + 8 <= b.length;) {
    const id = b.toString("ascii", i, i + 4), n = v.getUint32(i + 4, true);
    if (id === "fmt ") fmt = { tag: v.getUint16(i + 8, true), ch: v.getUint16(i + 10, true), rate: v.getUint32(i + 12, true), bits: v.getUint16(i + 22, true) };
    if (id === "fmt " && fmt.tag === 0xFFFE) fmt.tag = v.getUint16(i + 32, true);   // (WAVE_FORMAT_EXTENSIBLE: its sub-format)
    if (id === "data") data = { at: i + 8, n: Math.min(n, b.length - i - 8) };
    i += 8 + n + (n & 1);
  }
  if (!fmt || !data) throw new Error(`${path}: no fmt or data chunk`);
  const bps = fmt.bits / 8, frames = Math.floor(data.n / (bps * fmt.ch)), x = new Float32Array(frames);
  const rd = (o) => {
    if (fmt.tag === 3) return fmt.bits === 64 ? v.getFloat64(o, true) : v.getFloat32(o, true);
    if (fmt.bits === 8) return (b[o] - 128) / 128;
    if (fmt.bits === 16) return v.getInt16(o, true) / 32768;
    if (fmt.bits === 24) return ((b[o] | (b[o + 1] << 8) | (b[o + 2] << 16)) << 8 >> 8) / 8388608;
    if (fmt.bits === 32) return v.getInt32(o, true) / 2147483648;
    throw new Error(`${path}: ${fmt.bits}-bit samples`);
  };
  if (fmt.tag !== 1 && fmt.tag !== 3) throw new Error(`${path}: format ${fmt.tag} (PCM or float only)`);
  for (let f = 0; f < frames; f++) {
    let s = 0;
    for (let c = 0; c < fmt.ch; c++) s += rd(data.at + (f * fmt.ch + c) * bps);
    x[f] = s / fmt.ch;
  }
  return { x, rate: fmt.rate };
}
// windowed-sinc resampling (a Blackman window, 32 taps a side), the cutoff under the lower Nyquist
function resample(x, from, to) {
  if (from === to) return x;
  const r = to / from, n = Math.round(x.length * r), out = new Float32Array(n), fc = Math.min(1, r) * 0.95, H = 32;
  for (let i = 0; i < n; i++) {
    const t = i / r, c = Math.floor(t);
    let s = 0, w = 0;
    for (let k = c - Math.ceil(H / Math.min(1, r)) + 1; k <= c + Math.ceil(H / Math.min(1, r)); k++) {
      if (k < 0 || k >= x.length) continue;
      const d = (t - k) * fc, span = H / fc;
      if (Math.abs(t - k) >= span) continue;
      const sinc = d === 0 ? 1 : Math.sin(Math.PI * d) / (Math.PI * d);
      const a = (t - k) / span, win = 0.42 + 0.5 * Math.cos(Math.PI * a) + 0.08 * Math.cos(2 * Math.PI * a);
      s += x[k] * sinc * win; w += sinc * win;
    }
    out[i] = w ? s / w : 0;
  }
  return out;
}

const [out, ...specs] = process.argv.slice(2);
if (!out || !specs.length) { console.log(fs.readFileSync(new URL(import.meta.url)).toString().split("\n").slice(3, 11).join("\n")); process.exit(1); }
const slots = new Array(16).fill(null);
for (const spec of specs) {
  const [file, ...opts] = spec.split(",");
  const o = Object.fromEntries(opts.map((p) => p.split("=")));
  const rate = +(o.rate || 22050), w = readWav(file);
  const y = resample(w.x, w.rate, rate);
  let peak = 0;
  for (const s of y) peak = Math.max(peak, Math.abs(s));
  const g = peak ? 0.98 / peak : 1, pcm = Int16Array.from(y, (s) => Math.max(-32768, Math.min(32767, Math.round(s * g * 32767))));
  let slices = [];
  const sl = o.slices || "none";
  if (/^\d+$/.test(sl)) slices = Array.from({ length: +sl }, (_, k) => Math.floor(pcm.length * k / +sl));
  else if (sl.startsWith("hits")) slices = B.onsets(Float32Array.from(pcm, (s) => s / 32768), rate, +(sl.split(":")[1] || 0.5)).slice(0, 64);
  const at = o.slot ? +o.slot - 1 : slots.findIndex((s) => !s);
  if (at < 0 || at > 15) throw new Error("no slot left");
  const name = B.cleanName(o.name || file.split("/").pop().replace(/\.[^.]*$/, ""));
  slots[at] = { name, rate, frames: pcm.length, adpcm: B.encode(pcm), slices: B.cleanSlices(slices, pcm.length) };
  console.log(`U${String(at + 1).padStart(2, "0")} ${name.padEnd(10)} ${(pcm.length / rate).toFixed(2)} s at ${rate} Hz, ${slots[at].slices.length || "no"} slices, ${(B.bytesFor(pcm.length, slots[at].slices.length) / 1024).toFixed(1)} KB`);
}
const f = B.build(slots);
fs.writeFileSync(out, f);
console.log(`${out}: ${((f.length - B.DATA) / 1024).toFixed(1)} KB of ${(B.ROOM / 1024).toFixed(0)} KB`);
