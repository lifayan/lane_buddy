# Every temperature in the report, and an estimated water temperature

Short design, 2026-12-29. Status: approved by Ryan ("every 30s is right"; the water estimate
"is good enough", no external sensor).

## Why
Ryan wants every temperature reading kept with the report so the data can be debugged later, and
for swimming the useful number is the water temperature. Today the board reads both sensors once
a minute into the saved report (up to 256), but `report show` gives only start, end and median,
so report 10's tile showed 21.5° (the median) next to "start 25.0, end 23.5".

## What
- **Board**
  - A reading every **30 s** while recording (was 60 s), up to **512** per report (4 h).
  - Each stored temperature record also holds its **time**, in seconds from the recording's start,
    on the same time base as the lengths' start times.
  - Reports saved before this change have no time in their records. They read as `index × 60 s`,
    which was their rule.
  - Report space: about 4 KB more per swim hour (capacity about 125 → about 110 one-hour swims).
- **New shell command** `report temps N`:
  - one line per reading: `report temp 1: 0.0 s, imu 25.0 C, chip 34.2 C` (a failed sensor prints `?`);
  - then `report temps end 66`;
  - errors as `report show`.
- **Water temperature (estimated)**, worked out by the page and the app (one pure function each,
  shared test cases):
  - uses only the IMU readings taken **inside a length**, after the first **300 s** from the first
    length's start (settling);
  - water = their **median** + `WATER_OFFSET_C` (0 for now; set after a swim with a known water
    temperature);
  - fewer than 3 such readings → `—`.
- **Report screen** (page and app)
  - The temp tile becomes **Water temp** `21.6°` with the sub line `estimated · board median 21.5°,
    start 25.0, end 23.5, chip 31.8°`. Without an estimate, the tile shows the board median as
    today, labelled Board temp.
  - A **Temperatures** section below the tiles: a small line chart of both sensors over the
    recording (IMU and chip, two colours with a legend, swim lengths shaded), then the table of
    readings.
  - Hidden when the board has no `report temps` command (older firmware).
- **Download report CSV**: a third part after the lengths, an empty line, then
  `time s,imu C,chip C` with one row per reading, and a `water temp C` summary line (empty if `—`).

## Approaches
1. Clients fetch all readings and estimate water — **chosen**: the board stays simple, the rule can
   change without a firmware update, and it is testable with shared cases.
2. The board computes the water temperature — the rule would need a firmware update for every tweak.
3. An external sensor on the case — not wanted (Ryan: "good enough").

## Left to the builder
- Field layout inside the 32-byte record (with a marker for "has time").
- The chart's look, following the page's dataviz conventions and the report colours.
- Where the 300 s, the `min 3` rule and the offset live, as named constants in both clients.
