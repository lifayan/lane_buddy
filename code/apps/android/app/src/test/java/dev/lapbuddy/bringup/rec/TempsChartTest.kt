package dev.lapbuddy.bringup.rec

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

/** The pieces the report screen's temperature chart and table are drawn from, as the page's
 *  test/temps-chart.test.js. */
class TempsChartTest {
    private fun r(t: Double, imu: Double?, chip: Double?) = TempReading(t, imu, chip)
    private val readings = listOf(r(0.0, 25.0, 34.2), r(30.0, 24.0, 33.5), r(60.0, null, 33.0), r(90.0, 22.0, null), r(120.0, 21.5, 31.8))
    private fun length(n: Int, start: Double, secs: Double) =
        SwimLine.Length(n, 1, start, secs, 20, true, 0, "freestyle", null, null)

    @Test
    fun `a failed reading breaks its line`() {
        assertEquals(listOf(listOf(0.0, 30.0), listOf(90.0, 120.0)), tempRuns(readings) { it.imu }.map { run -> run.map { it.t } })
        assertEquals(listOf(listOf(0.0, 30.0, 60.0), listOf(120.0)), tempRuns(readings) { it.chip }.map { run -> run.map { it.t } })
        assertEquals(emptyList<Any>(), tempRuns(listOf(r(0.0, null, 1.0))) { it.imu })
    }

    @Test
    fun `the length a reading falls in`() {
        val lengths = listOf(length(1, 20.0, 30.0), length(2, 80.0, 35.5))
        assertNull(lengthAt(0.0, lengths))
        assertEquals(1, lengthAt(30.0, lengths))
        assertEquals(1, lengthAt(50.0, lengths))
        assertNull(lengthAt(60.0, lengths))
        assertEquals(2, lengthAt(115.5, lengths))
        assertNull(lengthAt(30.0, emptyList()))
    }

    @Test
    fun `times from the start`() {
        assertEquals("0:00", clockText(0.0))
        assertEquals("12:30", clockText(750.0))
        assertEquals("1:02:05", clockText(3725.0))
    }

    @Test
    fun `clean ticks over the readings`() {
        assertEquals(listOf(20.0, 25.0, 30.0, 35.0), degreeTicks(21.5, 34.2))
        assertEquals(listOf(20.5, 21.0, 21.5, 22.0, 22.5, 23.0), degreeTicks(21.5, 21.6)) // a flat line still gets a range
        assertEquals(listOf(0.0, 0.5, 1.0, 1.5, 2.0), minuteTicks(120.0))
        assertEquals(listOf(0.0, 5.0, 10.0, 15.0, 20.0, 25.0), minuteTicks(1725.0))
    }

    @Test
    fun `the readout, the same words as the page`() {
        val lengths = listOf(length(3, 1100.0, 60.0))
        assertEquals("IMU 21.5 °C, Chip 34.2 °C, +18:30 from start, length 3", readoutText(r(1110.0, 21.5, 34.2), lengths))
        assertEquals("IMU —, Chip 34.2 °C, +0:30 from start", readoutText(r(30.0, null, 34.2), lengths))
        assertEquals("IMU 0.0 °C, Chip 0.0 °C, +0:30 from start", readoutText(r(30.0, -0.04, -0.0), emptyList()))
    }
}
