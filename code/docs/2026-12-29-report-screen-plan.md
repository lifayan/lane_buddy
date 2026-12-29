# Report Screen and Reports Tab Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Saved reports get their own Reports tab on the web page and in the Android app, and a
report reads like Apple Fitness's pool-swim summary: strokes and time span on top, big coloured
numbers in a two-column grid, then the per-length table.

**Architecture:** One pure summary function per client turns a parsed report into the tile values
(tested against shared cases in `code/bt-web/test/protocol-cases.json`, section `reportSummary`).
Each client renders one summary block, used by the opened saved report (Reports tab) and by the
live report (Swims / board card). The saved-report list moves to the new tab.

**Tech Stack:** plain JS + node tests (`code/bt-web`, `npm test`); Kotlin + Compose
(`code/apps/android`, `./gradlew testDebugUnitTest assembleDebug`).

**Spec:** `code/docs/2026-12-29-report-screen-design.md` (approved 2026-12-29).

## Global Constraints

- Tiles, in this order, two columns: Swim time · Elapsed time (yellow); Distance (blue) · Avg. pace
  (teal); Lengths · Pool length (purple); Avg. strokes · Sets; Board temp (saved reports with a
  temperature only, small `start X, end Y` under it). No heart rate, no calories.
- Values: Swim time = sum of length times, `H:MM:SS`; Elapsed = last length's start + time − first
  length's start, `H:MM:SS`; Distance `500 M` (from `swim end`'s distance); Avg. pace = swim time ÷
  distance × 100, `1'58"/100m`; Lengths = count; Pool length `50 M` or `—`; Avg. strokes = mean
  strokes over full lengths, rounded, `22 /length` (`—` with no full length); Sets = number of
  distinct set numbers; Board temp = IMU temperature `21.4°` (the chip sensor stays in the details
  line under it: `chip 31.8°`). Unknown → `—` (no pool → Distance and Avg. pace `—`).
- Top block: swim icon, `Pool swim · <wrist|head|position unknown>`, one line per stroke in order of
  distance, largest first, `Freestyle (450 m)` / `Backstroke (50 m)` / `Unknown stroke (50 m)`
  (stroke names never "front crawl"); time span `15:13 – 15:41` = report start time + first start
  to + last end, local time, saved reports only, omitted when the time is unknown. Header date
  `Mon, 29 Dec` (saved reports).
- The per-length table stays (stroke per length always shown). Pool correction, Delete and
  Download report stay on the opened report; Download report is also the header's share icon.
- Dark theme with coloured numbers when the system is dark; same layout on light. Tile colours
  pass WCAG AA (4.5:1) on their background in both themes; numbers also carry a text label, so
  colour is never the only cue.
- Page: a third tab `Reports` next to Board and Replay; with more than one connected board the
  list is grouped by board (title = label or name). App: a fourth bottom tab `Reports`; same
  grouping. Report list newest first; tap → report screen; Back → list.
- No firmware change. Existing protocol-cases sections unchanged.

## Review Focus

1. A report with 0 lengths (an empty swim) → tiles show `0`/`—`, no division by zero, no NaN.
2. A board disconnecting while its report is open → the screen keeps showing what it had; actions
   that need the board are disabled, as today.
3. Pool corrected on the opened report → the tiles (distance, pace) update with the new report.
4. Very long swims (> 1 h, > 200 lengths) → `H:MM:SS` keeps hours; the table scrolls.
5. Time unknown (clock not set when the swim was recorded) → no span, header says `Report N`.

---

### Task 1: Summary numbers (page and app, shared cases)

**Files:** Create `code/bt-web/js/report-summary.js`, `code/bt-web/test/report-summary.test.js`,
`code/apps/android/app/src/main/java/dev/lapbuddy/bringup/rec/ReportSummary.kt`,
`.../src/test/java/dev/lapbuddy/bringup/rec/ReportSummaryTest.kt`; Modify
`code/bt-web/test/protocol-cases.json` (new section `reportSummary`).

**Interfaces — produces:**
- JS `reportSummary(report, { startMs, temps } = {})` → `{ strokes: [{name, metres}], span:
  {from, to} | null, tiles: [{key, label, value, unit, sub?}] }`, keys `swim`, `elapsed`,
  `distance`, `pace`, `lengths`, `pool`, `strokes`, `sets`, `temp`. `value`/`unit` are display
  strings exactly as in Global Constraints (`value: "1'58\""`, `unit: "/100m"`).
- Kotlin `reportSummary(report: SwimReport, startMs: Long?, temps: ReportTemps?): ReportSummary`
  with the same fields.

- [ ] Step 1: Shared cases (input = report lines as in the existing sections + startMs + temps;
  output = the object above): `ten_lengths_freestyle_and_back`, `no_pool`, `empty_swim`,
  `over_an_hour`, `no_full_lengths`, `time_unknown`, `temp_none`, `chip_unknown`. Both test files
  read them; watch both fail.
- [ ] Step 2: Implement both; `npm test` and `testDebugUnitTest` pass.
- [ ] Step 3: Commit "page, app: report summary numbers (shared cases)".

### Task 2: Page — Reports tab and report screen

**Files:** Modify `code/bt-web/index.html`, `js/tabs.js`, `js/reports.js`, `js/board.js`,
`style.css`, `README.md`; Create `js/report-view.js` (renders the summary block + table).

- [ ] Step 1: Tests (node, DOM-free where the code allows): the summary block's HTML for the
  `ten_lengths…` case has the tiles in order with their labels; the Reports list groups by board.
- [ ] Step 2: Move the saved-report list from the board card to the Reports tab; opened report =
  report screen; live report on the board card uses the summary block. Dark theme via
  `prefers-color-scheme`.
- [ ] Step 3: `npm test` passes; open the page and check both themes by hand (screenshot in the
  report).
- [ ] Step 4: Commit "page: Reports tab and Apple-style report screen".

### Task 3: App — Reports tab and report screen

**Files:** Modify `ui/AppScreen.kt` (fourth tab), `ui/ReportsSection.kt` → `ui/ReportsScreen.kt`,
`ui/SwimsScreen.kt` (live summary block, saved list removed), theme (dark when the system is);
Create `ui/ReportSummaryBlock.kt`.

- [ ] Step 1: Unit tests where logic moved (list grouping, newest first).
- [ ] Step 2: Implement; Compose previews for the summary block light/dark.
- [ ] Step 3: `testDebugUnitTest assembleDebug` pass.
- [ ] Step 4: Commit "app: Reports tab and Apple-style report screen".

### Task 4: Ryan checks the page and the app

- [ ] Serve the page from this branch; install the app on the Pixel 7 only when Ryan asks.
