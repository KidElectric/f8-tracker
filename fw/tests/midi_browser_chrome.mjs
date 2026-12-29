// SPDX-License-Identifier: GPL-3.0-only
// The one page in a phone's Web MIDI Browser, in headless Chrome (optional, as midi_app_chrome.mjs, which has a well-made
// MIDI in the main page; this one has the app's faults): CONNECT pressed in SAMPLES and PROJECTS, again and again, with the
// emulator listening too, and after MIDI was not allowed at first.
// The app's MIDI (github.com/mizuhiki/WebMIDIAPIShimForiOS), as its source has it: what requestMIDIAccess gives has a then
// for one listener, which hears nothing once the answer has been, and no catch; the lists of ports cannot be looped over;
// the last access asked for takes every message; send() takes an array alone; Bluetooth's port may be named just that.
//   node fw/tests/midi_browser_chrome.mjs OUTDIR $PWD/build/fw/f8tracker.html
import { spawn } from "child_process"; import fs from "fs";
const out = process.argv[2], page = process.argv[3], PORT = 9381;
fs.mkdirSync(out, { recursive: true });
const ch = spawn(process.env.CHROME || "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome", ["--headless=new", `--remote-debugging-port=${PORT}`, `--user-data-dir=${fs.mkdtempSync(out + "/profile-")}`, "--no-first-run", "about:blank"], { stdio: "ignore" });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms)); let ws, id = 0, fails = 0; const pend = {};
const kill = setTimeout(() => { console.log("TIMEOUT"); ch.kill(); process.exit(1); }, 58000);
const cdp = (method, params = {}) => new Promise((res) => { pend[++id] = res; ws.send(JSON.stringify({ id, method, params })); });
const ev = async (x) => { const r = await cdp("Runtime.evaluate", { expression: `(async()=>{const T=(t)=>{const f=document.querySelector("iframe#p-"+t);return f&&f.contentWindow;};${x}})()`, awaitPromise: true, returnByValue: true }); if (r.exceptionDetails) throw new Error(JSON.stringify(r.exceptionDetails).slice(0, 500)); return r.result.value; };
const until = async (x, ms = 8000) => { for (const t = Date.now(); Date.now() - t < ms; await sleep(100)) if (await ev(x)) return true; return false; };
const want = (c, w) => { if (!c) fails++; console.log((c ? "ok   " : "FAIL ") + w); };
// (in every frame, before its scripts: no MIDI; in the main page the app's. deny: not allowed the first time)
const app = (deny) => `delete Navigator.prototype.requestMIDIAccess; delete navigator.requestMIDIAccess;
if (window === top) {
  window.asked = []; let deny = ${deny}, receive = null;
  const names = [[11, "Session 1"], [22, "Bluetooth"]];
  const map = (l) => ({ size: l.length, forEach(cb) { l.forEach((p) => cb(p)); }, get: (id) => l.find((p) => p.id === id),
    values() { let i = 0; return { next: () => (i < l.length ? { value: l[i++], done: false } : { value: undefined, done: true }) }; } });
  const native = (i, b) => {                                             // (the app's own side: the FM-1 is the second port)
    if (i !== 1 || b[1] !== 0x7D) return;
    const tell = (d) => setTimeout(() => receive(1, d), 20);
    if (b[4] === 0x43 && b[5] === 1) tell([0xF0, 0x7D, 0x50, 0x54, 0x43, 2, 0, 2, 15, 0xF7]);
    if (b[4] !== 0x50) return;
    const body = new Array(19).fill(0); body[0] = 1; body[2] = 0xFF;     // (LISTED: an empty bank, no projects)
    const X = [...document.querySelectorAll("iframe")].map((f) => f.contentWindow.F8_xfer).find(Boolean);
    tell([0xF0, 0x7D, 0x50, 0x54, 0x51, ...X.pack7(body), 0xF7]);
  };
  navigator.requestMIDIAccess = (options) => {
    const sysex = !!(options && options.sysex), a = { inputs: null, outputs: null, onstatechange: null };
    const promise = { then(ok, no) { this.ok = ok; this.no = no; } };
    let ins = [];
    window.asked.push(sysex);
    receive = (i, data) => { const p = ins[i]; if (p && p.onmidimessage) p.onmidimessage({ data }); };
    setTimeout(() => {
      if (deny) { deny = false; if (promise.no) promise.no({ code: 1 }); return; }
      ins = names.map(([id, name]) => ({ id, name, manufacturer: "", type: "input", state: "connected", connection: "closed", onmidimessage: null }));
      a.inputs = map(ins);
      a.outputs = map(names.map(([id, name], i) => ({ id, name, manufacturer: "", type: "output", state: "connected", connection: "closed",
        send(data) { if (!Array.isArray(data)) throw new TypeError("an array"); if (sysex || !data.includes(0xF0)) native(i, data.map(Number)); } })));
      if (promise.ok) promise.ok(a);
    }, 150);
    return promise;
  };
}`;
const YES = /^DISCONNECT: Connected/;
// CONNECT pressed in a tab, and what the tab says in the end
const press = async (tab) => {
  await ev(`document.getElementById("t-${tab}").click();T("${tab}").document.getElementById("connect").click();`);
  await until(`return !T("${tab}").document.getElementById("connect").disabled;`, 7000);
  return ev(`const D=T("${tab}").document;return D.getElementById("connect").textContent+": "+D.getElementById("status").textContent;`);
};
const load = async (deny, tabs) => {
  const { identifier } = await cdp("Page.addScriptToEvaluateOnNewDocument", { source: app(deny) });
  await cdp("Page.navigate", { url: "file://" + page + "?" + deny + "#install" });
  await sleep(800);
  for (const tab of tabs) { await ev(`document.getElementById("t-${tab}").click();`); await until(`return !!(T("${tab}")&&T("${tab}").document.readyState==="complete");`); }
  return () => cdp("Page.removeScriptToEvaluateOnNewDocument", { identifier });
};
try {
  let t; for (let k = 0; k < 60 && !t; k++) { await sleep(200); try { t = (await (await fetch(`http://127.0.0.1:${PORT}/json`)).json()).find((x) => x.type === "page"); } catch {} }
  ws = new WebSocket(t.webSocketDebuggerUrl); await new Promise((r) => { ws.onopen = r; });
  ws.onmessage = (m) => { const d = JSON.parse(m.data); if (d.id) { pend[d.id](d.result || {}); delete pend[d.id]; } else if (d.method === "Page.javascriptDialogOpening") cdp("Page.handleJavaScriptDialog", { accept: true }); };
  await cdp("Page.enable");
  let r, done = await load(false, ["samples", "projects", "emulator"]);
  for (const tab of ["samples", "projects"]) { r = await press(tab); want(YES.test(r), `${tab.toUpperCase()}: ${r}`); }
  r = await press("samples"); want(/^CONNECT:/.test(r), `SAMPLES, disconnected: ${r}`);
  r = await press("samples"); want(YES.test(r), `SAMPLES, connected again: ${r}`);
  r = await ev(`const s=T("emulator").document.getElementById("midi-in");s.dispatchEvent(new (T("emulator").Event)("focus"));await new Promise(r=>setTimeout(r,400));s.value="Bluetooth";s.dispatchEvent(new (T("emulator").Event)("change"));return s.value;`);
  want(r === "Bluetooth", `the emulator's MIDI IN: ${r}`);
  r = await ev(`const W=T("emulator");W.document.getElementById("midi-on").click();await new Promise(r=>setTimeout(r,600));return W.document.getElementById("midi-state").textContent;`);
  want(/MIRROR/.test(r), `the emulator's THE FM-1 OVER MIDI: ${r}`);
  for (const tab of ["samples", "projects"]) { await press(tab); r = await press(tab); want(YES.test(r), `${tab.toUpperCase()}, the emulator listening too: ${r}`); }
  r = await ev(`return window.asked;`);
  want(r.length === 1 && r[0], `asked for once, with SysEx: ${JSON.stringify(r)}`);
  await done();
  done = await load(true, ["samples", "projects"]);
  r = await press("samples"); want(/^CONNECT: MIDI was not allowed/.test(r), `not allowed: ${r}`);
  for (const tab of ["samples", "projects"]) { r = await press(tab); want(YES.test(r), `then allowed: ${tab.toUpperCase()}: ${r}`); }
  await done();
} catch (e) { want(false, "threw " + e.message); }
clearTimeout(kill); ch.kill(); process.exit(fails ? 1 : 0);
