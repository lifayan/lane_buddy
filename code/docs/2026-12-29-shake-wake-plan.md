# Shake-to-Wake Check Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A board woken from off by the IMU's acceleration jump stays on only if the gyro then sees
a real back-and-forth shake; a drop or knock sends it straight back to off, with nothing visible.

**Architecture:** A pure-C decision (`src/logic/shake_check.c`, host-tested) counts direction
reversals of fast rotation on any gyro axis. A Zephyr `SYS_INIT(APPLICATION)` hook
(`src/shake_wake.c`) runs before the static threads (LED, BLE, power, shells) start: on a System
OFF wake whose IMU wake latch is set (and the USR button is not held), it turns the gyro on, feeds
the decision for up to the window, and either continues booting or re-arms the shake watch and
powers off again. A host replay script checks the rule on the 29 Dec recordings.

**Tech Stack:** NCS v3.4.2 / Zephyr on XIAO nRF54L15, LSM6DS3TR-C over I2C (raw register access as
in `imu_dev.c`), plain C11 host tests, Python (numpy) replay.

**Spec:** `code/docs/2026-12-29-shake-wake-design.md` (approved 2026-12-29, data section included).

## Global Constraints

- Rule: wake when the rotation reverses direction at least **2** times with each swing faster than
  **8 rad/s** on the same gyro axis, within **1.5 s** of the gyro starting. Kconfig defaults:
  `CONFIG_BRINGUP_SHAKE_REVERSALS=2`, `CONFIG_BRINGUP_SHAKE_RAD_S_X10=80`,
  `CONFIG_BRINGUP_SHAKE_WINDOW_MS=1500`; `CONFIG_BRINGUP_SHAKE_WAKE_MG=0` (button only) disables the
  whole check as today.
- Stage 1 (the accel wake from System OFF) is unchanged: `imu_dev_arm_wake`, 26 Hz, > 2 g jump.
- The USR button always wakes the board with no check. A System OFF wake with the button held, or
  with the IMU wake latch not set, is a button wake.
- Nothing visible before the decision: no LED, no BLE advertising, no shell output beyond printk.
- A rejected wake goes back to System OFF with the shake watch re-armed, exactly as `power_off()`
  leaves the board (IMU watch on, flash in deep power-down, button wake armed, latches cleared).
- The check must decide early on a clear shake (stop as soon as the reversal count is reached).
- Log lines (printk, seen over USB): `power: shake check passed, N reversals in T ms`,
  `power: shake check failed, N reversals, back to off`, and
  `power: shake check took T ms to the first gyro sample`.
- RAM ≤ 176 KiB (171.0 KiB now). No change to recording, reports or the page/app.
- On battery the board can't be watched over USB (with USB in, the XIAO's debugger wakes a board
  that has just turned off), so rejected wakes are counted across System OFF in a retained register
  or retained RAM and shown by a new shell command `power wakes` →
  `power: 3 wakes rejected since the last start, last 1 reversals, first gyro sample after 412 ms`
  (counts reset when a wake is accepted or the button turns it on; `power wakes` also shows the
  accepted wake's own numbers as `power: started by a shake, 4 reversals in 380 ms, first gyro sample after 410 ms`
  or `power: started by the button` / `power: started by power-up or reset`).

## Review Focus

1. A button press that wakes the board while the IMU latch is also set (button wake during a
   knock) → treated as a button wake, no check.
2. A rejected wake repeated many times (board in a bag) → each goes back to off; the board never
   ends up on with BLE, never in a boot loop that drains the battery faster than a few ms each.
3. The IMU not answering at wake (I2C error) → boot normally (fail open), log it.
4. A shake that continues after the check passed → the rest of the boot (imu_dev_get's soft reset,
   recording autostart) still works; the latch is cleared so the next power-off can arm again.
5. An MCUboot test image on its first boot (not confirmed yet) rejected by the check → the next
   real wake still boots that image (the confirm only happens after BLE is up; a rejected wake must
   not count as a failed boot). Note what MCUboot does in the report.

---

### Task 1: Shake decision (host-tested) and replay check

**Files:**
- Create: `code/firmware/recording/bringup/src/logic/shake_check.c`, `shake_check.h`
- Modify: `code/firmware/recording/bringup/tests/host/test_logic.c`, `tests/host/run.sh`
- Create: `code/scripts/shake_replay.py`

**Interfaces:**
- Produces (plain C, no Zephyr):
  ```c
  struct shake_cfg { float rad_s; int reversals; uint32_t window_ms; };
  struct shake_state { /* per-axis last swing sign, reversal counts, elapsed ms */ };
  void shake_reset(struct shake_state *s, const struct shake_cfg *c);
  /* One gyro sample (rad/s, x y z) dt_ms after the previous one. Returns SHAKE_MORE, SHAKE_YES
   * (reached the reversal count) or SHAKE_NO (window over). */
  enum shake_verdict shake_feed(struct shake_state *s, const float g[3], uint32_t dt_ms);
  int shake_reversals(const struct shake_state *s); /* best axis so far */
  ```
- A reversal: on one axis, a swing beyond +rad_s after one beyond −rad_s (or the reverse); samples
  between ±rad_s don't change the last sign. The first swing is not a reversal.

- [ ] **Step 1: Failing tests** in `test_logic.c`: `shake_one_spin_is_no` (one swing to +12 then
  rest → NO at 1500 ms, 0 reversals); `shake_bounce_is_no` (+12, −9, rest → 1 reversal, NO);
  `shake_back_and_forth_is_yes` (±12 at 4 Hz → YES before 1500 ms, reversals 2);
  `shake_slow_swings_ignored` (±6 at 4 Hz → NO); `shake_axes_not_mixed` (+12 on x then −12 on y
  → 0 reversals); `shake_window_ends` (swings start at 1600 ms → NO).
- [ ] **Step 2: Run** `code/firmware/recording/bringup/tests/host/run.sh` → compile failure.
- [ ] **Step 3: Implement** `shake_check.c`.
- [ ] **Step 4:** `shake_replay.py <dir>`: reads `A_drops.bin`, `B_knocks.bin`, `C_shakes.bin`
  (raw 12-byte samples: 6 × int16 LE, accel ÷100 m/s², gyro ÷1000 rad/s, 104 Hz), finds stage-1
  triggers (every 4th sample = 26 Hz, any axis |Δ| > 19.6 m/s², first trigger per 3 s), applies the
  same rule from trigger + `--start` s (default 0.1) and prints per event the reversals and verdict,
  then `SHAKE PASS` if every A/B event is NO and every C event is YES, else `SHAKE FAIL`. Run it
  against `records/records/29_dec_shake` at `--start 0.1` and `0.3`: expected `SHAKE PASS` both.
  (The recordings are not committed; the script and its result in the report are.)
- [ ] **Step 5: Run** host tests → `all logic tests passed`; `code/scripts/build.sh` → no warnings.
- [ ] **Step 6: Commit**: "shake check: wake only on back-and-forth rotation (logic and replay)".

### Task 2: Check at wake in the firmware

**Files:**
- Create: `code/firmware/recording/bringup/src/shake_wake.c`
- Modify: `src/imu_dev.c/.h` (export what the check needs: reading/clearing the wake latch, turning
  the gyro on at 104 Hz ±2000 dps and reading one gyro sample by raw registers, re-arming),
  `src/power.c` (factor the "go to System OFF" tail of `power_off()` into
  `void power_enter_off(void)` used by both), `Kconfig` (the three settings), `CMakeLists.txt`

**Interfaces:**
- Consumes Task 1's `shake_reset/shake_feed/shake_reversals`.
- `SYS_INIT(shake_wake_init, APPLICATION, 0)`: runs only when `NRF_RESET->RESETREAS` has OFF set,
  `CONFIG_BRINGUP_SHAKE_WAKE_MG > 0`, the button reads released, and the IMU's `WAKE_UP_SRC` has
  WU_IA set. Must not clear RESETREAS (power.c logs and uses it later). Reads gyro by polling
  STATUS_REG GDA (no interrupts, no sensor driver — the IMU is `zephyr,deferred-init`, and
  `imu_dev_get` later soft-resets it as today).
- Gyro set-up for the check: CTRL2_G = 104 Hz, 2000 dps (sensitivity 70 mdps/LSB); keep the accel
  as armed. Discard samples until the gyro has settled (datasheet turn-on time; note the value).

- [ ] **Step 1: Failing test**: none host-side beyond Task 1 (Zephyr glue); instead add a host test
  for any new pure helper (e.g. raw gyro bytes → rad/s at 2000 dps: `0x0F, 0x01` (271) → 0.3311).
- [ ] **Step 2: Implement** the hook, the imu_dev helpers, `power_enter_off`, Kconfig, the retained
  counters and the `power wakes` command (pure formatting of its lines in `src/logic`, host-tested).
- [ ] **Step 3: Run** `code/scripts/build.sh` → host tests pass, no warnings, RAM ≤ 176 KiB.
- [ ] **Step 4: Commit**: "power: a shake wake stays on only after the gyro sees a real shake".

### Task 3: On the board (with Ryan)

- [ ] Update XIAO-7D74 over Bluetooth. On battery only: power off; drop it 5× on the table and 3×
  on a cushion, tap and knock it → it stays off (no LED). Shake it 5× (2 s each) → it turns on
  every time; after each, `power wakes` over BLE shows the rejected count and the accepted wake's
  numbers. Press USR → on, no check. Note `took T ms to the first gyro sample` and the reversal counts. Repeat a few drops
  with the board in a bag. Check `rec`, reports and BLE still work after a shake wake.
