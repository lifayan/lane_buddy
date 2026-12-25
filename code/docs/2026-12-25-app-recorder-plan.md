# Android app board control Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Turn the single-board test app into a multi-board recorder control (connect several boards, start/stop/Start all, live charts, delete) with the existing self-tests in a Console tab and an empty Swims tab.

**Architecture:** Pure Kotlin logic first, each JVM-tested: `Protocol` (port of `bt-web/js/protocol.js`, checked against a JSON file shared with the Node tests), `BoardLink` (line assembly and one-command-at-a-time queue over a `Transport`), card wording and the Start all decision, the live sample buffer. Then `BoardSession` (one per board, port of `bt-web/js/board.js` minus download) and an app-scoped `BoardHub` holding the sessions. Last, Compose: bottom tabs Boards / Console / Swims.

**Tech Stack:** Kotlin, Jetpack Compose (Material 3), kotlinx.coroutines, plain Android BLE, JUnit 4, `org.json` (tests only), Node's built-in test runner for `bt-web`.

**Spec:** `code/docs/2026-12-25-app-recorder-design.md` (approved 2026-12-25).

## Global Constraints

- Project `code/apps/android`; package `dev.lapbuddy.bringup`; `minSdk 31`, `targetSdk 36`, `compileSdk 37.2`; app name stays "lapbuddy test".
- No third-party BLE library. Permissions `BLUETOOTH_SCAN` (neverForLocation) and `BLUETOOTH_CONNECT` only. No foreground service.
- No firmware change. Commands used: `rec info`, `rec start <rate> [force]`, `rec stop`, `rec erase`, `rec live <from>`, `test`, `test <check>`, `test battery`.
- Rates: 104 Hz (default) and 52 Hz, one choice for all boards, locked while any board records.
- Timings from `bt-web/js/board.js`: status poll 1 s while recording; live loop pause 40 ms after a reply with samples, 100 ms after an empty one; `rec live` quiet timeout 3000 ms; battery every 30 s with 3000 ms timeout; default command quiet timeout 5000 ms; 500 ms settle after notifications are enabled.
- Battery percent: `round((v − 3.3) / (4.2 − 3.3) × 100)` clamped 0–100.
- Live charts show the last 10 s.
- Label storage: SharedPreferences, key `board-label:<name>`.
- Build and test: `cd code/apps/android && JAVA_HOME="/Applications/Android Studio.app/Contents/jbr/Contents/Home" ./gradlew :app:assembleDebug :app:testDebugUnitTest` (zero new warnings). Web tests: `cd code/bt-web && npm test`.
- Branch `recording`; one commit per task; `git add` named paths only (the repo has unrelated user files; never `git add -A`). Commit messages end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **A board goes out of range during the live loop or a command:** only its card goes offline, its pending command fails with "disconnected", other cards keep updating; Reconnect on the card works. Test `BoardLinkTest.disconnect_fails_the_waiting_command` (Task 3) and `BoardSessionTest.disconnect_clears_status_and_stops_polling` (Task 5).
2. **Console traffic vs background traffic:** status polls, `rec live` lines and battery reads never reach the console; a command typed while the live loop runs still gets its reply shown. Test `ConsoleFilterTest` (Task 4).
3. **The app thinks a board is idle but it is already recording** (started from the web page): Start refreshes and shows the running recording instead of an error. Test `BoardSessionTest.start_when_already_recording_refreshes` (Task 5).
4. **Notification chunks split mid-line or carry several lines**, including a split inside a UTF-8 multibyte character: lines come out whole. Test `BoardLinkTest.lines_split_across_chunks` (Task 3); `Transport.incoming` emits bytes, decoding happens in `LineAssembler`.
5. **Start all with a mix of boards** (one recording, one with a recording not downloaded, one idle, one failing): the right ones start, one question names the held boards, declining starts only the others, failures show on their own cards. Test `StartAllTest` (Task 4).

---

### Task 1: Shared protocol test cases (web side)

**Files:**
- Create: `code/bt-web/test/protocol-cases.json`
- Modify: `code/bt-web/test/protocol.test.js`, `code/bt-web/test/ble.test.js`

**Interfaces:**
- Produces: `protocol-cases.json`, an object with these arrays (Task 2 reads the same file):
  - `crc32`: `{ "ascii": string, "crc": "8 hex" }`
  - `status`: `{ "line": string, "want": object|null }`; `want` lists only the fields to check, from `state, samples, rateHz, seconds, maxSamples, downloaded, dropped, link`
  - `error`: `{ "line": string, "want": string|null }`
  - `data`: `{ "line": string, "want": {"offset": n, "bytes": [n…]} | null }` or `{ "line", "throws": "CRC" }` (web only; the app has no download)
  - `live`: `{ "line", "want": {"first": n, "count": n, "samples": [n…]} | null }` or `{ "line", "throws": "CRC" }`; samples compared within 1e-6 relative
  - `decode`: `{ "bytes": [n…], "want": [n…] }`
  - `battery`: `{ "line", "want": {"volts": n|null, "ok": bool, "note": string} | null }`
  - `clean`: `{ "raw": string, "want": string }` (for `cleanLine`)

- [ ] **Step 1: Write `protocol-cases.json`** with every case in today's `protocol.test.js` and `ble.test.js` `cleanLine` test, plus:
  - `error`: `"rec: error, not recording"` → `"not recording"`; `"rec: idle, 0 samples"` → null.
  - `live`: `"rec live 1234 1QMAAP9/IwYAgAAA f50edd0e"` → first 1234, count 1, samples `[9.81, 0, 327.67, 1.571, -32.768, 0]`; `"rec live 7 1QMAAP9/IwYAgAAAOvxkAAAA6AMY/AEA bc93aed5"` → first 7, count 2, samples `[9.81, 0, 327.67, 1.571, -32.768, 0, -9.66, 1.0, 0.0, 1.0, -1.0, 0.001]`; `"rec live 1 1QMAAP9/IwYAgAAA 00000000"` → throws CRC; `"rec live 50  00000000"` → first 50, count 0, samples `[]`; `"rec data 1234 1QMAAP9/IwYAgAAA f50edd0e"` → null.
  - `status`: the escape-prefixed incomplete line stays as a JSON `\u001b` escape.

- [ ] **Step 2: Rewrite `protocol.test.js`** to load the file (`JSON.parse(readFileSync(new URL('./protocol-cases.json', import.meta.url)))`) and generate one `test()` per case per section, named `<section>: <line or ascii>`. `crc` compares `crc32(enc(ascii))` to `parseInt(crc, 16)`. `cleanLine` cases move here from `ble.test.js`; `ble.test.js` keeps only `echoes never end a reply`.

- [ ] **Step 3: Run the web tests**

Run: `cd code/bt-web && npm test`
Expected: all pass, test count ≥ the 36 before plus the new cases.

- [ ] **Step 4: Commit**

```bash
git add code/bt-web/test/protocol-cases.json code/bt-web/test/protocol.test.js code/bt-web/test/ble.test.js
git commit -m "bt-web: protocol test cases in a JSON file the app shares"
```

---

### Task 2: Kotlin `Protocol`

**Files:**
- Create: `code/apps/android/app/src/main/java/dev/lapbuddy/bringup/rec/Protocol.kt`
- Create: `code/apps/android/app/src/test/java/dev/lapbuddy/bringup/rec/ProtocolTest.kt`
- Modify: `code/apps/android/app/build.gradle.kts` (test dep, system property), `code/apps/android/gradle/libs.versions.toml` (`org.json:json`, newest stable)

**Interfaces:**
- Produces, in package `dev.lapbuddy.bringup.rec`:
  - `enum class RecState { IDLE, RECORDING, STORED, INCOMPLETE }`
  - `data class RecStatus(val state: RecState, val samples: Int, val rateHz: Int?, val seconds: Double?, val maxSamples: Int?, val downloaded: Boolean, val dropped: Int, val link: String?)`
  - `data class LiveChunk(val first: Int, val count: Int, val samples: FloatArray)` (rows of 6: ax, ay, az m/s², gx, gy, gz rad/s)
  - `data class Battery(val volts: Double?, val ok: Boolean, val note: String)`
  - `class CrcMismatch(at: Int) : Exception("CRC mismatch in line at $at")`
  - `object Protocol { fun crc32(bytes: ByteArray): Long; fun parseStatus(line: String): RecStatus?; fun parseError(line: String): String?; fun parseLiveLine(line: String): LiveChunk? /* throws CrcMismatch */; fun decodeSamples(bytes: ByteArray): FloatArray; fun parseBattery(line: String): Battery?; fun cleanLine(raw: String): String; fun isRecReply(line: String): Boolean; const val SAMPLE_SIZE = 12 }`

- [ ] **Step 1: Wire the shared file into JVM tests.** In `build.gradle.kts`: `testImplementation(libs.json)` and
  `testOptions { unitTests.all { it.systemProperty("protocolCases", rootProject.file("../../bt-web/test/protocol-cases.json").absolutePath) } }`.

- [ ] **Step 2: Write `ProtocolTest`**: loads `System.getProperty("protocolCases")` with `org.json.JSONObject`, and for each case in `crc32`, `status`, `error`, `live`, `decode`, `battery`, `clean` asserts the Kotlin result matches (`status` checks only the keys in `want`; `throws: "CRC"` expects `CrcMismatch`; floats within 1e-6 relative). One `@Test` per section, failure messages naming the line. Plus `isRecReply("$ rec info") == false`, `isRecReply("rec: idle, 0 samples") == true`.

- [ ] **Step 3: Run it to see it fail**

Run: `./gradlew :app:testDebugUnitTest --tests '*ProtocolTest'`
Expected: FAIL, `Protocol` unresolved.

- [ ] **Step 4: Implement `Protocol`** as a line-for-line port of `bt-web/js/protocol.js` and `cleanLine`/`isRecReply` from `bt-web/js/ble.js` (status fields read one by one after the sample count, `, link ` always last; base64 via `java.util.Base64`; int16 little-endian, accel /100, gyro /1000).

- [ ] **Step 5: Run the tests**

Run: `./gradlew :app:testDebugUnitTest`
Expected: PASS, all suites.

- [ ] **Step 6: Commit**

```bash
git add code/apps/android/app/src/main/java/dev/lapbuddy/bringup/rec/Protocol.kt code/apps/android/app/src/test/java/dev/lapbuddy/bringup/rec/ProtocolTest.kt code/apps/android/app/build.gradle.kts code/apps/android/gradle/libs.versions.toml
git commit -m "app: rec protocol parser, tested against the web page's cases"
```

---

### Task 3: `Transport`, `LineAssembler` and `BoardLink`

**Files:**
- Create: `code/apps/android/app/src/main/java/dev/lapbuddy/bringup/ble/BoardLink.kt`
- Modify: `code/apps/android/app/src/main/java/dev/lapbuddy/bringup/ble/BoardConnection.kt` (implement `Transport`; `incoming` emits raw `ByteArray`)
- Test: `code/apps/android/app/src/test/java/dev/lapbuddy/bringup/ble/BoardLinkTest.kt`

**Interfaces:**
- Consumes: `Protocol.cleanLine`, `Protocol.isRecReply` (Task 2).
- Produces, in `dev.lapbuddy.bringup.ble`:
  - `interface Transport { val state: StateFlow<ConnState>; val incoming: Flow<ByteArray>; val rssi: StateFlow<Int?>; suspend fun write(text: String): Boolean; fun close() }` — `BoardConnection` implements it (`write` is today's `send` without adding CR LF; returns false if not sent).
  - `class LineAssembler { fun feed(bytes: ByteArray): List<String> }` — streaming UTF-8 decode (`CharsetDecoder`), split on `\n`, `Protocol.cleanLine`, drop `""` and `"$ "`.
  - `class LinkClosed : Exception("disconnected")`, `class NoReply(command: String) : Exception("no reply to '$command'")`
  - `class BoardLink(private val transport: Transport, scope: CoroutineScope)`:
    - `val lines: SharedFlow<String>` (every line, for the session's console routing)
    - `val state: StateFlow<ConnState>`, `val rssi: StateFlow<Int?>`
    - `suspend fun command(text: String, isDone: (String) -> Boolean = Protocol::isRecReply, quietMs: Long = 5000): List<String>` — queued (one `Mutex`), writes `"$text\r\n"`, collects lines until `isDone`, throws `NoReply` after `quietMs` with no line, `LinkClosed` if the state becomes DISCONNECTED while waiting or before sending.
    - `suspend fun send(text: String)` — queued raw write, no wait.
    - `suspend fun ready()` — suspends until CONNECTED, then 500 ms settle (once per connection).

- [ ] **Step 1: Write `BoardLinkTest`** with a `FakeTransport` (`MutableStateFlow` state, `MutableSharedFlow<ByteArray>` incoming, records writes) and `runBlocking`:
  - `lines_split_across_chunks`: feed `"rec: idle, 0 sam"`, `"ples\r\nrec: e"`, `"rror, x\n"` → lines `["rec: idle, 0 samples", "rec: error, x"]`; and `"é"` split across two chunks (`0xC3`, `0xA9` + `"\n"`) → `["é"]`.
  - `echo_does_not_end_the_reply`: `command("rec info")`, fake answers `"\u001b[1;32mbt_nus:~$ \u001b[mrec info\r\n"` then `"rec: idle, 0 samples\r\n"` → returns `["$ rec info", "rec: idle, 0 samples"]`; write recorded is `"rec info\r\n"`.
  - `commands_run_one_at_a_time`: two concurrent `command` calls; the second write is not recorded until the first's reply line arrives.
  - `quiet_timeout`: no reply, `quietMs = 100` → throws `NoReply`.
  - `disconnect_fails_the_waiting_command`: state → DISCONNECTED while waiting → throws `LinkClosed`; a later `command` throws `LinkClosed` without writing.

- [ ] **Step 2: Run to see it fail**

Run: `./gradlew :app:testDebugUnitTest --tests '*BoardLinkTest'`
Expected: FAIL, unresolved `BoardLink`.

- [ ] **Step 3: Implement** `Transport` on `BoardConnection` (rename `send` → `write`, keep chunking at MTU − 3; `_incoming` becomes `MutableSharedFlow<ByteArray>(extraBufferCapacity = 512)`), then `LineAssembler` and `BoardLink`. `BoardViewModel` keeps compiling by decoding bytes with `toString(Charsets.UTF_8)` until Task 7 removes it.

- [ ] **Step 4: Run the tests**

Run: `./gradlew :app:testDebugUnitTest`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add code/apps/android/app/src/main/java/dev/lapbuddy/bringup/ble/ code/apps/android/app/src/test/java/dev/lapbuddy/bringup/ble/BoardLinkTest.kt code/apps/android/app/src/main/java/dev/lapbuddy/bringup/ui/BoardViewModel.kt
git commit -m "app: BoardLink, one command at a time with whole lines"
```

---

### Task 4: Card wording, Start all decision, console filter, live buffer

**Files:**
- Create in `code/apps/android/app/src/main/java/dev/lapbuddy/bringup/rec/`: `CardText.kt`, `StartAll.kt`, `ConsoleFilter.kt`, `LiveBuffer.kt`
- Test in `code/apps/android/app/src/test/java/dev/lapbuddy/bringup/rec/`: `CardTextTest.kt`, `StartAllTest.kt`, `ConsoleFilterTest.kt`, `LiveBufferTest.kt`

**Interfaces:**
- Consumes: `RecStatus`, `RecState`, `Battery`, `Protocol` (Task 2).
- Produces, in `dev.lapbuddy.bringup.rec`:
  - `fun clock(seconds: Double): String` ("0:00", "4:12", "1:02:03"), `fun size(bytes: Long): String` ("940 bytes", "1.5 kB", "176 kB", "1.2 MB"), `fun count(n: Int): String` ("48,210")
  - `fun statusText(s: RecStatus): String` — exact wording of `render()` in `bt-web/js/board.js`
  - `fun elapsedText(s: RecStatus, fallbackRate: Int): String?` — `"4:12 recorded (15:58 max)"` while recording, null otherwise
  - `fun batteryPercent(volts: Double): Int`, `fun batteryText(b: Battery): String` — "Battery 3.92 V (about 69%)", "Battery 3.92 V (low or no battery)", "No battery reading on this board", "Battery: ADC error -5"
  - `data class Board(val id: String, val title: String, val recording: Boolean, val busy: Boolean)`; `data class StartReply(val error: String?)`
  - `object StartAll { fun targets(boards: List<Board>): List<Board> /* connected, idle, not busy */; fun held(targets: List<Board>, replies: List<StartReply>): List<Board> /* error contains "not downloaded" */; fun question(held: List<Board>): String; fun buttonText(idle: Int, connected: Int): String }`
    - `question`: one board → `"XIAO-F89D (Alice) has a recording that was not downloaded. Record over it and start anyway?\n\nCancel starts only the other boards."`; several → `"XIAO-F89D (Alice), XIAO-7D74 have recordings that were not downloaded. Record over them and start anyway?\n\nCancel starts only the other boards."`
    - `buttonText(1, 3) == "Start the other 1"`, `buttonText(3, 3) == "Start all"`
  - `class ConsoleFilter { var pollRunning: Boolean; var liveRunning: Boolean; var batteryBusy: Boolean; fun show(line: String): Boolean }` — port of `onLine` in `board.js` minus the download rules
  - `class LiveBuffer(val windowS: Int = 10) { fun reset(rateHz: Double); fun push(first: Int, samples: FloatArray); val rateHz: Double; fun rows(): List<Pair<Int, FloatArray>> /* index, 6 values; only the last windowS × rate indices before the newest */ ; val newest: Int? }`

- [ ] **Step 1: Write the four tests.**
  - `CardTextTest`: `statusText` for idle, recording 1234 samples, stored downloaded and not, incomplete, with dropped 3 — strings copied from `render()` with these inputs (e.g. stored 8632 @ 104 Hz 83.0 s not downloaded → `"8,632 samples at 104 Hz, 83.0 s, 104 kB to download. Not downloaded yet."`); `elapsedText` recording 1190 samples 11.9 s max 99600 → `"0:12 recorded (16:36 max)"`; `batteryPercent(4.3) == 100`, `(3.0) == 0`, `(3.75) == 50`; `clock(3723.0) == "1:02:03"`.
  - `StartAllTest`: boards A recording, B idle, C idle, D idle-busy → `targets == [B, C]`; replies B "not downloaded", C null → `held == [B]`; question texts above; button texts above.
  - `ConsoleFilterTest`: hidden: `"rec live 5 AAAA 00000000"`, `"$ rec live 5"`, `"$ rec info"` when `pollRunning`, a recording status line when `pollRunning`, `"$ test battery"` and `"[PASS] battery  4.10 V"` when `batteryBusy`, `"rec: error, not recording"` when `liveRunning`; shown: `"$ test imu"`, `"[PASS] imu      lsm6ds3tr-c@6a"`, `"rec: stored, 10 samples, 104 Hz, 0.1 s, downloaded no"` when `pollRunning`, `"$ rec info"` when not polling.
  - `LiveBufferTest`: `LiveBuffer(windowS = 1)`, `reset(10.0)`, `push(0, <15 rows>)` → `rows()` indices 5..14; then `push(100, <1 row>)` → `rows()` is only index 100; `newest == 100`.

- [ ] **Step 2: Run to see them fail**

Run: `./gradlew :app:testDebugUnitTest --tests 'dev.lapbuddy.bringup.rec.*'`
Expected: FAIL, unresolved names.

- [ ] **Step 3: Implement** the four files.

- [ ] **Step 4: Run the tests**

Run: `./gradlew :app:testDebugUnitTest`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add code/apps/android/app/src/main/java/dev/lapbuddy/bringup/rec/ code/apps/android/app/src/test/java/dev/lapbuddy/bringup/rec/
git commit -m "app: card wording, Start all rules, console filter, live buffer"
```

---

### Task 5: `BoardSession`

**Files:**
- Create: `code/apps/android/app/src/main/java/dev/lapbuddy/bringup/rec/BoardSession.kt`
- Test: `code/apps/android/app/src/test/java/dev/lapbuddy/bringup/rec/BoardSessionTest.kt`

**Interfaces:**
- Consumes: `BoardLink`, `Transport`, `ConnState` (Task 3); `Protocol`, `RecStatus`, `Battery` (Task 2); `ConsoleFilter`, `LiveBuffer` (Task 4); `BoardLog` (existing, `ui/BoardLog.kt`, fed whole lines: add `fun line(text: String)` next to `received`).
- Produces:
  - `data class CardState(val conn: ConnState, val status: RecStatus?, val battery: Battery?, val busy: Boolean, val error: String?, val linkText: String?, val liveTick: Int /* bumps when LiveBuffer changes */)`
  - `sealed interface StartResult { object Started; object NeedsForce; data class Failed(val message: String) }`
  - `class BoardSession(val name: String, val address: String, private val connect: () -> Transport, private val scope: CoroutineScope, private val rate: () -> Int)`:
    - `val card: StateFlow<CardState>`, `val live: LiveBuffer`, `val rssi: StateFlow<Int?>`, `val log: StateFlow<BoardLogView>` (results, summary, checks, console, count — the fields `BoardViewModel` exposes today)
    - `val recording: Boolean` (connected and status RECORDING)
    - `fun open()` (connect; on CONNECTED: `ready()`, `refresh()`, battery now and every 30 s, `test` for the check list), `fun close()`
    - `suspend fun refresh(): RecStatus?`
    - `suspend fun sendStart(force: Boolean): String?` — board's error or null; "already recording" → refresh, null
    - `suspend fun start(force: Boolean = false): StartResult` — `NeedsForce` when the error contains "not downloaded"
    - `suspend fun stop()`, `suspend fun delete()` — throw with "Could not stop: <err>." / "Could not delete: <err>."
    - `fun setVisible(visible: Boolean)` — pauses/resumes the status poll and live loop
    - `fun runAll()`, `fun runCheck(name: String)`, `fun sendRaw(text: String)` (console)
    - `fun showError(msg: String?)`, `var busy` handled by `suspend fun <T> action(block: suspend () -> T): T?` (errors to `card.error`)
  - All state changes on `scope` (main dispatcher in the app, `runBlocking`'s in tests).

- [ ] **Step 1: Write `BoardSessionTest`** with a scripted fake transport (answers each written command with given lines):
  - `connect_reads_status_then_battery`: after CONNECTED, writes are `rec info`, `test battery`, `test` in that order; card has the status and battery.
  - `start_when_already_recording_refreshes`: `rec start 104` → `rec: error, already recording`; `rec info` → recording status → `start()` returns `Started`, card status RECORDING.
  - `start_not_downloaded_needs_force`: → `NeedsForce`; `start(force = true)` writes `rec start 104 force`.
  - `live_loop_feeds_buffer`: status recording; `rec live 0` answered with the 2-sample line from Task 1 → `live.newest == 8`; next write is `rec live 9`.
  - `background_lines_stay_out_of_console`: after the above, console holds no `rec live` or `$ rec info` lines; `sendRaw("test imu")` then `[PASS] imu …` shows both.
  - `disconnect_clears_status_and_stops_polling`: state → DISCONNECTED; card status null, conn DISCONNECTED, no further writes after 1.5 s.
  - `delete_error_is_shown`: `rec erase` → `rec: error, recording in progress` → `action { delete() }` leaves `card.error == "Could not delete: recording in progress."`.

- [ ] **Step 2: Run to see it fail**

Run: `./gradlew :app:testDebugUnitTest --tests '*BoardSessionTest'`
Expected: FAIL.

- [ ] **Step 3: Implement `BoardSession`** following `bt-web/js/board.js` (`connect`, `onDisconnect`, `refresh`, `syncPoll`, `liveLoop`, `readBattery`, `sendStart`, `start`, `stop`, `del`), with the timings from Global Constraints. `rec live` uses `isDone = { it matches "rec live \\d+ ".toRegex() || Protocol.parseError(it) != null }` and quiet 3000 ms; `test battery` uses `isDone = { Protocol.parseBattery(it) != null }`. Every incoming line goes through `ConsoleFilter.show` before `BoardLog.line`.

- [ ] **Step 4: Run the tests**

Run: `./gradlew :app:testDebugUnitTest`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add code/apps/android/app/src/main/java/dev/lapbuddy/bringup/rec/BoardSession.kt code/apps/android/app/src/test/java/dev/lapbuddy/bringup/rec/BoardSessionTest.kt code/apps/android/app/src/main/java/dev/lapbuddy/bringup/ui/BoardLog.kt
git commit -m "app: BoardSession, one board's status, live data, battery and actions"
```

---

### Task 6: `BoardHub` and labels

**Files:**
- Create: `code/apps/android/app/src/main/java/dev/lapbuddy/bringup/rec/BoardHub.kt`, `code/apps/android/app/src/main/java/dev/lapbuddy/bringup/rec/Labels.kt`
- Test: `code/apps/android/app/src/test/java/dev/lapbuddy/bringup/rec/BoardHubTest.kt`

**Interfaces:**
- Consumes: `BoardSession`, `StartResult` (Task 5); `StartAll` (Task 4); `LapbuddyBle.connect` (existing).
- Produces:
  - `interface Labels { fun get(name: String): String; fun set(name: String, label: String) }`; `class PrefsLabels(context: Context) : Labels` (SharedPreferences `"labels"`, key `board-label:<name>`, blank removes).
  - `class BoardHub(private val newSession: (name: String, address: String) -> BoardSession, val labels: Labels, private val scope: CoroutineScope)`:
    - `val sessions: StateFlow<List<BoardSession>>` (connect order), `val rate: StateFlow<Int>` (104), `fun setRate(hz: Int)` (ignored while any session records)
    - `fun add(name: String, address: String): BoardSession` — reuses an existing session for the same address (reopens it if disconnected)
    - `fun remove(session: BoardSession)`
    - `fun title(s: BoardSession): String` — `"XIAO-F89D (Alice)"` or the name
    - `suspend fun startAll(askHeld: suspend (question: String) -> Boolean)` — `StartAll.targets` → `sendStart(false)` on all in parallel (`awaitAll`) → if any held, `askHeld(StartAll.question(held))`; yes → `sendStart(true)` on held in parallel; no → held cards get "Not started: its last recording was not downloaded."; other errors → "Could not start: <err>." on their card
    - `suspend fun stopAll()` — `stop()` on every recording session in parallel
    - `val groupBusy: StateFlow<Boolean>`; `fun setVisible(visible: Boolean)` forwards to every session
  - App-scoped: a single `BoardHub` created in a custom `Application` subclass `LapbuddyApp` (register in the manifest), using `MainScope()`.

- [ ] **Step 1: Write `BoardHubTest`** with sessions over scripted fake transports and an in-memory `Labels`:
  - `add_same_address_twice_reuses_the_session`
  - `start_all_asks_once_and_forces_held_boards`: B answers "not downloaded", C starts; `askHeld` called once with the single-board question for B; returns true → B's next write is `rec start 104 force`.
  - `start_all_declined_starts_only_the_others`: `askHeld` false → B's card error is "Not started: its last recording was not downloaded.", no force write.
  - `rate_is_locked_while_recording`: a recording session → `setRate(52)` leaves 104.
  - `title_uses_label`.

- [ ] **Step 2: Run to see it fail**

Run: `./gradlew :app:testDebugUnitTest --tests '*BoardHubTest'`
Expected: FAIL.

- [ ] **Step 3: Implement** `Labels`, `PrefsLabels`, `BoardHub`, `LapbuddyApp`.

- [ ] **Step 4: Run the tests**

Run: `./gradlew :app:testDebugUnitTest`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add code/apps/android/app/src/main/java/dev/lapbuddy/bringup/rec/BoardHub.kt code/apps/android/app/src/main/java/dev/lapbuddy/bringup/rec/Labels.kt code/apps/android/app/src/main/java/dev/lapbuddy/bringup/LapbuddyApp.kt code/apps/android/app/src/main/AndroidManifest.xml code/apps/android/app/src/test/java/dev/lapbuddy/bringup/rec/BoardHubTest.kt
git commit -m "app: BoardHub, several boards with Start all and labels"
```

---

### Task 7: Compose UI — Boards, Console, Swims

**Files:**
- Create in `code/apps/android/app/src/main/java/dev/lapbuddy/bringup/ui/`: `AppScreen.kt` (bottom `NavigationBar`: Boards, Console, Swims), `BoardsScreen.kt` (cards, rate, Start all / Stop all, Add board → `ScanRoute`), `BoardCard.kt`, `LiveChart.kt` (Canvas), `ConsoleScreen.kt` (board picker + today's Results/Console, from `BoardScreen.kt`), `SwimsScreen.kt`
- Modify: `MainActivity.kt` (shows `AppScreen`; forwards `onStart`/`onStop` to `hub.setVisible`), `ScanScreen.kt` (title "Add a board", a back action)
- Delete: `ui/BoardScreen.kt`, `ui/BoardViewModel.kt` (replaced by `ConsoleScreen` + `BoardSession`)

**Interfaces:**
- Consumes: `BoardHub` (Task 6), `BoardSession`, `CardState`, `StartResult` (Task 5), `statusText`, `elapsedText`, `batteryText`, `batteryPercent`, `StartAll.buttonText` (Task 4), `LiveBuffer` (Task 4), `ScanRoute` (existing).
- Produces: the app. Copy fixed by the spec:
  - Start over a recording not downloaded: title none, text `"The recording on <title> has not been downloaded. Record over it?"`, buttons "Record over" / "Cancel".
  - Delete: `"Delete the recording on <title>?"`; when not downloaded, add `" It has not been downloaded."` and the confirm button reads "Delete anyway", else "Delete".
  - Swims tab: `"Swim reports will appear here in the next version."`
  - Disconnected card: faded, "Disconnected. Turn the board on and tap Reconnect.", buttons Reconnect / Remove.
  - Boards tab empty: "No board connected. Tap Add board, then pick a board named XIAO- or SWIM-."
  - Start all / Stop all and the rate row are shown with two or more connected boards (the rate row also with one).

- [ ] **Step 1: Build the screens.** Card layout per the spec's sketch: name, label `OutlinedTextField` (saves through `hub.labels.set` on change), battery text, signal bars (`signalBars`) and dBm, status line, elapsed line in red while recording, buttons Start / Stop / Delete (enabled rules as `render()` in `board.js`: Delete only when connected, not busy, not recording, status not IDLE), error text, and while recording two `LiveChart`s (accel offset 0, unit m/s², min span 4; gyro offset 3, rad/s, min span 1; x/y/z in three fixed colours with a small legend; 120 dp tall). `LiveChart` redraws on `card.liveTick`.

- [ ] **Step 2: Build and run the unit tests**

Run: `./gradlew :app:assembleDebug :app:testDebugUnitTest`
Expected: BUILD SUCCESSFUL, all tests pass, no new warnings.

- [ ] **Step 3: Look at it.** Install on an emulator (`emulator -avd <any>`; `adb install -r app/build/outputs/apk/debug/app-debug.apk`), take screenshots of the empty Boards tab, Add board (Bluetooth blocker on the emulator is expected), Console with no board, and Swims. Fix layout problems seen.

- [ ] **Step 4: Commit**

```bash
git add code/apps/android/app/src/main/
git commit -m "app: Boards, Console and Swims tabs for several boards"
```

- [ ] **Step 5: Phone test (Ryan, with both XIAO boards)** — the spec's checklist: connect two; Start all at 104 Hz; live charts on both; Stop all; `rec info` matches the web page; Delete one; Start over a not-downloaded recording asks first; walk one out of range (only its card goes offline; Reconnect works).
