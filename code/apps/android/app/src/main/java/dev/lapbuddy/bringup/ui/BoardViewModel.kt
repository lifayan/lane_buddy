package dev.lapbuddy.bringup.ui

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import dev.lapbuddy.bringup.ble.BoardConnection
import dev.lapbuddy.bringup.ble.ConnState
import dev.lapbuddy.bringup.shell.CheckResult
import dev.lapbuddy.bringup.shell.Summary
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch

/**
 * One board session: owns the connection, sends shell commands and keeps what came back.
 * Everything runs on the main thread (viewModelScope), so [log] needs no lock. Results stay
 * after a disconnect until the next run.
 */
class BoardViewModel(private val conn: BoardConnection) : ViewModel() {
    private val log = BoardLog()

    private val _results = MutableStateFlow<List<CheckResult>>(emptyList())
    val results: StateFlow<List<CheckResult>> = _results.asStateFlow()
    private val _summary = MutableStateFlow<Summary?>(null)
    val summary: StateFlow<Summary?> = _summary.asStateFlow()
    private val _checks = MutableStateFlow<List<String>>(emptyList())
    val checks: StateFlow<List<String>> = _checks.asStateFlow()
    private val _console = MutableStateFlow<List<String>>(emptyList())
    val console: StateFlow<List<String>> = _console.asStateFlow()
    private val _consoleCount = MutableStateFlow(0)
    /** Grows with every console line, even after the 500-line cap; drives auto-scroll. */
    val consoleCount: StateFlow<Int> = _consoleCount.asStateFlow()

    val state: StateFlow<ConnState> = conn.state
    val rssi: StateFlow<Int?> = conn.rssi

    init {
        // Subscribe before anything is sent: incoming has no replay.
        viewModelScope.launch { conn.incoming.collect { update { received(it.toString(Charsets.UTF_8)) } } }
        viewModelScope.launch {
            conn.state.first { it == ConnState.CONNECTED }
            send("test") // the reply's check list fills the chips
        }
    }

    fun runAll() {
        update { clearResults() }
        send("test all")
    }

    fun run(name: String) = send("test $name")

    fun sendRaw(text: String) {
        if (text.isNotBlank()) send(text.trim())
    }

    fun disconnect() = conn.close()

    private fun send(command: String) {
        if (state.value != ConnState.CONNECTED) return
        update { sent(command) }
        viewModelScope.launch { conn.write("$command\r\n") }
    }

    private inline fun update(change: BoardLog.() -> Unit) {
        log.change()
        _results.value = log.results
        _summary.value = log.summary
        _checks.value = log.checks
        _console.value = log.console
        _consoleCount.value = log.linesLogged
    }

    override fun onCleared() = conn.close()
}
