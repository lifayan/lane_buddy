package dev.lapbuddy.bringup.rec

import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** Older firmware answers `report temps` with report's help text: the wait ends soon after it. */
class OldFirmwareTempsTest {
    @Test
    fun helpTextIsGivenUpOnQuickly() = runBlocking {
        var quiet: ((List<String>) -> Long)? = null
        val shell = object : SwimShell {
            override suspend fun command(text: String, isDone: (String) -> Boolean, quietMs: (List<String>) -> Long): List<String> {
                quiet = quietMs
                throw Exception("no reply to '$text'")
            }
        }
        assertNull(readReportTemps(shell, 7))
        assertTrue(quiet!!(listOf("report temps 7", "Subcommands:", "  list    : Saved swim reports")) <= 1000L)
        assertEquals(10_000L, quiet!!(listOf("report temp 1: 0.0 s, imu 25.0 C, chip 34.2 C")))
    }
}
