package dev.lapbuddy.bringup.ui

/** 1 to 4 bars from a BLE signal strength in dBm. */
fun barCount(rssi: Int): Int = when {
    rssi >= -60 -> 4
    rssi >= -70 -> 3
    rssi >= -85 -> 2
    else -> 1
}

fun signalBars(rssi: Int): String = "▂▄▆█".take(barCount(rssi))
