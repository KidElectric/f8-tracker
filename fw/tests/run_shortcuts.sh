#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The scripted UI session on the host: the shortcuts popup, screenshots as PPM into DIR (default build/shots).
set -e
cd "$(dirname "$0")/../.."
DIR=${1:-build/shots}
mkdir -p "$DIR" build
python3 -I fw/tools/gen.py build/gen >/dev/null
CXXO=$(sh fw/tests/cxx.sh build/cxx-ui)
gcc -O1 -Wall -Wno-unused-function -Ifw/core -Ibuild/gen fw/core/*.c fw/core/fx/*.c fw/core/seq/*.c fw/core/store/*.c fw/core/snd/*.c fw/core/ui/*.c \
    build/gen/fonts.c fw/tests/shortcuts_test.c $CXXO -lstdc++ -o build/shortcuts_test
./build/shortcuts_test "$DIR"
