# bt-web

A web page that talks to a XIAO nRF54L15 (or a SWIM board) over Bluetooth from a Mac. It connects, starts and stops a motion recording, downloads it as CSV with every block checked, deletes it, and gives you the board's shell.

Chrome or Edge only (Web Bluetooth). The page must be served from `localhost`, not opened as a file:

```sh
cd code/bt-web && python3 serve.py
```

Then open <http://localhost:8000> in Chrome and click **Connect a board**. macOS asks once to let Chrome use Bluetooth. `serve.py` turns caching off, so a reload always picks up the current page code; with a plain `python3 -m http.server`, Chrome can keep running an older copy.

**Several boards at once.** Click **Connect another board** for each one (Chrome's picker connects one board per click). Each board gets its own card with its own Start, Stop, download and battery. **Start all** and **Stop all** send the command to every connected board at the same moment, so recordings from several body positions or several swimmers line up to within a few tens of milliseconds. Give each card a label, such as "left wrist" or a swimmer's name. It is stored on the board itself (up to 40 bytes, Chinese works too), so every browser and the Android app show the same one, and it goes into the CSV header and file name. Press Enter or click away to save it. A label this browser remembered from before moves to the board on the first connect, if the board has none. In the shell, `label`, `label set <text>` and `label clear` do the same; the shell only takes ASCII typed as is, so the page sends other text as `\xHH` escapes in quotes. If a board drops out, its card stays, with **Reconnect** and **Remove**. The shell sends to the board picked next to it.

Each card also has a **Report** section, the board's own swim analysis. Set the pool length (5 to 100 m; the board stores it, and emptying the field forgets it). **Rest after (s)** is the pause after which a wall turn counts as a rest and starts a new set (10 to 25 s, default 15, stored on the board; emptying the field puts the default back); it applies from the next recording, and also to a stored swim if the board restarts (it powers off after 10 idle minutes), because the report is then worked out again from the flash. Then press **Refresh**: the page runs `swim report` and shows one row per length, with a Breaths column when the board is on the head. After a reset the board first works through the recording on its flash, which can take a while. If the report fails or stops before its `swim end` line, the page says why and keeps the previous table. The firmware needs the `swim` shell command.

On connect the page sets the board's clock (`clock set`), so saved reports carry a date. **Saved reports** lists the swims the board has stored (`report list`), with the date in local time, or "time unknown" when the board had no clock. **Open** shows one report's lengths and temperatures; type a pool length and press **Save pool** to correct its distances (empty forgets it). **Delete** and **Delete all** ask first. When the report storage is full the card says so: new swims are counted but not saved until you delete some. While connected, the card shows the board's temperature every 5 s. A recording the board reports as damaged can only be deleted.

**Download report**, under the report's totals and on an opened saved report, saves what the page shows: `key,value` summary lines (for a saved report its number, local date, status and temperatures), an empty line, then one row per length. The file is `lanebuddy-<label or board>-report-<n>-<date>-<time>.csv`, or `-swim-<date>-<time>.csv` for the live report, named for the moment of download. The Android app writes the same file to the phone's Downloads folder.

The **Replay** tab plays a saved CSV back through the same charts, with an overview of the whole recording to jump around in. It needs no board, and a connected board stays connected while you replay. Open the file or drop it anywhere on the page; `#csv=<path>&t=<seconds>` in the URL opens a CSV served from this folder at a given time, `#replay` opens the tab.

The CSV starts with `# board`, `# label` (only when the board has one), `# rate_hz`, `# samples`, `# duration_s`, `# firmware`, then `t_s,ax,ay,az,gx,gy,gz` (m/s² and rad/s). `t_s` uses the rate the board measured, not the nominal 104 or 52 Hz.

Tests for the protocol, download, report and CSV code (Node 20+):

```sh
cd code/bt-web && npm test
```
