#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The host render test: builds fw/core natively with fw/tests/render_test.c and plays a small song (a WAV if a path is given).
set -e
cd "$(dirname "$0")/../.."
python3 -I fw/tools/gen.py build/gen >/dev/null
mkdir -p build
CXXO=$(sh fw/tests/cxx.sh build/cxx-render)
gcc -O1 -Wall -Wno-unused-function -Ifw/core -Ibuild/gen fw/core/*.c fw/core/fx/*.c fw/core/seq/*.c fw/core/store/*.c fw/core/snd/*.c fw/core/ui/*.c \
    build/gen/fonts.c fw/tests/render_test.c $CXXO -lstdc++ -o build/render_test
./build/render_test "$@"
