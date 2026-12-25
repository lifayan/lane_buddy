package dev.lapbuddy.bringup.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.FilterChip
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import dev.lapbuddy.bringup.ble.ConnState
import dev.lapbuddy.bringup.rec.BoardHub
import dev.lapbuddy.bringup.rec.RecState
import dev.lapbuddy.bringup.rec.StartAll
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.launch

/** The Boards tab: a card per board, the shared rate, and Start all / Stop all. */
@Composable
fun BoardsScreen(hub: BoardHub, onAddBoard: () -> Unit) {
    val sessions by hub.sessions.collectAsState()
    val rate by hub.rate.collectAsState()
    val groupBusy by hub.groupBusy.collectAsState()
    val asker = remember { Asker() }
    val scope = rememberCoroutineScope()
    // Recompose the group row whenever any card changes.
    val cards by remember(sessions) {
        if (sessions.isEmpty()) flowOf(emptyList()) else combine(sessions.map { it.card }) { it.toList() }
    }.collectAsState(emptyList())

    val on = sessions.indices.filter { cards.getOrNull(it)?.conn == ConnState.CONNECTED }
    val recordingCount = on.count { cards[it].status?.state == RecState.RECORDING }
    val idle = on.count { cards[it].status?.state != RecState.RECORDING && !cards[it].busy }

    Column(Modifier.fillMaxSize()) {
        Row(Modifier.fillMaxWidth().padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
            Text(
                when (sessions.size) {
                    0 -> "No board connected"
                    1 -> sessions[0].name
                    else -> "${sessions.size} boards"
                },
                style = MaterialTheme.typography.titleLarge,
                modifier = Modifier.weight(1f),
            )
            if (sessions.isEmpty()) Button(onClick = onAddBoard) { Text("Add board") }
            else OutlinedButton(onClick = onAddBoard) { Text("Add board") }
        }
        if (sessions.isNotEmpty()) {
            FlowRow(
                Modifier.fillMaxWidth().padding(horizontal = 16.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp),
                itemVerticalAlignment = Alignment.CenterVertically,
            ) {
                Text("Rate")
                for (hz in BoardHub.RATES) {
                    FilterChip(
                        selected = rate == hz,
                        onClick = { hub.setRate(hz) },
                        enabled = recordingCount == 0,
                        label = { Text("$hz Hz") },
                    )
                }
                if (on.size > 1) {
                    Button(
                        onClick = { scope.launch { hub.startAll { asker.ask(it, "Record over") } } },
                        enabled = !groupBusy && idle > 0,
                    ) { Text(StartAll.buttonText(idle, on.size)) }
                    Button(
                        onClick = { scope.launch { hub.stopAll() } },
                        enabled = !groupBusy && recordingCount > 0,
                        colors = ButtonDefaults.buttonColors(containerColor = RECORDING_RED),
                    ) { Text("Stop all") }
                }
            }
            if (on.size > 1) {
                Text(
                    "Start all sends the start to every board at the same moment.",
                    style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.padding(horizontal = 16.dp),
                )
            }
            HorizontalDivider(Modifier.padding(top = 8.dp))
        }
        if (sessions.isEmpty()) {
            Text(
                "Turn the board on, tap Add board, then pick a board named XIAO- or SWIM-.",
                modifier = Modifier.padding(16.dp),
            )
        }
        LazyColumn(
            Modifier.weight(1f).fillMaxWidth(),
            contentPadding = androidx.compose.foundation.layout.PaddingValues(16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            items(sessions, key = { it.address }) { BoardCard(hub, it, asker) }
        }
    }
    asker.Dialog()
}
