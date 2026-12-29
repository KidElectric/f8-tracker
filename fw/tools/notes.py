# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 F8 Tracker contributors
"""A version's section of CHANGELOG.md, for its GitHub release (.github/workflows/release.yml).
   python3 fw/tools/notes.py 0.1.7        (an error when the version has no section, or an empty one)"""
import re
import sys
from pathlib import Path

LOG = Path(__file__).resolve().parents[2] / "CHANGELOG.md"


def notes(version, text):
    m = re.search(r"^## " + re.escape(version) + r"(?: [^\n]*)?\n(.*?)(?=^## |\Z)", text, re.S | re.M)
    if not m or not m.group(1).strip():
        raise SystemExit(f"CHANGELOG.md has no section for {version}")
    return m.group(1).strip() + "\n\n[All versions](https://github.com/KidElectric/f8-tracker/blob/main/CHANGELOG.md)\n"


if __name__ == "__main__":
    print(notes(sys.argv[1], LOG.read_text()), end="")
