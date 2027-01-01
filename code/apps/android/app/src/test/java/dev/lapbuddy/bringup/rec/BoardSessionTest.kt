package dev.lapbuddy.bringup.rec

import dev.lapbuddy.bringup.ble.ConnState
import dev.lapbuddy.bringup.ble.FakeTransport
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.async
import kotlinx.coroutines.Job
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class BoardSessionTest {
    private val idle = "rec: idle, 0 samples"
    private val recording = "rec: recording, 10 samples, 0.1 s, link 2M, MTU 247, 15 ms"
    private val stored = "rec: stored, 8632 samples, 104 Hz, 83.0 s, downloaded no"

    /** A fake board: [replies] maps a command to its answer lines; unknown commands get none.
     *  The battery check answers unless a test says otherwise. */
    private fun board(replies: MutableMap<String, List<String>>) = FakeTransport(connected = false).apply {
        replies.putIfAbsent("test battery", listOf("[PASS] battery  3.90 V"))
        replies.putIfAbsent("label", listOf("label: none"))
        replies.putIfAbsent("version", listOf("version 0.0.1"))
        replies.putIfAbsent("swim pool", listOf("swim pool unset"))
        replies.putIfAbsent("swim rest", listOf("swim rest 15 s"))
        replies.putIfAbsent("clock set 1767000000", listOf("clock 1767000000"))
        replies.putIfAbsent("report list", listOf("report end 0 reports, 256 free"))
        replies.putIfAbsent("temp", listOf("temp imu 24.1 C, chip 25.0 C"))
        replies.putIfAbsent("rec list", listOf("rec: wrong parameter count")) // older firmware, unless a test says otherwise
        // firmware before `report temps`, unless a test says otherwise
        for (n in 7..8) replies.putIfAbsent("report temps $n", listOf("report: command not found"))
        answer = { replies[it] ?: emptyList() }
    }

    private fun withSession(
        t: FakeTransport,
        pollMs: Long = 60_000,
        replyMs: Long = 5_000,
        labels: Labels = MemoryLabels(),
        tempMs: Long = 60_000,
        retryMs: Long = 60_000,
        block: suspend CoroutineScope.(BoardSession) -> Unit,
    ) = runBlocking {
        val scope = CoroutineScope(coroutineContext + Job())
        val s = BoardSession(
            "XIAO-F89D", "AA:BB", { t }, scope, { 104 }, pollMs = pollMs, batteryMs = 60_000, replyMs = replyMs,
            tempMs = tempMs, reportRetryMs = retryMs, now = { 1_767_000_000_000 },
        )
        s.labels = labels
        try {
            s.open()
            t.state.value = ConnState.CONNECTED
            delay(700) // the 500 ms settle, then the connect sequence
            block(s)
        } finally {
            s.close()
            scope.cancel()
        }
    }

    private fun FakeTransport.sent() = writes.map { it.removeSuffix("\r\n") }

    @Test
    fun connect_reads_status_then_battery() {
        val t = board(mutableMapOf("rec info" to listOf(idle), "test battery" to listOf("[PASS] battery  4.10 V"), "test" to listOf("checks: imu ble")))
        withSession(t) { s ->
            assertEquals(connectCommands, t.sent().filter { it != "temp" }) // the temperature poll runs alongside
            assertEquals(RecState.IDLE, s.card.value.status!!.state)
            assertEquals(4.1, s.card.value.battery!!.volts!!, 1e-9)
            assertEquals(ConnState.CONNECTED, s.card.value.conn)
            assertEquals(listOf("imu", "ble"), s.log.value.checks)
        }
    }

    @Test
    fun start_when_already_recording_refreshes() {
        val replies = mutableMapOf("rec info" to listOf(idle), "rec start 104" to listOf("rec: error, already recording"))
        val t = board(replies)
        withSession(t) { s ->
            replies["rec info"] = listOf(recording)
            replies["rec live 0"] = listOf("rec: error, not recording")
            assertEquals(StartResult.Started, s.start())
            assertEquals(RecState.RECORDING, s.card.value.status!!.state)
            assertTrue(s.recording)
            assertNull(s.card.value.error)
        }
    }

    @Test
    fun start_not_downloaded_needs_force() {
        val replies = mutableMapOf(
            "rec info" to listOf(stored),
            "rec start 104" to listOf("rec: error, recording not downloaded (rec start force)"),
        )
        val t = board(replies)
        withSession(t) { s ->
            assertEquals(StartResult.NeedsForce(null), s.start())
            replies["rec start 104 force"] = listOf(recording)
            replies["rec info"] = listOf(recording)
            replies["rec live 0"] = listOf("rec: error, not recording")
            assertEquals(StartResult.Started, s.start(force = true))
            assertTrue("rec start 104 force" in t.sent())
        }
    }

    @Test
    fun start_failure_is_reported() {
        val t = board(mutableMapOf("rec info" to listOf(idle), "rec start 104" to listOf("rec: error, flash not ready")))
        withSession(t) { s ->
            assertEquals(StartResult.Failed("Could not start: flash not ready."), s.start())
        }
    }

    @Test
    fun live_loop_feeds_buffer() {
        val replies = mutableMapOf(
            "rec info" to listOf(recording),
            "rec live 0" to listOf("rec live 7 1QMAAP9/IwYAgAAAOvxkAAAA6AMY/AEA bc93aed5"),
            "rec live 9" to listOf("rec live 9  00000000"),
        )
        val t = board(replies)
        withSession(t) { s ->
            delay(300)
            assertEquals(8, s.live.newest)
            val lives = t.sent().filter { it.startsWith("rec live") }
            assertEquals(listOf("rec live 0", "rec live 9"), lives.take(2))
            assertTrue(s.card.value.liveTick > 0)
        }
    }

    @Test
    fun background_lines_stay_out_of_console() {
        val replies = mutableMapOf(
            "rec info" to listOf(recording),
            "rec live 0" to listOf("rec live 7 1QMAAP9/IwYAgAAAOvxkAAAA6AMY/AEA bc93aed5"),
            "rec live 9" to listOf("rec live 9  00000000"),
            "test imu" to listOf("[PASS] imu      lsm6ds3tr-c@6a"),
        )
        val t = board(replies)
        withSession(t, pollMs = 100) { s ->
            delay(400)
            s.sendRaw("test imu")
            delay(200)
            val console = s.log.value.console
            // the status read at connect is shown (as on the web page); the 1 s poll replies are not
            assertFalse(console.toString(), console.any { it.startsWith("rec live") || it == "$ rec info" })
            assertEquals(console.toString(), 1, console.count { it == recording })
            assertTrue(console.toString(), console.any { it.contains("[PASS] imu") })
        }
    }

    @Test
    fun disconnect_clears_status_and_stops_polling() {
        val t = board(mutableMapOf("rec info" to listOf(recording), "rec live 0" to listOf("rec: error, not recording")))
        withSession(t, pollMs = 200) { s ->
            t.state.value = ConnState.DISCONNECTED
            delay(50)
            val before = t.writes.size
            assertNull(s.card.value.status)
            assertEquals(ConnState.DISCONNECTED, s.card.value.conn)
            assertFalse(s.recording)
            delay(600)
            assertEquals(before, t.writes.size)
        }
    }

    @Test
    fun delete_error_is_shown() {
        val t = board(mutableMapOf("rec info" to listOf(stored), "rec erase" to listOf("rec: error, recording in progress")))
        withSession(t) { s ->
            s.action { s.delete() }
            assertEquals("Could not delete: recording in progress.", s.card.value.error)
            assertFalse(s.card.value.busy)
        }
    }

    @Test
    fun delete_refreshes_the_status() {
        val replies = mutableMapOf("rec info" to listOf(stored), "rec erase" to listOf(idle))
        val t = board(replies)
        withSession(t) { s ->
            replies["rec info"] = listOf(idle)
            s.action { s.delete() }
            assertEquals(RecState.IDLE, s.card.value.status!!.state)
            assertNull(s.card.value.error)
        }
    }

    @Test
    fun slow_first_status_still_reads_battery_and_checks() {
        val t = board(mutableMapOf("test" to listOf("checks: imu ble")))
        withSession(t, replyMs = 200) { s ->
            delay(400)
            assertEquals(connectCommands - "rec list", t.sent().filter { it != "temp" }) // the temperature poll runs alongside
            assertEquals("no reply to 'rec info'", s.card.value.error)
            assertEquals(3.9, s.card.value.battery!!.volts!!, 1e-9)
        }
    }

    private fun phoneLabels(label: String) = MemoryLabels().apply { set("XIAO-F89D", label) }

    @Test
    fun the_boards_label_wins_over_the_phones() {
        val t = board(mutableMapOf("rec info" to listOf(idle), "label" to listOf("label: head")))
        val phone = phoneLabels("Alice")
        withSession(t, labels = phone) { s ->
            assertEquals("head", s.label)
            assertEquals("", phone.get("XIAO-F89D"))
            assertFalse(t.sent().any { it.startsWith("label set") })
        }
    }

    @Test
    fun a_phone_label_moves_to_an_unlabelled_board_once() {
        val t = board(mutableMapOf("rec info" to listOf(idle), "label set \"Alice\"" to listOf("label: Alice")))
        val phone = phoneLabels("Alice")
        withSession(t, labels = phone) { s ->
            assertEquals(1, t.sent().count { it == "label set \"Alice\"" })
            assertEquals("Alice", s.label)
            assertEquals("", phone.get("XIAO-F89D"))
        }
    }

    @Test
    fun a_refused_move_keeps_the_phone_label() {
        val t = board(mutableMapOf("rec info" to listOf(idle), "label set \"Alice\"" to listOf("label: error, settings write failed")))
        val phone = phoneLabels("Alice")
        withSession(t, labels = phone) { s ->
            assertEquals("Alice", s.label)
            assertEquals("Alice", phone.get("XIAO-F89D"))
            assertEquals("Could not set the label: settings write failed.", s.card.value.error)
        }
    }

    @Test
    fun setting_and_clearing_go_to_the_board() {
        val replies = mutableMapOf(
            "rec info" to listOf(idle),
            "label set \"head\"" to listOf("label: head"),
            "label clear" to listOf("label: none"),
        )
        val t = board(replies)
        val phone = MemoryLabels()
        withSession(t, labels = phone) { s ->
            s.setLabel(" head ")
            assertEquals("head", s.label)
            s.setLabel("")
            assertEquals("", s.label)
            assertEquals("", phone.get("XIAO-F89D"))
            s.setLabel("a".repeat(41))
            assertEquals("Could not set the label: too long.", s.card.value.error)
            assertEquals("label clear", t.sent().last())
        }
    }

    @Test
    fun firmware_without_labels_keeps_them_on_the_phone() {
        val notFound = listOf("label: command not found")
        val t = board(mutableMapOf("rec info" to listOf(idle), "label" to notFound, "label set \"head\"" to notFound))
        val phone = phoneLabels("Alice")
        withSession(t, labels = phone) { s ->
            assertEquals("Alice", s.label)
            s.setLabel("head")
            assertEquals("head", s.label)
            assertEquals("head", phone.get("XIAO-F89D"))
            assertNull(s.card.value.error)
        }
    }

    @Test
    fun connect_reads_the_firmware_version() {
        val t = board(mutableMapOf("rec info" to listOf(idle)))
        withSession(t) { s ->
            assertEquals("Firmware 0.0.1", s.card.value.firmware)
            s.close()
            assertNull(s.card.value.firmware) // the next connect may find other firmware
        }
    }

    @Test
    fun firmware_without_a_version_command_is_older_than_0_0_1() {
        val t = board(mutableMapOf("rec info" to listOf(idle), "version" to listOf("version: command not found")))
        withSession(t) { s ->
            assertEquals("Firmware older than 0.0.1", s.card.value.firmware)
            assertNull(s.card.value.error)
        }
    }

    @Test
    fun an_unanswered_version_shows_nothing() {
        val t = board(mutableMapOf("rec info" to listOf(idle), "version" to emptyList()))
        withSession(t) { s ->
            delay(3_300) // past the wait for the reply
            assertTrue("test battery" in t.sent()) // the connect sequence went on
            assertNull(s.card.value.firmware)
            assertNull(s.card.value.error)
        }
    }

    private val length1 = "swim len 1: set 1, 180.7 s, 65.7 s, 74 strokes, full, stops 0, stroke freestyle, 50 m"
    private val report = listOf("swim position wrist", "swim pool 50 m", length1, "swim end 1 lengths, 1 full, 50 m, dropped 0")

    @Test
    fun connect_reads_the_pool_length() {
        val t = board(mutableMapOf("rec info" to listOf(idle), "swim pool" to listOf("swim pool 25 m")))
        withSession(t) { s -> assertEquals(25.0, s.swim.value.pool!!, 0.0) }
    }

    @Test
    fun a_report_is_read_and_kept_when_the_next_one_fails() {
        val replies = mutableMapOf("rec info" to listOf(idle), "swim report" to report)
        val t = board(replies)
        withSession(t) { s ->
            s.readSwimReport()!!.join()
            val first = s.swim.value
            assertEquals(1, first.report!!.lengths.size)
            assertEquals(50.0, first.pool!!, 0.0)
            assertFalse(first.busy)
            assertEquals("", first.note)
            replies["swim report"] = listOf("swim position wrist", "swim: error, analysis restarted, run swim report again")
            s.readSwimReport()!!.join()
            val after = s.swim.value
            assertEquals("No new report: analysis restarted, run swim report again.", after.error)
            assertEquals("The table shows the previous report.", after.note)
            assertEquals(first.report, after.report)
            assertEquals(first.readAt, after.readAt)
        }
    }

    @Test
    fun a_recompute_is_waited_for_and_noted() {
        val t = board(mutableMapOf("rec info" to listOf(idle), "swim report" to listOf("swim: recomputing 374000 samples")))
        withSession(t) { s ->
            val job = s.readSwimReport()!!
            delay(100)
            assertTrue(s.swim.value.busy)
            assertEquals("The board is working through 374,000 recorded samples. This can take a while.", s.swim.value.note)
            assertNull(s.readSwimReport()) // one at a time
            t.board(report.joinToString("") { "$it\r\n" })
            job.join()
            assertEquals(1, s.swim.value.report!!.lengths.size)
            assertEquals("", s.swim.value.note)
        }
    }

    @Test
    fun disconnecting_ends_a_report_in_progress() {
        val t = board(mutableMapOf("rec info" to listOf(idle), "swim report" to listOf("swim: recomputing 374000 samples")))
        withSession(t) { s ->
            val job = s.readSwimReport()!!
            delay(100)
            s.close()
            job.join()
            assertFalse(s.swim.value.busy)
            assertNull(s.swim.value.report)
            assertEquals("", s.swim.value.note)
        }
    }

    @Test
    fun a_lost_link_ends_a_report_with_an_error() {
        val t = board(mutableMapOf("rec info" to listOf(idle), "swim report" to listOf("swim: recomputing 374000 samples")))
        withSession(t) { s ->
            val job = s.readSwimReport()!!
            delay(100)
            t.state.value = ConnState.DISCONNECTED
            job.join()
            assertFalse(s.swim.value.busy)
            assertEquals("No new report: disconnected.", s.swim.value.error)
            assertEquals("", s.swim.value.note)
        }
    }

    @Test
    fun a_refused_pool_leaves_the_boards_value() {
        val replies = mutableMapOf(
            "rec info" to listOf(idle),
            "swim pool" to listOf("swim pool 25 m"),
            "swim pool 200" to listOf("swim: error, pool must be 5 to 100 m, or off"),
            "swim pool off" to listOf("swim pool unset"),
        )
        val t = board(replies)
        withSession(t) { s ->
            s.setPool("200")!!.join()
            assertEquals(25.0, s.swim.value.pool!!, 0.0)
            assertEquals("Could not set the pool length: pool must be 5 to 100 m, or off.", s.swim.value.error)
            s.setPool("")!!.join()
            assertNull(s.swim.value.pool)
            assertNull(s.swim.value.error)
            assertEquals("Pool length cleared. Refresh to update distances.", s.swim.value.note)
        }
    }

    @Test
    fun connect_reads_the_rest_threshold() {
        val t = board(mutableMapOf("rec info" to listOf(idle), "swim rest" to listOf("swim rest 25 s")))
        withSession(t) { s -> assertEquals(25.0, s.swim.value.rest!!, 0.0) }
    }

    @Test
    fun a_refused_rest_threshold_leaves_the_boards_value() {
        val replies = mutableMapOf(
            "rec info" to listOf(idle),
            "swim rest" to listOf("swim rest 25 s"),
            "swim rest 5" to listOf("swim: error, rest must be 10 to 25 s, or default"),
            "swim rest default" to listOf("swim rest 15 s"),
        )
        val t = board(replies)
        withSession(t) { s ->
            s.setRest("5")!!.join()
            assertEquals(25.0, s.swim.value.rest!!, 0.0)
            assertEquals("Could not set the rest time: rest must be 10 to 25 s, or default.", s.swim.value.error)
            s.setRest("")!!.join()
            assertEquals(15.0, s.swim.value.rest!!, 0.0)
            assertNull(s.swim.value.error)
            assertEquals("Rest time saved. It applies from the next recording, and to a stored swim if the board restarts.", s.swim.value.note)
        }
    }

    @Test
    fun power_off_sends_the_command() {
        val t = board(mutableMapOf("rec info" to listOf(idle)))
        withSession(t) { s ->
            s.powerOff()
            delay(100)
            assertEquals("power off", t.sent().last())
        }
    }

    private val connectCommands =
        listOf("clock set 1767000000", "rec info", "rec list", "label", "version", "test battery", "test", "swim pool", "swim rest", "report list")

    private val row7 = "report 7: 2026-12-29T09:31:00Z, complete, 1 lengths, 50 m"
    private val going = "report 7: 2026-12-29T09:31:00Z, in progress, 1 lengths, 50 m"
    private val one = "report end 1 reports, 240 free"
    private val temps = "report temp none"
    private val shown get() = listOf(row7, temps) + report

    /** The connected board's replies with report 7 saved. */
    private fun saved() = mutableMapOf(
        "rec info" to listOf(idle),
        "report list" to listOf(row7, one),
        "report show 7" to shown,
    )

    @Test
    fun a_clock_the_board_refuses_is_logged_and_connecting_goes_on() {
        val t = board(mutableMapOf("rec info" to listOf(idle), "clock set 1767000000" to listOf("clock: command not found")))
        withSession(t) { s ->
            assertEquals(connectCommands, t.sent().filter { it != "temp" }) // the temperature poll runs alongside
            assertNull(s.card.value.error)
            assertTrue(s.log.value.console.any { it == "could not set the board's clock: command not found" })
        }
    }

    @Test
    fun a_saved_report_is_listed_opened_and_deleted() {
        val replies = saved()
        val t = board(replies)
        withSession(t) { s ->
            assertEquals(listOf(7), s.reports.value.reports!!.map { it.number })
            s.openReport(7)!!.join()
            assertEquals(1, s.reports.value.opened!!.report.lengths.size)
            replies["report delete 7"] = listOf("report 7 deleted")
            replies["report list"] = listOf("report end 0 reports, 241 free")
            s.deleteReport(7)!!.join()
            assertNull(s.reports.value.opened)
            assertEquals(emptyList<Any>(), s.reports.value.reports)
            assertNull(s.reports.value.error)
            assertFalse(s.reports.value.busy)
            assertEquals(listOf("report show 7", "report temps 7", "report delete 7", "report list"), t.sent().takeLast(4))
        }
    }

    private val readingLines = listOf(
        "report temp 1: 0.0 s, imu 25.0 C, chip 34.2 C", "report temp 2: 30.0 s, imu ? C, chip 33.0 C", "report temps end 2",
    )

    @Test
    fun opening_a_report_reads_its_temperatures_next_in_the_same_queue() {
        val replies = saved()
        replies["report temps 7"] = readingLines
        val t = board(replies)
        withSession(t) { s ->
            val open = s.openReport(7)!!
            val list = s.refreshReports()!!
            open.join()
            list.join()
            assertEquals(listOf("report show 7", "report temps 7", "report list"), t.sent().filter { it != "temp" }.takeLast(3))
            assertEquals(listOf(TempReading(0.0, 25.0, 34.2), TempReading(30.0, null, 33.0)), s.reports.value.opened!!.readings)
            assertNull(s.reports.value.error)
        }
    }

    @Test
    fun the_report_shows_as_soon_as_report_show_is_read_and_the_readings_follow() {
        val replies = saved()
        replies["report temps 7"] = emptyList() // the board still sending its readings
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)
            delay(500)
            assertEquals(7, s.reports.value.opened!!.info.number)
            assertNull(s.reports.value.opened!!.readings)
            t.board(readingLines.joinToString("") { "$it\r\n" })
            delay(300)
            assertEquals(2, s.reports.value.opened!!.readings!!.size)
        }
    }

    @Test
    fun download_waits_for_readings_still_on_their_way() {
        val replies = saved()
        replies["report temps 7"] = emptyList() // the board still sending its readings
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)
            delay(500)
            val ready = async { s.reportForDownload() }
            delay(200)
            assertFalse(ready.isCompleted) // not built from the report without its readings
            t.board(readingLines.joinToString("") { "$it\r\n" })
            val opened = ready.await()!!
            assertEquals(2, opened.readings!!.size)
            assertEquals(2, s.reportForDownload()!!.readings!!.size) // nothing pending: at once
        }
    }

    @Test
    fun a_reread_whose_report_temps_fails_keeps_the_readings_shown() {
        val replies = saved()
        replies["report temps 7"] = readingLines
        replies["report pool 7 25"] = listOf("report 7 pool 25 m")
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)!!.join()
            replies["report temps 7"] = listOf("report: error, flash error (-5)")
            s.setReportPool("25")!!.join()
            assertEquals(2, s.reports.value.opened!!.readings!!.size)
            assertNull(s.reports.value.error)
        }
    }

    @Test
    fun without_report_temps_the_report_still_opens_with_no_readings_and_no_error() {
        val replies = saved() // the board answers `report temps` with command not found
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)!!.join()
            assertEquals(7, s.reports.value.opened!!.info.number)
            assertNull(s.reports.value.opened!!.readings)
            assertNull(s.reports.value.error)
            replies["report temps 7"] = listOf(readingLines[0], "report: error, flash error (-5)")
            s.openReport(7)!!.join()
            assertNull(s.reports.value.opened!!.readings)
            assertNull(s.reports.value.error)
        }
    }

    @Test
    fun the_opened_report_carries_its_readings_to_the_csv_also_after_a_pool_save() {
        val replies = saved()
        replies["report temps 7"] = readingLines
        replies["report pool 7 25"] = listOf("report 7 pool 25 m")
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)!!.join()
            assertTrue(savedReportCsv(s.reports.value.opened!!).endsWith("\ntime s,imu C,chip C\n0.0,25.0,34.2\n30.0,,33.0\n"))
            s.setReportPool("25")!!.join()
            assertEquals(2, s.reports.value.opened!!.readings!!.size)
        }
    }

    @Test
    fun delete_all_empties_the_list() {
        val replies = saved()
        val t = board(replies)
        withSession(t) { s ->
            replies["report delete all"] = listOf("report deleted all")
            replies["report list"] = listOf("report end 0 reports, 256 free")
            s.deleteAllReports()!!.join()
            assertEquals(emptyList<Any>(), s.reports.value.reports)
            assertEquals("", s.reports.value.note)
        }
    }

    @Test
    fun a_failed_reload_after_a_delete_or_pool_change_does_not_say_the_change_failed() {
        val replies = saved()
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)!!.join()
            replies["report pool 7 25"] = listOf("report 7 pool 25 m")
            replies["report show 7"] = listOf("report: error, flash error (-5)")
            s.setReportPool("25")!!.join()
            assertEquals("Pool length saved; could not reload the report: flash error (-5).", s.reports.value.error)
            // the tile and field keep the pool the distances shown were worked out for
            assertEquals(50.0, s.reports.value.opened!!.report.pool!!, 0.0)
            replies["report show 7"] = shown
            replies["report list"] = listOf("report: error, flash error (-5)")
            s.setReportPool("25")!!.join()
            assertEquals("Pool length saved; could not reload the list: flash error (-5).", s.reports.value.error)
            replies["report delete 7"] = listOf("report 7 deleted")
            s.deleteReport(7)!!.join()
            assertEquals("Report 7 deleted; could not reload the list: flash error (-5).", s.reports.value.error)
            assertNull(s.reports.value.opened)
            replies["report delete all"] = listOf("report deleted all")
            s.deleteAllReports()!!.join()
            assertEquals("Reports deleted; could not reload the list: flash error (-5).", s.reports.value.error)
            replies["report delete all"] = listOf("report: error, flash error (-3)")
            s.deleteAllReports()!!.join()
            assertEquals("Could not delete the reports: flash error (-3).", s.reports.value.error) // the first failure
        }
    }

    @Test
    fun the_pool_is_not_shown_as_changed_until_the_reread_confirms_it() {
        val replies = saved()
        replies["report pool 7 25"] = listOf("report 7 pool 25 m")
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)!!.join()
            replies["report show 7"] = emptyList() // the board still answering the re-read
            s.setReportPool("25")
            delay(500)
            assertEquals(50.0, s.reports.value.opened!!.report.pool!!, 0.0)
            t.board((listOf(row7, temps) + report.map { if (it == "swim pool 50 m") "swim pool 25 m" else it }).joinToString("") { "$it\r\n" })
            delay(300)
            assertEquals(25.0, s.reports.value.opened!!.report.pool!!, 0.0)
        }
    }

    @Test
    fun download_says_it_is_preparing_and_a_second_tap_saves_nothing_more() {
        val replies = saved()
        replies["report temps 7"] = emptyList() // the board still sending its readings
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)
            delay(500)
            val files = mutableListOf<OpenedReport>()
            val first = async { s.downloadReport(7) { files += it } }
            delay(100)
            assertTrue(s.reports.value.preparing)
            assertFalse(s.downloadReport(7) { files += it }) // tapped again while waiting
            t.board(readingLines.joinToString("") { "$it\r\n" })
            assertTrue(first.await())
            assertEquals(1, files.size)
            assertEquals(2, files[0].readings!!.size)
            assertFalse(s.reports.value.preparing)
            assertTrue(s.downloadReport(7) { files += it }) // nothing on its way: at once
            assertEquals(2, files.size)
            assertFalse(s.reports.value.preparing)
        }
    }

    @Test
    fun back_while_download_waits_for_the_readings_saves_nothing() {
        val replies = saved()
        replies["report temps 7"] = emptyList()
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)
            delay(500)
            val files = mutableListOf<OpenedReport>()
            val downloading = async { s.downloadReport(7) { files += it } }
            delay(100)
            s.closeReport() // Back
            t.board(readingLines.joinToString("") { "$it\r\n" })
            assertFalse(downloading.await())
            assertEquals(0, files.size)
            assertFalse(s.reports.value.preparing)
        }
    }

    @Test
    fun a_reload_offered_for_a_report_that_is_then_deleted_goes_away() {
        val replies = saved()
        replies["report show 7"] = listOf("report: error, report changed, run report show again")
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)!!.join()
            assertEquals(7, s.reports.value.changed)
            replies["report delete 7"] = listOf("report 7 deleted")
            replies["report list"] = listOf("report end 0 reports, 241 free")
            s.deleteReport(7)!!.join()
            assertNull(s.reports.value.changed)
            // also when the list shows it gone (deleted elsewhere)
            replies["report list"] = listOf(row7, one)
            s.openReport(7)!!.join()
            assertEquals(7, s.reports.value.changed)
            replies["report list"] = listOf("report end 0 reports, 241 free")
            s.refreshReports()!!.join()
            assertNull(s.reports.value.changed)
        }
    }

    @Test
    fun a_deleted_report_leaves_no_reload_offer_even_when_the_list_cannot_be_read() {
        val replies = saved()
        replies["report show 7"] = listOf("report: error, report changed, run report show again")
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)!!.join()
            assertEquals(7, s.reports.value.changed)
            replies["report delete 7"] = listOf("report 7 deleted")
            replies["report list"] = listOf("report: error, flash error (-5)")
            s.deleteReport(7)!!.join()
            assertEquals("Report 7 deleted; could not reload the list: flash error (-5).", s.reports.value.error)
            assertNull(s.reports.value.changed)
        }
    }

    @Test
    fun a_reread_error_that_arrives_after_back_is_not_shown_on_the_list() {
        val replies = saved()
        replies["report pool 7 25"] = listOf("report 7 pool 25 m")
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)!!.join()
            replies["report show 7"] = listOf("report: error, flash error (-5)")
            val saving = s.setReportPool("25")!!
            s.closeReport() // Back while the pool save waits for the board
            saving.join()
            assertNull(s.reports.value.error)
            val opening = s.openReport(7)!!
            s.closeReport() // Back while it opens
            opening.join()
            assertNull(s.reports.value.error)
        }
    }

    @Test
    fun a_good_pool_save_whose_report_reread_fails_offers_a_reload() {
        val replies = saved()
        replies["report pool 7 25"] = listOf("report 7 pool 25 m")
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)!!.join()
            replies["report show 7"] = listOf("report: error, flash error (-5)")
            s.setReportPool("25")!!.join()
            assertEquals(7, s.reports.value.changed)
            replies["report show 7"] = listOf(row7, temps) + report.map { if (it == "swim pool 50 m") "swim pool 25 m" else it }
            s.openReport(7)!!.join()
            assertNull(s.reports.value.changed)
            assertEquals(25.0, s.reports.value.opened!!.report.pool!!, 0.0)
        }
    }

    @Test
    fun a_refused_report_pool_keeps_the_report() {
        val replies = saved()
        replies["report pool 7 200"] = listOf("report: error, pool must be 5 to 100 m, or off")
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)!!.join()
            s.setReportPool("200")!!.join()
            assertEquals("Could not set the pool length: pool must be 5 to 100 m, or off.", s.reports.value.error)
            assertEquals(50.0, s.reports.value.opened!!.report.pool!!, 0.0)
        }
    }

    @Test
    fun a_reread_after_back_does_not_bring_the_closed_report_back() {
        val replies = saved()
        replies["report pool 7 25"] = listOf("report 7 pool 25 m")
        replies["report show 8"] = listOf("report 8: 2026-12-29T10:00:00Z, complete, 1 lengths, 50 m", temps) + report
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)!!.join()
            val saving = s.setReportPool("25")!! // queued: sets the pool, then reads report 7 again
            s.closeReport() // Back
            val opening = s.openReport(8)!!
            saving.join()
            assertEquals(null, s.reports.value.opened?.info?.number) // not report 7 again
            opening.join()
            assertEquals(8, s.reports.value.opened!!.info.number)
            s.closeReport()
            s.setReportPool("25") // nothing opened: nothing to set
            assertNull(s.reports.value.opened)
        }
    }

    @Test
    fun a_changed_report_offers_a_reload() {
        val replies = saved()
        replies["report show 7"] = listOf("report: error, report changed, run report show again")
        val t = board(replies)
        withSession(t) { s ->
            s.openReport(7)!!.join()
            assertEquals(7, s.reports.value.changed)
            assertEquals("Could not open the report: report changed, run report show again.", s.reports.value.error)
            replies["report show 7"] = shown
            s.openReport(7)!!.join()
            assertNull(s.reports.value.changed)
            assertNull(s.reports.value.error)
        }
    }

    @Test
    fun a_report_in_progress_is_listed_again_and_the_opened_one_refreshed_when_finished() {
        val replies = saved()
        replies["report list"] = listOf(going, one)
        replies["report show 7"] = listOf(going, temps) + report
        val t = board(replies)
        withSession(t, retryMs = 200) { s ->
            s.openReport(7)!!.join()
            assertEquals("in progress", s.reports.value.opened!!.info.status)
            replies["report list"] = listOf(row7, one)
            replies["report show 7"] = shown
            delay(600)
            assertEquals("complete", s.reports.value.reports!!.single().status)
            assertEquals("complete", s.reports.value.opened!!.info.status)
            val lists = t.sent().count { it == "report list" }
            delay(500)
            assertEquals(lists, t.sent().count { it == "report list" }) // nothing left to wait for
        }
    }

    @Test
    fun the_list_is_read_again_when_a_recording_starts_and_ends() {
        val replies = mutableMapOf("rec info" to listOf(idle), "rec live 0" to listOf("rec: error, not recording"))
        val t = board(replies)
        withSession(t) { s ->
            fun lists() = t.sent().count { it == "report list" }
            assertEquals(1, lists())
            replies["rec info"] = listOf(recording)
            s.refresh()
            delay(100)
            assertEquals(2, lists())
            s.refresh()
            delay(100)
            assertEquals(2, lists())
            replies["rec info"] = listOf(idle)
            s.refresh()
            delay(100)
            assertEquals(3, lists())
        }
    }

    @Test
    fun a_swim_that_is_not_saved_warns_until_there_is_room() {
        val replies = mutableMapOf(
            "rec info" to listOf(idle),
            "report list" to listOf("report end 0 reports, full"),
            "swim report" to listOf(report[0], report[1], "swim not saved, report storage full", length1, report[3]),
        )
        val t = board(replies)
        withSession(t) { s ->
            s.readSwimReport()!!.join()
            assertEquals(SaveState.FULL, s.reports.value.saving)
            replies["report list"] = listOf("report end 0 reports, 256 free")
            s.refreshReports()!!.join()
            assertNull(s.reports.value.warning)
            // a storage error clears too once a list shows free space
            replies["swim report"] = listOf(report[0], report[1], "swim not saved, report storage error", length1, report[3])
            s.readSwimReport()!!.join()
            assertEquals("Report not saved (storage error)", s.reports.value.warning)
            s.refreshReports()!!.join()
            assertNull(s.reports.value.warning)
        }
    }

    @Test
    fun temperature_is_read_while_connected_recording_or_not() {
        val replies = mutableMapOf(
            "rec info" to listOf(idle),
            "rec live 0" to listOf("rec: error, not recording"),
            "temp" to listOf("temp imu 24.1 C, chip 25.0 C"),
        )
        val t = board(replies)
        withSession(t, tempMs = 100) { s ->
            fun reads() = t.sent().count { it == "temp" }
            delay(350)
            assertTrue("idle: ${reads()}", reads() >= 3)
            assertEquals(Temps(24.1, 25.0), s.card.value.temps)
            assertFalse(s.log.value.console.any { it.startsWith("temp ") || it == "$ temp" })
            replies["rec info"] = listOf(recording)
            s.refresh()
            val before = reads()
            delay(350)
            assertTrue("recording: ${reads() - before}", reads() - before >= 3)
            assertEquals(Temps(24.1, 25.0), s.card.value.temps)
        }
    }

    @Test
    fun a_damaged_recording_is_not_recomputed() {
        val t = board(mutableMapOf("rec info" to listOf("rec: stored (incomplete), 0 samples, 104 Hz, damaged, erase needed")))
        withSession(t) { s ->
            assertTrue(s.card.value.status!!.damaged)
            assertNull(s.readSwimReport())
            assertFalse("swim report" in t.sent())
        }
    }

    /* ---------- the recording list ---------- */

    private val list78 = listOf(
        "rec item 7: stored, 26208 samples, 104 Hz, 252.0 s, downloaded no, blocks 2",
        "rec item 8: stored, 2000 samples, 104 Hz, 19.2 s, downloaded yes, blocks 1",
        "rec list end 2, free 0 of 60 blocks",
    )
    private val full = "rec: error, storage full (rec start force)"

    private fun shown(s: BoardSession) = (s.card.value.recList as? ListState.Shown)?.list

    @Test
    fun connect_reads_the_recording_list_newest_first_out_of_the_console() {
        val t = board(mutableMapOf("rec info" to listOf(stored), "rec list" to list78))
        withSession(t) { s ->
            val list = shown(s) ?: throw AssertionError("no list: ${s.card.value.recList}")
            assertEquals(listOf(8L, 7L), list.recordings.map { it.number })
            assertEquals(0, list.free)
            assertNull(s.card.value.error)
            val console = s.log.value.console
            assertFalse(console.toString(), console.any { it.startsWith("rec item ") || it.startsWith("rec list end") })
        }
    }

    @Test
    fun older_firmware_keeps_the_old_card() {
        val t = board(mutableMapOf("rec info" to listOf(stored)))
        withSession(t) { s ->
            assertEquals(ListState.OldFirmware, s.card.value.recList)
            assertTrue(showsOldButtons(s.card.value.recList))
            assertNull(s.card.value.error)
        }
    }

    @Test
    fun a_failed_list_read_keeps_the_old_buttons_and_says_why() {
        val t = board(mutableMapOf("rec info" to listOf(stored), "rec list" to listOf("rec: error, flash error")))
        withSession(t) { s ->
            assertEquals(ListState.Unknown, s.card.value.recList)
            assertTrue(showsOldButtons(s.card.value.recList))
            assertEquals("Could not read the list of recordings: flash error.", s.card.value.error)
        }
    }

    @Test
    fun start_on_full_storage_names_the_recording_force_deletes() {
        val replies = mutableMapOf("rec info" to listOf(stored), "rec list" to list78, "rec start 104" to listOf(full))
        val t = board(replies)
        withSession(t) { s ->
            val r = s.start()
            assertEquals(StartResult.NeedsForce(shown(s)!!.recordings.first { it.number == 8L }), r)
            assertEquals(2, t.sent().count { it == "rec list" }) // read again before asking
            assertFalse("rec start 104 force" in t.sent())
        }
    }

    @Test
    fun start_is_refused_when_the_list_cannot_be_read_before_forcing() {
        val replies = mutableMapOf("rec info" to listOf(stored), "rec list" to list78, "rec start 104" to listOf(full))
        val t = board(replies)
        withSession(t) { s ->
            replies["rec list"] = listOf("rec: error, flash error")
            assertEquals(
                StartResult.Failed("Could not start: could not read the list of recordings, so the one a forced start would delete is unknown."),
                s.start(),
            )
            assertFalse("rec start 104 force" in t.sent())
        }
    }

    @Test
    fun a_recording_starting_reads_the_list_again() {
        val replies = mutableMapOf("rec info" to listOf(idle), "rec list" to listOf("rec list end 0, free 60 of 60 blocks"))
        val t = board(replies)
        withSession(t) { s ->
            replies["rec start 104"] = listOf(recording)
            replies["rec info"] = listOf(recording)
            replies["rec live 0"] = listOf("rec: error, not recording")
            replies["rec list"] = listOf("rec item 1: recording, 10 samples, 104 Hz, 0.1 s, downloaded no, blocks 1", "rec list end 1, free 59 of 60 blocks")
            assertEquals(StartResult.Started, s.start())
            assertEquals(listOf(1L), shown(s)!!.recordings.map { it.number })
        }
    }

    @Test
    fun delete_recording_sends_its_number_and_reads_the_list_again() {
        val replies = mutableMapOf("rec info" to listOf(stored), "rec list" to list78, "rec erase 7" to listOf(stored))
        val t = board(replies)
        withSession(t) { s ->
            replies["rec list"] = listOf(list78[1], "rec list end 1, free 58 of 60 blocks")
            s.action { s.deleteRecording(7) }
            assertTrue("rec erase 7" in t.sent())
            assertEquals(listOf(8L), shown(s)!!.recordings.map { it.number })
            assertNull(s.card.value.error)
        }
    }

    @Test
    fun delete_recording_error_is_shown() {
        val replies = mutableMapOf("rec info" to listOf(stored), "rec list" to list78, "rec erase 9" to listOf("rec: error, no recording 9"))
        val t = board(replies)
        withSession(t) { s ->
            s.action { s.deleteRecording(9) }
            assertEquals("Could not delete recording 9: no recording 9.", s.card.value.error)
        }
    }
}
