# Temperature Log and Water Estimate Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every temperature reading (every 30 s, with its time) is kept in the saved report and
listed by `report temps N`; the page and app show them as a chart and table, export them in the CSV,
and show an estimated water temperature.

**Architecture:** The firmware's report store gains a time field per temperature record and a
higher cap; a new shell command streams the readings. Each client fetches them when a report opens
and computes the water estimate with one pure function (shared cases).

**Tech Stack:** Zephyr C firmware (`code/firmware/recording/bringup`, host tests via
`code/scripts/build.sh`), plain JS page (`code/bt-web`, `npm test`), Kotlin/Compose app
(`code/apps/android`, `./gradlew testDebugUnitTest assembleDebug`).

**Spec:** `code/docs/2026-12-29-temp-log-design.md` (approved 2026-12-29).

## Global Constraints

- Reading every 30 s while recording (`TEMP_EVERY_MS 30000`), at most 512 per report
  (`REPORT_MAX_TEMPS 512`); the first reading at the recording's start, as today.
- Time per reading = seconds from the recording start on the lengths' time base, stored with 0.1 s
  resolution. Old records without time read as index × 60 s.
- Shell: `report temps N` → `report temp <i>: <t> s, imu <x> C, chip <y> C` (t one decimal; x/y one
  decimal or `?`), then `report temps end <count>`; errors exactly as `report show` (`report: error, …`).
- Water: IMU readings with a time inside a length (start ≤ t ≤ start+time) and t ≥ first length start
  + 300 s; ≥ 3 of them → median + `WATER_OFFSET_C` (0.0), one decimal; else `—`.
- Tile: label `Water temp`, value `21.6°`, sub `estimated · board median 21.5°, start 25.0, end 23.5,
  chip 31.8°`; without an estimate the tile stays `Board temp` as today.
- CSV: `water temp C,<v>` summary line (empty value when `—`); after the lengths, an empty line, then
  `time s,imu C,chip C` and one row per reading (`?` → empty cell).
- Older firmware without the command: no Temperatures section, Board temp tile as today, no error
  shown.
- RAM ≤ 176 KiB; no change to recording samples or length analysis.

## Review Focus

1. A recording longer than 4 h → readings stop at 512, the report still saves (lengths, END).
2. A sensor failing mid-swim → `?` rows, the water estimate uses the good IMU readings only.
3. A report with temperatures but no lengths → no water estimate, chart without shading.
4. Reports saved by the previous firmware (no time field) → times index × 60, chart correct.
5. `report temps` on a report being written → readings so far, no lock-order problem (store lock
   first, as `report show`).

---

### Task 1: Firmware — timed readings every 30 s and `report temps`

**Files:** `src/logic/report_store.{c,h}`, `src/swim_run.c`, `src/report_shell.c`,
`src/logic/report_lines.{c,h}` (formatter), `tests/host/test_logic.c`.

**Interfaces — produces:** shell lines above; store API
`int report_store_add_temp(struct report_store *s, uint32_t t_ds, float imu_c, float chip_c)` and a
reader that visits each reading `(index, t_ds, imu, chip)` (old records: `t_ds = index × 600`).

- [ ] Step 1: host tests first: a timed record round-trips; an old untimed record reads as index×600;
  the 513th reading returns -ENOSPC and the report still finishes; the line formatter for normal, `?`
  and end lines. Watch them fail.
- [ ] Step 2: implement; the reading's time comes from the analysis sample count, same base as lengths.
- [ ] Step 3: `code/scripts/build.sh` → host tests pass, 0 warnings, RAM ≤ 176 KiB.
- [ ] Step 4: commit "report: a timed temperature every 30 s, listed by report temps".

### Task 2: Water estimate and CSV part (page and app, shared cases)

**Files:** `code/bt-web/js/report-summary.js` (or a new `js/report-temps.js`), `js/protocol.js` (parse
the two line kinds), `js/report-csv.js`, `test/protocol-cases.json` (new sections `reportTemps`,
`waterTemp`; extend `reportCsv`), app `rec/Protocol.kt`, `rec/ReportSummary.kt` (or
`rec/ReportTemps.kt`), `rec/ReportCsv.kt`, tests on both sides.

- [ ] Step 1: shared cases: parse lines (normal, `?`, end); water from report 10-like data (start 25.0
  in air, ~21.5 in water), < 3 readings → `—`, readings outside lengths ignored, the 300 s rule; CSV
  with the readings part. Watch both clients fail.
- [ ] Step 2: implement both; `npm test`, `testDebugUnitTest` pass.
- [ ] Step 3: commit "page, app: water temperature estimate and readings in the CSV".

### Task 3: Report screen — Temperatures section and Water tile (page and app)

**Files:** page `js/reports.js` (fetch `report temps N` after `report show`), `js/report-view.js`,
`style.css`; app `rec/Reports.kt`, `ui/ReportsScreen.kt`, summary block.

- [ ] Step 1: tests: the tile switches to Water temp only with an estimate; no section when the
  command is unknown; the fetch is queued like other board commands.
- [ ] Step 2: implement the chart (two lines, legend, lengths shaded) and table on both clients.
- [ ] Step 3: test suites pass; screenshot the page with a fixture.
- [ ] Step 4: commit "page, app: Temperatures section and Water temp tile".

### Task 4: On the board and Ryan's check

- [ ] Update XIAO-7D74 over Bluetooth; record ≥ 2 min; `report temps N` shows a reading every ~30 s
  with times; an old report lists its readings at 60 s steps; page and app show the section.
