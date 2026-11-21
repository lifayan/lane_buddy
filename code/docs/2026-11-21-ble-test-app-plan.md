# BLE test app and BLE console Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make the bring-up firmware's `test` shell reachable over BLE (Nordic UART Service), and build an Android app that finds lapbuddy boards, connects, runs checks and shows the results as a table.

**Architecture:** Firmware: the check runner writes report lines to a caller-supplied sink, so the same report goes to the UART shell, the BLE shell or `printk` at boot. NCS's `SHELL_BT_NUS` adds the BLE shell, and the board advertises connectably and re-advertises after disconnect. App: a pure-Kotlin `ShellParser` (JVM-tested) turns NUS text into events, a small BLE wrapper does scan / connect / NUS I/O, and two Compose screens show the scan list and the board.

**Tech Stack:** nRF Connect SDK v3.4.2 (Zephyr), Kotlin, Jetpack Compose, Android BLE APIs, Gradle (Android Gradle Plugin), JUnit 4, Python `bleak` on the Mac for firmware BLE tests.

**Spec:** `code/docs/2026-11-21-ble-test-app-design.md` (approved 2026-11-21). The bring-up design `code/docs/2026-11-20-bringup-firmware-design.md` still governs the firmware.

## Global Constraints

- Firmware: boot report and serial `test` output unchanged (same lines, order, format `[TAG] name<pad 8> detail`).
- Firmware: no `#ifdef` on board names; build with `code/scripts/build.sh` (zero warnings), flash with `code/scripts/flash.sh` only.
- BLE: no pairing. `CONFIG_BT_MAX_CONN=1`. Connectable advertising `BT_LE_ADV_CONN_FAST_2`, name in advertising data, NUS UUID in scan response.
- NUS UUIDs: service `6E400001-B5A3-F393-E0A9-E50E24DCCA9E`, RX (phone writes) `6E400002-…`, TX (board notifies) `6E400003-…`.
- App: Kotlin + Compose, `minSdk 31`, `compileSdk 36`, `targetSdk 36`, package `dev.lapbuddy.bringup`, app name `lapbuddy test`, project root `code/apps/android/`.
- App: only devices named `XIAO-*` or `SWIM-*` are listed.
- App: no third-party BLE library. Permissions `BLUETOOTH_SCAN` (with `neverForLocation`) and `BLUETOOTH_CONNECT` only.
- Build the app with the Android Studio JDK: `JAVA_HOME="/Applications/Android Studio.app/Contents/jbr/Contents/Home"`, SDK `~/Library/Android/sdk`.
- Work on a branch `ble-test-app`; one commit per task, `git add` named paths only.

## Review Focus

1. **Phone walks out of range mid-run:** the app shows "Disconnected", keeps the results on screen; the board appears in the scan list again within 2 s. Task 2 step 6 (board side) and Task 5 step 5 (app side).
2. **Serial and BLE `test all` at the same time:** the two reports never interleave line by line. Task 1 step 4.
3. **Bluetooth off or permission denied on the phone:** the app says so and offers to retry; no crash. Task 4 step 4.
4. **Shell echo and prompt in the stream:** the echoed `test all` and prompt lines are not shown as results. Task 3 test `echo_and_prompt_are_text`.
5. **Board resets while connected:** the app drops to "Disconnected" and the board can be reconnected from the scan list. Task 5 step 5.

---

### Task 1: Report sink and run lock in the firmware

**Files:**
- Modify: `code/firmware/bringup/src/checks.h`, `src/checks.c`, `src/main.c`, `src/shell.c`

**Interfaces:**
- Produces:
  - `typedef void (*report_out_t)(void *ctx, const char *line);`
  - `void report_out_printk(void *ctx, const char *line);` (ctx unused)
  - `enum check_result checks_run_one(const struct check_def *c, bool at_boot, struct report_tally *t, report_out_t out, void *ctx);`
  - `void checks_run_all(bool at_boot, report_out_t out, void *ctx);`
  - Both take a static `K_MUTEX` for the whole call (`checks_run_all` holds it across all checks; `checks_run_one` called from it must not re-lock: use a recursive Zephyr mutex, which `k_mutex` is).
  - `shell.c` passes a sink that calls `shell_print(sh, "%s", line)` with `ctx = (void *)sh`.

- [ ] **Step 1: Change the API and callers** as above. `main.c` passes `report_out_printk, NULL`.
- [ ] **Step 2: Build.** `code/scripts/build.sh`. Expected: host tests pass, build clean.
- [ ] **Step 3: Flash and compare serial output.** `code/scripts/flash.sh`, capture boot and `test all` over serial. Expected: identical text to before (`2 passed, 0 failed, 8 skipped`, same detail strings).
- [ ] **Step 4: Lock check.** On the serial console send `test all` twice back to back without waiting (one write `test all\r\ntest all\r\n`). Expected: two complete reports, each header followed by its 10 lines and summary, never mixed. (The BLE-vs-serial version of this runs in Task 2 step 6.)
- [ ] **Step 5: Commit** `bringup: report sink per caller and a lock around check runs`.

### Task 2: BLE shell (NUS) and connectable advertising

**Files:**
- Modify: `code/firmware/bringup/prj.conf`, `src/checks/ble.c`
- Create: `code/scripts/ble_shell.py` (Mac-side BLE test client, kept in the repo)

**Interfaces:**
- Consumes: `checks_run_all(..., out, ctx)` from Task 1.
- Produces: board advertises `<prefix>-XXXX`, connectable, NUS in scan response; the NUS shell accepts `test`, `test all`, `test <name>`.
- `ble_shell.py NAME CMD [CMD...]`: scans for `NAME`, connects, writes each command + `\r\n` to NUS RX, prints every TX notification as text, waits until a summary line or 5 s of silence per command, disconnects. Uses `bleak`, run in a venv in the session scratchpad.

- [ ] **Step 1: Config.** `prj.conf`: `CONFIG_BT_PERIPHERAL=y`, `CONFIG_BT_MAX_CONN=1`, `CONFIG_SHELL_BT_NUS=y`, `CONFIG_SHELL_STACK_SIZE=4096`. Remove `CONFIG_BT_BROADCASTER` only if the build complains.
- [ ] **Step 2: `ble.c`.** Connectable advertising per Global Constraints; `BT_CONN_CB_DEFINE` with `connected` → `shell_bt_nus_enable(conn)` and remember the connection, `disconnected` → `shell_bt_nus_disable()`, `recycled` → restart advertising with the same data. Call `shell_bt_nus_init()` once after `bt_enable`. `test ble` while connected → PASS `connected, advertising paused`.
- [ ] **Step 3: Build and flash.** Expected: clean build; serial boot report unchanged (Task 1 step 3 text).
- [ ] **Step 4: Write `ble_shell.py` and run** `ble_shell.py XIAO-7D74 "test all"` (or the attached board's name). Expected: the same 10 result lines and `2 passed, 0 failed, 8 skipped` as the serial console, except `ble` reads `connected, advertising paused`.
- [ ] **Step 5: Re-advertise.** Run `ble_shell.py` twice in a row. Expected: second run finds and connects to the board within 5 s.
- [ ] **Step 6: Review Focus 1 and 2.** (a) While `ble_shell.py` sends `test all`, send `test all` on serial at the same time: each console gets a whole report, never mixed lines. (b) Connect, then kill the script without disconnecting: board advertises again (a new scan sees it) within 2 s of the link timing out.
- [ ] **Step 7: Commit** `bringup: BLE shell over Nordic UART Service, connectable advertising` with `code/scripts/ble_shell.py`.

### Task 3: Android project and `ShellParser` with JVM tests

**Files:**
- Create: `code/apps/android/` Gradle project: `settings.gradle.kts`, `build.gradle.kts`, `gradle/libs.versions.toml`, Gradle wrapper, `app/build.gradle.kts`, `app/src/main/AndroidManifest.xml`, `app/src/main/java/dev/lapbuddy/bringup/MainActivity.kt` (empty Compose screen "lapbuddy test")
- Create: `app/src/main/java/dev/lapbuddy/bringup/shell/ShellParser.kt`
- Test: `app/src/test/java/dev/lapbuddy/bringup/shell/ShellParserTest.kt`
- Modify: `.gitignore` (add `code/apps/android/.gradle/`, `code/apps/android/build/`, `code/apps/android/app/build/`, `code/apps/android/local.properties`, `code/apps/android/.idea/`)

**Interfaces:**
- Produces:
  ```kotlin
  enum class Tag { PASS, FAIL, SKIP, WAIT }
  data class CheckResult(val tag: Tag, val name: String, val detail: String)
  data class Summary(val passed: Int, val failed: Int, val skipped: Int, val waiting: Int)
  sealed interface ShellEvent {
      data class Result(val result: CheckResult) : ShellEvent
      data class SummaryLine(val summary: Summary) : ShellEvent
      data class CheckList(val names: List<String>) : ShellEvent
      data class Text(val line: String) : ShellEvent   // anything else, after cleaning
  }
  class ShellParser { fun feed(chunk: String): List<ShellEvent> }  // keeps a partial-line buffer
  ```
  Cleaning: strip ANSI escapes (`\u001B\[[0-9;]*[A-Za-z]`), `\r`, and a leading prompt matching `^[\w.-]+:~\$ ?`. Blank lines produce nothing.

- [ ] **Step 1: Scaffold.** Pick the newest stable Android Gradle Plugin, Kotlin and Compose BOM from Google Maven / Maven Central at the time, record them in `libs.versions.toml`. Create the wrapper with `brew install gradle` then `gradle wrapper` in `code/apps/android`. Expected: `./gradlew :app:assembleDebug` succeeds with the Studio JDK.
- [ ] **Step 2: Write the failing tests** in `ShellParserTest.kt`:

```kotlin
@Test fun result_line() = assertEquals(
    listOf(ShellEvent.Result(CheckResult(Tag.PASS, "imu", "lsm6ds3tr-c@6a |a| 9.81 m/s2, INT1 ok"))),
    ShellParser().feed("[PASS] imu      lsm6ds3tr-c@6a |a| 9.81 m/s2, INT1 ok\r\n"))
@Test fun summary_with_skipped() = assertEquals(
    listOf(ShellEvent.SummaryLine(Summary(2, 0, 8, 0))), ShellParser().feed("2 passed, 0 failed, 8 skipped\n"))
@Test fun summary_with_waiting_only() = assertEquals(
    listOf(ShellEvent.SummaryLine(Summary(7, 0, 0, 3))), ShellParser().feed("7 passed, 0 failed, 3 waiting\n"))
@Test fun check_list() = assertEquals(
    listOf(ShellEvent.CheckList(listOf("pmic", "vio", "imu", "ble"))), ShellParser().feed("checks: pmic vio imu ble\n"))
@Test fun line_split_across_chunks() {
    val p = ShellParser()
    assertEquals(emptyList<ShellEvent>(), p.feed("[FAIL] fla"))
    assertEquals(listOf(ShellEvent.Result(CheckResult(Tag.FAIL, "flash", "no reply"))), p.feed("sh    no reply\n"))
}
@Test fun ansi_and_prompt_stripped() = assertEquals(
    listOf(ShellEvent.Result(CheckResult(Tag.SKIP, "pmic", "not on this board"))),
    ShellParser().feed("\u001B[1;32muart:~$ \u001B[m[SKIP] pmic     not on this board\n"))
@Test fun echo_and_prompt_are_text() = assertEquals(
    listOf(ShellEvent.Text("test all")), ShellParser().feed("bt_nus:~$ test all\r\n\u001B[1;32mbt_nus:~$ \u001B[m\n"))
@Test fun unknown_tag_is_text() = assertEquals(
    listOf(ShellEvent.Text("[INFO] x y")), ShellParser().feed("[INFO] x y\n"))
@Test fun header_is_text() = assertEquals(
    listOf(ShellEvent.Text("=== lapbuddy bring-up 0.1  xiao_nrf54l15/nrf54l15/cpuapp ===")),
    ShellParser().feed("=== lapbuddy bring-up 0.1  xiao_nrf54l15/nrf54l15/cpuapp ===\n"))
```

- [ ] **Step 3: Run** `./gradlew :app:testDebugUnitTest`. Expected: compile failure (no `ShellParser`).
- [ ] **Step 4: Implement `ShellParser`.** Regexes from the spec's Parsing section.
- [ ] **Step 5: Run tests.** Expected: all pass.
- [ ] **Step 6: Commit** `app: Android project and shell output parser`.

### Task 4: BLE layer and scan screen

**Files:**
- Create: `app/src/main/java/dev/lapbuddy/bringup/ble/LapbuddyBle.kt`, `ble/BoardConnection.kt`, `ui/ScanScreen.kt`
- Modify: `AndroidManifest.xml`, `MainActivity.kt`

**Interfaces:**
- Produces:
  ```kotlin
  data class FoundBoard(val name: String, val address: String, val rssi: Int, val lastSeenMs: Long)
  class LapbuddyBle(context: Context) {
      fun scan(): Flow<List<FoundBoard>>          // XIAO-/SWIM- only, sorted by rssi desc, drops boards unseen for 5 s
      fun connect(address: String): BoardConnection
  }
  enum class ConnState { CONNECTING, CONNECTED, DISCONNECTED }
  class BoardConnection {
      val state: StateFlow<ConnState>
      val incoming: Flow<String>                  // decoded TX notifications, UTF-8
      val rssi: StateFlow<Int?>                   // readRemoteRssi every 1 s while connected
      suspend fun send(command: String)           // appends "\r\n", splits writes to (mtu - 3) bytes
      fun close()
  }
  ```
  On connect: request MTU 247, discover services, enable TX notifications (CCCD), then `CONNECTED`.

- [ ] **Step 1: Manifest** permissions per Global Constraints plus `<uses-feature android:name="android.hardware.bluetooth_le" android:required="true"/>`.
- [ ] **Step 2: Implement** `LapbuddyBle` / `BoardConnection` and `ScanScreen` (list per the spec's sketch, bars from RSSI, "Only boards named XIAO-* or SWIM-* are shown.").
- [ ] **Step 3: Build and install** `./gradlew :app:installDebug` on Ryan's phone (USB debugging on). Expected: both XIAO boards listed with changing RSSI.
- [ ] **Step 4: Review Focus 3.** Turn Bluetooth off, open the app: message "Bluetooth is off" with a button to turn it on; deny the permission: message with a "Grant" button. No crash in either case.
- [ ] **Step 5: Commit** `app: BLE scanning and scan screen`.

### Task 5: Board screen, results table and console

**Files:**
- Create: `app/src/main/java/dev/lapbuddy/bringup/ui/BoardScreen.kt`, `ui/BoardViewModel.kt`
- Modify: `MainActivity.kt` (navigate scan → board → back)

**Interfaces:**
- Consumes: `ShellParser`/`ShellEvent` (Task 3), `BoardConnection` (Task 4).
- Produces: `BoardViewModel(conn: BoardConnection)` with `results: StateFlow<List<CheckResult>>`, `summary: StateFlow<Summary?>`, `checks: StateFlow<List<String>>`, `console: StateFlow<List<String>>` (last 500 lines), `fun runAll()`, `fun run(name: String)`, `fun sendRaw(text: String)`. On `CONNECTED` it sends `test` once to fill `checks`. `runAll()` clears results then sends `test all`; a `Result` with an existing name replaces that row.

- [ ] **Step 1: Implement** the ViewModel and screen per the spec sketch (header with name / RSSI / state / Disconnect; `Run all` + one chip per check; Results and Console tabs; console text box with Send).
- [ ] **Step 2: Install and run all** on the phone against `XIAO-7D74`. Expected: chips `pmic vio lfxo battery imu flash ble display motor button`; Run all shows 10 rows and `2 passed, 0 failed, 8 skipped`; `ble` row reads `connected, advertising paused`.
- [ ] **Step 3: Single check and console.** Tap `imu`: only the imu row updates. Console tab: type `test nosuch`, Send: `unknown check 'nosuch'` and the list appear.
- [ ] **Step 4: Disconnect and reconnect** with the button: scan list shows the board again; reconnect works.
- [ ] **Step 5: Review Focus 1 and 5.** (a) Walk away until the link drops: "Disconnected" shown, results still on screen. (b) Press the XIAO reset button while connected: "Disconnected", then the board is back in the scan list and reconnects.
- [ ] **Step 6: Commit** `app: board screen with results table and console`.
