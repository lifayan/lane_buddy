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
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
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
import dev.lapbuddy.bringup.shell.CheckResult
import dev.lapbuddy.bringup.shell.Tag

@Composable
fun BoardScreen(name: String, vm: BoardViewModel, onLeave: () -> Unit) {
    val state by vm.state.collectAsState()
    val rssi by vm.rssi.collectAsState()
    val results by vm.results.collectAsState()
    val summary by vm.summary.collectAsState()
    val checks by vm.checks.collectAsState()
    val console by vm.console.collectAsState()
    val consoleCount by vm.consoleCount.collectAsState()
    val connected = state == ConnState.CONNECTED
    var tab by rememberSaveable { mutableIntStateOf(0) }

    Column(Modifier.fillMaxSize().imePadding()) {
        Row(Modifier.fillMaxWidth().padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
            Text(name, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Bold)
            Spacer(Modifier.width(12.dp))
            Text(rssi?.let { "$it dBm" } ?: "", fontFamily = FontFamily.Monospace)
            Spacer(Modifier.width(12.dp))
            Text(
                when (state) {
                    ConnState.CONNECTING -> "Connecting…"
                    ConnState.CONNECTED -> "Connected"
                    ConnState.DISCONNECTED -> "Disconnected"
                },
                color = if (connected) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.error,
                modifier = Modifier.weight(1f),
            )
            OutlinedButton(onClick = {
                vm.disconnect()
                onLeave()
            }) { Text(if (state == ConnState.DISCONNECTED) "Back" else "Disconnect") }
        }
        FlowRow(
            Modifier.fillMaxWidth().padding(horizontal = 16.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            verticalArrangement = Arrangement.spacedBy(0.dp),
        ) {
            Button(onClick = vm::runAll, enabled = connected, modifier = Modifier.align(Alignment.CenterVertically)) {
                Text("Run all")
            }
            for (check in checks) {
                AssistChip(onClick = { vm.run(check) }, enabled = connected, label = { Text(check) })
            }
        }
        PrimaryTabRow(selectedTabIndex = tab, modifier = Modifier.padding(top = 8.dp)) {
            Tab(tab == 0, onClick = { tab = 0 }, text = { Text("Results") })
            Tab(tab == 1, onClick = { tab = 1 }, text = { Text("Console") })
        }
        if (tab == 0) {
            ResultsTab(results, summary?.toLine(), Modifier.weight(1f))
        } else {
            ConsoleTab(console, consoleCount, connected, vm::sendRaw, Modifier.weight(1f))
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
                Text(
                    r.tag.name,
                    color = tagColor(r.tag),
                    fontFamily = FontFamily.Monospace,
                    fontWeight = FontWeight.Bold,
                    modifier = Modifier.width(52.dp),
                )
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
private fun ConsoleTab(
    lines: List<String>, count: Int, connected: Boolean, onSend: (String) -> Unit, modifier: Modifier,
) {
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
