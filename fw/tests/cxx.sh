#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# F8 Tracker's C++ for the host tests (MACROSYN: snd/macro.cc, Braids, stmlib), compiled into DIR; prints the objects.
#   O=$(sh fw/tests/cxx.sh DIR [extra flags ...])      (from fm-8/)
set -e
D=$1; shift
mkdir -p "$D"
for f in fw/core/snd/macro.cc fw/core/third_party/braids/*.cc fw/core/third_party/stmlib/utils/random.cc; do
    o="$D/$(echo "$f" | tr / _ | sed 's/\.cc$/.o/')"
    w=; case "$f" in */third_party/*) w="-w -fwrapv -fno-sanitize=shift-base,shift-exponent,signed-integer-overflow";; esac   # (Braids as
                                                    # it is: its warnings, its wrapping 32-bit arithmetic, as on its
                                                    # ARM hardware: -fwrapv everywhere, and
                                                    # its left shifts of negative values, are upstream's idiom.
                                                    # shift-exponent is the same kind: ComputeDelay's `delay >>= 12 -
                                                    # num_shifts` takes a negative count for a pitch under -2048,
                                                    # which a COMB shape reaches at a low note with TIMBRE 00 (its
                                                    # `pitch_ + ((TIMBRE - 16384) >> 1)` goes to -8192). Only the
                                                    # sanitizer calls it out; upstream is left as it is)
    g++ -std=c++11 -O1 -g -fno-exceptions -fno-rtti -fno-threadsafe-statics -Wall -Wno-unused-function \
        -Ifw/core -Ifw/core/third_party "$@" $w -c "$f" -o "$o"     # ($w after: it overrides the sanitizers)
    echo "$o"
done
