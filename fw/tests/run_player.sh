#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The player on the host (fw/tests/player_test.c), with the address and undefined-behaviour sanitizers.
set -e
cd "$(dirname "$0")/../.."
python3 -I fw/tools/gen.py build/gen >/dev/null
mkdir -p build
CXXO=$(sh fw/tests/cxx.sh build/cxx-player -fsanitize=address,undefined -fno-sanitize=vptr -fno-sanitize-recover=undefined)
gcc -O1 -g -Wall -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=undefined -Ifw/core -Ibuild/gen \
    fw/core/*.c fw/core/fx/*.c fw/core/seq/*.c fw/core/store/*.c fw/core/snd/*.c fw/core/ui/*.c build/gen/fonts.c fw/tests/player_test.c $CXXO -lstdc++ -lm -o build/player_test
./build/player_test
