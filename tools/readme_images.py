#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 F8 Tracker contributors
"""docs/img: the README's pictures (needs Pillow).

  node tools/readme_screens.mjs build/fw/web/f8tracker.wasm SHOTS     the screens, as the firmware draws them
  python3 -I tools/readme_images.py SHOTS PANEL.png                   PANEL: the page's EMULATOR tab, 1500 x 963

screens.png  six screens of a song playing
panel.png    the emulator's FM-1 with the pad's keys named (PAD LAYOUT WIDE, the default: QUICKSTART.md)
map.png      the views as SHIFT + arrows walk them (nav_view, fw/core/ui/ui.c) and the button that opens each
"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "docs" / "img"
BG, INK, CYAN, GREEN, YELLOW, GRAY, LINE = (0, 0, 0), (244, 244, 236), (132, 232, 232), (132, 232, 132), \
    (240, 224, 116), (180, 180, 172), (92, 92, 92)


def glyphs():
    """Terminus 8 x 16, the pages' font, from its BDF: {char: 16 rows of 8 bits}"""
    out, code, rows = {}, None, None
    for ln in (ROOT / "assets/fonts/ter-u16n.bdf").read_text(encoding="latin-1").splitlines():
        if ln.startswith("ENCODING"):
            code = int(ln.split()[1])
        elif ln == "BITMAP":
            rows = []
        elif ln == "ENDCHAR":
            out[chr(code)] = rows
            rows = None
        elif rows is not None:
            rows.append(int(ln, 16))
    return out


FONT = glyphs()


def text(im, x, y, s, col, k=1, center=False):
    if center:
        x -= len(s) * 8 * k // 2
    d = ImageDraw.Draw(im)
    for ch in s:
        for r, bits in enumerate(FONT[ch]):
            for c in range(8):
                if bits & 0x80 >> c:
                    d.rectangle([x + c * k, y + r * k, x + c * k + k - 1, y + r * k + k - 1], fill=col)
        x += 8 * k


def screens(shots):
    gap = 24
    im = Image.new("RGB", (3 * 480 + 4 * gap, 2 * 480 + 3 * gap), (34, 34, 34))
    for i, n in enumerate(("song", "phrase", "mixer", "i2", "mods", "i4")):
        s = Image.open(shots / f"{n}.ppm").resize((480, 480), Image.NEAREST)
        im.paste(s, (gap + i % 3 * (480 + gap), gap + i // 3 * (480 + gap)))
    im.save(OUT / "screens.png", optimize=True)


def panel(src):
    x0, y0 = 340, 84
    crop = Image.open(src).convert("RGB").crop((x0, y0, 1424, 926))
    im = Image.new("RGB", (crop.width, crop.height + 128), BG)
    im.paste(crop, (0, 0))
    d = ImageDraw.Draw(im)
    # (a key's center on the page, black or white, its name, the name's row)
    for x, black, name, row in ((453, 0, "LEFT", 0), (519, 0, "DOWN", 0), (552, 1, "UP", 1), (585, 0, "RIGHT", 0),
                                (1147, 1, "OPTION", 1), (1180, 0, "SHIFT", 0), (1213, 1, "EDIT", 1), (1246, 0, "PLAY", 0),
                                (1344, 1, "KEYS / PAD", 1), (1378, 0, "REST", 0)):
        kx, top = x - x0, crop.height + 14 + row * 30
        d.line([kx, (872 if black else 922) - y0, kx, top - 2], fill=YELLOW)
        d.rectangle([kx - len(name) * 4 - 3, top - 2, kx + len(name) * 4 + 2, top + 17], fill=BG)
        text(im, kx, top, name, YELLOW, 1, True)
    text(im, im.width // 2, crop.height + 88, "THE LIT KEYS ARE THE PAD, THE OTHERS PLAY NOTES", GRAY, 1, True)
    im.save(OUT / "panel.png", optimize=True)


def viewmap():
    w, h, g, m = 208, 92, 28, 36
    im = Image.new("RGB", (2 * m + 5 * w + 4 * g, 2 * m + 5 * h + 4 * g + 56), BG)
    d = ImageDraw.Draw(im)

    def box(c, r, span, name, button, col=CYAN):
        x, y = m + c * (w + g), m + r * (h + g)
        x1 = x + span * w + (span - 1) * g
        d.rectangle([x, y, x1, y + h], outline=col, width=2)
        cx = (x + x1) // 2
        text(im, cx, y + (14 if button else 30), name, INK, 2, True)
        if button:
            text(im, cx, y + 58, button, YELLOW, 1, True)

    def tie(c, r, right):                                     # (a step of SHIFT + an arrow, both ways)
        x, y = m + c * (w + g), m + r * (h + g)
        if right:
            d.line([x + w + 5, y + h // 2, x + w + g - 5, y + h // 2], fill=GREEN, width=4)
        else:
            d.line([x + w // 2, y + h + 5, x + w // 2, y + h + g - 5], fill=GREEN, width=4)

    box(0, 0, 2, "MIDI", "")
    box(2, 0, 1, "SCALE", "")
    box(3, 0, 1, "INST.POOL", "")
    box(0, 1, 2, "PROJECT", "GLO")
    box(2, 1, 1, "GROOVE", "")
    box(3, 1, 1, "MODS", "LFO")
    for c, (n, b) in enumerate((("SONG", "SEQ"), ("CHAIN", "ARP"), ("PHRASE", "EDIT"), ("INST.", "ENV"), ("TABLE", "FX"))):
        box(c, 2, 1, n, b)
        tie(c, 2, False)
        if c < 4:
            tie(c, 2, True)
    box(0, 3, 5, "MIXER", "")
    box(0, 4, 4, "EFFECTS", "")
    box(4, 4, 1, "EQ", "")
    for c, r, right in ((0, 0, 0), (2, 0, 1), (2, 0, 0), (3, 0, 0), (1, 1, 1), (2, 1, 1), (0, 1, 0), (1, 1, 0),
                        (2, 1, 0), (3, 1, 0), (2, 3, 0), (3, 4, 1)):
        tie(c, r, right)
    y = m + 5 * h + 4 * g + 24
    text(im, m, y, "GREEN: SHIFT + AN ARROW", GREEN)
    text(im, m + 230, y, "YELLOW: THE BUTTON THAT OPENS IT FROM ANYWHERE", YELLOW)
    im.save(OUT / "map.png", optimize=True)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    OUT.mkdir(parents=True, exist_ok=True)
    screens(Path(sys.argv[1]))
    panel(sys.argv[2])
    viewmap()
