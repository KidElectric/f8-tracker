/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Vasily Kazantsev */
/* F8 Tracker panel: the computer keyboard works the FM-1, in two layers that Tab switches between (remembered):
 *
 * M8 (the first): the M8's pad, apart from the FM-1's keys (the firmware's own pad input, plat.h's PAD_*: it is the
 * pad whatever the keys' mode, and takes no key from the notes):
 *   the arrows, or W A S D   = the arrows
 *   U I  over  J K           = OPTION EDIT  over  SHIFT PLAY (the M8's square)
 *   1 2                      = OCT- OCT+
 *   7 8 9 0 - =              = FX SEL ENV LFO EDIT GLO
 *   O P [ ] ; '              = HOME SAVE ARP SEQ PLAY REC
 *   the letters around them  = the FM-1's keys, only ever keys (the pad is W A S D and U I J K here, whatever the
 *     keys' mode): Z X C V B N M , . / the white keys F3-A4, and the black ones on the keys the pad leaves above
 *     them, in order: E R F = F#3 G#3 A#3, H Y = C#4 D#4, L G T = F#4 G#4 A#4 -- on the phrase's I column the first
 *     sixteen, F3 to G#4, are the bank's instruments 0-F
 *   Q 6                      = the rest key, the keys' mode key
 * PIANO: the FM-1's 27 keys as a piano on two tiers, the buttons as before:
 *   Z X C V B N M , . /  = F3-A4, with S D F  H J  L ; '  as the black keys between them;
 *   Q W E R T Y          = B4-G5, with 3 4  6 as the black keys between them;
 *   1 2 = OCT- OCT+, 7 8 9 0 - = = FX SEL ENV LFO EDIT GLO, U I O P [ ] = HOME SAVE ARP SEQ PLAY REC
 *   (the arrows stay the pad's arrows: nothing else has them)
 * Keys are matched by position (event.code), so every keyboard layout gets the same places. The pages' HOW TO PLAY
 * shows them as caps, drawn here from the same tables (an element marked data-keymap), and names the layer (an
 * element marked data-keylayer). */
(function () {
    "use strict";
    const PIANO = {
        notes: {
            KeyZ: 0, KeyS: 1, KeyX: 2, KeyD: 3, KeyC: 4, KeyF: 5, KeyV: 6, KeyB: 7, KeyH: 8, KeyN: 9,
            KeyJ: 10, KeyM: 11, Comma: 12, KeyL: 13, Period: 14, Semicolon: 15, Slash: 16, Quote: 17,
            KeyQ: 18, KeyW: 19, Digit3: 20, KeyE: 21, Digit4: 22, KeyR: 23, KeyT: 24, Digit6: 25, KeyY: 26,
        },
        buttons: {                                   /* the buttons' ids (fw/hal/fm1_input.h) */
            Digit1: 0, Digit2: 1,                                                       /* OCT- OCT+ */
            Digit7: 2, Digit8: 3, Digit9: 4, Digit0: 5, Minus: 6, Equal: 7,             /* FX SEL ENV LFO EDIT GLO */
            KeyU: 8, KeyI: 9, KeyO: 10, KeyP: 11, BracketLeft: 12, BracketRight: 13,    /* HOME SAVE ARP SEQ PLAY REC */
        },
        pad: { ArrowUp: 0, ArrowDown: 1, ArrowLeft: 2, ArrowRight: 3 },
    };
    const M8 = {
        notes: { KeyZ: 0, KeyX: 2, KeyC: 4, KeyV: 6, KeyB: 7, KeyN: 9, KeyM: 11, Comma: 12, Period: 14, Slash: 16,
                 KeyE: 1, KeyR: 3, KeyF: 5, KeyH: 8, KeyY: 10, KeyL: 13, KeyG: 15, KeyT: 17, Digit6: 25, KeyQ: 26 },
        plain: true,
        buttons: {
            Digit1: 0, Digit2: 1,
            Digit7: 2, Digit8: 3, Digit9: 4, Digit0: 5, Minus: 6, Equal: 7,
            KeyO: 8, KeyP: 9, BracketLeft: 10, BracketRight: 11, Semicolon: 12, Quote: 13,
        },
        pad: {                                       /* plat.h's PAD_UP .. PAD_PLAY */
            ArrowUp: 0, ArrowDown: 1, ArrowLeft: 2, ArrowRight: 3, KeyW: 0, KeyS: 1, KeyA: 2, KeyD: 3,
            KeyI: 4, KeyJ: 5, KeyU: 6, KeyK: 7,
        },
    };
    const LAYERS = { m8: M8, piano: PIANO };
    const LAYER_KEY = "f8tracker-keys-layer";
    const typing = t => t && (t.tagName === "TEXTAREA" || t.isContentEditable ||
                              (t.tagName === "INPUT" && !["checkbox", "radio", "button"].includes(t.type)));

    /* the caps for HOW TO PLAY: an element marked data-keymap="upper" or "lower" gets a tier of the keys as a piano
     * (the black keys over the gaps they sit at, as the computer's rows stand), "buttons" the buttons as the panel's
     * grid, "pad" the M8's pad; each cap the computer's key over what it plays */
    const LABEL = { Comma: ",", Period: ".", Slash: "/", Semicolon: ";", Quote: "'", Minus: "-", Equal: "=",
                    BracketLeft: "[", BracketRight: "]", ArrowUp: "↑", ArrowDown: "↓", ArrowLeft: "←", ArrowRight: "→" };
    const label = code => LABEL[code] || code.replace(/^Key|^Digit/, "");
    const NOTE = ["F", "F#", "G", "G#", "A", "A#", "B", "C", "C#", "D", "D#", "E"];   /* from F3, the first key */
    const noteName = n => n === 25 ? "MODE" : n === 26 ? "REST" : NOTE[n % 12] + (3 + Math.floor((n + 5) / 12));
    const BUTTON = ["OCT−", "OCT+", "FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC"];
    const PAD = ["UP", "DOWN", "LEFT", "RIGHT", "EDIT", "SHIFT", "OPT", "PLAY"];
    function cap(text, keyText, col, row, span, black) {
        const s = document.createElement("span"), b = document.createElement("b");
        if (black) s.className = "black";
        s.style.gridColumn = col + " / span " + span;
        s.style.gridRow = String(row);
        b.textContent = keyText;
        s.append(b, text);
        return s;
    }
    const codesFor = (table, id) => Object.keys(table).filter(c => table[c] === id);
    function keymaps(L, name) {
        for (const el of document.querySelectorAll("[data-keylayer]")) el.textContent = name === "m8" ? "M8" : "PIANO";
        for (const el of document.querySelectorAll("[data-keymap]")) {
            el.textContent = "";
            const kind = el.dataset.keymap;
            if (kind === "buttons") {                        /* OCT- OCT+, then the panel's two rows of six */
                for (const code in L.buttons) {
                    const id = L.buttons[code];
                    el.appendChild(cap(BUTTON[id], label(code), id < 2 ? id + 1 : (id - 2) % 6 + 1, id < 2 ? 1 : id < 8 ? 2 : 3, 1));
                }
                continue;
            }
            if (kind === "pad") {                            /* the M8's square: the arrows left, OPTION EDIT / SHIFT PLAY right */
                const at = [[2, 1], [2, 2], [1, 2], [3, 2], [6, 1], [5, 2], [5, 1], [6, 2]];   /* (col, row) by PAD_* */
                for (let id = 0; id < PAD.length; id++) {
                    const codes = codesFor(L.pad, id);
                    el.hidden = false;
                    if (codes.length) el.appendChild(cap(PAD[id], codes.map(label).join(" "), at[id][0], at[id][1], 1));
                }
                continue;
            }
            /* a white key spans two half-columns, a black one the two between its neighbors; a key the layer has no
             * computer key for is drawn blank */
            const codeOf = [];
            for (const code in L.notes) codeOf[L.notes[code]] = code;
            const [from, to] = kind === "lower" ? [0, 17] : [18, 26];
            let w = 0, any = false;                          /* white keys so far */
            for (let n = from; n <= to; n++) {
                const black = NOTE[n % 12].length > 1;
                any = any || !!codeOf[n];
                el.appendChild(cap(noteName(n), codeOf[n] ? label(codeOf[n]) : "·", black ? 2 * w : 2 * w + 1, black ? 1 : 2, 2, black));
                if (!black) w++;
            }
            el.hidden = !any;                                /* (M8: no upper tier) */
        }
    }

    /* opts.pad(id, down): the M8 pad's PAD_* id pressed or let go (the emulator sends it to the firmware)
     * opts.plain(n, on): key n, about to be pressed or just let go, is only a key (the M8 layer's: plat.h's plain) */
    F8.attachKeyboard = function (dev, opts) {
        const pad = (opts && opts.pad) || (() => {}), plain = (opts && opts.plain) || (() => {});
        let name = "m8";
        try { if (localStorage.getItem(LAYER_KEY) === "piano") name = "piano"; } catch (_) { /* storage off */ }
        let L = LAYERS[name];
        keymaps(L, name);
        const held = new Map();                          /* code -> what it holds: ["n", id] / ["b", id] / ["p", id] */
        const padHeld = id => [...held.values()].some(h => h[0] === "p" && h[1] === id);   /* (W and the up arrow: one UP) */
        function letGo(code) {
            const h = held.get(code);
            if (!h) return;
            held.delete(code);
            if (h[0] !== "p") { dev.release(h[1], "kb"); if (h[2]) plain(h[1] - dev.NOTE0, false); }
            else if (!padHeld(h[1])) pad(h[1], false);
        }
        window.addEventListener("keydown", ev => {
            if (ev.ctrlKey || ev.metaKey || ev.altKey || typing(ev.target)) return;
            if (ev.code === "Tab" && !ev.shiftKey) {     /* the layer; Tab moves focus only from a control */
                const a = document.activeElement;
                if (a && a !== document.body && a.closest && !a.closest("#fm1")) return;
                ev.preventDefault();
                if (ev.repeat) return;
                for (const code of [...held.keys()]) letGo(code);
                name = name === "m8" ? "piano" : "m8";
                L = LAYERS[name];
                try { localStorage.setItem(LAYER_KEY, name); } catch (_) { /* storage off */ }
                keymaps(L, name);
                const st = document.getElementById("status");
                if (st) st.textContent = "KEYBOARD: " + (name === "m8" ? "M8 (TAB: PIANO)" : "PIANO (TAB: M8)");
                return;
            }
            const what = L.pad[ev.code] !== undefined ? ["p", L.pad[ev.code]]
                       : L.notes[ev.code] !== undefined ? ["n", dev.NOTE0 + L.notes[ev.code], !!L.plain]
                       : L.buttons[ev.code] !== undefined ? ["b", L.buttons[ev.code]] : null;
            if (!what) return;
            ev.preventDefault();
            if (held.has(ev.code)) return;
            const again = what[0] === "p" && padHeld(what[1]);
            held.set(ev.code, what);
            if (what[2]) plain(what[1] - dev.NOTE0, true);
            if (what[0] !== "p") dev.press(what[1], "kb");
            else if (!again) pad(what[1], true);
        });
        window.addEventListener("keyup", ev => letGo(ev.code));
        window.addEventListener("blur", () => {          /* keys let go while the page was away */
            for (const code of [...held.keys()]) letGo(code);
        });
        return { layer: () => name };
    };
})();
