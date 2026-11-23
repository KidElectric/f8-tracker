#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# DRUMSYN's twelve voices: each sounds in a song, and none clips in its own engine.
set -e
cd "$(dirname "$0")/../.."
python3 -I fw/tools/gen.py build/gen >/dev/null
mkdir -p build
CXXO=$(sh fw/tests/cxx.sh build/cxx-drum)
gcc -O1 -Wall -Wno-unused-function -Ifw/core -Ibuild/gen fw/core/*.c fw/core/fx/*.c fw/core/seq/*.c fw/core/store/*.c fw/core/snd/*.c fw/core/ui/*.c \
    build/gen/fonts.c fw/tests/drum_models_test.c $CXXO -lstdc++ -o build/drum_models_test
./build/drum_models_test
