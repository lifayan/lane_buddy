package dev.lapbuddy.bringup.rec

import dev.lapbuddy.bringup.ble.NoReply
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test

/** The same rules as code/bt-web/test/swim.test.js, and the table's wording. */
class SwimTest {
    /** A shell that answers with [lines] up to the first one isDone accepts, else gives no reply. */
    private class Shell(private vararg val lines: String) : SwimShell {
        val sent = mutableListOf<String>()
        override suspend fun command(text: String, isDone: (String) -> Boolean, quietMs: (List<String>) -> Long): List<String> {
            sent += text
            val end = lines.indexOfFirst(isDone)
            if (end < 0) throw NoReply(text)
            return lines.take(end + 1)
        }
    }

    private val len1 = "swim len 1: set 1, 180.7 s, 65.7 s, 74 strokes, full, stops 0, stroke freestyle, 50 m"
    private val len2 = "swim len 2: set 1, 255.6 s, 86.9 s, 80 strokes, full, stops 1, stroke freestyle, 50 m"
    private val end = "swim end 2 lengths, 2 full, 100 m, dropped 0"
    private val position = "swim position wrist"
    private val pool = "swim pool 50 m"

    private fun rejects(want: String, block: suspend () -> Unit) {
        try {
            runBlocking { block() }
            fail("expected an error with '$want'")
        } catch (e: Exception) {
            assertTrue(e.message, e.message!!.contains(want))
        }
    }

    private fun report(vararg lines: String) = runBlocking { readSwimReport(Shell(*lines)) }

    @Test
    fun a_report_is_collected_up_to_swim_end() {
        val shell = Shell(
            "$ swim report", "swim: recomputing 1000 samples", "swim: recomputed in 1.0 s",
            position, pool, len1, "swim: length 3 done", len2, end, "later",
        )
        val r = runBlocking { readSwimReport(shell) }
        assertEquals(listOf("swim report"), shell.sent)
        assertEquals("wrist", r.position)
        assertEquals(50.0, r.pool!!, 0.0)
        assertEquals(listOf(1, 2), r.lengths.map { it.n })
        assertEquals(100.0, r.end.metres!!, 0.0)
    }

    @Test
    fun an_error_line_ends_the_collection_with_its_text() {
        rejects("analysis restarted, run swim report again") {
            readSwimReport(Shell(position, pool, len1, "swim: error, analysis restarted, run swim report again", end))
        }
    }

    @Test
    fun firmware_without_the_swim_command_says_so() {
        rejects("command not found") { readSwimReport(Shell("swim: command not found")) }
    }

    @Test
    fun a_report_without_swim_end_is_not_a_report() {
        rejects("no reply") { readSwimReport(Shell(position, pool, len1)) }
    }

    @Test
    fun a_report_with_a_line_missing_is_not_shown_as_complete() {
        rejects("incomplete") { report(position, pool, len2, end) }
        rejects("incomplete") { report(position, pool, len1, end) }
        rejects("incomplete") { report(position, len1, len2, end) }
        rejects("incomplete") { report(pool, len1, len2, end) }
    }

    @Test
    fun the_pool_is_asked_set_and_cleared() = runBlocking {
        val set = Shell("$ swim pool 25", "swim pool 25 m")
        assertEquals(25.0, swimPool(set, " 25 ")!!, 0.0)
        assertEquals(listOf("swim pool 25"), set.sent)
        val off = Shell("swim pool unset")
        assertNull(swimPool(off, ""))
        assertEquals(listOf("swim pool off"), off.sent)
        val ask = Shell("swim pool 33.3 m")
        assertEquals(33.3, swimPool(ask)!!, 0.0)
        assertEquals(listOf("swim pool"), ask.sent)
    }

    @Test
    fun the_rest_threshold_is_asked_set_and_put_back_to_the_default() = runBlocking {
        val set = Shell("$ swim rest 20.5", "swim rest 20.5 s")
        assertEquals(20.5, swimRest(set, " 20.5 "), 0.0)
        assertEquals(listOf("swim rest 20.5"), set.sent)
        val cleared = Shell("swim rest 15 s")
        assertEquals(15.0, swimRest(cleared, ""), 0.0)
        assertEquals(listOf("swim rest default"), cleared.sent)
        val ask = Shell("swim rest 30 s")
        assertEquals(30.0, swimRest(ask), 0.0)
        assertEquals(listOf("swim rest"), ask.sent)
    }

    @Test
    fun a_rest_threshold_the_board_refuses_or_that_is_not_a_number_is_an_error() {
        rejects("rest must be 10 to 60 s, or default") { swimRest(Shell("swim: error, rest must be 10 to 60 s, or default"), "5") }
        val shell = Shell()
        rejects("number") { swimRest(shell, "20 s") }
        assertEquals(emptyList<String>(), shell.sent)
    }

    @Test
    fun a_pool_the_board_refuses_or_that_is_not_a_number_is_an_error() {
        rejects("pool must be 5 to 100 m, or off") { swimPool(Shell("swim: error, pool must be 5 to 100 m, or off"), "200") }
        val shell = Shell()
        rejects("number") { swimPool(shell, "50 m") }
        assertEquals(emptyList<String>(), shell.sent)
    }

    @Test
    fun the_wait_is_long_only_while_the_board_recomputes() {
        assertTrue(swimQuiet(emptyList()) <= 15_000)
        assertTrue(swimQuiet(listOf("swim: recomputing 374000 samples")) >= 300_000)
        assertTrue(swimQuiet(listOf("swim: recomputing 374000 samples", "swim: recomputed in 90.0 s")) <= 15_000)
    }

    @Test
    fun the_summary_keeps_its_totals_and_warnings() {
        assertEquals(
            "9 lengths, 8 full, 527 m, read at 10:15:00.",
            swimSummary(SwimLine.End(9, 8, 527.0, 0, false), "10:15:00"),
        )
        assertEquals(
            "1 length, 0 full, read at 10:15:00. 1,234 samples dropped. " +
                "The report is truncated: some lengths may be missing or wrong.",
            swimSummary(SwimLine.End(1, 0, null, 1234, true), "10:15:00"),
        )
        assertEquals("200 lengths, 199 full, 6,666.6 m, read at 1:00.", swimSummary(SwimLine.End(200, 199, 6666.6, 0, false), "1:00"))
    }

    @Test
    fun a_head_summary_says_head_counting_is_experimental() {
        val end = SwimLine.End(2, 1, null, 0, false)
        assertEquals(
            "2 lengths, 1 full, read at 1:00. Head position: experimental, counts may be off.",
            swimSummary(end, "1:00", "head"),
        )
        assertEquals("2 lengths, 1 full, read at 1:00.", swimSummary(end, "1:00", "wrist"))
        assertEquals("2 lengths, 1 full, read at 1:00.", swimSummary(end, "1:00", "?"))
    }

    @Test
    fun the_table_shows_breaths_for_a_head_board_only() {
        val wrist = swimColumns("wrist").map { it.title }
        assertEquals(listOf("Length", "Set", "Stroke", "Time", "Strokes", "Full/part", "Stops", "Distance"), wrist)
        val head = swimColumns("head")
        assertEquals(wrist.dropLast(1) + "Breaths" + "Distance", head.map { it.title })
        val part = SwimLine.Length(3, 2, 0.0, 50.0, 72, false, 1, "?", null, null)
        assertEquals(listOf("3", "2", "?", "50.0 s", "72", "part", "1", "–", "–"), head.map { it.value(part) })
        val full = SwimLine.Length(1, 1, 0.0, 46.9, 68, true, 0, "backstroke", 0, 33.3)
        assertEquals(listOf("1", "1", "backstroke", "46.9 s", "68", "full", "0", "0", "33.3 m"), head.map { it.value(full) })
        assertEquals("50 m", head.last().value(full.copy(metres = 50.0)))
    }
}
