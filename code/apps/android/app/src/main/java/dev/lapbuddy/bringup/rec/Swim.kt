package dev.lapbuddy.bringup.rec

import java.util.Locale
import kotlin.coroutines.cancellation.CancellationException
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update

// The board's `swim` shell commands: the report, collected up to its `swim end` line, the pool
// length and the rest threshold. The same rules and wording as code/bt-web/js/swim.js and the report card in board.js.
// Line formats are in Protocol.parseSwimLine and parseSwimRest.

/** One command at a time to a board's shell, as BoardLink.command; [quietMs] is how long the
 *  board may stay silent after the lines so far. */
fun interface SwimShell {
    suspend fun command(text: String, isDone: (String) -> Boolean, quietMs: (List<String>) -> Long): List<String>
}

/** A complete `swim report`. */
data class SwimReport(
    val position: String,
    val pool: Double?,
    val lengths: List<SwimLine.Length>,
    val end: SwimLine.End,
    /** What `swim report` said about saving the swim, null without that line. */
    val saving: SwimSaving? = null,
)

/* "swim: error, <reason>", or the shell's own reply from firmware without the command. */
private val FAILED = Regex("^swim: (?:error, (.*)|(command not found))$")
private val RECOMPUTING = Regex("^swim: recomputing ([0-9]+) samples$")
private val NUMBER = Regex("^[0-9]+(\\.[0-9]+)?$")
private const val QUIET_MS = 5_000L

/** How long the report may stay silent. A recompute from the flash prints nothing between its
 *  first line and its last and can take minutes; a lost link ends the wait by itself. */
fun swimQuiet(lines: List<String>): Long =
    if (RECOMPUTING.matches(lines.lastOrNull() ?: "")) 600_000 else 10_000

/* The reply lines, or the board's error thrown. */
private suspend fun ask(
    shell: SwimShell,
    text: String,
    isLast: (String) -> Boolean,
    quiet: (List<String>) -> Long = { QUIET_MS },
): List<String> {
    val lines = shell.command(text, { isLast(it) || FAILED.matches(it) }, quiet)
    FAILED.find(lines.last())?.let { throw Exception(it.groups[1]?.value ?: it.groups[2]!!.value) }
    return lines
}

/** The report in these lines (they end at `swim end`), null when some are missing. */
fun collectReport(lines: List<String>): SwimReport? {
    val got = lines.mapNotNull(Protocol::parseSwimLine)
    val position = got.filterIsInstance<SwimLine.Position>().firstOrNull() ?: return null
    val pool = got.filterIsInstance<SwimLine.Pool>().firstOrNull() ?: return null
    val lengths = got.filterIsInstance<SwimLine.Length>()
    val end = got.lastOrNull() as? SwimLine.End ?: return null
    if (lengths.size != end.lengths || lengths.withIndex().any { (i, l) -> l.n != i + 1 }) return null
    return SwimReport(position.position, pool.metres, lengths, end, lines.firstNotNullOfOrNull(Protocol::parseSwimSaving))
}

/** `swim report`. Throws on a `swim: error` line, on silence before `swim end`, and when lines are
 *  missing. */
suspend fun readSwimReport(shell: SwimShell): SwimReport {
    val lines = ask(shell, "swim report", { Protocol.parseSwimLine(it) is SwimLine.End }, ::swimQuiet)
    return collectReport(lines) ?: throw Exception("the report arrived incomplete, refresh again")
}

/* The command that asks a setting, or with [text] sets it first ("" sends [empty]). */
private fun setting(command: String, text: String?, empty: String, notANumber: String): String {
    val value = text?.trim() ?: return command
    if (value.isNotEmpty() && !NUMBER.matches(value)) throw Exception(notANumber)
    return "$command ${value.ifEmpty { empty }}"
}

/** Asks the board's pool length, or with [text] sets it first ("" forgets it). Returns the metres
 *  the board holds, null when unset. */
suspend fun swimPool(shell: SwimShell, text: String? = null): Double? {
    val command = setting("swim pool", text, "off", "the pool length must be a number of metres")
    val lines = ask(shell, command, { Protocol.parseSwimLine(it) is SwimLine.Pool })
    return (Protocol.parseSwimLine(lines.last()) as SwimLine.Pool).metres
}

/** As [swimPool] for the rest threshold, in seconds; "" puts back the board's default. */
suspend fun swimRest(shell: SwimShell, text: String? = null): Double {
    val command = setting("swim rest", text, "default", "the rest time must be a number of seconds")
    val lines = ask(shell, command, { Protocol.parseSwimRest(it) != null })
    return Protocol.parseSwimRest(lines.last())!!
}

/** What one board's report section shows. */
data class SwimState(
    /** A report is being collected. */
    val busy: Boolean = false,
    /** The last complete report; a failed refresh keeps it. */
    val report: SwimReport? = null,
    /** When [report] was read, in ms since the epoch. */
    val readAt: Long = 0,
    /** The pool length the board last gave, in metres. */
    val pool: Double? = null,
    /** The rest threshold the board last gave, in seconds. */
    val rest: Double? = null,
    val note: String = "",
    val error: String? = null,
)

/** One board's report, pool length and rest threshold, kept for as long as its session. */
class BoardSwim(private val now: () -> Long = System::currentTimeMillis) {
    private val _state = MutableStateFlow(SwimState())
    val state: StateFlow<SwimState> = _state.asStateFlow()

    /** Every line from the board: a recompute is noted while the report is being collected. */
    fun onLine(line: String) {
        if (!_state.value.busy) return
        val n = RECOMPUTING.find(line)?.groupValues?.get(1)?.toLongOrNull() ?: return
        _state.update {
            it.copy(note = "The board is working through ${String.format(Locale.US, "%,d", n)} recorded samples. This can take a while.")
        }
    }

    /** Reads `swim report` and returns it. On any failure the previous report stays (null). */
    suspend fun refresh(shell: SwimShell): SwimReport? {
        _state.update { it.copy(busy = true, note = "Reading the report…", error = null) }
        try {
            val report = readSwimReport(shell)
            _state.update { it.copy(report = report, readAt = now(), pool = report.pool, note = "") }
            return report
        } catch (e: CancellationException) {
            _state.update { it.copy(note = previous(it)) }
            throw e
        } catch (e: Exception) {
            _state.update { it.copy(error = "No new report: ${e.message}.", note = previous(it)) }
        } finally {
            _state.update { it.copy(busy = false) }
        }
        return null
    }

    private fun previous(s: SwimState) = if (s.report != null) "The table shows the previous report." else ""

    /** Reads the pool length; firmware without the command or a lost link changes nothing
     *  (Refresh says which). */
    suspend fun readPool(shell: SwimShell) {
        try {
            val metres = swimPool(shell)
            _state.update { it.copy(pool = metres) }
        } catch (e: CancellationException) {
            throw e
        } catch (_: Exception) {
        }
    }

    /** Stores the pool length ("" forgets it). A refused value leaves [SwimState.pool] as it was. */
    suspend fun setPool(shell: SwimShell, text: String) {
        _state.update { it.copy(note = "", error = null) }
        try {
            val metres = swimPool(shell, text)
            val done = if (metres == null) "cleared" else "saved"
            _state.update { it.copy(pool = metres, note = "Pool length $done. Refresh to update distances.") }
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            _state.update { it.copy(error = "Could not set the pool length: ${e.message}.") }
        }
    }

    /** As [readPool]. */
    suspend fun readRest(shell: SwimShell) {
        try {
            val seconds = swimRest(shell)
            _state.update { it.copy(rest = seconds) }
        } catch (e: CancellationException) {
            throw e
        } catch (_: Exception) {
        }
    }

    /** Stores the rest threshold ("" is the default). A refused value leaves [SwimState.rest] as
     *  it was. */
    suspend fun setRest(shell: SwimShell, text: String) {
        _state.update { it.copy(note = "", error = null) }
        try {
            val seconds = swimRest(shell, text)
            _state.update { it.copy(rest = seconds, note = "Rest time saved. It applies from the next recording, and to a stored swim if the board restarts.") }
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            _state.update { it.copy(error = "Could not set the rest time: ${e.message}.") }
        }
    }
}

/* ---------- what the section says ---------- */

/** 50.0 → "50", 6666.6 → "6,666.6"; without [grouped], as in the pool field and the table. */
fun metresText(m: Double, grouped: Boolean = false): String =
    String.format(Locale.US, if (grouped) "%,.1f" else "%.1f", m).removeSuffix(".0")

fun positionText(report: SwimReport?): String = when (report?.position) {
    null -> "Position: –"
    "?" -> "Position not detected yet"
    else -> "Position: ${report.position}"
}

/** The totals and warnings above the table; [readAt], when given, is the time of day it was read. A head
 *  [position] adds that head counting is not tuned yet. */
fun swimSummary(end: SwimLine.End, readAt: String?, position: String? = null): String {
    var text = "${end.lengths} ${if (end.lengths == 1) "length" else "lengths"}, ${end.full} full"
    end.metres?.let { text += ", ${metresText(it, grouped = true)} m" }
    text += if (readAt != null) ", read at $readAt." else "."
    if (end.dropped > 0) text += " ${String.format(Locale.US, "%,d", end.dropped)} samples dropped."
    if (end.truncated) text += " The report is truncated: some lengths may be missing or wrong."
    if (position == "head") text += " Head position: experimental, counts may be off."
    return text
}

/** A column of the table; [width] is in dp. */
class SwimColumn(val title: String, val width: Int, val value: (SwimLine.Length) -> String)

/** The table's columns; breaths are counted by a head board only. */
fun swimColumns(position: String): List<SwimColumn> = listOfNotNull(
    SwimColumn("Length", 60) { "${it.n}" },
    SwimColumn("Set", 40) { "${it.set}" },
    SwimColumn("Stroke", 96) { it.stroke },
    SwimColumn("Time", 68) { String.format(Locale.US, "%.1f s", it.secs) },
    SwimColumn("Strokes", 64) { "${it.strokes}" },
    SwimColumn("Full/part", 72) { if (it.full) "full" else "part" },
    SwimColumn("Stops", 48) { "${it.stops}" },
    if (position == "head") SwimColumn("Breaths", 68) { it.breaths?.toString() ?: "–" } else null,
    SwimColumn("Distance", 72) { l -> l.metres?.let { "${metresText(it)} m" } ?: "–" },
)
