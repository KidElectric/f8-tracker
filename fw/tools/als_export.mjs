// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Vasily Kazantsev
// A project as an Ableton Live project folder, from the command line: the PROJECTS tab's ABLETON.
//   node fw/tools/als_export.mjs OUT [PROJECT.f8prj] [--wasm f8tracker.wasm] [--scenes 16]      (no project: the demo song)
import fs from "node:fs";
import path from "node:path";
import { createRequire } from "node:module";
import "../web/als.js";
import "../web/stems.js";
const arg = process.argv.slice(2), opt = (k, d) => { const i = arg.indexOf(k); return i < 0 ? d : arg.splice(i, 2)[1]; };
const wasm = opt("--wasm", "build/fw/web/f8tracker.wasm"), scenes = +opt("--scenes", 16), [out, file] = arg;
if (!out) { console.error("usage: als_export.mjs OUT [PROJECT.f8prj] [--wasm FILE] [--scenes N]"); process.exit(2); }
const X = createRequire(import.meta.url)("../web/xfer.js"), S = globalThis.F8_stems, fw = fs.readFileSync(wasm);
const name = file ? path.basename(file, ".f8prj") : "F8 demo";
const load = file ? S.flashed(await S.flash(fw, X, new Uint8Array(fs.readFileSync(file)), null)) : (ex) => { ex.web_init(); ex.web_song_demo(); };
const s = await S.scan(fw, load);
for (const f of await globalThis.F8_stems.render(s, name, { scenes })) {
  const p = path.join(out, f.name);
  if (f.name.endsWith("/")) { fs.mkdirSync(p, { recursive: true }); continue; }
  fs.mkdirSync(path.dirname(p), { recursive: true });
  fs.writeFileSync(p, f.bytes);
  console.log(p);
}
console.log(`${s.takes.length} take(s), ${s.rows.length} row(s), ${s.takes.map((t) => (t.frames / 44100).toFixed(1) + " s").join(", ")}${s.missing.length ? "; missing samples: " + s.missing.join(", ") : ""}`);
