# Bring-up firmware for XIAO nRF54L15 Sense and SWIM v0.9.1: design

Status: draft for Ryan's approval, 2026-11-20. Phase 1 (XIAO Sense) is what gets built next.

## Why

The first SWIM v0.9.1 boards (2×4 panel, ordered 2026-11-15) need a firmware that checks each part on its own, so that a fault can be traced to one chip or one solder joint. The same firmware also runs on the XIAO nRF54L15 Sense, so the toolchain, BLE and shared code can be proven before SWIM boards arrive.

## Goals

- One project with two board targets: `xiao_nrf54l15/nrf54l15/cpuapp` (XIAO Sense) and `swim/nrf54l15/cpuapp` (custom).
- At power-on, run the checks that only read, and print one PASS / FAIL / SKIP line per part.
- Run the checks that drive hardware or change data only when asked, from a serial shell.
- `test all` runs every check in a fixed order, so checking all 8 panel boards is quick.
- On the XIAO, run the checks for the parts it has and mark the rest SKIP.

## Phases

Ryan chose on 2026-11-20 to build for the XIAO Sense first and settle how to flash SWIM later.

- **Phase 1: XIAO Sense. Done 2026-11-21** on two XIAO nRF54L15 Sense boards (`XIAO-7D74`, `XIAO-EAEA`): boot report `2 passed, 0 failed, 8 skipped`, BLE seen on a phone. Flash with `code/scripts/flash.sh`, not plain `west flash`: the SDK board's OpenOCD load loses the last partial 16-byte line of the image. The XIAO IMU is started by the imu check (`zephyr,deferred-init`), because it needs ~35 ms after power-up.
- **Phase 1 (original scope): XIAO Sense.** Toolchain install, project layout, the shared check framework, report format and shell, plus the checks the XIAO can run: `imu`, `ble`, and an LED heartbeat. Everything SWIM-only prints SKIP. Done when it builds cleanly and the boot report and BLE advertising are confirmed on a real XIAO Sense.
- **Phase 2 (later): SWIM.** The SWIM board definition and the `pmic`, `vio`, `lfxo`, `battery`, `flash`, `display`, `motor` and `button` checks. This waits for the probe choice and the battery capacity.

Phase 1 must not box in Phase 2. Checks are keyed off devicetree nodes, not board names, so SWIM drops in as a new board folder plus new check files, with no rework.

## Non-goals

- Product features: lap counting, screens, BLE services, data logging.
- Low-power modes, sleep current, firmware updates over BLE.
- The XIAO Sense microphone (SWIM has none).
- Production test fixtures or automated pass/fail over the factory line.

## Anti-goals (a failure even if it builds)

- The motor, display or charger switching on without a command.
- Erasing or writing flash outside one scratch sector.
- Charging the battery faster than it is rated for.
- SWIM-only settings leaking into the XIAO build, or the reverse.

## Approaches considered

| | Approach | Trade-off |
|---|---|---|
| A | Every check runs automatically at boot. | Simplest, but drives the motor and display on a board that may have a fault. |
| B | Every check is a shell command. | Best for isolating faults, slow across 8 boards. |
| **C (picked)** | Read-only checks at boot, active checks by command, `test all` for everything. | Slightly more code. Protects a faulty board and stays quick on good ones. |

Ryan picked C on 2026-11-20.

## Hardware facts this design relies on

From `kicad_v0.9.1/swim.net`, which is the source of truth (`design.py` still carries older pin maps).

| Function | nRF54L15 pin | Notes |
|---|---|---|
| I2C SCL / SDA | P1.08 / P1.07 | Shared by nPM1300 (0x6B) and LSM6DSV16X (0x6A). 10 k pull-ups to VIO. |
| PMIC_IRQ | P1.04 | nPM1300 GPIO0 used as host interrupt. |
| IMU_INT1 | P1.06 | INT2 not connected. |
| MOTOR_EN | P1.05 | Gate of Q1 via 100 Ω, 100 k pull-down. Motor runs from VSYS. |
| SPI SCK / MOSI / MISO | P2.01 / P2.02 / P2.04 | SPIM00 fixed pins. Shared by flash and display. |
| FLASH_CS | P2.05 | Active low. WP# and RESET# pulled up, no GPIO. |
| LCD_SCS | P2.03 | **Active high** (Sharp), 100 k pull-down. |
| LCD_DISP / LCD_EXTCOMIN | P2.07 / P1.13 | EXTMODE tied high, so COM inversion uses the EXTCOMIN pin. |
| UART TX / RX | P0.03 / P0.04 | Test points TP9 / TP10. |
| SWDIO / SWDCLK / NRESET | dedicated | Test points TP1 / TP2 / TP3. |
| LFXO | P1.00 / P1.01 | 32.768 kHz, CL 9 pF (C97603). C2 / C3 not fitted, so internal load caps. |
| Main regulator | DCC / DECD | L1 4.7 µH fitted, so DC/DC mode. |

Power: nPM1300 BUCK1 = VIO (MCU, IMU, flash, display), boots at 2.7 V from R5. BUCK2 = V3V0, only on TP11. Side key goes to nPM1300 SHPHLD. Charge LED on nPM1300 LED0. Thermistor TH1 is 10 k, B 3380.

Parts that shape the checks:
- Flash fitted is GD25Q128E (16 MB, 2.7–3.6 V, JEDEC ID C8 40 18). The design also allowed MX25R6435F (8 MB, C2 28 17), so both IDs pass.
- The flash's minimum supply equals VIO's boot voltage, and the display wants 3.0 V, so firmware raises VIO before testing either.

## Design

### Toolchain (my call)

- nRF Connect SDK **v3.4.2**, the newest stable release (v3.5 is still a preview), installed with Nordic's `nrfutil sdk-manager` so builds run from the terminal. The nRF Connect VS Code extension can use the same install.
- `brew install openocd` for flashing the XIAO through its onboard debugger.
- SWIM is flashed over SWD from TP1–TP3 with an external probe (see open questions).

### Project layout (my call)

```
lapbuddy/code/
  docs/                         this design
  firmware/bringup/
    CMakeLists.txt  prj.conf  Kconfig
    boards/
      lapbuddy/swim/            out-of-tree SWIM board definition
      xiao_nrf54l15_nrf54l15_cpuapp.overlay
    src/
      main.c                    boot sequence and summary
      report.c/.h               PASS / FAIL / SKIP lines
      checks/                   one file per part: pmic, lfxo, battery, imu,
                                flash, ble, display, motor, button
      shell.c                   `test` and helper commands
  scripts/build.sh              builds both targets
```

Each check is skipped when its devicetree node is absent, so one source tree serves both boards with no `#ifdef BOARD`.

### SWIM board definition

Board target `swim/nrf54l15/cpuapp`, based on the nRF54L15 SoC files the XIAO uses.

- `uart30` on P0.03 / P0.04 at 115200 for console and shell. RTT also on, so logs work through the SWD probe with no serial adapter.
- `i2c22` on P1.07 / P1.08 at 100 kHz, holding `nordic,npm1300` at 0x6B (host interrupt on P1.04 via nPM GPIO0, regulators, charger, LED0 as charging indicator) and `st,lsm6dsv16x` at 0x6A (INT1 on P1.06).
- `spi00` with two chip selects: `jedec,spi-nor` on P2.05 active low, and `sharp,ls0xx` 160 × 68 on P2.03 active high, with `disp-en-gpios` P2.07 and `extcomin-gpios` P1.13. The display gets its own lower `spi-max-frequency`.
- `pwm20` channel on P1.05 for the motor.
- `vregmain` in DC/DC mode, LFXO with internal load caps for a 9 pF crystal, HFXO per the Raytac AN54LV-15 spec.
- Charger disabled in devicetree until the battery capacity is confirmed (see open questions).

### What runs at boot (read-only)

| Order | Check | PASS when |
|---|---|---|
| 1 | `pmic` | nPM1300 answers on I2C. |
| 2 | `vio` | BUCK1 set to 3.0 V and the PMIC reads it back. |
| 3 | `lfxo` | 32.768 kHz crystal starts within the timeout. |
| 4 | `battery` | PMIC reports VBAT, VBUS present or absent, and NTC temperature. Fails only if VBAT is outside 3.0–4.3 V or the temperature is outside 0–45 °C. |
| 5 | `imu` | LSM6DSV16X reads, the acceleration magnitude is 9.8 m/s² ± 15 % with the board at rest, and a data-ready interrupt arrives on INT1. |
| 6 | `flash` | JEDEC ID matches one of the two expected parts and SFDP reports the matching size. |
| 7 | `ble` | Advertising starts as `SWIM-xxxx` (last 4 hex digits of the device address), so range can be checked with the nRF Connect phone app. |

Order matters: VIO is raised before the flash and display are touched.

Text sketch of the boot output:

```
=== lapbuddy bring-up 0.1  swim/nrf54l15/cpuapp ===
[PASS] pmic     nPM1300 at 0x6B
[PASS] vio      BUCK1 3.00 V
[PASS] lfxo     32.768 kHz running
[PASS] battery  VBAT 3.92 V, no VBUS, 24 C
[PASS] imu      LSM6DSV16X |a| 9.79 m/s2, INT1 ok
[PASS] flash    C8 40 18 GD25Q128E 16 MB
[PASS] ble      advertising as SWIM-3F2A
[WAIT] display  type: test display
[WAIT] motor    type: test motor
[WAIT] button   type: test button
7 passed, 0 failed, 3 waiting
```

### Shell commands (drive hardware, only when asked)

- `test display`: refuses unless VIO is at least 2.9 V. Draws a checkerboard, then "SWIM OK", with EXTCOMIN toggling at about 1 Hz. You confirm by eye.
- `test motor`: 50 % duty for 300 ms. `motor <percent> <ms>` for manual use, capped at 2000 ms.
- `test button`: waits up to 10 s for a side-key press, which arrives as an nPM1300 event on PMIC_IRQ, so it also proves that interrupt line.
- `test flash`: erases, writes and verifies the last 4 KB sector only.
- `test all`: the boot checks, then the four above in order.
- `test <name>` re-runs any single check. `vio <mV>` sets BUCK1 between 2700 and 3000 mV.

### XIAO Sense behaviour

Console on the onboard USB serial port. Runs `imu` (LSM6DS3TR-C through Zephyr's `st,lsm6dsl` driver, with its power switch on), `ble` and an LED blink. `pmic`, `vio`, `battery`, `flash`, `display`, `motor` and `button` print SKIP. The XIAO's own SPI flash and nPM1300 are not described upstream, so they stay out.

### Verification

- `scripts/build.sh` builds both targets from clean with no warnings.
- On the XIAO, flash it, read the boot report and see `SWIM-xxxx`-style advertising (named `XIAO-xxxx` there) on a phone.
- On SWIM, the first board is checked with you watching, one command at a time, before `test all` is used on the rest.
- Unit tests are left out because Zephyr's host test target does not run on macOS, and the logic worth testing is small. That's my call.

## Left to the builder

- Exact Kconfig options, thread stack sizes, log levels.
- Whether the PMIC event for the side key is a press, a release or both.
- Exact LFXO load-capacitance value from the binding's definition, and HFXO settings from the Raytac spec.
- Whether the nPM1300 driver needs extra devicetree settings to take BUCK1 over from the VSET1 pin.
- Display SPI frequency, within the Sharp datasheet limit.

## Deferred to Phase 2 (Ryan to answer then)

1. Which SWD probe will flash SWIM, and is there a USB-serial adapter for TP9 / TP10?
2. Battery capacity of the 401225 cell, to set the charge current.
