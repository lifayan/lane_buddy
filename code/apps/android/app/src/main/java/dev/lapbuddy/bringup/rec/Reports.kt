package dev.lapbuddy.bringup.rec

import dev.lapbuddy.bringup.ble.LinkClosed
import java.text.DateFormat
import java.time.Instant
import java.util.Date
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.coroutines.cancellation.CancellationException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock

// The board's saved swim reports (`report list|show|temps|delete|pool`), its clock and temperature: the
// commands, and what a board's "Saved reports" section shows. The same rules and wording as
// code/bt-web/js/reports.js. Line formats are in Protocol.

private const val QUIET_MS = 10_000L
private const val DELETE_QUIET_MS = 60_000L // "delete all" erases sector by sector before it answers
private const val CLOCK_QUIET_MS = 3_000L
private const val RETRIES = 20
private const val IN_PROGRESS = "in progress"
private val NUMBER = Regex("^[0-9]+(\\.[0-9]+)?$")
private val NOT_KNOWN = Regex("command not found|unknown parameter|wrong parameter") // older firmware's shell
private const val HELP_QUIET_MS = 500L // older firmware answers `report temps` with report's help text: give up soon after it

/** `report list`: [full] when no new swim can be saved. */
data class ReportList(val reports: List<ReportListLine.Report>, val full: Boolean)

/** `report show <n>`: its list line, its temperatures and the report as `swim report` gives it;
 *  then its [readings] from `report temps <n>`, null for firmware without the command. */
data class OpenedReport(
    val info: ReportListLine.Report,
    val temp: ReportTemps,
    val report: SwimReport,
    val readings: List<TempReading>? = null,
)

/* The reply lines up to the one isLast accepts, or the board's `report: error` thrown. */
private suspend fun ask(shell: SwimShell, text: String, quiet: Long = QUIET_MS, isLast: (String) -> Boolean): List<String> =
    ask(shell, text, { quiet }, isLast)

private suspend fun ask(shell: SwimShell, text: String, quiet: (List<String>) -> Long, isLast: (String) -> Boolean): List<String> {
    val lines = shell.command(text, { isLast(it) || Protocol.parseReportReply(it) is ReportReply.Error }, quiet)
    (Protocol.parseReportReply(lines.last()) as? ReportReply.Error)?.let { throw Exception(it.reason) }
    return lines
}

suspend fun readReportList(shell: SwimShell): ReportList {
    val got = ask(shell, "report list") { Protocol.parseReportListLine(it) is ReportListLine.End }
        .mapNotNull(Protocol::parseReportListLine)
    val reports = got.filterIsInstance<ReportListLine.Report>()
    val end = got.last() as ReportListLine.End
    if (reports.size != end.count) throw Exception("the list arrived incomplete, refresh it again")
    return ReportList(reports, end.full)
}

suspend fun readSavedReport(shell: SwimShell, number: Int): OpenedReport {
    val lines = ask(shell, "report show $number") { Protocol.parseSwimLine(it) is SwimLine.End }
    val info = lines.firstNotNullOfOrNull { line ->
        (Protocol.parseReportListLine(line) as? ReportListLine.Report)?.takeIf { it.number == number }
    }
    val temp = lines.firstNotNullOfOrNull(Protocol::parseReportTempLine)
    val report = collectReport(lines)
    if (info == null || temp == null || report == null) throw Exception("the report arrived incomplete, open it again")
    return OpenedReport(info, temp, report)
}

/** The readings from `report temps <n>`; null on any failure, firmware without the command
 *  included: the report opens without them. */
suspend fun readReportTemps(shell: SwimShell, number: Int): List<TempReading>? = try {
    collectReportTemps(ask(shell, "report temps $number", { got -> if (got.any { it.trim() == "Subcommands:" }) HELP_QUIET_MS else QUIET_MS }) { Protocol.parseReportTempsLine(it) is TempsLine.End || NOT_KNOWN.containsMatchIn(it) })
} catch (e: CancellationException) {
    throw e
} catch (_: Exception) {
    null
}

suspend fun deleteReport(shell: SwimShell, number: Int) {
    ask(shell, "report delete $number", DELETE_QUIET_MS) { Protocol.parseReportReply(it) is ReportReply.Deleted }
}

/** Deletes every report that is not being recorded. */
suspend fun deleteAllReports(shell: SwimShell) {
    ask(shell, "report delete all", DELETE_QUIET_MS) { Protocol.parseReportReply(it) == ReportReply.DeletedAll }
}

/** Sets a saved report's pool ("" forgets it); returns the metres the board holds. */
suspend fun setReportPool(shell: SwimShell, number: Int, text: String): Double? {
    val value = text.trim()
    if (value.isNotEmpty() && !NUMBER.matches(value)) throw Exception("the pool length must be a number of metres")
    val lines = ask(shell, "report pool $number ${value.ifEmpty { "off" }}") {
        Protocol.parseReportReply(it) is ReportReply.Pool
    }
    return (Protocol.parseReportReply(lines.last()) as ReportReply.Pool).metres
}

/** Sets the board's clock to [now], in ms since 1970. */
suspend fun setClock(shell: SwimShell, now: Long) {
    val lines = shell.command("clock set ${now / 1000}", { Protocol.parseClockLine(it) != null }, { CLOCK_QUIET_MS })
    Protocol.parseClockLine(lines.last())?.error?.let { throw Exception(it) }
}

/** `temp`; null for firmware without the command. */
suspend fun readTemp(shell: SwimShell): Temps? {
    val lines = shell.command("temp", { Protocol.parseTempLine(it) != null || it.startsWith("temp: ") }, { CLOCK_QUIET_MS })
    return Protocol.parseTempLine(lines.last())
}

/* ---------- texts ---------- */

private fun degrees(c: Double?) = if (c == null) "?" else oneDecimal(c)

/** The live temperature while recording. */
fun liveTempText(t: Temps): String = "Temperature: IMU ${degrees(t.imu)} °C, chip ${degrees(t.chip)} °C"

/** A saved report's temperatures. */
fun tempText(t: ReportTemps): String {
    fun sensor(name: String, s: SensorTemp) =
        "$name ${degrees(s.median)} °C (start ${degrees(s.start)}, end ${degrees(s.end)})"
    val parts = listOfNotNull(t.imu?.let { sensor("IMU", it) }, t.chip?.let { sensor("Chip", it) })
    return if (parts.isEmpty()) "No temperatures saved." else parts.joinToString(" · ") + "."
}

/** A report's start in local time. */
fun whenText(time: String?): String {
    if (time == null) return "time unknown"
    val at = runCatching { Instant.parse(time).toEpochMilli() }.getOrNull() ?: return time
    return DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(Date(at))
}

/* ---------- the section ---------- */

/** What one board's saved reports section shows. */
data class ReportsState(
    /** The last complete list, null until one is read. */
    val reports: List<ReportListLine.Report>? = null,
    val full: Boolean = false,
    /** What the last `swim report` said about saving. */
    val saving: SaveState? = null,
    val opened: OpenedReport? = null,
    /** The report that changed while being read, to offer a reload of. */
    val changed: Int? = null,
    /** A command is queued or running. */
    val busy: Boolean = false,
    val note: String = "",
    val error: String? = null,
    /** Download report is waiting for the opened report's readings. */
    val preparing: Boolean = false,
) {
    val warning: String?
        get() = when {
            full || saving == SaveState.FULL -> "Report storage full — delete some reports"
            saving == SaveState.ERROR -> "Report not saved (storage error)"
            else -> null
        }
}

/**
 * One board's saved reports, kept for as long as its session. [run] starts a block on the current
 * connection (null when not connected), so it ends with it; commands go one task at a time.
 */
class BoardReports(
    private val run: (suspend (SwimShell) -> Unit) -> Job?,
    private val recording: () -> Boolean,
    private val retryMs: Long,
) {
    private val _state = MutableStateFlow(ReportsState())
    val state: StateFlow<ReportsState> = _state.asStateFlow()
    private val queue = Mutex()
    private var pending = 0
    private var retry: Job? = null
    private var retries = 0
    /* The report the user has open or is opening, set by open and cleared by close: a read that
     * finishes later (a pool save's re-read after Back) shows only this one. */
    private var wanted: Int? = null
    /* The opened report's `report temps`, while on its way. */
    @Volatile private var reading: CompletableDeferred<Unit>? = null
    private val downloading = AtomicBoolean(false)

    fun setSaving(saving: SaveState?) = _state.update { it.copy(saving = saving) }

    /** Closes the opened report. */
    fun close() {
        wanted = null
        _state.update { it.copy(opened = null, changed = null) }
    }

    /** The opened report once its readings are in: a CSV built before would look like one from
     *  firmware without them. At once when none are on their way. */
    suspend fun forDownload(): OpenedReport? {
        val number = _state.value.opened?.info?.number
        reading?.await()
        return _state.value.opened?.takeIf { it.info.number == number }
    }

    /** Download report for the opened report [number]: [save] gets it once its readings are in,
     *  [ReportsState.preparing] while it waits. False, with nothing saved, when the report was
     *  closed or switched meanwhile, or another Download was already under way (a second tap). */
    suspend fun download(number: Int, save: suspend (OpenedReport) -> Unit): Boolean {
        if (!downloading.compareAndSet(false, true)) return false
        try {
            if (reading != null) _state.update { it.copy(preparing = true) }
            val opened = forDownload()?.takeIf { it.info.number == number } ?: return false
            save(opened)
            return true
        } finally {
            _state.update { it.copy(preparing = false) }
            downloading.set(false)
        }
    }

    fun load(): Job? {
        retry?.cancel() // only ever the wait, not a command
        retry = null
        return task { shell -> reload(shell) }
    }

    fun open(number: Int): Job? {
        wanted = number
        return task { shell ->
            _state.update { it.copy(note = "Reading report $number…", changed = null) }
            guard(OPEN_FAILED) { fetchReport(shell, number) }
        }
    }

    fun delete(number: Int): Job? = task { shell ->
        if (!guard("Could not delete the report") { deleteReport(shell, number) }) return@task
        if (_state.value.opened?.info?.number == number) close()
        // a reload offered for it goes too, also when the list cannot be read again
        _state.update { s -> if (s.changed == number) s.copy(changed = null) else s }
        reload(shell, "Report $number deleted; could not reload the list")
    }

    fun deleteAll(): Job? = task { shell ->
        _state.update { it.copy(note = "Deleting…") }
        if (guard("Could not delete the reports") { deleteAllReports(shell) }) {
            close()
            reload(shell, "Reports deleted; could not reload the list")
        } else {
            reload(shell) // some may be gone even when it failed
        }
    }

    /** Sets the opened report's pool length. The report shows the new one once it is read again
     *  with its distances; until then (or if that fails) the tile and field keep the old one. */
    fun setPool(text: String): Job? {
        val number = _state.value.opened?.info?.number ?: return null
        return task { shell ->
            if (!guard("Could not set the pool length") { setReportPool(shell, number, text) }) return@task
            // the distances changed; if they could not be read, the report is offered for a reload
            if (!guard("Pool length saved; could not reload the report") { fetchReport(shell, number) } && wanted == number) {
                _state.update { it.copy(changed = number) }
            }
            reload(shell, "Pool length saved; could not reload the list")
        }
    }

    private fun task(block: suspend (SwimShell) -> Unit): Job? = run { shell ->
        pending++
        _state.update { it.copy(busy = true) }
        try {
            queue.withLock {
                _state.update { it.copy(error = null) }
                block(shell)
                _state.update { it.copy(note = "") }
            }
        } finally {
            if (--pending == 0) _state.update { it.copy(busy = false, note = "") }
        }
    }

    /* Runs [block]; false if it failed. The first failure of a task is the one shown; a lost link
     * is the card's business. */
    private suspend fun guard(failed: String, block: suspend () -> Unit): Boolean = try {
        block()
        true
    } catch (e: CancellationException) {
        throw e
    } catch (_: LinkClosed) {
        false
    } catch (e: Exception) {
        _state.update { it.copy(error = it.error ?: "$failed: ${e.message}.") }
        false
    }

    private suspend fun fetchReport(shell: SwimShell, number: Int) {
        try {
            val opened = readSavedReport(shell, number)
            if (wanted != number) return
            // shown now; the readings follow (a re-read keeps the ones it had until then)
            _state.update { s ->
                val had = s.opened?.takeIf { it.info.number == number }?.readings
                s.copy(opened = opened.copy(readings = had), changed = null)
            }
            val done = CompletableDeferred<Unit>()
            reading = done
            try {
                val readings = readReportTemps(shell, number)
                if (wanted == number && readings != null) { // a failed re-read keeps the readings shown
                    _state.update { s -> s.copy(opened = s.opened?.takeIf { it.info.number == number }?.copy(readings = readings) ?: s.opened) }
                }
            } finally {
                done.complete(Unit)
                if (reading === done) reading = null
            }
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            if (wanted != number) return // closed meanwhile: its error is not the list's
            if (e.message.orEmpty().startsWith("report changed")) _state.update { it.copy(changed = number) }
            throw e
        }
    }

    /* The list, then what follows from it; [failed] starts the error if it cannot be read. */
    private suspend fun reload(shell: SwimShell, failed: String = "Could not read the saved reports") {
        guard(failed) {
            val list = readReportList(shell)
            val opened = _state.value.opened
            val listed = list.reports.find { it.number == opened?.info?.number }
            _state.update {
                it.copy(
                    reports = list.reports,
                    full = list.full,
                    // there is room again
                    saving = if (!list.full && (it.saving == SaveState.FULL || it.saving == SaveState.ERROR)) null else it.saving,
                    // deleted: nothing to reload
                    changed = it.changed?.takeIf { n -> list.reports.any { r -> r.number == n } },
                )
            }
            if (opened != null && listed == null) close()
            // opened while it was being written: read it again now that it is whole
            if (opened?.info?.status == IN_PROGRESS && listed != null && listed.status != IN_PROGRESS) {
                guard(OPEN_FAILED) { fetchReport(shell, listed.number) }
            }
            // a swim just stopped is "in progress" until the board has settled it
            if (list.reports.none { it.status == IN_PROGRESS }) {
                retries = 0
            } else if (!recording() && retries++ < RETRIES) {
                retry?.cancel()
                retry = run {
                    delay(retryMs)
                    retry = null
                    load()
                }
            }
        }
    }

    private companion object {
        const val OPEN_FAILED = "Could not open the report"
    }
}
