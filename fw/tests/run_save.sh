#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Projects in the flash (fw/tests/save_test.c).
set -e
cd "$(dirname "$0")/../.."
mkdir -p build
gcc -O1 -g -Wall -fsanitize=address,undefined,alignment -fno-sanitize-recover=all -Ifw/core -Ifw/tests \
    fw/core/seq/model.c fw/core/store/save.c fw/core/store/bank.c fw/core/store/settings.c fw/tests/save_test.c -o build/save_test
./build/save_test
