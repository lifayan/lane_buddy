# Review Leftovers Tidy-up Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Fix the review leftovers a person would notice: wrong or misleading status lines from the
board, and confusing moments on the page and in the app. Ryan asked for this on 2026-12-30
("start to work on 11").

**Architecture:** There is no new feature. Each item is a small fix with a test, in the code that
owns it. Each fix must be checked against the code first: if an item is already fixed on main,
record that and skip it.

**Tech Stack:** Firmware `code/firmware/recording/bringup` (host tests and build via
`code/scripts/build.sh`). Page `code/bt-web` (`npm test`). App `code/apps/android`
(`ANDROID_HOME=$HOME/Library/Android/sdk ./gradlew testDebugUnitTest assembleDebug`).

**Spec:** this plan. The triage of the deferred review notes from the saved-reports, report-screen,
shake-wake and temp-log work is below.

## Triage
- **In this plan:** items that give the user a wrong or misleading result, or a confusing screen
  (Tasks 1–2).
- **Left for the stroke-pattern work:** swim-analysis internals (peak buffers, boundary tests,
  head-mode details). That work rewrites the same code.
- **Left until the board is out of its sealed box:** shake-wake USR edge cases (a tap lost inside
  power-off; the boot-loop cap for a stuck INT1). Both change the wake path and need USR to test.
- **Not worth it:** wording-only comments, cosmetic colour differences under 0.1 contrast, and
  O(n²) reads that only happen on a full report area.

## Global Constraints
- No change to the swim analysis, the recording format, or the saved-report record layout.
- Shared line formats stay as they are. A new or changed board line must also be parsed by both
  clients, with a shared case in `code/bt-web/test/protocol-cases.json`.
- Stroke names stay "freestyle", "backstroke" or "?".
- RAM ≤ 176 KiB, and the firmware build has 0 warnings.

## Review Focus
1. A swim stopped while the board is still settling gets the right status in `report list`.
2. After a report is deleted, nothing still says that swim is being saved as that report.
3. Download, tapped twice while waiting, saves one file and shows that it is waiting.
4. A failed re-read after a good pool save or delete doesn't claim the save or delete failed.

---

### Task 1: Firmware — truthful saved-report status

**Files:** `src/swim_run.c`, `src/report_shell.c`, `src/swim_shell.c`,
`src/logic/report_store.{c,h}` as needed, and the host tests in `tests/host/`.

- [ ] 1. A report the board couldn't settle (the 5 s settle timeout) is closed as **incomplete**,
  not "complete, truncated".
- [ ] 2. `swim saving report N` is no longer printed after report N was deleted; print nothing, as
  for no report.
- [ ] 3. "swim not saved, report storage full" is not printed when a part-report was in fact
  kept. Use the existing `swim saving report N` line for the kept part, so no new line is needed.
- [ ] 4. `report delete all` can't delete a swim that is finishing at that moment. Keep the
  in-progress check and the delete under one lock hold, or skip a report that is in progress.
- [ ] 5. `report show` on a report that changed mid-read says `report changed` (as `report temps`
  does) instead of `flash error (-11)`.
- [ ] 6. Temp-log leftovers:
  - a public `float swim_time_s(void)` in the swim library header (returns the same `now_s()`)
    replaces `swim_run.c`'s include of the internal `swim_stream.h`;
  - after the 512-reading cap, stop calling `temp_read`.
- [ ] 7. Write the tests first (host tests for 1–5 where the logic is host-testable; otherwise say
  why). Then run build.sh: tests pass, 0 warnings, RAM ≤ 176 KiB.
- [ ] 8. Commit: "board: truthful saved-report status (settle timeout, deleted report, delete-all
  race)".

### Task 2: Page and app — confusing moments

**Files:** page `js/reports.js`, `js/report-view.js`, `style.css`, `README.md`; app
`rec/Reports.kt`, `ui/ReportsScreen.kt`, `ui/DownloadCsv.kt`; tests on both sides.

- [ ] 1. Download waiting for the readings shows "Preparing…" on the button (both clients), and a
  second tap while it waits does nothing. Also add the missing app test for "Back during the wait
  saves nothing" (the fix is already in `DownloadCsv.kt`).
- [ ] 2. A pool save or delete that succeeded, followed by a failed re-read, says the re-read
  failed ("Saved; could not reload the report"), not that the save or delete failed.
- [ ] 3. The pool tile and field don't show the new pool until the re-read confirms it (no tile that
  disagrees with the distances).
- [ ] 4. A "Reload report N" button for a report that was deleted is removed. A re-read error that
  arrives after Back is not shown on the list.
- [ ] 5. The storage-error warning clears when a later list shows free space (it no longer sticks
  until the next swim report).
- [ ] 6. Page:
  - focus goes to the list after deleting from the report screen;
  - "Delete all" doesn't wrap alone at phone width;
  - the length table shows a cue that it scrolls sideways.
- [ ] 7. A `-0.0` temperature shows as `0.0` on both clients.
- [ ] 8. README: say the CSV uses LF line endings.
- [ ] 9. Tests first, then `npm test` and gradle pass. Take page screenshots (light and dark, 420
  px) of the report screen with Download preparing.
- [ ] 10. Commit: "page, app: clearer report actions (download preparing, reload errors, pool
  tile)".

### Task 3: On the board and Ryan's check
- [ ] Update XIAO-7D74 over Bluetooth.
- [ ] `report list`, `report delete` of a test report, and `swim report` show the right lines.
- [ ] Install the app when Ryan asks, and let him check Download "Preparing…".
