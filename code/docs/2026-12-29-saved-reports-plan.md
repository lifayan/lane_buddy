# Saved Swim Reports Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every recording leaves a swim report saved on the board's external flash, written length by
length, dated, with both temperature sensors, kept until deleted, and listed/opened/deleted/corrected
from the web page and the Android app.

**Architecture:** A plain-C report store (`src/logic/report_store.c`) over a three-call flash
interface does all the format, power-cut and full-area logic and is host-tested with a fake flash
that can cut power mid-write. Thin Zephyr glue (`src/report_flash.c`) maps it onto a new 1 MB
external-flash partition; `swim_run.c` feeds it from the existing length hook and recording
start/stop; new shell commands (`clock`, `temp`, `report`) expose it; the page and app read them.

**Tech Stack:** NCS v3.4.2 / Zephyr (nRF54L15, LSM6DS3TR-C), plain C11 host tests, JS (node test
runner), Kotlin + Compose (JUnit).

**Spec:** `code/docs/2026-12-29-saved-reports-design.md` (approved 2026-12-29).

## Global Constraints

- External flash: `rec` partition becomes `0x0`–`0xf00000`; new `report` partition `0xf00000`, size
  `0x100000` (1 MB = 256 sectors of 4 KB).
- When full: keep every report; new swims are counted live but not saved; warn. Only Delete removes
  a report. A full area, a write error or no clock never stops or delays a recording.
- A recording that stops with 0 lengths keeps no report (its sectors are erased).
- A saved report's pool can be corrected (5–100 m, one decimal, or off); nothing else changes.
- Until the position settles, both methods' lengths are saved, so `report show` always equals the
  live `swim report` of the same swim (same lines from the same formatter).
- Firmware RAM ≤ 176 KiB (168.6 KiB at the start); no whole report in RAM — added static RAM ≤ 3 KiB.
- The sampler never blocks; report flash writes happen on the swim analysis thread or a shell
  thread, never the sampler, and never hold `rec_lock` while writing.
- The board keeps UTC Unix seconds; the page and app show local time.
- Stroke names: `freestyle`, `backstroke`, `?`. Never "front crawl".
- Exact shell lines (both clients parse them; shared cases in `code/bt-web/test/protocol-cases.json`):
  - `clock` / `clock set <s>` → `clock 1767000000` or `clock unset`; errors `clock: error, <reason>`
  - `temp` → `temp imu 24.1 C, chip 25.0 C` (a failed sensor: `imu ? C`)
  - `report list` → per report `report 7: 2026-12-29T09:31:00Z, complete, 12 lengths, 600 m`
    (`time unknown` when no clock; status `complete` | `incomplete` | `in progress`; `pool unset`
    instead of metres), then `report end 3 reports, 241 free` or `report end 3 reports, full`
  - `report show <n>` → the same `report 7: ...` line, then `report temp imu 24.1 C (start 27.8,
    end 23.6), chip 25.0 C (start 28.4, end 24.2)` (or `report temp none`), then exactly the
    `swim position` / `swim pool` / `swim len` / `swim end` lines of `swim report`
  - `report delete <n>` → `report 7 deleted`; `report delete all` → `report deleted all`
  - `report pool <n> <m>` / `report pool <n> off` → `report 7 pool 50 m` / `report 7 pool unset`
  - errors `report: error, <reason>` (e.g. `no report 9`, `report 7 is in progress`)
  - `swim report` gains one line after `swim pool`: `swim saving report 7` or
    `swim not saved, report storage full` (no line when nothing is being recorded or saved)

## Review Focus

1. Power cut while appending a length, while rewriting the header, or while deleting → after
   reboot the report reads as before or after the write, never garbage; an interrupted recording's
   report says `incomplete`.
2. Report area full when a recording starts → the recording runs normally, `swim report` says
   `not saved, report storage full`, the page and app warn.
3. Clock never set since power-on → `time unknown`, and the page/app show "time unknown".
4. A long swim (both methods + a temperature every minute) overflows its first 4 KB sector →
   continues in another free sector, or if none is free the report is closed as `incomplete`
   without hurting the recording.
5. A recording already on flash from before the partition change that runs past `0xf00000` →
   reported as unusable (`rec info` shows it as damaged / erase needed), not read into the report
   area.

---

### Task 1: Report store logic (host-tested)

**Files:**
- Create: `code/firmware/recording/bringup/src/logic/report_store.c`, `report_store.h`
- Modify: `code/firmware/recording/bringup/tests/host/test_logic.c`, `tests/host/run.sh` (add the file)

**Interfaces:**
- Produces (plain C, no Zephyr):
  ```c
  struct report_flash { /* sector-addressed, 4096 B sectors, erased = 0xFF */
      int (*read)(void *ctx, uint32_t off, void *buf, size_t len);
      int (*write)(void *ctx, uint32_t off, const void *buf, size_t len);
      int (*erase)(void *ctx, uint32_t sector);
      void *ctx; uint16_t sectors;
  };
  struct report_meta { uint32_t number; int64_t start_unix; /* <0: unknown */
      float pool_m, rest_s, rate_hz, clock_f; uint8_t status; /* REPORT_IN_PROGRESS/COMPLETE/INCOMPLETE */
      uint16_t lengths; float metres; };
  int report_store_mount(struct report_store *s, const struct report_flash *f); /* scan; in-progress -> incomplete */
  int report_store_begin(struct report_store *s, const struct report_meta *m); /* -ENOSPC when full; returns number */
  int report_store_add_length(struct report_store *s, int method, const struct swim_length *l);
  int report_store_add_temp(struct report_store *s, float imu_c, float chip_c); /* NAN = failed */
  int report_store_finish(struct report_store *s, enum swim_pos pos, uint32_t dropped, bool truncated); /* 0 lengths -> erased */
  int report_store_delete(struct report_store *s, uint32_t number); /* -EBUSY if in progress */
  int report_store_set_pool(struct report_store *s, uint32_t number, float pool_m); /* 0 = off */
  int report_store_list(struct report_store *s, int (*cb)(const struct report_meta *, void *), void *ctx);
  int report_store_free(const struct report_store *s); /* free sectors */
  int report_store_lengths(struct report_store *s, uint32_t number, enum swim_pos *pos,
          int (*cb)(int i, const struct swim_length *, void *), void *ctx); /* the settled method's lengths, oldest first */
  int report_store_temps(struct report_store *s, uint32_t number, struct report_temps *out); /* start/end/median per sensor */
  ```
  `struct report_store` holds only small state (sector map bitset, current write position); its size
  is ≤ 1 KiB. `struct swim_length` / `enum swim_pos` come from `code/firmware/reporting/src/swim.h`.
- Layout is the implementer's: typed fixed-size records appended into erased space (header, length
  per method, temperature, end, pool correction) each with its own CRC; a report may continue into
  further sectors that name it; the header/pool changes are new records (no in-place rewrite), so a
  cut mid-write leaves the previous record valid.

- [ ] **Step 1: Write the failing tests** in `test_logic.c` against a fake flash (RAM, 0xFF erased,
  write only clears bits, a "cut after N bytes" switch):
  - `report_round_trip`: begin (pool 50, time 1767000000), 3 wrist lengths, 2 temps, finish wrist →
    list shows 1 report `complete`, 3 lengths, 150 m; lengths callback gives the 3 in order; temps
    start/end/median right.
  - `report_both_methods_until_settled`: wrist and head lengths interleaved, finish with head →
    `report_store_lengths` returns only the head ones.
  - `report_power_cut_append`: cut mid-way through the 3rd length's write, remount → 2 lengths,
    status `incomplete`.
  - `report_power_cut_pool`: cut during `set_pool` → pool is the old or the new value, never other.
  - `report_power_cut_delete`: cut during delete → the report is fully there or fully gone.
  - `report_zero_lengths_erased`: begin, finish with no lengths → list empty, free back to 256.
  - `report_full_keeps_all`: fill all sectors → `begin` returns `-ENOSPC`, existing reports intact.
  - `report_long_swim_spans_sectors`: 450 lengths + 60 temps → readable across sectors; with no
    second sector free → closed `incomplete`, no error to the caller beyond the return code.
  - `report_numbers_never_reused`: delete the newest, begin → number is one higher than ever used.
  - `report_delete_in_progress_refused`: `-EBUSY`.
- [ ] **Step 2: Run** `code/firmware/recording/bringup/tests/host/run.sh`. Expected: compile failure
  (no `report_store.h`).
- [ ] **Step 3: Implement** `report_store.c` until the tests pass.
- [ ] **Step 4: Run** the host tests. Expected: `all logic tests passed`.
- [ ] **Step 5: Commit**: "report store: saved swim reports over a flash interface, power-cut safe".

### Task 2: Partition, flash glue, clock and temperature

**Files:**
- Modify: `boards/xiao_nrf54l15_nrf54l15_cpuapp.overlay` (partitions), `prj.conf` /
  `boards/xiao_nrf54l15_nrf54l15_cpuapp.conf` (temperature drivers), `CMakeLists.txt`, `src/rec.c`
  (a recording past the new end is reported damaged)
- Create: `src/report_flash.c/.h` (the `struct report_flash` over the `report` partition, mount at
  boot), `src/clock.c/.h`, `src/temp.c/.h`, `src/logic/clock_temp_fmt.c/.h` (parse/format, host-tested)

**Interfaces:**
- `int64_t clock_now(void);` (UTC seconds, `-1` when unset); `int clock_set(int64_t s);` (rejects
  < 1700000000); shell `clock`, `clock set <s>` with the exact lines above.
- `int temp_read(float *imu_c, float *chip_c);` — NAN for a failed sensor; IMU via the LSM6DSL
  driver's die-temperature channel (enable its temperature option), chip via the nRF TEMP sensor.
  Shell `temp` with the exact line above. Reading the IMU temperature must not disturb sampling
  (take `imu_dev_lock()`).
- `struct report_store *report_store_get(void);` (mounted at boot, after settings).

- [ ] **Step 1: Failing host tests** for `clock_temp_fmt`: `clock 1767000000`, `clock unset`,
  parse `clock set 1767000000` ok / `12` rejected; `temp imu 24.1 C, chip 25.0 C`,
  `temp imu ? C, chip 25.0 C`, rounding −0.04 → `0.0`.
  Also `rec_fits_partition`: a pure helper `bool rec_fits(uint32_t samples, uint32_t part_size)`
  in `rec_format.c` — a stored recording whose samples end past `0xf00000` is not usable (rec.c
  then reports it as damaged and needs an erase) (Review Focus 5).
- [ ] **Step 2: Run** host tests; expected compile failure.
- [ ] **Step 3: Implement** the logic, then the glue, partitions and drivers.
- [ ] **Step 4: Run** `code/scripts/build.sh`. Expected: host tests pass, firmware builds with no
  warning, `RAM:` ≤ 176 KiB.
- [ ] **Step 5: Commit**: "report flash partition, clock set at connect, temperature readings".

### Task 3: Save while recording; `report` commands

**Files:**
- Modify: `src/swim_run.c/.h` (begin at start, append in `on_length`, temperature every 60 s,
  finish in `settle`), `src/swim_shell.c` (the `swim saving` line), `code/firmware/reporting/src/`
  (a formatter entry that takes precomputed full-length totals, so `report show` streams lengths
  from flash without holding them all; `swim_report_format` keeps its output byte-identical)
- Create: `src/report_shell.c`

**Interfaces:**
- Consumes Task 1 and Task 2.
- `report list|show|delete|pool` and the `swim report` extra line, exactly as in Global Constraints.
- Begin when `swim_run_start` runs, with `clock_now()`, the pool, rest, rate and clock factor in
  force; `-ENOSPC` → remember "not saved, full". `on_length` appends (both methods). A
  temperature reading at start and every 60 s while recording. Finish on every recording end path
  `swim_run_stop` already covers (stop, flash full, power-off), with the settled position, dropped
  count and truncated flag.

- [ ] **Step 1: Failing tests:** in `code/firmware/reporting/tests/test_swim.c`,
  `streamed_format_equals_report_format`: for a recorded length list, lines from the new streaming
  entry equal `swim_report_format`'s for every i (wrist and head, pool set and unset, truncated).
- [ ] **Step 2: Run** `code/firmware/reporting/tests/run.sh`; expected compile failure.
- [ ] **Step 3: Implement** the formatter entry, then the firmware wiring and `report_shell.c`.
- [ ] **Step 4: Run** `code/scripts/build.sh` and `code/scripts/swim/replay_check.py` (venv python).
  Expected: all pass, `CONTRACT PASS`, no warning, RAM ≤ 176 KiB.
- [ ] **Step 5: Commit**: "save each swim as a report on the board; report list, show, delete, pool".

### Task 4: Web page

**Files:**
- Modify: `code/bt-web/js/protocol.js`, `js/swim.js`, `js/board.js`, `index.html`, `style.css`,
  `test/protocol-cases.json`, `test/protocol.test.js`, `test/swim.test.js`, `README.md`

**Interfaces:**
- `parseClockLine`, `parseTempLine`, `parseReportListLine`, `parseReportTempLine`,
  `parseReportReply` (delete/pool replies) in `protocol.js`; shared sections `clock`, `temp`,
  `reportList`, `reportTemp`, `reportReply` in `protocol-cases.json` (existing sections unchanged).
- On connect: `clock set <Math.floor(Date.now()/1000)>`, then `report list`.
- Card: "Saved reports" list (local date/time or "time unknown", status, lengths, distance) with
  Open, Delete (confirm) and "Delete all" (confirm); an opened report shows the existing report
  table plus temperatures and a pool box (`report pool <n> <m|off>`, refusal restores the value);
  a "Report storage full — delete some reports" warning from `report end … full` or the
  `swim not saved` line; live temperature in the recording view from `temp` every 5 s while
  connected and recording.

- [ ] **Step 1: Failing cases** for every new line kind (including `time unknown`, `incomplete`,
  `pool unset`, `full`, `report temp none`, `imu ? C`) and collector tests for `report show`
  (ends at `swim end`; an error line ends it).
- [ ] **Step 2: Run** `cd code/bt-web && npm test`; expected failures.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `npm test`; expected all pass.
- [ ] **Step 5: Commit**: "bt-web: saved reports, clock at connect, live temperature".

### Task 5: Android app

**Files:**
- Modify: `code/apps/android/app/src/main/java/dev/lapbuddy/bringup/rec/Protocol.kt`,
  `rec/Swim.kt`, `rec/BoardSession.kt`, `ui/SwimsScreen.kt`, `ui/BoardCard.kt`;
  tests `rec/ProtocolTest.kt`, `rec/SwimTest.kt`, `rec/BoardSessionTest.kt`

**Interfaces:**
- `Protocol.parseClockLine/parseTempLine/parseReportListLine/parseReportTempLine/parseReportReply`,
  same results as the page for every shared case (the `ProtocolTest` loops read the new sections).
- Same behaviour as Task 4: clock at connect, saved-report list with open/delete/delete all and pool
  correction on the Swims screen, full warning, live temperature on the board card while recording.

- [ ] **Step 1: Failing tests:** `ProtocolTest` loops over the new sections; `SwimTest` /
  `BoardSessionTest` for list → show → delete and the clock command sent first on connect.
- [ ] **Step 2: Run** `cd code/apps/android && ANDROID_HOME=$HOME/Library/Android/sdk ./gradlew testDebugUnitTest`;
  expected failures.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `testDebugUnitTest` and `assembleDebug`; expected pass, APK builds.
- [ ] **Step 5: Commit**: "app: saved reports, clock at connect, live temperature".

### Task 6: On the board (with Ryan)

- [ ] Update XIAO-7D74 over Bluetooth; `clock`, `temp` answer; record 2–3 short swims (wave the
  board), check `report list`/`show` equal the live reports, delete one, correct a pool, restart and
  check everything is still there; pull power mid-recording and check `incomplete`; check the page
  shows the list, opens a report, live temperature updates. Note the temperatures read in air vs. a
  glass of water if Ryan wants.
