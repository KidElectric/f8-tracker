#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Bluetooth MIDI (fw/tests/ble/): the glue (fw/device/bt.c) with the stack as the firmware has it, on a fake radio; the
# stack's own cases (the protocol, the encryption, the pairing, the radio's driver, the trims' reader) as Melodee and
# ChoralRoot run them; and the radio's start-up program's replay against Optimist's. No radio needed.
set -e
cd "$(dirname "$0")/../.."
O=build/ble-tests
mkdir -p $O
SAN="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"
python3 -I fw/tests/ble/ble_rf_replay_test.py
gcc $SAN -Wall -Wno-unused-function -Ifw/tests/ble/fake -Ifw/device -Ifw/core fw/tests/ble/bt_test.c -o $O/bt
$O/bt
one() {                                  # a name for the case, its source, its flags
    n=$1; f=$2; shift 2
    gcc $SAN -w -Ifw/tests/ble/fake "$@" fw/tests/ble/$f.c -o $O/$n
    $O/$n > $O/$n.log 2>&1 || { tail -40 $O/$n.log; echo "$n: FAILED"; exit 1; }
    echo "$n: ok"
}
BOND="-DBLE_LL_ENC=1 -DBLE_SMP_LEGACY=1"
one prim ble_prim_test
one stack ble_stack_test
one stack_bond ble_stack_test $BOND
one driver ble_driver_test -DBLE_DIAG=0
one driver_bond ble_driver_test -DBLE_DIAG=0 $BOND
one vm ble_vm_test
