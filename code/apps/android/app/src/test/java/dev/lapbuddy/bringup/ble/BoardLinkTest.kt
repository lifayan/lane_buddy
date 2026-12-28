package dev.lapbuddy.bringup.ble

import kotlinx.coroutines.delay
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.async
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.yield
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test

/** A transport whose board side the test plays: it records writes and emits given text. */
class FakeTransport(connected: Boolean = true) : Transport {
    override val state = MutableStateFlow(if (connected) ConnState.CONNECTED else ConnState.CONNECTING)
    override val incoming = MutableSharedFlow<ByteArray>(extraBufferCapacity = 64)
    override val rssi = MutableStateFlow<Int?>(-60)
    val writes = mutableListOf<String>()
    /** Called after each write with the command (without CR LF); returns lines to answer with. */
    var answer: (String) -> List<String> = { emptyList() }

    override suspend fun write(text: String): Boolean {
        if (state.value != ConnState.CONNECTED) return false
        writes += text
        val reply = answer(text.removeSuffix("\r\n"))
        if (reply.isNotEmpty()) incoming.emit(reply.joinToString("") { "$it\r\n" }.toByteArray())
        return true
    }

    suspend fun board(text: String) = incoming.emit(text.toByteArray())
    override fun close() {
        state.value = ConnState.DISCONNECTED
    }
}

class BoardLinkTest {
    private fun withLink(t: FakeTransport, block: suspend CoroutineScope.(BoardLink) -> Unit) = runBlocking {
        val scope = CoroutineScope(coroutineContext + Job())
        try {
            block(BoardLink(t, scope))
        } finally {
            scope.cancel()
        }
    }

    @Test
    fun the_quiet_time_can_follow_the_lines_so_far() {
        val t = FakeTransport()
        t.answer = { listOf("wait") }
        withLink(t) { link ->
            val reply = async {
                link.command("slow", { it == "done" }, quietFor = { if (it.lastOrNull() == "wait") 2_000L else 100L })
            }
            delay(300) // past the short quiet time
            t.board("done\r\n")
            assertEquals(listOf("wait", "done"), reply.await())
        }
    }

    @Test
    fun lines_split_across_chunks() {
        val a = LineAssembler()
        assertEquals(emptyList<String>(), a.feed("rec: idle, 0 sam".toByteArray()))
        assertEquals(listOf("rec: idle, 0 samples"), a.feed("ples\r\nrec: e".toByteArray()))
        assertEquals(listOf("rec: error, x"), a.feed("rror, x\n".toByteArray()))
        assertEquals(emptyList<String>(), a.feed(byteArrayOf(0xC3.toByte())))
        assertEquals(listOf("é"), a.feed(byteArrayOf(0xA9.toByte(), '\n'.code.toByte())))
        assertEquals(emptyList<String>(), a.feed("\r\nbt_nus:~$ \n".toByteArray())) // blank and bare prompt
    }

    @Test
    fun echo_does_not_end_the_reply() {
        val t = FakeTransport()
        t.answer = { listOf("\u001b[1;32mbt_nus:~$ \u001b[mrec info", "rec: idle, 0 samples") }
        withLink(t) { link ->
            assertEquals(listOf("$ rec info", "rec: idle, 0 samples"), link.command("rec info"))
            assertEquals(listOf("rec info\r\n"), t.writes)
        }
    }

    @Test
    fun commands_run_one_at_a_time() {
        val t = FakeTransport()
        withLink(t) { link ->
            val first = async { link.command("rec info") }
            val second = async { link.command("rec stop") }
            repeat(5) { yield() }
            assertEquals(listOf("rec info\r\n"), t.writes)
            t.board("rec: idle, 0 samples\r\n")
            assertEquals(listOf("rec: idle, 0 samples"), first.await())
            repeat(5) { yield() }
            assertEquals(listOf("rec info\r\n", "rec stop\r\n"), t.writes)
            t.board("rec: error, not recording\r\n")
            assertEquals(listOf("rec: error, not recording"), second.await())
        }
    }

    @Test
    fun quiet_timeout() {
        withLink(FakeTransport()) { link ->
            try {
                link.command("rec info", quietMs = 100)
                fail("expected NoReply")
            } catch (e: NoReply) {
                assertEquals("no reply to 'rec info'", e.message)
            }
        }
    }

    @Test
    fun disconnect_fails_the_waiting_command() {
        val t = FakeTransport()
        withLink(t) { link ->
            val waiting = async { runCatching { link.command("rec info") } }
            repeat(5) { yield() }
            t.state.value = ConnState.DISCONNECTED
            assertTrue(waiting.await().exceptionOrNull() is LinkClosed)
            val later = runCatching { link.command("rec info") }
            assertTrue(later.exceptionOrNull() is LinkClosed)
            assertEquals(listOf("rec info\r\n"), t.writes)
        }
    }

    @Test
    fun every_line_reaches_lines_flow() {
        val t = FakeTransport()
        withLink(t) { link ->
            val seen = mutableListOf<String>()
            val job = launchCollect(link, seen)
            t.board("[PASS] imu      lsm6ds3tr-c@6a\r\n")
            repeat(5) { yield() }
            assertEquals(listOf("[PASS] imu      lsm6ds3tr-c@6a"), seen)
            job.cancel()
        }
    }

    private fun CoroutineScope.launchCollect(link: BoardLink, into: MutableList<String>) =
        async(start = kotlinx.coroutines.CoroutineStart.UNDISPATCHED) { link.lines.collect { into += it } }
}
