#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 F8 Tracker contributors
"""fw/core/store/demo_song.h: the demo song a power-on with no project saved opens (save.c's save_demo).

    python3 -I fw/tools/gen_demo.py [FILE.f8prj]      (default: fw/demo/CHORD-MODE.f8prj)

FILE is a project as the page's PROJECTS tab downloads it: hdr_t in a 256-byte page, then the stream (save.c). It must
use no sample of the user bank (save_test checks): those are not in the firmware.
"""
import struct
import sys
import zlib
from pathlib import Path

FW = Path(__file__).resolve().parents[1]
src = Path(sys.argv[1]) if len(sys.argv) > 1 else FW / "demo" / "CHORD-MODE.f8prj"
d = src.read_bytes()
magic, fmt, _slot, rev, _was, _seq, n, crc, _layout = struct.unpack_from("<4s4B4I", d)
s = d[256:256 + n]
if magic != b"FM8P" or fmt != 15 or len(s) != n or zlib.crc32(s) != crc:
    raise SystemExit(f"gen_demo: {src} is not a whole FORMAT 15 project")
rows = ["    " + " ".join(f"{b}," for b in s[i:i + 24]) for i in range(0, n, 24)]
out = FW / "core" / "store" / "demo_song.h"
out.write_text(f"""/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* made by fw/tools/gen_demo.py from fw/demo/{src.name}: do not edit */
#define DEMO_REVISION {rev or 1}
static const uint8_t DEMO_SONG[{n}] = {{
""" + "\n".join(rows) + "\n};\n", encoding="utf-8")
print(f"{out}  {n} B, revision {rev or 1}")
