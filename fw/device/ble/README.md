# The Bluetooth LE stack

A Bluetooth LE peripheral with one service, MIDI over Bluetooth LE, on the FM-1's own radio. Source, no binary library.
`../bt.c` is F8 Tracker's side of it (start-up, the MIDI rings, the pairing kept); its head comment says how it runs.

## Where it comes from

| Files | From | License |
|---|---|---|
| this folder; `fw/hal/fm1_ble.h`, `fm1_ble_rf.h`; `fw/tests/ble/ble_*`, `fake/` | [Optimist](https://github.com/w0ts/optimist) 498a3ae4 (Henri David), with the changes of [Melodee](https://github.com/keremimo/melodee) 3fe570d (Kerem Kilic, Ellic Studio) and [ChoralRoot](https://github.com/Quixotic7/ChoralRootFM1) 0.41 | GPL-3.0-only |
| in `ble_hw_wl82.c`: the receive window and the widening's floor | Charles Vestal's [fm1-base](https://github.com/charlesvestal/fm1-base) 0eec3478, through ChoralRoot 0.47 (its PR 77, by geekbleek) | GPL-3.0-only |
| `../bt.c`, `fw/tests/ble/bt_test.c` | after ChoralRoot's `cr_ble.c` and its test, themselves after Melodee's `midi_ble.c` | GPL-3.0-only |
| `fw/hal/fm1_power.h` | Melodee, through ChoralRoot; the registers after JieLi's AC79 SDK | GPL-3.0-only |
| `fw/hal/fm1_vco_pick.h` | ChoralRoot | GPL-3.0-only |
| `fw/hal/fm1_rf_cal.h` | JieLi's radio calibration (AC79 SDK), in C by Charles Vestal | Apache-2.0 |
| `fw/hal/ble_rf_tables.h` | the radio's start-up values, recorded by Optimist from M-VAVE's stock V15 firmware (JieLi's `rf_init`) | Apache-2.0 |

The section numbers in the comments (HW §n, docs/BLE-STACK.md ...) are Optimist's documents'.

## What F8 Tracker changed

- `ble_vm.c`: `BLE_VM_STOCK_ONLY`, so the stock firmware's stored trims are looked for at their own place alone. The other
  places it knows are F8 Tracker's saves.
- `fm1_ble.h`: the radio's channel table is an ordinary variable, not in the pool.
- `fm1_power.h`: cut to the stock start-up sequence, with the levels ChoralRoot runs on.
- Left out: the central role (`ble_central.c`, `ble_gattc.c`, `ble_scan.c`, `ble_ll_central.c`, `ble_hw_wl82_central.c`,
  `ble_smp_init.c`), so the FM-1 never scans or connects out, and the stand-in driver (`ble_hw_stub.c`). The includes that
  name them are under `BLE_CENTRAL` or `FELUCCA_BLE_STUB`, both 0 here. `ble_diag.c` is the tests' alone.

`sh fw/tests/run_ble.sh` runs the stack, the driver and the glue against a fake radio.
