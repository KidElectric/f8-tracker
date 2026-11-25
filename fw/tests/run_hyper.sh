#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# HYPERSYN: its checks under the sanitizers, or (bench) the CPU TEST songs timed at -O2.
set -e
cd "$(dirname "$0")/../.."
python3 -I fw/tools/gen.py build/gen >/dev/null
mkdir -p build
SRC="fw/core/*.c fw/core/fx/*.c fw/core/seq/*.c fw/core/store/*.c fw/core/snd/*.c fw/core/ui/*.c build/gen/fonts.c fw/tests/hyper_test.c"
if [ "$1" = bench ]; then
    CXXO=$(sh fw/tests/cxx.sh build/cxx-hyper-bench -O2)
    gcc -O2 -w -Ifw/core -Ibuild/gen $SRC $CXXO -lstdc++ -o build/hyper_bench
    ./build/hyper_bench bench
else
    SAN="-fsanitize=address,undefined -fno-sanitize=shift-base -fno-sanitize-recover=undefined"   # (the filter's << 8 of a negative sample: the code's idiom)
    CXXO=$(sh fw/tests/cxx.sh build/cxx-hyper $SAN)
    gcc -O1 -g -Wall -Wno-unused-function -Wno-misleading-indentation $SAN -Ifw/core -Ibuild/gen $SRC $CXXO -lstdc++ \
        -o build/hyper_test
    ./build/hyper_test
fi
