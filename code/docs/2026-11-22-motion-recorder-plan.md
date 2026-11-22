# Motion Recorder Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Record the XIAO's accelerometer and gyro into its RRAM, control and download the recording from a Mac web page over BLE, and play it back as a rotating 3D board with charts.

**Architecture:** The bring-up firmware gets a recorder module (sampling thread, RAM buffer, writes to a devicetree-chosen partition) and a `rec` shell command; format and text encoding live in host-tested plain C under `src/logic/`. BLE link tuning and direct NUS sends speed up `rec read`. A static page in `code/apps/web/recorder/` talks to the shell over Web Bluetooth (NUS), with its pure logic in ES modules tested by `node --test`.

**Tech Stack:** nRF Connect SDK v3.4.2 (Zephyr 4.4), C11; plain JavaScript ES modules, three.js (pinned, CDN), Node 24 test runner; Python 3 + bleak/pyserial for the Mac-side check script.

**Spec:** `code/docs/2026-11-22-motion-recorder-design.md`

## Global Constraints

- Firmware: boot report and serial `test` output unchanged except imu while recording; build with `code/scripts/build.sh` (zero warnings), flash with `code/scripts/flash.sh` only (plain `west flash` loses the image's last bytes).
- Firmware: no `#ifdef` on board names; the recorder is keyed off `DT_CHOSEN(zephyr_rec_partition)` and `DT_ALIAS(imu0)`, absent on a board → `rec` replies `rec: error, not on this board`.
- Sample: 12 bytes, little-endian `int16` ax ay az in 0.01 m/s², gx gy gz in 0.001 rad/s, rounded, clamped to −32768…32767.
- Header: 64 bytes at partition offset 0; sample data starts at offset 64. `rec read` offsets count from the start of the sample data.
- Rates: 104 Hz (default) or 52 Hz only.
- XIAO layout: `slot0_partition` 0x10000 size 0x40000; `rec_partition` 0x50000 size 0x124000; `storage_partition` 0x174000 unchanged; `slot1_partition` deleted.
- CRC: CRC-32/IEEE (zlib), `"123456789"` → `cbf43926`, printed as 8 lowercase hex digits.
- Reply lines exactly as in the spec's `rec` table; data lines `rec data <offset> <base64> <crc32>`, end line `rec end <offset> <len>`.
- Web page: Chrome only, served from `localhost`; no build step; device filter name prefixes `XIAO-` and `SWIM-`.
- Branch `recording` (already created off `ble-test-app`); one commit per task, `git add` named paths only.

## Review Focus

1. **BLE drops in the middle of a download:** the page stops with an error naming the offset and saves no file; the board keeps the recording. Task 4 test `download_stops_on_transport_error`.
2. **Page closed or reloaded while recording:** the board keeps recording; on reconnect the page shows the running recording and can stop it. Task 4 step 6 (hardware).
3. **Partition fills up:** recording stops by itself and reports `stored`, not an error. Task 2 step 7 with a 10 s limit build.
4. **Samples lost when a flash write stalls the sampling thread:** counted, and shown as `, dropped <n>` on the status line when non-zero. Task 1 test `status_shows_dropped`; Task 2 step 6 checks it is 0 over 60 s.
5. **A CSV that isn't a lapbuddy recording opened in the player:** a plain error message, no crash, the previous recording stays loaded. Task 5 test `parse_csv_rejects_foreign_file`.

---

### Task 1: Recording format logic (host-tested C)

**Files:**
- Create: `code/firmware/bringup/src/logic/rec_format.h`, `src/logic/rec_format.c`
- Modify: `code/firmware/bringup/tests/host/test_logic.c` (new test functions, called from `main`)

**Interfaces:**
- Produces (`rec_format.h`):
  ```c
  #define REC_SAMPLE_SIZE 12
  #define REC_HEADER_SIZE 64
  #define REC_MAGIC 0x31434552u            /* "REC1" little-endian */
  #define REC_FORMAT_VERSION 1
  struct rec_header { uint16_t rate_hz; uint32_t samples, start_ms, stop_ms; };
  enum rec_state { REC_IDLE, REC_RECORDING, REC_STORED, REC_INCOMPLETE };
  struct rec_status { enum rec_state state; uint32_t samples; uint16_t rate_hz;
                      uint32_t duration_ms; uint32_t dropped; bool downloaded; };
  uint32_t rec_crc32(const uint8_t *p, size_t n);
  void rec_encode_sample(uint8_t out[REC_SAMPLE_SIZE], const float accel[3], const float gyro[3]);
  bool rec_sample_is_erased(const uint8_t s[REC_SAMPLE_SIZE]);      /* all 0xFF */
  void rec_header_encode(uint8_t out[REC_HEADER_SIZE], const struct rec_header *h);
  bool rec_header_decode(const uint8_t in[REC_HEADER_SIZE], struct rec_header *h);
  size_t rec_line_data_bytes(uint16_t att_mtu);   /* att_mtu 0 = serial */
  int rec_format_data_line(char *out, size_t cap, uint32_t offset, const uint8_t *data, size_t n);
  int rec_format_status(char *out, size_t cap, const struct rec_status *s, const char *link);
  ```
  Header bytes: magic u32 @0, version u16 @4, rate u16 @6, samples u32 @8, start_ms u32 @12, stop_ms u32 @16, `rec_crc32(bytes 0..19)` u32 @20, bytes 24..63 = 0xFF. Decode fails on wrong magic, version or CRC.
  `rec_line_data_bytes`: 0 → 192; otherwise `3 * floor((mtu - 30) / 4)`, never below 48.
  `rec_format_status` lines (append `, dropped <n>` when `dropped > 0`, then `, link <link>` when `link` is non-NULL):
  `rec: idle, 0 samples` · `rec: recording, <n> samples, <s.s> s` · `rec: stored, <n> samples, <rate> Hz, <s.s> s, downloaded yes|no` · `rec: stored (incomplete), <n> samples, <rate> Hz`.

- [ ] **Step 1: Write the failing tests** in `test_logic.c`:

```c
static void crc32_check_value(void)
{
	EXPECT_TRUE(rec_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926u);
}

static void sample_encodes_units_and_clamps(void)
{
	const float a[3] = {9.81f, -0.004f, 400.0f}, g[3] = {1.5708f, -40.0f, 0.0f};
	uint8_t s[12];

	rec_encode_sample(s, a, g);
	EXPECT_TRUE(s[0] == 0xD5 && s[1] == 0x03);   /* 981 */
	EXPECT_TRUE(s[2] == 0x00 && s[3] == 0x00);   /* -0.4 rounds to 0 */
	EXPECT_TRUE(s[4] == 0xFF && s[5] == 0x7F);   /* clamp 32767 */
	EXPECT_TRUE(s[6] == 0x23 && s[7] == 0x06);   /* 1571 */
	EXPECT_TRUE(s[8] == 0x00 && s[9] == 0x80);   /* clamp -32768 */
	EXPECT_TRUE(!rec_sample_is_erased(s));
	memset(s, 0xFF, sizeof s);
	EXPECT_TRUE(rec_sample_is_erased(s));
}

static void header_round_trip_and_corruption(void)
{
	const struct rec_header h = {.rate_hz = 104, .samples = 6240, .start_ms = 1000, .stop_ms = 61000};
	struct rec_header got;
	uint8_t b[64];

	rec_header_encode(b, &h);
	EXPECT_TRUE(b[0] == 'R' && b[1] == 'E' && b[2] == 'C' && b[3] == '1' && b[63] == 0xFF);
	EXPECT_TRUE(rec_header_decode(b, &got) && got.samples == 6240 && got.rate_hz == 104 &&
		    got.stop_ms == 61000);
	b[9] ^= 1;
	EXPECT_TRUE(!rec_header_decode(b, &got));
	memset(b, 0xFF, sizeof b);
	EXPECT_TRUE(!rec_header_decode(b, &got));
}

static void line_bytes_follow_mtu(void)
{
	EXPECT_TRUE(rec_line_data_bytes(0) == 192);
	EXPECT_TRUE(rec_line_data_bytes(247) == 162);
	EXPECT_TRUE(rec_line_data_bytes(185) == 114);
	EXPECT_TRUE(rec_line_data_bytes(23) == 48);
}

static void data_line_format(void)
{
	char b[64];

	rec_format_data_line(b, sizeof b, 4096, (const uint8_t *)"abc", 3);
	EXPECT_STR(b, "rec data 4096 YWJj 352441c2");
	rec_format_data_line(b, sizeof b, 0, (const uint8_t *)"ab", 2);
	EXPECT_STR(b, "rec data 0 YWI= 9e83486d");
}

static void status_lines(void)
{
	char b[128];
	struct rec_status s = {.state = REC_IDLE};

	rec_format_status(b, sizeof b, &s, NULL);
	EXPECT_STR(b, "rec: idle, 0 samples");
	s = (struct rec_status){.state = REC_RECORDING, .samples = 1234, .duration_ms = 11870};
	rec_format_status(b, sizeof b, &s, "2M, MTU 247, 15 ms");
	EXPECT_STR(b, "rec: recording, 1234 samples, 11.9 s, link 2M, MTU 247, 15 ms");
	s = (struct rec_status){.state = REC_STORED, .samples = 8632, .rate_hz = 104, .duration_ms = 83000};
	rec_format_status(b, sizeof b, &s, NULL);
	EXPECT_STR(b, "rec: stored, 8632 samples, 104 Hz, 83.0 s, downloaded no");
	s = (struct rec_status){.state = REC_INCOMPLETE, .samples = 812, .rate_hz = 104};
	rec_format_status(b, sizeof b, &s, NULL);
	EXPECT_STR(b, "rec: stored (incomplete), 812 samples, 104 Hz");
}

static void status_shows_dropped(void)
{
	char b[128];
	const struct rec_status s = {.state = REC_STORED, .samples = 100, .rate_hz = 52,
				     .duration_ms = 1900, .dropped = 3, .downloaded = true};

	rec_format_status(b, sizeof b, &s, NULL);
	EXPECT_STR(b, "rec: stored, 100 samples, 52 Hz, 1.9 s, downloaded yes, dropped 3");
}
```

- [ ] **Step 2: Run** `code/firmware/bringup/tests/host/run.sh`. Expected: compile failure (`rec_format.h` not found).
- [ ] **Step 3: Implement** `rec_format.c` per the Interfaces block. Own CRC-32 (table-free bitwise loop is fine) and base64 (standard alphabet, `=` padding) so the file builds on the host; no Zephyr includes.
- [ ] **Step 4: Run** `tests/host/run.sh`. Expected: `all logic tests passed`. Then `code/scripts/build.sh`. Expected: clean.
- [ ] **Step 5: Commit** `rec: sample, header and line formats with host tests`.

### Task 2: Recorder on the board, driven over serial

**Files:**
- Modify: `boards/xiao_nrf54l15_nrf54l15_cpuapp.overlay` (partitions, `/chosen zephyr,rec-partition`), `boards/xiao_nrf54l15_nrf54l15_cpuapp.conf` (`CONFIG_LSM6DSL_GYRO_ODR=4`), `prj.conf` (`CONFIG_FLASH=y`, `CONFIG_FLASH_MAP=y`), `Kconfig` (`BRINGUP_REC_LIMIT_SAMPLES`, int, default 0 = whole partition), `src/checks/imu.c`, `src/heartbeat.c`
- Create: `src/imu_dev.c`, `src/imu_dev.h`, `src/rec.c`, `src/rec.h`, `src/rec_shell.c`, `code/scripts/rec_download.py`

**Interfaces:**
- Consumes: Task 1 `rec_format.h`.
- Produces:
  ```c
  /* imu_dev.h: deferred start shared by the imu check and the recorder (50 ms wait, device_init) */
  const struct device *imu_dev_get(char *err, size_t len);   /* NULL + reason when not ready */
  /* rec.h */
  bool rec_present(void);
  int rec_start(uint16_t rate_hz, bool force);   /* -EINVAL rate, -EBUSY recording, -EEXIST not downloaded, -ENODEV imu */
  int rec_stop(void);                           /* -EALREADY when not recording */
  int rec_erase(void);                          /* -EBUSY while recording */
  int rec_read(uint32_t offset, uint8_t *buf, size_t len);  /* -EBUSY recording, -EINVAL past end; marks downloaded at the last byte */
  void rec_get_status(struct rec_status *s);
  bool rec_is_recording(void);
  ```
  `rec_download.py --serial PORT | --ble NAME -o FILE.bin`: sends `rec info`, then `rec read <offset> 4096` blocks, checks each line's offset and CRC, retries a block up to 3 times, writes the raw sample bytes, prints `downloaded <n> bytes in <t> s (<kB/s>)`. The `--ble` path reuses `ble_shell.py`'s NUS UUIDs.

- [ ] **Step 1: Overlay and config.** Partitions as in Global Constraints. Expected after `code/scripts/build.sh`: clean, and `build/.../bringup/zephyr/zephyr.dts` shows `rec_partition` at `0x50000 0x124000`, no `slot1_partition`.
- [ ] **Step 2: Move the deferred IMU start** from `checks/imu.c` into `imu_dev.c`; the imu check calls `imu_dev_get`. While `rec_is_recording()`, the imu check returns SKIP with detail `busy: recording`. Expected: build clean; flash; boot report identical to before (imu PASS).
- [ ] **Step 3: Implement `rec.c`.** Data-ready trigger gives a semaphore; a sampling thread fetches `SENSOR_CHAN_ALL` (accel + gyro), encodes, and appends to a RAM ring of 2 × 4,096 bytes; a writer drains full halves with `flash_area_write`. A sample that finds the ring full increments `dropped`. Start: erase the partition (`flash_area_erase` or `flash_area_flatten`), set the sensor ODR attribute to the rate (104 or 52 Hz) for both accel and gyro, record `k_uptime_get_32()`. Stop or full (`BRINGUP_REC_LIMIT_SAMPLES` or partition end): flush, write the header with the start/stop uptimes. At boot, `rec_get_status` reads the header: valid → STORED; invalid but sample 0 not erased → INCOMPLETE with the count found by binary search for the first erased sample; else IDLE.
- [ ] **Step 4: Implement `rec_shell.c`** (`SHELL_CMD_ARG_REGISTER(rec, ...)`): `rec`/`rec info`, `rec start [104|52] [force]`, `rec stop`, `rec read <offset> <len>`, `rec erase`, replies from `rec_format_status` and the spec's table (`rec: recording, <rate> Hz`; `rec: error, <reason>` with reasons `recording not downloaded (rec start force)`, `already recording`, `not recording`, `rate must be 104 or 52`, `busy: recording`, `offset past end`, `not on this board`). Over serial, `rec read` prints lines with `shell_print` at `rec_line_data_bytes(0)` per line. `heartbeat.c` blinks at 100 ms while `rec_is_recording()`.
- [ ] **Step 5: Write `rec_download.py`** (serial path only in this task; `--ble` in Task 3).
- [ ] **Step 6: Hardware, serial.** Flash; `rec start`; turn the board by hand for 60 s; `rec stop`. Expected: `rec: stored, <n> samples, 104 Hz, 60.x s, downloaded no` with `n` within 2 % of 104 × duration and no `dropped`. `rec_download.py --serial <port> -o a.bin`: size = 12 × n, every CRC good; `rec info` then says `downloaded yes`. `rec start` with no download refused with the spec's message; `rec start force` works. `rec start 52` for 20 s: about 1,040 samples. `test imu` while recording: `[SKIP] imu      busy: recording`.
- [ ] **Step 7: Review Focus 3 and reset.** Build once with `-DCONFIG_BRINGUP_REC_LIMIT_SAMPLES=1040`, record: stops by itself after about 10 s, `rec info` says `stored, 1040 samples`. Rebuild without the limit. Then record 20 s and reset the board mid-recording (`openocd ... reset run`, see `code/scripts/env.sh`): `rec info` says `stored (incomplete), <about 104 × seconds before reset> samples`, and `rec_download.py` downloads it.
- [ ] **Step 8: Commit** `rec: recorder, rec shell command and serial download script`.

### Task 3: BLE link tuning and direct NUS sends

**Files:**
- Modify: `prj.conf`, `Kconfig` (`BRINGUP_BLE_LINK_TUNING`, bool, default y), `src/checks/ble.c`, `src/rec_shell.c`, `code/scripts/rec_download.py`
- Create: `src/ble_link.h`

**Interfaces:**
- Consumes: Task 2 `rec_read`, Task 1 `rec_line_data_bytes`, `rec_format_data_line`.
- Produces (`ble_link.h`, implemented in `checks/ble.c`):
  ```c
  struct bt_conn *ble_link_conn(void);                 /* current connection or NULL */
  int ble_link_describe(char *out, size_t cap);        /* "2M, MTU 247, 15 ms"; -ENOTCONN */
  ```

- [ ] **Step 1: Config** (under `BRINGUP_BLE_LINK_TUNING`'s `imply`/`select` or plain `prj.conf` lines): `CONFIG_BT_USER_PHY_UPDATE=y`, `CONFIG_BT_USER_DATA_LEN_UPDATE=y`, `CONFIG_BT_CTLR_DATA_LENGTH_MAX=251`, `CONFIG_BT_BUF_ACL_RX_SIZE=251`, `CONFIG_BT_BUF_ACL_TX_SIZE=251`, `CONFIG_BT_L2CAP_TX_MTU=247`. Expected: build clean.
- [ ] **Step 2: Link requests.** In `connected`, when `CONFIG_BRINGUP_BLE_LINK_TUNING`: `bt_conn_le_phy_update(conn, BT_CONN_LE_PHY_PARAM_2M)`, `bt_conn_le_data_len_update(conn, BT_LE_DATA_LEN_PARAM_MAX)`, `bt_conn_le_param_update(conn, BT_LE_CONN_PARAM(6, 12, 0, 400))`; errors ignored. Track PHY and interval from the `le_phy_updated` / `le_param_updated` callbacks; MTU from `bt_gatt_get_mtu`. `rec info` over BLE appends `link <ble_link_describe>`.
- [ ] **Step 3: Direct sends.** In `rec read`, when `sh != shell_backend_uart_get_ptr()` and `ble_link_conn()` is set: line size `rec_line_data_bytes(bt_gatt_get_mtu(conn))`, each line plus `\n` sent with `bt_nus_send(conn, …)` (retry on `-ENOMEM` after 1 ms), split into MTU − 3 pieces if longer. Over serial unchanged.
- [ ] **Step 4: `rec_download.py --ble NAME`.** Same protocol over NUS. Expected on the XIAO with a 60 s recording: file identical (`cmp`) to the serial download of the same recording.
- [ ] **Step 5: Measure.** Note the speed and `rec info`'s link from the Mac. Rebuild with `-DCONFIG_BRINGUP_BLE_LINK_TUNING=n`, download again, note the speed. Restore the default build. Record both numbers in the commit message.
- [ ] **Step 6: Unchanged behaviour.** `ble_shell.py <name> "test all"` still gives the 10 lines and `2 passed, 0 failed, 8 skipped`; serial boot report unchanged.
- [ ] **Step 7: Commit** `rec: BLE link tuning and direct NUS sends for rec read`.

### Task 4: Web page: connect, record, download, delete

**Files:**
- Create in `code/apps/web/recorder/`: `index.html`, `style.css`, `js/protocol.js`, `js/download.js`, `js/csv.js`, `js/ble.js`, `js/app.js`, `test/protocol.test.js`, `test/download.test.js`, `test/csv.test.js`, `package.json` (`"type": "module"`, `"scripts": {"test": "node --test test/"}`), `README.md`
- Modify: `code/apps/README.md` (one line for the web folder)

**Interfaces:**
- Consumes: the `rec` shell protocol (Tasks 2–3).
- Produces:
  ```js
  // protocol.js
  export function crc32(bytes)                       // number, zlib CRC-32
  export function parseDataLine(line)                // {offset, bytes:Uint8Array} | null; throws on CRC mismatch
  export function parseStatus(line)                  // {state:'idle'|'recording'|'stored'|'incomplete', samples, rateHz, seconds, downloaded, dropped, link} | null
  export function decodeSamples(bytes)               // Float32Array rows of [ax,ay,az,gx,gy,gz] in SI units
  // download.js
  export async function downloadAll(shell, totalBytes, onProgress)  // Uint8Array; shell.command(text) resolves to the reply lines up to `rec end`
  // csv.js
  export function toCsv(meta, samples)               // string; meta {board, rateHz, samples, durationS, firmware}
  export function parseCsv(text)                     // {meta, samples}; throws Error('not a lapbuddy recording') on anything else
  // ble.js
  export class BoardLink { static async request(); async connect(); command(text); onLine(cb); onDisconnect(cb); get name(); }
  ```

- [ ] **Step 1: Write the failing tests:**
  - `protocol.test.js`: `crc32` of `"123456789"` is `0xcbf43926`; `parseDataLine("rec data 4096 YWJj 352441c2")` → offset 4096, bytes `abc`; a wrong CRC throws; `parseStatus` on each of the four spec status lines, including `, dropped 3` and `, link 2M, MTU 247, 15 ms`; `decodeSamples` of the 12 bytes from Task 1's `sample_encodes_units_and_clamps` → `[9.81, 0, 327.67, 1.571, -32.768, 0]` (±1e-6).
  - `download.test.js` with a fake shell: `download_reassembles_blocks` (10,000 bytes in 4,096-byte requests, progress reaches 1); `download_retries_bad_block` (first reply for offset 4096 has a bad CRC, second is good → result correct, 2 requests for that block); `download_stops_on_transport_error` (fake throws `Error('disconnected')` at offset 8192 → rejects with a message containing `8192`).
  - `csv.test.js`: `toCsv` then `parseCsv` round-trips meta and 3 samples to 4 decimal places; first lines are `# board XIAO-EAEA`, `# rate_hz 104`, header `t_s,ax,ay,az,gx,gy,gz`; `t_s` of sample i is i × durationS ÷ samples (the measured rate from the board's start/stop uptimes, not the nominal rate): with 3 samples over 0.03 s the third row's `t_s` is `0.0200`.
- [ ] **Step 2: Run** `npm test` in `code/apps/web/recorder`. Expected: failures (modules missing).
- [ ] **Step 3: Implement** `protocol.js`, `download.js`, `csv.js`. `downloadAll` requests `rec read <offset> 4096`, checks offsets are contiguous, retries a block 3 times, then throws `Error('download failed at offset <n>: <reason>')`.
- [ ] **Step 4: Run** `npm test`. Expected: all pass.
- [ ] **Step 5: Implement** `ble.js` (Web Bluetooth `requestDevice({filters:[{namePrefix:'XIAO-'},{namePrefix:'SWIM-'}], optionalServices:[NUS]})`, line reassembly from notifications, writes ≤ MTU-safe 20-byte chunks unless `writeValueWithoutResponse` accepts more) and `app.js` + `index.html` per the spec's layout: Connect, rate choice, Start/Stop with elapsed time, board copy line refreshed by `rec info` every 1 s while recording, Download (progress, time left, saves `<board>_<ISO time>.csv` via a download link), Delete (confirm when `downloaded no`), Start when not downloaded asks, then sends `rec start <rate> force`. `README.md`: `cd code/apps/web/recorder && python3 -m http.server 8000`, open `http://localhost:8000` in Chrome.
- [ ] **Step 6: Hardware (Ryan runs Chrome; the device picker needs a person).** Connect to the XIAO; record 30 s at 104 Hz; Download: CSV with about 3,120 rows, the same samples as `rec_download.py --ble` of the same recording (compare with a short Python check). Review Focus 2: start a recording, reload the page, reconnect: status shows `recording`, Stop works. Delete: `rec info` says idle. Review Focus 1: during a download, unplug the XIAO: error naming the offset, no file saved.
- [ ] **Step 7: Commit** `web: recorder page with connect, record, download and delete`.

### Task 5: Player: 3D board, charts, scrub, open CSV

**Files:**
- Create in `code/apps/web/recorder/`: `js/madgwick.js`, `js/player.js`, `js/charts.js`, `test/madgwick.test.js`
- Modify: `index.html`, `js/app.js`, `test/csv.test.js`

**Interfaces:**
- Consumes: `parseCsv`, `decodeSamples` (Task 4).
- Produces:
  ```js
  // madgwick.js
  export function orientations(samples, rateHz, beta = 0.1)   // Array of quaternions [w,x,y,z], one per sample
  ```

- [ ] **Step 1: Write the failing tests:**
  - `madgwick.test.js`: `flat_at_rest_stays_level` (500 samples of a = [0,0,9.81], g = 0 → final quaternion within 1° of identity); `gyro_turn_90_about_x` (104 samples at 104 Hz with g = [π/2,0,0] and a rotating with it → final roll 90° ± 5°); `tilt_from_gravity` (a = [9.81,0,0] at rest for 2 s → pitch magnitude 90° ± 5°).
  - `csv.test.js`: `parse_csv_rejects_foreign_file` (`"name,age\nbob,3\n"` throws `not a lapbuddy recording`; an empty string throws the same).
- [ ] **Step 2: Run** `npm test`. Expected: the new tests fail.
- [ ] **Step 3: Implement** `madgwick.js` (IMU-only Madgwick, initial orientation from the first second's mean gravity), `charts.js` (two canvases, accel and gyro, x/y/z lines, cursor at the playhead), `player.js` (three.js pinned `0.170.0` from jsDelivr via an import map; a box 21 × 17.5 × 4 units with the USB-C end in a different colour; play/pause, speed 0.5×/1×/2×, scrub slider, time `mm:ss.s / mm:ss.s`), and in `app.js`: load the player after a download and from **Open CSV…**; a parse error shows the message and keeps the current recording. Line under the 3D view: `Heading drifts slowly without a compass; tilt and roll are reliable.`
- [ ] **Step 4: Run** `npm test`. Expected: all pass.
- [ ] **Step 5: Hardware (Ryan).** Record 20 s: flat, tip the USB-C end up 90°, back flat, roll 90° to the left, back flat. Download: playback shows the same sequence; scrubbing moves board and chart cursor together; **Open CSV…** with the saved file plays the same; opening a non-lapbuddy CSV shows the error and keeps the recording.
- [ ] **Step 6: Commit** `web: playback with 3D board, charts and CSV open`.
