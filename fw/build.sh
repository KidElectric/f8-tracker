#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
# Copyright (C) 2026 Vasily Kazantsev
# Build F8 Tracker's firmware (README.md):
#   ./build.sh               a dev build: ../build/fw/f8tracker.fwsc and install.html, then the emulator (it needs
#                            clang and lld with wasm32), and the one page of both: ../build/fw/f8tracker.html
#   ./build.sh --release     a production build: ../dist/firmware/f8tracker.fwsc and install.html (a new stamp in VERSION)
#   ./build.sh --debug       the debug build: ../dist/debug/f8tracker-debug.fwsc and install.html (../specs/debug.md)
#   ./build.sh --bringup     the device layer alone with a test app: ../build/fw/f8tracker-bringup.fwsc
#   JIELI_TOOLCHAIN  JieLi Linux toolchain (default: ~/.jieli/toolchain)
#   AC79_SDK         JieLi AC79 SDK checkout, V1.2.1 (default: ~/fw-AC79_AIoT_SDK)
#   JIELI_DOCKER     1 (default): the compiler in an offline container; 0: run it natively
#   SOURCE_DATE_EPOCH  the build's time (seconds), in its code on the crash screens; default now
set -e
cd "$(dirname "$0")"
export JIELI_TOOLCHAIN="${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain}"
export AC79_SDK="${AC79_SDK:-$HOME/fw-AC79_AIoT_SDK}"
PY="${PYTHON:-python3}"

[ -x "$JIELI_TOOLCHAIN/pi32v2/bin/clang" ] || { echo "build.sh: no toolchain in $JIELI_TOOLCHAIN"; exit 1; }
[ -f "$AC79_SDK/cpu/wl82/tools/uboot.boot" ] || { echo "build.sh: no JieLi AC79 SDK in $AC79_SDK"; exit 1; }
if [ "${JIELI_DOCKER:-1}" = 1 ]; then
    docker image inspect debian:bookworm-slim >/dev/null 2>&1 || { echo "build.sh: docker pull debian:bookworm-slim"; exit 1; }
fi
[ $# -eq 0 ] || exec "$PY" -I tools/build.py "$@"
# a dev build: the emulator too, from the same sources, so the page's EMULATOR tab is this firmware and not the last
# emulator built (it was a separate command, and the tab stayed weeks behind)
"$PY" -I tools/build.py
for d in /opt/homebrew/opt/lld/bin /opt/homebrew/opt/llvm/bin; do [ ! -d "$d" ] || PATH="$d:$PATH"; done   # (Homebrew's: Apple's clang has no wasm32)
export PATH
"$PY" -I ../emulator/build.py || { echo "build.sh: THE EMULATOR DID NOT BUILD: the page's EMULATOR tab is an older one (it needs clang and lld with wasm32)"; exit 1; }
