# Swimmer app Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A Flutter app in `code/apps/user` for one swimmer, running first on Android: it pairs the
swimmer's boards, starts and stops a swim on all of them, keeps each swim's reports on the phone,
shows the best board's report, and updates board firmware by version number.

**Architecture:** The app talks to each board over the existing Bluetooth shell (Nordic UART),
using Dart ports of the web page's line parsers and report summary, checked against the same shared
cases. A board client turns commands into typed results over an abstract transport, so everything
above Bluetooth is unit-tested with fakes. A JSON file store holds swims; a controller runs
start, stop, sync, delete and cleanup; the screens read the controller. One firmware change adds a
version number.

**Tech Stack:** Flutter 3.50.1 / Dart 3.14 (installed with Homebrew), `flutter_reactive_ble`,
`mcumgr_flutter`, `path_provider`; firmware NCS v3.4.2 (Zephyr, MCUboot).

**Spec:** `code/docs/2027-01-01-user-app-design.md`

## Global Constraints

- One swimmer per app; boards shown by name (label when set, else the Bluetooth name `XIAO-xxxx` / `SWIM-xxxx`).
- Start sends `rec start 104` to every reachable paired board; never `force`.
- A full board is never overwritten: warn "<board> is full. Delete some old recordings to swim with it." and offer its recordings to delete (`rec erase <n>`), or start without it.
- A board not found at Start does not block the swim: "<board> not found: swimming with <others>".
- While swimming the screen shows only "Swimming" and a Stop swim button.
- All of a paired board's reports are imported, including ones from before pairing.
- Delete swim removes it from the phone and from every board holding one of its reports; a board out of range gets it later, and the report is never re-imported.
- Reports stay on the board until its report storage is full; then the app deletes that board's oldest reports already on the phone.
- One pool length and one rest time for the swimmer, sent to every board.
- The numbers match the board apps: the same summary as `code/bt-web/js/report-summary.js`, tested on `code/bt-web/test/protocol-cases.json`.
- App words: no "rec", "NUS", "SMP", "firm cycles", "force". Strokes: "Freestyle", "Backstroke", "Unknown stroke" (never "front crawl"). The stroke is shown on every length.
- The only firmware change is the version number; `code/scripts/build.sh` stays at 0 warnings.
- Android first (Ryan's Pixel). iOS builds must compile but are not device-tested in this plan.
- Never commit `records/`, `orders/`, `91954.pdf` or JLC order files; `git add` named paths only.
- Install on the Pixel only when Ryan says so (Task 9 asks).

## Review Focus

1. A board drops out during sync (out of range at Stop, phone locked): nothing is lost, and the next connect finishes the import. Pinned in Task 5 (`sync resumes after a dropped link`).
2. A report still "in progress" just after Stop: not imported half-done; imported once complete. Pinned in Task 5 (`in-progress report waits`).
3. A report with "time unknown" (the board lost its clock): becomes its own swim, never misfiled into another. Pinned in Task 4 (`time unknown is its own swim`).
4. The same report seen again (app restart, second sync): no duplicate swim, and a deleted one never comes back. Pinned in Task 4 (`no duplicates, deleted stays deleted`).
5. A board on firmware without `version`: shown as needing an update, never a crash; a board newer than the app's image is left alone. Pinned in Task 3 (`old firmware has version 0.0.0`) and Task 8 (`newer board is not offered an update`).

---

### Task 1: Firmware version number

**Files:**
- Create: `code/firmware/recording/bringup/VERSION`
- Create: `code/firmware/recording/bringup/src/logic/version_fmt.c`, `.../src/logic/version_fmt.h`
- Create: `code/firmware/recording/bringup/src/version_shell.c`
- Modify: `code/firmware/recording/bringup/CMakeLists.txt` (add the two sources)
- Modify: `code/firmware/recording/bringup/tests/host/test_logic.c`
- Modify: `code/bt-web/js/protocol.js`, `code/bt-web/test/protocol-cases.json` (section `version`), `code/bt-web/test/protocol.test.js`, `code/bt-web/js/board.js` (ask `version` at connect, show it in the board's details)
- Modify: `code/apps/android/app/src/main/java/dev/lapbuddy/bringup/rec/Protocol.kt`, its `ProtocolTest.kt`, `BoardSession.kt`, `ui/BoardCard.kt` (same)

**Interfaces:**
- Produces: shell `version` → `version 0.0.1`; older firmware answers `version: command not found`.
- Produces: `parseVersion(line) -> {major, minor, patch} | null` (JS and Kotlin), shared cases `version`.
- Produces: the MCUboot image version of `zephyr.signed.bin` equals the `VERSION` file.

- [ ] **Step 1: Host test** `test_version_line`: `version_line(buf, sizeof buf, 0, 0, 1)` writes `"version 0.0.1"`; `(2, 13, 7)` writes `"version 2.13.7"`; a 10-byte buffer returns -ENOSPC.
- [ ] **Step 2:** `code/firmware/recording/bringup/tests/host/run.sh` → FAIL (undefined `version_line`).
- [ ] **Step 3:** `int version_line(char *buf, size_t size, unsigned major, unsigned minor, unsigned patch)` in `src/logic/version_fmt.c` (returns length or -ENOSPC). `VERSION` file: `VERSION_MAJOR = 0`, `VERSION_MINOR = 0`, `PATCHLEVEL = 1`, `VERSION_TWEAK = 0`, `EXTRAVERSION =`. `version_shell.c` registers `version`, printing `version_line(APP_VERSION_MAJOR, APP_VERSION_MINOR, APP_PATCHLEVEL)` from `app_version.h`. With a `VERSION` file, Zephyr signs the MCUboot image with that version; if this NCS does not, set `CONFIG_MCUBOOT_IMGTOOL_SIGN_VERSION="0.0.1+0"` in `prj.conf` from the same numbers.
- [ ] **Step 4:** host tests PASS; `code/scripts/build.sh >| /tmp/b.txt` → exit 0, no `warning:`; `imgtool dumpinfo` (or `west sign` output) on `build/xiao_nrf54l15_nrf54l15_cpuapp/bringup/zephyr/zephyr.signed.bin` shows version 0.0.1.
- [ ] **Step 5: Shared cases** `version`: `"version 0.0.1"` → `{major:0,minor:0,patch:1}`; `"version 2.13.7"` → `{2,13,7}`; `"version: command not found"` → null; `"version 1.0"` → null. Node `npm test` (in `code/bt-web`) and `./gradlew test` (in `code/apps/android`) FAIL, then add `parseVersion` to both, then PASS.
- [ ] **Step 6:** The page and the developer app ask `version` after connecting and show `Firmware 0.0.1` (or `Firmware older than 0.0.1` on `command not found`) in the board's details, small. Tests as the label display's.
- [ ] **Step 7: Commit** `firmware: version number (0.0.1), shown by the page and the app`.

### Task 2: Flutter project and the protocol port

**Files:**
- Create: `code/apps/user/` with `flutter create --org dev.lanebuddy --project-name lanebuddy --platforms android,ios .`
- Create: `code/apps/user/lib/board/protocol.dart`
- Create: `code/apps/user/test/protocol_test.dart`, `code/apps/user/test/cases.dart` (loads `../../bt-web/test/protocol-cases.json` relative to the package root)
- Create: `code/apps/user/tool/test.sh` (`flutter test`), and add it to `code/apps/README.md`

**Interfaces:**
- Produces, each returning null for a line that is not theirs, with the JS names in Dart style and the same fields as the JS objects in the cases' `want`:
  `parseSwimLine`, `parseSwimRest`, `parseReportListLine`, `parseReportTempLine`, `parseReportTempsLine`, `parseReportReply`, `parseSwimSaving`, `parseRecListLine`, `parseStatus`, `parseError`, `parseClockLine`, `parseLabel`, `parseVersion`, `cleanLine`.
  Return types are Dart classes (e.g. `SwimLen {n, set, start, secs, strokes, full, stops, stroke, breaths, metres}`) with a `toJson()` matching the case's `want`, so the tests compare maps.

- [ ] **Step 1:** `flutter create` as above; `flutter build apk --debug` succeeds. If it fails on Android licenses or cmdline-tools, stop and report: Ryan installs "Android SDK Command-line Tools" in Android Studio's SDK Manager and runs `flutter doctor --android-licenses`.
- [ ] **Step 2: Tests**: for each section `swim`, `swimRest`, `reportList`, `reportTemp`, `reportTemps`, `reportReply`, `swimSaving`, `recList`, `status`, `error`, `clock`, `label`, `version`, `clean`: every case's `parse…(line).toJson()` (or null) equals `want`.
- [ ] **Step 3:** `tool/test.sh` → FAIL (undefined functions).
- [ ] **Step 4:** Port the regexes from `code/bt-web/js/protocol.js` and `cleanLine` from `code/bt-web/js/ble.js`.
- [ ] **Step 5:** `tool/test.sh` → PASS.
- [ ] **Step 6: Commit** `user app: Flutter project and the board line parsers (shared cases)`.

### Task 3: Report summary port and the board client

**Files:**
- Create: `code/apps/user/lib/report/summary.dart` (port of `report-summary.js` and `waterTemp`/`collectReportTemps` from `report-temps.js`)
- Create: `code/apps/user/lib/board/shell.dart`, `code/apps/user/lib/board/board_client.dart`
- Test: `code/apps/user/test/summary_test.dart`, `code/apps/user/test/board_client_test.dart`, `code/apps/user/test/fake_transport.dart`

**Interfaces:**
- Produces: `ReportSummary reportSummary(BoardReport r, {DateTime? start, double? water})` with `strokes`, `span`, `rests`, `tiles` (`Tile {key, label, value, unit, sub}`), same texts as JS; `List<Rest> reportRests(List<SwimLen>)`; `double? waterTemp(List<TempReading>, List<SwimLen>)`.
- Produces: `abstract class Transport { Stream<List<int>> get received; Future<void> write(List<int> bytes); Future<void> close(); Stream<void> get disconnected; }`
- Produces: `class Shell { Shell(Transport t); Future<List<String>> command(String text, bool Function(String line) isDone, {Duration quiet = const Duration(seconds: 5)}); }` — serial queue, writes `text\n` in 20-byte chunks, splits replies into `cleanLine` lines, throws `LinkLost` on disconnect and `Quiet` when no line arrives for `quiet`.
- Produces: `class BoardClient { BoardClient(Shell s);`
  `Future<Version> version()` (0.0.0 on `command not found`),
  `Future<void> setClock(DateTime now)`, `Future<double?> pool()`, `Future<void> setPool(double? m)`, `Future<double> rest()`, `Future<void> setRest(double s)`,
  `Future<StartResult> start()` (`started`, `alreadyRecording`, `full`, `failed(reason)`), `Future<void> stop()`,
  `Future<ReportList> reports()` (`items`, `free` or `full`), `Future<BoardReport> report(int n)` (the `report show` lines and parsed report), `Future<List<TempReading>> reportTemps(int n)`,
  `Future<void> deleteReport(int n)`, `Future<void> setReportPool(int n, double? m)`,
  `Future<List<RecItem>> recordings()`, `Future<void> eraseRecording(int n)` `}`.
  `BoardReport {int number; DateTime? time; String status; List<String> lines; String position; double? pool; List<SwimLen> lengths; SwimEnd end; TempPair? temps}`.

- [ ] **Step 1: Summary tests:** every `reportSummary` case (its `zone` applied, `startMs`, `temps`, `lines`) gives the case's `want`; every `waterTemp` case gives `want`; `reportTemps` cases as in `report-temps.test.js`.
- [ ] **Step 2: Client tests** with a `FakeTransport` that answers scripted lines:
  `start sends rec start 104 and never force`; `start maps "rec: error, storage full" to full`; `start maps "rec: error, already recording" to alreadyRecording`; `reports parses list and free`; `report(7) parses report show lines`; `old firmware has version 0.0.0` (reply `version: command not found`); `a dropped link throws LinkLost`; `a silent board throws Quiet after the quiet time`.
- [ ] **Step 3:** `tool/test.sh` → FAIL.
- [ ] **Step 4:** Implement. Wait times as `code/bt-web/js/reports.js` (`QUIET_MS` 10 s, delete-all 60 s) and `swimQuiet` in `swim.js`.
- [ ] **Step 5:** `tool/test.sh` → PASS.
- [ ] **Step 6: Commit** `user app: report summary (shared cases) and the board client`.

### Task 4: The swim store

**Files:**
- Create: `code/apps/user/lib/store/models.dart`, `code/apps/user/lib/store/swim_store.dart`
- Test: `code/apps/user/test/swim_store_test.dart`

**Interfaces:**
- Consumes: `BoardReport` (Task 3).
- Produces: `class SwimStore { static Future<SwimStore> open(Directory dir); ...` — one file `swims.json` in `dir`, written to a temp file then renamed.
  `List<PairedBoard> boards` / `addBoard(PairedBoard)` / `forgetBoard(String name)`; `PairedBoard {String name; String remoteId}`.
  `Settings settings` / `setSettings(Settings)`; `Settings {double? pool; double rest}` (rest default 15).
  `Swim startSwim(DateTime at, List<String> boards)`; `Swim {String id; DateTime? startedAt; List<String> boards; List<StoredReport> reports}`; `StoredReport {String board; int number; DateTime? time; List<String> lines; List<String> tempLines}`.
  `FileResult file(String board, BoardReport r, List<String> tempLines)` → `added`, `duplicate`, `deleted` (never re-imported).
  `bool has(String board, int number)`; `List<Swim> swims` (newest first).
  `void deleteSwim(String id)` → queues `PendingDelete {board, number}` per report; `List<PendingDelete> pendingDeletes(String board)`; `void doneDelete(String board, int number)`.
  `void correctPool(String id, double? m)` → queues `PendingPool {board, number, metres}`; `pendingPools(board)` / `donePool(...)`.
  `StoredReport best(Swim s)`.
- Filing rule: a report with a time goes to the swim whose `boards` contains its board and whose `startedAt` is within 60 s of the report's time; otherwise it becomes a new swim with `startedAt` = the report's time (null when unknown).
- Best rule: a report whose position is `wrist` before `head` before `?`; then more full lengths; then more lengths; then the earlier board in `boards`.

- [ ] **Step 1: Tests:** `report files into the swim started with it` (start 18:05:00 on [A, B]; A's report at 18:05:02 and B's at 18:05:01 land in that swim); `a report with no matching swim is its own swim`; `time unknown is its own swim`; `no duplicates, deleted stays deleted` (file twice → `duplicate`; delete the swim, file again → `deleted`, swims unchanged); `store survives reopening`; `best prefers a wrist report, then more full lengths`; `delete queues a board delete per report`; `correct pool queues a board update and changes the numbers` (the summary of the stored report uses the corrected pool).
- [ ] **Step 2:** `tool/test.sh` → FAIL. **Step 3:** implement. **Step 4:** PASS.
- [ ] **Step 5: Commit** `user app: swim store (filing, best board, deletes, pool corrections)`.

### Task 5: The swim controller

**Files:**
- Create: `code/apps/user/lib/app/swim_controller.dart`
- Test: `code/apps/user/test/swim_controller_test.dart` (fake `BoardClient`s via an interface `Boards { Future<BoardClient?> connect(PairedBoard b); }`)

**Interfaces:**
- Consumes: `BoardClient` (Task 3), `SwimStore` (Task 4).
- Produces: `class SwimController extends ChangeNotifier { SwimController(SwimStore store, Boards boards);`
  `Map<String, BoardState> boardStates` (`inRange`, `away`);
  `Future<StartOutcome> startSwim({Set<String> skip = const {}})` → `StartOutcome {List<String> started; List<String> notFound; List<String> full}`; a swim is created only when `started` is not empty;
  `bool get swimming`; `Future<void> stopSwim()`;
  `Future<void> sync(String board)`; `Future<void> deleteSwim(String id)`; `Future<void> correctPool(String id, double? m)`;
  `Future<List<RecItem>> recordings(String board)`; `Future<void> eraseRecording(String board, int n)` `}`.
- `sync` order: `setClock`; pool and rest set when they differ from `settings`; pending deletes and pool corrections; then every report not yet on the phone whose status is `complete` is fetched (`report`, `reportTemps`) and filed; then cleanup: when the list says `full` or `free` < 5, delete the board's oldest reports that the phone has, 5 at a time, until `free` ≥ 5 or none are left.
- `stopSwim` sends `stop` to every board in the swim that is in range, then `sync`s each; boards out of range sync on their next connect.

- [ ] **Step 1: Tests:** `start on two boards creates one swim`; `a board not found does not block`; `a full board is reported and not started`; `already recording counts as started`; `stop then sync files both reports into the swim`; `sync resumes after a dropped link` (fake throws `LinkLost` after the first report; a second `sync` imports the rest, no duplicates); `in-progress report waits` (status `in progress` is skipped, imported on a later sync once `complete`); `sync pushes the settings only when they differ`; `delete swim deletes on boards in range and later on the others`; `cleanup deletes only reports the phone has`.
- [ ] **Step 2:** FAIL. **Step 3:** implement. **Step 4:** PASS.
- [ ] **Step 5: Commit** `user app: swim controller (start, stop, sync, delete, cleanup)`.

### Task 6: Bluetooth transport and the home, swimming and settings screens

**Files:**
- Create: `code/apps/user/lib/board/ble_transport.dart` (`flutter_reactive_ble`: scan for names starting `XIAO-` or `SWIM-`, connect, NUS service `6e400001-b5a3-f393-e0a9-e50e24dcca9e`, RX `6e400002-…` write, TX `6e400003-…` notify, 500 ms pause after enabling notifications), and `BleBoards implements Boards`
- Create: `code/apps/user/lib/ui/home_screen.dart`, `swimming_screen.dart`, `settings_screen.dart`, `pair_screen.dart`, `full_board_sheet.dart`, `theme.dart`; `lib/main.dart`
- Modify: `android/app/src/main/AndroidManifest.xml` (BLUETOOTH_SCAN with `neverForLocation`, BLUETOOTH_CONNECT), `ios/Runner/Info.plist` (`NSBluetoothAlwaysUsageDescription`: "LaneBuddy uses Bluetooth to talk to your boards.")
- Test: `code/apps/user/test/screens_test.dart` (widget tests on a fake controller)

**Interfaces:**
- Consumes: `SwimController` (Task 5).
- Home: app title "LaneBuddy", ⚙ to Settings, one chip per paired board by name (filled when in range), **Start swim**, the latest swim card (date and time, pool, distance, elapsed time, lengths, pace), then History (date, distance), each opening the report (Task 7's `ReportScreen`).
- Swimming: the text "Swimming" and a **Stop swim** button, nothing else.
- Settings: Boards (pair, forget), Pool length (metres or "Not set"), Rest time (seconds, 10 to 25), Firmware (Task 8 fills it).
- Full board sheet: the Global Constraints text, the board's recordings (date, length, "Saved to computer" when downloaded) each with Delete, and "Start without <board>".

- [ ] **Step 1: Widget tests:** `home shows Start swim and the boards by name`; `swimming shows only Swimming and Stop swim` (no other text widgets); `a board not found shows the not-found message once`; `a full board opens the sheet with its recordings`; `no developer words` (scan all text in every screen for `rec`, `NUS`, `SMP`, `force`, `firm`).
- [ ] **Step 2:** FAIL. **Step 3:** implement. **Step 4:** `tool/test.sh` PASS; `flutter build apk --debug` and `flutter build ios --debug --no-codesign` succeed.
- [ ] **Step 5: Commit** `user app: Bluetooth link, home, swimming and settings screens`.

### Task 7: Report and lengths screens

**Files:**
- Create: `code/apps/user/lib/ui/report_screen.dart`, `code/apps/user/lib/ui/lengths_screen.dart`, `code/apps/user/lib/report/sets.dart`
- Test: `code/apps/user/test/report_screen_test.dart`, `code/apps/user/test/sets_test.dart`

**Interfaces:**
- Consumes: `reportSummary` (Task 3), `SwimStore.best` (Task 4), `SwimController.deleteSwim/correctPool` (Task 5).
- Produces: `List<SetRow> swimSets(List<SwimLen> lengths, double? pool)` → per set: number, stroke names in order of distance, distance, time (sum of length times), and the rest after it (from `reportRests`).
- Report screen (pushed, full screen, as the spec's "Swim report"): header Back, date `Fri, 1 Jan`, share (CSV as `reportCsv` in `code/bt-web/js/report-csv.js`, shared cases `reportCsv`), menu **Correct pool length** / **Delete swim** (asks "Delete this swim from the phone and its boards?"); board chips by name, starting on the best; top block `Pool swim · <position>`, strokes with distances, time span; tiles in the order of the 29 Dec design with its colours; **Sets** card with the first 3 sets, then **Show more** (always shown: it opens the lengths).
- Lengths screen (pushed): the table `# · Stroke · Time · Strokes · full/partial`, grouped by set, rest rows `Rest 1:20`, following the chosen board.
- Light and dark from the phone; colours contrast-checked (WCAG AA) on both.

- [ ] **Step 1: Tests:** `sets group lengths and carry the rest`; `report shows the tiles in order`; `board chips switch the report`; `show more opens the lengths screen`; `every length row shows its stroke`; `Unknown stroke, never ?`; `share writes the CSV of the shared cases`; `delete asks, then leaves the screen`.
- [ ] **Step 2:** FAIL. **Step 3:** implement. **Step 4:** PASS.
- [ ] **Step 5: Commit** `user app: report and lengths screens`.

### Task 8: Firmware update

**Files:**
- Create: `code/apps/user/tool/bundle_firmware.sh` (copies the built `zephyr.signed.bin` to `code/apps/user/assets/firmware/lanebuddy.bin` and writes `assets/firmware/version.txt` from the firmware `VERSION` file)
- Create: `code/apps/user/lib/board/firmware.dart`, `code/apps/user/lib/ui/firmware_section.dart`
- Test: `code/apps/user/test/firmware_test.dart`

**Interfaces:**
- Consumes: `BoardClient.version` (Task 3), Settings (Task 6).
- Produces: `bool needsUpdate(Version board, Version app)` (true only when board < app); `class FirmwareUpdater { Stream<double> update(String remoteId, Uint8List image); }` over `mcumgr_flutter` (upload, test, reset; MCUboot confirms on boot).
- Settings shows per board `Firmware 0.0.1` and, when `needsUpdate`, **Update** (progress, then "Updated to 0.0.1" after the board comes back and reports the version). No automatic prompts.

- [ ] **Step 1: Tests:** `older board is offered an update`; `same version is not`; `newer board is not offered an update`; `old firmware (0.0.0) is offered an update`.
- [ ] **Step 2:** FAIL. **Step 3:** implement. **Step 4:** PASS; `flutter build apk --debug` succeeds with the asset.
- [ ] **Step 5: Commit** `user app: firmware update by version`.

### Task 9: On the Pixel with the boards

No new code unless a step fails (then a fix with its test, committed as `user app: fix <what>`).

- [ ] **Step 1:** Ask Ryan to install on the Pixel and to turn on two boards. Only then `flutter install` (or `flutter run --release`).
- [ ] **Step 2:** Update both boards to firmware 0.0.1 from the app (they run older firmware); Settings then shows `Firmware 0.0.1` for each.
- [ ] **Step 3:** Pair both; set pool 50 m; Start swim; shake the boards for 1 minute; Stop swim. Expected: one swim in History with both boards' reports, the report screen opens, Show more lists lengths.
- [ ] **Step 4:** Turn one board off before Start: the not-found message, the swim starts on the other.
- [ ] **Step 5:** Delete the swim: gone from the phone; `report list` from the web page no longer lists its reports.
- [ ] **Step 6:** Record the results in the ledger and tell Ryan.
