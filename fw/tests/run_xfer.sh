#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The transfer: the project slots to and from a page over SysEx (fw/tests/xfer_test.c).
set -e
cd "$(dirname "$0")/../.."
mkdir -p build
gcc -O1 -g -Wall -fsanitize=address,undefined,alignment -fno-sanitize-recover=all -Ifw/core -Ifw/tests \
    fw/core/seq/model.c fw/core/store/save.c fw/core/store/bank.c fw/core/store/settings.c fw/core/store/xfer.c fw/tests/xfer_test.c -o build/xfer_test
# a project renamed by the page's xfer.js (the golden save as xfer_web_test makes it), for xfer_test to load
node -e '
const fs = require("fs"), X = require("./fw/web/xfer.js"), s = fs.readFileSync("fw/tests/save_golden.bin");
const f = new Uint8Array(256 + s.length).fill(0xFF, 0, 256), v = new DataView(f.buffer);
f.set(s, 256); f.set([0x46, 0x4D, 0x38, 0x50, 15, 0, 1, 0]);
v.setUint32(8, 1, true); v.setUint32(12, s.length, true); v.setUint32(16, X.crc32(f, 256), true); v.setUint32(20, 0, true);
f.fill(0, 24, 36); f.set([...Buffer.from("GOLDEN")], 24); v.setUint32(36, X.crc32(f, 0, 36), true);
fs.writeFileSync("build/renamed.f8prj", X.renamed(f, "amen jam"));'
./build/xfer_test build/renamed.f8prj
# which port the page takes: USB's, Bluetooth's (fw/web/link.js)
node fw/tests/link_test.mjs
# the page's side (fw/web/xfer.js) against the emulator's firmware, when there is a build of it
if [ -f build/fw/web/f8tracker.wasm ] && command -v node >/dev/null; then
    node fw/tests/xfer_web_test.mjs build/fw/web/f8tracker.wasm
else
    echo "xfer (page side): skipped (no build/fw/web/f8tracker.wasm: python3 -I emulator/build.py)"
fi
