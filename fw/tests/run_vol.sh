#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The mixer track volume test: a song with only track 0 plays; lowering its volume must lower the output.
set -e
cd "$(dirname "$0")/../.."
python3 -I fw/tools/gen.py build/gen >/dev/null
mkdir -p build
CXXO=$(sh fw/tests/cxx.sh build/cxx-vol)
gcc -O1 -Wall -Wno-unused-function -Ifw/core -Ibuild/gen fw/core/*.c fw/core/fx/*.c fw/core/seq/*.c fw/core/store/*.c fw/core/snd/*.c fw/core/ui/*.c \
    build/gen/fonts.c fw/tests/vol_test.c $CXXO -lstdc++ -lm -o build/vol_test
./build/vol_test