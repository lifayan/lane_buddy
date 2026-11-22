package dev.lapbuddy.bringup.ble

import android.annotation.SuppressLint
import android.bluetooth.BluetoothManager
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.os.SystemClock
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.callbackFlow
import kotlinx.coroutines.launch

/** Thrown into the scan flow when Android refuses to start a scan. */
class ScanFailedException(val code: Int) : Exception("scan failed (error $code)")

/**
 * Plain Android BLE access for lapbuddy boards. Callers must hold BLUETOOTH_SCAN and
 * BLUETOOTH_CONNECT and have Bluetooth on; the UI checks both before using this class.
 */
@SuppressLint("MissingPermission")
class LapbuddyBle(context: Context) {
    private val appContext = context.applicationContext
    private val adapter = appContext.getSystemService(BluetoothManager::class.java).adapter

    /** Nearby XIAO-/SWIM- boards, strongest first, refreshed on every result and once a second. */
    fun scan(): Flow<List<FoundBoard>> = callbackFlow {
        val scanner = adapter?.bluetoothLeScanner ?: throw ScanFailedException(-1)
        val list = BoardList()
        val callback = object : ScanCallback() {
            override fun onScanResult(callbackType: Int, result: ScanResult) {
                val name = result.scanRecord?.deviceName ?: result.device.name
                synchronized(list) {
                    list.seen(name, result.device.address, result.rssi, SystemClock.elapsedRealtime())
                    trySend(list.visible(SystemClock.elapsedRealtime()))
                }
            }

            override fun onScanFailed(errorCode: Int) {
                close(ScanFailedException(errorCode))
            }
        }
        val settings = ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build()
        scanner.startScan(null, settings, callback)
        // Drop boards that went quiet even when no other result arrives.
        launch {
            while (true) {
                delay(1_000)
                synchronized(list) { trySend(list.visible(SystemClock.elapsedRealtime())) }
            }
        }
        awaitClose {
            // stopScan throws if Bluetooth was switched off meanwhile; the scan is gone then anyway.
            runCatching { scanner.stopScan(callback) }
        }
    }

    fun connect(address: String): BoardConnection =
        BoardConnection(appContext, adapter.getRemoteDevice(address))
}
