package dev.lapbuddy.bringup.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.IconButtonDefaults
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.lapbuddy.bringup.ble.ConnState
import dev.lapbuddy.bringup.rec.BoardHub
import dev.lapbuddy.bringup.rec.BoardSession
import dev.lapbuddy.bringup.rec.CardState
import dev.lapbuddy.bringup.rec.ReportBoard
import dev.lapbuddy.bringup.rec.ReportGroup
import dev.lapbuddy.bringup.rec.ReportListLine
import dev.lapbuddy.bringup.rec.ReportsState
import dev.lapbuddy.bringup.rec.boardLine
import dev.lapbuddy.bringup.rec.metresText
import dev.lapbuddy.bringup.rec.reportGroups
import dev.lapbuddy.bringup.rec.reportRowText
import dev.lapbuddy.bringup.rec.reportStartMs
import dev.lapbuddy.bringup.rec.reportSummary
import dev.lapbuddy.bringup.rec.screenTitle
import dev.lapbuddy.bringup.rec.swimSummary
import dev.lapbuddy.bringup.rec.tempText
import dev.lapbuddy.bringup.rec.waterTemp
import dev.lapbuddy.bringup.rec.whenText
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.flowOf

/* One board as the tab sees it. */
private class Board(val s: BoardSession, val reports: ReportsState, val card: CardState) {
    val on get() = card.conn == ConnState.CONNECTED
}

/**
 * The Reports tab: the boards' saved reports, grouped by board, newest first; tapping one opens the
 * report screen. [openBoard] is the address of the board whose report is open (or opening), kept by
 * the caller so the screen survives a tab change.
 */
@Composable
fun ReportsScreen(hub: BoardHub, asker: Asker, openBoard: String?, setOpenBoard: (String?) -> Unit) {
    val sessions by hub.sessions.collectAsState()
    val boards by remember(sessions) {
        if (sessions.isEmpty()) flowOf(emptyList())
        else combine(sessions.map { s -> combine(s.reports, s.card) { r, c -> Board(s, r, c) } }) { it.toList() }
    }.collectAsState(emptyList())

    val shown = boards.find { it.s.address == openBoard }?.takeIf { it.reports.opened != null }
    fun back() {
        shown?.s?.closeReport()
        setOpenBoard(null)
    }
    BackHandler(enabled = shown != null) { back() }

    ReportTheme {
        Surface(Modifier.fillMaxSize(), color = reportColors().bg) {
            if (shown != null) ReportScreen(hub, asker, shown, onBack = ::back)
            else ReportList(hub, asker, boards, open = { b, number ->
                b.s.closeReport() // one read again after Back (a pool save finishing) must not show first
                setOpenBoard(b.s.address)
                b.s.openReport(number)
            })
        }
    }
}

/* ---------- the list ---------- */

@Composable
private fun ReportList(hub: BoardHub, asker: Asker, boards: List<Board>, open: (Board, Int) -> Unit) {
    val c = reportColors()
    // the label is read from the session; the card changes with it
    val groups = reportGroups(boards.map { ReportBoard(it.s.address, it.s.name, it.s.label, it.reports.reports) })
    LazyColumn(Modifier.fillMaxSize(), contentPadding = PaddingValues(16.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
        item {
            Text("Saved reports", fontSize = 28.sp, fontWeight = FontWeight.Bold, color = c.ink, modifier = Modifier.semantics { heading() })
            Text("The swims each board has saved, newest first.", color = c.muted)
        }
        if (boards.isEmpty()) item { Text("Add a board on the Boards tab to see its saved reports.", color = c.muted) }
        // board titles once two or more boards are listed, as on the page
        val many = boards.size > 1
        for ((board, group) in boards.zip(groups)) {
            item(key = board.s.address) { Group(hub, asker, board, group, many = many, open = open) }
        }
    }
}

/** One board: its name (with two or more boards), Refresh list and Delete all together on the
 *  right, what the board said, and its reports. */
@Composable
private fun Group(hub: BoardHub, asker: Asker, board: Board, group: ReportGroup, many: Boolean, open: (Board, Int) -> Unit) {
    val c = reportColors()
    val state = board.reports
    val enabled = board.on && !state.busy
    Column(
        Modifier.fillMaxWidth().background(c.raise, RoundedCornerShape(16.dp)).padding(horizontal = 16.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            // the title takes what the buttons leave, so they never wrap onto a line of their own
            if (many) {
                Text(
                    group.title,
                    fontSize = 18.sp, fontWeight = FontWeight.SemiBold, color = c.ink,
                    maxLines = 1, overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f).semantics { heading() },
                )
            } else {
                Spacer(Modifier.weight(1f))
            }
            OutlinedButton(onClick = { board.s.refreshReports() }, enabled = enabled, contentPadding = SMALL_BUTTON) { Text("Refresh list") }
            OutlinedButton(
                onClick = {
                    hub.launch { if (asker.ask("Delete all saved reports from ${hub.title(board.s)}?", "Delete all")) board.s.deleteAllReports() }
                },
                enabled = enabled && group.reports.isNotEmpty(),
                contentPadding = SMALL_BUTTON,
                colors = ButtonDefaults.outlinedButtonColors(contentColor = c.danger),
                border = BorderStroke(1.dp, if (enabled && group.reports.isNotEmpty()) c.danger else c.line),
            ) { Text("Delete all") }
        }
        if (!board.on) Text("Not connected.", color = c.muted, fontSize = 14.sp)
        state.warning?.let { Text(it, color = c.danger, fontWeight = FontWeight.SemiBold) }
        val note = state.note.ifEmpty { if (group.loaded && group.reports.isEmpty()) "No saved reports." else "" }
        if (note.isNotEmpty()) Text(note, color = c.muted, fontSize = 14.sp)
        state.error?.let { Text(it, color = c.danger) }
        state.changed?.let { number ->
            OutlinedButton(onClick = { open(board, number) }, enabled = enabled) { Text("Reload report $number") }
        }
        for ((i, report) in group.reports.withIndex()) {
            if (i > 0) HorizontalDivider(color = c.line)
            ReportRow(
                report,
                enabled = enabled,
                onOpen = { open(board, report.number) },
                onDelete = {
                    hub.launch {
                        val question = "Delete report ${report.number} (${whenText(report.time)}) from ${hub.title(board.s)}?"
                        if (asker.ask(question, "Delete")) board.s.deleteReport(report.number)
                    }
                },
            )
        }
    }
}

private val SMALL_BUTTON = PaddingValues(horizontal = 14.dp, vertical = 6.dp)

@Composable
private fun ReportRow(report: ReportListLine.Report, enabled: Boolean, onOpen: () -> Unit, onDelete: () -> Unit) {
    val c = reportColors()
    Row(verticalAlignment = Alignment.CenterVertically) {
        Row(
            Modifier.weight(1f).clickable(enabled = enabled, onClickLabel = "Open", onClick = onOpen).padding(vertical = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(Modifier.weight(1f)) {
                Text(whenText(report.time), color = c.ink, fontWeight = FontWeight.Bold)
                Text(reportRowText(report), color = c.muted, fontSize = 14.sp)
            }
            Text("›", color = c.muted, fontSize = 24.sp, modifier = Modifier.padding(horizontal = 8.dp))
        }
        // the board refuses to delete the report it is writing
        TextButton(
            onClick = onDelete,
            enabled = enabled && report.status != "in progress",
            colors = ButtonDefaults.textButtonColors(contentColor = c.danger),
        ) { Text("Delete") }
    }
}

/* ---------- the report screen ---------- */

/** An opened report: back, date and share; the summary; the pool length, Download report and
 *  Delete; the table; the Temperatures section when the board gave readings. */
@Composable
private fun ReportScreen(hub: BoardHub, asker: Asker, board: Board, onBack: () -> Unit) {
    val c = reportColors()
    val s = board.s
    val state = board.reports
    val opened = state.opened ?: return
    val (info, temp, report) = opened
    val summary = remember(opened) {
        reportSummary(report, reportStartMs(info), temp, water = waterTemp(opened.readings, report.lengths))
    }
    val enabled = board.on && !state.busy
    val editable = enabled && info.status != "in progress"
    // the text while being edited, else the report's own pool length (so a refused value goes back)
    var typed by rememberSaveable(s.address, info.number) { mutableStateOf<String?>(null) }
    val focus = LocalFocusManager.current
    val download = rememberDownload(hub, s, report, opened)
    fun save() {
        val text = typed ?: report.pool?.let { metresText(it) } ?: ""
        focus.clearFocus()
        s.setReportPool(text)?.invokeOnCompletion { typed = null }
    }

    LazyColumn(Modifier.fillMaxSize(), contentPadding = PaddingValues(16.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
        item {
            Row(verticalAlignment = Alignment.CenterVertically) {
                RoundButton(BackIcon, "Back to the list", onBack)
                Column(Modifier.weight(1f).padding(horizontal = 8.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                    Text(
                        screenTitle(info), fontSize = 20.sp, fontWeight = FontWeight.Bold, color = c.ink,
                        modifier = Modifier.semantics { heading() },
                    )
                    Text(boardLine(hub.title(s), info), color = c.muted, fontSize = 14.sp, textAlign = TextAlign.Center)
                }
                // waiting for the readings: says so, and another tap does nothing
                RoundButton(ShareIcon, if (state.preparing) "Preparing…" else "Download report", download, busy = state.preparing)
            }
        }
        item { ReportSummaryBlock(summary, report.position) }
        item {
            val temps = if (summary.tiles.any { it.key == "temp" }) "" else " ${tempText(temp)}"
            Text(swimSummary(report.end, null, report.position) + temps, color = c.muted, fontSize = 14.sp)
        }
        item {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                if (!board.on) Text("Not connected: connect the board to change or delete the report.", color = c.muted, fontSize = 14.sp)
                if (state.note.isNotEmpty()) Text(state.note, color = c.muted, fontSize = 14.sp)
                state.error?.let { Text(it, color = c.danger) }
                // the report changed on the board while it was read again: offer it here, not on the list
                state.changed?.let { number ->
                    OutlinedButton(onClick = { s.openReport(number) }, enabled = enabled) { Text("Reload report") }
                }
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedTextField(
                        value = typed ?: report.pool?.let { metresText(it) } ?: "",
                        onValueChange = { typed = it },
                        enabled = editable,
                        singleLine = true,
                        label = { Text("Pool length (m)") },
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Decimal, imeAction = ImeAction.Done),
                        keyboardActions = KeyboardActions(onDone = { save() }),
                        modifier = Modifier.weight(1f),
                    )
                    OutlinedButton(onClick = { save() }, enabled = editable) { Text("Save pool") }
                }
                Row(verticalAlignment = Alignment.CenterVertically) {
                    OutlinedButton(onClick = download, enabled = !state.preparing) {
                        Text(if (state.preparing) "Preparing…" else "Download report")
                    }
                    Spacer(Modifier.weight(1f))
                    OutlinedButton(
                        onClick = {
                            hub.launch {
                                val question = "Delete report ${info.number} (${whenText(info.time)}) from ${hub.title(s)}?"
                                if (!asker.ask(question, "Delete")) return@launch
                                onBack() // straight to the list, where the row stays disabled until the board answers
                                s.deleteReport(info.number)
                            }
                        },
                        enabled = editable,
                        colors = ButtonDefaults.outlinedButtonColors(contentColor = c.danger),
                        border = BorderStroke(1.dp, if (editable) c.danger else c.line),
                    ) { Text("Delete") }
                }
            }
        }
        if (report.lengths.isNotEmpty()) item { SwimTable(report) }
        tempsSection(opened.readings, report.lengths)
    }
}

/* A round icon button; [busy] shows a spinner in place of the icon and takes no tap. */
@Composable
private fun RoundButton(icon: ImageVector, label: String, onClick: () -> Unit, busy: Boolean = false) {
    val c = reportColors()
    IconButton(
        onClick = onClick,
        enabled = !busy,
        modifier = Modifier.size(44.dp).semantics { contentDescription = label },
        shape = CircleShape,
        colors = IconButtonDefaults.iconButtonColors(
            containerColor = c.raise, contentColor = c.ink, disabledContainerColor = c.raise, disabledContentColor = c.muted,
        ),
    ) {
        if (busy) CircularProgressIndicator(Modifier.size(20.dp), color = c.muted, strokeWidth = 2.dp)
        else Icon(icon, contentDescription = null, modifier = Modifier.size(22.dp))
    }
}
