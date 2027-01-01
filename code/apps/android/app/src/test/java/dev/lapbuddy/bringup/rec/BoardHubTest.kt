package dev.lapbuddy.bringup.rec

import dev.lapbuddy.bringup.ble.ConnState
import dev.lapbuddy.bringup.ble.FakeTransport
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.yield
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test

class MemoryLabels : Labels {
    val map = mutableMapOf<String, String>()
    override fun get(name: String) = map[name] ?: ""
    override fun set(name: String, label: String) {
        if (label.isBlank()) map.remove(name) else map[name] = label.trim()
    }
}

class BoardHubTest {
    private val idle = "rec: idle, 0 samples"
    private val stored = "rec: stored, 8632 samples, 104 Hz, 83.0 s, downloaded no"
    private val recording = "rec: recording, 10 samples, 0.1 s"
    private val held = "rec: error, recording not downloaded (rec start force)"

    /** One fake board per address; replies per address. */
    private class Boards {
        val replies = mutableMapOf<String, MutableMap<String, List<String>>>()
        val transports = mutableMapOf<String, FakeTransport>()
        fun transport(address: String) = FakeTransport(connected = false).also { t ->
            val r = replies.getOrPut(address) { mutableMapOf() }
            r.putIfAbsent("test battery", listOf("[PASS] battery  3.90 V"))
            r.putIfAbsent("label", listOf("label: none"))
            r.putIfAbsent("version", listOf("version 0.0.1"))
            r.putIfAbsent("swim pool", listOf("swim pool unset"))
            r.putIfAbsent("swim rest", listOf("swim rest 15 s"))
            r.putIfAbsent("report list", listOf("report end 0 reports, 256 free"))
            r.putIfAbsent("temp", listOf("temp imu 24.1 C, chip 25.0 C"))
            r.putIfAbsent("rec list", listOf("rec: wrong parameter count")) // older firmware, unless a test says otherwise
            t.answer = { r[it] ?: if (it.startsWith("clock set ")) listOf("clock 1767000000") else emptyList() }
            transports[address] = t
        }
    }

    private fun withHub(boards: Boards, block: suspend CoroutineScope.(BoardHub) -> Unit) = runBlocking {
        val scope = CoroutineScope(coroutineContext + Job())
        lateinit var hub: BoardHub
        hub = BoardHub(
            newSession = { name, address ->
                BoardSession(name, address, { boards.transport(address) }, scope, { hub.rate.value }, pollMs = 60_000, batteryMs = 60_000)
            },
            labels = MemoryLabels(),
            scope = scope,
        )
        try {
            block(hub)
        } finally {
            hub.sessions.value.forEach { it.close() }
            scope.cancel()
        }
    }

    private suspend fun connectAll(boards: Boards) {
        boards.transports.values.forEach { it.state.value = ConnState.CONNECTED }
        delay(700)
    }

    private fun FakeTransport.sent() = writes.map { it.removeSuffix("\r\n") }

    @Test
    fun add_same_address_twice_reuses_the_session() {
        val boards = Boards()
        withHub(boards) { hub ->
            val a = hub.add("XIAO-F89D", "A")
            assertSame(a, hub.add("XIAO-F89D", "A"))
            assertEquals(1, hub.sessions.value.size)
        }
    }

    @Test
    fun start_all_asks_once_and_forces_held_boards() {
        val boards = Boards()
        boards.replies["B"] = mutableMapOf("rec info" to listOf(stored), "rec start 104" to listOf(held))
        boards.replies["C"] = mutableMapOf("rec info" to listOf(idle), "rec start 104" to listOf(recording))
        withHub(boards) { hub ->
            hub.add("XIAO-7D74", "B")
            hub.add("XIAO-1111", "C")
            connectAll(boards)
            boards.replies["B"]!!["rec start 104 force"] = listOf(recording)
            val asked = mutableListOf<String>()
            hub.startAll { asked += it; true }
            assertEquals(listOf(startAllPrompt(listOf(HeldBoard("XIAO-7D74", null)))), asked)
            assertTrue("rec start 104 force" in boards.transports["B"]!!.sent())
            assertTrue("rec start 104" in boards.transports["C"]!!.sent())
            assertFalse("rec start 104 force" in boards.transports["C"]!!.sent())
            assertFalse(hub.groupBusy.value)
        }
    }

    @Test
    fun start_all_declined_starts_only_the_others() {
        val boards = Boards()
        boards.replies["B"] = mutableMapOf("rec info" to listOf(stored), "rec start 104" to listOf(held))
        boards.replies["C"] = mutableMapOf("rec info" to listOf(idle), "rec start 104" to listOf(recording))
        withHub(boards) { hub ->
            val b = hub.add("XIAO-7D74", "B")
            val c = hub.add("XIAO-1111", "C")
            connectAll(boards)
            hub.startAll { false }
            assertEquals("Not started: its last recording was not downloaded.", b.card.value.error)
            assertFalse("rec start 104 force" in boards.transports["B"]!!.sent())
            assertNull(c.card.value.error)
        }
    }

    private val full = "rec: error, storage full (rec start force)"
    private val list7 = listOf(
        "rec item 7: stored, 26208 samples, 104 Hz, 252.0 s, downloaded no, blocks 60",
        "rec list end 1, free 0 of 60 blocks",
    )

    @Test
    fun start_all_names_the_recording_each_full_board_deletes() {
        val boards = Boards()
        boards.replies["B"] = mutableMapOf("rec info" to listOf(stored), "rec list" to list7, "rec start 104" to listOf(full))
        boards.replies["C"] = mutableMapOf("rec info" to listOf(idle), "rec start 104" to listOf(recording))
        withHub(boards) { hub ->
            hub.add("XIAO-7D74", "B")
            hub.add("XIAO-1111", "C")
            connectAll(boards)
            boards.replies["B"]!!["rec start 104 force"] = listOf(recording)
            val asked = mutableListOf<String>()
            hub.startAll { asked += it; true }
            assertEquals(1, asked.size)
            assertTrue(asked[0], "XIAO-7D74: recording 7 (4:12, not downloaded)" in asked[0])
            assertTrue("rec start 104 force" in boards.transports["B"]!!.sent())
        }
    }

    @Test
    fun start_all_declined_on_a_full_board_says_storage_full() {
        val boards = Boards()
        boards.replies["B"] = mutableMapOf("rec info" to listOf(stored), "rec list" to list7, "rec start 104" to listOf(full))
        withHub(boards) { hub ->
            val b = hub.add("XIAO-7D74", "B")
            connectAll(boards)
            hub.startAll { false }
            assertEquals("Not started: storage full.", b.card.value.error)
            assertFalse("rec start 104 force" in boards.transports["B"]!!.sent())
        }
    }

    @Test
    fun start_all_leaves_out_a_board_whose_list_could_not_be_read() {
        val boards = Boards()
        boards.replies["B"] = mutableMapOf("rec info" to listOf(stored), "rec list" to list7, "rec start 104" to listOf(full))
        boards.replies["C"] = mutableMapOf("rec info" to listOf(stored), "rec start 104" to listOf(held))
        withHub(boards) { hub ->
            val b = hub.add("XIAO-7D74", "B")
            hub.add("XIAO-1111", "C")
            connectAll(boards)
            boards.replies["B"]!!["rec list"] = listOf("rec: error, flash error")
            boards.replies["C"]!!["rec start 104 force"] = listOf(recording)
            val asked = mutableListOf<String>()
            hub.startAll { asked += it; true }
            assertEquals(listOf(startAllPrompt(listOf(HeldBoard("XIAO-1111", null)))), asked)
            assertFalse("rec start 104 force" in boards.transports["B"]!!.sent())
            assertTrue("rec start 104 force" in boards.transports["C"]!!.sent())
            assertEquals(
                "Could not start: could not read the list of recordings, so the one a forced start would delete is unknown.",
                b.card.value.error,
            )
        }
    }

    @Test
    fun start_all_shows_other_errors_on_their_card() {
        val boards = Boards()
        boards.replies["B"] = mutableMapOf("rec info" to listOf(idle), "rec start 104" to listOf("rec: error, flash not ready"))
        withHub(boards) { hub ->
            val b = hub.add("XIAO-7D74", "B")
            connectAll(boards)
            var asked = false
            hub.startAll { asked = true; true }
            assertFalse(asked)
            assertEquals("Could not start: flash not ready.", b.card.value.error)
        }
    }

    @Test
    fun rate_is_locked_while_recording() {
        val boards = Boards()
        boards.replies["A"] = mutableMapOf("rec info" to listOf(recording), "rec live 0" to listOf("rec: error, not recording"))
        withHub(boards) { hub ->
            hub.setRate(52)
            assertEquals(52, hub.rate.value)
            hub.add("XIAO-F89D", "A")
            connectAll(boards)
            hub.setRate(104)
            assertEquals(52, hub.rate.value)
        }
    }

    @Test
    fun title_uses_label() {
        withHub(Boards()) { hub ->
            val a = hub.add("XIAO-F89D", "A")
            assertEquals("XIAO-F89D", hub.title(a))
            hub.labels.set("XIAO-F89D", "Alice")
            assertEquals("XIAO-F89D (Alice)", hub.title(a))
        }
    }

    @Test
    fun remove_closes_and_drops_the_session() {
        val boards = Boards()
        withHub(boards) { hub ->
            val a = hub.add("XIAO-F89D", "A")
            hub.remove(a)
            assertEquals(emptyList<BoardSession>(), hub.sessions.value)
            assertEquals(ConnState.DISCONNECTED, boards.transports["A"]!!.state.value)
        }
    }

    @Test
    fun actions_outlive_the_screen_that_started_them() {
        val boards = Boards()
        boards.replies["A"] = mutableMapOf("rec info" to listOf(stored), "rec erase" to listOf(idle))
        withHub(boards) { hub ->
            val a = hub.add("XIAO-F89D", "A")
            connectAll(boards)
            boards.replies["A"]!!["rec info"] = listOf(idle)
            val screen = CoroutineScope(coroutineContext + Job())
            screen.launch {
                hub.launch {
                    delay(100) // still running when the screen goes away
                    a.action { a.delete() }
                }
            }
            yield()
            screen.cancel() // tab switch or rotation
            delay(500)
            assertTrue("rec erase" in boards.transports["A"]!!.sent())
            assertEquals(RecState.IDLE, a.card.value.status!!.state)
        }
    }
}
