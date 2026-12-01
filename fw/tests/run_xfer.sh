#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The transfer: the project slots to and from a page over SysEx (fw/tests/xfer_test.c).
set -e
cd "$(dirname "$0")/../.."
mkdir -p build
gcc -O1 -g -Wall -fsanitize=address,undefined,alignment -fno-sanitize-recover=all -Ifw/core -Ifw/tests \
    fw/core/seq/model.c fw/core/store/save.c fw/core/store/bank.c fw/core/store/xfer.c fw/tests/xfer_test.c -o build/xfer_test
./build/xfer_test
# the page's side (fw/web/xfer.js) against the emulator's firmware, when there is a build of it
if [ -f build/fw/web/f8tracker.wasm ] && command -v node >/dev/null; then
    node fw/tests/xfer_web_test.mjs build/fw/web/f8tracker.wasm
else
    echo "xfer (page side): skipped (no build/fw/web/f8tracker.wasm: python3 -I emulator/build.py)"
fi
