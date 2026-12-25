package dev.lapbuddy.bringup.rec

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** Port of onLine() in code/bt-web/js/board.js: background traffic stays out of the console. */
class ConsoleFilterTest {
    @Test
    fun live_lines_are_always_hidden() {
        val f = ConsoleFilter()
        assertFalse(f.show("rec live 5 AAAA 00000000"))
        assertFalse(f.show("$ rec live 5"))
        assertFalse(f.show("$ rec live"))
    }

    @Test
    fun status_poll_is_hidden_while_polling() {
        val f = ConsoleFilter().apply { pollRunning = true }
        assertFalse(f.show("$ rec info"))
        assertFalse(f.show("rec: recording, 1234 samples, 11.9 s"))
        assertTrue(f.show("rec: stored, 10 samples, 104 Hz, 0.1 s, downloaded no"))
        f.pollRunning = false
        assertTrue(f.show("$ rec info"))
        assertTrue(f.show("rec: recording, 1234 samples, 11.9 s"))
    }

    @Test
    fun battery_read_is_hidden_while_reading() {
        val f = ConsoleFilter().apply { batteryBusy = true }
        assertFalse(f.show("$ test battery"))
        assertFalse(f.show("[PASS] battery  4.10 V"))
        f.batteryBusy = false
        assertTrue(f.show("[PASS] battery  4.10 V"))
    }

    @Test
    fun live_loop_end_is_hidden() {
        val f = ConsoleFilter().apply { liveRunning = true }
        assertFalse(f.show("rec: error, not recording"))
        f.liveRunning = false
        assertTrue(f.show("rec: error, not recording"))
    }

    @Test
    fun action_refresh_echo_is_hidden() {
        val f = ConsoleFilter().apply { actionBusy = true }
        assertFalse(f.show("$ rec info"))
        assertTrue(f.show("$ rec start 104"))
    }

    @Test
    fun typed_commands_and_results_are_shown() {
        val f = ConsoleFilter().apply { pollRunning = true; liveRunning = true; batteryBusy = true }
        assertTrue(f.show("$ test imu"))
        assertTrue(f.show("[PASS] imu      lsm6ds3tr-c@6a"))
    }
}
