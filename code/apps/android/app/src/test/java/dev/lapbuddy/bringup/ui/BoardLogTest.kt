package dev.lapbuddy.bringup.ui

import dev.lapbuddy.bringup.shell.CheckResult
import dev.lapbuddy.bringup.shell.Summary
import dev.lapbuddy.bringup.shell.Tag
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class BoardLogTest {
    @Test fun results_and_summary_fill_in_order() {
        val log = BoardLog()
        log.received("[SKIP] pmic     not on this board\n[PASS] imu      ok\n2 passed, 0 failed, 8 skipped\n")
        assertEquals(listOf("pmic", "imu"), log.results.map { it.name })
        assertEquals(Summary(2, 0, 8, 0), log.summary)
    }

    @Test fun same_name_replaces_the_row_in_place() {
        val log = BoardLog()
        log.received("[SKIP] pmic     not on this board\n[PASS] imu      |a| 9.81\n[PASS] ble      advertising\n")
        log.received("[FAIL] imu      no reply\n")
        assertEquals(
            listOf(
                CheckResult(Tag.SKIP, "pmic", "not on this board"),
                CheckResult(Tag.FAIL, "imu", "no reply"),
                CheckResult(Tag.PASS, "ble", "advertising"),
            ),
            log.results,
        )
    }

    @Test fun clear_results_empties_results_and_summary() {
        val log = BoardLog()
        log.received("[PASS] imu      ok\n1 passed, 0 failed\n")
        log.clearResults()
        assertEquals(emptyList<CheckResult>(), log.results)
        assertNull(log.summary)
    }

    @Test fun check_list_sets_the_check_names() {
        val log = BoardLog()
        log.received("checks: pmic vio imu\nand: test all\n")
        assertEquals(listOf("pmic", "vio", "imu"), log.checks)
    }

    @Test fun console_shows_sent_commands_and_every_line() {
        val log = BoardLog()
        log.sent("test nosuch")
        log.received("\u001B[1;31munknown check 'nosuch'\u001B[m\r\nchecks: imu ble\nand: test all\n")
        log.received("[PASS] imu      ok\n1 passed, 0 failed, 1 skipped\n")
        assertEquals(
            listOf(
                "> test nosuch", "unknown check 'nosuch'", "checks: imu ble", "and: test all",
                "[PASS] imu      ok", "1 passed, 0 failed, 1 skipped",
            ),
            log.console,
        )
    }

    @Test fun console_keeps_the_last_500_lines() {
        val log = BoardLog()
        repeat(510) { log.received("line $it\n") }
        assertEquals(500, log.console.size)
        assertEquals("line 10", log.console.first())
        assertEquals("line 509", log.console.last())
    }

    @Test fun lines_logged_keeps_counting_past_the_cap() {
        // The console scrolls to the bottom whenever this changes, so it must not stall at 500.
        val log = BoardLog()
        repeat(510) { log.received("line $it\n") }
        log.sent("test")
        assertEquals(511, log.linesLogged)
    }
}
