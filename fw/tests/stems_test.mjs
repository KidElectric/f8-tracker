// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Vasily Kazantsev
// The Ableton export (fw/web/stems.js, als.js) on a song made for it (stems/song.c) and on the demo song: what is in the
// files against what the song says. run_stems.sh builds the emulator with that song in it, and checks the Sets made here
// (fw/tools/als_check.py).   node stems_test.mjs F8TRACKER.wasm OUT
import fs from "node:fs";
import path from "node:path";
import zlib from "node:zlib";
import { createRequire } from "node:module";
import "../web/als.js";
import "../web/stems.js";
const [wasm, out] = process.argv.slice(2), { scan, render } = globalThis.F8_stems;
let checks = 0, fails = 0;
const want = (c, what) => { checks++; if (!c) { fails++; console.log("FAIL: " + what); } };
const same = (a, b, what) => want(JSON.stringify(a) === JSON.stringify(b), `${what}: ${JSON.stringify(a)}, not ${JSON.stringify(b)}`);
const mod = await WebAssembly.compile(fs.readFileSync(wasm));
const load = (ex) => { ex.web_init(); ex.web_test_song(); };

const s = await scan(mod, load);
// the takes: from the top; then row 02, for T6's chain; then the part below the empty row
// (GRV is heard from the step after it, so T1's first bar is two ticks longer than the others': the takes are, too)
same(s.takes.map((t) => [t.row, t.end]), [[0, 578], [2, 194], [4, 192]], "takes: row, ticks");
same(s.tempo, 130, "tempo");
same(s.takes[0].map.map((m) => [m.tick, m.bpm]), [[0, 130], [194 + 48 + 1, 97]], "the tempo changes");
same(s.missing, ["GONE"], "missing samples");
const T = s.takes[0].tracks;
same(T[0].notes.slice(0, 4).map((n) => n.at), [0, 6, 14, 98], "a swung kick's ticks");
same(T[0].chains.map((c) => [c.chain, c.at, c.end]), [[0, 0, 194], [1, 194, 386], [2, 386, 578]], "T1's chains");
same([...new Set(T[1].notes.filter((n) => n.at < 192).map((n) => n.key))].sort(), [60, 64, 67], "the arpeggio's notes");
same(T[1].notes.filter((n) => n.at >= 192 && n.at < 576).map((n) => [n.key, n.at, n.end]), [[48, 192, 576]], "the held note");
same(T[2].chains.length, 6, "T3's one chain, round and round");
want(T[2].notes.filter((n) => n.at === 24).length >= 3, "a chord is its notes: " + JSON.stringify(T[2].notes.slice(0, 5)));
same(T[4].notes.slice(0, 2).map(({ key, at, end, velocity }) => ({ key, at, end, velocity })), [{ key: 64, at: 0, end: 48, velocity: 100 }, { key: 64, at: 96, end: 144, velocity: 100 }], "MIDI OUT's note");
same(T[5].chains.length, 0, "T6 from the top");
same(s.takes[1].tracks[5].chains[0].chain, 12, "T6 from row 02");
same(s.rows.map((r) => r.name + ": " + r.chains.map((c) => c ?? "-").join(" ")), [
  "ROW 00: 0 3 6 7 8 - 9 10", "ROW 01: 1 4 6 7 8 - 9 11", "ROW 02: 2 5 6 7 8 - 9 10", "ROW 02: 2 5 6 7 8 12 9 10", "ROW 04: 13 - - - - - - -"], "the Session's rows");

// the same song, played again: the same takes, thrown notes too
same((await scan(mod, load)).takes.map((t) => t.log.map((e) => [...e])), s.takes.map((t) => t.log.map((e) => [...e])), "a second scan");

// each track alone, added up, is the mix before its limiter (a few LSB a track: each rounds for itself)
async function stem(track) {
  const ex = (await WebAssembly.instantiate(mod, { env: { web_clock_us: () => 0 } })).exports, pcm = [];
  ex.web_flash_reset(); load(ex); ex.web_take(0, track, s.takes[0].end);
  for (let n = 0; n < s.takes[0].frames + 44100;) { const k = ex.web_take_render(4096); pcm.push(new Int32Array(ex.memory.buffer, ex.web_pcm_at(), 2 * k).slice()); n += k; }
  const all = new Int32Array(pcm.reduce((a, p) => a + p.length, 0)); let at = 0;
  for (const p of pcm) { all.set(p, at); at += p.length; }
  return all;
}
const all = await stem(8), one = []; for (let t = 0; t < 8; t++) one.push(await stem(t));
let off = 0, top = 0;
for (let i = 0; i < all.length; i++) { let x = 0; for (const o of one) x += o[i]; off = Math.max(off, Math.abs(x - all[i])); top = Math.max(top, Math.abs(all[i])); }
want(top > 4000 && off <= 24, `the tracks added up: off by ${off}, of ${top}`);

// the files, as Live reads them
const attr = (x, tag) => { const m = x.match(new RegExp(`<${tag} Value="([^"]*)"`)); return m && m[1]; };
function unpack(files) {
  const als = files.find((f) => f.name.endsWith(".als")), xml = zlib.gunzipSync(als.bytes).toString(), pcm = {};
  for (const f of files) if (f.name.endsWith(".wav")) pcm[f.name.replace(/^[^/]*\//, "")] = new Int16Array(f.bytes.buffer, f.bytes.byteOffset + 44, (f.bytes.length - 44) / 2);
  const tracks = [...xml.matchAll(/<(Audio|Midi)Track Id[^]*?<\/\1Track>/g)].map((m) => {
    const x = m[0], list = x.match(/<ArrangerAutomation><Events>[^]*?<\/Events>/g) || [];
    return { kind: m[1], name: attr(x, "EffectiveName"), x,
      song: list.flatMap((l) => [...l.matchAll(/<(Audio|Midi)Clip Id="\d+" Time="([^"]*)">[^]*?<\/\1Clip>/g)].map((c) => ({ at: +c[2], x: c[0], name: attr(c[0], "Name") }))) };
  });
  return { xml, pcm, tracks };
}
const save = (files) => {
  for (const f of files) {
    const p = path.join(out, f.name);
    fs.mkdirSync(f.name.endsWith("/") ? p : path.dirname(p), { recursive: true });
    if (!f.name.endsWith("/")) fs.writeFileSync(p, f.bytes);
  }
};
const files = await render(s, "HARD/ONE:"), set = unpack(files);
save(files);
same(files[0].name, "HARDONE Project/HARDONE.als", "a name that is a file's");
want(files.some((f) => f.name === "HARDONE Project/Ableton Project Info/"), "the project's folder");
same(set.tracks.map((t) => t.kind[0] + " " + t.name), ["A T1 KICK +1", "A T2 ARPER", "A T3 PAD", "A T4 DICE", "A T6 ARPER", "A T8 KICK", "M T1 KICK +1 MIDI",
  "M T2 ARPER MIDI", "M T3 PAD MIDI", "M T4 DICE MIDI", "M T5 OUT MIDI", "M T6 ARPER MIDI", "M T7 GONE MIDI", "M T8 KICK MIDI"], "tracks (T5 and T7 make no sound here)");
const first = (pcm) => { for (let i = 0; i < pcm.length; i++) if (Math.abs(pcm[i]) > 8) return i >> 1; return -1; };
const k0 = s.takes[0], kick = first(set.pcm["Samples/T1 KICK +1 from row 00.wav"]);
want(kick >= 0 && kick < 128 + 32, "the first kick starts its file: at frame " + kick);
// T8's one hit, after the tempo change: at its tick's frame, and never before it (a clip that starts there cuts nothing)
const hit = k0.tracks[7].notes.map((n) => n.at), at8 = first(set.pcm["Samples/T8 KICK from row 00.wav"]), f8 = k0.frame(hit[0]);
same(hit, [3 * 96 + 72], "T8's hit");
want(at8 >= Math.floor(f8) && at8 < f8 + 64 + 32, `T8's hit at its tick: frame ${at8}, ticked ${f8.toFixed(1)}`);
// every clip's beats against its file's: the markers go up, and where Live has the hit is where the song had it
for (const t of set.tracks.filter((x) => x.kind === "Audio")) for (const c of t.song) {
  const w = [...c.x.matchAll(/SecTime="([^"]*)" BeatTime="([^"]*)"/g)].map((m) => [+m[1], +m[2]]);
  want(w.length >= 2 && w.every((m, i) => !i || (m[0] > w[i - 1][0] && m[1] > w[i - 1][1])), t.name + "'s warp markers go up");
  if (t.name === "T8 KICK" && c.at < 24) {
    let i = 0; while (i < w.length - 2 && w[i + 1][0] <= at8 / 44100) i++;
    const beat = w[i][1] + (at8 / 44100 - w[i][0]) * (w[i + 1][1] - w[i][1]) / (w[i + 1][0] - w[i][0]);
    want(Math.abs(beat - hit[0] / 24) < .01, `the hit's beat in Live: ${beat.toFixed(4)}, not ${hit[0] / 24}`);
  }
}
const tempo = [...set.xml.matchAll(/<FloatEvent Id="\d+" Time="([^"]*)" Value="([^"]*)"/g)].map((m) => [+m[1], +m[2]]);
want(tempo.length >= 5 && tempo[0][1] === 130 && Math.abs(tempo[1][0] - 243 / 24) < 1e-6 && tempo[1][1] === 130 && tempo[2][1] === 97, "the tempo's automation: " + JSON.stringify(tempo));
// the held note is on in both of its chains
same(set.tracks.find((t) => t.name === "T2 ARPER MIDI").song.slice(1, 3).map((c) => [c.name, (c.x.match(/<MidiNoteEvent/g) || []).length]), [["CHAIN 04", 1], ["CHAIN 05", 1]], "a note held over a chain");
same(set.tracks.filter((t) => t.kind === "Midi").map((t) => t.name + ": " + t.x.match(/<Devices><(\w+) Id="\d+">/)[1]), ["T1 KICK +1 MIDI: Drift", "T2 ARPER MIDI: Drift",
  "T3 PAD MIDI: Drift", "T4 DICE MIDI: Drift", "T5 OUT MIDI: Drift", "T6 ARPER MIDI: Drift", "T7 GONE MIDI: Drift", "T8 KICK MIDI: DrumGroupDevice"],
  "what each MIDI track plays (T1 has a synth too, and T7's sample is not there)");
same(set.tracks.filter((t) => t.kind === "Midi" && !/<Speaker><LomId Value="0" \/><Manual Value="false"/.test(t.x)).map((t) => t.name), ["T5 OUT MIDI"], "MIDI tracks left on: MIDI OUT's");
const main = set.xml.slice(set.xml.indexOf("<MainTrack")).match(/<Volume><LomId Value="0" \/><Manual Value="([^"]*)"/);
let loud = 0; for (const v of all) loud = Math.max(loud, Math.abs(v));
want(loud > 32767 && +main[1] * loud <= 32767 && +main[1] * loud > 24000, `Main comes down for tracks that add up to ${loud}: ${main[1]}`);

// Live Intro's: no more scenes than it keeps; audio alone for Lite
const few = unpack(await render(s, "FEW", { scenes: 2, midi: false }));
same([(few.xml.match(/<Scene Id=/g) || []).length, few.tracks.filter((t) => t.kind === "Midi").length], [2, 0], "two scenes, no MIDI");

// a sample of one's own: with the bank read in over the transfer it is there and heard, without it it is missing
const need = createRequire(import.meta.url), X = need("../web/xfer.js"), BK = need("../web/bank.js");
const slots = new Array(16).fill(null), saw = Int16Array.from({ length: 6000 }, (_, i) => ((i * 37) % 2000) * 16 - 16000);
slots[0] = { name: "mine", rate: 22050, frames: 6000, adpcm: BK.encode(saw), slices: [] };
const project = new Uint8Array(fs.readFileSync(new URL("../demo/F8-DEMO.f8prj", import.meta.url)));
const mine = (image) => async (ex) => { globalThis.F8_stems.flashed(image)(ex); ex.web_test_song(); ex.web_test_sid(0); };
const [bare, full] = [await globalThis.F8_stems.flash(mod, X, project, null), await globalThis.F8_stems.flash(mod, X, project, BK.build(slots))];
same((await scan(mod, mine(bare))).missing, ["GONE"], "no bank: its sample is missing");
const own = await scan(mod, mine(full));
same(own.missing, [], "the bank read: nothing missing");
const owned = unpack(await render(own, "OWN")), t7 = owned.pcm["Samples/T7 GONE from row 00.wav"];
want(/<Devices><OriginalSimpler /.test(owned.tracks.find((t) => t.name === "T7 GONE MIDI").x), "a sample of one's own is in a Simpler");
want(t7 && t7.some((v) => Math.abs(v) > 1000), "a sample of one's own is heard");
same((await scan(mod, globalThis.F8_stems.flashed(full))).takes.map((t) => t.end), [1536], "a saved project beside a bank opens");

// a song of drums and samples: what its MIDI plays in Live, a pad's file at each note's beat, is what the F8 plays there
const kit = await scan(mod, (ex) => { ex.web_init(); ex.web_test_kit(); }), kits = await render(kit, "KIT"), live = unpack(kits), K = kit.takes[0];
save(kits);
const val = (x, tag) => +x.match(new RegExp(`<${tag}><LomId Value="0" /><Manual Value="([^"]*)"`))[1];
const sample = (x) => ({ name: attr(x.slice(x.indexOf("<MultiSamplePart")), "Name"), pcm: live.pcm[attr(x, "RelativePath")], root: +attr(x, "RootKey"), held: !!val(x, "SustainMode"),
  gain: 10 ** ((val(x.slice(x.indexOf("<VolumeAndPan>")), "Volume") + 5.7) / 20) });
const midi = (n) => live.tracks.find((t) => t.kind === "Midi" && t.name.startsWith(n + " ")).x, pads = {};
for (const n of ["T1", "T2", "T6"]) pads[n] = Object.fromEntries([...midi(n).matchAll(/<DrumBranch [^]*?<\/DrumBranch>/g)]
  .map((m) => [128 - attr(m[0], "ReceivingNote"), { ...sample(m[0]), choke: attr(m[0], "ChokeGroup"), sends: attr(m[0], "SendingNote") }]));
const padList = (n) => Object.entries(pads[n]).map(([k, p]) => k + " " + p.name);
same(padList("T1"), ["KICK", "KICK 808", "SNARE", "CLAP", "RIM", "CL HAT", "OP HAT", "TOM LO", "TOM HI", "CRASH", "COWBELL", "SHAKER", "CLAVE", "TOM HI 2"]
  .map((n, i) => 36 + i + " " + n), "the sliced KIT's pads, from C1: a drum each, and the one that PIT moved");
same(padList("T2").slice(0, 2), ["36 BOOM C-4", "37 BOOM G-4"], "a pad a pitch of a DRUMSYN");
want(padList("T2").length === 4 && pads.T2[38].name !== pads.T2[39].name, "a pad a model, called by it: " + padList("T2"));
same(Object.values(pads.T6).map((p) => p.name), ["CHOP", "CHOP 2"], "a sample by its starts");
want(Object.values(pads).every((t) => Object.values(t).every((p) => p.choke === "1" && p.sends === "60" && p.root === 60)), "a pad plays its file as it is, and ends the last one");
same(Object.values(pads.T1).filter((p) => p.held).map((p) => p.name), ["CRASH"], "the pads that stop with their note: the hit that KIL ends");
const simpler = (n) => sample(midi(n).match(/<OriginalSimpler [^]*?<\/OriginalSimpler>/)[0]), bell = simpler("T3"), round = simpler("T4");
same([bell.name, bell.root, bell.held, round.name, round.held], ["BELL", 48, false, "ROUND", true], "one sample at three pitches, and a loop: each a Simpler");
same([...new Set([...midi("T3").matchAll(/<MidiKey Value="(\d+)"/g)].map((m) => +m[1]))].sort(), [43, 48, 55], "the pitches");
same([simpler("T7").name, [...new Set([...midi("T7").matchAll(/<MidiKey Value="(\d+)"/g)].map((m) => +m[1]))]], ["SAME", [simpler("T7").root]], "a sample that ignores its note: one key, its own");
want(/<Devices><Drift /.test(midi("T5")), "a drum and a synth on one track: Drift");
const wrong = (n, pad, count) => {                       // each hit until the next: the track's own sound against its pad's
  const stem = live.pcm[Object.keys(live.pcm).find((f) => f.startsWith(`Samples/${n} `) && !f.includes("sounds/"))], hits = [];
  for (const c of live.tracks.find((t) => t.kind === "Midi" && t.name.startsWith(n + " ")).song) for (const k of c.x.matchAll(/<KeyTrack [^]*?<\/KeyTrack>/g))
    for (const m of k[0].matchAll(/Time="([^"]*)" Duration="([^"]*)" Velocity="(\d+)"/g)) hits.push({ at: (c.at + +m[1]) * 24, long: +m[2] * 24, key: +attr(k[0], "MidiKey"), vel: +m[3] });
  hits.sort((a, b) => a.at - b.at);
  want(hits.length === count, `${n}'s hits: ${hits.length}, not ${count}`);
  return hits.map((h, i) => {                            /* (past the first 2 ms: what the last hit fades out over) */
    const p = pad(h.key), f = Math.round(K.frame(h.at)), next = i + 1 < hits.length ? K.frame(hits[i + 1].at) : Infinity;
    const to = Math.min(next, K.frame(p.held ? h.at + h.long : 1e6), f + p.pcm.length / 2) - f - 300;
    let best = Infinity;
    for (let d = 0; d <= 64; d++) {
      let e = 0, x = 0;
      for (let j = 100; j < to; j += 7) { const a = stem[2 * (f + d + j)], b = p.pcm[2 * j] * p.gain * h.vel / 127; e += (a - b) ** 2; x += a * a; }
      best = Math.min(best, Math.sqrt(e / x));
    }
    return [p.name, +(100 * best).toFixed(1)];
  });
};
const offs = { T1: wrong("T1", (k) => pads.T1[k], 8), T2: wrong("T2", (k) => pads.T2[k], 5), T6: wrong("T6", (k) => pads.T6[k], 2), T4: wrong("T4", () => round, 1), T7: wrong("T7", () => simpler("T7"), 2) };
for (const [n, l] of Object.entries(offs)) same(l.filter((x) => !(x[1] < 1)), [], n + "'s pads against its own sound, off by %");

// the demo song, and a song with nothing in it
const demo = await scan(mod, (ex) => { ex.web_init(); ex.web_song_demo(); });
same([demo.takes.length, demo.rows.length, demo.missing.length, demo.capped], [1, 2, 0, false], "the demo song");
const demos = await render(demo, "F8 DEMO"), T1 = unpack(demos).tracks.find((t) => t.name === "T1 HAT CL MIDI");
save(demos);
want(/<Devices><DrumGroupDevice /.test(T1.x) && !/<Drift /.test(T1.x), "the demo's drums are a Drum Rack");
let empty = ""; try { await scan(mod, (ex) => ex.web_init()); } catch (e) { empty = e.message; }
want(/empty/.test(empty), "an empty song says so: " + empty);
console.log(`stems_test: ${checks} checks, ${fails} failed`);
process.exit(fails ? 1 : 0);
