#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# DRUMSYN: a drum instrument on track 0 must produce sound when played.
set -e
cd "$(dirname "$0")/../.."
python3 -I fw/tools/gen.py build/gen >/dev/null
mkdir -p build
CXXO=$(sh fw/tests/cxx.sh build/cxx-drum)
gcc -O1 -Wall -Wno-unused-function -Ifw/core -Ibuild/gen fw/core/*.c fw/core/fx/*.c fw/core/seq/*.c fw/core/store/*.c fw/core/snd/*.c fw/core/ui/*.c \
    build/gen/fonts.c fw/tests/drum_test.c $CXXO -lstdc++ -o build/drum_test
./build/drum_test