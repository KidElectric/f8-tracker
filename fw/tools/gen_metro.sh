#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# fw/core/snd/metro.h: SETTINGS' METRONOME's hits, rendered from DRUMSYN's RIM (fw/tools/gen_metro.c). From anywhere.
set -e
cd "$(dirname "$0")/../.."
mkdir -p build
python3 -I fw/tools/gen.py build/gen >/dev/null
CXXO=$(sh fw/tests/cxx.sh build/cxx-metro)
gcc -O1 -Wall -Wno-unused-function -Ifw/core -Ibuild/gen fw/core/*.c fw/core/fx/*.c fw/core/seq/*.c fw/core/store/*.c fw/core/snd/*.c fw/core/ui/*.c \
    build/gen/fonts.c fw/tools/gen_metro.c $CXXO -lstdc++ -o build/gen_metro
./build/gen_metro > fw/core/snd/metro.h
