package dev.lapbuddy.bringup.ble

import dev.lapbuddy.bringup.rec.Protocol
import java.nio.ByteBuffer
import java.nio.CharBuffer
import java.nio.charset.CodingErrorAction
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withTimeoutOrNull

/** A byte link to one board's shell. [BoardConnection] is the real one; tests use a fake. */
interface Transport {
    val state: StateFlow<ConnState>
    /** Notification payloads as they arrive; a line can span several. */
    val incoming: Flow<ByteArray>
    val rssi: StateFlow<Int?>
    /** Writes [text] as is; false if it could not be sent (not connected, stack busy). */
    suspend fun write(text: String): Boolean
    fun close()
}

class LinkClosed : Exception("disconnected")
class NoReply(command: String) : Exception("no reply to '$command'")

/**
 * Turns notification payloads into whole, cleaned shell lines ([Protocol.cleanLine]). UTF-8 is
 * decoded as a stream, so a character split across payloads comes out whole. Blank lines and a
 * bare prompt are dropped.
 */
class LineAssembler {
    private val decoder = Charsets.UTF_8.newDecoder()
        .onMalformedInput(CodingErrorAction.REPLACE)
        .onUnmappableCharacter(CodingErrorAction.REPLACE)
    private var leftover = ByteArray(0)
    private val pending = StringBuilder()

    fun feed(bytes: ByteArray): List<String> {
        val input = ByteBuffer.wrap(leftover + bytes)
        val out = CharBuffer.allocate(input.remaining() + 1)
        decoder.decode(input, out, false)
        leftover = ByteArray(input.remaining()).also { input.get(it) }
        out.flip()
        pending.append(out)
        val lines = mutableListOf<String>()
        while (true) {
            val end = pending.indexOf("\n")
            if (end < 0) break
            val line = Protocol.cleanLine(pending.substring(0, end))
            pending.delete(0, end + 1)
            if (line != "" && line != "$ ") lines += line
        }
        return lines
    }

    fun reset() {
        decoder.reset()
        leftover = ByteArray(0)
        pending.clear()
    }
}

/**
 * The board's shell one command at a time, as the web page's BoardLink (bt-web/js/ble.js):
 * [command] sends a line and collects the reply up to the line `isDone` accepts. Every line also
 * goes to [lines], whoever asked for it.
 */
class BoardLink(private val transport: Transport, scope: CoroutineScope) {
    private val _lines = MutableSharedFlow<String>(extraBufferCapacity = 1024)
    val lines: SharedFlow<String> = _lines.asSharedFlow()
    val state: StateFlow<ConnState> = transport.state
    val rssi: StateFlow<Int?> = transport.rssi

    private val queue = Mutex()
    private val assembler = LineAssembler()
    @Volatile private var waiter: Channel<String>? = null
    @Volatile private var settled = false

    init {
        scope.launch(start = CoroutineStart.UNDISPATCHED) {
            transport.incoming.collect { bytes ->
                for (line in assembler.feed(bytes)) {
                    _lines.tryEmit(line)
                    waiter?.trySend(line)
                }
            }
        }
        scope.launch(start = CoroutineStart.UNDISPATCHED) {
            transport.state.collect {
                if (it == ConnState.DISCONNECTED) {
                    assembler.reset()
                    settled = false
                    waiter?.close(LinkClosed())
                }
            }
        }
    }

    /** Suspends until connected, then waits once per connection for the board to enable its shell. */
    suspend fun ready() {
        state.first { it == ConnState.CONNECTED }
        if (!settled) {
            delay(SETTLE_MS)
            settled = true
        }
    }

    /**
     * Sends [text] and returns the reply lines up to and including the one [isDone] accepts.
     * Throws [NoReply] when no line arrives for [quietMs] (or for [quietFor] of the lines so far,
     * if given), [LinkClosed] when the link is or goes down.
     */
    suspend fun command(
        text: String,
        isDone: (String) -> Boolean = Protocol::isRecReply,
        quietMs: Long = 5_000,
        quietFor: ((List<String>) -> Long)? = null,
    ): List<String> = queue.withLock {
        if (state.value != ConnState.CONNECTED) throw LinkClosed()
        val ch = Channel<String>(Channel.UNLIMITED)
        waiter = ch
        try {
            if (!transport.write("$text\r\n")) {
                throw if (state.value != ConnState.CONNECTED) LinkClosed() else NoReply(text)
            }
            val got = mutableListOf<String>()
            do {
                val r = withTimeoutOrNull(quietFor?.invoke(got) ?: quietMs) { ch.receiveCatching() } ?: throw NoReply(text)
                val line = r.getOrNull() ?: throw (r.exceptionOrNull() ?: LinkClosed())
                got += line
            } while (!isDone(line))
            got
        } finally {
            if (waiter === ch) waiter = null
        }
    }

    /** Sends [text] without waiting for a reply (it still reaches [lines]), after any running command. */
    suspend fun send(text: String) {
        queue.withLock { transport.write("$text\r\n") }
    }

    fun close() = transport.close()

    private companion object {
        const val SETTLE_MS = 500L
    }
}
