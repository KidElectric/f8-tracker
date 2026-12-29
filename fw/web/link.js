// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 F8 Tracker contributors
// The pages' way to the FM-1 or the emulator, shared by the one page's SAMPLES and PROJECTS tabs (fw/web/xfer.js's
// sessions over it). A classic script: window.F8_link.
//
//   await F8_link.connect("fm1" | "emu")  -> { session, name }   the FM-1 is whichever MIDI port answers LIST (F8
//                                           Tracker running on it), a USB one before a Bluetooth one
//                                           (connect("fm1", { usb: true }): USB's alone, for wipe()); the emulator is the one page's EMULATOR tab.
//                                           opts.say(text): what it waits for, as it goes. Throws an Error whose message
//                                           the page can show.
//   F8_link.emulator()                    the EMULATOR tab's emu (switched on or not), or null
//   F8_link.midiAccess(opts)              Web MIDI, asked for at the one page's top (a frame of a page opened as a
//                                           file is refused without the browser asking)
//   F8_link.hasMidi()                     there is MIDI: the one page's, or this frame's own
//   F8_link.serial(fn)                    fn run when no other transfer is under way, in any tab
// A session from connect() runs each of its requests through serial(): two tabs on the same MIDI port would
// otherwise take each other's answers (a session takes any answer of the kind it waits for).
(function (root) {
"use strict";
const FM1_PORT = /f8 tracker|fm-1|fm-8|felucca|composite|sinco|usb-midi/i;
// the FM-1 over Bluetooth is named "F8 Tracker 1A2B" (its address' end; some systems add "Bluetooth")
const BT_PORT = /bluetooth|f8 tracker [0-9a-f]{4}\b/i;
const METHODS = ["list", "read", "write", "erase", "claim", "wipe", "readBank", "writeBank", "eraseBank", "readLib", "writeLib", "eraseLib"];
function page() { try { return window.parent !== window && window.parent.F8_page || null; } catch (_) { return null; } }
function pageMidi() { const P = page(); return !!(P && P.midi && P.hasMidi()); }
function hasMidi() { return pageMidi() || !!navigator.requestMIDIAccess; }
function midiAccess(o) { return pageMidi() ? page().midi(o) : navigator.requestMIDIAccess(o); }
// an input's messages to fn, both ways an input may give them: an app's own MIDI may know onmidimessage only. The handler
// already there (the emulator's MIDI IN on the same port) goes on getting its own, and is back after
function listen(input, fn) {
    let on = true, last = null, data = null;
    const take = (e) => {
        if (!on || (e === last && e.data === data)) return;      // (one message, come both ways)
        last = e; data = e.data;
        fn(Uint8Array.from(e.data));
    };
    const both = typeof input.addEventListener === "function", was = input.onmidimessage;
    const own = (e) => { if (typeof was === "function") was.call(input, e); take(e); };
    if (both) input.addEventListener("midimessage", take);
    input.onmidimessage = own;
    return () => {
        on = false;
        if (both) input.removeEventListener("midimessage", take);
        if (input.onmidimessage === own) input.onmidimessage = was || null;
    };
}
function emulator() { const P = page(); try { return P && P.emulator ? P.emulator() : null; } catch (_) { return null; } }
let queue = Promise.resolve();
function serial(fn) {
    const P = page();
    if (P && P.serial) return P.serial(fn);
    const r = queue.then(fn, fn);
    queue = r.then(() => {}, () => {});
    return r;
}
function guarded(s) {
    const g = Object.assign({}, s);
    for (const m of METHODS) if (s[m]) g[m] = (...a) => serial(() => s[m](...a));
    return g;
}
async function connect(target, opts = {}) {
    const X = root.F8_xfer;
    if (target === "emu") {
        const emu = emulator();
        if (!emu) throw new Error("Open the EMULATOR tab and switch the emulated FM-1 on first (this works in the one F8 Tracker page).");
        if (!emu.on) throw new Error("The emulator is off: open the EMULATOR tab and switch it on, then CONNECT again.");
        const t = {
            send(b) { emu.transport.send(b); },
            listen(fn) { emu.sysex = [...emu.sysex, fn]; return () => { emu.sysex = emu.sysex.filter((f) => f !== fn); }; },
        };
        const s = guarded(X.session(t, { timeout: 3000 }));
        await s.list();
        return { session: s, name: "EMULATOR" };
    }
    if (!hasMidi()) throw new Error("This browser has no MIDI for web pages: use Chrome or Edge.");
    const say = opts.say || (() => {});
    let midi;
    say("Waiting for MIDI to be allowed (with SysEx)…");
    try { midi = await midiAccess({ sysex: true }); }
    catch (e) { throw new Error("MIDI was not allowed: allow it for this page (with SysEx) and CONNECT again."); }
    const there = (p) => p.state !== "disconnected", bt = (p) => BT_PORT.test(p.name || ""), ours = (p) => FM1_PORT.test(p.name || "");
    const ins = [...midi.inputs.values()].filter(there), outs = [...midi.outputs.values()].filter(there);
    const rank = (o) => (ours(o) ? 0 : 2) + (bt(o) ? 1 : 0);
    const cands = outs.filter((o) => !(opts.usb && bt(o))).map((o, i) => [rank(o), i, o]).sort((a, b) => a[0] - b[0] || a[1] - b[1]).map((c) => c[2]);
    const tried = [];
    for (const out of cands) {
        const twins = ins.filter((i) => i.name === out.name);      // (two ports of one name, as a phone may call both "Bluetooth": the first with the first)
        const input = twins[outs.filter((o) => o.name === out.name).indexOf(out)] || twins[0] || ins.find((i) => ours(i) && bt(i) === bt(out));   // (never one's output with the other's input)
        if (!input) continue;
        const t = {
            send(b) { out.send(Array.from(b)); },
            listen(fn) { return listen(input, fn); },
        };
        const timeout = bt(out) ? 6000 : 2500;          // (Bluetooth: a message's way takes tenths of a second)
        tried.push(out.name || "a port with no name");
        say(`Asking ${tried[tried.length - 1]}…`);
        const probe = X.session(t, { timeout, tries: 1 });
        try { await serial(() => probe.list()); } catch (_) { probe.close(); continue; }   // (the FM-1 only if F8 Tracker answers)
        probe.close();
        return { session: guarded(X.session(t, { timeout })), name: out.name || "FM-1" };
    }
    throw new Error("No FM-1 running F8 Tracker answered: plug it in (USB), or connect it to this computer over Bluetooth, and CONNECT again." + (tried.length ? ` (Asked: ${tried.join(", ")}.)` : " (No MIDI port to ask here.)"));
}
root.F8_link = { connect, emulator, hasMidi, midiAccess, serial, FM1_PORT };
})(typeof window !== "undefined" ? window : globalThis);

/* a phone's pickers take any file: the types an input names narrow what the phone's own picker offers, and may leave
 * out whole places (Dropbox was missing from an iPhone's); every file is checked once it is picked anyway */
if (typeof matchMedia === "function" && matchMedia("(pointer: coarse)").matches) for (const i of document.querySelectorAll('input[type="file"]')) i.removeAttribute("accept");
