# Swim reports saved on the board

Design, 2026-12-29. Status: approved by Ryan, 2026-12-29 (builder check done; his answers included).

## Why

Today a board holds one swim report, calculated from the one recording on its flash. Delete the
recording (to free space, or by mistake) and the report is gone too. Ryan wants the board to keep
several swim reports, each surviving when its recording is deleted, with their own Delete, and to
see the date and time of each swim. He also wants to see the two temperature sensors: in each report,
and live while recording.

## Goals

- Every recording produces a **saved report** on the board, kept in a reserved area of the 16 MB
  recording flash, until Ryan deletes it.
- The report is written **as the swim goes**: the header when the recording starts, each length
  the moment it becomes final (lengths never change once final), and the header and totals
  rewritten whenever they change (e.g. at stop). A power loss keeps every length up to the last
  finished one; such a report shows as **incomplete**.
- Each report carries the **date and time** the swim started. The page and the app set the
  board's clock each time they connect.
- Each report carries **both temperature sensors** (the IMU's and the nRF54L15 chip's), read once
  a minute during the recording, shown as start, end and middle value per sensor.
- Deleting a recording never deletes a report; a report has its own Delete.
- The page and the app list the saved reports and open any one; the recording view shows the
  **live temperature** of both sensors.

## Non-goals

- Editing reports (merge/split lengths, change stroke): later, v1 report work.
- Reports kept on the phone or in the browser.
- Head-position tuning, other strokes (focus is wrist and freestyle).
- Calibrating the temperature against a thermometer (readings are labelled as chip temperatures).
- Re-analysing a saved report with new settings: its lengths, sets and strokes are fixed (only the
  pool length can be corrected, see Decisions).

## Anti-goals

- A report silently deleted or overwritten. When the report area is full (**Ryan: option b**), the
  board keeps every saved report; new swims are still counted and shown live (`swim report` works
  as today) but are **not saved**, and the page and app warn "Report storage full — delete some
  reports". Only Delete removes a report.
- A full report area, a report write error or a missing clock stopping a recording. Recording
  always comes first.
- The saved report disagreeing with the live `swim report` of the same swim.

## Decisions (Ryan)

- Storage: **approach A**, a reserved area of the recording flash (not the settings storage).
- Save on each length; rewrite the header/totals when necessary.
- Show date and time of the swim; the clock comes from the page/app at connect.
- Show both temperature sensors in the report, and live in the recording view.
- When full: keep everything, don't save new reports, warn (option b).
- Report area **1 MB** (~256 reports; costs ~13 min of the ~3.5 h recording space). (Builder check, Ryan.)
- A recording that stops with **0 lengths** frees its report straight away (no swim in it to lose). (Builder check, Ryan.)
- A saved report's **pool length can be corrected afterwards** (it only turns lengths into metres;
  nothing is re-analysed). (Builder check, Ryan.)

## Approaches considered

| | Trade-off | Verdict |
|---|---|---|
| **A. Reserved area on the recording flash** | ~256 reports in 1 MB (one 4 KB sector per typical report); its own small format; recordings lose 1 MB (~13 min of 104 Hz recording out of ~3.5 h) | **Chosen** |
| B. Zephyr settings storage (internal 36 KB) | Reuses settings code; only 6–8 reports; a full area could stop the pool length or label saving | Rejected |
| C. Keep recordings, rebuild the report on demand | No new storage; but a report dies with its recording, which is exactly what Ryan wants to avoid | Rejected |

## Design

### Storage (firmware)

- A new external-flash partition `report`, 1 MB at the end of the 16 MB chip; the `rec`
  partition shrinks (today `rec` is 0x0–0xff0000, so 64 KB at the end is already free; `rec`
  becomes 0x0–0xf00000 and `report` 0xf00000–0x1000000). A recording already on flash that runs
  past the new end must be reported clearly (not silently cut, not mistaken for a report).
- Each report occupies whole 4 KB erase sectors: a header plus ~200 lengths at ~16 B each fits in
  one sector, so most reports take one and the largest possible (SWIM_MAX_LENGTHS 200 plus
  temperatures) one or two. 256 sectors in all. Until the position is known the board saves the
  lengths of both methods (wrist and head), so the saved report can always match the live one;
  this is why a long swim may take two sectors (my call; the builder may drop the unused method's
  lengths once the position settles if it keeps power-loss safety).
- A report has: magic/version, report number (counts up, never reused), start time (Unix seconds,
  or "unknown" when the clock wasn't set since power-on), the settings in force (pool, rest
  threshold, rate, clock factor), position, status (in progress / complete / incomplete), the
  lengths (the fields of `struct swim_length`), the temperature readings or their summary, and the
  totals. A CRC guards the header; each appended length carries its own check so a half-written
  length after a power loss is ignored.
- Appending a length programs bytes into the already-erased sector (no erase, no rewrite).
  Rewriting the header/totals ("if necessary") may use spare header copies in the sector or a
  fresh sector — builder's choice, as long as a power loss during the rewrite leaves either the
  old or the new version readable.
- At boot the firmware scans the 256 sectors to find the reports (highest number, free sectors).
  A report still "in progress" at boot becomes **incomplete** (power was lost).

### When things are written

- `rec start` succeeds → a new report is begun (header with time and settings). If no sector is
  free, none is begun and the board remembers "not saved: full".
- Each length that becomes final (the existing `on_length` hook) → appended.
- Temperatures, read once a minute during the recording → saved with the report.
- The recording ends (any cause: stop, full flash, power-off) → the last lengths, position,
  totals and temperature summary are written and the report is marked complete. If it has
  **0 lengths**, its sector(s) are erased instead and no report is kept (Ryan).
- A recompute (`swim report` after a reboot) never writes a saved report; the saved report was
  written live.

### Clock

- New shell command `clock set <unix-seconds>` (and `clock` → `clock <unix-seconds>` or
  `clock unset`). The page and the app send it right after connecting, from the phone's or
  computer's time. Kept from uptime; lost at power-off (no clock battery) until the next connect.
  A report started with no clock set shows its date as unknown.
- The board stores UTC; the page and app show local time.

### Temperature

- IMU: the LSM6DS3TR-C's temperature output. Chip: the nRF54L15 TEMP peripheral (Zephyr die
  temperature sensor). One decimal, °C.
- New shell command `temp` → `temp imu 24.1 C, chip 25.0 C` (a sensor that fails reads `?`).
- In a report: per sensor, start, end and median of the once-a-minute readings.

### Shell commands (exact lines are the builder's, in the style of `rec` and `swim`)

- `report list` → one line per saved report (number, date/time or unknown, status, lengths,
  distance), then an end line with the count and free space (`full` when full).
- `report show <n>` → the report in the same line format as `swim report` (so the existing page
  and app parsers read it), plus lines for date/time, status and temperatures.
- `report delete <n>` and `report delete all`.
- `report pool <n> <m>` / `report pool <n> off`: corrects a saved report's pool length (rewrites
  its header; same 5–100 m rule as `swim pool`). The live `swim report` keeps using the board's
  `swim pool` setting (my call).
- `swim report` keeps meaning "the swim being recorded, or the last one"; it adds a line saying
  whether that swim is being saved (or `not saved, report storage full`).

### Web page and Android app

- On connect: set the clock, read `report list`.
- A **Saved reports** list per board: local date and time, lengths, distance, status. Opening one
  shows the existing report table plus date/time and temperatures, and a pool-length box that
  corrects that report's pool. Each has Delete (confirm), and "Delete all" (confirm).
- The current-report section stays for the live swim.
- The recording view shows the **live temperature** of both sensors, refreshed every few seconds.
- A "Report storage full" warning when the board says so.

## Constraints

- Firmware RAM ≤ 176 KiB (168.6 KiB now): the report writer needs a small buffer, not a whole
  report in RAM.
- The sampler never blocks; report flash writes never delay recording writes (recording wins).
- Flash wear: one sector erase per report; appends need no erase.
- Shared parser cases in `code/bt-web/test/protocol-cases.json` for every new line, used by the
  page and app tests.

## Relation to the multi-recording design (2026-12-27, not yet approved)

That design splits the `rec` partition into 4 slots; with this one, the slots are computed from
the smaller `rec` partition. A saved report may note which recording it came from, for display
only.

## Order

Finish Task 9 of the on-board swim report and merge it into main, then build this on a new branch.

## Left to the builder

Exact line formats; on-flash layout details; how the header rewrite survives a power cut; the
temperature driver calls; UI layout within the existing page and app style.
