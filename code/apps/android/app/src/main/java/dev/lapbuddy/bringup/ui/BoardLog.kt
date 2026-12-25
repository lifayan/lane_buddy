package dev.lapbuddy.bringup.ui

import dev.lapbuddy.bringup.shell.CheckResult
import dev.lapbuddy.bringup.shell.ShellEvent
import dev.lapbuddy.bringup.shell.ShellParser
import dev.lapbuddy.bringup.shell.Summary

/** What the board screen shows, built from the board's shell output. Not thread-safe. */
class BoardLog(private val maxConsole: Int = 500) {
    private val parser = ShellParser()
    private val _results = mutableListOf<CheckResult>()
    private val _console = ArrayDeque<String>()

    val results: List<CheckResult> get() = _results.toList()
    var summary: Summary? = null
        private set
    var checks: List<String> = emptyList()
        private set
    val console: List<String> get() = _console.toList()
    /** Lines ever added to the console; unlike console.size it still grows once the cap is hit. */
    var linesLogged = 0
        private set

    fun clearResults() {
        _results.clear()
        summary = null
    }

    fun sent(command: String) = log("> $command")

    /** One whole, cleaned line from the board (from BoardLink). */
    fun line(text: String) = received("$text\n")

    fun received(chunk: String) {
        for (event in parser.feed(chunk)) {
            when (event) {
                is ShellEvent.Result -> {
                    val r = event.result
                    val i = _results.indexOfFirst { it.name == r.name }
                    if (i >= 0) _results[i] = r else _results.add(r)
                    log("[${r.tag}] ${r.name.padEnd(8)} ${r.detail}")
                }
                is ShellEvent.SummaryLine -> {
                    summary = event.summary
                    log(event.summary.toLine())
                }
                is ShellEvent.CheckList -> {
                    checks = event.names
                    log("checks: " + event.names.joinToString(" "))
                }
                is ShellEvent.Text -> log(event.line)
            }
        }
    }

    private fun log(line: String) {
        _console.addLast(line)
        linesLogged++
        while (_console.size > maxConsole) _console.removeFirst()
    }
}

/** Same wording as the firmware's summary line; skipped and waiting only when non-zero. */
fun Summary.toLine(): String = buildString {
    append("$passed passed, $failed failed")
    if (skipped > 0) append(", $skipped skipped")
    if (waiting > 0) append(", $waiting waiting")
}
