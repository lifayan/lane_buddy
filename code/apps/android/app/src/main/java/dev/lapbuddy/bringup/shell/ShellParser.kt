package dev.lapbuddy.bringup.shell

/** Status tag at the start of a check's result line, e.g. `[PASS]`. */
enum class Tag { PASS, FAIL, SKIP, WAIT }

data class CheckResult(val tag: Tag, val name: String, val detail: String)

data class Summary(val passed: Int, val failed: Int, val skipped: Int, val waiting: Int)

/** One meaningful line of bring-up shell output. */
sealed interface ShellEvent {
    data class Result(val result: CheckResult) : ShellEvent
    data class SummaryLine(val summary: Summary) : ShellEvent
    data class CheckList(val names: List<String>) : ShellEvent
    /** Any other non-blank line, after cleaning (the header, command echo, errors). */
    data class Text(val line: String) : ShellEvent
}

/**
 * Turns the board's shell output into [ShellEvent]s. Text arrives over BLE in chunks that can
 * end mid-line, so an unfinished line is kept until its newline arrives.
 */
class ShellParser {
    private val pending = StringBuilder()

    fun feed(chunk: String): List<ShellEvent> {
        pending.append(chunk)
        val events = mutableListOf<ShellEvent>()
        while (true) {
            val end = pending.indexOf("\n")
            if (end < 0) break
            val raw = pending.substring(0, end)
            pending.delete(0, end + 1)
            parseLine(clean(raw))?.let(events::add)
        }
        return events
    }

    private fun clean(raw: String): String =
        raw.replace(ANSI, "").replace("\r", "").replaceFirst(PROMPT, "")

    private fun parseLine(line: String): ShellEvent? {
        if (line.isBlank()) return null
        RESULT.matchEntire(line)?.let { m ->
            val (tag, name, detail) = m.destructured
            return ShellEvent.Result(CheckResult(Tag.valueOf(tag), name, detail))
        }
        SUMMARY.matchEntire(line)?.let { m ->
            val g = m.groupValues
            return ShellEvent.SummaryLine(
                Summary(g[1].toInt(), g[2].toInt(), g[3].toIntOrNull() ?: 0, g[4].toIntOrNull() ?: 0)
            )
        }
        CHECKS.matchEntire(line)?.let { m ->
            return ShellEvent.CheckList(m.groupValues[1].split(' ').filter { it.isNotEmpty() })
        }
        return ShellEvent.Text(line)
    }

    private companion object {
        val ANSI = Regex("\u001B\\[[0-9;]*[A-Za-z]")
        val PROMPT = Regex("^[\\w.-]+:~\\$ ?")
        val RESULT = Regex("^\\[(PASS|FAIL|SKIP|WAIT)] (\\S+) +(.*)$")
        val SUMMARY = Regex("^(\\d+) passed, (\\d+) failed(?:, (\\d+) skipped)?(?:, (\\d+) waiting)?$")
        val CHECKS = Regex("^checks: (.+)$")
    }
}
