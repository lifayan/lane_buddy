# bt-web

A web page that talks to a XIAO nRF54L15 (or a SWIM board) over Bluetooth from a Mac. It connects, starts and stops a motion recording, downloads it as CSV with every block checked, deletes it, and gives you the board's shell.

Chrome or Edge only (Web Bluetooth). The page must be served from `localhost`, not opened as a file:

```sh
cd code/bt-web && python3 serve.py
```

Then open <http://localhost:8000> in Chrome and click **Connect**. macOS asks once to let Chrome use Bluetooth. `serve.py` turns caching off, so a reload always picks up the current page code; with a plain `python3 -m http.server`, Chrome can keep running an older copy.

The **Replay** tab plays a saved CSV back through the same charts, with an overview of the whole recording to jump around in. It needs no board, and a connected board stays connected while you replay. Open the file or drop it anywhere on the page; `#csv=<path>&t=<seconds>` in the URL opens a CSV served from this folder at a given time, `#replay` opens the tab.

The CSV starts with `# board`, `# rate_hz`, `# samples`, `# duration_s`, `# firmware`, then `t_s,ax,ay,az,gx,gy,gz` (m/s² and rad/s). `t_s` uses the rate the board measured, not the nominal 104 or 52 Hz.

Tests for the protocol, download and CSV code (Node 20+):

```sh
cd code/bt-web && npm test
```
