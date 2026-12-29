package dev.lapbuddy.bringup.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.Button
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import dev.lapbuddy.bringup.rec.BoardHub
import dev.lapbuddy.bringup.rec.BoardSession
import dev.lapbuddy.bringup.rec.OpenedReport
import dev.lapbuddy.bringup.rec.ReportListLine
import dev.lapbuddy.bringup.rec.metresText
import dev.lapbuddy.bringup.rec.positionText
import dev.lapbuddy.bringup.rec.swimSummary
import dev.lapbuddy.bringup.rec.tempText
import dev.lapbuddy.bringup.rec.whenText

/** The reports the board has saved: newest first, with open, delete and delete all. */
@Composable
internal fun SavedReportsSection(hub: BoardHub, s: BoardSession, title: String, asker: Asker) {
    val state by s.reports.collectAsState()
    val idle = !state.busy

    Text("Saved reports", fontWeight = FontWeight.Bold)
    FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        OutlinedButton(onClick = { s.refreshReports() }, enabled = idle) { Text("Refresh list") }
        OutlinedButton(
            onClick = {
                hub.launch { if (asker.ask("Delete all saved reports from $title?", "Delete all")) s.deleteAllReports() }
            },
            enabled = idle && !state.reports.isNullOrEmpty(),
        ) { Text("Delete all") }
    }
    state.warning?.let { Text(it, color = MaterialTheme.colorScheme.error) }
    val note = state.note.ifEmpty { if (state.reports?.isEmpty() == true) "No saved reports." else "" }
    if (note.isNotEmpty()) Text(note, style = MaterialTheme.typography.bodySmall)
    state.error?.let { Text(it, color = MaterialTheme.colorScheme.error) }
    state.changed?.let { number ->
        OutlinedButton(onClick = { s.openReport(number) }, enabled = idle) { Text("Reload report") }
    }
    for (report in state.reports.orEmpty().asReversed()) {
        ReportRow(
            report,
            enabled = idle,
            onOpen = { s.openReport(report.number) },
            onDelete = {
                hub.launch {
                    val question = "Delete report ${report.number} (${whenText(report.time)}) from $title?"
                    if (asker.ask(question, "Delete")) s.deleteReport(report.number)
                }
            },
        )
    }
    state.opened?.let { Opened(hub, s, it, enabled = idle) }
}

@Composable
private fun ReportRow(report: ReportListLine.Report, enabled: Boolean, onOpen: () -> Unit, onDelete: () -> Unit) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(whenText(report.time), style = MaterialTheme.typography.bodyMedium)
            val lengths = "${report.lengths} ${if (report.lengths == 1) "length" else "lengths"}"
            val distance = report.metres?.let { "${metresText(it, grouped = true)} m" } ?: "–"
            Text("${report.status}, $lengths, $distance", style = MaterialTheme.typography.bodySmall)
        }
        TextButton(onClick = onOpen, enabled = enabled) { Text("Open") }
        // the board refuses to delete the report it is writing
        TextButton(onClick = onDelete, enabled = enabled && report.status != "in progress") { Text("Delete") }
    }
}

/** An opened report: totals, temperatures, its pool length and the table. */
@Composable
private fun Opened(hub: BoardHub, s: BoardSession, opened: OpenedReport, enabled: Boolean) {
    val (info, temp, report) = opened
    // the text while being edited, else the report's own pool length (so a refused value goes back)
    var typed by remember(s, info.number) { mutableStateOf<String?>(null) }
    val focus = LocalFocusManager.current
    val editable = enabled && info.status != "in progress"
    fun save() {
        val text = typed ?: report.pool?.let { metresText(it) } ?: ""
        focus.clearFocus()
        s.setReportPool(text)?.invokeOnCompletion { typed = null }
    }

    HorizontalDivider()
    Text("Report ${info.number}: ${whenText(info.time)}, ${info.status}", fontWeight = FontWeight.Bold)
    Text(swimSummary(report.end, null, report.position))
    Text(tempText(temp), style = MaterialTheme.typography.bodySmall)
    Text(if (report.position == "?") "Position not detected" else positionText(report))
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
        Button(onClick = { save() }, enabled = editable) { Text("Save pool") }
    }
    if (report.lengths.isNotEmpty()) SwimTable(report)
    DownloadCsvButton(hub, s, report, opened)
    TextButton(onClick = { s.closeReport() }) { Text("Close") }
}
