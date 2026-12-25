package dev.lapbuddy.bringup.ble

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.content.Context
import android.os.Build
import java.util.UUID
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withTimeoutOrNull

enum class ConnState { CONNECTING, CONNECTED, DISCONNECTED }

/**
 * One GATT link to a board's Nordic UART Service. Connecting starts at construction: request
 * MTU 247, discover services, enable TX notifications, then [state] becomes CONNECTED. Android
 * runs one GATT operation at a time, so writes and RSSI reads share [gattOp].
 */
@SuppressLint("MissingPermission")
class BoardConnection internal constructor(context: Context, device: BluetoothDevice) : Transport {
    private val _state = MutableStateFlow(ConnState.CONNECTING)
    override val state: StateFlow<ConnState> = _state.asStateFlow()

    private val _incoming = MutableSharedFlow<ByteArray>(extraBufferCapacity = 512)
    /** What the board sends (TX notifications), as raw bytes; [BoardLink] makes lines of it. */
    override val incoming: Flow<ByteArray> = _incoming.asSharedFlow()

    private val _rssi = MutableStateFlow<Int?>(null)
    override val rssi: StateFlow<Int?> = _rssi.asStateFlow()

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    private val gattOp = Mutex()
    private var opDone: CompletableDeferred<Int>? = null
    private var rssiDone: CompletableDeferred<Int>? = null
    private var rx: BluetoothGattCharacteristic? = null
    @Volatile private var mtu = 23

    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(gatt: BluetoothGatt, status: Int, newState: Int) {
            if (newState == BluetoothProfile.STATE_CONNECTED && status == BluetoothGatt.GATT_SUCCESS) {
                gatt.requestMtu(REQUESTED_MTU)
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED || status != BluetoothGatt.GATT_SUCCESS) {
                finish()
            }
        }

        override fun onMtuChanged(gatt: BluetoothGatt, mtu: Int, status: Int) {
            if (status == BluetoothGatt.GATT_SUCCESS) this@BoardConnection.mtu = mtu
            gatt.discoverServices()
        }

        override fun onServicesDiscovered(gatt: BluetoothGatt, status: Int) {
            val service = gatt.getService(NUS_SERVICE)
            val tx = service?.getCharacteristic(NUS_TX)
            val cccd = tx?.getDescriptor(CCCD)
            rx = service?.getCharacteristic(NUS_RX)
            if (status != BluetoothGatt.GATT_SUCCESS || rx == null || cccd == null ||
                !gatt.setCharacteristicNotification(tx, true)
            ) {
                close()
                return
            }
            val value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                gatt.writeDescriptor(cccd, value)
            } else {
                @Suppress("DEPRECATION")
                cccd.value = value
                @Suppress("DEPRECATION")
                gatt.writeDescriptor(cccd)
            }
        }

        override fun onDescriptorWrite(gatt: BluetoothGatt, descriptor: BluetoothGattDescriptor, status: Int) {
            if (status != BluetoothGatt.GATT_SUCCESS) {
                close()
                return
            }
            _state.value = ConnState.CONNECTED
            startRssiPolling()
        }

        override fun onCharacteristicChanged(
            gatt: BluetoothGatt, characteristic: BluetoothGattCharacteristic, value: ByteArray,
        ) {
            _incoming.tryEmit(value.copyOf())
        }

        @Deprecated("Called instead of the ByteArray overload below Android 13")
        override fun onCharacteristicChanged(gatt: BluetoothGatt, characteristic: BluetoothGattCharacteristic) {
            @Suppress("DEPRECATION")
            _incoming.tryEmit(characteristic.value.copyOf())
        }

        override fun onCharacteristicWrite(
            gatt: BluetoothGatt, characteristic: BluetoothGattCharacteristic, status: Int,
        ) {
            opDone?.complete(status)
        }

        override fun onReadRemoteRssi(gatt: BluetoothGatt, rssi: Int, status: Int) {
            if (status == BluetoothGatt.GATT_SUCCESS) _rssi.value = rssi
            rssiDone?.complete(status)
        }
    }

    // Deprecated in API 37 in favour of BluetoothGattConnectionSettings, which is 37-only;
    // minSdk is 31, so this overload stays.
    @Suppress("DEPRECATION")
    private val gatt: BluetoothGatt? =
        device.connectGatt(context, false, callback, BluetoothDevice.TRANSPORT_LE)

    init {
        if (gatt == null) _state.value = ConnState.DISCONNECTED
    }

    /** Writes [text] in pieces of at most MTU − 3 bytes; false unless every piece went out. */
    override suspend fun write(text: String): Boolean {
        val payload = text.toByteArray(Charsets.UTF_8)
        val chunk = (mtu - 3).coerceAtLeast(20)
        for (start in payload.indices step chunk) {
            if (!writeChunk(payload.copyOfRange(start, minOf(start + chunk, payload.size)))) return false
        }
        return true
    }

    private suspend fun writeChunk(bytes: ByteArray): Boolean = gattOp.withLock {
        val g = gatt ?: return false
        val c = rx ?: return false
        if (_state.value != ConnState.CONNECTED) return false
        val type = BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
        repeat(WRITE_ATTEMPTS) {
            val done = CompletableDeferred<Int>().also { opDone = it }
            val started = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                g.writeCharacteristic(c, bytes, type) == BluetoothStatusCodes.SUCCESS
            } else {
                @Suppress("DEPRECATION")
                c.writeType = type
                @Suppress("DEPRECATION")
                c.value = bytes
                @Suppress("DEPRECATION")
                g.writeCharacteristic(c)
            }
            if (started) {
                return withTimeoutOrNull(OP_TIMEOUT_MS) { done.await() } == BluetoothGatt.GATT_SUCCESS
            }
            delay(20) // the stack is busy with a previous operation; try again shortly
        }
        false
    }

    private fun startRssiPolling() {
        scope.launch {
            while (isActive && _state.value == ConnState.CONNECTED) {
                gattOp.withLock {
                    val done = CompletableDeferred<Int>().also { rssiDone = it }
                    if (gatt?.readRemoteRssi() == true) withTimeoutOrNull(OP_TIMEOUT_MS) { done.await() }
                }
                delay(1_000)
            }
        }
    }

    /** Disconnects and releases the link. Safe to call more than once. */
    override fun close() {
        runCatching { gatt?.disconnect() }
        finish()
    }

    private fun finish() {
        if (_state.value == ConnState.DISCONNECTED && !scope.isActive) return
        _state.value = ConnState.DISCONNECTED
        _rssi.value = null
        opDone?.cancel()
        rssiDone?.cancel()
        scope.cancel()
        runCatching { gatt?.close() }
    }

    private companion object {
        const val REQUESTED_MTU = 247
        const val OP_TIMEOUT_MS = 2_000L
        const val WRITE_ATTEMPTS = 50
        val NUS_SERVICE: UUID = UUID.fromString("6e400001-b5a3-f393-e0a9-e50e24dcca9e")
        val NUS_RX: UUID = UUID.fromString("6e400002-b5a3-f393-e0a9-e50e24dcca9e")
        val NUS_TX: UUID = UUID.fromString("6e400003-b5a3-f393-e0a9-e50e24dcca9e")
        val CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
    }
}
