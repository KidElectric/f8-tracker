#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Undo under the sanitizers, its alignment check above all (the FM-1 faults on a misaligned read).
set -e
cd "$(dirname "$0")/../.."
mkdir -p build
SAN="-fsanitize=address,undefined,alignment -fno-sanitize-recover=all"
gcc -O1 -g -Wall -Wno-unused-function $SAN -Ifw/core fw/core/ui/undo.c fw/core/seq/model.c fw/core/plat_weak.c \
    fw/tests/undo_test.c -lm -o build/undo_test
./build/undo_test
