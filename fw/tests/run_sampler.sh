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
if command -v node >/dev/null; then                 # (the page's ADPCM encoder against the test's: the same bytes)
    node fw/tests/bank_web_test.mjs
    node fw/tests/bank_web_test.mjs --saw build/js_saw.adpcm
    ./build/sampler_test build/js_saw.adpcm
else
    ./build/sampler_test
fi
