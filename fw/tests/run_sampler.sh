#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# SAMPLER on the host (fw/tests/sampler_test.c), with the address and undefined-behaviour sanitizers.
set -e
cd "$(dirname "$0")/../.."
mkdir -p build
gcc -O1 -g -Wall -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=undefined -Ifw/core \
    fw/core/seq/model.c fw/core/snd/voice.c fw/core/plat_weak.c fw/tests/sampler_test.c -o build/sampler_test
./build/sampler_test
