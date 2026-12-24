#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# PERF REC under random playing (fw/tests/perf_fuzz_test.c), in parallel; the kinds of failure, the commonest first.
#   sh fw/tests/run_perf_fuzz.sh [TAKES A JOB] [JOBS] [FIRST SEED]     fails when anything did
set -e
cd "$(dirname "$0")/../.."
TAKES=${1:-60}; JOBS=${2:-6}; FIRST=${3:-1}
OUT=build/perf_fuzz_out
mkdir -p "$OUT"
rm -f "$OUT"/*.txt
python3 -I fw/tools/gen.py build/gen >/dev/null
CXXO=$(sh fw/tests/cxx.sh build/cxx-perf-fuzz)
gcc -O2 -Wall -Wno-unused-function -Ifw/core -Ibuild/gen fw/core/*.c fw/core/fx/*.c fw/core/seq/*.c fw/core/store/*.c fw/core/snd/*.c fw/core/ui/*.c \
    build/gen/fonts.c fw/tests/perf_fuzz_test.c $CXXO -lstdc++ -o build/perf_fuzz
i=0
while [ $i -lt "$JOBS" ]; do
    ./build/perf_fuzz $((FIRST + i * TAKES)) "$TAKES" 45 > "$OUT/$i.txt" &
    i=$((i + 1))
done
wait
python3 -I - "$OUT" "$JOBS" <<'P'
import glob, sys
kinds, takes, failed, ends = {}, 0, 0, 0
for f in glob.glob(sys.argv[1] + '/*.txt'):
    for l in open(f):
        c = l.rstrip('\n').split('\t')
        if c[0] == 'TOTAL': takes += int(c[1]); failed += int(c[2]); ends += 1
        elif c[0] == 'KIND':
            k = kinds.setdefault(c[1], [0, 99, '', 0])
            k[0] += int(c[2])
            if int(c[4]) < k[1]: k[1], k[2], k[3] = int(c[4]), c[5], int(c[3])
        else: print(l, end='')
print(f'perf_fuzz: {takes} takes, {failed} wrong, {len(kinds)} kinds')
for k, v in sorted(kinds.items(), key=lambda x: -x[1][0]): print(f'  {v[0]:5}  {k}\n         seed {v[3]}: {v[2]}')
sys.exit(1 if failed or ends != int(sys.argv[2]) else 0)
P
