package dev.lapbuddy.bringup.rec

import java.time.ZoneId
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

/** The Reports tab's list and the report screen's texts, as code/bt-web/js/report-view.js. */
class ReportListTest {
    private fun report(n: Int, time: String? = "2026-12-29T18:13:00Z", status: String = "complete", lengths: Int = 10, metres: Double? = 500.0) =
        ReportListLine.Report(n, time, status, lengths, metres)

    private val utc = ZoneId.of("UTC")

    @Test
    fun `one group per board, newest first, titled by label or else name`() {
        val groups = reportGroups(
            listOf(
                ReportBoard("A", "XIAO-F89D", "left wrist", listOf(report(1), report(2), report(3))),
                ReportBoard("B", "SWIM-0002", " ", listOf(report(7))),
                ReportBoard("C", "SWIM-0003", "", null),
            ),
        )
        assertEquals(listOf("A", "B", "C"), groups.map { it.address })
        assertEquals(listOf("left wrist", "SWIM-0002", "SWIM-0003"), groups.map { it.title })
        assertEquals(listOf(3, 2, 1), groups[0].reports.map { it.number })
        assertEquals(listOf(7), groups[1].reports.map { it.number })
        assertEquals(emptyList<ReportListLine.Report>(), groups[2].reports)
        assertEquals(listOf(true, true, false), groups.map { it.loaded })
    }

    @Test
    fun `a row says status, lengths and distance`() {
        assertEquals("complete, 10 lengths, 500 m", reportRowText(report(1)))
        assertEquals("complete, 1 length, 1,250 m", reportRowText(report(1, lengths = 1, metres = 1250.0)))
        assertEquals("in progress, 3 lengths, pool unset", reportRowText(report(1, status = "in progress", lengths = 3, metres = null)))
        assertEquals("complete, 0 lengths, 0 m", reportRowText(report(1, lengths = 0, metres = 0.0)))
    }

    @Test
    fun `the screen title is the date, or the report number when the time is unknown`() {
        assertEquals("Tue, 29 Dec", screenTitle(report(2), utc))
        assertEquals("Thu, 1 Jan", screenTitle(report(2, time = "1970-01-01T00:00:00Z"), utc))
        assertEquals("Sun, 27 Sep", screenTitle(report(2, time = "2026-09-27T10:00:00Z"), utc))
        assertEquals("Report 4", screenTitle(report(4, time = null), utc))
        // local time: just before midnight in UTC is the next day in Berlin
        assertEquals("Wed, 30 Dec", screenTitle(report(2, time = "2026-12-29T23:30:00Z"), ZoneId.of("Europe/Berlin")))
    }

    @Test
    fun `the start in ms, null when unknown or unreadable`() {
        assertEquals(1_798_567_980_000L, reportStartMs(report(1)))
        assertNull(reportStartMs(report(1, time = null)))
        assertNull(reportStartMs(report(1, time = "soon")))
    }

    @Test
    fun `strokes with their distance, the name alone without a pool`() {
        assertEquals("Freestyle (450 m)", strokeText(StrokeDistance("Freestyle", 450.0)))
        assertEquals("Freestyle (1,237.5 m)", strokeText(StrokeDistance("Freestyle", 1237.5)))
        assertEquals("Unknown stroke", strokeText(StrokeDistance("Unknown stroke", null)))
    }

    @Test
    fun `the kind line names the position`() {
        assertEquals("Pool swim · wrist", swimKind("wrist"))
        assertEquals("Pool swim · head", swimKind("head"))
        assertEquals("Pool swim · position unknown", swimKind("?"))
    }

    @Test
    fun `the board line under the title`() {
        assertEquals("XIAO-F89D (left wrist) · report 2, complete", boardLine("XIAO-F89D (left wrist)", report(2)))
        assertEquals("SWIM · report 4, complete, time unknown", boardLine("SWIM", report(4, time = null)))
    }
}
