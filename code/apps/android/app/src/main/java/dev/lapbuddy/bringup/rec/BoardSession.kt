package dev.lapbuddy.bringup.rec

import dev.lapbuddy.bringup.ble.BoardLink
import dev.lapbuddy.bringup.ble.ConnState
import dev.lapbuddy.bringup.ble.Transport
import dev.lapbuddy.bringup.shell.CheckResult
import dev.lapbuddy.bringup.shell.Summary
import dev.lapbuddy.bringup.ui.BoardLog
import kotlin.coroutines.cancellation.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.isActive
import kotlinx.coroutines.job
import kotlinx.coroutines.launch

/** What one board's card shows. */
data class CardState(
    val conn: ConnState = ConnState.DISCONNECTED,
    val status: RecStatus? = null,
    val battery: Battery? = null,
    /** "Firmware 0.0.1" while connected, once the board has answered `version`. */
    val firmware: String? = null,
    /** The label the board last gave ("" for none), null until it has; [BoardSession.label] shows it. */
    val boardLabel: String? = null,
    /** Bumps when the phone's copy of the label changes, so the card redraws. */
    val labelEdits: Int = 0,
    val busy: Boolean = false,
    val error: String? = null,
    val linkText: String? = null,
    /** Bumps whenever [BoardSession.live] changes, so the charts redraw. */
    val liveTick: Int = 0,
    /** The temperatures while connected, else null. */
    val temps: Temps? = null,
    /** The board's recordings (`rec list`), shown on firmware that keeps several. */
    val recList: ListState = ListState.Unknown,
)

/** What the console shows for one board (as the old single-board screen did). */
data class BoardLogView(
    val results: List<CheckResult> = emptyList(),
    val summary: Summary? = null,
    val checks: List<String> = emptyList(),
    val console: List<String> = emptyList(),
    /** Grows with every console line, even after the 500-line cap; drives auto-scroll. */
    val count: Int = 0,
)

sealed interface StartResult {
    data object Started : StartResult
    /** Storage is full (or, on older firmware, its one recording was not downloaded);
     *  start(force = true) deletes [victim], null on older firmware. */
    data class NeedsForce(val victim: Recording?) : StartResult
    data class Failed(val message: String) : StartResult
}

/**
 * One board: its link, recording status, live samples, battery, actions and console. A port of
 * BoardSession in code/bt-web/js/board.js without the download. Run every call on [scope]'s
 * thread (the main thread in the app); [connect] makes a fresh link for each (re)connection.
 */
class BoardSession(
    val name: String,
    val address: String,
    private val connect: () -> Transport,
    private val scope: CoroutineScope,
    private val rate: () -> Int,
    private val pollMs: Long = 1_000,
    private val batteryMs: Long = 30_000,
    /** How long a command may go without a reply line. */
    private val replyMs: Long = 5_000,
    private val tempMs: Long = 5_000,
    /** How soon the saved reports are listed again while one is still "in progress". */
    reportRetryMs: Long = 3_000,
    private val now: () -> Long = System::currentTimeMillis,
) {
    private val _card = MutableStateFlow(CardState())
    val card: StateFlow<CardState> = _card.asStateFlow()
    private val _rssi = MutableStateFlow<Int?>(null)
    val rssi: StateFlow<Int?> = _rssi.asStateFlow()
    private val boardLog = BoardLog()
    private val _log = MutableStateFlow(BoardLogView())
    val log: StateFlow<BoardLogView> = _log.asStateFlow()
    val live = LiveBuffer()
    private val swimCard = BoardSwim()
    val swim: StateFlow<SwimState> = swimCard.state
    private val reportsCard = BoardReports(::onSwim, { recording }, reportRetryMs)
    val reports: StateFlow<ReportsState> = reportsCard.state

    private val filter = ConsoleFilter()
    private var link: BoardLink? = null
    private var conn: CoroutineScope? = null
    private var pollJob: Job? = null
    private var liveJob: Job? = null
    private var tempJob: Job? = null
    private var visible = true

    /** The phone's labels, set by the hub: for boards it can't reach and firmware without `label`. */
    var labels: Labels? = null

    /** The board's label (a body position or a swimmer), "" if none. */
    val label: String get() = _card.value.boardLabel ?: labels?.get(name) ?: ""

    val connected: Boolean get() = _card.value.conn == ConnState.CONNECTED
    val recording: Boolean get() = connected && _card.value.status?.state == RecState.RECORDING
    val busy: Boolean get() = _card.value.busy

    /** Connects, or reconnects with a fresh link. */
    fun open() {
        closeLink()
        val c = CoroutineScope(scope.coroutineContext + SupervisorJob(scope.coroutineContext.job))
        conn = c
        val l = BoardLink(connect(), c)
        link = l
        _card.update { it.copy(conn = ConnState.CONNECTING, error = null) }
        c.launch { l.rssi.collect { _rssi.value = it } }
        c.launch {
            l.lines.collect { line ->
                swimCard.onLine(line)
                if (filter.show(line)) {
                    boardLog.line(line)
                    publishLog()
                }
            }
        }
        c.launch {
            l.state.collect { st ->
                _card.update { it.copy(conn = st) }
                when (st) {
                    ConnState.CONNECTED -> c.launch { onConnected(l) }
                    ConnState.DISCONNECTED -> onDisconnected()
                    ConnState.CONNECTING -> Unit
                }
            }
        }
    }

    /** Disconnects and stops everything; the card keeps its last battery and log. */
    fun close() {
        closeLink()
        _card.update {
            it.copy(conn = ConnState.DISCONNECTED, status = null, linkText = null, busy = false, temps = null, firmware = null, recList = ListState.Unknown)
        }
    }

    private fun closeLink() {
        link?.close()
        conn?.cancel()
        link = null
        conn = null
        stopPoll()
        stopTemp()
        liveJob = null
    }

    private suspend fun onConnected(l: BoardLink) {
        try {
            l.ready()
            setBoardClock(l) // first, so a recording started now has its time
            // A slow first status is shown as an error, but the battery and check list still come.
            try {
                refresh()
                readList()
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                showError(e.message)
            }
            readLabel()
            readVersion(l)
            readBattery()
            l.send("test") // the reply's check list fills the Console tab's chips
            swimCard.readPool(swimShell(l))
            swimCard.readRest(swimShell(l))
            reportsCard.load()
            conn?.launch {
                while (isActive) {
                    delay(batteryMs)
                    readBattery()
                }
            }
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            showError(e.message)
        }
    }

    private suspend fun setBoardClock(l: BoardLink) {
        try {
            setClock(swimShell(l), now())
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            boardLog.line("could not set the board's clock: ${e.message}")
            publishLog()
        }
    }

    private fun onDisconnected() {
        // the next connect may find other firmware
        _card.update { it.copy(status = null, linkText = null, busy = false, firmware = null, recList = ListState.Unknown) }
        syncPoll()
    }

    /** Asks for `rec info`, shows it, and returns it (null if the reply had no status). */
    suspend fun refresh(): RecStatus? {
        val l = link ?: return null
        val lines = l.command("rec info", quietMs = replyMs)
        val s = lines.firstNotNullOfOrNull(Protocol::parseStatus)
        lines.firstNotNullOfOrNull(Protocol::parseError)?.let { showError("The board says: $it.") }
        val before = _card.value.status?.state
        if (s != null) _card.update { it.copy(status = s, linkText = s.link ?: it.linkText) }
        syncPoll()
        // a recording began or ended (also by itself: storage full, or the board lay still): the
        // board's saved reports and its list of recordings changed with it
        if (s != null && before != null && (before == RecState.RECORDING) != (s.state == RecState.RECORDING)) {
            reportsCard.load()
            readList()
        }
        return s
    }

    /** Reads `rec list` into the card; true when the card's list is now current (also on older
     *  firmware, which has none). A failure keeps the list the card has, says why, and returns false. */
    suspend fun readList(): Boolean {
        if (_card.value.recList == ListState.OldFirmware) return true
        val l = link ?: return false
        if (!connected) return false
        filter.listBusy = true
        return try {
            val list = readRecList { text, isDone -> l.command(text, isDone, replyMs) }
            _card.update { it.copy(recList = if (list == null) ListState.OldFirmware else ListState.Shown(list)) }
            true
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            showError("Could not read the list of recordings: ${e.message}.")
            false
        } finally {
            filter.listBusy = false
        }
    }

    /** What a forced start would delete, from a fresh list. */
    suspend fun forceChoice(): ForceChoice {
        val ok = readList()
        return forceChoice(_card.value.recList, ok)
    }

    /** Pauses the status poll and live loop while the app is not on screen; the board keeps recording. */
    fun setVisible(visible: Boolean) {
        this.visible = visible
        syncPoll()
    }

    /** While recording and on screen: `rec info` every [pollMs] and the live loop. */
    private fun syncPoll() {
        syncTemp()
        val want = recording && visible
        val c = conn
        if (!want || c == null) {
            stopPoll()
            if (!visible) liveJob?.cancel()
            return
        }
        if (liveJob == null) liveJob = c.launch { liveLoop() }
        if (pollJob == null) {
            filter.pollRunning = true
            pollJob = c.launch {
                while (isActive) {
                    delay(pollMs)
                    if (!busy) runCatching { refresh() }.exceptionOrNull()?.let { if (it is CancellationException) throw it }
                }
            }
        }
    }

    private fun stopPoll() {
        val j = pollJob
        pollJob = null
        filter.pollRunning = false
        j?.cancel()
    }

    /* The temperature, shown while connected and on screen. */
    private fun syncTemp() {
        val c = conn
        if (visible && c != null) {
            if (tempJob == null) {
                tempJob = c.launch {
                    while (isActive) {
                        readBoardTemp()
                        delay(tempMs)
                    }
                }
            }
        } else {
            stopTemp()
            if (c == null) _card.update { it.copy(temps = null) }
        }
    }

    private fun stopTemp() {
        val j = tempJob
        tempJob = null
        filter.tempBusy = false
        j?.cancel()
    }

    private suspend fun readBoardTemp() {
        val l = link ?: return
        filter.tempBusy = true
        try {
            val temps = readTemp(swimShell(l))
            if (temps != null && link != null) _card.update { it.copy(temps = temps) }
        } catch (e: CancellationException) {
            throw e
        } catch (_: Exception) {
            // a slow reply or a lost link: the next reading tries again
        } finally {
            filter.tempBusy = false
        }
    }

    /* Asks for the newest samples back to back (each reply carries what arrived since the last). */
    private suspend fun liveLoop() {
        val l = link ?: return
        filter.liveRunning = true
        val s = _card.value.status
        val secs = s?.seconds
        live.reset(if (s != null && s.samples > 0 && secs != null && secs > 0) s.samples / secs else rate().toDouble())
        tick()
        var next = 0 // 0 on a (re)connect: the board answers with its newest samples
        try {
            while (recording && visible) {
                val lines = l.command("rec live $next", ::isLiveDone, LIVE_QUIET_MS)
                if (lines.any { Protocol.parseError(it) != null }) break
                var got = 0
                for (line in lines) {
                    val chunk = Protocol.parseLiveLine(line) ?: continue
                    live.push(chunk.first, chunk.samples)
                    next = chunk.first + chunk.count
                    got = chunk.count
                }
                tick()
                delay(if (got > 0) 40 else 100)
            }
        } catch (e: CancellationException) {
            throw e
        } catch (_: Exception) {
            // a lost link or a bad line: the status poll or the disconnect takes over
        } finally {
            filter.liveRunning = false
            liveJob = null
        }
    }

    private fun isLiveDone(line: String) = LIVE_LINE.containsMatchIn(line) || Protocol.parseError(line) != null

    private fun tick() = _card.update { it.copy(liveTick = it.liveTick + 1) }

    private suspend fun readBattery() {
        val l = link ?: return
        if (!connected || busy || filter.batteryBusy) return
        filter.batteryBusy = true
        try {
            val lines = l.command("test battery", { Protocol.parseBattery(it) != null }, BATTERY_QUIET_MS)
            lines.firstNotNullOfOrNull(Protocol::parseBattery)?.let { b -> _card.update { it.copy(battery = b) } }
        } catch (e: CancellationException) {
            throw e
        } catch (_: Exception) {
            // a slow reply or a lost link: the next reading tries again
        } finally {
            filter.batteryBusy = false
        }
    }

    /** Reads the board's firmware version into the card. */
    private suspend fun readVersion(l: BoardLink) {
        try {
            val lines = l.command("version", { Protocol.firmwareText(it) != null }, VERSION_QUIET_MS)
            lines.firstNotNullOfOrNull(Protocol::firmwareText)?.let { text -> _card.update { it.copy(firmware = text) } }
        } catch (e: CancellationException) {
            throw e
        } catch (_: Exception) {
            // a slow reply or a lost link: the card shows no version
        }
    }

    /* ---------- label ---------- */

    /** Sends a `label` command; returns the board's answer, or null for firmware without it.
     *  Throws with the board's reason. */
    private suspend fun sendLabel(l: BoardLink, command: String): LabelReply? {
        val lines = l.command(command, ::isLabelDone, LABEL_QUIET_MS)
        lines.firstNotNullOfOrNull(Protocol::parseLabelError)?.let { throw Exception(it) }
        return lines.firstNotNullOfOrNull(Protocol::parseLabel)
    }

    private fun isLabelDone(line: String) =
        Protocol.parseLabel(line) != null || Protocol.parseLabelError(line) != null || line == UNKNOWN_LABEL

    /** Takes the board's label as this card's, and forgets the phone's own copy. */
    private fun adoptLabel(reply: LabelReply) {
        _card.update { it.copy(boardLabel = reply.label ?: "") }
        labels?.set(name, "")
    }

    /** Reads the board's label. A board without one gets the label this phone holds, once. */
    private suspend fun readLabel() {
        val l = link ?: return
        val reply = try {
            sendLabel(l, "label")
        } catch (e: CancellationException) {
            throw e
        } catch (_: Exception) {
            return // a slow reply or a lost link: the card keeps what it has
        } ?: return
        val local = labels?.get(name).orEmpty()
        if (reply.label == null && local.isNotBlank()) setLabel(local) else adoptLabel(reply)
    }

    /** Writes a label to the board ("" clears it); false if it was not stored, and the card says why. */
    suspend fun setLabel(text: String): Boolean {
        val l = link
        if (l == null || !connected) return false
        return try {
            val command = Protocol.labelCommand(text) ?: throw Exception("too long")
            val reply = sendLabel(l, command)
            if (reply != null) {
                adoptLabel(reply)
            } else { // firmware without the command: the phone keeps it, as before
                labels?.set(name, text)
                _card.update { it.copy(boardLabel = null, labelEdits = it.labelEdits + 1) }
            }
            _card.update { if (it.error?.startsWith(LABEL_FAILED) == true) it.copy(error = null) else it }
            true
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            showError("$LABEL_FAILED: ${e.message}.")
            false
        }
    }

    /* ---------- swim report ---------- */

    private fun swimShell(l: BoardLink) = SwimShell { text, isDone, quiet -> l.command(text, isDone, quietFor = quiet) }

    /** Runs [block] on this connection, so it ends with it; started at once, so commands keep the
     *  order they were asked in. Null when not connected. */
    private fun onSwim(block: suspend (SwimShell) -> Unit): Job? {
        val l = link ?: return null
        if (!connected) return null
        return conn?.launch(start = CoroutineStart.UNDISPATCHED) { block(swimShell(l)) }
    }

    /** Reads `swim report` into [swim]; null if not connected, one is already being read, or the
     *  recording is damaged. */
    fun readSwimReport(): Job? =
        if (swim.value.busy || _card.value.status?.damaged == true) null
        else onSwim { shell -> swimCard.refresh(shell)?.let { reportsCard.setSaving(it.saving?.state) } }

    /** Stores the pool length on the board ("" forgets it). */
    fun setPool(text: String): Job? = onSwim { swimCard.setPool(it, text) }

    /** Stores the turn rest threshold on the board ("" is the default). */
    fun setRest(text: String): Job? = onSwim { swimCard.setRest(it, text) }

    /* ---------- saved reports ---------- */

    /* Each returns null if not connected. */
    fun refreshReports(): Job? = reportsCard.load()
    fun openReport(number: Int): Job? = reportsCard.open(number)
    fun closeReport() = reportsCard.close()
    /** The opened report for Download report, once its readings are in. */
    suspend fun reportForDownload(): OpenedReport? = reportsCard.forDownload()
    /** Download report for the opened report [number]: [save] gets it once its readings are in;
     *  false when it was closed or switched meanwhile, or another Download was already waiting. */
    suspend fun downloadReport(number: Int, save: suspend (OpenedReport) -> Unit): Boolean = reportsCard.download(number, save)
    fun deleteReport(number: Int): Job? = reportsCard.delete(number)
    fun deleteAllReports(): Job? = reportsCard.deleteAll()

    /** Stores the opened report's pool length ("" forgets it). */
    fun setReportPool(text: String): Job? = reportsCard.setPool(text)

    /* ---------- actions ---------- */

    fun showError(msg: String?) = _card.update { it.copy(error = msg) }

    /** Runs [block] with this card's buttons locked; an exception's message becomes the card's error. */
    suspend fun <T> action(block: suspend () -> T): T? {
        _card.update { it.copy(busy = true, error = null) }
        filter.actionBusy = true
        return try {
            block()
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            showError(e.message)
            null
        } finally {
            filter.actionBusy = false
            _card.update { it.copy(busy = false) }
        }
    }

    /** Sends `rec start`; returns the board's error, or null once it is recording. */
    suspend fun sendStart(force: Boolean): String? {
        val l = link ?: throw IllegalStateException("not connected")
        val lines = l.command("rec start ${rate()}" + if (force) " force" else "")
        val err = lines.firstNotNullOfOrNull(Protocol::parseError)
        if (err != null && "already recording" in err) {
            refresh() // the app was behind the board: show the recording that is running
            return null
        }
        if (err == null) refresh()
        return err
    }

    suspend fun start(force: Boolean = false): StartResult {
        val err = sendStart(force) ?: return StartResult.Started
        if (force || !isStorageFull(err)) return StartResult.Failed("Could not start: $err.")
        return when (val c = forceChoice()) {
            is ForceChoice.Delete -> StartResult.NeedsForce(c.victim)
            is ForceChoice.Refuse -> StartResult.Failed("Could not start: ${c.error}.")
        }
    }

    suspend fun stop() {
        val l = link ?: throw IllegalStateException("not connected")
        l.command("rec stop").firstNotNullOfOrNull(Protocol::parseError)?.let { throw Exception("Could not stop: $it.") }
        refresh()
    }

    /** Sends `power off`. The board stops and saves a running recording, then drops the link,
     *  so there is no reply to wait for; the card then offers Reconnect. */
    suspend fun powerOff() {
        val l = link ?: return
        if (!connected) return
        l.send("power off")
    }

    suspend fun delete() {
        val l = link ?: throw IllegalStateException("not connected")
        l.command("rec erase").firstNotNullOfOrNull(Protocol::parseError)?.let { throw Exception("Could not delete: $it.") }
        refresh()
    }

    /** Deletes one recording of the list (`rec erase <n>`); the caller asks first. */
    suspend fun deleteRecording(number: Long) {
        val l = link ?: throw IllegalStateException("not connected")
        val err = l.command("rec erase $number").firstNotNullOfOrNull(Protocol::parseError)
        if (err != null) {
            readList()
            throw Exception("Could not delete recording $number: $err.")
        }
        refresh()
        readList()
    }

    /* ---------- console ---------- */

    fun runAll() {
        boardLog.clearResults()
        publishLog()
        send("test all")
    }

    fun runCheck(check: String) = send("test $check")

    fun sendRaw(text: String) {
        if (text.isNotBlank()) send(text.trim())
    }

    private fun send(text: String) {
        val l = link ?: return
        if (!connected) return
        conn?.launch { l.send(text) }
    }

    private fun publishLog() {
        _log.value = BoardLogView(boardLog.results, boardLog.summary, boardLog.checks, boardLog.console, boardLog.linesLogged)
    }

    private companion object {
        const val LIVE_QUIET_MS = 3_000L
        const val BATTERY_QUIET_MS = 3_000L
        const val LABEL_QUIET_MS = 3_000L
        const val VERSION_QUIET_MS = 3_000L
        const val LABEL_FAILED = "Could not set the label"
        const val UNKNOWN_LABEL = "label: command not found"
        val LIVE_LINE = Regex("rec live \\d+ ")
    }
}
