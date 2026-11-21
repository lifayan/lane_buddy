# BLE test app (Android) and BLE console in the bring-up firmware: design

Status: approved by Ryan, 2026-11-21.

## Why

The bring-up firmware's `test` commands are only reachable over a serial console. On the XIAO that is its USB port, but SWIM has no USB: its UART is only on test points TP9 / TP10 and needs a USB-serial adapter and a pogo-pin fixture. A phone app that runs the same checks over BLE lets Ryan check every board on the 2×4 panel without wiring, and checks the radio at the same time.

## Goals

- An Android app that lists nearby lapbuddy boards (`XIAO-xxxx`, `SWIM-xxxx`) with live signal strength, connects to one, runs `test all` or a single check, and shows the results as a PASS / FAIL / SKIP / WAIT table with the summary line.
- A raw console view in the app, for typing any shell command and reading the reply.
- The firmware's existing `test` shell reachable over BLE, with the same output as the serial console.
- Phase 2 checks appear in the app with no app change.

## Non-goals

- Lap counting, swim data, or any product feature.
- iOS (a later folder under `code/apps/`).
- Firmware updates over BLE (DFU), logging, charts, history.
- Publishing to the Play Store. The app is installed from Android Studio.

## Anti-goals (a failure even if it works)

- BLE support that changes the boot report or the serial console behaviour.
- App code that needs editing whenever a check is added.
- A board that stops advertising after a phone disconnects, so it can't be found again without a reset.

## Approaches considered

| | Approach | Trade-off |
|---|---|---|
| A | Scan only, show signal strength | No firmware change, but runs no checks. |
| **B (picked)** | Remote console: the app sends shell commands over Nordic UART Service (NUS) and parses the `[TAG] name detail` lines | Reuses the tested shell; every check works in the app automatically. Board must accept connections. |
| C | Custom GATT service, one characteristic per check | Tidier data, but every new check needs firmware and app changes. |

Ryan picked B on 2026-11-21.

## Firmware changes (bring-up app)

Facts checked in nRF Connect SDK v3.4.2: `CONFIG_SHELL_BT_NUS` exists (`nrf/subsys/shell/shell_bt_nus.c`), gives a second shell instance over NUS, and is driven by `shell_bt_nus_init()`, `shell_bt_nus_enable(conn)` on connect and `shell_bt_nus_disable()` on disconnect (sample: `nrf/samples/bluetooth/shell_bt_nus`).

1. **Report goes to the shell that asked.** Today `checks_run_one` / `checks_run_all` print with `printk`, which only reaches the UART. Change both to take an output sink:
   `typedef void (*report_out_t)(void *ctx, const char *line);`
   Boot passes a `printk` sink; the `test` command passes one that calls `shell_print(sh, ...)`. Over UART the output is unchanged.
2. **Connectable advertising.** `ble` check advertises connectable (`BT_LE_ADV_CONN_FAST_2`), name in the advertising data as today, NUS service UUID in the scan response. `CONFIG_BT_PERIPHERAL=y`, `CONFIG_BT_MAX_CONN=1`, `CONFIG_SHELL_BT_NUS=y`.
3. **Connection handling.** On connect: `shell_bt_nus_enable(conn)`. On disconnect: `shell_bt_nus_disable()`. On `recycled`: restart advertising with the same name. No pairing (see open question 1).
4. **`ble` check while connected.** Connectable advertising stops when a phone connects. `test ble` then reports PASS `connected, advertising paused` instead of a stale "advertising as".
5. **Two consoles at once.** UART and BLE shells can each run `test`. A mutex around `checks_run_one` and `checks_run_all` stops two runs interleaving (this was a deferred review finding; it now matters).
6. **Shell stack.** `CONFIG_SHELL_STACK_SIZE=4096`, since a BLE-shell `test` runs float formatting and possibly `bt_enable` on the shell thread (deferred review finding).
7. No change to the boot report, check order, or report line format.

## Android app

### Stack (my call)

- Kotlin, Jetpack Compose, single activity, Android Gradle Plugin and Kotlin versions as created by the current Android Studio.
- `minSdk 31` (Android 12): BLE permissions are just `BLUETOOTH_SCAN` and `BLUETOOTH_CONNECT`, no location permission. See open question 2.
- Plain Android BLE APIs (`BluetoothLeScanner`, `BluetoothGatt`) wrapped in one small class; no third-party BLE library.
- Package `dev.lapbuddy.bringup`, app name "lapbuddy test".
- Project at `code/apps/android/`.

### Screens

Scan screen:

```
lapbuddy test                     [Scanning ●]
-------------------------------------------
XIAO-7D74   C3:C4:60:52:7D:74   -48 dBm ▂▄▆█
XIAO-EAEA   ...:EA:EA           -63 dBm ▂▄▆
SWIM-3F2A   ...:3F:2A           -81 dBm ▂▄
-------------------------------------------
Only boards named XIAO-* or SWIM-* are shown.
```

Board screen (after tapping one):

```
XIAO-7D74   -50 dBm   Connected        [Disconnect]
[ Run all ]  imu  ble  flash  display  motor  button ...
-------------------------------------------------
PASS  imu      lsm6ds3tr-c@6a |a| 9.81 m/s2, INT1 ok
SKIP  pmic     not on this board
FAIL  flash    JEDEC 00 00 00, no reply
...
2 passed, 1 failed, 7 skipped
-------------------------------------------------
[ Results | Console ]
```

- The check buttons come from the board's own `test` reply (`checks: pmic vio ...`), so new checks appear automatically.
- Console tab: scrolling text of everything received, plus a text box to send any command.
- Results stay on screen after a disconnect until the next run.

### Parsing (unit-tested on the JVM)

- Strip ANSI colour codes and the shell prompt.
- Result line: `^\[(PASS|FAIL|SKIP|WAIT)\] (\S+) +(.*)$`.
- Summary line: `^\d+ passed, \d+ failed(, \d+ skipped)?(, \d+ waiting)?$`.
- Check list: `^checks: (.+)$`, names split on spaces.
- NUS delivers text in chunks of up to MTU − 3 bytes; the parser buffers until newline.

## Verification

- Firmware: `scripts/build.sh` clean; on the XIAO, the boot report and serial `test all` are unchanged; the app connects, `Run all` shows the same lines as the serial console; disconnect and the board is visible in the scan list again within 2 s; reconnect works; `test ble` while connected says `connected, advertising paused`.
- App: JVM unit tests for the parser (chunked input, colour codes, unknown tags ignored); manual run on Ryan's phone against both XIAO boards.

## Left to the builder

- Exact Compose layout, colours, icons.
- MTU request size, scan settings, reconnect behaviour beyond "Disconnect button and back".
- How the app waits for a command to finish (summary line, or prompt).

## Decisions from Ryan (2026-11-21)

1. **Pairing:** none for now. Anyone in BLE range can connect and run `test`; acceptable for a bench tool. Revisit before any active Phase 2 check is used away from the bench.
2. **Phone:** Android 12 or newer, so `minSdk 31` stands.
