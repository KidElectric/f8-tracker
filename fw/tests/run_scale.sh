#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The scale model on the host (fw/tests/scale_test.c), with the address and undefined-behaviour sanitizers.
set -e
cd "$(dirname "$0")/../.."
python3 -I fw/tools/gen.py build/gen >/dev/null
mkdir -p build
CXXO=$(sh fw/tests/cxx.sh build/cxx-scale -fsanitize=address,undefined -fno-sanitize-recover=undefined)
gcc -O1 -g -Wall -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=undefined -Ifw/core -Ibuild/gen \
    fw/core/*.c fw/core/fx/*.c fw/core/seq/*.c fw/core/store/*.c fw/core/snd/*.c fw/core/ui/*.c build/gen/fonts.c fw/tests/scale_test.c $CXXO -lstdc++ -lm -o build/scale_test
./build/scale_test
