# Android app: board control (recorder) and a Swims placeholder — design

Status: approved by Ryan, 2026-12-25.

## Why

Ryan wants to collect data and debug boards from his phone at the pool, without a laptop. Today
recording control only exists in the web page (`code/bt-web`), which needs the Mac. Later the app
will also show the swimmer's view (the swim report) so Ryan can check what the swimmer app will
look like; this step only makes room for it.

The app records nothing itself. Recordings stay on the board, and Ryan downloads them with the web
page on the Mac as today.

## Goals

- Connect one or more boards at once (three positions on one swimmer, or three swimmers).
- Per board: label (e.g. "Alice", "left wrist"), battery, signal, recording status from the board.
- Start and stop recording per board; **Start all / Stop all** with one shared rate.
- Live accelerometer and gyro charts while a board records.
- **Delete** a board's recording, to clear bad data and free the board's storage.
- Keep the existing self-test results and console, now aimed at any connected board.
- A **Swims** tab that is a placeholder for the swim report.

## Non-goals

- Downloading recordings, saving or sharing CSV files (Ryan: "no need for the download").
- Replay of recordings.
- The swim report itself: length counting, pace, stroke rate. Next step, its own design.
- Charging status (the XIAO can't report it; see the nPM1300 note in the conversation of
  2026-12-25 — comes with the custom board's firmware).
- Renaming the app or package from lapbuddy to lanebuddy.
- iOS, Play Store.
- Any firmware change. The app uses the shell commands the firmware already has.

## Anti-goals (a failure even if it works)

- The app reads a board differently from the web page (a status, live sample or battery value the
  two would show differently).
- Recording over, or deleting, a recording that was not downloaded without the person being
  asked first.
- One board's trouble (out of range, slow reply) freezing the others' cards or buttons.
- Live charts or status polls flooding the console so the shell can't be used.

## Constraints

- Existing project `code/apps/android`: Kotlin, Jetpack Compose, `minSdk 31`, `targetSdk 36`,
  `compileSdk 37.2`, package `dev.lapbuddy.bringup`, plain Android BLE APIs, no third-party BLE
  library, permissions `BLUETOOTH_SCAN` (neverForLocation) and `BLUETOOTH_CONNECT` only.
- Build: `JAVA_HOME="/Applications/Android Studio.app/Contents/jbr/Contents/Home" ./gradlew
  :app:assembleDebug :app:testDebugUnitTest`.
- Board side, unchanged: Nordic UART Service shell, one connection per board
  (`CONFIG_BT_MAX_CONN=1`), so a board connected to the app can't be connected to the web page at
  the same time.
- Shell commands used: `rec info`, `rec start <rate> [force]`, `rec stop`, `rec erase`,
  `rec live <from>`, `test`, `test <check>`, `test battery`. Their formats are defined in
  `code/firmware/bringup/src/logic/rec_format.c` and parsed today by `code/bt-web/js/protocol.js`.
- Rates offered: the same as the web page's rate choice.

## Approaches considered

| | Approach | Trade-off |
|---|---|---|
| **A (picked)** | Extend the Kotlin app: one connection per board, port the web page's protocol and session logic to Kotlin with the same test cases, native Compose charts | Builds on the working BLE code; the swim report can be native later. The small protocol code (~120 lines) exists in JS and Kotlin; shared test cases keep them in step. |
| B | Show the web page inside the app | Android's WebView has no Web Bluetooth, so every BLE call would need a hand-written bridge. Gets the page's look for free but is fiddly, and the swim report would sit on a stopgap. |
| C | Chrome on Android with the web page | No work, but no app to grow the swim report into, nowhere to keep swims, stops when the screen locks. |

Ryan picked A on 2026-12-25.

## What Ryan sees

Three bottom tabs: **Boards**, **Console**, **Swims**.

```
 Boards                          [+ Add board]
 ┌───────────────────────────────────────────┐
 │ XIAO-F89D  [Alice        ]  ▮▮▮ 3.9 V  -58│
 │ ● Recording 04:12 (15:58 max)     [Stop]  │
 │ ~~~~~~~~ accel ~~~~~~~~                   │
 │ ~~~~~~~~ gyro  ~~~~~~~~                   │
 └───────────────────────────────────────────┘
 ┌───────────────────────────────────────────┐
 │ XIAO-7D74  [left wrist   ]  ▮▮  3.7 V  -71│
 │ 48,210 samples at 104 Hz, 7:43.           │
 │ Not downloaded yet.     [Delete]  [Start] │
 └───────────────────────────────────────────┘
   Rate ( 52 Hz | 104 Hz )    [Start all] [Stop all]
```

### Boards tab

- **Add board** opens the existing scan list (`ScanRoute`, with its permission and Bluetooth-off
  handling). Tapping a board adds its card and connects; the list closes. A board that already has
  a card reconnects that card instead of adding a second one.
- **Card**: board name; label field; battery (volts, rough percent; same 3.3–4.2 V mapping and
  wording as the web page); signal (RSSI, as today); one status line; Start / Stop; Delete; the
  last error for this board. Disconnected cards stay, faded, with **Reconnect** and **Remove**.
- **Status line**, from `rec info`, same wording as the web card: "Nothing recorded.",
  "Recording, N samples so far (size).", "N samples at R Hz, S s, size. Downloaded." / "Not
  downloaded yet.", the incomplete (cut off by a reset) case, and dropped samples when nonzero.
  Kept word for word, including "to download": the download happens on the Mac.
  While recording: elapsed time and the maximum length the board can hold.
- **Live charts**: two small charts per recording card, accel (m/s²) and gyro (rad/s), x/y/z
  lines, the last 10 seconds, scrolling. Shown only while that board records.
- **Start**: sends `rec start <rate>`. If the board answers that its recording was not
  downloaded, ask "The recording on XIAO-F89D (Alice) has not been downloaded. Record over it?";
  yes sends `rec start <rate> force`.
- **Stop**: `rec stop`.
- **Delete**: enabled when the board holds a recording and is not recording. Always confirms
  ("Delete the recording on XIAO-F89D (Alice)?"). When it was not downloaded, the confirm says so
  in its own sentence and the delete button in the dialog says "Delete anyway". Then `rec erase`.
  (My call: the web page only asks when the recording was not downloaded; the app always asks,
  because a tap on a phone at the pool is easier to make by mistake.)
- **Start all / Stop all**: shown with two or more connected boards. Start all sends the start to
  every connected idle board at the same moment, in parallel. Boards holding a recording that was
  not downloaded are asked about once, together (names listed); declining starts only the others.
  The button reads "Start the other N" when some are already recording.
- **Rate**: one choice for all boards, locked while any board records.

### Console tab

The existing board screen's Results and Console views, with a board picker at the top when two or
more boards are connected. Results: Run all and single-check chips, as today. Console: type any
command. Traffic the Boards tab generates (status polls, `rec live`, battery reads) is hidden from
the console, following the rules in `bt-web/js/board.js` `onLine`.

### Swims tab

A placeholder: a short line that the swim report is coming in the next version, and nothing else.
It exists so the navigation does not change when the report arrives.

## How it works

### Per-board link (Kotlin `BoardLink`, from `BoardConnection`)

`BoardConnection` already connects, raises the MTU, enables notifications, writes in chunks and
polls RSSI. Add the web page's `BoardLink` behaviour (`bt-web/js/ble.js`) on top:

- Line reassembly from notifications; strip ANSI escapes and `\r`; the echoed command after the
  prompt becomes `$ <command>` so it never parses as a reply; drop empty lines.
- `command(text, isDone = isRecReply, quietMs = 5000)`: one command at a time per board (a queue);
  collects reply lines until `isDone` accepts one; fails if no line arrives for `quietMs` or the
  link drops.
- `send(text)`: raw console text, queued after any running command.
- A short settle delay after notifications are enabled before the first command, as the web page
  does (500 ms), because the board enables its shell then.

### Protocol (Kotlin `Protocol`, port of `bt-web/js/protocol.js`)

`parseStatus`, `parseError`, `parseLiveLine` (base64 + CRC-32 check), `decodeSamples`
(little-endian int16 ×6, accel /100, gyro /1000), `parseBattery`, `crc32`. Same field-by-field
status parsing, so unknown fields are skipped, not fatal.

**Shared test cases** (my call): the protocol tests' input lines and expected results move to one
JSON file, `code/bt-web/test/protocol-cases.json`, read by both the Node tests and the Kotlin JVM
tests. A format change then fails both test suites until both parsers are fixed. The existing
`protocol.test.js` cases are the starting set; `protocol.test.js` is rewritten to read the file.
  In JSON, sample bytes are arrays of numbers and an expected CRC failure is `"throws": "CRC"`.

### Per-board session (Kotlin `BoardSession`, port of `bt-web/js/board.js`)

Holds the link, the last status, busy flag, live sample buffer, battery reading, label, last error.
Same behaviour as the web session, minus download:

- On connect: `rec info`, then battery now and every 30 s (`test battery`).
- While recording: `rec info` every second, and the live loop: `rec live <next>` back to back,
  40 ms pause after a reply with samples, 100 ms after an empty one; `next = 0` after a reconnect
  (the board answers with its newest samples). Ends when recording stops or the link drops.
- Actions lock that card's buttons while they run; errors show on that card only.
- Label stored on the phone per board name (my call: SharedPreferences, key
  `board-label:<name>`). It is separate from the web page's labels.

### App-level hub (my call)

The list of sessions lives above the screens (an app-scoped holder, not a per-screen ViewModel), so
switching tabs keeps every connection. The live loop and status polls pause while the app is not
visible and resume when it returns; the board keeps recording either way. Connections are not held
in the background beyond what Android does on its own: no foreground service.

### Concurrency

Self-tests and console commands need no extra lock while a board records: the firmware already
answers unsafe work with "busy: recording".


Each board's commands are serialised by its own queue; boards run independently. Android allows
several GATT connections; the target is three boards at once with live charts.

## Testing

- JVM unit tests: protocol (shared JSON cases), line reassembly and echo cleaning (port of
  `ble.test.js`), status-line wording (new tests, written from `render()` in `bt-web/js/board.js`; the web page
  has no tests for it), the Start all decision logic
  (who is started, who is asked about, what declining does), console filtering.
- On a phone with both XIAO boards: connect two, Start all at 104 Hz, watch live charts on both,
  Stop all, check `rec info` agrees with the web page afterwards, Delete one, start one over a
  recording that was not downloaded (confirm appears), walk out of range with one (only that card
  goes offline; Reconnect works).

## Left to the builder

- Compose structure, chart drawing (Canvas is enough), colours, the exact navigation component.
- How the Kotlin tests find the shared JSON file (Gradle test resource dir or a relative path).
- Whether `BoardLink` is a new class wrapping `BoardConnection` or `BoardConnection` grows.
- How the scan list is presented when adding a board (full screen or sheet).
