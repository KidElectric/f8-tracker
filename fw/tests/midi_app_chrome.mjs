// SPDX-License-Identifier: GPL-3.0-only
// The one page in an app or browser that gives MIDI to the main page alone, not to the tabs' frames, as a phone's app that
// adds its own may -- its ports with onmidimessage only --, in headless Chrome (optional, as samples_editor_chrome.mjs):
// SAMPLES and PROJECTS connect, INSTALL and the emulator's lists take it; and with no MIDI anywhere each says so.
//   node fw/tests/midi_app_chrome.mjs OUTDIR $PWD/build/fw/f8tracker.html
import { spawn } from "child_process"; import fs from "fs";
const out = process.argv[2], page = process.argv[3], PORT = 9379;
fs.mkdirSync(out, { recursive: true });
const ch = spawn(process.env.CHROME || "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome", ["--headless=new", `--remote-debugging-port=${PORT}`, `--user-data-dir=${fs.mkdtempSync(out + "/profile-")}`, "--no-first-run", "about:blank"], { stdio: "ignore" });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms)); let ws, id = 0, fails = 0; const pend = {};
const kill = setTimeout(() => { console.log("TIMEOUT"); ch.kill(); process.exit(1); }, 55000);
const cdp = (method, params = {}) => new Promise((res) => { pend[++id] = res; ws.send(JSON.stringify({ id, method, params })); });
const ev = async (x) => { const r = await cdp("Runtime.evaluate", { expression: `(async()=>{const T=(t)=>{const f=document.querySelector("iframe#p-"+t);return f&&f.contentWindow;};${x}})()`, awaitPromise: true, returnByValue: true }); if (r.exceptionDetails) throw new Error(JSON.stringify(r.exceptionDetails).slice(0, 500)); return r.result.value; };
const until = async (x, ms = 8000) => { for (const t = Date.now(); Date.now() - t < ms; await sleep(100)) if (await ev(x)) return true; return false; };
const want = (c, w) => { if (!c) fails++; console.log((c ? "ok   " : "FAIL ") + w); };
// (in every frame, before its scripts: no MIDI; in the main page the fake, an FM-1 with an empty bank and no projects)
const fake = (main) => `delete Navigator.prototype.requestMIDIAccess; delete navigator.requestMIDIAccess;
if (window === top && ${main}) {
  const input = { id: "i", name: "F8 Tracker", state: "connected", type: "input", onmidimessage: null };
  const output = { id: "o", name: "F8 Tracker", state: "connected", type: "output", send(b) {
    if (b[1] !== 0x7D || b[4] !== 0x50) return;
    const body = new Array(19).fill(0); body[0] = 1; body[2] = 0xFF;
    const X = [...document.querySelectorAll("iframe")].map((f) => f.contentWindow.F8_xfer).find(Boolean);
    const data = [0xF0, 0x7D, 0x50, 0x54, 0x51, ...X.pack7(body), 0xF7];
    setTimeout(() => { if (input.onmidimessage) input.onmidimessage({ data }); }, 5);
  } };
  navigator.requestMIDIAccess = async () => ({ inputs: new Map([["i", input]]), outputs: new Map([["o", output]]), onstatechange: null });
}`;
const NONE = /has no MIDI/;
try {
  let t; for (let k = 0; k < 60 && !t; k++) { await sleep(200); try { t = (await (await fetch(`http://127.0.0.1:${PORT}/json`)).json()).find((x) => x.type === "page"); } catch {} }
  ws = new WebSocket(t.webSocketDebuggerUrl); await new Promise((r) => { ws.onopen = r; });
  ws.onmessage = (m) => { const d = JSON.parse(m.data); if (d.id) { pend[d.id](d.result || {}); delete pend[d.id]; } else if (d.method === "Page.javascriptDialogOpening") cdp("Page.handleJavaScriptDialog", { accept: true }); };
  await cdp("Page.enable");
  for (const main of [true, false]) {
    const at = main ? "MIDI in the main page alone" : "no MIDI anywhere";
    const { identifier } = await cdp("Page.addScriptToEvaluateOnNewDocument", { source: fake(main) });
    await cdp("Page.navigate", { url: "file://" + page + "?" + main + "#install" });
    await sleep(800);
    for (const tab of ["samples", "projects", "emulator", "install"]) { await ev(`document.getElementById("t-${tab}").click();`); await until(`return !!(T("${tab}")&&T("${tab}").document.readyState==="complete");`); }
    want(await ev(`return !!navigator.requestMIDIAccess;`) === main && !(await ev(`return !!T("samples").navigator.requestMIDIAccess;`)), at + ": as set up");
    for (const tab of ["samples", "projects"]) {
      const r = await ev(`try{const c=await T("${tab}").F8_link.connect("fm1");await c.session.list();return "connected to "+c.name;}catch(e){return e.message;}`);
      want(main ? r === "connected to F8 Tracker" : NONE.test(r), `${at}: ${tab.toUpperCase()}: ${r}`);
    }
    await until(`return !/^\\s*$/.test(T("install").document.getElementById("status").textContent);`); await sleep(300);
    const i = await ev(`return T("install").document.getElementById("status").textContent;`);
    want(main ? /^Ready/.test(i) : NONE.test(i), `${at}: INSTALL: ${i}`);
    const e = await ev(`const s=T("emulator").document.getElementById("midi-in");s.dispatchEvent(new (T("emulator").Event)("focus"));await new Promise(r=>setTimeout(r,200));return {off:s.disabled,names:[...s.options].map(o=>o.value)};`);
    want(main ? !e.off && e.names.includes("F8 Tracker") : e.off, `${at}: the emulator's MIDI IN: ${JSON.stringify(e)}`);
    const m = await ev(`const W=T("emulator");W.document.getElementById("midi-on").click();await new Promise(r=>setTimeout(r,200));const x=W.document.getElementById("midi-state");return x.textContent+" "+x.title;`);
    want(main ? /LOOKING/.test(m) : /OFF/.test(m), `${at}: the emulator's THE FM-1 OVER MIDI: ${m}`);
    await cdp("Page.removeScriptToEvaluateOnNewDocument", { identifier });
  }
} catch (e) { want(false, "threw " + e.message); }
clearTimeout(kill); ch.kill(); process.exit(fails ? 1 : 0);
