package dev.lapbuddy.bringup.ui

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedCard
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.dp
import dev.lapbuddy.bringup.ble.ConnState
import dev.lapbuddy.bringup.rec.BoardHub
import dev.lapbuddy.bringup.rec.BoardSession
import dev.lapbuddy.bringup.rec.ListState
import dev.lapbuddy.bringup.rec.RecList
import dev.lapbuddy.bringup.rec.RecState
import dev.lapbuddy.bringup.rec.Recording
import dev.lapbuddy.bringup.rec.StartResult
import dev.lapbuddy.bringup.rec.batteryText
import dev.lapbuddy.bringup.rec.deletePrompt
import dev.lapbuddy.bringup.rec.elapsedText
import dev.lapbuddy.bringup.rec.forcePrompt
import dev.lapbuddy.bringup.rec.liveTempText
import dev.lapbuddy.bringup.rec.notDownloaded
import dev.lapbuddy.bringup.rec.powerOffQuestion
import dev.lapbuddy.bringup.rec.recordingText
import dev.lapbuddy.bringup.rec.roomState
import dev.lapbuddy.bringup.rec.showsOldButtons
import dev.lapbuddy.bringup.rec.statusText
import kotlinx.coroutines.delay

/** The Stop buttons' fill (white text on it is 5.62:1); the recording time and the card's
 *  border use statusColors().recording, which is lighter in dark mode. */
val RECORDING_RED = Color(0xFFC62828)

/** One board: name, label, battery, signal, what it holds, its buttons and, while recording, live charts. */
@Composable
fun BoardCard(hub: BoardHub, s: BoardSession, asker: Asker) {
    val card by s.card.collectAsState()
    val rssi by s.rssi.collectAsState()
    val rate by hub.rate.collectAsState()
    val label = s.label // recomposed through card
    var typed by remember(s) { mutableStateOf<String?>(null) } // the box's text while being edited
    var sent by remember(s) { mutableStateOf<String?>(null) }
    var focused by remember(s) { mutableStateOf(false) }
    val focus = LocalFocusManager.current
    /* Writes the typed text once; the box keeps it until the board has answered. */
    fun commit() {
        val v = typed ?: return
        if (v == sent) {
            if (!focused) {
                typed = null
                sent = null
            }
            return
        }
        sent = v
        hub.launch {
            val stored = s.setLabel(v)
            if (typed == v && !focused) typed = null
            if (!stored || typed == null) sent = null
        }
    }
    // saved on Done, on leaving the box, on leaving the screen, and after a pause in typing
    LaunchedEffect(s, typed) {
        if (typed != null) {
            delay(LABEL_PAUSE_MS)
            commit()
        }
    }
    DisposableEffect(s) { onDispose { commit() } }
    val on = card.conn == ConnState.CONNECTED
    LaunchedEffect(on) {
        if (!on) { // text that can no longer be written is not left looking saved
            typed = null
            sent = null
        }
    }
    val st = card.status
    val recording = on && st?.state == RecState.RECORDING
    val title = if (label.isBlank()) s.name else "${s.name} ($label)"

    OutlinedCard(
        Modifier.fillMaxWidth().alpha(if (on || card.conn == ConnState.CONNECTING) 1f else 0.6f),
        border = BorderStroke(if (recording) 2.dp else 1.dp, if (recording) statusColors().recording else MaterialTheme.colorScheme.outlineVariant),
    ) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(s.name, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Bold)
                Spacer(Modifier.width(12.dp))
                OutlinedTextField(
                    value = typed ?: label,
                    onValueChange = { typed = it },
                    enabled = on, // the label is written to the board
                    singleLine = true,
                    keyboardOptions = KeyboardOptions(imeAction = ImeAction.Done),
                    keyboardActions = KeyboardActions(onDone = { focus.clearFocus() }),
                    placeholder = { Text("Label, e.g. left wrist") },
                    textStyle = MaterialTheme.typography.bodyMedium,
                    modifier = Modifier.weight(1f).onFocusChanged {
                        val left = focused && !it.isFocused
                        focused = it.isFocused
                        if (left) commit()
                    },
                )
            }
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(
                    when {
                        card.conn == ConnState.CONNECTING -> "Connecting…"
                        !on -> "Disconnected. Turn the board on and tap Reconnect."
                        card.linkText != null -> "Connected over ${card.linkText}"
                        else -> "Connected"
                    },
                    style = MaterialTheme.typography.bodySmall,
                    color = if (on) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant,
                    modifier = Modifier.weight(1f),
                )
                if (on) rssi?.let { Text("${signalBars(it)} $it dBm", fontFamily = FontFamily.Monospace, style = MaterialTheme.typography.bodySmall) }
            }
            if (on) card.battery?.let { Text(batteryText(it), style = MaterialTheme.typography.bodySmall) }
            if (on) card.firmware?.let {
                Text(it, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
            val list = (card.recList as? ListState.Shown)?.list
            if (on) {
                when {
                    st == null -> Text("Asking the board…")
                    list != null -> RecordingList(s, title, list, card.busy, if (recording) st.seconds else null, asker, hub)
                    else -> Text(statusText(st))
                }
                if (st != null && list != null) {
                    val room = roomState(st, list, rate)
                    Text(
                        room.text,
                        color = if (room.full) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurface,
                        fontWeight = if (room.full) FontWeight.Bold else null,
                    )
                }
                st?.let { elapsedText(it, rate) }?.let { Text(it, color = statusColors().recording, fontWeight = FontWeight.Bold) }
                card.temps?.let { Text(liveTempText(it), style = MaterialTheme.typography.bodySmall) }
            }
            if (recording) {
                LiveChart(s.live, card.liveTick, offset = 0, unit = "m/s²", minSpan = 4f, label = "Acceleration")
                LiveChart(s.live, card.liveTick, offset = 3, unit = "rad/s", minSpan = 1f, label = "Rotation")
            }
            card.error?.let { Text(it, color = MaterialTheme.colorScheme.error) }
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                if (on) {
                    if (recording) {
                        Button(
                            onClick = { hub.launch { s.action { s.stop() } } },
                            enabled = !card.busy,
                            colors = ButtonDefaults.buttonColors(containerColor = RECORDING_RED),
                        ) { Text("Stop") }
                    } else {
                        Button(onClick = { hub.launch { start(s, title, asker) } }, enabled = !card.busy) { Text("Start") }
                    }
                    // the one-recording Delete, unless the list is shown (older firmware, or a failed read)
                    if (showsOldButtons(card.recList)) {
                        OutlinedButton(
                            onClick = { hub.launch { delete(s, title, asker) } },
                            enabled = !card.busy && !recording && st != null && st.state != RecState.IDLE,
                        ) { Text("Delete") }
                    }
                    OutlinedButton(onClick = { s.close() }) { Text("Disconnect") }
                    OutlinedButton(onClick = { hub.launch { powerOff(s, title, recording, asker) } }, enabled = !card.busy) {
                        Text("Power off")
                    }
                } else if (card.conn == ConnState.DISCONNECTED) {
                    Button(onClick = { s.open() }) { Text("Reconnect") }
                    OutlinedButton(onClick = { hub.remove(s) }) { Text("Remove") }
                }
            }
        }
    }
}

private const val LABEL_PAUSE_MS = 1_500L

/** The board's recordings, newest first, each with Delete; the running one has no button. */
@Composable
private fun RecordingList(s: BoardSession, title: String, list: RecList, busy: Boolean, liveSeconds: Double?, asker: Asker, hub: BoardHub) {
    Column {
        list.recordings.forEachIndexed { i, r ->
            if (i > 0) HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
            val text = recordingText(r, liveSeconds)
            val live = r.state == RecState.RECORDING
            Row(Modifier.fillMaxWidth().padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text(text.name, fontWeight = FontWeight.Bold)
                    Text(
                        text.detail,
                        style = MaterialTheme.typography.bodySmall,
                        color = if (live) statusColors().recording else MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                if (!live) {
                    OutlinedButton(
                        onClick = { hub.launch { deleteRecording(s, title, r, asker) } },
                        enabled = !busy,
                        colors = ButtonDefaults.outlinedButtonColors(contentColor = MaterialTheme.colorScheme.error),
                    ) { Text("Delete") }
                }
            }
        }
    }
}

/** Delete on a row: always asks first, louder for a recording not downloaded. */
private suspend fun deleteRecording(s: BoardSession, title: String, r: Recording, asker: Asker) {
    if (!asker.ask(deletePrompt(title, r), if (r.downloaded) "Delete" else "Delete anyway")) return
    s.action { s.deleteRecording(r.number) }
}

private suspend fun start(s: BoardSession, title: String, asker: Asker) {
    var r = s.action { s.start() }
    if (r is StartResult.NeedsForce) {
        if (!asker.ask(forcePrompt(title, r.victim), if (r.victim == null) "Record over" else "Delete and start")) return
        r = s.action { s.start(force = true) }
    }
    if (r is StartResult.Failed) s.showError(r.message)
}

private suspend fun powerOff(s: BoardSession, title: String, recording: Boolean, asker: Asker) {
    if (asker.ask(powerOffQuestion(title, recording), "Power off")) s.powerOff()
}

private suspend fun delete(s: BoardSession, title: String, asker: Asker) {
    val st = s.card.value.status ?: return
    val held = notDownloaded(st)
    val text = "Delete the recording on $title?" + if (held) " It has not been downloaded." else ""
    if (!asker.ask(text, if (held) "Delete anyway" else "Delete")) return
    s.action { s.delete() }
}
