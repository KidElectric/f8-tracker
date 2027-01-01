// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 F8 Tracker contributors
// An Ableton Live Set (.als: gzipped XML) filled in from a blank one: tempo, tracks, scenes, and clips in both views.
// Strings in, a string out, so the page and node run the same code. The blank Set is the caller's: none is in this
// repository. Times are in beats (a quarter note: four of F8's steps).
//
//   alsSet(blank, { tempo, scenes: [name], tracks: [{ kind: "audio" | "midi", name, color, muted,
//                   session: [clip | null, one a scene], song: [clip, each with its `at`] }] })
//   an audio clip: { name, file: { path, bytes, frames, rate }, start, length }   (start: where in the file)
//   a MIDI clip:   { name, length, notes: [{ key, at, length, velocity }] }
"use strict";
(function (root) {
  const esc = (s) => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
  const v = (tag, value) => `<${tag} Value="${esc(value)}" />`;
  const num = (x) => String(+(+x).toFixed(10));

  /* the one place `from` stands at or after `at`, replaced; an error when it is not there: a blank Set of another shape */
  function swap(s, from, to, at = 0) {
    const i = s.indexOf(from, at);
    if (i < 0) throw new Error("the blank Set has no " + from);
    return s.slice(0, i) + to + s.slice(i + from.length);
  }
  function setValue(s, tag, value, after = "") {
    const i = after ? s.indexOf(after) : 0;
    const m = i < 0 ? null : new RegExp(`<${tag} Value="[^"]*" />`).exec(s.slice(i));
    if (!m) throw new Error(`the blank Set has no ${tag}` + (after ? ` in ${after}` : ""));
    return s.slice(0, i + m.index) + v(tag, value) + s.slice(i + m.index + m[0].length);
  }

  const GRID = (fixed) => v("FixedNumerator", 1) + v("FixedDenominator", 16) + v("GridIntervalPixel", 20) + v("Ntoles", 2) +
    v("SnapToGrid", true) + v("Fixed", fixed);

  /* what the two kinds of clip share, in Live's order, up to what is their own. `at`: null in a Session slot */
  function clipHead(c, at, color, start, whole) {
    const from = at === null ? 0 : at, loop = at === null;
    return v("LomId", 0) + v("LomIdView", 0) + v("CurrentStart", num(from)) + v("CurrentEnd", num(from + c.length)) +
      "<Loop>" + v("LoopStart", num(start)) + v("LoopEnd", num(start + c.length)) + v("StartRelative", 0) + v("LoopOn", loop) +
      v("OutMarker", num(loop ? start + c.length : whole)) + v("HiddenLoopStart", 0) + v("HiddenLoopEnd", num(whole)) + "</Loop>" +
      v("Name", c.name) + v("Annotation", "") + v("Color", color) + v("LaunchMode", 0) + v("LaunchQuantisation", 0) +
      '<TimeSignature><TimeSignatures><RemoteableTimeSignature Id="0">' + v("Numerator", 4) + v("Denominator", 4) + v("Time", 0) +
      "</RemoteableTimeSignature></TimeSignatures></TimeSignature><Envelopes><Envelopes /></Envelopes>" +
      "<ScrollerTimePreserver>" + v("LeftTime", 0) + v("RightTime", num(whole)) + "</ScrollerTimePreserver>" +
      "<TimeSelection>" + v("AnchorTime", 0) + v("OtherTime", 0) + "</TimeSelection>" + v("Legato", false) + v("Ram", false) +
      "<GrooveSettings>" + v("GrooveId", -1) + "</GrooveSettings>" + v("Disabled", false) + v("VelocityAmount", 0) +
      "<FollowAction>" + v("FollowTime", 4) + v("IsLinked", true) + v("LoopIterations", 1) + v("FollowActionA", 4) +
      v("FollowActionB", 0) + v("FollowChanceA", 100) + v("FollowChanceB", 0) + v("JumpIndexA", 1) + v("JumpIndexB", 1) +
      v("FollowActionEnabled", false) + "</FollowAction><Grid>" + GRID(false) + "</Grid>" + v("FreezeStart", 0) + v("FreezeEnd", 0) +
      v("IsWarped", true) + v("TakeId", 0);
  }
  const SCALE = "<ScaleInformation>" + v("Root", 0) + v("Name", 0) + "</ScaleInformation>";

  function audioClip(c, id, at, color, tempo) {
    const f = c.file, whole = f.frames / f.rate * tempo / 60, start = c.start || 0;
    return `<AudioClip Id="${id}" Time="${num(at === null ? 0 : at)}">` + clipHead(c, at, color, start, whole) +
      v("IsInKey", false) + SCALE + "<SampleRef><FileRef>" +
      /* the file by its place beside the Set alone: a page cannot know where its download is unpacked */
      v("RelativePathType", 3) + v("RelativePath", f.path) + v("Path", "") + v("Type", 1) + v("LivePackName", "") + v("LivePackId", "") +
      v("OriginalFileSize", f.bytes) + v("OriginalCrc", 0) + "</FileRef>" + v("LastModDate", 0) + "<SourceContext />" +
      v("SampleUsageHint", 0) + v("DefaultDuration", f.frames) + v("DefaultSampleRate", f.rate) + "</SampleRef><Onsets><UserOnsets />" +
      v("HasUserOnsets", false) + "</Onsets>" +
      v("WarpMode", 0) +                              /* (Beats: at its own tempo the sound is left as it is) */
      v("GranularityTones", 30) + v("GranularityTexture", 65) + v("FluctuationTexture", 25) + v("TransientResolution", 6) +
      v("TransientLoopMode", 2) + v("TransientEnvelope", 100) + v("ComplexProFormants", 100) + v("ComplexProEnvelope", 128) +
      v("Sync", true) + v("HiQ", false) + v("Fade", false) + "<Fades>" + v("FadeInLength", 0) + v("FadeOutLength", 0) +
      v("ClipFadesAreInitialized", true) + v("CrossfadeInState", 0) + v("FadeInCurveSkew", 0) + v("FadeInCurveSlope", 0) +
      v("FadeOutCurveSkew", 0) + v("FadeOutCurveSlope", 0) + v("IsDefaultFadeIn", false) + v("IsDefaultFadeOut", false) + "</Fades>" +
      v("PitchCoarse", 0) + v("PitchFine", 0) + v("SampleVolume", 1) +
      '<WarpMarkers><WarpMarker Id="0" SecTime="0" BeatTime="0" />' +
      `<WarpMarker Id="1" SecTime="${0.03125 * 60 / tempo}" BeatTime="0.03125" /></WarpMarkers><SavedWarpMarkersForStretched />` +
      v("MarkersGenerated", true) + v("IsSongTempoLeader", false) + "</AudioClip>";
  }

  function midiClip(c, id, at, color) {
    const keys = new Map();
    for (const n of c.notes) { if (!keys.has(n.key)) keys.set(n.key, []); keys.get(n.key).push(n); }
    let note = 0, track = 0, out = "";
    for (const k of [...keys.keys()].sort((a, b) => a - b)) {
      const list = keys.get(k).slice().sort((a, b) => a.at - b.at);
      out += `<KeyTrack Id="${track++}"><Notes>`;
      list.forEach((n, i) => {                        /* (a key's notes may not overlap: the next one ends the last) */
        const end = Math.min(n.at + n.length, c.length, i + 1 < list.length ? list[i + 1].at : Infinity);
        if (end > n.at) out += `<MidiNoteEvent Time="${num(n.at)}" Duration="${num(end - n.at)}" Velocity="${n.velocity || 100}" ` +
          `VelocityDeviation="0" OffVelocity="64" Probability="1" IsEnabled="true" NoteId="${++note}" />`;
      });
      out += "</Notes>" + v("MidiKey", k) + "</KeyTrack>";
    }
    return `<MidiClip Id="${id}" Time="${num(at === null ? 0 : at)}">` + clipHead(c, at, color, 0, c.length) +
      "<Notes>" + (out ? `<KeyTracks>${out}</KeyTracks>` : "<KeyTracks />") +
      "<PerNoteEventStore><EventLists /></PerNoteEventStore><NoteProbabilityGroups /><ProbabilityGroupIdGenerator>" + v("NextId", 1) +
      "</ProbabilityGroupIdGenerator><NoteIdGenerator>" + v("NextId", note + 1) + "</NoteIdGenerator></Notes>" +
      v("BankSelectCoarse", -1) + v("BankSelectFine", -1) + v("ProgramChange", -1) + v("NoteEditorFoldInZoom", -1) +
      v("NoteEditorFoldInScroll", 0) + v("NoteEditorFoldOutZoom", 2409) + v("NoteEditorFoldOutScroll", -1553) +
      v("NoteEditorFoldScaleZoom", -1) + v("NoteEditorFoldScaleScroll", 0) + SCALE + v("IsInKey", false) +
      v("NoteSpellingPreference", 0) + v("AccidentalSpellingPreference", 3) + v("PreferFlatRootNote", false) +
      "<ExpressionGrid>" + GRID(false) + "</ExpressionGrid></MidiClip>";
  }

  const slots = (clips) => "<ClipSlotList>" + clips.map((c, i) => `<ClipSlot Id="${i}">` + v("LomId", 0) + "<ClipSlot>" +
    (c ? `<Value>${c}</Value>` : "<Value />") + "</ClipSlot>" + v("HasStop", true) + v("NeedRefreeze", true) + "</ClipSlot>").join("") + "</ClipSlotList>";

  function fillTrack(x, t, set) {
    const make = t.kind === "audio" ? audioClip : midiClip, color = t.color || 0;
    x = setValue(setValue(x, "EffectiveName", t.name), "UserName", t.name, "<Name>");
    x = setValue(x, "Color", color);
    if (t.muted) x = setValue(x, "Manual", false, "<Speaker>");
    const session = set.scenes.map((_, i) => { const c = t.session && t.session[i]; return c ? make(c, 0, null, color, set.tempo) : null; });
    let n = 0;
    x = x.replace(/<ClipSlotList>[\s\S]*?<\/ClipSlotList>/g, () => slots(n++ ? session.map(() => null) : session));
    if (n !== 2) throw new Error(`a blank track has ${n} lists of slots, not 2`);
    const song = (t.song || []).map((c, i) => make(c, i, c.at, color, set.tempo)).join("");
    if (song) x = swap(x, "<Events />", `<Events>${song}</Events>`, x.indexOf("<ArrangerAutomation>", x.indexOf("<MainSequencer>")));
    return x;
  }

  function alsSet(blank, set) {
    let s = blank.replace(/\r\n/g, "\n");
    const all = /<(AudioTrack|MidiTrack) [\s\S]*?<\/\1>\s*/g, have = { audio: [], midi: [] };
    for (const m of s.match(all) || []) have[m.startsWith("<Audio") ? "audio" : "midi"].push(m.trim());
    let next = +/<NextPointeeId Value="(\d+)"/.exec(s)[1];
    let id = Math.max(...[...s.matchAll(/<(?:Audio|Midi|Return|Group)Track Id="(\d+)"/g)].map((m) => +m[1]));
    const used = { audio: 0, midi: 0 };
    const tracks = set.tracks.map((t) => {
      let x = have[t.kind][used[t.kind]++];
      if (!x) {                                       /* a copy: what automation may point at gets numbers of its own */
        x = have[t.kind][0];
        if (!x) throw new Error(`the blank Set has no ${t.kind} track`);
        x = x.replace(/<(Audio|Midi)Track Id="\d+"/, (_, k) => `<${k}Track Id="${++id}"`)
          .replace(/<(Pointee|\w*Target|ControllerTargets\.\d+) Id="\d+"/g, (_, tag) => `<${tag} Id="${next++}"`);
      }
      return fillTrack(x, t, set);
    });
    let first = -1;
    s = s.replace(all, (_m, _k, at) => { if (first < 0) first = at; return ""; });
    s = s.slice(0, first) + tracks.join("\n") + "\n" + s.slice(first);
    s = setValue(s, "NextPointeeId", next);

    const scenes = /<Scenes>[\s\S]*?<\/Scenes>/.exec(s)[0], scene = /<Scene Id="\d+">[\s\S]*?<\/Scene>/.exec(scenes)[0];
    s = s.replace(scenes, () => "<Scenes>" + set.scenes.map((name, i) =>
      setValue(setValue(scene.replace(/Id="\d+"/, `Id="${i}"`), "Name", name), "Tempo", num(set.tempo))).join("") + "</Scenes>");

    /* the tempo: the mixer's, and the event the blank Set automates it with from before the start */
    const at = s.indexOf("<MainTrack"), main = s.slice(at, s.indexOf("</MainTrack>"));
    let m = setValue(main, "Manual", num(set.tempo), "<Tempo>");
    const target = /<Tempo>[\s\S]*?<AutomationTarget Id="(\d+)"/.exec(m)[1];
    const ev = m.indexOf(`<PointeeId Value="${target}" />`);
    if (ev >= 0) m = m.slice(0, ev) + m.slice(ev).replace(/(<FloatEvent [^>]*Value=")[^"]*"/, (_, a) => `${a}${num(set.tempo)}"`);
    return s.replace(main, () => m);
  }

  root.alsSet = alsSet;
})(globalThis);
