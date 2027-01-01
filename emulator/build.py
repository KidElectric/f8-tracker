# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Vasily Kazantsev
"""The emulator's build: the firmware's app (fw/core) and the web platform (emulator/plat_web.c)
compiled to WebAssembly, written as a classic script the page loads from the file system
(specs/emulator.md, specs/layout.md).

    python3 -I emulator/build.py              (from the repository's root) a dev build: build/fw/web/f8tracker.wasm.js
    python3 -I emulator/build.py --release    the production build: dist/emulator/f8tracker.wasm.js
    python3 -I emulator/build.py --page       only dist/emulator/emulator.html, from dist/emulator's scripts

Beside it, demo.f8dsk.js: the demo disk (dist/firmware/demo.f8dsk) as a script, for the page's UPLOAD DEMO DISK button
(a page opened from file:// cannot read a file by itself). Every build also writes emulator.html beside it (--release:
dist/emulator/emulator.html), and then fw/tools/make_page.py's one page with it as the EMULATOR tab: the
emulator as one self-contained page to pass on as a single file, emulator/index.html with every stylesheet and script
it loads written in, in order, the firmware and the demo disk before main.js (which takes a firmware the page
already carries). The same sources give the same bytes.

Options: --fw-end ADDR (hex) where the firmware's image ends on the FM-1 (FWS's free part starts
after it; by default the device build's image when there is one, else 0x50000); --out DIR a dev
build somewhere else (the tests' own); --extra DIR adds DIR's C files and headers (for trying the
platform before every part of the app exists); --debug the debug build's figures and state (F8_DEBUG:
the autotests' tests, fw/tests/run_autotest.sh), a dev build only; --define NAME (again for more) compiles with
-DNAME (F8_EDITOR: the editor page's parts of fw/core, editor/build.py's).

Needs clang and lld with the wasm32 target. The generated sources come from fw/tools/gen.py, into a
directory of this build's own (build/fw/web/gen).
"""
import argparse
import base64
import json
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CORE = ROOT / "fw" / "core"
EMU = ROOT / "emulator"
CFLAGS = ["--target=wasm32", "-O2", "-std=gnu11", "-ffreestanding", "-fno-builtin", "-nostdlib",
          "-Wall", "-Wno-unused-function", "-DF8_STEMS"]   # (F8_STEMS: the Ableton export's ears, player.h)
LDFLAGS = ["-Wl,--no-entry", "-Wl,--initial-memory=33554432", "-Wl,-z,stack-size=1048576"]
HEADER = "/* SPDX-License-Identifier: GPL-3.0-only\n * Copyright (C) 2026 Vasily Kazantsev */\n"


def sources(extra):
    files = sorted(CORE.rglob("*.c"))
    files += [EMU / "plat_web.c", EMU / "libc.c"]
    if extra:
        files += sorted(Path(extra).glob("*.c"))
    return files


def fw_end(arg):
    """Where the firmware ends on the FM-1: the device build's image, written from 0x4000 (plat_fw_end
    there), when the last device build was the whole firmware (not the bring-up's); else ~300 KB."""
    if arg:
        return int(arg, 16)
    image, whole, bringup = (ROOT / "build" / "fw" / n for n in ("f8tracker.bin", "f8tracker.fwsc", "f8tracker-bringup.fwsc"))
    if image.exists() and whole.exists() and (not bringup.exists() or whole.stat().st_mtime >= bringup.stat().st_mtime):
        return 0x4000 + image.stat().st_size
    return 0x50000


def version(release):                              # fw/VERSION's number, as fw/tools/build.py's
    stamp = ROOT / "fw" / "VERSION"
    v = stamp.read_text().strip() if stamp.exists() else ""
    return (v or "DEV") if release else ((v + " DEV") if v else "DEV")


def script(name, obj, what):
    body = json.dumps(obj, separators=(",", ":"))
    return f"{HEADER}/* {what} (made by emulator/build.py) */\nwindow.{name} = {body};\n"


def page(dist):
    """dist/emulator/emulator.html: index.html with its stylesheets and scripts written in, the firmware (and the demo
    disk, when made) before main.js"""
    def read(href):
        path = (EMU / href).resolve()
        if ROOT not in path.parents:
            sys.exit(f"emulator/build.py: {href} is outside the repository")
        return path.read_text(encoding="utf-8")

    def inline(js):
        # (inside <script>, "</script" would end it and "<!--" can change how the rest is read; in JS both stay the
        # same text escaped)
        return "<script>\n" + re.sub(r"</(script)", r"<\\/\1", js, flags=re.I).replace("<!--", "<\\!--") + "\n</script>"

    def scripts(m):
        own = inline(read(m.group(1)))
        if m.group(1) != "main.js":
            return own
        carried = [dist / "f8tracker.wasm.js"] + [p for p in [dist / "demo.f8dsk.js"] if p.exists()]
        return "\n".join(inline(p.read_text(encoding="utf-8")) for p in carried) + "\n" + own

    if not (dist / "f8tracker.wasm.js").exists():
        sys.exit("emulator/build.py: no dist/emulator/f8tracker.wasm.js to write in (--release makes it)")
    html = (EMU / "index.html").read_text(encoding="utf-8")
    html = re.sub(r'<link rel="stylesheet" href="([^"]+)">', lambda m: "<style>\n" + read(m.group(1)) + "\n</style>", html)
    html = re.sub(r'<script src="([^"]+)"></script>', scripts, html)
    left = re.findall(r'<(?:script|link)\b[^>]*\b(?:src|href)="[^"]*"', html)
    if left or "window.F8_WASM = " not in html or not html.startswith("<!doctype html>\n"):
        sys.exit(f"emulator/build.py: the page is not whole: {left or 'no firmware or doctype'}")
    html = html.replace("<!doctype html>\n", "<!doctype html>\n<!-- built from emulator/, panel/, fw/web/ and dist/emulator/"
                        " by emulator/build.py; edit those -->\n", 1)
    (dist / "emulator.html").write_text(html, encoding="utf-8")
    print(f"emulator.html    {dist / 'emulator.html'}  ({len(html.encode('utf-8')) // 1024} KB, one file)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--release", action="store_true")
    ap.add_argument("--page", action="store_true")        # (only the one-file page, from dist/emulator's scripts)
    ap.add_argument("--debug", action="store_true")       # (the debug build's figures: the autotests' tests)
    ap.add_argument("--fw-end")
    ap.add_argument("--extra")
    ap.add_argument("--out")
    ap.add_argument("--define", action="append", default=[])   # (-DNAME, as many as given)
    a = ap.parse_args()
    if a.page:
        page(ROOT / "dist" / "emulator")
        sys.path.insert(0, str(ROOT / "fw" / "tools"))
        import make_page                                # noqa: E402
        make_page.make(release=True)
        return

    work = Path(a.out).resolve() if a.out else ROOT / "build" / "fw" / "web"
    gen = work / "gen"
    work.mkdir(parents=True, exist_ok=True)
    subprocess.run([sys.executable, "-I", str(ROOT / "fw" / "tools" / "gen.py"), str(gen)], cwd=ROOT, check=True)

    end = fw_end(a.fw_end)
    # every directory of fw/core with headers, as the device's build gives the generated sources
    dirs = sorted({h.parent for h in CORE.rglob("*.h")} - {CORE}
                  - {d for d in {h.parent for h in CORE.rglob("*.h")} if "third_party" in d.parts})   # (C++'s only)
    inc = ["-I" + str(EMU / "include"), "-I" + str(CORE)] + ["-I" + str(d) for d in dirs] + ["-I" + str(gen)]
    if a.extra:
        inc.append("-I" + str(Path(a.extra).resolve()))
    files = sources(a.extra) + sorted(gen.glob("*.c"))
    wasm = work / "f8tracker.wasm"
    # (PROJECT names the version and the build's code: the emulator has no code of its own, so it says what it is)
    debug = ["-DF8_DEBUG", f'-DF8_VERSION="{version(a.release)} DEBUG"'] if a.debug else \
            [f'-DF8_VERSION="{version(False)}"']
    if a.release:                                   # (STATUS and ABOUT name the version, as the device's release does)
        debug = [f'-DF8_VERSION="{version(True)}"']
    debug.append('-DF8_BUILD="EMULATOR"')
    if a.debug and a.release:
        sys.exit("emulator/build.py: --debug is a dev build (--out), never the release's")
    defines = ["-D" + d for d in a.define]
    # F8 Tracker's C++ (MACROSYN: snd/macro.cc, Braids, stmlib), compiled apart: C++11, no exceptions or RTTI, the C
    # library's headers from third_party/compat, Braids' 32-bit arithmetic wrapping (as on its ARM, and the FM-1's)
    cxx_objs = []
    cxx_dir = work / "cxx"
    cxx_dir.mkdir(parents=True, exist_ok=True)
    for f in sorted(CORE.rglob("*.cc")):
        o = cxx_dir / (str(f.relative_to(CORE)).replace("/", "_")[:-3] + ".o")
        third = "third_party" in f.parts
        cc = ["clang", "-x", "c++", "--target=wasm32", "-O2", "-std=c++11", "-ffreestanding", "-fno-builtin",
              "-nostdlib", "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics",
              *(["-fwrapv", "-w"] if third else ["-Wall", "-Wno-unused-function"]),
              "-I" + str(CORE / "third_party" / "compat"), "-I" + str(CORE), "-I" + str(CORE / "third_party"),
              *defines, "-c", str(f), "-o", str(o)]
        if subprocess.run(cc, cwd=ROOT).returncode:
            sys.exit(f"emulator/build.py: {f.name} did not compile")
        cxx_objs.append(str(o))
    cmd = ["clang", *CFLAGS, *inc, f"-DWEB_FW_END=0x{end:X}u", *debug, *defines, *map(str, files), *cxx_objs, *LDFLAGS,
           "-o", str(wasm)]
    r = subprocess.run(cmd, cwd=ROOT)
    if r.returncode:
        sys.exit("emulator/build.py: the WebAssembly did not build")

    out = ROOT / "dist" / "emulator" if a.release else work
    out.mkdir(parents=True, exist_ok=True)
    data = wasm.read_bytes()
    (out / "f8tracker.wasm.js").write_text(script("F8_WASM", {
        "version": version(a.release), "fwEnd": end, "wasm": base64.b64encode(data).decode()},
        "F8 Tracker's firmware built for the emulator"), encoding="utf-8")
    print(f"f8tracker.wasm.js     {out / 'f8tracker.wasm.js'}  ({len(data)} B of WebAssembly; the firmware ends at 0x{end:X})")

    disk = ROOT / "dist" / "firmware" / "demo.f8dsk"
    if disk.exists():
        d = disk.read_bytes()
        (out / "demo.f8dsk.js").write_text(script("F8_DEMO", {
            "name": "demo.f8dsk", "ptd": base64.b64encode(d).decode()},
            "the demo disk, dist/firmware/demo.f8dsk, for the emulator's UPLOAD DEMO DISK button"), encoding="utf-8")
        print(f"demo.f8dsk.js  {out / 'demo.f8dsk.js'}  ({len(d)} B)")
    else:
        print("demo.f8dsk.js  not made: no dist/firmware/demo.f8dsk yet (tools/pack.py makes it)")
    page(out)                                           # (dev builds too: the one page carries it)
    if not a.out:                                       # (the tests' own builds elsewhere leave the page alone)
        sys.path.insert(0, str(ROOT / "fw" / "tools"))
        import make_page                                # noqa: E402
        make_page.make(release=a.release)


if __name__ == "__main__":
    main()
