# Report screen and Reports tab (page and app)

Short design, 2026-12-29. Status: approved by Ryan (tile list as proposed; "ignore the heart rate
and calories for now").

## Why
Ryan wants the swim report to read like Apple Fitness's pool-swim summary (his three reference
screenshots): the strokes and time span at the top, then large coloured numbers in a two-column
grid. Saved reports get their own tab in both the web page and the Android app.

## What
- **Reports tab** (page and app): the saved-report list (newest first), as today's saved-reports
  section, moved out of the Swims view. Tapping a report opens the report screen; Back returns to the
  list. The pool correction, Delete and Download report stay on the opened report.
- **Report screen** (an opened saved report; the live report on Swims uses the same summary block):
  - Header: date (`Mon, 29 Dec`), back, and a share/download icon (= Download report).
  - Top block: a round swim icon, `Pool swim · <position>`, one line per stroke with its distance
    (`Freestyle (450 m)`, `Backstroke (50 m)`, `? (50 m)`), and the time span `15:13 – 15:41`
    (local time; omitted when the time is unknown; the live report shows no span).
  - Tiles, two columns, label above a big number with a small unit:
    Swim time (sum of length times, `0:19:46`) · Elapsed time (first length start to last length
    end) — yellow; Distance (`500 M`) — blue; Avg. pace (swim time per 100 m, `1'58"/100m`) — teal;
    Lengths · Pool length — purple; Avg. strokes (per full length, `22 /length`) · Sets;
    Board temp (`21.4°`, small `start 21.4, end 21.5`) for saved reports with a temperature.
    Tiles whose value is unknown (no pool length → no distance/pace) show `—`.
  - Below: the per-length table as today (stroke per length always shown).
- **Not shown:** heart rate and calories (the board can't measure them; left out for now).
- **Theme:** dark background with the coloured numbers when the phone/computer is in dark mode;
  the same layout on light otherwise. Colours chosen to pass contrast on both.

## Approaches
1. Restyle in place (keep reports inside Swims) — rejected: Ryan asked for a Reports tab.
2. Reports tab + summary block shared by saved and live reports — **chosen**: one summary
   component per client, one set of numbers.
3. A separate report page/activity per report — more navigation than the list → detail needs.

## Left to the builder
- Exact colour values per theme (contrast-checked), icon, spacing.
- The summary numbers are computed by one pure function per client from the parsed report,
  tested with shared cases in `code/bt-web/test/protocol-cases.json` (section `reportSummary`).

## Addition, 2026-12-29: rests (Ryan: "yes")
Ryan saw report 10 count his stops only as new sets, with nothing showing the rests. Added:
- A **rest row** in the length table wherever the set number changes: `Rest 1:05`, the gap from the
  end of the last length of one set (start + time) to the start of the next set's first length.
  `M:SS` under an hour, `H:MM:SS` from an hour.
- A **Total rest** tile (Ryan asked for "total rest time") = the sum of those gaps (my call: rests between sets only, not Elapsed − Swim
  time, which would also count every turn). Tile order becomes: Swim time · Elapsed time; Distance ·
  Avg. pace; Lengths · Pool length; Sets · Total rest; Avg. strokes · Board temp.
- CSV: a `rest time` summary line, and a `rest after s` column on the length rows (empty when none).
