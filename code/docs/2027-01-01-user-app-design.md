# Swimmer app (`code/apps/user`): design

Design, 2027-01-01. Status: approved by Ryan, 2027-01-01 (his answers folded in).

## Why

Every app so far is a developer tool: the web page (`code/bt-web`) and the Android app
(`code/apps/android`) show shells, raw recordings, charts and several swimmers' boards at once.
Ryan wants an app "dedicated for end users": a swimmer on their own phone starts a swim, swims,
and afterwards reads what they did. It runs on iPhone and Android. It starts with today's XIAO
boards, so it can be used now, before the SWIM board with its button, screen and buzz exists.

## Who it is for

- One swimmer per app. Every swim in the app is theirs: no swimmer names, no filters by person.
- One swimmer may own and wear two or three boards at once: left wrist, right wrist, head.
- Several swimmers' boards on one phone stays in the developer Android app (Ryan).

## Goals

- **Boards:** find the swimmer's boards over Bluetooth, pair them and remember them. Each board
  is shown by its name.
- **Settings:** pool length and rest time, set once in the app and sent to every board.
- **Start and Stop:** one press starts recording on all the swimmer's boards together; one press
  stops them all. A physical button on the board replaces this later (Ryan).
- **After a swim:** the reports come down from each board, are kept together as one swim, and
  one report is shown (below).
- **History:** every swim is kept on the phone, newest first.
- **Firmware updates** for the boards from the app, offered when a board's firmware version is
  older than the one inside the app. The firmware gets a version number for this (Ryan).

## Non-goals (first version)

- Combining several boards into one report (boards vote per length). A later project, once there
  are filmed swims with two or three boards worn together (Ryan: "A now, B later").
- Anything shown while swimming beyond the Stop button (Ryan: "no need to show details on mobile
  app when swimming"). No timer, no live lengths.
- Raw recordings, downloads of motion data, the shell, motion charts, temperature charts.
- Several swimmers, accounts, cloud sync, sharing to other fitness apps.
- App Store / Play Store release. Installed from the Mac for now.
- Heart rate and calories (the board cannot measure them).

## Anti-goals (a failure even if it works)

- A swim lost because the phone was away, locked or out of range at Stop. The boards record
  without the phone, and the app must catch up later.
- One board missing at Start blocks the swim.
- The swimmer sees a different distance or lap count than the board apps show for the same
  report.
- Developer words in the app: no "rec", "NUS", "SMP", "firm cycles", "force". Stroke names are
  "Freestyle", "Backstroke" and "Unknown stroke" (never "front crawl").

## Approaches considered

| Approach | Trade-off | Verdict |
|---|---|---|
| **Flutter** | One Dart codebase for both phones; mature BLE (`flutter_reactive_ble`, used instead of `flutter_blue_plus` for licence reasons, Ryan's decision of 2027-01-01); Nordic's official `mcumgr_flutter` for firmware updates. The board code (~120-300 lines of parsers) is rewritten in Dart, kept in step by the shared test cases. | **Chosen by Ryan, 2027-01-01** |
| Compose Multiplatform | Reuses the Kotlin board code; iPhone BLE through a third-party library, iPhone firmware update needs Swift glue | Second choice |
| Two native apps | Best fit per phone, every feature built twice | Too costly |
| React Native | Weaker BLE and firmware-update libraries | Weakest fit |
| Web app | iPhone Safari has no Web Bluetooth | Ruled out |

Report with several boards (Ryan chose A):

| | |
|---|---|
| **A. One report from the best board, a switch to each board's own** | Chosen |
| B. Combine the boards into one report | Later project |
| C. All reports side by side | Rejected: which distance is right? |

## What the swimmer sees

### Home (one screen, Ryan chose over three tabs)

```
LaneBuddy                     ⚙
● XIAO-F89D ● XIAO-7D74 ● XIAO-EAEA
[        Start swim         ]
Latest swim · today 18:05 · 50 m
1,150 m              28:40
23 lengths · 2:08 /100 m
History
28 Dec                 940 m
26 Dec                 422 m
```

- The board chips show which paired boards are in range, by board name.
- ⚙ opens settings: boards (pair, name, forget), pool length, rest time, firmware update.
- Tapping a swim opens its report as a new full screen.

### While swimming

```
LaneBuddy

        Swimming

[        Stop swim          ]
```

Only the Stop button. If a board cannot be reached at Start, the app says so once ("XIAO-EAEA
not found: swimming with XIAO-F89D and XIAO-7D74") and starts on the others.

### Swim report (new screen, as Apple's Fitness app opens a pool swim)

Follows the report-screen design of 29 Dec (`code/docs/2026-12-29-report-screen-design.md`)
and its rests addition, unchanged apart from the board switch:

- Header: Back, the date (`Fri, 1 Jan`), share (the report as CSV, same format as the page's
  Download report), and a menu with **Correct pool length** and **Delete swim**, as on the 29 Dec
  design.
- Board switch: one chip per board that reported, by board name, starting on the best board.
- Top block: swim icon, `Pool swim · <position>`, one line per stroke with its distance, the time
  span.
- Tiles, two columns: Swim time · Elapsed time; Distance · Avg. pace; Lengths · Pool length;
  Sets · Total rest; Avg. strokes · Board temp. Colours as that design; `—` when unknown.
- **Sets** card: each set's strokes, distance and time, with a rest row between sets. The first
  few sets, then **Show more**.
- **Show more** opens the **Lengths** screen: the per-length table grouped by set, stroke on every
  row, rest rows between sets, following the board switch.
- Follows the phone's dark or light mode.

## How it works

### Talking to a board

Each board already does everything the app needs, over the Bluetooth shell the page and the
Android app use (Nordic UART service `6e400001-…`, one command per line). No firmware change is
needed for the first version. The commands, with their line formats in `code/bt-web/js/protocol.js`:

| When | Commands |
|---|---|
| On connect | `clock set <unix>` (so reports carry the time), `swim pool <m>`, `swim rest <s>` when they differ from what the swimmer set in the app; a setting never set in the app is taken over from the board instead |
| Start swim | `rec start 104` (never `force`; a full board is handled below) |
| Stop swim | `rec stop` |
| Catching up | `report list`, then `report show <n>` for each report not yet on the phone |
| Storage, Delete swim | `report delete <n>`; `rec list`, `rec erase <n>` when a board's recording storage is full |
| Firmware version | the new version command, and the image version over SMP (below) |
| Firmware update | the MCUmgr SMP service (already on the board, `code/docs/2026-12-26-ble-dfu.md`) |

The board keeps recording if Bluetooth drops, so the phone can be left in a locker after Start.
Each board stops by itself after lying still for 10 minutes, if Stop is never pressed.

### One swim from several boards

- Start records a swim on the phone: its start time and the boards it started.
- After Stop, or whenever the app next connects to a board, it fetches that board's new reports
  and files each under the swim whose start time it matches (the report's time is its recording's
  start; matched within a minute). A report that matches no swim (started from the web page, or
  by the future board button) becomes a swim of its own.
- The best board, from each report's own detected position: a wrist report before a head one
  (the wrist method is the tested one); among wrists, more full lengths, then more lengths. The
  swimmer can switch to any board's report.

### Which reports the app takes

All of a paired board's reports, including those recorded before pairing (Ryan: "should show
all recorded swims"). A report recorded without the app (from the web page, or by the future board
button) becomes a swim of its own.

### Correcting and deleting

- **Correct pool length** changes the pool for every board's report of that swim: the numbers are
  recomputed on the phone, and the new pool is also sent to each board with `report pool <n> <m>`
  when the board is next in range.
- **Delete swim** removes it from the phone and from every board that holds one of its reports
  (`report delete <n>`). A board out of range gets the delete when it is next in range; until
  then the app remembers it, so the report is never imported again.

### A full board at Start

A board whose recording storage is full does not overwrite anything (Ryan). At Start the app
warns: "XIAO-F89D is full. Delete some old recordings to swim with it." and opens that board's
recordings (date, length, whether downloaded). The swimmer deletes some, then starts. The other
boards are not held up: the swimmer can also start without the full board. Reports are separate
from recordings, so deleting a recording keeps the swim in the history.

### Firmware version (a firmware change)

- The firmware gets a version number, `MAJOR.MINOR.PATCH`, in one place in the firmware source,
  raised with every firmware change that is released to boards.
- The board reports it: a shell command (`version` → `version 0.0.1`), and the same number as the
  MCUboot image version, so SMP's image list shows it too.
- The app carries one firmware image and its version. Settings shows each board's version, and
  offers **Update** when the board's is older. A board with a newer version (flashed from the Mac)
  is left alone.
- The web page and the developer app show the version too (small, in the board's details).

### Storage on the phone

A local database of swims, each holding its boards' parsed reports and the report lines as the
board sent them (so a later app version can re-parse them). Nothing leaves the phone.

### Storage on the board

Reports stay on the board after the phone has them, so Ryan can still see them from the web
page. When a board says its report storage is full or nearly full, the app deletes that board's
oldest reports that are already on the phone.

### Numbers

The summary (distance, pace, sets, rests, averages) is computed the way `code/bt-web/js/report-summary.js`
computes it, tested against the same shared cases in `code/bt-web/test/protocol-cases.json`
(`reportSummary` and the report-line parsers), read by the Dart tests as they are by the Node and
Kotlin tests.

## Constraints

- Flutter, in `code/apps/user`; iPhone and Android from one codebase.
- iPhone builds need Xcode; installing on other people's iPhones needs an Apple Developer
  account (TestFlight, $99 a year). Without one, an install on Ryan's own iPhone expires after
  7 days. Nothing is installed on the Mac without Ryan's OK (Flutter SDK, Xcode, CocoaPods).
- Today's firmware on the XIAO boards, plus the version number above: the only firmware change.
- Recording rate 104 Hz for now (Ryan).

## Decisions (Ryan, 2027-01-01)

- All recorded swims on a paired board are shown.
- Boards are shown by name; the app does not ask where each is worn.
- Delete swim removes it from the boards and the phone.
- The firmware gets a version number.
- 104 Hz for now.
- A full board is never overwritten: the app warns and asks the swimmer to delete some recordings.
- Reports stay on the board until its report storage fills, then the app deletes the oldest ones
  already on the phone (for now).
- One pool length and one rest time for the swimmer, sent to every board.
- Flutter SDK and CocoaPods installed on the Mac (Xcode and Android Studio were already there).

## My calls

- Android first, on the Pixel; iPhone once an iPhone (and, for other people, an Apple Developer
  account) is available.
- Correct pool length changes every board's report of the swim, on the phone and on the boards.

## Left to the builder

- Flutter packages beyond `flutter_reactive_ble` and `mcumgr_flutter` (state management, local
  database), colours contrast-checked on both themes, icons, spacing.
- How the app recognises a board (Bluetooth name `XIAO-xxxx` today, `SWIM-xxxx` later), and which
  name it shows (the board's label when set, else its Bluetooth name).
- How the Sets card picks how many sets to show before Show more.
