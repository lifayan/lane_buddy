# Bring-up firmware Phase 1 (XIAO Sense) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A Zephyr / nRF Connect SDK bring-up firmware that builds for the XIAO nRF54L15 Sense, prints a PASS / FAIL / SKIP / WAIT report at boot, runs checks again from a serial shell, and is laid out so SWIM drops in during Phase 2.

**Architecture:** One application in `code/firmware/bringup`. Each check is a small file exposing `present()` and `run()`, listed in one ordered table, and every `present()` is decided by devicetree, never by board name. Report formatting, the IMU magnitude rule and the BLE name rule live in plain C with no Zephyr headers (`src/logic/`), so they are unit-tested on the Mac with clang.

**Tech Stack:** nRF Connect SDK v3.4.2 (Zephyr, SoftDevice Controller), `nrfutil sdk-manager`, Homebrew OpenOCD, Zephyr shell over `uart20`, clang for host tests.

**Spec:** `code/docs/2026-11-20-bringup-firmware-design.md` (approved 2026-11-21). Read it first.

## Global Constraints

- nRF Connect SDK **v3.4.2** exactly (checked 2026-11-21: newest stable; v3.5 is preview).
- Board target `xiao_nrf54l15/nrf54l15/cpuapp`. No `#ifdef` on board names anywhere; board differences go in devicetree or `boards/<board>.conf`.
- Report line: `[TAG] ` + name left-aligned in 8 columns + one space + detail. Tags `PASS`, `FAIL`, `SKIP`, `WAIT`.
- Check order: `pmic`, `vio`, `lfxo`, `battery`, `imu`, `flash`, `ble` (read-only, run at boot), then `display`, `motor`, `button` (active, WAIT at boot).
- Active checks never run at boot. Nothing drives the motor, display, charger or flash writes in Phase 1.
- IMU at rest passes when |a| is within 9.80665 m/s² ± 15 %, i.e. 8.336 to 11.278 m/s².
- BLE name: board prefix + `-` + last 4 hex digits of the identity address, uppercase (`XIAO-3F2A`; `SWIM-xxxx` in Phase 2).
- Build must finish with no warnings (`CONFIG_COMPILER_WARNINGS_AS_ERRORS=y`).
- `lapbuddy` is a git repository (branch `master`, initialised 2026-11-21). Each task ends with one commit of only that task's files (`git add <paths>`, never `git add -A`), message `bringup: <task name>`. Build output (`code/firmware/bringup/build/`) is ignored via `.gitignore` in Task 3.
- Free disk was 27 GB on 2026-11-21. Stop and tell Ryan if under 15 GB before installing the SDK.

## Review Focus

1. **Serial port opened after reset:** the XIAO's USB serial bridge drops output sent before the terminal opens. Ryan expects `test all` to print the full report again, with summary. Covered in Task 4, step 6.
2. **Board held in the hand at boot:** `imu` fails with a hint, and `test imu` passes once the board is set down. Covered by the host test `imu_out_of_range_message` (Task 2) and Task 4, step 6.
3. **Running a check twice:** `test imu` and `test ble` run again and give the same result, with no `-EALREADY` from Bluetooth, no stacked IMU callbacks and no crash. Task 4, step 6.
4. **Bad shell input:** `test`, `test nosuch` and `test IMU` list the valid names, and the last two return an error. Task 4, step 6.
5. **IMU power switch:** if the sensor's switched rail (`pdm_imu_pwr`, P0.01) isn't up when the driver starts, the check says `not ready (power rail?)` instead of hanging. Task 3, step 5.

---

### Task 1: Toolchain installed and a stock sample flashed

**Files:**
- Create: `code/scripts/env.sh` (sets `NCS_VERSION=v3.4.2` and a `ncs()` wrapper that runs a command inside the SDK toolchain)

**Interfaces:**
- Produces: `source code/scripts/env.sh; ncs west <args>` runs `west` from the v3.4.2 toolchain with `ZEPHYR_BASE` set. All later tasks use this.

- [ ] **Step 1: Check free disk.** Run `df -h ~`. Expected: at least 15 GB available.
- [ ] **Step 2: Install tools.** `brew install --cask nrfutil` and `brew install openocd`. Expected: `nrfutil --version` and `openocd --version` both print versions.
- [ ] **Step 3: Install the SDK.** `nrfutil install sdk-manager`, then install toolchain and SDK v3.4.2 with `nrfutil sdk-manager` (check exact syntax with `nrfutil sdk-manager --help`; default location `~/ncs`). Expected: `nrfutil sdk-manager list` shows v3.4.2 installed for both SDK and toolchain.
- [ ] **Step 4: Write `env.sh`.** The `ncs()` wrapper uses `nrfutil sdk-manager toolchain launch --ncs-version v3.4.2` and sources `zephyr/zephyr-env.sh` from the SDK. Expected: `source code/scripts/env.sh && ncs west --version` prints a west version.
- [ ] **Step 5: Build stock blinky.** `ncs west build -p always -b xiao_nrf54l15/nrf54l15/cpuapp -d "$SCRATCH/blinky" ~/ncs/v3.4.2/zephyr/samples/basic/blinky`, where `$SCRATCH` is the session scratchpad (the stock sample is throwaway, so it stays out of the project). Expected: `zephyr.hex` produced, no errors.
- [ ] **Step 6: Flash it (needs Ryan's XIAO plugged in).** `ncs west flash -d <same dir>`. Expected: the XIAO's LED blinks once a second.
  If OpenOCD reports an unknown `nrf54l` target, Homebrew's OpenOCD is too old: try `brew install openocd --HEAD`, then the `nrfutil` runner (`--runner nrfutil`). Report which one worked; later tasks use it.

### Task 2: Plain-C logic with host tests

**Files:**
- Create: `code/firmware/bringup/src/logic/report_fmt.h`, `report_fmt.c`
- Create: `code/firmware/bringup/src/logic/imu_math.h`, `imu_math.c`
- Create: `code/firmware/bringup/src/logic/ble_name.h`, `ble_name.c`
- Test: `code/firmware/bringup/tests/host/test_logic.c`, `code/firmware/bringup/tests/host/run.sh`

**Interfaces:**
- Produces:
  - `enum check_result { CHECK_PASS, CHECK_FAIL, CHECK_SKIP, CHECK_WAIT };`
  - `struct report_tally { int pass, fail, skip, wait; };`
  - `const char *report_tag(enum check_result r);` returns `"PASS"` etc.
  - `void report_tally_add(struct report_tally *t, enum check_result r);`
  - `int report_format_line(char *out, size_t len, enum check_result r, const char *name, const char *detail);` snprintf semantics.
  - `int report_format_summary(char *out, size_t len, const struct report_tally *t);` always `P passed, F failed`, then `, S skipped` and `, W waiting` only when non-zero.
  - `#define IMU_G 9.80665f`, `bool imu_at_rest(float ax, float ay, float az, float *mag_out);`
  - `int imu_format_fail(char *out, size_t len, float mag);`
  - `int ble_name_format(char *out, size_t len, const char *prefix, const uint8_t addr[6]);` with `addr` little-endian as Zephyr stores it.

- [ ] **Step 1: Write the failing tests** in `test_logic.c`, a single `main()` with an `EXPECT_STR` / `EXPECT_TRUE` macro that counts failures and exits non-zero:

```c
/* line_pads_name_to_8 */
report_format_line(b, sizeof b, CHECK_PASS, "pmic", "nPM1300 at 0x6B");
EXPECT_STR(b, "[PASS] pmic     nPM1300 at 0x6B");
report_format_line(b, sizeof b, CHECK_WAIT, "display", "type: test display");
EXPECT_STR(b, "[WAIT] display  type: test display");
/* line_truncates_safely */
EXPECT_TRUE(report_format_line(b, 10, CHECK_FAIL, "imu", "long detail") >= 10 && strlen(b) == 9);
/* summary_omits_zero_skip_and_wait */
t = (struct report_tally){7, 0, 0, 3};
report_format_summary(b, sizeof b, &t); EXPECT_STR(b, "7 passed, 0 failed, 3 waiting");
t = (struct report_tally){2, 0, 8, 0};
report_format_summary(b, sizeof b, &t); EXPECT_STR(b, "2 passed, 0 failed, 8 skipped");
/* imu_bounds */
EXPECT_TRUE(imu_at_rest(0, 0, 9.81f, &m));
EXPECT_TRUE(imu_at_rest(0, 8.34f, 0, &m));
EXPECT_TRUE(!imu_at_rest(0, 0, 8.33f, &m));
EXPECT_TRUE(!imu_at_rest(0, 0, 11.29f, &m));
EXPECT_TRUE(!imu_at_rest(0, 0, 0, &m));          /* sensor returning zeros */
/* imu_out_of_range_message */
imu_format_fail(b, sizeof b, 14.2f);
EXPECT_STR(b, "|a| 14.20 m/s2 outside 8.34-11.28, keep board still and run: test imu");
/* ble_name_uses_last_two_bytes */
uint8_t a[6] = {0x2A, 0x3F, 0x11, 0x22, 0x33, 0xC4};
ble_name_format(b, sizeof b, "XIAO", a); EXPECT_STR(b, "XIAO-3F2A");
uint8_t z[6] = {0x0B, 0x00, 0, 0, 0, 0};
ble_name_format(b, sizeof b, "SWIM", z); EXPECT_STR(b, "SWIM-000B");
```

- [ ] **Step 2: Write `run.sh`** to compile `test_logic.c` plus the three `.c` files with `cc -std=c11 -Wall -Wextra -Werror -lm` into the scratchpad and run it. Run it. Expected: compile fails (headers missing).
- [ ] **Step 3: Implement the three logic modules** with the signatures above. No Zephyr headers; `stdint.h`, `stdbool.h`, `stdio.h`, `math.h` only.
- [ ] **Step 4: Run `tests/host/run.sh`.** Expected: `all logic tests passed`, exit 0.

### Task 3: Firmware skeleton with the check table, boot report and IMU check

**Files:**
- Create: `code/firmware/bringup/CMakeLists.txt`, `prj.conf`, `Kconfig`
- Create: `code/firmware/bringup/boards/xiao_nrf54l15_nrf54l15_cpuapp.conf`
- Create: `code/firmware/bringup/src/checks.h`, `src/checks.c` (table and runner)
- Create: `code/firmware/bringup/src/main.c`, `src/heartbeat.c`
- Create: `code/firmware/bringup/src/checks/imu.c`, `src/checks/phase2_stubs.c`
- Create: `code/scripts/build.sh`

**Interfaces:**
- Consumes: Task 2's logic API; Task 1's `ncs` wrapper.
- Produces:
  - `struct check_def { const char *name; bool active; bool (*present)(void); enum check_result (*run)(char *detail, size_t len); };`
  - `extern const struct check_def checks[]; extern const size_t checks_count;` in the Global Constraints order.
  - `const struct check_def *checks_find(const char *name);` exact, case-sensitive match, NULL if none.
  - `enum check_result checks_run_one(const struct check_def *c, bool at_boot, struct report_tally *t);` absent → SKIP `not on this board`; `active && at_boot` → WAIT `type: test <name>`; otherwise calls `run()`. Prints the line with `printk` and adds it to the tally.
  - `void checks_run_all(bool at_boot);` header line `=== lapbuddy bring-up 0.1  <CONFIG_BOARD_TARGET> ===`, every check, then the summary.
  - Kconfig `BRINGUP_BLE_NAME_PREFIX` (string, default `"SWIM"`); the XIAO `.conf` sets `"XIAO"`.

- [ ] **Step 1: Write the app files.** `CMakeLists.txt` adds `src/*.c`, `src/checks/*.c`, `src/logic/*.c`. `prj.conf`: `CONFIG_SENSOR=y`, `CONFIG_I2C=y`, `CONFIG_GPIO=y`, `CONFIG_FPU=y`, `CONFIG_CBPRINTF_FP_SUPPORT=y`, `CONFIG_COMPILER_WARNINGS_AS_ERRORS=y`. XIAO `.conf`: the prefix plus `CONFIG_LSM6DSL_TRIGGER_GLOBAL_THREAD=y` (IMU INT1 is `irq-gpios` P0.02 on the XIAO).
- [ ] **Step 2: `phase2_stubs.c`.** `pmic`, `vio`, `lfxo`, `battery`, `flash`, `display`, `motor`, `button`: `present()` returns `false`, `run()` returns SKIP `not implemented until Phase 2`. Comment at top: Phase 2 replaces each with a real file keyed off its devicetree node.
- [ ] **Step 3: `imu.c`.** `present()` is `DT_NODE_EXISTS(DT_ALIAS(imu0))`. `run()`, in this order, each failure returning FAIL with the quoted detail:
  1. `device_is_ready` false → `not ready (power rail?)`.
  2. Fetch and read `SENSOR_CHAN_ACCEL_XYZ` → error `read error <err>`.
  3. `imu_at_rest` false → `imu_format_fail` text.
  4. Set `SENSOR_TRIG_DATA_READY`, wait up to 1000 ms on a `k_sem`, then set the handler back to NULL so re-runs don't stack. Timeout → `no data-ready on INT1`.
  5. PASS → `<DT_NODE_FULL_NAME> |a| 9.79 m/s2, INT1 ok`.
- [ ] **Step 4: `main.c` and `heartbeat.c`.** `main()` calls `checks_run_all(true)`. The heartbeat thread toggles `led0` every 500 ms when `DT_NODE_EXISTS(DT_ALIAS(led0))`; otherwise it isn't built in.
- [ ] **Step 5: `build.sh`.** Runs host tests, then `ncs west build -p always` for each target in a `TARGETS` list (Phase 1: XIAO only, with the SWIM line commented out for Phase 2). Build dirs go in `code/firmware/bringup/build/<board-with-underscores>`. Run it. Expected: host tests pass, build succeeds, zero `warning:` lines in the log.
- [ ] **Step 6: Flash and read the report (Ryan's XIAO).** Open the XIAO's serial port at 115200 (`/dev/cu.usbmodem*`), then press reset. Expected, with the board lying still:

```
=== lapbuddy bring-up 0.1  xiao_nrf54l15/nrf54l15/cpuapp ===
[SKIP] pmic     not on this board
[SKIP] vio      not on this board
[SKIP] lfxo     not on this board
[SKIP] battery  not on this board
[PASS] imu      lsm6ds3tr-c@6a |a| 9.8x m/s2, INT1 ok
[SKIP] flash    not on this board
[SKIP] display  not on this board
[SKIP] motor    not on this board
[SKIP] button   not on this board
1 passed, 0 failed, 8 skipped
```

  `ble` joins in Task 4. LED blinks at 1 Hz. If `imu` says `not ready (power rail?)`, check the build's `zephyr.dts` for `pdm_imu_pwr` and the `gpio-hog` on P0.01 before changing anything.

### Task 4: BLE check and the shell

**Files:**
- Create: `code/firmware/bringup/src/checks/ble.c`, `code/firmware/bringup/src/shell.c`
- Modify: `code/firmware/bringup/prj.conf`, `src/checks.c` (add `ble` to the table after `flash`)

**Interfaces:**
- Consumes: `checks_find`, `checks_run_one`, `checks_run_all` (Task 3); `ble_name_format` (Task 2).
- Produces: shell command `test [name|all]`.

- [ ] **Step 1: Config.** Add `CONFIG_BT=y`, `CONFIG_BT_BROADCASTER=y`, `CONFIG_BT_DEVICE_NAME_DYNAMIC=y`, `CONFIG_SHELL=y`, `CONFIG_SHELL_BACKEND_SERIAL=y`. The console and shell share `uart20` (the board's `chosen` already sets both).
- [ ] **Step 2: `ble.c`.** `present()` is `IS_ENABLED(CONFIG_BT)`. `run()`: `bt_enable` once (a static flag; treat `-EALREADY` as fine), read the identity address, build the name with `ble_name_format(CONFIG_BRINGUP_BLE_NAME_PREFIX, ...)`, `bt_set_name`, then start non-connectable advertising with the name in the advertising data. If advertising is already running, PASS without restarting. Errors → FAIL `bt_enable error <err>` or `adv start error <err>`. PASS → `advertising as XIAO-3F2A`.
- [ ] **Step 3: `shell.c`.** `test` with no argument prints `checks: pmic vio lfxo battery imu flash ble display motor button` and `test all`. `test all` → `checks_run_all(false)`. `test <name>` → run that one check and print its line. An unknown name prints `unknown check '<name>'` then the list, and returns `-EINVAL`.
- [ ] **Step 4: Build with `build.sh`.** Expected: success, zero warnings.
- [ ] **Step 5: Flash, reset, read the report.** Expected: the Task 3 output plus `[PASS] ble      advertising as XIAO-xxxx` before `display`, and summary `2 passed, 0 failed, 8 skipped`. In the nRF Connect phone app, `XIAO-xxxx` appears in the scan list, and the 4 hex digits match the end of its address.
- [ ] **Step 6: Review Focus checks on hardware**, each with its expected result:
  - Close and reopen the terminal without resetting, then type `test all`: full report and summary printed again.
  - Pick the board up, type `test imu`: FAIL with the `keep board still` hint. Put it down, `test imu`: PASS.
  - `test imu` five times, then `test ble` three times: same PASS each time, the phone still shows one `XIAO-xxxx`, no fault or reboot in the log.
  - `test`, then `test nosuch`, then `test IMU`: the first lists checks, and the other two print `unknown check` with the list.
- [ ] **Step 7: Mark Phase 1 done** in the design doc's Phases section with the date and the flash runner that worked (Task 1, step 6).
