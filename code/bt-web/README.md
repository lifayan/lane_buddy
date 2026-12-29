# bt-web

A web page that talks to a XIAO nRF54L15 (or a SWIM board) over Bluetooth from a Mac. It connects, starts and stops a motion recording, downloads it as CSV with every block checked, deletes it, and gives you the board's shell.

Chrome or Edge only (Web Bluetooth). The page must be served from `localhost`, not opened as a file:

```sh
cd code/bt-web && python3 serve.py
```

Then open <http://localhost:8000> in Chrome and click **Connect a board**. macOS asks once to let Chrome use Bluetooth. `serve.py` turns caching off, so a reload always picks up the current page code; with a plain `python3 -m http.server`, Chrome can keep running an older copy.

**Several boards at once.** Click **Connect another board** for each one (Chrome's picker connects one board per click). Each board gets its own card with its own Start, Stop, download and battery. **Start all** and **Stop all** send the command to every connected board at the same moment, so recordings from several body positions or several swimmers line up to within a few tens of milliseconds. Give each card a label, such as "left wrist" or a swimmer's name. It is stored on the board itself (up to 40 bytes, Chinese works too), so every browser and the Android app show the same one, and it goes into the CSV header and file name. Press Enter or click away to save it. A label this browser remembered from before moves to the board on the first connect, if the board has none. In the shell, `label`, `label set <text>` and `label clear` do the same; the shell only takes ASCII typed as is, so the page sends other text as `\xHH` escapes in quotes. If a board drops out, its card stays, with **Reconnect** and **Remove**. The shell sends to the board picked next to it.

Each card also has a **Report** section, the board's own swim analysis. Set the pool length (5 to 100 m; the board stores it, and emptying the field forgets it). **Rest after (s)** is the pause after which a wall turn counts as a rest and starts a new set (10 to 25 s, default 15, stored on the board; emptying the field puts the default back); it applies from the next recording, and also to a stored swim if the board restarts (it powers off after 10 idle minutes), because the report is then worked out again from the flash. Then press **Refresh**: the page runs `swim report` and shows one row per length, with a Breaths column when the board is on the head. After a reset the board first works through the recording on its flash, which can take a while. If the report fails or stops before its `swim end` line, the page says why and keeps the previous table. The firmware needs the `swim` shell command.

On connect the page sets the board's clock (`clock set`), so saved reports carry a date. While connected, the card shows the board's temperature every 5 s. A recording the board reports as damaged can only be deleted. Above the live report's table, the card shows the same summary block as a saved report (strokes and tiles, without the time span or temperature).

The **Reports** tab (`#reports`) lists the swims each connected board has stored (`report list`), newest first, with the date in local time, or "time unknown" when the board had no clock. With two or more boards the list is grouped by board, titled by its label or else its name. **Refresh list**, **Delete** and **Delete all** (which ask first) are on each board's group. When the report storage is full the group says so: new swims are counted but not saved until you delete some.

Tapping a report opens its report screen: the date in the header (or "Report N" when the time is unknown), back on the left and a share icon on the right (= **Download report**). Under it a round swim icon with `Pool swim · <position>`, one line per stroke with its distance (largest first), and the time span in local time. Then two columns of tiles, label above a big number with a small unit: Swim time and Elapsed time (yellow), Distance (blue), Avg. pace (teal), Lengths and Pool length (purple), Sets, Total rest (the sum of the rests between sets), Avg. strokes, and Board temp (the IMU's, with start, end and the chip's reading under it) when the report has one. An unknown value shows `—`. Below: type a pool length and press **Save pool** to correct its distances (empty forgets it; the tiles follow), **Download report**, **Delete**, and the table with one row per length. Wherever the set number changes, a muted row such as `Rest 1:05` sits between the two sets: the time from the end of the set's last length (its start + time) to the start of the next set's first length, `M:SS` under an hour and `H:MM:SS` from an hour. A board that disconnects leaves the opened report on screen, with the actions that need the board disabled.

The report surfaces follow the system's light or dark setting (`prefers-color-scheme`). Every number colour has at least 4.5:1 contrast on its background, computed with the WCAG formula: light (on `#ffffff`) time `#8a6500` 5.3, distance `#1f5fbf` 6.1, pace `#0b766c` 5.5, lengths/pool `#6a44c2` 6.5; dark (on `#0b1418`) time `#f2dc3c` 13.4, distance `#5eaaff` 7.7, pace `#4fd8c8` 10.6, lengths/pool `#b69cff` 8.2. Each number also has its text label, so colour is never the only cue. To look at the Reports tab without a board, serve this folder and open `test/report-fixture.html#reports` (dev only: two pretend boards with reports from `test/protocol-cases.json`; `?open=a:2#reports` opens a report screen, `?card` shows the live summary on a card).

**Download report**, under the live report's totals and on an opened saved report, saves what the page shows: `key,value` summary lines (for a saved report its number, local date, status and temperatures; `rest time` is the Total rest tile's value), an empty line, then one row per length, whose `rest after s` column holds the rest before the next set (empty when the set goes on). A saved report's file is `lanebuddy-<label or board>-report-<n>-<date>-<time>.csv`, named for the report's start time (`-time-unknown` when the board had no clock); the live report's is `lanebuddy-<label or board>-swim-<date>-<time>.csv`, named for the moment of download. Lines end in LF (`\n`). The Android app writes the same file to the phone's Downloads folder.

The **Replay** tab plays a saved CSV back through the same charts, with an overview of the whole recording to jump around in. It needs no board, and a connected board stays connected while you replay. Open the file or drop it anywhere on the page; `#csv=<path>&t=<seconds>` in the URL opens a CSV served from this folder at a given time, `#replay` opens the tab.

The CSV starts with `# board`, `# label` (only when the board has one), `# rate_hz`, `# samples`, `# duration_s`, `# firmware`, then `t_s,ax,ay,az,gx,gy,gz` (m/s² and rad/s). `t_s` uses the rate the board measured, not the nominal 104 or 52 Hz.

Tests for the protocol, download, report and CSV code (Node 20+):

```sh
cd code/bt-web && npm test
```
