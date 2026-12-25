package dev.lapbuddy.bringup.ui

import android.Manifest
import android.app.Activity
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothManager
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.net.Uri
import android.provider.Settings
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.Button
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import dev.lapbuddy.bringup.ble.FoundBoard
import dev.lapbuddy.bringup.ble.LapbuddyBle
import kotlinx.coroutines.flow.catch

private val BLE_PERMISSIONS = arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)

/**
 * Scan screen with its preconditions: asks for the Nearby devices permission and for Bluetooth
 * to be on, and only scans when both hold. [resumeCount] changes on every activity resume, so a
 * permission granted in Settings or Bluetooth switched on elsewhere is picked up on return.
 */
@Composable
fun ScanRoute(ble: LapbuddyBle, resumeCount: Int, onBack: () -> Unit, onOpen: (FoundBoard) -> Unit) {
    val context = LocalContext.current
    var granted by remember { mutableStateOf(hasPermissions(context)) }
    var permanentlyDenied by remember { mutableStateOf(false) }
    var bluetoothOn by remember { mutableStateOf(isBluetoothOn(context)) }

    LaunchedEffect(resumeCount) {
        granted = hasPermissions(context)
        bluetoothOn = isBluetoothOn(context)
    }

    val permissionLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) { result ->
        granted = result.values.all { it }
        // Android stops showing the dialog after repeated denials; Settings is the only way then.
        permanentlyDenied = !granted && BLE_PERMISSIONS.none {
            (context as Activity).shouldShowRequestPermissionRationale(it)
        }
    }
    val enableLauncher = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) {
        bluetoothOn = isBluetoothOn(context)
    }

    LaunchedEffect(Unit) {
        if (!granted) permissionLauncher.launch(BLE_PERMISSIONS)
    }

    DisposableEffect(context) {
        val receiver = object : BroadcastReceiver() {
            override fun onReceive(c: Context, intent: Intent) {
                bluetoothOn = isBluetoothOn(context)
            }
        }
        context.registerReceiver(
            receiver, IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED), Context.RECEIVER_NOT_EXPORTED
        )
        onDispose { context.unregisterReceiver(receiver) }
    }

    when {
        !granted -> Blocker(
            "lapbuddy test needs the Nearby devices permission to find boards.",
            "Grant",
        ) {
            if (permanentlyDenied) {
                context.startActivity(
                    Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", context.packageName, null))
                )
            } else {
                permissionLauncher.launch(BLE_PERMISSIONS)
            }
        }
        !bluetoothOn -> Blocker("Bluetooth is off", "Turn on Bluetooth") {
            enableLauncher.launch(Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE))
        }
        else -> {
            var boards by remember { mutableStateOf(emptyList<FoundBoard>()) }
            var error by remember { mutableStateOf<String?>(null) }
            LaunchedEffect(Unit) {
                ble.scan()
                    .catch { error = it.message ?: "scan failed" }
                    .collect { boards = it }
            }
            ScanScreen(boards, error, onBack, onOpen)
        }
    }
}

@Composable
fun ScanScreen(boards: List<FoundBoard>, error: String?, onBack: () -> Unit, onOpen: (FoundBoard) -> Unit) {
    Column(Modifier.fillMaxSize()) {
        Row(Modifier.fillMaxWidth().padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
            TextButton(onClick = onBack) { Text("Back") }
            Text("Add a board", style = MaterialTheme.typography.titleLarge, modifier = Modifier.weight(1f))
            Text(
                if (error == null) "Scanning ●" else "Stopped",
                color = if (error == null) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.error,
            )
        }
        HorizontalDivider()
        if (error != null) {
            Text(error, color = MaterialTheme.colorScheme.error, modifier = Modifier.padding(16.dp))
        }
        LazyColumn(Modifier.weight(1f)) {
            if (boards.isEmpty() && error == null) {
                item { Text("Looking for boards…", Modifier.padding(16.dp)) }
            }
            items(boards, key = { it.address }) { board -> BoardRow(board) { onOpen(board) } }
        }
        HorizontalDivider()
        Text(
            "Only boards named XIAO-* or SWIM-* are shown.",
            style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(16.dp),
        )
    }
}

@Composable
private fun BoardRow(board: FoundBoard, onClick: () -> Unit) {
    Row(
        Modifier.fillMaxWidth().clickable(onClick = onClick).padding(horizontal = 16.dp, vertical = 14.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f)) {
            Text(board.name, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Bold)
            Text(board.address, fontFamily = FontFamily.Monospace, style = MaterialTheme.typography.bodySmall)
        }
        Text("${board.rssi} dBm", fontFamily = FontFamily.Monospace)
        Spacer(Modifier.width(12.dp))
        // Fixed width so the dBm column lines up whatever the bar count.
        Text(signalBars(board.rssi).padEnd(4, ' '), fontFamily = FontFamily.Monospace, modifier = Modifier.width(48.dp))
    }
}

@Composable
private fun Blocker(message: String, button: String, onClick: () -> Unit) {
    Column(
        Modifier.fillMaxSize().padding(24.dp),
        verticalArrangement = Arrangement.Center,
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Text(message, style = MaterialTheme.typography.titleMedium)
        Spacer(Modifier.height(16.dp))
        Button(onClick = onClick) { Text(button) }
    }
}

private fun hasPermissions(context: Context) =
    BLE_PERMISSIONS.all { context.checkSelfPermission(it) == PackageManager.PERMISSION_GRANTED }

private fun isBluetoothOn(context: Context) =
    context.getSystemService(BluetoothManager::class.java).adapter?.isEnabled == true
