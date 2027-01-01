package dev.lapbuddy.bringup.rec

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch

/**
 * Every board the app has connected, in connect order, with Start all / Stop all and the shared
 * rate. Lives as long as the app (see LapbuddyApp), so switching tabs keeps the connections.
 * As app.js in code/bt-web. Call it from the main thread, like the sessions it holds; [scope] is
 * the app's main-thread scope.
 */
class BoardHub(
    private val newSession: (name: String, address: String) -> BoardSession,
    val labels: Labels,
    private val scope: CoroutineScope,
) {
    private val _sessions = MutableStateFlow<List<BoardSession>>(emptyList())
    val sessions: StateFlow<List<BoardSession>> = _sessions.asStateFlow()
    private val _rate = MutableStateFlow(DEFAULT_RATE)
    val rate: StateFlow<Int> = _rate.asStateFlow()
    private val _groupBusy = MutableStateFlow(false)
    val groupBusy: StateFlow<Boolean> = _groupBusy.asStateFlow()

    /** The rate for the next start; ignored while any board records. */
    fun setRate(hz: Int) {
        if (_sessions.value.none { it.recording }) _rate.value = hz
    }

    /** Connects a board; a board already listed reuses its session (and reconnects it if needed). */
    fun add(name: String, address: String): BoardSession {
        _sessions.value.find { it.address == address }?.let {
            if (!it.connected) it.open()
            return it
        }
        val s = newSession(name, address)
        s.labels = labels
        _sessions.value = _sessions.value + s
        s.open()
        return s
    }

    fun remove(session: BoardSession) {
        session.close()
        _sessions.value = _sessions.value - session
    }

    /** "XIAO-F89D (Alice)", or the name alone without a label. */
    fun title(s: BoardSession): String = s.label.let { if (it.isBlank()) s.name else "${s.name} ($it)" }

    /** Runs a board action for as long as the app lives, so leaving a screen or turning the phone
     *  does not cut it off halfway (a start sent but never refreshed). */
    fun launch(block: suspend () -> Unit): Job = scope.launch { block() }

    fun setVisible(visible: Boolean) = _sessions.value.forEach { it.setVisible(visible) }

    /**
     * Starts every connected board that is not recording, all at once. Boards that are full are
     * asked about once, together, through [askHeld], naming the recording each would delete;
     * declining starts only the others. A board whose list can't be read is not forced: its card
     * says why.
     */
    suspend fun startAll(askHeld: suspend (question: String) -> Boolean) {
        val connected = _sessions.value.filter { it.connected }
        val boards = connected.map { Board(it.address, title(it), it.recording, it.busy) }
        val targets = StartAll.targets(boards).map { b -> connected.first { it.address == b.id } }
        if (targets.isEmpty()) return
        _groupBusy.value = true
        try {
            val replies = sendAll(targets, force = false)
            val final = replies.toMutableList()
            val full = StartAll.held(StartAll.targets(boards), replies).map { b -> targets.first { it.address == b.id } }
            val choices = coroutineScope { full.map { s -> async { s.forceChoice() } }.awaitAll() }
            val held = mutableListOf<BoardSession>()
            val victims = mutableListOf<Recording?>()
            full.forEachIndexed { k, s ->
                when (val c = choices[k]) {
                    is ForceChoice.Refuse -> final[targets.indexOf(s)] = StartReply(c.error)
                    is ForceChoice.Delete -> {
                        held += s
                        victims += c.victim
                    }
                }
            }
            if (held.isNotEmpty()) {
                val again = askHeld(startAllPrompt(held.mapIndexed { i, s -> HeldBoard(title(s), victims[i]) }))
                val forced = if (again) sendAll(held, force = true) else emptyList()
                held.forEachIndexed { i, s ->
                    val at = targets.indexOf(s)
                    if (again) {
                        final[at] = forced[i]
                    } else {
                        final[at] = StartReply(null)
                        s.showError(
                            if (s.card.value.recList is ListState.Shown) "Not started: storage full."
                            else "Not started: its last recording was not downloaded.",
                        )
                    }
                }
            }
            targets.forEachIndexed { i, s -> final[i].error?.let { s.showError("Could not start: $it.") } }
        } finally {
            _groupBusy.value = false
        }
    }

    /** `rec start` on every board in [list] at the same moment. */
    private suspend fun sendAll(list: List<BoardSession>, force: Boolean): List<StartReply> = coroutineScope {
        list.map { s ->
            async {
                var reply = StartReply(null)
                s.action { reply = StartReply(s.sendStart(force)) } ?: run {
                    reply = StartReply(s.card.value.error ?: "no reply")
                }
                reply
            }
        }.awaitAll()
    }

    suspend fun stopAll() {
        _groupBusy.value = true
        try {
            coroutineScope {
                _sessions.value.filter { it.recording }.map { s -> async { s.action { s.stop() } } }.awaitAll()
            }
        } finally {
            _groupBusy.value = false
        }
    }

    companion object {
        const val DEFAULT_RATE = 104
        val RATES = listOf(104, 52)
    }
}
