// SPDX-License-Identifier: GPL-3.0-only
// The one page's PROJECTS tab in headless Chrome (optional: needs google-chrome and node's ws): the emulator switched on,
// a project uploaded into a slot, everything backed up (the download caught), the FM-1 changed, the backup restored
// through its dialog; then the SAMPLES tab connects through the same link.js. Screenshots into OUTDIR.
//   NODE_PATH=$(npm root -g) node fw/tests/projects_chrome.cjs $PWD/build/fw/f8tracker.html OUTDIR
const { spawn } = require("child_process");
const WebSocket = require("ws");
const fs = require("fs");
const [page, out] = process.argv.slice(2);
// a project: save_golden.bin's stream in a header (as xfer_web_test.mjs makes it)
const X = require("../web/xfer.js");
const stream = fs.readFileSync(__dirname + "/save_golden.bin");
const gf = new Uint8Array(256 + stream.length).fill(0xFF, 0, 256), gv = new DataView(gf.buffer);
gf.set(stream, 256); gf.set([0x46, 0x4D, 0x38, 0x50, 15, 0, 1, 0]);
gv.setUint32(8, 1, true); gv.setUint32(12, stream.length, true); gv.setUint32(16, X.crc32(gf, 256), true); gv.setUint32(20, 0, true);
gf.fill(0, 24, 36); gf.set([...Buffer.from("GOLDEN")], 24); gv.setUint32(36, X.crc32(gf, 0, 36), true);
const GOLDEN = Buffer.from(gf).toString("base64");
fs.rmSync(`${out}/chrome`, { recursive: true, force: true });   // (a new browser: the emulator's flash empty)
const chrome = spawn(process.env.CHROME || "google-chrome", ["--headless=new", "--remote-debugging-port=9335", `--user-data-dir=${out}/chrome`,
  "--autoplay-policy=no-user-gesture-required", "--window-size=1300,1100", "--no-first-run", "about:blank"], { stdio: "ignore" });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let ws, id = 0; const pend = {};
const cdp = (method, params = {}) => new Promise((res) => { const i = ++id; pend[i] = res; ws.send(JSON.stringify({ id: i, method, params })); });
async function ev(expr) { const r = await cdp("Runtime.evaluate", { expression: `(async () => { ${expr} })()`, awaitPromise: true, returnByValue: true }); if (r.exceptionDetails) throw new Error(JSON.stringify(r.exceptionDetails).slice(0, 700)); return r.result.value; }
async function shot(name) { const r = await cdp("Page.captureScreenshot", { format: "png" }); fs.writeFileSync(`${out}/${name}.png`, Buffer.from(r.data, "base64")); }
async function until(expr, ms = 20000) { const t = Date.now(); while (Date.now() - t < ms) { if (await ev(expr)) return true; await sleep(200); } return false; }
const PF = `const W = document.querySelector("iframe#p-projects").contentWindow, D = W.document, P = W.F8_projects;`;
(async () => {
  let tgt;
  for (let k = 0; k < 50 && !tgt; k++) { await sleep(200); try { const l = await (await fetch("http://127.0.0.1:9335/json")).json(); tgt = l.find((t) => t.type === "page"); } catch (_) {} }
  ws = new WebSocket(tgt.webSocketDebuggerUrl); await new Promise((r) => ws.on("open", r));
  const logs = [];
  ws.on("message", (m) => { const d = JSON.parse(m); if (d.id && pend[d.id]) { pend[d.id](d.result || d); delete pend[d.id]; }
    if (d.method === "Runtime.exceptionThrown") logs.push("EXC " + JSON.stringify(d.params.exceptionDetails).slice(0, 300)); });
  await cdp("Runtime.enable"); await cdp("Page.enable");
  await cdp("Page.navigate", { url: "file://" + page + "#emulator" }); await sleep(3000);
  await cdp("Input.dispatchMouseEvent", { type: "mousePressed", x: 700, y: 500, button: "left", clickCount: 1 });
  await cdp("Input.dispatchMouseEvent", { type: "mouseReleased", x: 700, y: 500, button: "left", clickCount: 1 });
  const r = {};
  r.emuOn = await until(`return !!(window.F8_page.emulator() && window.F8_page.emulator().on)`);
  await ev(`document.getElementById("t-projects").click();`); await sleep(1500);
  // downloads caught: the frame's anchor clicks
  await ev(PF + `W.__dl = []; const o = W.HTMLAnchorElement.prototype.click; W.HTMLAnchorElement.prototype.click = function () { if (this.download) { const a = this; W.fetch(a.href).then((x) => x.arrayBuffer()).then((b) => W.__dl.push({ name: a.download, bytes: Array.from(new Uint8Array(b)) })); } else o.call(this); };`);
  await ev(PF + `D.getElementById("to-emu").click(); D.getElementById("connect").click();`);
  r.connected = await until(PF + `return !!P.last && !P.busy`);
  r.rows = await ev(PF + `return D.querySelectorAll("#slots .row").length + " rows; " + D.getElementById("more").textContent.replace(/\\s+/g, " ").trim()`);
  // upload into slot 3 (empty: no question)
  await ev(PF + `const b = Uint8Array.from(atob("${GOLDEN}"), (c) => c.charCodeAt(0)); W.__golden = b; await P.uploadSlot(2, new W.File([b], "golden.f8prj"));`);
  r.afterUpload = await ev(PF + `return P.last.slots[2].name + " " + P.last.slots[2].state + " / " + D.getElementById("status").textContent`);
  // renamed through its dialog: typed (lower case and a "!" cleaned away), RENAME
  await ev(PF + `D.querySelector('.row[data-slot="2"] [data-do="rename"]').click();`);
  await until(PF + `return !!D.getElementById("new-name")`);
  await ev(PF + `const i = D.getElementById("new-name"); i.value = "amen jam!"; i.dispatchEvent(new W.Event("input")); 0`);
  r.typed = await ev(PF + `return D.getElementById("new-name").value`);
  await shot("projects-rename");
  await ev(PF + `[...D.querySelectorAll("#ask .btns button")].find((b) => b.textContent === "RENAME").click();`);
  await until(PF + `return !P.busy && P.last.slots[2].name === "AMEN JAM"`, 15000);
  r.renamed = await ev(PF + `return P.last.slots[2].name + " / " + D.getElementById("status").textContent`);
  await shot("projects-1");
  // ABLETON: the demo song in slot 5, its Live Set made and downloaded as a zip; the slot emptied again
  await ev(PF + `await P.uploadSlot(4, new W.File([Uint8Array.from(atob("${fs.readFileSync(__dirname + "/../demo/F8-DEMO.f8prj").toString("base64")}"), (c) => c.charCodeAt(0))], "demo.f8prj"));`);
  await ev(PF + `D.querySelector('.row[data-slot="4"] [data-do="live"]').click();`);
  await until(PF + `return W.__dl.length > 0 && !P.busy`, 60000);
  await shot("projects-ableton");
  r.ableton = await ev(PF + `const d = W.__dl.shift(); return (d ? d.name + ": " + d.bytes.length + " B" : "no download") + " / " + D.getElementById("status").textContent`);
  await ev(PF + `D.querySelector('.row[data-slot="4"] [data-do="erase"]').click();`);
  await until(PF + `return !D.getElementById("ask").hidden`);
  await ev(PF + `D.querySelector("#ask .btns .danger, #ask .btns .go").click();`);
  await until(PF + `return !P.busy && P.last.slots[4].state === "empty"`);
  // back up
  await ev(PF + `D.getElementById("backup").click();`);
  await until(PF + `return W.__dl.length > 0 && !P.busy`);
  r.backup = await ev(PF + `const d = W.__dl[0]; const u = W.F8_xfer.unpackBackup(Uint8Array.from(d.bytes)); return d.name + ": " + (u.ok ? u.projects.length + " projects, bank " + !!u.bank + ", library " + !!u.library : u.why) + " / " + D.getElementById("status").textContent`);
  // change: upload into slot 6 too, then restore (slot 6 to be emptied), through the dialog
  await ev(PF + `await P.uploadSlot(5, new W.File([W.__golden], "golden.f8prj"));`);
  r.beforeRestore = await ev(PF + `return P.last.slots.filter((e) => e.state !== "empty").map((e) => e.slot + 1).join(",")`);
  await ev(PF + `W.__p = P.restoreFrom(new W.File([Uint8Array.from(W.__dl[0].bytes)], "backup.f8bak")); 0`);
  await until(PF + `return !D.getElementById("ask").hidden`);
  r.planText = await ev(PF + `return D.getElementById("plan").textContent.replace(/\\s+/g, " ").trim()`);
  await shot("projects-restore-dialog");
  await ev(PF + `[...D.querySelectorAll("#ask .btns button")].find((b) => b.textContent === "RESTORE").click(); await W.__p;`);
  r.afterRestore = await ev(PF + `return P.last.slots.filter((e) => e.state !== "empty").map((e) => e.slot + 1).join(",") + " / " + D.getElementById("status").textContent`);
  await shot("projects-2");
  // the SAMPLES tab still connects (link.js)
  await ev(`document.getElementById("t-samples").click();`); await sleep(1500);
  await ev(`const W = document.querySelector("iframe#p-samples").contentWindow, D = W.document; D.getElementById("to-emu").click(); D.getElementById("connect").click();`);
  await sleep(2500);
  r.samples = await ev(`const D = document.querySelector("iframe#p-samples").contentWindow.document; return D.getElementById("link").textContent + " / " + D.getElementById("status").textContent`);
  r.logs = logs;
  console.log(JSON.stringify(r, null, 1));
  chrome.kill(); process.exit(0);
})().catch((e) => { console.log("ERR", e.message); chrome.kill(); process.exit(1); });
