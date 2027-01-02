#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 F8 Tracker contributors
"""Check a Live Set against the schema Live ships for its version, and for what makes one refuse to open.

    python3 -I fw/tools/als_check.py SET.als [...]        (LIVE=/Applications/Ableton....app to name another Live)

It passes Ableton's own Sets. A pass says the Set is well formed, not that Live opens it."""
import collections, glob, gzip, os, re, sys, wave
import xml.etree.ElementTree as ET

def app():
    return os.environ.get("LIVE") or sorted(glob.glob("/Applications/Ableton Live*.app"))[-1]

def schema(minor):
    f = os.path.join(app(), "Contents/App-Resources/Schema", minor + ".txt")
    return {c.tag: {x.tag: x.get("Class", "") for x in c} for c in ET.parse(f).getroot()}

def check(path, whole=True):
    bad, root = [], ET.fromstring(gzip.open(path).read())
    sch = schema(root.get("MinorVersion"))
    def walk(e, cls, where):
        where = f"{where}/{e.tag}"
        known = sch.get(cls)
        if known:
            for n in list(e.attrib) + [c.tag for c in e]:
                if n not in known and n not in ("Id", "Value") and not n.startswith("ControllerTargets."):
                    bad.append(f"{where}: {cls} has no {n}")
            for n, c in collections.Counter(c.tag for c in e).items():
                if c > 1 and n in known: bad.append(f"{where}: {c} of {n}")
            if cls in ("AudioClip", "MidiClip", "SampleRef", "FileRef", "Loop", "MidiNoteEvent", "WarpMarker"):
                for n in known:
                    if cls == "MidiNoteEvent" and n in ("VelocityDeviation", "OffVelocity", "Probability", "IsEnabled"): continue   # (defaults)
                    if n not in e.attrib and e.find(n) is None and not n.startswith("KeyMidi"): bad.append(f"{where}: {cls} without {n}")
        elif e is not root:                              # a list or a slot: Live refuses a Set when "Not all list members have Ids"
            for c in e:                                  # (but for the small ones with their fields in attributes: notes, slices)
                if c.tag in sch and "Id" not in c.attrib and not any(a in sch[c.tag] for a in c.attrib): bad.append(f"{where}: a {c.tag} with no Id")
        for c in e:
            if c.tag == "NoteAlgorithms": continue       # (the MIDI tools' settings: Ableton's own blank Set differs there)
            k = (known or {}).get(c.tag, "")             # a field of a class; or a list or a slot, whose items are named by theirs
            walk(c, k if k in sch else "" if known else c.tag, where)
    walk(root, root.tag, "")
    live = root.find("LiveSet")
    ids = collections.Counter(e.get("Id") for e in root.iter() if re.fullmatch(r"Pointee|\w*Target|ControllerTargets\.\d+", e.tag) and e.get("Id"))
    bad += [f"pointee {i} stands {n} times" for i, n in ids.items() if n > 1]
    bad += [f"PointeeId {e.get('Value')} points at nothing" for e in root.iter("PointeeId") if e.get("Value") not in ids]
    if max(map(int, ids)) >= int(live.find("NextPointeeId").get("Value")): bad.append("NextPointeeId is taken")
    tracks = [t for t in live.find("Tracks")]
    if len({t.get("Id") for t in tracks}) != len(tracks): bad.append("two tracks of one Id")
    scenes, returns = len(live.find("Scenes")), sum(t.tag == "ReturnTrack" for t in tracks)
    for t in tracks:
        name = t.find("Name/EffectiveName").get("Value")
        for s in t.iter("ClipSlotList"):
            if len(s) not in (0, scenes): bad.append(f"{name}: {len(s)} slots, {scenes} scenes")
        n = len(t.find("DeviceChain/Mixer/Sends"))
        if n != returns: bad.append(f"{name}: {n} sends, {returns} returns")
        for ev in t.iter("Events"):
            clips = [c for c in ev if c.tag in ("AudioClip", "MidiClip")]
            for a, b in zip(clips, clips[1:]):
                if float(b.get("Time")) < float(a.find("CurrentEnd").get("Value")) - 1e-6: bad.append(f"{name}: clips overlap at {b.get('Time')}")
    for c in root.iter("MidiClip"):
        n = [int(e.get("NoteId")) for e in c.iter("MidiNoteEvent")]
        if len(set(n)) != len(n): bad.append("a clip with two notes of one NoteId")
        if n and max(n) >= int(c.find("Notes/NoteIdGenerator/NextId").get("Value")): bad.append("a clip whose NextId is taken")
    refs = [(f, int(r.find("DefaultDuration").get("Value")), r) for r in root.iter("SampleRef") for f in r.iter("FileRef") if f.find("RelativePathType").get("Value") == "3"]
    files = {f.find("RelativePath").get("Value") for f, _, _ in refs}          # (the clips' and the Simplers')
    for f, n, _ in refs:
        p = os.path.join(os.path.dirname(path), f.find("RelativePath").get("Value"))
        if os.path.isfile(p) and p.endswith(".wav"):
            with wave.open(p) as w:
                if w.getnframes() != n: bad.append(f"{os.path.basename(p)} has {w.getnframes()} frames, the Set says {n}")
    for m in root.iter("MultiSamplePart"):
        if float(m.find("SampleEnd").get("Value")) >= int(m.find("SampleRef/DefaultDuration").get("Value")): bad.append(f"{m.find('Name').get('Value')}: a sample that ends after its file")
    pads = 0
    for t in tracks:                                     # a track that plays a Drum Rack: a pad for each of its notes (a pad's note: from the top)
        for d in t.findall("DeviceChain/DeviceChain/Devices/DrumGroupDevice"):
            on = [int(b.find("BranchInfo/ReceivingNote").get("Value")) for b in d.find("Branches")]
            pads += len(on)
            if len(set(on)) != len(on): bad.append("two pads on one note")
            keys = {int(k.get("Value")) for k in t.iter("MidiKey")}
            if root.get("Creator") == "F8 Tracker" and keys - {128 - n for n in on}: bad.append(f"{t.find('Name/EffectiveName').get('Value')}: no pad for {sorted(keys - {128 - n for n in on})}")
    bad += [f"no file {f}" for f in sorted(files) if not os.path.isfile(os.path.join(os.path.dirname(path), f))]
    kinds = collections.Counter(t.tag for t in tracks)
    print(f"{'ok  ' if not bad else 'FAIL'} {os.path.basename(path)}: {root.get('MinorVersion')}, {dict(kinds)}, {scenes} scenes, "
          f"{sum(1 for _ in root.iter('AudioClip'))} audio and {sum(1 for _ in root.iter('MidiClip'))} MIDI clips, {pads} pads, {len(files)} files beside it")
    for b, n in collections.Counter(bad).most_common(12): print(f"     {n} x {b}")
    return not bad

if __name__ == "__main__":
    if len(sys.argv) < 2: sys.exit(__doc__)
    sys.exit(0 if all([check(p) for p in sys.argv[1:]]) else 1)
