package dev.lapbuddy.bringup.rec

import java.util.Locale
import kotlin.math.roundToInt
import kotlin.math.roundToLong

// What a board's card says. Same wording as render() and showBattery() in code/bt-web/js/board.js,
// so the app and the web page describe a board the same way.

/** Seconds as "4:12", or "1:02:03" from an hour up. */
fun clock(seconds: Double): String {
    val t = seconds.coerceAtLeast(0.0).roundToLong()
    val ss = (t % 60).toString().padStart(2, '0')
    if (t < 3600) return "${t / 60}:$ss"
    return "${t / 3600}:${((t / 60) % 60).toString().padStart(2, '0')}:$ss"
}

/** Bytes as "940 bytes", "1.5 kB", "176 kB" or "1.2 MB" (1 kB = 1000 bytes). */
fun size(bytes: Long): String = when {
    bytes < 1000 -> "$bytes bytes"
    bytes < 1_000_000 -> String.format(Locale.US, if (bytes < 10_000) "%.1f kB" else "%.0f kB", bytes / 1e3)
    else -> String.format(Locale.US, "%.1f MB", bytes / 1e6)
}

fun size(bytes: Int): String = size(bytes.toLong())

/** 48210 → "48,210". */
fun count(n: Int): String = String.format(Locale.US, "%,d", n)

/** The card's one-line description of what the board holds. */
fun statusText(s: RecStatus): String {
    if (s.damaged) return "Recording damaged — erase needed."
    val bytes = s.samples.toLong() * Protocol.SAMPLE_SIZE
    var text = when (s.state) {
        RecState.IDLE -> "Nothing recorded."
        RecState.RECORDING -> "Recording, ${count(s.samples)} samples so far (${size(bytes)})."
        RecState.STORED ->
            "${count(s.samples)} samples at ${s.rateHz} Hz, ${String.format(Locale.US, "%.1f", s.seconds ?: 0.0)} s, " +
                "${size(bytes)} to download. " + if (s.downloaded) "Downloaded." else "Not downloaded yet."
        RecState.INCOMPLETE ->
            "${count(s.samples)} samples at ${s.rateHz} Hz, ${size(bytes)} to download. " +
                "Cut off by a reset, but it can still be downloaded."
    }
    if (s.dropped > 0) text += " ${count(s.dropped)} samples dropped."
    return text
}

/** The board holds a recording that would be lost by deleting it. */
fun notDownloaded(s: RecStatus): Boolean = !s.downloaded && !s.damaged && s.state != RecState.IDLE

/** "4:12 recorded (15:58 max)" while recording, null otherwise. */
fun elapsedText(s: RecStatus, fallbackRate: Int): String? {
    if (s.state != RecState.RECORDING) return null
    val secs = s.seconds
    val perS = if (s.samples > 0 && secs != null && secs > 0) s.samples / secs else fallbackRate.toDouble()
    val max = s.maxSamples?.let { clock(it / perS) }
    return "${clock(secs ?: 0.0)} recorded" + if (max != null) " ($max max)" else ""
}

/** A single-cell LiPo: roughly empty at 3.3 V, full at 4.2 V. A rough guide, not a fuel gauge. */
fun batteryPercent(volts: Double): Int = ((volts - 3.3) / (4.2 - 3.3) * 100).roundToInt().coerceIn(0, 100)

fun batteryText(b: Battery): String {
    val v = b.volts
    if (v == null) return if (b.note == "not on this board") "No battery reading on this board" else "Battery: ${b.note}"
    val detail = b.note.ifEmpty { "about ${batteryPercent(v)}%" }
    return "Battery ${String.format(Locale.US, "%.2f", v)} V ($detail)"
}

/** The question before turning a board off; the board saves a running recording itself. */
fun powerOffQuestion(title: String, recording: Boolean): String =
    "Turn off $title?" + (if (recording) " Its recording will be stopped and saved." else "") +
        "\n\nPress its USR button or shake it hard to turn it on again."
