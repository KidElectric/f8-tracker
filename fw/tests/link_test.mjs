// SPDX-License-Identifier: GPL-3.0-only
// The page's way to the FM-1 (fw/web/link.js): which MIDI port it takes, over USB, Bluetooth or both, on fake ports.
//   node fw/tests/link_test.mjs
import fs from "fs";
import vm from "vm";
const src = (f) => fs.readFileSync(new URL("../web/" + f, import.meta.url), "utf8");
let checks = 0, fails = 0;
const want = (c, what) => { checks++; if (!c) { fails++; console.log("FAIL: " + what); } };

// ports: [name, answers, state]: an output and an input of the name; one that answers is F8 Tracker's, on its own input
// opts.midi: whose MIDI it is, "own" (this frame's), "page" (the one page's alone), "none"; opts.way: how its inputs tell,
// "event" listeners, "on" (onmidimessage only) or "both"
async function connect(ports, opts = {}) {
  const midi = opts.midi || "own", way = opts.way || "event";
  const sent = [], inputs = new Map(), outputs = new Map();
  ports.forEach(([name, answers, state = "connected", side = "both"], i) => {
    const fns = new Set();
    const input = { name, state };
    if (way !== "on") { input.addEventListener = (_, f) => fns.add(f); input.removeEventListener = (_, f) => fns.delete(f); }
    if (opts.other) input.onmidimessage = opts.other;
    if (side !== "out") inputs.set("i" + i, input);
    if (side !== "in") outputs.set("o" + i, { name, state, send(b) {
      sent.push(name);
      if (state === "disconnected") throw new Error("disconnected");
      if (!answers || b[4] !== 0x50) return;
      const body = new Uint8Array(19); body[0] = 1; body[2] = 0xFF;         // (LISTED: no slots)
      const m = Uint8Array.from([0xF0, 0x7D, 0x50, 0x54, 0x51, ...ctx.F8_xfer.pack7([...body]), 0xF7]);
      queueMicrotask(() => { const e = { data: m }; for (const f of [...fns]) f(e); if (way !== "event" && input.onmidimessage) input.onmidimessage(e); });
    } });
  });
  const nav = { requestMIDIAccess: async () => ({ inputs, outputs }) };
  const ctx = { navigator: midi === "own" ? nav : {}, setTimeout: (f, ms) => setTimeout(f, ms / 100), clearTimeout,
    queueMicrotask, TextEncoder, TextDecoder, console };
  ctx.window = ctx; ctx.parent = midi === "own" && !opts.framed ? ctx
    : { F8_page: { hasMidi: () => midi === "page", midi: async (o) => midi === "page" ? nav.requestMIDIAccess(o) : Promise.reject(new Error("none")) } };
  vm.createContext(ctx);
  vm.runInContext(src("xfer.js"), ctx); vm.runInContext(src("link.js"), ctx);
  try { const c = await ctx.F8_link.connect("fm1", opts); await c.session.list(); c.session.close(); return { name: c.name, sent, left: [...inputs.values()].map((i) => i.onmidimessage || null) }; } catch (e) { return { error: e.message, sent }; }
}
const USB = "F8 Tracker", BT = "F8 Tracker 7265";
let r = await connect([["IAC Bus 1", false], [USB, true]]);
want(r.name === USB && !r.sent.includes("IAC Bus 1"), "USB alone: " + JSON.stringify(r));
r = await connect([["IAC Bus 1", false], [BT, true]]);
want(r.name === BT, "Bluetooth alone: " + JSON.stringify(r));
r = await connect([[BT, true], [USB, true]]);
want(r.name === USB && !r.sent.includes(BT), "both: USB's first: " + JSON.stringify(r));
r = await connect([[BT + " Bluetooth", true], ["FM-8", false]]);
want(r.name === BT + " Bluetooth", "a USB port that does not answer: Bluetooth's next: " + JSON.stringify(r));
r = await connect([[USB, true, "disconnected"], [BT, true]]);
want(r.name === BT && !r.sent.includes(USB), "a USB port unplugged: not tried: " + JSON.stringify(r));
r = await connect([[BT, true, "connected", "out"], [USB, true, "connected", "in"]]);
want(r.error && !r.sent.length, "Bluetooth's output with USB's input: never: " + JSON.stringify(r));
r = await connect([["FM-8 MIDI Out", true, "connected", "out"], ["FM-8 MIDI In", true, "connected", "in"]]);
want(r.sent.includes("FM-8 MIDI Out"), "two names for one USB device: still tried: " + JSON.stringify(r));
r = await connect([[BT, true]], { usb: true });
want(r.error && !r.sent.length, "the clean install's erase: not over Bluetooth: " + JSON.stringify(r));
r = await connect([["IAC Bus 1", false]]);
want(r.error && /Bluetooth/.test(r.error), "none: " + JSON.stringify(r));
// an app's own MIDI: in the one page alone, not in its frames; inputs that know onmidimessage only
for (const way of ["event", "on", "both"]) for (const [midi, framed] of [["page"], ["own"], ["own", true]]) {
  r = await connect([[USB, true]], { midi, framed, way });
  want(r.name === USB, `MIDI ${midi}, ${way}, framed ${!!framed}: ` + JSON.stringify(r));
}
r = await connect([[USB, true]], { midi: "none" });
want(/no MIDI/.test(r.error || ""), "no MIDI anywhere: " + JSON.stringify(r));
let heard = 0; const other = () => { heard++; };
r = await connect([[USB, true]], { way: "both", other });
want(r.name === USB && heard > 0 && r.left[0] === other, `another tab's handler on the port: ${heard} heard, back after ${r.left && r.left[0] === other}`);
console.log(`link: ${checks} checks, ${fails ? "FAILED" : "all passed"}`);
process.exit(fails ? 1 : 0);
