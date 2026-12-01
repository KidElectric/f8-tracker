#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 FM-8 contributors
"""F8 Tracker's one page (PLAN.md, F8 TRACKER, step 5): fw/web/page.html with the install page and the emulator's
one-file page written in, each a tab of its own (INSTALL, EMULATOR), and the SAMPLES page (fw/web/samples.html with
xfer.js and bank.js written in: it needs no build). A page not built yet is a tab that says how to build it. The same inputs give the same page, byte for byte.

  python3 -I fw/tools/make_page.py              the dev page:     build/fw/f8tracker.html, from build/fw/install.html
                                                and build/fw/web/emulator.html
  python3 -I fw/tools/make_page.py --release    the release page: dist/f8tracker.html, from dist/firmware/install.html
                                                and dist/emulator/emulator.html

fw/tools/build.py and emulator/build.py call make() after their own page, so the last build leaves it current.
"""
import base64
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TEMPLATE = ROOT / "fw" / "web" / "page.html"


def inputs(release):
    if release:
        return ROOT / "dist" / "firmware" / "install.html", ROOT / "dist" / "emulator" / "emulator.html", \
            ROOT / "dist" / "f8tracker.html"
    return ROOT / "build" / "fw" / "install.html", ROOT / "build" / "fw" / "web" / "emulator.html", \
        ROOT / "build" / "fw" / "f8tracker.html"


def samples_page():
    """fw/web/samples.html with the scripts it loads from beside it (xfer.js, bank.js) written in: one file"""
    web = ROOT / "fw" / "web"
    html = (web / "samples.html").read_text(encoding="utf-8")
    for js in ("xfer.js", "bank.js"):
        tag = f'<script src="{js}"></script>'
        if html.count(tag) != 1:
            raise SystemExit(f"make_page: samples.html needs {tag} once")
        code = (web / js).read_text(encoding="utf-8")
        if "</script" in code.lower():
            raise SystemExit(f"make_page: {js} would end its script early")
        html = html.replace(tag, f"<script>\n{code}</script>")
    return html


def make(release=False, version="", build=""):
    install, emulator, out = inputs(release)
    html = TEMPLATE.read_text(encoding="utf-8")
    for mark in ("/*META*/", "/*PAGES*/"):
        if html.count(mark) != 1:
            raise SystemExit(f"make_page: page.html needs {mark} once")
    pages = {}
    pages["samples"] = base64.b64encode(samples_page().encode("utf-8")).decode()
    for tab, path in (("install", install), ("emulator", emulator)):
        if path.exists():
            text = path.read_text(encoding="utf-8")
            if not text.lstrip().lower().startswith("<!doctype html>"):
                raise SystemExit(f"make_page: {path} is not a whole page")
            pages[tab] = base64.b64encode(text.encode("utf-8")).decode()
        else:
            pages[tab] = ""                                   # (the tab says how to build it)
    if not version:                                           # (the install page's own, when it carries one)
        m = re.search(r'"version":\s*"([^"]*)"', install.read_text(encoding="utf-8")) if install.exists() else None
        version = m.group(1) if m else ""
    html = html.replace("/*META*/", json.dumps({"version": version, "build": build}))
    html = html.replace("/*PAGES*/", json.dumps(pages, separators=(",", ":")))
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(html, encoding="utf-8")
    have = [t for t, v in pages.items() if v]
    print(f"page     {out}  ({len(html.encode('utf-8')) // 1024} KB, one file: {', '.join(have) or 'no pages yet'})")
    return out


if __name__ == "__main__":
    args = sys.argv[1:]
    if any(a not in ("--release",) for a in args):
        raise SystemExit(__doc__)
    make(release="--release" in args)
