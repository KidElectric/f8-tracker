#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The system settings' record (fw/tests/settings_test.c): a first power-on is the defaults, a write and a boot
# keep the values, the record cycles its two blocks, a power cut at any write leaves the old, a corrupt record
# is a first power-on, the flush coalesces a turn into one write and retries a failure, not every pass.
set -e
cd "$(dirname "$0")/../.."
mkdir -p build
gcc -O1 -g -Wall -fsanitize=address,undefined -fno-sanitize-recover=undefined -Ifw/core -Ifw/tests \
    fw/core/store/settings.c fw/tests/settings_test.c -o build/settings_test
./build/settings_test
