// SPDX-License-Identifier: GPL-3.0-only
// The emulator's firmware (build/fw/web/f8tracker.wasm) driven headless, as a user does: SETTINGS, CPU TEST: RUN ALL,
// SEL (8 s stopped, then HARMONICS X8 plays): sound must come out; and the transfer answers a LIST.   node fw/tests/emu_test.mjs build/fw/web/f8tracker.wasm OUTDIR
import fs from "fs";
const [wasmPath, outDir] = process.argv.slice(2);
const t0 = process.hrtime.bigint();
const { instance } = await WebAssembly.instantiate(fs.readFileSync(wasmPath),
  { env: { web_clock_us: () => Number(process.hrtime.bigint() - t0) / 1000 } });
const ex = instance.exports;
ex.web_flash_reset(); ex.web_master(512); ex.web_init();
const B = { SEL: 3, GLO: 7, PLAY: 12 }, K = { SELECT: 0, K1: 2 };
let peak = 0;
function run(ms) {               // render ms of audio, keeping the loudest sample
  let frames = Math.round(ms * 44.1);
  while (frames > 0) {
    const n = Math.min(1024, frames); ex.web_render(n);
    const o = new Int32Array(ex.memory.buffer, ex.web_out(), n * 2);
    for (const v of o) peak = Math.max(peak, Math.abs(v));
    frames -= n;
  }
}
const tap = (b) => { ex.web_button(b, 1); run(60); ex.web_button(b, 0); run(200); };
const turn = (k, s) => { ex.web_knob(k, s); run(60); };
function shot(name) {
  const fb = new Uint16Array(ex.memory.buffer, ex.web_fb(), 240 * 240);
  const px = Buffer.alloc(240 * 240 * 3);
  fb.forEach((p, i) => { px[3*i] = (p >> 11) << 3; px[3*i+1] = ((p >> 5) & 63) << 2; px[3*i+2] = (p & 31) << 3; });
  fs.writeFileSync(`${outDir}/${name}.ppm`, Buffer.concat([Buffer.from("P6\n240 240\n255\n"), px]));
}
run(4000);                       // (the splash: 1.5 s, SPLASH_MS; a press during it only closes it)
// the transfer (fw/core/store/xfer.h) through the page's path: a LIST staged and pushed, answered with LISTED
function sysex(msg) {
  new Uint8Array(ex.memory.buffer, ex.web_sysex_stage(), msg.length).set(msg);
  ex.web_sysex_push(msg.length); ex.web_sysex_out_clear(); run(50);
  return Array.from(new Uint8Array(ex.memory.buffer, ex.web_sysex_out(), ex.web_sysex_out_len()));
}
const listed = sysex([0xF0, 0x7D, 0x50, 0x54, 0x50, 0xF7]);
const xferOk = listed.length > 6 && listed[4] === 0x51 && listed[listed.length - 1] === 0xF7;
console.log(`emulator: transfer LIST -> ${xferOk ? "LISTED, " + listed.length + " bytes" : "no answer"}`);
tap(B.GLO); tap(B.GLO); turn(K.SELECT, -20); turn(K.SELECT, 10);   // (SETTINGS, its last field)
 turn(K.K1, 1); shot("emu-1-picked");
tap(B.SEL); shot("emu-2-loaded"); run(8600);   // (RUN ALL: STOPPED first)
peak = 0; run(3000); shot("emu-3-playing");
const fault = new TextDecoder().decode(new Uint8Array(ex.memory.buffer, ex.web_fault(), 64)).replace(/\0.*$/s, "");
console.log(`emulator: CPU test peak ${peak} (24-bit scale)${fault ? ", FAULT " + fault : ""}`);
process.exit(peak > 1 << 18 && !fault && xferOk ? 0 : 1);   // (about -30 dBFS at least)
