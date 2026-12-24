// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 F8 Tracker contributors
// The README's screens: a small song written through the controls in the emulator's wasm, each screen a PPM in OUT.
//   node tools/readme_screens.mjs build/fw/web/f8tracker.wasm OUT      (then tools/readme_images.py)
import fs from "fs";
const [wasm, out] = process.argv.slice(2), t0 = process.hrtime.bigint();
const { instance } = await WebAssembly.instantiate(fs.readFileSync(wasm), { env: { web_clock_us: () => Number(process.hrtime.bigint() - t0) / 1000 } });
const ex = instance.exports; ex.web_flash_reset(); ex.web_master(512); ex.web_init();
const run = (ms) => { let f = Math.round(ms * 44.1); while (f > 0) { const n = Math.min(1024, f); ex.web_render(n); f -= n; } };
const B = { OCTM: 0, OCTP: 1, FX: 2, SEL: 3, ENV: 4, LFO: 5, EDIT: 6, GLO: 7, HOME: 8, SAVE: 9, ARP: 10, SEQ: 11, PLAY: 12, REC: 13 }, K = { SEL: 0, ALG: 1, K1: 2, K2: 3, K3: 4, K4: 5, TRK: 6 };
const tap = (b) => { ex.web_button(b, 1); run(60); ex.web_button(b, 0); run(120); }, turn = (k, n) => { ex.web_knob(k, n); run(50); };
const key = (n) => { ex.web_plain(n, 1); ex.web_note(n, 1); run(50); ex.web_note(n, 0); run(50); ex.web_plain(n, 0); run(20); };
const shot = (name) => { const fb = new Uint16Array(ex.memory.buffer, ex.web_fb(), 57600), px = Buffer.alloc(172800); fb.forEach((p, i) => { px[3*i] = (p >> 11) * 255 / 31; px[3*i+1] = (p >> 5 & 63) * 255 / 63; px[3*i+2] = (p & 31) * 255 / 31; }); fs.writeFileSync(`${out}/${name}.ppm`, Buffer.concat([Buffer.from("P6\n240 240\n255\n"), px])); };
run(1100); shot("splash"); run(3500);
// (a new FM-1 opens the demo song: PROJECT's NEW first)
tap(B.GLO); turn(K.SEL, -40); turn(K.SEL, 11); shot("new"); tap(B.SEL); run(300);
// a track: the turns of K1 on TYPE, then its sixteen steps (-1: a rest)
const T = [[5, [0,-1,-1,-1,7,-1,-1,-1,0,-1,0,-1,7,-1,-1,5]], [1, [0,-1,-1,0,-1,-1,7,-1,3,-1,-1,3,-1,5,-1,-1]], [2, [12,-1,15,-1,19,-1,15,-1,12,-1,14,-1,17,-1,14,-1]], [8, [7,-1,-1,-1,-1,-1,-1,-1,10,-1,-1,-1,-1,-1,-1,-1]], [4, [0,-1,0,12,-1,0,-1,10,-1,0,-1,7,-1,0,5,-1]]];
for (let t = 0; t < T.length; t++) {
  tap(B.SEQ); turn(K.SEL, -300); turn(K.ALG, -20); if (t) turn(K.ALG, t);
  tap(B.EDIT); turn(K.SEL, -40); turn(K.ALG, -10);
  if (t) { turn(K.ALG, 2); tap(B.SEL); run(20); tap(B.SEL); turn(K.ALG, -10); turn(K.SEL, -40); }
  tap(B.ENV); turn(K.SEL, -30); turn(K.SEL, 1); turn(K.K1, -10); turn(K.K1, T[t][0]); shot("i" + t);
  tap(B.EDIT); turn(K.SEL, -40); turn(K.ALG, -10);
  for (const n of T[t][1]) n < 0 ? turn(K.SEL, 1) : key(n);
  shot("p" + t);
}
tap(B.SEQ); turn(K.SEL, -300); turn(K.ALG, -20); shot("song0");
tap(B.PLAY); run(2600); shot("song");
turn(K.ALG, 1); tap(B.EDIT); run(700); shot("phrase");
tap(B.ENV); run(500); shot("inst"); tap(B.LFO); run(300); shot("mods"); tap(B.SEQ);
ex.web_pad(5, 1); run(60); ex.web_pad(1, 1); run(60); ex.web_pad(1, 0); run(60); ex.web_pad(5, 0); run(900); shot("mixer");
