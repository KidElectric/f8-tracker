// SPDX-License-Identifier: GPL-3.0-only
// The one page's SAMPLES tab in headless Chrome (optional: needs google-chrome and node's ws): two sounds made and
// encoded, auto slices, the emulator switched on, the room claimed, the bank written and loaded back byte for byte;
// screenshots into OUTDIR.   NODE_PATH=$(npm root -g) node fw/tests/samples_chrome.cjs $PWD/build/fw/f8tracker.html OUTDIR
// headless Chrome over the DevTools protocol: the one page's SAMPLES tab driven, the emulator written to
const { spawn } = require("child_process");
const WebSocket = require("ws");
const fs = require("fs");
const [page, out] = process.argv.slice(2);
const chrome = spawn("google-chrome", ["--headless=new", "--remote-debugging-port=9333", `--user-data-dir=${out}/chrome`,
  "--autoplay-policy=no-user-gesture-required", "--window-size=1400,1000", "--no-first-run", "about:blank"], { stdio: "ignore" });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let ws, id = 0; const pend = {};
const cdp = (method, params = {}) => new Promise((res, rej) => { const i = ++id; pend[i] = { res, rej }; ws.send(JSON.stringify({ id: i, method, params })); });
async function ev(expr) {
  const r = await cdp("Runtime.evaluate", { expression: `(async () => { ${expr} })()`, awaitPromise: true, returnByValue: true });
  if (r.exceptionDetails) throw new Error(JSON.stringify(r.exceptionDetails).slice(0, 600));
  return r.result.value;
}
async function shot(name) { const r = await cdp("Page.captureScreenshot", { format: "png" }); fs.writeFileSync(`${out}/${name}.png`, Buffer.from(r.data, "base64")); }
const SF = `const W = document.querySelector("iframe#p-samples").contentWindow, D = W.document;`;
async function until(expr, ms = 20000) { const t = Date.now(); while (Date.now() - t < ms) { if (await ev(expr)) return true; await sleep(200); } return false; }
(async () => {
  let tgt;
  for (let k = 0; k < 50 && !tgt; k++) { await sleep(200); try { const l = await (await fetch("http://127.0.0.1:9333/json")).json(); tgt = l.find((t) => t.type === "page"); } catch (_) {} }
  ws = new WebSocket(tgt.webSocketDebuggerUrl);
  await new Promise((r) => ws.on("open", r));
  const logs = [];
  ws.on("message", (m) => { const d = JSON.parse(m); if (d.id && pend[d.id]) { pend[d.id].res(d.result || d); delete pend[d.id]; }
    if (d.method === "Runtime.consoleAPICalled") logs.push(d.params.args.map((a) => a.value).join(" "));
    if (d.method === "Runtime.exceptionThrown") logs.push("EXC " + JSON.stringify(d.params.exceptionDetails).slice(0, 400)); });
  await cdp("Runtime.enable"); await cdp("Page.enable");
  await cdp("Page.navigate", { url: "file://" + page + "#samples" });
  await sleep(1500);
  const res = {};
  res.loaded = await until(SF + "return !!(W.F8_samples && D.getElementById('slots').children.length === 16);");
  // a WAV made here: 1.5 s stereo 44.1 kHz, four hits; another: 0.8 s of a falling tone
  const mkwav = `function wav(sec, f) { const r = 44100, n = Math.round(sec * r), b = new ArrayBuffer(44 + n * 4), v = new DataView(b);
      const s = (o, t) => [...t].forEach((c, i) => v.setUint8(o + i, c.charCodeAt(0)));
      s(0, "RIFF"); v.setUint32(4, 36 + n * 4, true); s(8, "WAVE"); s(12, "fmt "); v.setUint32(16, 16, true); v.setUint16(20, 1, true);
      v.setUint16(22, 2, true); v.setUint32(24, r, true); v.setUint32(28, r * 4, true); v.setUint16(32, 4, true); v.setUint16(34, 16, true);
      s(36, "data"); v.setUint32(40, n * 4, true);
      for (let i = 0; i < n; i++) { const x = Math.max(-1, Math.min(1, f(i / r))); v.setInt16(44 + i * 4, x * 30000, true); v.setInt16(46 + i * 4, x * 20000, true); }
      return b; }
    function put(name, b) { const dt = new W.DataTransfer(); dt.items.add(new W.File([b], name, { type: "audio/wav" })); const inp = D.getElementById("files"); inp.files = dt.files; inp.dispatchEvent(new W.Event("change")); }`;
  await ev(SF + mkwav + `put("drum loop.wav", wav(1.5, (t) => { const k = t % 0.375; return Math.exp(-k * 30) * Math.sin(2 * Math.PI * (60 + 200 * Math.exp(-k * 40)) * k) + (Math.random() - .5) * .05 * Math.exp(-k * 10); }));`);
  res.slot1 = await until(SF + "return !!W.F8_samples.slots[0];");
  await ev(SF + "W.F8_samples.select(2);");
  await ev(SF + mkwav + `put("zap.wav", wav(0.8, (t) => 0.8 * Math.sin(2 * Math.PI * 900 * t * (1 - t)) * (1 - t / 0.8)));`);
  res.slot3 = await until(SF + "return !!W.F8_samples.slots[2];");
  await ev(SF + "W.F8_samples.select(0); D.getElementById('ed-auto').click();");
  await sleep(300);
  res.after = await ev(SF + "return W.F8_samples.slots.map((s) => s && { name: s.name, rate: s.rate, frames: s.frames, slices: s.slices.length });");
  res.status1 = await ev(SF + "return D.getElementById('status').textContent;");
  await shot("samples-1");
  // the emulator: its tab opened, a click inside to switch it on
  await ev(`document.getElementById("t-emulator").click();`);
  await sleep(2500);
  await cdp("Input.dispatchMouseEvent", { type: "mousePressed", x: 700, y: 500, button: "left", clickCount: 1 });
  await cdp("Input.dispatchMouseEvent", { type: "mouseReleased", x: 700, y: 500, button: "left", clickCount: 1 });
  res.emuOn = await until(`const f = document.querySelector("iframe#p-emulator"); return !!(f && f.contentWindow.emu && f.contentWindow.emu.on);`, 15000);
  await sleep(4000);                    // (its start: the splash)
  await shot("emulator-on");
  await ev(`document.getElementById("t-samples").click();`);
  await sleep(500);
  await ev(SF + "D.getElementById('to-emu').click(); D.getElementById('write').click();");
  res.claimAsked = await until(SF + "return !D.getElementById('ask').hidden;", 15000);
  res.claimText = await ev(SF + "return D.getElementById('ask-box').textContent.replace(/\\s+/g, ' ').slice(0, 300);");
  await shot("samples-claim");
  await ev(SF + "[...D.querySelectorAll('#ask-box .btns button')].find((b) => /MAKE THE ROOM/.test(b.textContent)).click();");
  res.written = await until(SF + "return /^Written|failed|did not|refused|not/.test(D.getElementById('status').textContent) && !/Writing|Making/.test(D.getElementById('status').textContent);", 60000);
  res.status2 = await ev(SF + "return D.getElementById('status').textContent + ' | ' + D.getElementById('link').textContent;");
  await shot("samples-written");
  // read back into a cleared page: the same bank
  res.before = await ev(SF + "const f = W.F8_samples.build(); return Array.from(f.slice(0, 64)).join(',') + ':' + f.length;");
  await ev(SF + "W.F8_samples.slots = new Array(16).fill(null); D.getElementById('load').click();");
  res.loadedBack = await until(SF + "return /^Loaded/.test(D.getElementById('status').textContent);", 30000);
  res.after2 = await ev(SF + "const f = W.F8_samples.build(); return Array.from(f.slice(0, 64)).join(',') + ':' + f.length;");
  res.same = res.before === res.after2;
  await ev(SF + "W.F8_samples.select(0);"); await sleep(300);
  await shot("samples-loaded");
  res.logs = logs.filter((l) => /EXC|rror/.test(l)).slice(0, 10);
  console.log(JSON.stringify(res, null, 1));
  ws.close(); chrome.kill();
})().catch((e) => { console.log("DRIVER FAIL", e.message); chrome.kill(); process.exit(1); });
