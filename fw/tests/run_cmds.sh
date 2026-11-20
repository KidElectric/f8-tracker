#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Every FX command the help offers each instrument type changes the song's sound (fw/tests/cmds_test.c).
# Built -O2 without the sanitizers: it plays the song some thousands of times (every command, at up to eight
# values, on five engines); the other suites run the same code under them.
set -e
cd "$(dirname "$0")/../.."
python3 -I fw/tools/gen.py build/gen >/dev/null
mkdir -p build
CXXO=$(sh fw/tests/cxx.sh build/cxx-cmds -O2)
gcc -O2 -Wall -Wno-unused-function -Ifw/core -Ibuild/gen \
    fw/core/*.c fw/core/fx/*.c fw/core/seq/*.c fw/core/store/*.c fw/core/snd/*.c fw/core/ui/*.c build/gen/fonts.c fw/tests/cmds_test.c $CXXO -lstdc++ -lm -o build/cmds_test
./build/cmds_test
