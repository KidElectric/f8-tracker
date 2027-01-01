// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 F8 Tracker contributors
// Three small Live Sets to open in Live, made by fw/web/als.js from the blank Set of the Live on this Mac (read from the
// app: Ableton's file is not ours to keep here). BASIC keeps the blank's own tracks; FULL has what an export would, all
// 16 of Live Intro's tracks and scenes; MORE ROWS has 24 scenes, over Intro's limit (ROW 10 on play the first bars
// again). In all, each bar is a chain: in the song, and as a Session scene.
//   node fw/tools/als_test_sets.mjs OUT [Ableton Live.app]
import fs from "fs";
import path from "path";
import zlib from "zlib";
import "../web/als.js";
const out = process.argv[2], app = process.argv[3] ||
  fs.readdirSync("/Applications").filter((n) => /^Ableton Live.*\.app$/.test(n)).sort().map((n) => "/Applications/" + n).pop();
if (!out || !app) { console.error("node fw/tools/als_test_sets.mjs OUT [Ableton Live.app]"); process.exit(2); }
const blank = zlib.gunzipSync(fs.readFileSync(app + "/Contents/App-Resources/Builtin/Templates/DefaultLiveSet.als")).toString("utf8");
const TEMPO = 97, RATE = 44100, BARS = 16, BEATS = BARS * 4, FRAMES = Math.round(BEATS * 60 / TEMPO * RATE);
const at = (beat) => Math.round(beat * 60 / TEMPO * RATE), hex = (n) => n.toString(16).toUpperCase().padStart(2, "0");

/* the song: a chord a bar, each track its own part of it. Notes: { key, at, length } in beats from the start */
const ROOT = [45, 41, 48, 43];                                      /* Am F C G */
const THIRD = [3, 4, 4, 4];
const bar = (f) => Array.from({ length: BARS }, (_, b) => f(ROOT[b & 3], THIRD[b & 3], b).map((n) => ({ ...n, at: n.at + b * 4 }))).flat();
const beats = (key, l, ...w) => w.map((a) => ({ key, at: a, length: l }));
const PARTS = [
  ["CLICK", () => bar(() => [...beats(84, .1, 0), ...beats(72, .1, 1, 2, 3)])],          /* (each beat; a bar's first is higher) */
  ["BASS", () => bar((r) => beats(r - 12, .4, 0, .75, 1.5, 2.5, 3))],
  ["HELD", () => Array.from({ length: 8 }, (_, i) => ({ key: ROOT[(i * 2) & 3] + 12, at: i * 8 + 2, length: 4 }))],   /* (over the bar line) */
  ["ARP", () => bar((r, t) => Array.from({ length: 8 }, (_, i) => ({ key: r + 24 + [0, t, 7, 12][i & 3], at: i / 2, length: .2 })))],
  ["CHORD", () => bar((r, t) => [0, t, 7].flatMap((k) => beats(r + 12 + k, .3, .5, 2)))],
  ["BELL", () => bar((r) => beats(r + 36, .8, 1, 3.5))],
  ["OFFBEAT", () => bar((r) => beats(r + 19, .2, .5, 1.5, 2.5, 3.5))],
  ["LEAD", () => bar((r, t, b) => b & 1 ? beats(r + 31, 1, 0) : [...beats(r + 24, .5, 0), ...beats(r + 24 + t, .5, 1.5), ...beats(r + 31, .8, 3)])],
].map(([name, f]) => ({ name, notes: f() }));

function wav(notes, file) {
  const mix = new Float32Array(FRAMES);
  for (const n of notes) {
    const hz = 440 * 2 ** ((n.key - 69) / 12), a = at(n.at), z = Math.min(at(n.at + n.length), FRAMES);
    for (let i = a; i < z; i++) mix[i] += .16 * Math.sin(2 * Math.PI * hz * (i - a) / RATE) * Math.min(1, (i - a) / 40, (z - i) / 200);
  }
  const b = Buffer.alloc(44 + FRAMES * 4);
  b.write("RIFF"); b.writeUInt32LE(36 + FRAMES * 4, 4); b.write("WAVEfmt ", 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20); b.writeUInt16LE(2, 22);
  b.writeUInt32LE(RATE, 24); b.writeUInt32LE(RATE * 4, 28); b.writeUInt16LE(4, 32); b.writeUInt16LE(16, 34); b.write("data", 36); b.writeUInt32LE(FRAMES * 4, 40);
  for (let i = 0; i < FRAMES; i++) { const s = Math.round(mix[i] * 32767); b.writeInt16LE(s, 44 + i * 4); b.writeInt16LE(s, 46 + i * 4); }
  fs.writeFileSync(file, b);
  return b.length;
}

fs.mkdirSync(path.join(out, "Samples"), { recursive: true });
fs.mkdirSync(path.join(out, "Ableton Project Info"), { recursive: true });
PARTS.forEach((p, i) => {
  p.label = `T${i + 1} ${p.name}`;
  const rel = `Samples/${p.label}.wav`;
  p.file = { path: rel, bytes: wav(p.notes, path.join(out, rel)), frames: FRAMES, rate: RATE };
});
const COLORS = [14, 1, 3, 20, 9, 11, 25, 12];
const audio = (p, i, rows, chain, bars = BARS) => {
  const clips = Array.from({ length: bars }, (_, b) => ({ name: chain(i, b), file: p.file, start: b % BARS * 4, length: 4, at: b * 4 }));
  return { kind: "audio", name: p.label, color: COLORS[i], session: clips.slice(0, rows), song: clips };
};
const midi = (p, i, rows, chain, bars = BARS) => {
  const clips = Array.from({ length: bars }, (_, b) => ({ name: chain(i, b), length: 4, at: b * 4,
    notes: p.notes.filter((n) => n.at >= b % BARS * 4 && n.at < b % BARS * 4 + 4).map((n) => ({ ...n, at: n.at - b % BARS * 4 })) }));
  return { kind: "midi", name: p.label + " MIDI", color: COLORS[i], muted: true, session: clips.slice(0, rows), song: clips };
};
const save = (name, set) => { fs.writeFileSync(path.join(out, name), zlib.gzipSync(globalThis.alsSet(blank, set))); console.log(path.join(out, name)); };
const scenes = (n) => Array.from({ length: n }, (_, b) => "ROW " + hex(b)), chain = (i, b) => "CHAIN " + hex(i * 16 + b);
save("F8 test 1 - basic.als", { tempo: TEMPO, scenes: scenes(8), tracks: [
  ...[0, 2].map((i) => midi(PARTS[i], i, 8, chain)), ...[0, 2].map((i) => audio(PARTS[i], i, 8, chain))] });
save("F8 test 2 - full.als", { tempo: TEMPO, scenes: scenes(16), tracks: [
  ...PARTS.map((p, i) => audio(p, i, 16, chain)), ...PARTS.map((p, i) => midi(p, i, 16, chain))] });
save("F8 test 3 - more rows.als", { tempo: TEMPO, scenes: scenes(24), tracks: [
  ...PARTS.map((p, i) => audio(p, i, 24, (t, b) => `T${t + 1} ROW ${hex(b)}`, 24)),
  ...PARTS.map((p, i) => midi(p, i, 24, (t, b) => `T${t + 1} ROW ${hex(b)}`, 24))] });
