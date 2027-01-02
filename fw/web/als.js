// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 F8 Tracker contributors
// An Ableton Live Set (.als: gzipped XML) filled in from a blank one: tempo, tracks, scenes, and clips in both views.
// Strings in, a string out, so the page and node run the same code. Times are in beats (a quarter note: four of F8's
// steps).
//
//   alsBlank()   a blank Set of ours: one audio and one MIDI track, a scene, no returns (Live 12.1's format)
//   alsSet(blank, { tempo, volume (Main's, 1: 0 dB), tempos: [{ beat, bpm }], scenes: [name | { name, tempo }], tracks: [{ kind: "audio" | "midi",
//                   name, color, muted, plays, session: [clip | null, one a scene], song: [clip, each with its `at`] }] })
//   tempos: the changes after the start, if any
//   plays: what a MIDI track plays, so that unmuted it is heard: { drift: true }, a plain synth; { name, pads: [{ key, name, file,
//          held }] }, a Drum Rack, each pad a sound that cuts the others; { name, file, root, held }, one sound at every pitch,
//          in a Simpler. file: { path, bytes, frames, rate, gain (1: as it is) }; held: it stops with its note
//   an audio clip: { name, file: { path, bytes, frames, rate, warp: [{ sec, beat }] }, start, length }
//                  start: where in the file; warp: where its beats are, when that is not one tempo from its start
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

  const METER = '<TimeSignature><TimeSignatures><RemoteableTimeSignature Id="0">' + v("Numerator", 4) + v("Denominator", 4) + v("Time", 0) +
    "</RemoteableTimeSignature></TimeSignatures></TimeSignature>";

  /* what the two kinds of clip share, in Live's order, up to what is their own. `at`: null in a Session slot */
  function clipHead(c, at, color, start, whole) {
    const from = at === null ? 0 : at, loop = at === null;
    return v("LomId", 0) + v("LomIdView", 0) + v("CurrentStart", num(from)) + v("CurrentEnd", num(from + c.length)) +
      "<Loop>" + v("LoopStart", num(start)) + v("LoopEnd", num(start + c.length)) + v("StartRelative", 0) + v("LoopOn", loop) +
      v("OutMarker", num(loop ? start + c.length : whole)) + v("HiddenLoopStart", 0) + v("HiddenLoopEnd", num(whole)) + "</Loop>" +
      v("Name", c.name) + v("Annotation", "") + v("Color", color) + v("LaunchMode", 0) + v("LaunchQuantisation", 0) +
      METER + "<Envelopes><Envelopes /></Envelopes>" +
      "<ScrollerTimePreserver>" + v("LeftTime", 0) + v("RightTime", num(whole)) + "</ScrollerTimePreserver>" +
      "<TimeSelection>" + v("AnchorTime", 0) + v("OtherTime", 0) + "</TimeSelection>" + v("Legato", false) + v("Ram", false) +
      "<GrooveSettings>" + v("GrooveId", -1) + "</GrooveSettings>" + v("Disabled", false) + v("VelocityAmount", 0) +
      "<FollowAction>" + v("FollowTime", 4) + v("IsLinked", true) + v("LoopIterations", 1) + v("FollowActionA", 4) +
      v("FollowActionB", 0) + v("FollowChanceA", 100) + v("FollowChanceB", 0) + v("JumpIndexA", 1) + v("JumpIndexB", 1) +
      v("FollowActionEnabled", false) + "</FollowAction><Grid>" + GRID(false) + "</Grid>" + v("FreezeStart", 0) + v("FreezeEnd", 0) +
      v("IsWarped", true) + v("TakeId", 0);
  }
  /* a file, by its place beside the Set alone: a page cannot know where its download is unpacked */
  const sampleRef = (f) => "<SampleRef><FileRef>" + v("RelativePathType", 3) + v("RelativePath", f.path) + v("Path", "") + v("Type", 1) + v("LivePackName", "") + v("LivePackId", "") +
    v("OriginalFileSize", f.bytes) + v("OriginalCrc", 0) + "</FileRef>" + v("LastModDate", 0) + "<SourceContext />" + v("SampleUsageHint", 0) + v("DefaultDuration", f.frames) + v("DefaultSampleRate", f.rate) + "</SampleRef>";
  const SCALE = "<ScaleInformation>" + v("Root", 0) + v("Name", 0) + "</ScaleInformation>";

  function audioClip(c, id, at, color, tempo) {
    const f = c.file, start = c.start || 0;
    const w = f.warp || [{ sec: 0, beat: 0 }, { sec: 0.03125 * 60 / tempo, beat: 0.03125 }], z = w[w.length - 1], y = w[w.length - 2];
    const whole = z.beat + (f.frames / f.rate - z.sec) * (z.beat - y.beat) / (z.sec - y.sec);
    return `<AudioClip Id="${id}" Time="${num(at === null ? 0 : at)}">` + clipHead(c, at, color, start, whole) +
      v("IsInKey", false) + SCALE + sampleRef(f) + "<Onsets><UserOnsets />" +
      v("HasUserOnsets", false) + "</Onsets>" +
      v("WarpMode", 0) +                              /* (Beats: at its own tempo the sound is left as it is) */
      v("GranularityTones", 30) + v("GranularityTexture", 65) + v("FluctuationTexture", 25) + v("TransientResolution", 6) +
      v("TransientLoopMode", 2) + v("TransientEnvelope", 100) + v("ComplexProFormants", 100) + v("ComplexProEnvelope", 128) +
      v("Sync", true) + v("HiQ", false) + v("Fade", false) + "<Fades>" + v("FadeInLength", 0) + v("FadeOutLength", 0) +
      v("ClipFadesAreInitialized", true) + v("CrossfadeInState", 0) + v("FadeInCurveSkew", 0) + v("FadeInCurveSlope", 0) +
      v("FadeOutCurveSkew", 0) + v("FadeOutCurveSlope", 0) + v("IsDefaultFadeIn", false) + v("IsDefaultFadeOut", false) + "</Fades>" +
      v("PitchCoarse", 0) + v("PitchFine", 0) + v("SampleVolume", num(f.gain || 1)) +
      "<WarpMarkers>" + w.map((m, i) => `<WarpMarker Id="${i}" SecTime="${m.sec}" BeatTime="${m.beat}" />`).join("") +
      "</WarpMarkers><SavedWarpMarkersForStretched />" +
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
    if (t.plays) {                                    /* (the track's devices: the last list, after its sequencers') */
      const i = x.lastIndexOf("<Devices />");
      if (i < 0) throw new Error("a blank track has no list of devices");
      x = x.slice(0, i) + `<Devices>${number(item(t.plays.pads ? rack(t.plays) : t.plays.file ? simpler(t.plays) : DRIFT), set.ids)}</Devices>` + x.slice(i + 11);
    }
    if (song) x = swap(x, "<Events />", `<Events>${song}</Events>`, x.indexOf("<ArrangerAutomation>", x.indexOf("<MainSequencer>")));
    return x;
  }

  function alsSet(blank, set) {
    let s = blank.replace(/\r\n/g, "\n");
    const all = /<(AudioTrack|MidiTrack) [\s\S]*?<\/\1>\s*/g, have = { audio: [], midi: [] };
    for (const m of s.match(all) || []) have[m.startsWith("<Audio") ? "audio" : "midi"].push(m.trim());
    let next = +/<NextPointeeId Value="(\d+)"/.exec(s)[1];
    let id = Math.max(...[...s.matchAll(/<(?:Audio|Midi|Return|Group)Track Id="(\d+)"/g)].map((m) => +m[1]));
    const used = { audio: 0, midi: 0 }, ids = { get next() { return next++; } };
    set = { ...set, ids, scenes: set.scenes.map((c) => (typeof c === "string" ? { name: c } : c)) };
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
    s = s.replace(scenes, () => "<Scenes>" + set.scenes.map((c, i) => setValue(setValue(setValue(
      scene.replace(/Id="\d+"/, `Id="${i}"`), "Name", c.name), "Tempo", num(c.tempo || set.tempo)), "IsTempoEnabled", !!c.tempo)).join("") + "</Scenes>");

    /* the tempo: the mixer's, and the event the blank Set automates it with from before the start */
    const at = s.indexOf("<MainTrack"), main = s.slice(at, s.indexOf("</MainTrack>"));
    let m = setValue(main, "Manual", num(set.tempo), "<Tempo>");
    const target = /<Tempo>[\s\S]*?<AutomationTarget Id="(\d+)"/.exec(m)[1];
    const ev = m.indexOf(`<PointeeId Value="${target}" />`);
    if (ev < 0) throw new Error("the blank Set's tempo has no automation");
    if (set.volume) m = m.replace(/(<Volume><LomId Value="0" \/><Manual Value=")[^"]*"/, (_, a) => `${a}${num(set.volume)}"`);
    let bpm = set.tempo, n = 1;                       /* (a change is two events at one time: a step, not a ramp) */
    const steps = (set.tempos || []).map((c) => [bpm, bpm = c.bpm].map((b) =>
      `<FloatEvent Id="${n++}" Time="${num(c.beat)}" Value="${num(b)}" />`).join("")).join("");
    m = m.slice(0, ev) + m.slice(ev).replace(/(<FloatEvent [^>]*Value=")[^"]*" \/>/, (_, a) => `${a}${num(set.tempo)}" />${steps}`);
    return s.replace(main, () => m);
  }

  /* ---- the blank Set ----
   * Written out here from the format itself. Every id is # until number() gives it one: each is a thing automation may
   * point at, and no two may be the same. */
  const number = (x, ids) => x.replace(/ Id="#"/g, () => ` Id="${ids.next}"`);
  const box = (tag, ...in_) => `<${tag}>${in_.join("")}</${tag}>`, lom = (...tags) => tags.map((t) => `<${t} LomId="0" />`).join("");
  const target = (tag) => `<${tag} Id="#">${v("LockEnvelope", 0)}</${tag}>`, range = (tag, lo, hi) => box(tag, v("Min", lo), v("Max", hi));
  /* a setting that turns; one that picks; a switch */
  const knob = (tag, val, lo, hi) => box(tag, v("LomId", 0), v("Manual", val), range("MidiControllerRange", lo, hi), target("AutomationTarget"), target("ModulationTarget"));
  const pick = (tag, val) => box(tag, v("LomId", 0), v("Manual", val), target("AutomationTarget"));
  const flip = (tag, val) => box(tag, v("LomId", 0), v("Manual", val), target("AutomationTarget"), range("MidiCCOnOffThresholds", 64, 127));

  const device = (view, name = "") => v("LomId", 0) + v("LomIdView", 0) + v("IsExpanded", true) + v("BreakoutIsExpanded", false) + flip("On", true) +
    v("ModulationSourceCount", 0) + lom("ParametersListWrapper") + '<Pointee Id="#" />' + v("LastSelectedTimeableIndex", view) +
    v("LastSelectedClipEnvelopeIndex", 0) + "<LastPresetRef><Value /></LastPresetRef><LockedScripts />" + v("IsFolded", false) +
    v("ShouldShowPresetName", false) + v("UserName", name) + v("Annotation", "") + "<SourceContext><Value /></SourceContext>";
  const mixer = (volume, width, more) => box("Mixer", device(0), "<Sends />", flip("Speaker", true), v("SoloSink", false), v("PanMode", 0),
    knob("Pan", 0, -1, 1), knob("SplitStereoPanL", -1, -1, 1), knob("SplitStereoPanR", 1, -1, 1), knob("Volume", volume, 0.0003162277571, 1.99526238),
    v("ViewStateSessionTrackWidth", width), pick("CrossFadeState", 1), lom("SendsListWrapper"), more || "");
  const NOTHING = "<ArrangerAutomation><Events />" + box("AutomationTransformViewState", v("IsTransformPending", false), "<TimeAndValueTransforms />") + "</ArrangerAutomation>";
  const sequencer = (slots_, monitor, midi) => device(0) + (slots_ ? slots([null]) : "<ClipSlotList />") + v("MonitoringEnum", monitor) +
    v("KeepRecordMonitoringLatency", true) + (midi
    ? box("ClipTimeable", NOTHING) + box("Recorder", v("IsArmed", false), v("TakeCounter", 0)) +
      box("MidiControllers", ...Array.from({ length: 131 }, (_, i) => target("ControllerTargets." + i)))
    : box("Sample", NOTHING) + ["Volume", "Transposition", "TransientEnvelope", "GrainSize", "Flux", "SampleOffset", "ComplexProFormants", "ComplexProEnvelope"]
      .map((n) => target(n + "ModulationTarget")).join("") + v("PitchViewScrollPosition", -1073741824) + v("SampleOffsetModulationScrollPosition", -1073741824) +
      box("Recorder", v("IsArmed", false), v("TakeCounter", 1)));
  const route = (tag, to, upper, lower) => box(tag, v("Target", to), v("UpperDisplayString", upper), v("LowerDisplayString", lower),
    box("MpeSettings", v("ZoneType", 0), v("FirstNoteChannel", 1), v("LastNoteChannel", 15)));
  const chain = (out, lane, ...in_) => box("DeviceChain",
    box("AutomationLanes", box("AutomationLanes", '<AutomationLane Id="0">', v("SelectedDevice", lane), v("SelectedEnvelope", lane ? 4 : 0),
      v("IsContentSelectedInDocument", false), v("LaneHeight", 68), "</AutomationLane>"), v("AreAdditionalAutomationLanesFolded", false)),
    box("ClipEnvelopeChooserViewState", v("SelectedDevice", 0), v("SelectedEnvelope", 0), v("PreferModulationVisible", false)),
    route("AudioInputRouting", "AudioIn/External/S0", "Ext. In", "1/2"), route("MidiInputRouting", "MidiIn/External.All/-1", "Ext: All Ins", ""),
    out ? route("AudioOutputRouting", "AudioOut/Main", "Master", "") : route("AudioOutputRouting", "AudioOut/External/S0", "Ext. Out", "1/2"),
    route("MidiOutputRouting", "MidiOut/None", "None", ""), ...in_, box("DeviceChain", "<Devices />", "<SignalModulations />"));
  const track = (tag, id, name, color, envelopes, unfolded, ...in_) => `<${tag}${id === null ? "" : ` Id="${id}"`} SelectedToolPanel="7" SelectedTransformationName="" SelectedGeneratorName="">` +
    v("LomId", 0) + v("LomIdView", 0) + v("IsContentSelectedInDocument", false) + v("PreferredContentViewMode", 0) +
    box("TrackDelay", v("Value", 0), v("IsValueSampleBased", false)) +
    box("Name", v("EffectiveName", name), v("UserName", ""), v("Annotation", ""), v("MemorizedFirstClipName", "")) + v("Color", color) +
    box("AutomationEnvelopes", envelopes || "<Envelopes />") + v("TrackGroupId", -1) + v("TrackUnfolded", unfolded) +
    lom("DevicesListWrapper", "ClipSlotsListWrapper") + v("ViewData", "{}") + box("TakeLanes", "<TakeLanes />", v("AreTakeLanesFolded", true)) +
    v("LinkedTrackGroupId", -1) + in_.join("") + `</${tag}>`;
  const FREEZE = v("SavedPlayingSlot", -1) + v("SavedPlayingOffset", 0) + v("Freeze", false) + v("NeedArrangerRefreeze", true) + v("PostProcessFreezeClips", 0);
  const lanes = (tag, ...types) => box(tag, ...types.map(([type, small], i) => `<MidiEditorLaneModel Id="${i}">${v("Type", type)}${v("Size", 41)}${v("IsMinimized", small)}</MidiEditorLaneModel>`));
  const envelope = (id, tag, val) => `<AutomationEnvelope Id="${id}"><EnvelopeTarget>${v("PointeeId", "@" + tag)}</EnvelopeTarget><Automation><Events>` +
    `<${id ? "Float" : "Enum"}Event Id="0" Time="-63072000" Value="${val}" /></Events>` +
    box("AutomationTransformViewState", v("IsTransformPending", false), "<TimeAndValueTransforms />") + "</Automation></AutomationEnvelope>";

  function alsBlank() {
    let n = 1;
    const ids = { get next() { return n++; } };
    let s = v("OverwriteProtectionNumber", 3072) + v("LomId", 0) + v("LomIdView", 0) + box("Tracks",
      track("AudioTrack", 1, "1-Audio", 0, "", true, FREEZE, chain(true, 0, mixer(1, 93), box("MainSequencer", sequencer(true, 2, false)), box("FreezeSequencer", sequencer(true, 1, false)))),
      track("MidiTrack", 2, "2-MIDI", 0, "", true, FREEZE, chain(true, 0, mixer(1, 93), box("MainSequencer", sequencer(true, 1, true)), box("FreezeSequencer", sequencer(true, 1, false))),
        v("ReWireDeviceMidiTargetId", 0), v("PitchbendRange", 96), v("IsTuned", true), v("ControllerLayoutRemoteable", 0),
        box("ControllerLayoutCustomization", v("PitchClassSource", 0), v("OctaveSource", 2), v("KeyNoteTarget", 60), v("StepSize", 1), v("OctaveEvery", 12), v("AllowedKeys", 0), v("FillerKeysMapTo", 0)))) +
      track("MainTrack", null, "Main", 4, box("Envelopes", envelope(0, "TimeSignature", 201), envelope(1, "Tempo", 120)), false, chain(false, 1,
        mixer(1, 103, knob("Tempo", 120, 60, 200) + pick("TimeSignature", 201) + knob("GlobalGrooveAmount", 0, 0, 131.25) + knob("CrossFade", 0, -1, 1) +
          v("TempoAutomationViewBottom", 60) + v("TempoAutomationViewTop", 200)), box("FreezeSequencer", '<AudioSequencer Id="0">', sequencer(false, 1, false), "</AudioSequencer>"))) +
      track("PreHearTrack", null, "Master", -1, "", false, chain(false, 0, mixer(0.5012149811, 74))) + "<SendsPre />" +
      box("Scenes", '<Scene Id="0">', box("FollowAction", v("FollowTime", 4), v("IsLinked", true), v("LoopIterations", 1), v("FollowActionA", 4), v("FollowActionB", 0),
        v("FollowChanceA", 100), v("FollowChanceB", 0), v("JumpIndexA", 0), v("JumpIndexB", 0), v("FollowActionEnabled", false)),
        v("Name", ""), v("Annotation", ""), v("Color", -1), v("Tempo", 120), v("IsTempoEnabled", false), v("TimeSignatureId", 201), v("IsTimeSignatureEnabled", false), v("LomId", 0),
        lom("ClipSlotsListWrapper"), "</Scene>") +
      box("Transport", v("PhaseNudgeTempo", 10), v("LoopOn", false), v("LoopStart", 0), v("LoopLength", 16), v("LoopIsSongStart", false), v("CurrentTime", 0), v("PunchIn", false),
        v("PunchOut", false), v("MetronomeTickDuration", 0), v("DrawMode", false)) + '<SessionScrollPos X="0" Y="0" /><SignalModulations />' + v("GlobalQuantisation", 4) + v("AutoQuantisation", 0) +
      box("Grid", GRID(false)) + SCALE + v("InKey", false) + v("SmpteFormat", 0) + box("TimeSelection", v("AnchorTime", 0), v("OtherTime", 0)) +
      box("SequencerNavigator", box("BeatTimeHelper", v("CurrentZoom", 0.25)), '<ScrollerPos X="0" Y="0" /><ClientSize X="745" Y="490" />') + v("IsContentSplitterOpen", true) +
      v("IsExpressionSplitterOpen", true) + lanes("ExpressionLanes", [5, true], [0, false], [1, false], [2, true], [3, true]) + lanes("ContentLanes", [2, false], [4, true], [3, true]) +
      v("ViewStateFxSlotCount", 4) + v("ViewStateSessionMixerVolumeSectionHeight", 120) + v("ViewStateArrangerMixerVolumeSectionHeight", 120) + v("ShouldSceneTempoAndTimeSignatureBeVisible", false) +
      v("WaveformVerticalZoomFactor", 1) + v("IsWaveformVerticalZoomActive", true) + "<Locators><Locators /></Locators><DetailClipKeyMidis />" +
      lom("TracksListWrapper", "VisibleTracksListWrapper", "ReturnTracksListWrapper", "ScenesListWrapper", "CuePointsListWrapper") + v("SelectedDocumentViewInMainWindow", 0) + v("Annotation", "") +
      v("SoloOrPflSavedValue", true) + v("SoloInPlace", true) + v("CrossfadeCurve", 2) + v("LatencyCompensation", 2) + v("HighlightedTrackIndex", 0) +
      box("GroovePool", v("LomId", 0), "<Grooves />", v("DefaultGrooveId", -1)) + v("AutomationMode", false) + v("SnapAutomationToGrid", true) + v("ArrangementOverdub", false) + v("ColorSequenceIndex", 0) +
      box("AutoColorPickerForPlayerAndGroupTracks", v("NextColorIndex", 0)) + box("AutoColorPickerForReturnAndMainTracks", v("NextColorIndex", 16)) + v("ViewData", "{}") +
      v("ResetNonautomatedMidiControllersOnClipStarts", true) + v("MidiFoldIn", false) + v("MidiFoldMode", -99) + v("MultiClipFocusMode", false) + v("MultiClipLoopBarHeight", 0) + v("MidiPrelisten", false) +
      "<LinkedTrackGroups />" + v("NoteSpellingPreference", 0) + v("AccidentalSpellingPreference", 3) + v("PreferFlatRootNote", false) + v("UseWarperLegacyHiQMode", false) +
      '<VideoWindowRect Top="-2147483648" Left="-2147483648" Bottom="-2147483648" Right="-2147483648" />' + v("ShowVideoWindow", true) + "<TuningSystems />" + v("TrackHeaderWidth", 93) +
      v("ViewStateMainWindowClipDetailOpen", false) + v("ViewStateMainWindowHiddenOtherDocViewTypeClipDetailOpen", false) + v("ViewStateMainWindowHiddenOtherDocViewTypeDeviceDetailOpen", true) +
      v("ViewStateMainWindowDeviceDetailOpen", true) + v("ViewStateSecondWindowClipDetailOpen", true) + v("ViewStateSecondWindowDeviceDetailOpen", false) + box("ViewStates",
        ...["MixerInArrangement:0", "ArrangerMixerIO:1", "ArrangerMixerSends:1", "ArrangerMixerReturns:1", "ArrangerMixerVolume:1", "ArrangerMixerTrackOptions:0", "ArrangerMixerCrossFade:0",
          "ArrangerMixerTrackPerformanceImpactMeter:0", "MixerInSession:1", "SessionIO:1", "SessionSends:1", "SessionReturns:1", "SessionVolume:1", "SessionTrackOptions:0", "SessionCrossFade:0",
          "SessionTrackPerformanceImpactMeter:0", "SessionShowOverView:0", "ArrangerIO:1", "ArrangerReturns:1", "ArrangerVolume:1", "ArrangerTrackOptions:0", "ArrangerShowOverView:1"]
          .map((x) => v(...x.split(":"))));
    s = number(s, ids);
    const main = s.slice(s.indexOf("<MainTrack"));    /* (the tempo's and the meter's automation: what they point at) */
    s = s.replace(/@(\w+)/g, (_, tag) => new RegExp(`<${tag}>.*?<AutomationTarget Id="(\\d+)"`).exec(main)[1]);
    return '<?xml version="1.0" encoding="UTF-8"?>\n<Ableton MajorVersion="5" MinorVersion="12.0_12117" SchemaChangeCount="10" Creator="F8 Tracker" Revision="">' +
      box("LiveSet", v("NextPointeeId", n), s) + "</Ableton>\n";
  }

  /* Drift, plain: a saw through a low-pass that opens with the note (Ableton's Set for Live Intro plays it too) */
  const mod1 = (tag, val) => knob(tag, val, -1, 1), unit = (tag, val) => knob(tag, val, 0, 1), gain = (tag, val) => knob(tag, val, 0, 1.99526799);
  const env = (k, a, d, r_, sus) => knob(k + "_Attack", a, 0, 60) + knob(k + "_Decay", d, 0.004999999888, 60) + knob(k + "_Release", r_, 0.009999999776, 60) + unit(k + "_Sustain", sus);
  const lfo = (k, rate) => knob(k + "_Rate", rate, 0.1700000018, 1700) + knob(k + "_Ratio", 1, 0.25, 16) + knob(k + "_Time", 1, 0.1000000015, 60) + knob(k + "_SyncedRate", 15, 0, 21);
  const DRIFT = box("Drift", device(0), v("OverwriteProtectionNumber", 3072), knob("Filter_Frequency", 2400, 19.9999981, 19999.9961), knob("Filter_Resonance", 0.1, 0, 1.00999999),
    pick("Filter_Type", 0), knob("Filter_HiPassFrequency", 9.99999905, 9.99999905, 20479.998), unit("Filter_Tracking", 0.5), mod1("Filter_ModAmount1", 0.3), mod1("Filter_ModAmount2", 0),
    v("Filter_ModSource1", 1), v("Filter_ModSource2", 6), flip("Filter_OscillatorThrough1", true), flip("Filter_OscillatorThrough2", true), flip("Filter_NoiseThrough", true),
    pick("Lfo_Mode", 0), lfo("Lfo", 0.5), unit("Lfo_Amount", 1), pick("Lfo_Shape", 0), v("Lfo_ModSource", 5), mod1("Lfo_ModAmount", 0), flip("Lfo_Retrigger", false),
    pick("Oscillator1_Type", 4), unit("Oscillator1_Shape", 0), knob("Oscillator1_Transpose", 0, -2, 3), v("Oscillator1_ShapeModSource", 7), mod1("Oscillator1_ShapeMod", 0),
    pick("Oscillator2_Type", 0), knob("Oscillator2_Detune", 0, -7, 7), knob("Oscillator2_Transpose", 0, -3, 2), v("PitchModulation_Source1", 1), v("PitchModulation_Source2", 2),
    mod1("PitchModulation_Amount1", 0), mod1("PitchModulation_Amount2", 0), gain("Mixer_OscillatorGain1", 0.5), gain("Mixer_OscillatorGain2", 0.25), flip("Mixer_OscillatorOn1", true),
    flip("Mixer_OscillatorOn2", true), gain("Mixer_NoiseLevel", 0), flip("Mixer_NoiseOn", false), env("Envelope1", 0.001, 0.5, 0.2, 0.7), env("Envelope2", 0.001, 0.4, 0.2, 0.3),
    pick("CyclingEnvelope_Mode", 0), lfo("CyclingEnvelope", 5), unit("CyclingEnvelope_MidPoint", 0.5), unit("CyclingEnvelope_Hold", 0), v("ModulationMatrix_Source1", 5),
    v("ModulationMatrix_Source2", 4), v("ModulationMatrix_Source3", 6), mod1("ModulationMatrix_Amount1", 0), mod1("ModulationMatrix_Amount2", 0), mod1("ModulationMatrix_Amount3", 0),
    v("ModulationMatrix_Target1", 0), v("ModulationMatrix_Target2", 0), v("ModulationMatrix_Target3", 0), unit("Global_VolVelMod", 0.5), flip("Global_ResetOscillatorPhase", false),
    pick("Global_Envelope2Mode", 0), v("Global_VoiceMode", 0), unit("Global_PolyVoiceDepth", 0), unit("Global_StereoVoiceDepth", 0.1), unit("Global_UnisonVoiceDepth", 0.05),
    unit("Global_MonoVoiceDepth", 0), v("Global_PitchBendRange", 2), v("Global_SerialNumber", 1), unit("Global_DriftDepth", 0.05), v("Global_VoiceCount", 4), flip("Global_Legato", false),
    flip("Global_NotePitchBend", true), knob("Global_Glide", 0, 0, 2), unit("Global_Volume", 0.5), knob("Global_Transpose", 0, -48, 48));

  /* a list's item: its first tag with an Id, which Live wants of each */
  const item = (x, id = 0) => x.replace(/^<([\w.]+)/, (m) => `${m} Id="${id}"`);
  const LEVEL = 0.0003162277571, times = (n, fn) => Array.from({ length: n }, (_, i) => fn(i)).join("");

  /* Simpler with one file in it, one shot: to its end, or its note's when held, and a new note cuts the last, as on an F8
   * track. `root`: the note that plays it as it is. Its filter and the rest are off. The velocity: an F8 voice's level goes
   * with it. Live's VOL < VEL turns a note up as well as down, 127 by 5.7 dB at 25%, so the volume takes that back */
  function simpler({ name, file: f, root: key, held }) {
    const last = f.frames - 1, dst = (tag, more = "") => box(tag, ...[0, 1].map((i) => box("ModConnections." + i, v("Amount", 0), v("Connection", 0))), more);
    const off = (tag) => box(tag, flip("IsOn", false), "<Slot><Value /></Slot>"), zone = (tag, lo) => box(tag, v("Min", lo), v("Max", 127), v("CrossfadeMin", lo), v("CrossfadeMax", 127));
    const loop = (tag, mode) => box(tag, v("Start", 0), v("End", last), v("Mode", mode), v("Crossfade", 0), v("Detune", 0));
    const level = (tag, val) => knob(tag, val, LEVEL, 1), slope = (tag, val) => knob(tag, val, -1, 1), ms = (tag, val, lo, hi) => knob(tag, val, lo, hi);
    const part = box("MultiSamplePart", v("LomId", 0), v("Name", name), v("Selection", true), v("IsActive", true), v("Solo", false), zone("KeyRange", 0), zone("VelocityRange", 1),
      zone("SelectorRange", 0), v("RootKey", key), v("Detune", 0), v("TuneScale", 100), v("Panorama", 0), v("Volume", 1), v("Link", false), v("SampleStart", 0), v("SampleEnd", last),
      loop("SustainLoop", 0), loop("ReleaseLoop", 3), sampleRef(f), v("SlicingThreshold", 100), v("SlicingBeatGrid", 4), v("SlicingRegions", 8), v("SlicingStyle", 0),
      box("SampleWarpProperties", '<WarpMarkers><WarpMarker Id="0" SecTime="0" BeatTime="0" /><WarpMarker Id="1" SecTime="0.5" BeatTime="1" /></WarpMarkers>', v("WarpMode", 0),
        v("GranularityTones", 30), v("GranularityTexture", 65), v("FluctuationTexture", 25), v("ComplexProFormants", 100), v("ComplexProEnvelope", 128), v("TransientResolution", 6),
        v("TransientLoopMode", 2), v("TransientEnvelope", 100), v("IsWarped", false), box("Onsets", "<UserOnsets />", v("HasUserOnsets", false)), METER, box("BeatGrid", GRID(false))),
      "<InitialSlicePointsFromOnsets /><SlicePoints /><ManualSlicePoints /><BeatSlicePoints /><RegionSlicePoints />", v("UseDynamicBeatSlices", true), v("UseDynamicRegionSlices", true),
      v("AreSlicesFromOnsetsEditable", true));
    return box("OriginalSimpler", device(0, name), v("OverwriteProtectionNumber", 3072),
      box("Player", box("MultiSampleMap", box("SampleParts", item(part).replace(">", ' InitUpdateAreSlicesFromOnsetsEditableAfterRead="false" HasImportedSlicePoints="false" NeedsAnalysisData="false">')), v("LoadInRam", false), v("LayerCrossfade", 0), "<SourceContext />", v("RoundRobin", false), v("RoundRobinMode", 0),
        v("RoundRobinResetPeriod", 0), v("RoundRobinRandomSeed", 1)),
        box("LoopModulators", v("IsModulated", true), unit("SampleStart", 0), unit("SampleLength", 1), flip("LoopOn", false), unit("LoopLength", 1), unit("LoopFade", 0)),
        flip("Reverse", false), flip("Snap", false), knob("SampleSelector", 0, 0, 127), off("SubOsc"), v("InterpolationMode", 3), v("UseConstPowCrossfade", true)),
      box("Pitch", knob("TransposeKey", 0, -48, 48), knob("TransposeFine", 0, -50, 50), unit("PitchLfoAmount", 0), box("Envelope", flip("IsOn", false), "<Slot><Value /></Slot>"), v("ScrollPosition", -1073741824)),
      off("Filter"), off("Shaper"),
      box("VolumeAndPan", knob("Volume", num(20 * Math.log10(f.gain || 1) - 5.7), -36, 36), unit("VolumeVelScale", 0.25), slope("VolumeKeyScale", 0), unit("VolumeLfoAmount", 0), slope("Panorama", 0), slope("PanoramaKeyScale", 0),
        unit("PanoramaRnd", 0), unit("PanoramaLfoAmount", 0),
        box("Envelope", ms("AttackTime", 0.1000000015, 0.1000000015, 20000), level("AttackLevel", LEVEL), slope("AttackSlope", 0), ms("DecayTime", 600, 1, 60000), level("DecayLevel", 1), slope("DecaySlope", 1),
          level("SustainLevel", 1), ms("ReleaseTime", 10, 1, 60000), level("ReleaseLevel", LEVEL), slope("ReleaseSlope", 1), pick("LoopMode", 0), ms("LoopTime", 100, 0.200000003, 20000), knob("RepeatTime", 3, 0, 14),
          knob("TimeVelScale", 0, -100, 100), v("CurrentOverlay", 0)),
        box("OneShotEnvelope", ms("FadeInTime", 0, 0, 2000), pick("SustainMode", held ? 1 : 0), ms("FadeOutTime", held ? 5 : 0, 0, 2000))),
      off("AuxEnv"), off("Lfo"), off("AuxLfos.0"), off("AuxLfos.1"), dst("KeyDst"), dst("VelDst"), dst("RelVelDst"), times(6, (i) => dst("MidiCtrl." + i, v("Feedback", 0))),
      box("Globals", v("NumVoices", 0), v("NumVoicesEnvTimeControl", false), v("RetriggerMode", true), v("ModulationResolution", 2), knob("SpreadAmount", 0, 0, 100), knob("KeyZoneShift", 0, -48, 48),
        pick("PortamentoMode", 0), knob("PortamentoTime", 50, 0.1000000015, 10000), v("PitchBendRange", 5), v("MpePitchBendRange", 48), v("ScrollPosition", 0),
        box("EnvScale", knob("EnvTime", 0, -100, 100), knob("EnvTimeKeyScale", 0, -100, 100), flip("EnvTimeIncludeAttack", true)), v("IsSimpler", true), v("PlaybackMode", 1), v("LegacyMode", false)),
      box("ViewSettings", v("SelectedPage", 0), v("ZoneEditorVisible", false), v("Seconds", false), v("SelectedSampleChannel", 0), v("VerticalSampleZoom", 1), v("IsAutoSelectEnabled", false), v("SimplerBreakoutVisible", false)),
      box("SimplerSlicing", v("PlaybackMode", 0)));
  }

  /* a Drum Rack: a chain a pad, all in one choke group, as an F8 track plays one sound at a time */
  function rack({ name, pads }) {
    const pad = (p, i) => item(box("DrumBranch", v("LomId", 0), box("Name", v("EffectiveName", p.name), v("UserName", p.name), v("Annotation", ""), v("MemorizedFirstClipName", "")), v("IsSelected", !i),
      box("DeviceChain", item(box("MidiToAudioDeviceChain", box("Devices", item(simpler({ ...p, root: 60 }))), "<SignalModulations />"))),
      box("BranchSelectorRange", v("Min", 0), v("Max", 0), v("CrossfadeMin", 0), v("CrossfadeMax", 0)), v("IsSoloed", false), v("SessionViewBranchWidth", 55), v("IsHighlightedInSessionView", false),
      "<SourceContext><Value /></SourceContext>", v("Color", 0), v("AutoColored", true), v("AutoColorScheme", 0), v("SoloActivatedInSessionMixer", false), lom("DevicesListWrapper"),
      box("MixerDevice", device(0), v("OverwriteProtectionNumber", 3072), flip("Speaker", true), knob("Volume", 1, LEVEL, 1.99526238), knob("Panorama", 0, -1, 1), "<SendInfos />",
        box("RoutingHelper", route("Routable", "AudioOut/None", "No Output", ""), v("TargetEnum", 0)), lom("SendsListWrapper")),
      box("BranchInfo", v("ReceivingNote", 128 - p.key), v("SendingNote", 60), v("ChokeGroup", 1))), i);       /* (Live counts a pad's note from the top) */
    const all = (tag, fn) => times(16, (i) => fn(`${tag}.${i}`, i));
    return box("DrumGroupDevice", device(0, name), v("OverwriteProtectionNumber", 3072), box("Branches", pads.map(pad).join("")), v("IsBranchesListVisible", false), v("IsReturnBranchesListVisible", false),
      v("IsRangesEditorVisible", false), v("AreDevicesVisible", true), v("NumVisibleMacroControls", 8), all("MacroControls", (k) => knob(k, 0, 0, 127)), all("MacroDisplayNames", (k, i) => v(k, "Macro " + (i + 1))),
      all("MacroDefaults", (k) => v(k, -1)), all("MacroAnnotations", (k) => v(k, "")), all("ForceDisplayGenericValue", (k) => v(k, false)), v("AreMacroControlsVisible", false), v("IsAutoSelectEnabled", false),
      knob("ChainSelector", 0, 0, 127), v("ChainSelectorRelativePosition", -1073741824), v("ViewsToRestoreWhenUnfolding", 0), "<ReturnBranches />", v("BranchesSplitterProportion", 0.5), v("ShowBranchesInSessionMixer", false),
      all("MacroColor", (k) => v(k, -1)), v("LockId", 1001), v("LockSeal", -1413080392), lom("ChainsListWrapper", "ReturnChainsListWrapper"), box("MacroVariations", "<MacroSnapshots />"),
      all("ExcludeMacroFromRandomization", (k) => v(k, false)), all("ExcludeMacroFromSnapshots", (k) => v(k, false)), v("AreMacroVariationsControlsVisible", false), v("ChainSelectorFilterMidiCtrl", false),
      v("RangeTypeIndex", 1), v("ShowsZonesInsteadOfNoteNames", true), v("IsMidiSectionVisible", false), v("AreSendsVisible", false), v("ArePadsVisible", true), v("PadScrollPosition", 19),
      lom("DrumPadsListWrapper", "VisibleDrumPadsListWrapper"));
  }

  root.alsBlank = alsBlank;
  root.alsSet = alsSet;
})(globalThis);
