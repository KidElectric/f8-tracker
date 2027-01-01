#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Vasily Kazantsev
# The Ableton export: an emulator with a song made to be hard (stems/song.c), exported, and the Sets checked against
# Live's own format, if Live is here (fw/tools/als_check.py).
set -e
cd "$(dirname "$0")/../.."
for d in /opt/homebrew/opt/lld/bin /opt/homebrew/opt/llvm/bin; do [ ! -d "$d" ] || PATH="$d:$PATH"; done
export PATH
python3 -I emulator/build.py --out build/stems_test --extra fw/tests/stems >/dev/null
node fw/tests/stems_test.mjs build/stems_test/f8tracker.wasm build/stems_test/sets
if ls -d /Applications/Ableton\ Live\ 12*.app >/dev/null 2>&1; then
    python3 -I fw/tools/als_check.py build/stems_test/sets/*/*.als
else
    echo "no Ableton Live 12 here: the Sets were not checked against its format"
fi
