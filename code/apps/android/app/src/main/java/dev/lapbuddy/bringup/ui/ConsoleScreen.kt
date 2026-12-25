package dev.lapbuddy.bringup.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.AssistChip
import androidx.compose.material3.Button
import androidx.compose.material3.FilterChip
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.PrimaryTabRow
import androidx.compose.material3.Tab
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.dp
import dev.lapbuddy.bringup.ble.ConnState
import dev.lapbuddy.bringup.rec.BoardHub
import dev.lapbuddy.bringup.rec.BoardSession
import dev.lapbuddy.bringup.shell.CheckResult
import dev.lapbuddy.bringup.shell.Tag
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.flowOf

/** The Console tab: self-test results and a shell for one board, picked when several are connected. */
@Composable
fun ConsoleScreen(hub: BoardHub) {
    val sessions by hub.sessions.collectAsState()
    val conns by remember(sessions) {
        if (sessions.isEmpty()) flowOf(emptyList()) else combine(sessions.map { s -> s.card }) { c -> c.map { it.conn } }
    }.collectAsState(emptyList())
    val connected = sessions.filterIndexed { i, _ -> conns.getOrNull(i) == ConnState.CONNECTED }
    var picked by rememberSaveable { mutableStateOf<String?>(null) }
    val board = connected.find { it.address == picked } ?: connected.firstOrNull()

    Column(Modifier.fillMaxSize().imePadding()) {
        if (connected.size > 1) {
            FlowRow(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                for (s in connected) {
                    FilterChip(selected = s == board, onClick = { picked = s.address }, label = { Text(hub.title(s)) })
                }
            }
        }
        if (board == null) {
            Text("No board connected. Add one on the Boards tab.", Modifier.padding(16.dp))
        } else {
            BoardConsole(hub.title(board), board)
        }
    }
}

@Composable
private fun BoardConsole(title: String, s: BoardSession) {
    val log by s.log.collectAsState()
    val card by s.card.collectAsState()
    val connected = card.conn == ConnState.CONNECTED
    var tab by rememberSaveable { mutableIntStateOf(0) }

    Column(Modifier.fillMaxSize()) {
        Text(title, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Bold, modifier = Modifier.padding(16.dp, 8.dp))
        FlowRow(Modifier.fillMaxWidth().padding(horizontal = 16.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Button(onClick = s::runAll, enabled = connected, modifier = Modifier.align(Alignment.CenterVertically)) { Text("Run all") }
            for (check in log.checks) {
                AssistChip(onClick = { s.runCheck(check) }, enabled = connected, label = { Text(check) })
            }
        }
        PrimaryTabRow(selectedTabIndex = tab, modifier = Modifier.padding(top = 8.dp)) {
            Tab(tab == 0, onClick = { tab = 0 }, text = { Text("Results") })
            Tab(tab == 1, onClick = { tab = 1 }, text = { Text("Console") })
        }
        if (tab == 0) {
            ResultsTab(log.results, log.summary?.toLine(), Modifier.weight(1f))
        } else {
            ConsoleTab(log.console, log.count, connected, s::sendRaw, Modifier.weight(1f))
        }
    }
}

@Composable
private fun ResultsTab(results: List<CheckResult>, summary: String?, modifier: Modifier) {
    LazyColumn(modifier.fillMaxWidth()) {
        if (results.isEmpty()) {
            item { Text("No results yet. Tap Run all or a check.", Modifier.padding(16.dp)) }
        }
        items(results, key = { it.name }) { r ->
            Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 6.dp)) {
                Text(r.tag.name, color = tagColor(r.tag), fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Bold, modifier = Modifier.width(52.dp))
                Text(r.name, fontFamily = FontFamily.Monospace, modifier = Modifier.width(76.dp))
                Text(r.detail, fontFamily = FontFamily.Monospace, modifier = Modifier.weight(1f))
            }
        }
        if (summary != null) {
            item {
                HorizontalDivider(Modifier.padding(top = 8.dp))
                Text(summary, fontWeight = FontWeight.Bold, modifier = Modifier.padding(16.dp))
            }
        }
    }
}

@Composable
private fun ConsoleTab(lines: List<String>, count: Int, connected: Boolean, onSend: (String) -> Unit, modifier: Modifier) {
    val listState = rememberLazyListState()
    // Keyed on the running count, not lines.size, which stops changing at the 500-line cap.
    LaunchedEffect(count) {
        if (lines.isNotEmpty()) listState.scrollToItem(lines.size - 1)
    }
    var input by rememberSaveable { mutableStateOf("") }
    val send = {
        onSend(input)
        input = ""
    }
    Column(modifier.fillMaxWidth()) {
        LazyColumn(Modifier.weight(1f).fillMaxWidth().padding(horizontal = 16.dp), state = listState) {
            items(lines) { Text(it, fontFamily = FontFamily.Monospace, style = MaterialTheme.typography.bodySmall) }
        }
        Row(Modifier.fillMaxWidth().padding(8.dp), verticalAlignment = Alignment.CenterVertically) {
            OutlinedTextField(
                value = input,
                onValueChange = { input = it },
                singleLine = true,
                placeholder = { Text("command, e.g. test imu") },
                keyboardOptions = KeyboardOptions(imeAction = ImeAction.Send),
                keyboardActions = KeyboardActions(onSend = { send() }),
                modifier = Modifier.weight(1f),
            )
            Spacer(Modifier.width(8.dp))
            Button(onClick = send, enabled = connected) { Text("Send") }
        }
    }
}

private fun tagColor(tag: Tag) = when (tag) {
    Tag.PASS -> Color(0xFF2E7D32)
    Tag.FAIL -> Color(0xFFC62828)
    Tag.SKIP -> Color(0xFF757575)
    Tag.WAIT -> Color(0xFFEF8F00)
}
