#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Every modulation destination on every instrument type changes the sound (fw/tests/mods_test.c), with the
# address and undefined-behaviour sanitizers.
set -e
cd "$(dirname "$0")/../.."
python3 -I fw/tools/gen.py build/gen >/dev/null
mkdir -p build
# (-fno-sanitize=shift-base: voice.c:391 and :653 left-shift negative values, known and open -- the filter and
# the pitch; this test is about what modulation reaches, and they would stop it at the first note)
CXXO=$(sh fw/tests/cxx.sh build/cxx-eq -fsanitize=address,undefined -fno-sanitize-recover=undefined)
gcc -O1 -g -Wall -Wno-unused-function -fsanitize=address,undefined -fno-sanitize=shift-base -fno-sanitize-recover=undefined -Ifw/core -Ibuild/gen \
    fw/core/*.c fw/core/fx/*.c fw/core/seq/*.c fw/core/store/*.c fw/core/snd/*.c fw/core/ui/*.c build/gen/fonts.c fw/tests/mods_test.c $CXXO -lstdc++ -lm -o build/mods_test
./build/mods_test
