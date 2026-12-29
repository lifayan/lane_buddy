package dev.lapbuddy.bringup.rec

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assert.assertNull
import org.junit.Test

/** Wording copied from render() and showBattery() in code/bt-web/js/board.js. */
class CardTextTest {
    private fun st(
        state: RecState, samples: Int, rateHz: Int? = null, seconds: Double? = null,
        max: Int? = null, downloaded: Boolean = false, dropped: Int = 0,
    ) = RecStatus(state, samples, rateHz, seconds, max, downloaded, dropped, null)

    @Test
    fun status_lines() {
        assertEquals("Nothing recorded.", statusText(st(RecState.IDLE, 0)))
        assertEquals("Recording, 1,234 samples so far (15 kB).", statusText(st(RecState.RECORDING, 1234, seconds = 11.9)))
        assertEquals(
            "8,632 samples at 104 Hz, 83.0 s, 104 kB to download. Not downloaded yet.",
            statusText(st(RecState.STORED, 8632, 104, 83.0)),
        )
        assertEquals(
            "8,632 samples at 104 Hz, 83.0 s, 104 kB to download. Downloaded.",
            statusText(st(RecState.STORED, 8632, 104, 83.0, downloaded = true)),
        )
        assertEquals(
            "812 samples at 104 Hz, 9.7 kB to download. Cut off by a reset, but it can still be downloaded.",
            statusText(st(RecState.INCOMPLETE, 812, 104)),
        )
        assertEquals(
            "100 samples at 52 Hz, 1.9 s, 1.2 kB to download. Downloaded. 3 samples dropped.",
            statusText(st(RecState.STORED, 100, 52, 1.9, downloaded = true, dropped = 3)),
        )
    }

    @Test
    fun elapsed() {
        assertEquals("0:12 recorded (16:36 max)", elapsedText(st(RecState.RECORDING, 1190, seconds = 11.9, max = 99600), 104))
        assertEquals("0:00 recorded", elapsedText(st(RecState.RECORDING, 0), 104))
        assertNull(elapsedText(st(RecState.STORED, 10, 104, 0.1), 104))
    }

    @Test
    fun battery() {
        assertEquals(100, batteryPercent(4.3))
        assertEquals(0, batteryPercent(3.0))
        assertEquals(50, batteryPercent(3.75))
        assertEquals("Battery 3.92 V (about 69%)", batteryText(Battery(3.92, true, "")))
        assertEquals("Battery 2.95 V (low or no battery)", batteryText(Battery(2.95, false, "low or no battery")))
        assertEquals("No battery reading on this board", batteryText(Battery(null, false, "not on this board")))
        assertEquals("Battery: ADC error -5", batteryText(Battery(null, false, "ADC error -5")))
    }

    @Test
    fun formats() {
        assertEquals("0:00", clock(0.0))
        assertEquals("4:12", clock(252.0))
        assertEquals("1:02:03", clock(3723.0))
        assertEquals("940 bytes", size(940))
        assertEquals("1.5 kB", size(1500))
        assertEquals("176 kB", size(176_000))
        assertEquals("1.2 MB", size(1_200_000))
        assertEquals("48,210", count(48210))
    }

    @Test
    fun power_off_question() {
        assertEquals(
            "Turn off XIAO-F89D (Alice)?\n\nPress its USR button or shake it hard to turn it on again.",
            powerOffQuestion("XIAO-F89D (Alice)", recording = false),
        )
        assertEquals(
            "Turn off XIAO-F89D? Its recording will be stopped and saved.\n\nPress its USR button or shake it hard to turn it on again.",
            powerOffQuestion("XIAO-F89D", recording = true),
        )
    }

    @Test
    fun a_damaged_recording_only_asks_for_erase() {
        val damaged = st(RecState.INCOMPLETE, 0, 104).copy(damaged = true)
        assertEquals("Recording damaged — erase needed.", statusText(damaged))
        assertFalse(notDownloaded(damaged))
        assertTrue(notDownloaded(st(RecState.STORED, 10, 104, 0.1)))
        assertFalse(notDownloaded(st(RecState.STORED, 10, 104, 0.1, downloaded = true)))
        assertFalse(notDownloaded(st(RecState.IDLE, 0)))
    }
}
