// SPDX-License-Identifier: GPL-3.0-only
// The transfer's page side (fw/web/xfer.js) against the emulator's firmware (build/fw/web/f8tracker.wasm), headless:
// a project (save_golden.bin's stream in a header) written into a slot, listed, read back whole, written into
// another, erased; a damaged file refused before anything is sent.
//   node fw/tests/xfer_web_test.mjs build/fw/web/f8tracker.wasm
import fs from "fs";
import { createRequire } from "module";
const X = createRequire(import.meta.url)("../web/xfer.js");
const BK = createRequire(import.meta.url)("../web/bank.js");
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
let listener = null, sent = 0, old = false;   // (old: a firmware from before SUMS)
const count = {};                        // the messages sent, by command
const transport = {
  send(m) {
    sent++; count[m[4]] = (count[m[4]] || 0) + 1;
    if (old && m[4] === 0x5A) { queueMicrotask(() => listener(Uint8Array.from([0xF0, 0x7D, 0x50, 0x54, 0x5E, ...X.pack7([0x5A, 1, 0, 0, 0, 0]), 0xF7]))); return; }
    new Uint8Array(ex.memory.buffer, ex.web_sysex_stage(), m.length).set(m);
    ex.web_sysex_out_clear(); ex.web_sysex_push(m.length);
    // the emulator runs until its answer is out (a CLAIM's erases take the main loop a while of the FM-1's time)
    for (let ms = 0; ms < 8000 && !(ex.web_sysex_out_len() && new Uint8Array(ex.memory.buffer, ex.web_sysex_out(), ex.web_sysex_out_len()).includes(0xF7)); ms += 10) run(10);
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
  // renamed: the header's name and the NAME record's, as the FM-1 pads it; LIST shows it, the stream's CRC new
  const rn = X.renamed(back, "my song 2!");
  want(X.check(rn).ok && X.check(rn).name === "MY SONG 2--" && X.check(rn).crc !== X.check(back).crc, "renamed: " + JSON.stringify(X.check(rn)));
  want(Buffer.from(rn.subarray(256, 256 + 16)).toString("latin1").startsWith("\x01\x01\x0c\x00MY SONG 2--\x00"), "renamed: its NAME record");
  await s.write(4, rn);
  want((await s.list()).slots[4].name === "MY SONG 2--" && X.showName("MY SONG 2--") === "MY SONG 2", "renamed in slot 4: " + (await s.list()).slots[4].name);
  let threwN = null;
  try { X.renamed(back, "!!!"); } catch (e) { threwN = e; }
  want(threwN, "an empty name refused");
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
  // the sample bank: claimed (a new FM-1 has nothing in the region), written, read back, erased
  let b = (await s.list()).bank;
  want(!b.claimed && b.room === X.BANK_BYTES, "a new FM-1's bank: unclaimed");
  await s.claim();
  b = (await s.list()).bank;
  want(b.claimed && b.usable && b.count === 0, "after claim(): " + JSON.stringify(b));
  const bf = new Uint8Array(X.BANK_DATA + 2 * 68 * 10).fill(0xFF, 0, X.BANK_DATA);
  for (let i = X.BANK_DATA; i < bf.length; i++) bf[i] = (i * 13) & 255;
  const bv = new DataView(bf.buffer);
  bf.set([0x46, 0x4D, 0x38, 0x53, 1, 2, 0, 0]);                 // "FM8S", version 1, 2 entries
  bv.setUint32(8, bf.length, true); bv.setUint32(12, X.crc32(bf, X.BANK_DATA), true);
  bf.fill(0, 16, 528);
  for (let i = 0; i < 2; i++) {                                  // (entries of 32: name 10, slices, flags, off, len, frames ...)
    const o = 16 + i * 32;
    bf.set([...Buffer.from("TONE" + i)], o);
    bv.setUint32(o + 12, X.BANK_DATA + i * 680, true); bv.setUint32(o + 16, 680, true); bv.setUint32(o + 20, 1280, true);
    bv.setUint16(o + 28, 22050, true);
  }
  bv.setUint32(528, X.crc32(bf, 0, 528), true);
  want(X.checkBank(bf).ok, "the test's bank: " + X.checkBank(bf).why);
  await s.writeBank(bf);
  b = (await s.list()).bank;
  want(b.usable && b.count === 2 && b.bytes === bf.length, "after writeBank: " + JSON.stringify(b));
  const bb = await s.readBank();
  want(Buffer.compare(Buffer.from(bb), Buffer.from(bf)) === 0, "readBank: not the bank written");
  // a bank as the SAMPLES page builds it (bank.js): slot 1 a tone, slot 2 empty, slot 3 in four slices
  const saw = (n) => Int16Array.from({ length: n }, (_, i) => ((i * 37) % 2000) * 16 - 16000);
  const sl = new Array(16).fill(null);
  sl[0] = { name: "tone", rate: 22050, frames: 3000, adpcm: BK.encode(saw(3000)), slices: [] };
  sl[2] = { name: "loop", rate: 44100, frames: 6000, adpcm: BK.encode(saw(6000)), slices: [0, 1500, 3000, 4500] };
  const pf = BK.build(sl);
  await s.writeBank(pf);
  b = (await s.list()).bank;
  want(b.usable && b.count === 3 && b.bytes === pf.length, "a page-built bank with an empty slot: " + JSON.stringify(b));
  const pb = await s.readBank();
  want(Buffer.compare(Buffer.from(pb), Buffer.from(pf)) === 0, "readBank of the page's bank: not the bank written");
  const pp = BK.parse(pb);
  want(pp.slots[0].name === "TONE" && !pp.slots[1] && pp.slots[2].slices.length === 4, "the page's bank parsed back");
  // only what changed: the CHUNKs counted
  const wrote = async (f) => { const c0 = count[0x55] || 0, n = await s.writeBank(f); const got = await s.readBank(); want(Buffer.compare(Buffer.from(got), Buffer.from(f)) === 0, "a partial write: not the bank read back"); return [(count[0x55] || 0) - c0, n]; };
  const one = { name: "new", rate: 22050, frames: 9000, adpcm: BK.encode(saw(9000).map((v) => v >> 1)), slices: [] };
  let r = await wrote(pf);
  want(r[0] === 0 && r[1] === 0, "the same bank again: " + r);
  sl[0] = { ...sl[0], name: "renamed" };
  const f1 = BK.build(sl, pf); r = await wrote(f1);
  want(r[0] === 0 && !X.sameBank((await s.list()).bank, pf) && X.sameBank((await s.list()).bank, f1), "a rename: chunks " + r);
  sl[9] = one; const f2 = BK.build(sl, f1); r = await wrote(f2);
  want(r[0] > 0 && r[0] <= 16 * (Math.ceil(one.adpcm.length / 4096) + 1) && r[1] > 0, "a sample added: chunks " + r);
  const gone = sl[0]; sl[0] = null; const f3 = BK.build(sl, f2); r = await wrote(f3);
  want(r[0] === 0 && f3.length === f2.length && X.checkBank(f3).crc === X.checkBank(f2).crc, "a sample taken out: chunks " + r);
  // ... which the data's CRC does not show: a restore of the bank before it still writes it
  want(X.restorePlan(await s.list(), { projects: [], bank: f2 }).some((a) => a.what === "bank"), "a restore after a sample was taken out: 'same'");
  want(X.restorePlan(await s.list(), { projects: [], bank: f3 }).every((a) => a.what === "same"), "a restore of the bank there: not 'same'");
  sl[0] = gone; await s.eraseBank(); r = await wrote(f2);
  want(r[0] === 0, "the index erased, the sounds still there: chunks " + r);
  old = true; sl[9] = { ...one, name: "again" }; const f4 = BK.build(sl, f2); r = await wrote(f4);
  want(r[0] === Math.ceil((f4.length - X.BANK_DATA) / 256), "a firmware without SUMS: chunks " + r + " of the whole");
  old = false;
  await s.eraseBank();
  b = (await s.list()).bank;
  want(b.claimed && b.count === 0, "after eraseBank: " + JSON.stringify(b));

  // the instruments' library (slot 81): groups 0 and 3 made here as the firmware keeps them (save.c's ihdr_t: "FM8I",
  // format 12, group, revision, 0, seq, the CRC of the 15 pages after it, layout, its own CRC over the 20 before it)
  let lb = (await s.list()).library;
  want(lb && lb.entries === 0 && lb.bytes === X.LIB_BYTES, "a new FM-1's library: " + JSON.stringify(lb));
  const lib = new Uint8Array(X.LIB_BYTES).fill(0xFF);
  for (const [g, used] of [[0, [0, 4]], [3, [14]]]) {
    const at = g * 4096;
    for (const j of used) { lib[at + 256 * (j + 1)] = 1; for (let i = 1; i < 40; i++) lib[at + 256 * (j + 1) + i] = (g * 31 + j * 7 + i) & 255; }
    const lv = new DataView(lib.buffer, at);
    lib.set([0x46, 0x4D, 0x38, 0x49, 12, g, 4, 0], at);
    lv.setUint32(8, 1, true); lv.setUint32(12, X.crc32(lib, at + 256, at + 4096), true); lv.setUint32(16, 0, true);
    lv.setUint32(20, X.crc32(lib, at, at + 20), true);
  }
  await s.writeLib(lib);
  lb = (await s.list()).library;
  want(lb.entries === 3 && lb.crc === X.libCrc(lib), "after writeLib: " + JSON.stringify(lb));
  const lr = await s.readLib();
  want(X.libCrc(lr) === X.libCrc(lib) && lr[4] === 12 && lr[3 * 4096 + 5] === 3, "readLib: not the library written");
  // the custom theme (slot 82): read as a file the page's own check accepts, one color changed and written back (the
  // file made as the page would), read again; a damaged file refused before anything is sent
  {
    const tl = (await s.list()).theme;
    want(tl && tl.bytes === 60, "a new FM-1's theme in LIST: " + JSON.stringify(tl));
    const tf = await s.readTheme();
    const tc = X.checkTheme(tf);
    want(tc.ok && tc.colors.length === 16 && tc.colors[1].join() === "76,92,208", "readTheme: " + (tc.why || JSON.stringify(tc.colors[1])));   // (DEFAULT's role 1, 4C5CD0)
    const mine = tf.slice();
    mine.set([0x12, 0x34, 0x56], 8 + 5 * 3);
    new DataView(mine.buffer).setUint32(56, X.crc32(mine, 0, 56), true);
    await s.writeTheme(mine);
    const back = await s.readTheme();
    want(X.checkTheme(back).ok && back[8 + 5 * 3] === 0x12 && back[8 + 5 * 3 + 2] === 0x56, "readTheme after writeTheme: not what was written");
    want((await s.list()).theme.crc === new DataView(mine.buffer).getUint32(56, true), "LIST's theme CRC after the write");
    const dam = mine.slice(); dam[10] ^= 1;
    let tthrew = null; const sent0 = sent;
    try { await s.writeTheme(dam); } catch (e) { tthrew = e; }
    want(tthrew && tthrew.code === "badfile" && sent === sent0, "a damaged theme file: " + (tthrew && tthrew.code) + ", sent " + (sent - sent0));
    want(!X.checkTheme(tf.slice(0, 59)).ok && !X.checkTheme(new Uint8Array(60)).ok, "checkTheme takes a short or empty file");
  }
  // a backup: slots 0 and 2, the bank, the library; then the FM-1 changed (slot 0 erased, 2 another project, 5 a
  // new one, the bank and library erased) and the backup restored: as it was, slot 5 emptied
  await s.write(0, file); await s.write(2, back); await s.writeBank(pf);
  for (const e of (await s.list()).slots) if (!e.old && e.state !== "empty" && e.slot !== 0 && e.slot !== 2) await s.erase(e.slot);
  const before = await s.list();
  const bak = await X.backup(s, null, { from: "TEST" });
  const ub = X.unpackBackup(bak);
  want(ub.ok && ub.projects.length === 2 && ub.bank && ub.library && ub.info.from === "TEST", "the backup unpacked: " + (ub.why || ub.projects.length));
  const dmg = bak.slice(); dmg[dmg.length - 9] ^= 4;
  want(!X.unpackBackup(dmg).ok, "a damaged backup taken");
  // (another project: the golden stream with its NAME's record changed, the CRCs made again)
  const other = file.slice(), oi = Buffer.from(other).indexOf(Buffer.from("GOLDEN"), 256);
  other.set([...Buffer.from("OTHERS")], oi > 0 ? oi : 300);
  new DataView(other.buffer).setUint32(16, X.crc32(other, 256), true);
  new DataView(other.buffer).setUint32(36, X.crc32(other, 0, 36), true);
  want(X.check(other).ok && X.check(other).crc !== X.check(file).crc, "the other project: " + X.check(other).why);
  await s.erase(0); await s.write(2, other); await s.write(5, file); await s.eraseBank(); await s.eraseLib();
  { const t = await s.readTheme(); t.set([1, 2, 3], 8); new DataView(t.buffer).setUint32(56, X.crc32(t, 0, 56), true); await s.writeTheme(t); }
  const plan = X.restorePlan(await s.list(), ub, { emptyOthers: true });
  const has = (w, slot) => plan.some((a) => a.what === w && (slot === undefined || a.slot === slot));
  want(has("write", 0) && has("write", 2) && has("erase", 5) && has("bank") && has("library") && has("theme") && !has("claim"),
       "the restore's plan: " + JSON.stringify(plan.map((a) => a.what + (a.slot !== undefined ? a.slot : ""))));
  await X.restore(s, ub, { emptyOthers: true });
  const after = await s.list();
  want([0, 1, 2, 3, 4, 5, 6, 7].every((i) => after.slots[i].state === before.slots[i].state && after.slots[i].crc === before.slots[i].crc),
       "after the restore: the slots are not as backed up");
  want(after.bank.crc === before.bank.crc && after.bank.bytes === before.bank.bytes, "after the restore: the bank");
  want(after.library.crc === before.library.crc && after.library.entries === 3, "after the restore: the library");
  want(ub.theme && X.checkTheme(ub.theme).ok && after.theme.crc === before.theme.crc, "after the restore: the custom theme");
  const again = X.restorePlan(after, ub, { emptyOthers: true });
  want(again.every((a) => a.what === "same"), "a second restore would write again: " + JSON.stringify(again.map((a) => a.what)));
  // while playing: refused before anything is written
  let threw2 = null;
  const fake = { list: async () => Object.assign(await s.list(), { playing: true }) };
  try { await X.restore(fake, ub, {}); } catch (e) { threw2 = e; }
  want(threw2 && threw2.code === "busy", "restore while playing: " + (threw2 && threw2.code));
  // onto a new FM-1 (its flash erased): the bank's room claimed through claim(), asked once; refused, no bank
  ex.web_flash_reset(); ex.web_init(); run(2000);
  let asked = 0;
  const p2 = X.restorePlan(await s.list(), ub, { emptyOthers: true });
  want(p2.some((a) => a.what === "claim") && p2.some((a) => a.what === "bank"), "a new FM-1's plan claims first");
  const p3 = await X.restore(s, ub, { claim: async () => { asked++; return false; } });
  const nb = await s.list();
  want(p3.some((a) => a.what === "skip" && a.name === "the sample bank") && !nb.bank.claimed && nb.slots[2].crc === before.slots[2].crc,
       "a refused claim: the bank skipped, the rest restored");
  await X.restore(s, ub, { claim: async (l) => { asked++; await s.claim(l.slots.filter((e) => e.old && e.inRegion && e.state !== "empty").map((e) => e.slot)); return true; } });
  const fresh = await s.list();
  want(asked === 2 && fresh.bank.crc === before.bank.crc && fresh.library.crc === before.library.crc && fresh.slots[2].crc === before.slots[2].crc,
       "restored onto a new FM-1: " + JSON.stringify({ asked, bank: fresh.bank.crc === before.bank.crc, lib: fresh.library.crc === before.library.crc }));
  // a clean install's erase: everything there gone, the theme factory, a new song open, and still so after a power-on
  {
    const factory = await (async () => { ex.web_flash_reset(); ex.web_init(); run(2000); return (await s.list()).theme.crc; })();
    await X.restore(s, ub, { claim: async () => { await s.claim(); return true; } });
    const full = await s.list();
    want(full.bank.count && full.library.entries && full.theme.crc !== factory && full.slots[0].state === "ok", "before the wipe: something of each");
    const clean = (l) => l.slots.every((e) => e.state === "empty") && !l.bank.claimed && !l.library.entries && l.theme.crc === factory && l.current === -1 && !l.unsaved;
    await s.wipe();
    want(clean(await s.list()), "after wipe(): " + JSON.stringify(await s.list()));
    ex.web_init(); run(2000);
    want(clean(await s.list()), "after wipe() and a power-on");
    await X.restore(s, ub, { claim: async () => { await s.claim(); return true; } });
    want((await s.list()).bank.crc === before.bank.crc, "a backup restored onto the wiped FM-1");
  }
} catch (e) {
  want(false, "threw: " + e.message);
}
s.close();
console.log(`xfer (page side, emulator): ${checks} checks, ${fails ? "FAILED" : "all passed"}`);
process.exit(fails ? 1 : 0);
