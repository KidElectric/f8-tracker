#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# SAMPLER on the host (fw/tests/sampler_test.c), with the address and undefined-behaviour sanitizers.
set -e
cd "$(dirname "$0")/../.."
mkdir -p build
CXXO=$(sh fw/tests/cxx.sh build/cxx-sampler -fsanitize=address,undefined -fno-sanitize=vptr -fno-sanitize-recover=undefined)
gcc -O1 -g -Wall -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=undefined -Ifw/core \
    fw/core/fx/fx.c fw/core/seq/model.c fw/core/snd/voice.c fw/core/snd/hyper.c fw/core/snd/drum.c fw/core/snd/drum_lane.c fw/core/plat_weak.c \
    fw/tests/sampler_test.c $CXXO -lstdc++ -lm -o build/sampler_test
./build/sampler_test
