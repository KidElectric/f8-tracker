#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 F8 Tracker contributors
"""F8 Tracker's one page (PLAN.md, F8 TRACKER, step 5): fw/web/page.html with the install page and the emulator's
one-file page written in, each a tab of its own (INSTALL, EMULATOR), and the PROJECTS and SAMPLES pages
(fw/web/projects.html, samples.html, with xfer.js, bank.js and link.js written in: they need no build). A page not built yet is a tab that says how to build it. The same inputs give the same page, byte for byte.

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


SCRIPTS = {"samples": ("xfer.js", "bank.js", "link.js"), "projects": ("xfer.js", "bank.js", "link.js", "als.js", "stems.js")}


def web_page(tab):
    """fw/web/<tab>.html with the scripts it loads from beside it (xfer.js, bank.js, link.js) written in: one file"""
    web = ROOT / "fw" / "web"
    html = (web / f"{tab}.html").read_text(encoding="utf-8")
    for js in SCRIPTS[tab]:
        tag = f'<script src="{js}"></script>'
        if html.count(tag) != 1:
            raise SystemExit(f"make_page: {tab}.html needs {tag} once")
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
    for tab in SCRIPTS:                                       # (no build needed: always in)
        pages[tab] = base64.b64encode(web_page(tab).encode("utf-8")).decode()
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
