package dev.lapbuddy.bringup.shell

import org.junit.Assert.assertEquals
import org.junit.Test

class ShellParserTest {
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
}
