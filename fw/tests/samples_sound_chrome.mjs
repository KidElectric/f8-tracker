// SPDX-License-Identifier: GPL-3.0-only
// SAMPLES' PLAY on an iPhone, in headless Chrome (optional, as samples_editor_chrome.mjs) with the iPhone's two ways of
// silence made up: the Audio Session API, whose "auto" the ring/silent switch mutes (PLAY must ask for "playback", in this
// frame and the page around it), and a context left "interrupted" (a call, the lock), which the next PLAY must wake.
//   node fw/tests/samples_sound_chrome.mjs OUTDIR $PWD/build/fw/f8tracker.html
import { spawn } from "child_process"; import fs from "fs";
const out = process.argv[2], page = process.argv[3], PORT = 9383;
fs.mkdirSync(out, { recursive: true });
const ch = spawn(process.env.CHROME || "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome", ["--headless=new", `--remote-debugging-port=${PORT}`, `--user-data-dir=${fs.mkdtempSync(out + "/profile-")}`, "--no-first-run", "--mute-audio", "--autoplay-policy=no-user-gesture-required", "about:blank"], { stdio: "ignore" });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms)); let ws, id = 0, fails = 0; const pend = {};
const kill = setTimeout(() => { console.log("TIMEOUT"); ch.kill(); process.exit(1); }, 40000);
const cdp = (method, params = {}) => new Promise((res) => { pend[++id] = res; ws.send(JSON.stringify({ id, method, params })); });
const ev = async (x) => { const r = await cdp("Runtime.evaluate", { expression: `(async()=>{const F=document.querySelector("iframe#p-samples"),W=F&&F.contentWindow,D=W&&W.document;${x}})()`, awaitPromise: true, returnByValue: true }); if (r.exceptionDetails) throw new Error(JSON.stringify(r.exceptionDetails).slice(0, 500)); return r.result.value; };
const until = async (x, ms = 8000) => { for (const t = Date.now(); Date.now() - t < ms; await sleep(100)) if (await ev(x)) return true; return false; };
const want = (c, w) => { if (!c) fails++; console.log((c ? "ok   " : "FAIL ") + w); };
const PHONE = `Object.defineProperty(navigator, "audioSession", { value: { type: "auto" }, configurable: true });
{ const made = window.made = [], Real = window.AudioContext, state = Object.getOwnPropertyDescriptor(BaseAudioContext.prototype, "state").get;
  window.AudioContext = class extends Real {
    constructor(...a) { super(...a); this.cut = false; this.woken = 0; made.push(this); }
    get state() { return this.cut ? "interrupted" : state.call(this); }
    resume() { this.woken++; this.cut = false; return super.resume(); }
  }; }`;
try {
  let t; for (let k = 0; k < 60 && !t; k++) { await sleep(200); try { t = (await (await fetch(`http://127.0.0.1:${PORT}/json`)).json()).find((x) => x.type === "page"); } catch {} }
  ws = new WebSocket(t.webSocketDebuggerUrl); await new Promise((r) => { ws.onopen = r; });
  ws.onmessage = (m) => { const d = JSON.parse(m.data); if (d.id) { pend[d.id](d.result || {}); delete pend[d.id]; } };
  await cdp("Page.enable"); await cdp("Page.addScriptToEvaluateOnNewDocument", { source: PHONE });
  await cdp("Page.navigate", { url: "file://" + page + "#samples" }); await sleep(1000);
  want(await until(`return !!(W&&W.F8_samples&&D.getElementById("slots").children.length===16);`), "the page");
  // 3 s of a tone as a file
  await ev(`const r=22050,n=66150,b=new ArrayBuffer(44+n*2),v=new DataView(b),s=(o,t)=>[...t].forEach((c,i)=>v.setUint8(o+i,c.charCodeAt(0)));s(0,"RIFF");v.setUint32(4,36+n*2,true);s(8,"WAVEfmt ");v.setUint32(16,16,true);v.setUint16(20,1,true);v.setUint16(22,1,true);v.setUint32(24,r,true);v.setUint32(28,r*2,true);v.setUint16(32,2,true);v.setUint16(34,16,true);s(36,"data");v.setUint32(40,n*2,true);
    for(let i=0;i<n;i++)v.setInt16(44+i*2,9000*Math.sin(i*.1),true);const dt=new W.DataTransfer();dt.items.add(new W.File([b],"tone.wav",{type:"audio/wav"}));const f=D.getElementById("files");f.files=dt.files;f.dispatchEvent(new W.Event("change"));`);
  want(await until(`return !!W.F8_samples.slots[0]&&!D.getElementById("write").disabled;`), "a sound in U01");
  want(await ev(`return navigator.audioSession.type+" "+W.navigator.audioSession.type;`) === "auto auto", "before PLAY: as the phone has it");
  await ev(`D.getElementById("ed-play").click();`); await sleep(300);
  let r = await ev(`return [navigator.audioSession.type,W.navigator.audioSession.type,W.made.length,W.made[0]&&W.made[0].state];`);
  want(r[0] === "playback" && r[1] === "playback", "PLAY: the page plays media, so the silent switch leaves it: " + r.slice(0, 2));
  want(r[2] === 1 && r[3] === "running", "and it sounds: " + r.slice(2));
  await ev(`W.made[0].cut=true;W.made[0].woken=0;D.getElementById("ed-play").click();`); await sleep(200);
  r = await ev(`return [W.made[0].state,W.made[0].woken];`);
  want(r[0] === "running" && r[1] > 0, "interrupted, PLAY wakes it: " + r);
  await ev(`W.made[0].cut=true;W.made[0].woken=0;D.dispatchEvent(new W.Event("touchend"));`);
  r = await ev(`return [W.made[0].state,W.made[0].woken];`);
  want(r[1] === 1, "interrupted while it plays, a finger lifted wakes it: " + r);
} catch (e) { want(false, "threw " + e.message); }
clearTimeout(kill); ch.kill(); process.exit(fails ? 1 : 0);
