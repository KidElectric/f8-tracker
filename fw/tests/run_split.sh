#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The voices' split between the two cores: the same sound whatever the split, and the split it picks (under the sanitizers).
set -e
cd "$(dirname "$0")/../.."
python3 -I fw/tools/gen.py build/gen >/dev/null
mkdir -p build
SAN="-fsanitize=address,undefined -fno-sanitize=shift-base -fno-sanitize-recover=undefined"   # (as run_hyper.sh)
CXXO=$(sh fw/tests/cxx.sh build/cxx-split $SAN)
gcc -O1 -g -Wall -Wno-unused-function -Wno-misleading-indentation $SAN -Ifw/core -Ibuild/gen fw/core/*.c fw/core/fx/*.c \
    fw/core/seq/*.c fw/core/store/*.c fw/core/snd/*.c fw/core/ui/*.c build/gen/fonts.c fw/tests/split_test.c $CXXO -lstdc++ \
    -o build/split_test
./build/split_test
