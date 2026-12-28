package dev.lapbuddy.bringup.ui

import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.Button
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedCard
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import dev.lapbuddy.bringup.ble.ConnState
import dev.lapbuddy.bringup.rec.BoardHub
import dev.lapbuddy.bringup.rec.BoardSession
import dev.lapbuddy.bringup.rec.SwimReport
import dev.lapbuddy.bringup.rec.metresText
import dev.lapbuddy.bringup.rec.positionText
import dev.lapbuddy.bringup.rec.swimColumns
import dev.lapbuddy.bringup.rec.swimSummary
import java.text.DateFormat
import java.util.Date
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.flowOf

/** The Swims tab: the swim report of every connected board. */
@Composable
fun SwimsScreen(hub: BoardHub) {
    val sessions by hub.sessions.collectAsState()
    val cards by remember(sessions) {
        if (sessions.isEmpty()) flowOf(emptyList()) else combine(sessions.map { it.card }) { it.toList() }
    }.collectAsState(emptyList())
    val on = sessions.filterIndexed { i, _ -> cards.getOrNull(i)?.conn == ConnState.CONNECTED }

    Column(Modifier.fillMaxSize()) {
        Text("Swims", style = MaterialTheme.typography.titleLarge, modifier = Modifier.padding(16.dp))
        if (on.isEmpty()) {
            Text("Connect a board on the Boards tab to see its swim report.", modifier = Modifier.padding(horizontal = 16.dp))
        }
        LazyColumn(
            Modifier.weight(1f).fillMaxWidth(),
            contentPadding = PaddingValues(16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            items(on, key = { it.address }) { SwimSection(hub, it) }
        }
    }
}

/** One board: its name and label, detected position, pool length, Refresh and the report. */
@Composable
private fun SwimSection(hub: BoardHub, s: BoardSession) {
    val card by s.card.collectAsState() // the title follows the label
    val swim by s.swim.collectAsState()
    val title = remember(card.boardLabel, card.labelEdits) { hub.title(s) }
    val shown = swim.pool?.let { metresText(it) } ?: ""
    var typed by remember(s) { mutableStateOf<String?>(null) } // the box's text while being edited
    var sent by remember(s) { mutableStateOf<String?>(null) }
    var focused by remember(s) { mutableStateOf(false) }
    val focus = LocalFocusManager.current

    /* Sends the typed text once; afterwards the box shows what the board holds, so a refused
     * value goes back to the board's last one. */
    fun commit() {
        val v = typed ?: return
        if (v == sent) return
        val held = s.swim.value.pool?.let { metresText(it) } ?: ""
        val job = if (v.trim() == held) null else s.setPool(v)
        if (job == null) {
            typed = null
            return
        }
        sent = v
        job.invokeOnCompletion {
            if (typed == v) typed = null
            sent = null
        }
    }
    DisposableEffect(s) { onDispose { commit() } }

    OutlinedCard(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(title, fontWeight = FontWeight.Bold)
            Text(positionText(swim.report))
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedTextField(
                    value = typed ?: shown,
                    onValueChange = { typed = it },
                    enabled = !swim.busy,
                    singleLine = true,
                    label = { Text("Pool length (m)") },
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Decimal, imeAction = ImeAction.Done),
                    keyboardActions = KeyboardActions(onDone = { focus.clearFocus() }),
                    modifier = Modifier.weight(1f).onFocusChanged {
                        val left = focused && !it.isFocused
                        focused = it.isFocused
                        if (left) commit()
                    },
                )
                Button(
                    onClick = {
                        commit() // a typed pool length goes first
                        focus.clearFocus()
                        s.readSwimReport()
                    },
                    enabled = !swim.busy,
                ) { Text("Refresh") }
            }
            if (swim.note.isNotEmpty()) Text(swim.note, style = MaterialTheme.typography.bodySmall)
            swim.error?.let { Text(it, color = MaterialTheme.colorScheme.error) }
            swim.report?.let { report ->
                Text(swimSummary(report.end, DateFormat.getTimeInstance().format(Date(swim.readAt)), report.position))
                if (report.lengths.isNotEmpty()) SwimTable(report)
            }
        }
    }
}

@Composable
private fun SwimTable(report: SwimReport) {
    val columns = swimColumns(report.position)
    Column(Modifier.horizontalScroll(rememberScrollState())) {
        Row {
            for (c in columns) {
                Text(c.title, style = MaterialTheme.typography.labelMedium, modifier = Modifier.width(c.width.dp))
            }
        }
        HorizontalDivider(Modifier.width(columns.sumOf { it.width }.dp).padding(vertical = 4.dp))
        for (length in report.lengths) {
            Row(Modifier.padding(vertical = 2.dp)) {
                for (c in columns) {
                    Text(c.value(length), style = MaterialTheme.typography.bodySmall, modifier = Modifier.width(c.width.dp))
                }
            }
        }
    }
}
