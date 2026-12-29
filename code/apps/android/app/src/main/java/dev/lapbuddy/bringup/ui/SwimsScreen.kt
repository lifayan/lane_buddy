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
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.flowOf

/** The Swims tab: the swim report of every connected board. */
@Composable
fun SwimsScreen(hub: BoardHub, asker: Asker) {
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
            items(on, key = { it.address }) { SwimSection(hub, it, asker) }
        }
    }
}

/* A number the board stores, as a text box: [typed] while being edited, else the board's value. */
private class BoardSetting(
    private val held: () -> Double?,
    private val send: (String) -> Job?,
) {
    var typed by mutableStateOf<String?>(null)
    private var sent: String? = null
    var focused = false

    /* Sends the typed text once; afterwards the box shows what the board holds, so a refused
     * value goes back to the board's last one. */
    fun commit() {
        val v = typed ?: return
        if (v == sent) return
        val job = if (v.trim() == (held()?.let { metresText(it) } ?: "")) null else send(v)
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
}

@Composable
private fun SettingField(setting: BoardSetting, value: Double?, label: String, enabled: Boolean, modifier: Modifier, hint: String? = null) {
    val focus = LocalFocusManager.current
    OutlinedTextField(
        value = setting.typed ?: value?.let { metresText(it) } ?: "",
        onValueChange = { setting.typed = it },
        enabled = enabled,
        singleLine = true,
        label = { Text(label) },
        supportingText = hint?.let { { Text(it) } },
        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Decimal, imeAction = ImeAction.Done),
        keyboardActions = KeyboardActions(onDone = { focus.clearFocus() }),
        modifier = modifier.onFocusChanged {
            val left = setting.focused && !it.isFocused
            setting.focused = it.isFocused
            if (left) setting.commit()
        },
    )
}

/** One board: its name and label, detected position, pool length, rest time, Refresh, the
 *  report and the saved reports. */
@Composable
private fun SwimSection(hub: BoardHub, s: BoardSession, asker: Asker) {
    val card by s.card.collectAsState() // the title follows the label
    val swim by s.swim.collectAsState()
    val damaged = card.status?.damaged == true // nothing to recompute a report from
    val title = remember(card.boardLabel, card.labelEdits) { hub.title(s) }
    val pool = remember(s) { BoardSetting({ s.swim.value.pool }, s::setPool) }
    val rest = remember(s) { BoardSetting({ s.swim.value.rest }, s::setRest) }
    val focus = LocalFocusManager.current
    DisposableEffect(s) {
        onDispose {
            pool.commit()
            rest.commit()
        }
    }

    OutlinedCard(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(title, fontWeight = FontWeight.Bold)
            Text(positionText(swim.report))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                SettingField(pool, swim.pool, "Pool length (m)", !swim.busy, Modifier.weight(1f))
                SettingField(rest, swim.rest, "Rest after (s)", !swim.busy, Modifier.weight(1f), hint = "10 to 25")
            }
            Button(
                onClick = {
                    pool.commit() // typed settings go first
                    rest.commit()
                    focus.clearFocus()
                    s.readSwimReport()
                },
                enabled = !swim.busy && !damaged,
            ) { Text("Refresh") }
            if (damaged) Text("Recording damaged — erase needed.", color = MaterialTheme.colorScheme.error)
            if (swim.note.isNotEmpty()) Text(swim.note, style = MaterialTheme.typography.bodySmall)
            swim.error?.let { Text(it, color = MaterialTheme.colorScheme.error) }
            swim.report?.let { report ->
                Text(swimSummary(report.end, DateFormat.getTimeInstance().format(Date(swim.readAt)), report.position))
                if (report.lengths.isNotEmpty()) SwimTable(report)
                DownloadCsvButton(hub, s, report)
            }
            HorizontalDivider()
            SavedReportsSection(hub, s, title, asker)
        }
    }
}

@Composable
internal fun SwimTable(report: SwimReport) {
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
