// SPDX-License-Identifier: GPL-3.0-only
// The one page's SAMPLES tab in headless Chrome, by mouse (optional: needs Chrome; its path in CHROME when not macOS's):
// slices found, picked, deleted, added and moved, slice 00 too; the trim's handles; the emulator written to, then a new
// name and a new sound alone. A profile of its own and screenshots in OUTDIR.
//   node fw/tests/samples_editor_chrome.mjs OUTDIR $PWD/build/fw/f8tracker.html
import { spawn } from "child_process"; import fs from "fs";
const out = process.argv[2], page = process.argv[3];
fs.mkdirSync(out, { recursive: true });
const profile = fs.mkdtempSync(out + "/profile-");   // (new each time: the page keeps its work between visits)
const ch = spawn(process.env.CHROME || "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome", ["--headless=new", "--remote-debugging-port=9377", `--user-data-dir=${profile}`, "--autoplay-policy=no-user-gesture-required", "--window-size=1400,1100", "--no-first-run", "about:blank"], { stdio: "ignore" });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms)); let ws, id = 0, fails = 0; const pend = {}, errs = [];
const kill = setTimeout(() => { console.log("TIMEOUT"); ch.kill(); process.exit(1); }, 100000);
const cdp = (method, params = {}) => new Promise((res) => { pend[++id] = res; ws.send(JSON.stringify({ id, method, params })); });
const ev = async (x) => { const r = await cdp("Runtime.evaluate", { expression: `(async()=>{const F=document.querySelector("iframe#p-samples"),W=F.contentWindow,D=W.document;${x}})()`, awaitPromise: true, returnByValue: true }); if (r.exceptionDetails) throw new Error(JSON.stringify(r.exceptionDetails).slice(0, 500)); return r.result.value; };
const until = async (x, ms = 20000) => { for (const t = Date.now(); Date.now() - t < ms; await sleep(100)) if (await ev(x)) return true; return false; };
const shot = async (n) => fs.writeFileSync(`${out}/${n}.png`, Buffer.from((await cdp("Page.captureScreenshot", { format: "png" })).data, "base64"));
const want = (c, w) => { if (!c) fails++; console.log((c ? "ok   " : "FAIL ") + w); };
const st = () => ev(`return D.getElementById("status").textContent;`);
const sl = () => ev(`const s=W.F8_samples.slots[W.__i||0];return {n:s.slices.length,first:s.slices[0],frames:s.frames,v:W.F8_samples.view,del:D.getElementById("ed-del").textContent,off:D.getElementById("ed-del").disabled};`);
const box = () => ev(`const f=F.getBoundingClientRect(),c=D.getElementById("cv").getBoundingClientRect();return {x:f.x+c.x,y:f.y+c.y,w:c.width,h:c.height};`);
const M = (type, x, y, o = {}) => cdp("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons: type === "mouseReleased" ? 0 : 1, clickCount: 1, ...o });
const click = async (fx, y, o) => { const b = await box(); await M("mousePressed", b.x + fx * b.w, b.y + y, o); await M("mouseReleased", b.x + fx * b.w, b.y + y, o); await sleep(120); };
const drag = async (a, c, y) => { const b = await box(); await M("mousePressed", b.x + a * b.w, b.y + y); for (let k = 1; k <= 8; k++) await M("mouseMoved", b.x + (a + (c - a) * k / 8) * b.w, b.y + y); await M("mouseReleased", b.x + c * b.w, b.y + y); await sleep(120); };
const btn = (i) => ev(`D.getElementById("${i}").click();`);
try {
  let t; for (let k = 0; k < 60 && !t; k++) { await sleep(200); try { t = (await (await fetch("http://127.0.0.1:9377/json")).json()).find((x) => x.type === "page"); } catch {} }
  ws = new WebSocket(t.webSocketDebuggerUrl); await new Promise((r) => { ws.onopen = r; });
  ws.onmessage = (m) => { const d = JSON.parse(m.data); if (d.id) { pend[d.id](d.result || {}); delete pend[d.id]; } else if (d.method === "Runtime.exceptionThrown") errs.push(JSON.stringify(d.params.exceptionDetails).slice(0, 400)); };
  await cdp("Runtime.enable"); await cdp("Page.enable"); await cdp("Page.navigate", { url: "file://" + page + "#samples" }); await sleep(1200);
  want(await until(`return !!(W.F8_samples && D.getElementById("slots").children.length===16);`), "the page");
  // 2 s: a quiet noise for 0.3 s, then four hits
  await ev(`const r=22050,n=44100,b=new ArrayBuffer(44+n*2),v=new DataView(b),s=(o,t)=>[...t].forEach((c,i)=>v.setUint8(o+i,c.charCodeAt(0)));s(0,"RIFF");v.setUint32(4,36+n*2,true);s(8,"WAVEfmt ");v.setUint32(16,16,true);v.setUint16(20,1,true);v.setUint16(22,1,true);v.setUint32(24,r,true);v.setUint32(28,r*2,true);v.setUint16(32,2,true);v.setUint16(34,16,true);s(36,"data");v.setUint32(40,n*2,true);
    for(let i=0;i<n;i++){const t=i/r,k=t<0.3?-1:(t-0.3)%0.42;v.setInt16(44+i*2,30000*(k<0?0.02*Math.sin(i*1.7):Math.exp(-k*14)*Math.sin(2*Math.PI*180*k)),true);}
    const put=(name)=>{const dt=new W.DataTransfer();dt.items.add(new W.File([b],name,{type:"audio/wav"}));const i=D.getElementById("files");i.files=dt.files;i.dispatchEvent(new W.Event("change"));};put("hits.wav");`);
  want(await until(`return !!W.F8_samples.slots[0] && !D.getElementById("write").disabled;`), "a sound in U01"); await shot("1-plain");
  // what the FM-1 would be sent as U01's id: the same through every edit of the sound (an instrument set to it finds it)
  const id = () => ev(`return W.F8_bank.parse(W.F8_samples.build()).slots[0].id;`), id0 = await id();
  const same = async (what) => { const v = await id(); want(id0 > 0 && v === id0, `the id after ${what}: ${v}, was ${id0}`); };
  await btn("ed-auto"); await sleep(300); let q = await sl(); await same("FIND");
  const tick = async (i) => { await ev(`const c=D.getElementById("${i}");c.checked=!c.checked;c.dispatchEvent(new W.Event("change"));`); await sleep(500); };
  const a0 = await ev(`return W.F8_bank.crc32(W.F8_samples.slots[0].adpcm);`);
  await tick("ed-cut"); await same("PER CUT");
  await tick("ed-cut"); await tick("ed-norm"); want(await ev(`return W.F8_bank.crc32(W.F8_samples.slots[0].adpcm);`) !== a0, "Normalize encoded it again"); await same("Normalize"); await tick("ed-norm");
  want(q.n >= 4 && q.first > 5000 && q.first < 7500, "FIND: slice 00 at the first hit, not the noise: " + JSON.stringify(q));
  const n0 = q.n; await click((q.first + 3000) / q.frames, 100); q = await sl();
  want(q.v.cur === 0 && !q.off && q.del === "DELETE SLICE 00", "a click picks slice 00: " + q.del); await shot("2-found");
  await btn("ed-del"); await sleep(200); q = await sl(); want(q.n === n0 - 1 && q.first > 12000, "DELETE SLICE 00: " + await st());
  await cdp("Input.dispatchKeyEvent", { type: "keyDown", key: "Delete", code: "Delete" }); await sleep(200); let q2 = await sl();
  want(q2.n === q.n - 1 && await ev(`return !!W.F8_samples.slots[0];`), "the Delete key takes the picked slice, not the slot: " + q2.n);
  await click(0.05, 100, { modifiers: 8 }); q = await sl(); want(q.n === q2.n + 1 && Math.abs(q.first - 2205) < 200, "shift-click adds one before 00: " + JSON.stringify(q));
  await drag(0.05 + 0.005, 0.12, 6); q = await sl(); want(q.first > 4500 && q.first < 5700, "slice 00's flag dragged: " + q.first);
  await btn("ed-noslice"); await sleep(200); await btn("ed-trim"); await sleep(60); await shot("3-flash");
  q = await sl(); want(q.frames === 44100 && /Nothing to trim/.test(await st()), "TRIM with the handles at the ends: " + await st());
  await drag(0.002, 0.15, 190); q = await sl(); want(q.v.sel && Math.abs(q.v.sel[0] - 6615) < 400 && q.v.sel[1] === 44100, "the START handle dragged: " + JSON.stringify(q.v.sel));
  await drag(0.997, 0.5, 190); q = await sl(); want(q.v.sel && Math.abs(q.v.sel[1] - 22050) < 400, "the STOP handle dragged: " + JSON.stringify(q.v.sel)); await sleep(500); await shot("4-window");
  await drag(0.6, 0.9, 100); q = await sl(); want(q.v.sel && Math.abs(q.v.sel[0] - 26460) < 300 && Math.abs(q.v.sel[1] - 39690) < 300, "a drag across the wave: " + JSON.stringify(q.v.sel));
  await drag(0.3, 0.31, 100); await sleep(500); await shot("5-narrow");
  await drag(0.15, 0.5, 100); await btn("ed-trim"); await sleep(700); q = await sl(); want(Math.abs(q.frames - 15435) < 600 && !q.v.sel, "TRIM: " + await st()); await same("TRIM");
  await btn("ed-untrim"); await sleep(500); q = await sl(); want(q.frames === 44100, "UNDO TRIM: " + q.frames);
  // the emulator: written, renamed, written again
  await ev(`document.getElementById("t-emulator").click();`); await sleep(1500); await M("mousePressed", 700, 500); await M("mouseReleased", 700, 500);
  want(await until(`const f=document.querySelector("iframe#p-emulator");return !!(f&&f.contentWindow.emu&&f.contentWindow.emu.on);`, 15000), "the emulator on"); await sleep(3500);
  await ev(`document.getElementById("t-samples").click();D.getElementById("to-emu").click();`);
  const write = async () => { await btn("write"); const ok = await until(`return !D.getElementById("write").disabled && /^Written|not|No |playing/.test(D.getElementById("status").textContent);`, 30000); return (ok ? "" : "(late) ") + await st(); };
  let m = await write(); want(/^Written: 1 sample/.test(m) && !/there/.test(m), m);
  await ev(`const i=D.getElementById("ed-name");i.value="KICKS";i.dispatchEvent(new W.Event("input"));`); m = await write(); want(/^Written.*there already/.test(m), m);
  await ev(`const s=W.F8_samples.slots;s[1]={...s[0],name:"TWO",adpcm:s[0].adpcm.map((v,i)=>i%68<4?v:v^1)};delete s[1].id;W.F8_samples.slots=s;`); m = await write(); want(/^Written: 2 .*sent, the rest was there/.test(m), m);
  await sleep(700); await cdp("Page.reload"); await sleep(1500);
  want(await until(`return !!(W.F8_samples && W.F8_samples.slots[1]);`), "the work still there after a reload"); await shot("6-reloaded");
} catch (e) { want(false, "threw " + e.message); }
want(!errs.length, "no errors on the page " + errs.join("\n")); clearTimeout(kill); ch.kill(); process.exit(fails ? 1 : 0);
