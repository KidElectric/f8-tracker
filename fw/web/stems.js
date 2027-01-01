// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Vasily Kazantsev
//
// A project as an Ableton Live Set: the emulator, which is the FM-1's own firmware, plays the song from its top, once
// for what happens in it and once more for each track's sound. So what Live gets is what the FM-1 plays, effects,
// tables, grooves and all. Nothing here plays aloud, and no FM-1 is needed: an instance of its own, in memory.
//
//   const s = await F8_stems.scan(wasm, load, { progress })        what the song does; load(ex): opens the project in a
//                                                                  new instance (ex: its exports)
//     s.rows       the song's different rows, as scenes: [{ name, chains: [a track's chain or null] }]
//     s.missing    the names of instruments that play but whose sample is not there
//     s.capped     the song goes on for longer than LIMIT: cut there
//   const files = await F8_stems.render(s, name, { scenes, midi, progress })   [{ name, bytes }]: the project folder's,
//                                                                  to zip. scenes: at most so many; midi: false, no MIDI
//                                                                  tracks. An entry ending in / is an empty folder
//   F8_stems.flashed(image)   a load for a flash image with the project saved in it
//   await F8_stems.flash(wasm, X, project, bank)   that image: a .f8prj's bytes, and the sample bank's file or null, put
//                                                  in over the transfer (X: xfer.js's F8_xfer) as an FM-1 takes them
//   F8_stems.zip(files)       render's files in one
//
// The takes. A song plays from row 00 until every track has come round once. A row it does not reach on some track (one
// below an empty row, or a track whose first chain is further down) starts a take of its own, from there, after it.
"use strict";
(function (root) {
  const RATE = 44100, PPQ = 24, LEAD = 64, LIMIT = 20 * 60, HALF = 256, TRACKS = 8, BAR = 4;
  /* LEAD: a tick is played at the start of the 64-frame block that holds it, so up to 64 frames early. The files start
   * with as many frames of silence, and no attack is cut off by a clip that starts on its beat */
  const [ON, CHORD, AGAIN, MOVE, OFF, CHAIN, WRAP, END, TEMPO] = [0, 1, 2, 3, 4, 5, 6, 7, 8];
  const COLORS = [14, 1, 3, 20, 9, 11, 25, 12];          /* (Live's palette) */
  const TYPES = ["", "WAV", "FM", "SAMPLE", "MACRO", "DRUM", "MIDI OUT", "HYPER"];      /* (model.h's IT_*: a name for an instrument without one) */
  const hex = (n) => n.toString(16).toUpperCase().padStart(2, "0");
  const tickFrames = (bpm) => Math.floor(RATE * 60 * 256 / (bpm * PPQ)) / 256;      /* (player.c's set_tempo) */

  async function boot(s) {
    const { exports: ex } = await WebAssembly.instantiate(s.mod, { env: { web_clock_us: () => 0 } });   /* (a constant clock: one song, one take) */
    ex.web_flash_reset();
    await s.load(ex);
    return ex;
  }
  let rested = 0;
  const rest = async () => { const n = Date.now(); if (n - rested > 40) { await new Promise((r) => setTimeout(r, 0)); rested = Date.now(); } };   /* (the page's turn) */

  /* one pass: put(pcm) each piece of sound, event(e) each thing done; until done(frames) */
  async function pass(s, row, track, end, { put, event, done }) {
    const ex = await boot(s);
    ex.web_take(row, track, end);
    for (let at = 0; !done(at);) {
      const n = ex.web_take_render(4096);
      if (!n) throw new Error("the song did not play");
      if (event) { const l = new Int32Array(ex.memory.buffer, ex.web_log_at(), 5 * ex.web_log_len()); for (let i = 0; i < l.length; i += 5) event(l.subarray(i, i + 5)); }
      ex.web_log_take();
      if (put) put(new Int32Array(ex.memory.buffer, ex.web_pcm_at(), 2 * n), at);
      at += n;
      await rest();
    }
    return ex;
  }

  async function scan(wasm, load, { progress = () => {} } = {}) {
    const s = { mod: wasm instanceof WebAssembly.Module ? wasm : await WebAssembly.compile(wasm), load, takes: [], rows: [], missing: [], capped: false, insts: {}, types: {} };
    const ex = await boot(s), cells = [];
    s.tempo = ex.web_song_tempo() || 120;
    for (let r = 0; r < 256; r++) cells.push(Array.from({ length: TRACKS }, (_, t) => ex.web_song_cell(r, t)));
    const left = new Set();                               /* the cells no take has played yet */
    cells.forEach((c, r) => c.forEach((x, t) => { if (x !== 255) left.add(r * TRACKS + t); }));
    if (!left.size) throw new Error("The song is empty: put a chain on the SONG page first.");
    const played = new Set();
    let total = 0;
    while (left.size && !s.capped) {
      const row = Math.min(...left) >> 3, take = { row, log: [], end: 0 }, first = Array(TRACKS).fill(-1);
      let cap = 0;
      await pass(s, row, -1, 0, {
        event(e) {
          const [what, tick, t] = e;
          take.log.push(e.slice());
          if (what === CHAIN && first[t] < 0) left.delete(e[3] * TRACKS + t);
          if ((what === WRAP || what === END) && first[t] < 0) first[t] = tick;
          if (what === ON || what === AGAIN) played.add(e[4] >> 8);
        },
        done(at) {
          if (first.every((f) => f >= 0)) return true;
          progress("Listening to the song…", 0);
          cap = at >= (LIMIT - total) * RATE;
          return cap;
        },
      });
      for (const e of take.log) if (e[0] === CHAIN) left.delete(e[3] * TRACKS + e[2]);
      const last = take.log.length ? take.log[take.log.length - 1][1] : 0;
      if (cap) s.capped = true;
      take.end = cap ? Math.max(1, last) : Math.max(...first);
      if (!take.end) continue;                            /* (nothing plays from there) */
      take.log = take.log.filter((e) => e[1] < take.end);
      clock(take, s.tempo);
      total += take.frames / RATE;
      s.takes.push(take);
    }
    for (const i of played) {
      const at = ex.web_inst_name(i), b = new Uint8Array(ex.memory.buffer, at, 12), z = b.indexOf(0);
      const name = String.fromCharCode(...b.subarray(0, z < 0 ? 12 : z)).replace(/[-\s]+$/, "");
      s.insts[i] = name;
      s.types[i] = TYPES[ex.web_inst_type(i)] || "";
      if (ex.web_inst_missing(i)) s.missing.push(name || "INST " + hex(i));
    }
    s.takes.forEach(follow);
    scenes(s);
    return s;
  }

  /* the take's tempos, and where its ticks are in the sound: map = [{ tick, frame, tf, bpm }], a stretch each */
  function clock(take, tempo) {
    const map = [{ tick: 0, frame: 0, tf: tickFrames(tempo), bpm: tempo }];
    for (const e of take.log) if (e[0] === TEMPO) {
      const at = e[1] ? e[1] + 1 : 0, m = map[map.length - 1];     /* (the tick under way keeps its length) */
      if (e[3] === m.bpm) continue;
      const x = { tick: at, frame: m.frame + (at - m.tick) * m.tf, tf: tickFrames(e[3]), bpm: e[3] };
      if (at === m.tick) map[map.length - 1] = x; else map.push(x);
    }
    take.map = map.filter((m) => m.tick < take.end);
    take.frame = (tick) => { let m = map[0]; for (const x of take.map) if (x.tick <= tick) m = x; return m.frame + (tick - m.tick) * m.tf; };
    take.beat = (frame) => { let m = map[0]; for (const x of take.map) if (x.frame <= frame) m = x; return (m.tick + (frame - m.frame) / m.tf) / PPQ; };
    take.frames = take.frame(take.end);
  }

  /* each track's chains and notes, from what the player did */
  function follow(take) {
    take.tracks = Array.from({ length: TRACKS }, () => ({ chains: [], notes: [], uses: {} }));
    const now = Array(TRACKS).fill(null), chord = {};
    for (const [what, tick, t, a] of take.log) if (what === CHORD) (chord[t + ":" + tick] = chord[t + ":" + tick] || []).push(a);
    const end = (t, tick) => {
      const n = now[t];
      now[t] = null;
      if (n) for (const d of [0, ...n.chord]) if (n.key + d >= 0 && n.key + d < 128)
        take.tracks[t].notes.push({ key: n.key + d, at: n.at, end: Math.max(tick, n.at + .5), velocity: n.velocity });
    };
    for (const [what, tick, t, a, b] of take.log) {
      const k = take.tracks[t], was = k.chains[k.chains.length - 1];
      if (what === ON || what === AGAIN) {
        end(t, tick);
        now[t] = { key: a, at: tick, velocity: Math.max(1, Math.min(127, b & 255)), chord: [...new Set(chord[t + ":" + tick] || (what === AGAIN && k.chord) || [])] };
        k.chord = now[t].chord;
        k.uses[b >> 8] = (k.uses[b >> 8] || 0) + 1;
      } else if (what === MOVE && now[t]) { const n = now[t]; end(t, tick); now[t] = { ...n, key: a, at: tick }; }
      else if (what === OFF) end(t, tick);
      else if (what === CHAIN || what === END) {
        if (was && was.end === undefined) was.end = tick;
        if (what === CHAIN && b !== 255) k.chains.push({ row: a, chain: b, at: tick });
      }
    }
    take.tracks.forEach((k, t) => {
      end(t, take.end);
      const z = k.chains[k.chains.length - 1];
      if (z && z.end === undefined) { z.end = take.end; }
      k.chains = k.chains.filter((c) => c.end > c.at);
      /* a track that loops may be cut by the song's end: that one is no loop for the Session view */
      const whole = {};
      for (const c of k.chains) whole[c.row] = Math.max(whole[c.row] || 0, c.end - c.at);
      for (const c of k.chains) c.cut = c.end === take.end && c.end - c.at < whole[c.row];
      /* ... and one that has only just begun (a groove moved the tracks a few ticks apart) is not played at all */
      const over = k.chains[k.chains.length - 1];
      if (k.chains.length > 1 && over.cut && over.end - over.at < PPQ) { k.chains.pop(); k.over = true; }
    });
  }

  /* the Session view's: each row once, with what every track plays as it starts -- a track that has no chain there goes on
   * with the one it is looping -- and no row twice that plays the same chains */
  function scenes(s) {
    const seen = new Set();
    for (const take of s.takes) {
      const rows = new Map();
      for (const k of take.tracks) for (const c of k.chains) if (c.row >= take.row && (!rows.has(c.row) || rows.get(c.row) > c.at)) rows.set(c.row, c.at);
      for (const [row, at] of [...rows].sort((a, b) => a[0] - b[0])) {
        const clips = take.tracks.map((k) => {
          const own = k.chains.find((c) => c.row === row && !c.cut) || k.chains.find((c) => c.at <= at && c.end > at);
          return own && own.cut ? k.chains.find((c) => c.row === own.row && !c.cut) || own : own || null;
        });
        const key = clips.map((c) => (c ? c.chain : "-")).join();
        if (seen.has(key)) continue;
        seen.add(key);
        s.rows.push({ name: "ROW " + hex(row), take, clips, bpm: take.map.reduce((b, m) => (m.tick <= at ? m.bpm : b), s.tempo), chains: clips.map((c) => (c ? c.chain : null)) });
      }
    }
  }

  /* ---- the sound ---- */
  /* a pass's sound, kept in 16 bits until something in it is louder: then that piece as it is */
  async function sound(s, take, track) {
    const parts = [];
    let peak = 0, n = 0, quiet = 0;
    const full = Math.ceil(take.frames) + HALF;
    await pass(s, take.row, track, take.end, {
      put(pcm) {
        let p = 0;
        for (let i = 0; i < pcm.length; i++) { const x = pcm[i] < 0 ? -pcm[i] : pcm[i]; if (x > p) p = x; }
        peak = Math.max(peak, p);
        parts.push(p > 32767 ? pcm.slice() : Int16Array.from(pcm));
        n += pcm.length / 2;
        quiet = p < 4 ? quiet + pcm.length / 2 : 0;
      },
      done: (at) => at >= full && (quiet >= RATE / 2 || at >= full + 20 * RATE),    /* (its tail, until it has died away) */
    });
    return { parts, peak, frames: Math.max(full, n - Math.max(0, quiet - 1024)) };
  }
  async function level(s, take) {
    let peak = 0;
    await pass(s, take.row, 8, take.end, { put(pcm) { for (let i = 0; i < pcm.length; i++) { const x = pcm[i] < 0 ? -pcm[i] : pcm[i]; if (x > peak) peak = x; } }, done: (at) => at >= take.frames + RATE });
    return peak;
  }
  function pcm16(snd, gain, lead = LEAD) {
    const out = new Int16Array(2 * (snd.frames + lead));
    let at = 2 * lead;
    for (const p of snd.parts) {
      const n = Math.min(p.length, out.length - at);
      if (gain === 1) out.set(n < p.length ? p.subarray(0, n) : p, at);
      else for (let i = 0; i < n; i++) out[at + i] = Math.max(-32768, Math.min(32767, Math.round(p[i] * gain)));
      at += n;
    }
    return out;
  }
  function wav(pcm) {
    const b = new Uint8Array(44 + pcm.byteLength), h = new DataView(b.buffer), str = (o, x) => { for (let i = 0; i < 4; i++) b[o + i] = x.charCodeAt(i); };
    str(0, "RIFF"); h.setUint32(4, 36 + pcm.byteLength, true); str(8, "WAVE"); str(12, "fmt "); h.setUint32(16, 16, true);
    h.setUint16(20, 1, true); h.setUint16(22, 2, true); h.setUint32(24, RATE, true); h.setUint32(28, RATE * 4, true);
    h.setUint16(32, 4, true); h.setUint16(34, 16, true); str(36, "data"); h.setUint32(40, pcm.byteLength, true);
    b.set(new Uint8Array(pcm.buffer, pcm.byteOffset, pcm.byteLength), 44);
    return b;
  }

  async function gzip(text) {
    const z = new Blob([text]).stream().pipeThrough(new CompressionStream("gzip"));
    return new Uint8Array(await new Response(z).arrayBuffer());
  }

  async function render(s, name, { scenes: most = Infinity, midi = true, progress = () => {} } = {}) {
    const safe = (x) => x.replace(/[^A-Za-z0-9 ._+-]/g, "").trim() || "F8", files = [], title = safe(name);
    const playing = [...Array(TRACKS).keys()].filter((t) => s.takes.some((k) => k.tracks[t].notes.length));
    const jobs = s.takes.length * (playing.length + 2);
    let done = 0;
    const label = (t) => {                                /* the track's instrument, the one it plays most */
      const u = {};
      for (const k of s.takes) for (const [i, n] of Object.entries(k.tracks[t].uses)) u[i] = (u[i] || 0) + n;
      const all = Object.keys(u).sort((a, b) => u[b] - u[a]), i = all[0];
      return safe(`T${t + 1} ${s.insts[i] || s.types[i] || "INST " + hex(+i)}${all.length > 1 ? " +" + (all.length - 1) : ""}`);   /* (+2: and two more) */
    };
    const step = async (what, fn) => { progress(what, done / jobs); const r = await fn(); done++; return r; };
    const mixes = [], stems = new Map();                  /* (the mix by itself first: it says how long the tails are) */
    for (const k of s.takes) mixes.push(await step("Playing the whole mix…", () => sound(s, k, -1)));
    for (const t of playing) for (const k of s.takes) stems.set(t + ":" + s.takes.indexOf(k), await step(`Playing track ${t + 1}…`, () => sound(s, k, t)));
    /* the tracks together, with no limiter to hold them: over full scale, Live's Main comes down by as much */
    let sum = 1;
    for (const k of s.takes) sum = Math.max(sum, await step("Setting the level…", () => level(s, k)));
    /* one gain for all, so the balance stays: 1, unless a track alone goes over 16 bits (the limiter held the mix) */
    const top = Math.max(1, ...[...stems.values()].map((x) => x.peak)), gain = top > 32767 ? 32767 / top : 1;

    /* where each take is in the Arrangement: one after another, each from a bar, when the last one's tails are over */
    const starts = [], tempos = [];
    let beat = 0, bpm = s.tempo, frame = 0;
    s.takes.forEach((k, i) => {
      const long = Math.max(mixes[i].frames, ...playing.map((t) => stems.get(t + ":" + i).frames));
      k.map.forEach((m) => { if (m.bpm !== bpm) { tempos.push({ beat: beat + m.tick / PPQ, bpm: m.bpm }); bpm = m.bpm; } });
      const beats = i + 1 < s.takes.length ? Math.ceil(k.beat(long + LEAD) / BAR) * BAR : k.beat(long + LEAD);
      starts.push({ beat, frame, beats });
      beat += beats; frame += Math.round(k.frame(beats * PPQ));
      if (i + 1 < s.takes.length && bpm !== s.tempo) { tempos.push({ beat, bpm: s.tempo }); bpm = s.tempo; }
    });

    const rows = s.rows.slice(0, most), tracks = [], notes = [];
    const clipName = (c) => "CHAIN " + hex(c.chain);
    for (const t of playing) {
      const color = COLORS[t], of = new Map(), song = [];
      const out = s.takes.every((k) => Object.keys(k.tracks[t].uses).every((i) => s.types[i] === "MIDI OUT"));   /* (left on: it has no sound but this) */
      s.takes.forEach((k, i) => {
        const snd = stems.get(t + ":" + i), last = k.tracks[t].chains[k.tracks[t].chains.length - 1];
        if (!snd.peak || !last) return;
        const pcm = pcm16(snd, gain), bytes = wav(pcm), path = `Samples/${label(t)}${s.takes.length > 1 ? " from row " + hex(k.row) : ""}.wav`;
        const warp = k.map.map((m) => ({ sec: m.frame / RATE, beat: m.tick / PPQ })), z = k.map[k.map.length - 1], far = Math.max(k.end, z.tick + PPQ);
        warp.push({ sec: k.frame(far) / RATE, beat: far / PPQ });
        const file = { path, bytes: bytes.length, frames: pcm.length / 2, rate: RATE, warp, gain: 1 / gain }, whole = k.beat(pcm.length / 2);
        files.push({ name: path, bytes });
        for (const c of k.tracks[t].chains) {
          const a = Math.floor(k.frame(c.at)), e = Math.min(pcm.length / 2, Math.ceil(k.frame(c.end)));
          const tail = c === last && !k.tracks[t].over ? Math.min(whole, starts[i].beats) - c.end / PPQ : 0;      /* (the song's last notes ring out) */
          if (!pcm.subarray(2 * a, 2 * (tail > 0 ? pcm.length / 2 : e)).some((x) => x)) continue;
          const clip = { name: clipName(c), file, start: c.at / PPQ, length: (c.end - c.at) / PPQ };
          of.set(c, clip);
          song.push({ ...clip, length: clip.length + Math.max(0, tail), at: starts[i].beat + c.at / PPQ });
        }
      });
      if (song.length) tracks.push({ kind: "audio", name: label(t), color, session: rows.map((r) => of.get(r.clips[t]) || null), song });
      stems.forEach((_, key) => { if (key.startsWith(t + ":")) stems.delete(key); });      /* (its memory back) */

      const mo = new Map(), ms = [];
      s.takes.forEach((k, i) => {
        for (const c of k.tracks[t].chains) {
          const own = [];
          for (const n of k.tracks[t].notes) if (n.at < c.end && n.end > c.at) {             /* (one held over from the chain before: on, here too) */
            const at = Math.max(n.at, c.at);
            own.push({ key: n.key, at: (at - c.at) / PPQ, length: (Math.min(n.end, c.end) - at) / PPQ, velocity: n.velocity });
          }
          if (!own.length) continue;
          const clip = { name: clipName(c), length: (c.end - c.at) / PPQ, notes: own };
          mo.set(c, clip);
          ms.push({ ...clip, at: starts[i].beat + c.at / PPQ });
        }
      });
      if (midi && ms.length) notes.push({ kind: "midi", name: label(t) + " MIDI", color, muted: !out, synth: true, session: rows.map((r) => mo.get(r.clips[t]) || null), song: ms });
    }

    /* the mix, as the FM-1's output has it: beside the Set, as long as the Arrangement */
    const mix = new Int16Array(2 * Math.max(...s.takes.map((_, i) => starts[i].frame + LEAD + mixes[i].frames)));
    s.takes.forEach((_, i) => mix.set(pcm16(mixes[i], 1), 2 * starts[i].frame));
    files.push({ name: title + " - mix.wav", bytes: wav(mix) });

    const set = root.alsSet(root.alsBlank(), { tempo: s.tempo, volume: Math.min(1, 32700 / sum), tempos, tracks: [...tracks, ...notes],
      scenes: rows.map((r) => ({ name: r.name, tempo: tempos.length ? r.bpm : 0 })) });
    files.unshift({ name: title + ".als", bytes: await gzip(set) });
    files.push({ name: "Ableton Project Info/", bytes: new Uint8Array(0) });     /* (what makes it a Live project: its samples are found from here) */
    progress("", 1);
    return files.map((f) => ({ name: `${title} Project/${f.name}`, bytes: f.bytes }));
  }

  const flashed = (image) => (ex) => {
    new Uint8Array(ex.memory.buffer, ex.web_flash(), image.length).set(image);
    ex.web_init();
  };
  async function flash(wasm, X, project, bank) {
    const { exports: ex } = await WebAssembly.instantiate(wasm instanceof WebAssembly.Module ? wasm : await WebAssembly.compile(wasm), { env: { web_clock_us: () => 0 } });
    ex.web_flash_reset(); ex.web_init();
    const out = () => new Uint8Array(ex.memory.buffer, ex.web_sysex_out(), ex.web_sysex_out_len());
    let heard = null;
    const s = X.session({
      send(m) {
        new Uint8Array(ex.memory.buffer, ex.web_sysex_stage(), m.length).set(m);
        ex.web_sysex_out_clear(); ex.web_sysex_push(m.length);
        for (let i = 0; i < 1000 && !out().includes(0xF7); i++) ex.web_render(441);      /* (until it answers; an erase takes a while of its time) */
        const o = out().slice();
        ex.web_sysex_out_clear();
        for (let i = 0, j; i < o.length && (j = o.indexOf(0xF7, i)) >= 0; i = j + 1) if (heard) heard(o.slice(i, j + 1));
      },
      listen(fn) { heard = fn; return () => { heard = null; }; },
    }, { timeout: 500 });
    try {
      if (bank) { await s.claim(); await s.writeBank(bank); }
      await s.write(0, project);
    } finally { s.close(); }
    return new Uint8Array(ex.memory.buffer, ex.web_flash(), 1 << 20).slice();
  }

  /* a zip that only stores (WAVs hardly shrink) */
  function zip(files) {
    const T = new Uint32Array(256).map((_, i) => { let c = i; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; return c; });
    const parts = [], dir = [], d = new Date(), time = d.getHours() << 11 | d.getMinutes() << 5 | d.getSeconds() >> 1;
    const date = (d.getFullYear() - 1980) << 9 | (d.getMonth() + 1) << 5 | d.getDate();
    let at = 0;
    for (const f of files) {
      const name = new TextEncoder().encode(f.name), b = f.bytes;
      let c = 0xFFFFFFFF;
      for (let i = 0; i < b.length; i++) c = T[(c ^ b[i]) & 255] ^ (c >>> 8);
      const head = (central) => {
        const v = new DataView(new ArrayBuffer(central ? 46 : 30)), o = central ? 2 : 0;
        v.setUint32(0, central ? 0x02014B50 : 0x04034B50, true);
        if (central) v.setUint16(4, 20, true);
        v.setUint16(4 + o, 20, true); v.setUint16(6 + o, 0x0800, true); v.setUint16(10 + o, time, true); v.setUint16(12 + o, date, true);
        v.setUint32(14 + o, ~c >>> 0, true); v.setUint32(18 + o, b.length, true); v.setUint32(22 + o, b.length, true); v.setUint16(26 + o, name.length, true);
        if (central) { v.setUint32(38, f.name.endsWith("/") ? 16 : 0, true); v.setUint32(42, at, true); }
        return v;
      };
      parts.push(head(false), name, b);
      dir.push(head(true), name);
      at += 30 + name.length + b.length;
    }
    const end = new DataView(new ArrayBuffer(22));
    end.setUint32(0, 0x06054B50, true); end.setUint16(8, files.length, true); end.setUint16(10, files.length, true);
    end.setUint32(12, dir.reduce((a, p) => a + p.byteLength, 0), true); end.setUint32(16, at, true);
    return new Blob([...parts, ...dir, end], { type: "application/zip" });
  }
  root.F8_stems = { scan, render, flashed, flash, zip };
})(typeof globalThis !== "undefined" ? globalThis : this);
