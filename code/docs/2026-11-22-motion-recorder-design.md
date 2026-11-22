# Motion recorder (Mac web page) and `rec` shell commands: design

Status: draft for Ryan's approval, 2026-11-22.

## Why

Ryan wants to record the XIAO's motion during testing, pull the recording onto the Mac, see the movement it represents, and clear the board afterwards. No swimming features yet: this is a test tool for the motion sensor, the storage and the BLE link. It replaces the earlier idea of a recording tab in the Android app.

## Goals

- Start and stop a motion recording on the board from a web page on the Mac.
- Download the recording to the Mac as a CSV file, with a progress bar, and delete it from the board.
- Play a recording back: a 3D board that rotates the way the real one did, in sync with accelerometer and gyro charts, with a play button and a scrub slider.
- Open a saved CSV again later, without a board.
- The same commands work from the serial console, `ble_shell.py` and, later, the Android app.

## Non-goals

- Lap counting, stroke detection, or anything swimming-specific.
- Position, path or distance: integrating acceleration twice drifts by metres within seconds, so the page shows orientation only.
- More than one recording on the board at a time.
- SWIM in this round. The storage is chosen through devicetree so SWIM's 8 MB flash can be used in Phase 2 without code changes.
- A hosted website, Safari or Firefox support (Web Bluetooth is Chrome/Edge only).

## Anti-goals (a failure even if it works)

- A download that silently produces a corrupted or incomplete file.
- Recording that breaks the existing boot report, `test` commands or BLE behaviour.
- Losing a recording that has not been downloaded without asking first.

## Approaches considered

| | Approach | Trade-off |
|---|---|---|
| **A (picked)** | New `rec` commands in the existing BLE shell (Nordic UART Service); the page pulls the data in checked blocks | Reuses the tested link and commands work everywhere; text encoding makes a full download take about a minute |
| B | A separate binary GATT service for bulk transfer | 3–5× faster, but more firmware and a second link to test |

Ryan picked A on 2026-11-22. B is worth revisiting for SWIM, whose 8 MB flash would take far longer to empty.

## Firmware (bring-up app)

### Recording

- Sensor: LSM6DS3TR-C (`imu0`, `st,lsm6dsl` driver), accelerometer and gyro both at 104 Hz. The board config already sets `CONFIG_LSM6DSL_ACCEL_ODR=4`; add `CONFIG_LSM6DSL_GYRO_ODR=4` (the gyro is off today). The sensor needs the same deferred start as the imu check (wait 50 ms, `device_init`); share that code rather than copy it.
- Sampling: data-ready on INT1 (already proven by the imu check), one fetch of accel and gyro per sample on a dedicated thread, never in the trigger callback.
- Sample format, 12 bytes, little-endian `int16`: ax, ay, az in 0.01 m/s² (±327 m/s²), then gx, gy, gz in 0.001 rad/s (±32.7 rad/s). Values out of range are clamped.
- Samples are buffered in RAM and written to flash in blocks, so the I2C reads never wait on a flash write.
- Storage: a devicetree-chosen partition. On the XIAO that is `slot1_partition` (0xc2000, 712 KB), unused because the app has no MCUboot. That holds about 60,700 samples ≈ 9 min 44 s at 104 Hz. Recording stops by itself when the partition is full.
- Layout: a header at the start of the partition (magic, format version, sample rate, sample count, uptime at start and stop in ms, CRC of the header), samples after it. The header is written at stop. Start erases the partition first.
- If the board resets mid-recording, the header is missing. `rec info` then reports the recording as "incomplete" and counts the samples written so far by finding the first erased (0xFF) sample. It can still be downloaded.
- The LED shows recording: fast blink while recording, the normal heartbeat otherwise.
- While recording, the imu check reports `[SKIP] imu busy: recording` instead of touching the sensor.

### Shell commands (`rec`)

All replies are single lines, so they parse the same over serial and BLE.

| Command | Reply |
|---|---|
| `rec` or `rec info` | `rec: idle, 0 samples` / `rec: recording, 1234 samples, 11.9 s` / `rec: stored, 8632 samples, 104 Hz, 83.0 s, downloaded no` / `rec: stored (incomplete), 812 samples, 104 Hz` |
| `rec start` | `rec: recording` or `rec: error, <reason>`. Refused with `rec: error, recording not downloaded (rec start force)` when a stored recording has not been read to the end; `rec start force` overwrites it. |
| `rec stop` | `rec: stored, <n> samples, ...` |
| `rec read <offset> <len>` | One or more lines `rec data <offset> <base64> <crc32>`, where `<offset>` is the byte offset into the sample data, each line at most 192 bytes of data, then `rec end <offset> <len>`. Refused while recording. |
| `rec erase` | `rec: idle, 0 samples`. Invalidates the header (fast); the full erase happens at the next start. |

- "Downloaded" means a `rec read` covered the last byte. It is kept in RAM, so it resets to "no" after a reboot. That is the safe direction.
- CRC-32 (IEEE, as in `zlib.crc32`) of the decoded bytes on each data line.

## Web page

### Stack (my call)

- One static page in `code/apps/web/recorder/` (HTML, CSS and plain JavaScript modules), no build step. Served from `localhost` with `python3 -m http.server`, because Web Bluetooth only works on secure origins and `localhost` counts. A short `README.md` gives the command.
- Web Bluetooth in Chrome: `requestDevice` filtered by name prefix `XIAO-` / `SWIM-`, NUS as an optional service. macOS asks once to let Chrome use Bluetooth.
- 3D: three.js, pinned version, loaded from a CDN. Charts: drawn on a `<canvas>` by the page itself.
- Orientation: a Madgwick filter run over the samples in the browser (accel + gyro, no magnetometer). Heading (turning flat on a table) drifts slowly. Tilt and roll stay correct. The page says so in one line under the 3D view.

### Layout

```
lapbuddy recorder
[Connect]  XIAO-EAEA  ● connected                      [Open CSV…]
--------------------------------------------------------------------
Recording   [Start]  [Stop]     ● 01:23 recorded  (9:44 max)
Board copy  stored, 8,632 samples, 83.0 s   [Download]  [Delete]
            Download ▓▓▓▓▓▓▓░░░ 68%  (41 s left)
--------------------------------------------------------------------
┌──────────── 3D board ─────────────┐   accel (m/s²)  x ─ y ─ z ─
│                                   │   ~~~~/\~~~~~~/\~~~~~~
│          ▱▱▱ (rotating)           │   gyro (rad/s)  x ─ y ─ z ─
│                                   │   ~~~\/~~~~~~~~~~\/~~~~
└───────────────────────────────────┘
[▶] ────────●──────────────────── 00:41.3 / 01:23.0   speed [1×]
Heading drifts slowly without a compass; tilt and roll are reliable.
```

- **Download** saves `XIAO-EAEA_2026-11-22T14-05-31.csv`: a comment header (`# board`, `# rate_hz`, `# samples`, `# duration_s`, `# firmware`), then `t_s,ax,ay,az,gx,gy,gz` in SI units. After the download the recording loads into the player.
- **Delete** asks for confirmation if the recording has not been downloaded.
- The board copy line refreshes with `rec info` every second while recording and after each action.
- Time axis: sample index ÷ the rate measured from the header's start and stop uptimes, not the nominal 104 Hz.

### Download

- The page requests blocks of 4,096 bytes with `rec read <offset> 4096`, checks every line's CRC and offset, and asks again for a block that fails (up to 3 tries), then stops with an error naming the offset. A file is only offered when every byte arrived and checked.
- Uses the shell's single-line replies, so it does not depend on the `uart:~$` prompt or the echo.

## Verification

- Firmware: `code/scripts/build.sh` clean (host tests for the sample encoding, header, base64 line format and CRC); boot report and `test all` unchanged except the new gyro being on.
- On the XIAO: record 60 s while turning the board by hand: about 6,240 samples, measured rate within 2 % of 104 Hz. Download over BLE from the page: file matches a serial `rec read` of the same data byte for byte. Measure and report the download speed.
- Fill the partition: recording stops by itself at about 9 min 44 s.
- Reset mid-recording: `rec info` says incomplete, download still works.
- Page: playback shows the board tipping 90° when the real board was tipped 90°, and returning flat; reopening the saved CSV gives the same playback.
- Delete: `rec info` says idle; Start after a non-downloaded recording is refused until confirmed.

## Left to the builder

- Exact Madgwick gain, chart styling, colours, the 3D board model (a box with the USB-C end marked is enough).
- RAM buffer size and flash block size, within the RRAM write rules.
- Whether `rec read` lines go through `shell_print` or a lower-level write, as long as the format holds.

## Decisions from Ryan (2026-11-22)

1. Testing stage: motion only, nothing swimming-specific; the design's content was left to Claude.
2. Approach A: `rec` shell commands over the existing BLE link.
