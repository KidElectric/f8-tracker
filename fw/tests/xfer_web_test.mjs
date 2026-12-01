// SPDX-License-Identifier: GPL-3.0-only
// The transfer's page side (fw/web/xfer.js) against the emulator's firmware (build/fw/web/f8tracker.wasm), headless:
// a project (save_golden.bin's stream in a header) written into a slot, listed, read back whole, written into
// another, erased; a damaged file refused before anything is sent.
//   node fw/tests/xfer_web_test.mjs build/fw/web/f8tracker.wasm
import fs from "fs";
import { createRequire } from "module";
const X = createRequire(import.meta.url)("../web/xfer.js");
const [wasmPath] = process.argv.slice(2);
const t0 = process.hrtime.bigint();
const { instance } = await WebAssembly.instantiate(fs.readFileSync(wasmPath),
  { env: { web_clock_us: () => Number(process.hrtime.bigint() - t0) / 1000 } });
const ex = instance.exports;
ex.web_flash_reset(); ex.web_master(512); ex.web_init();
const run = (ms) => { for (let f = Math.round(ms * 44.1); f > 0; f -= 1024) ex.web_render(Math.min(1024, f)); };
run(2000);

let checks = 0, fails = 0;
const want = (c, what) => { checks++; if (!c) { fails++; console.log("FAIL: " + what); } };

// the transport: a message staged and pushed, the main loop run, what came out handed to the listener
let listener = null, sent = 0;
const transport = {
  send(m) {
    sent++;
    new Uint8Array(ex.memory.buffer, ex.web_sysex_stage(), m.length).set(m);
    ex.web_sysex_out_clear(); ex.web_sysex_push(m.length); run(30);
    const o = Array.from(new Uint8Array(ex.memory.buffer, ex.web_sysex_out(), ex.web_sysex_out_len()));
    ex.web_sysex_out_clear();
    for (let i = 0; i < o.length;) { const j = o.indexOf(0xF7, i); if (j < 0) break; if (listener) listener(Uint8Array.from(o.slice(i, j + 1))); i = j + 1; }
  },
  listen(fn) { listener = fn; return () => { listener = null; }; },
};
const s = X.session(transport, { timeout: 500 });

// a file from save_golden.bin's stream: the header as save.c writes it (hdr_t, 40 bytes), the page's rest erased
const stream = fs.readFileSync(new URL("save_golden.bin", import.meta.url));
// (hdr_t: magic 0, format 4, slot 5, REVISION 6, seq 8, len 12, the stream's CRC 16, layout 20, name 24, hcrc 36)
const file = new Uint8Array(256 + stream.length).fill(0xFF, 0, 256);
const hv = new DataView(file.buffer);
file.set(stream, 256);
file.set([0x46, 0x4D, 0x38, 0x50, 15, 0, 1, 0]);                // "FM8P", format 15, slot, REVISION 1 (its day's)
hv.setUint32(8, 1, true); hv.setUint32(12, stream.length, true);
hv.setUint32(16, X.crc32(file, 256), true); hv.setUint32(20, 0, true);
file.fill(0, 24, 36); file.set([...Buffer.from("GOLDEN")], 24);
hv.setUint32(36, X.crc32(file, 0, 36), true);
want(X.check(file).ok, "the test's own file: " + X.check(file).why);

try {
  let l = await s.list();
  want(l.version === 1 && l.slots.length > 8 && l.slots.every((e) => e.state === "empty"), "LIST of a new FM-1");
  await s.write(4, file);
  l = await s.list();
  want(l.slots[4].state === "ok" && l.slots[4].name === "GOLDEN" && l.slots[4].bytes === file.length, `slot 4: ${JSON.stringify(l.slots[4])}`);
  const back = await s.read(4);
  want(back.length === file.length && Buffer.compare(Buffer.from(back.subarray(256)), Buffer.from(file.subarray(256))) === 0,
       "read back: the stream differs");
  want(back[5] === 4 && X.check(back).ok, "read back: the header has this device's slot and checks");
  await s.write(6, back);
  await s.erase(4);
  l = await s.list();
  want(l.slots[4].state === "empty" && l.slots[6].state === "ok" && l.slots[6].name === "GOLDEN", "after erase 4 / write 6");
  const n0 = sent, bad = file.slice(); bad[300] ^= 1;
  let threw = null;
  try { await s.write(7, bad); } catch (e) { threw = e; }
  want(threw && threw.code === "badfile" && sent === n0, "a damaged file: refused before sending (" + (threw && threw.message) + ")");
  threw = null;
  try { await s.read(9); } catch (e) { threw = e; }
  want(threw && threw.code === "none", "read of an empty slot: " + (threw && threw.code));
} catch (e) {
  want(false, "threw: " + e.message);
}
s.close();
console.log(`xfer (page side, emulator): ${checks} checks, ${fails ? "FAILED" : "all passed"}`);
process.exit(fails ? 1 : 0);
