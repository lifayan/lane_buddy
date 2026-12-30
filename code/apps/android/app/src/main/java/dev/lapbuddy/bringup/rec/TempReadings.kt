package dev.lapbuddy.bringup.rec

import java.util.Locale
import kotlin.math.roundToLong

// A saved report's temperature readings (`report temps N`) and the water temperature worked out
// from them. The same as code/bt-web/js/report-temps.js; the shared cases are "reportTemps" and
// "waterTemp" in code/bt-web/test/protocol-cases.json.

/** One reading, [t] seconds from the recording's start; [imu] and [chip] in °C, null for a sensor
 *  that failed. */
data class TempReading(val t: Double, val imu: Double?, val chip: Double?)

/* Only the board's (IMU) readings taken in a length, this long after the first length started,
 * count: until then the board is still settling to the water. */
const val WATER_SETTLE_S = 300
const val WATER_MIN_READINGS = 3
/* Added to the median; to be set after a swim in water of a known temperature. */
const val WATER_OFFSET_C = 0.0

private fun tenths(value: Double) = (value * 10).roundToLong() // the board's values have one decimal

/** A temperature with one decimal; one that rounds to minus zero is "0.0". */
fun oneDecimal(c: Double): String = String.format(Locale.US, "%.1f", c).let { if (it == "-0.0") "0.0" else it }

/** The readings of the `report temps` reply [lines]; null when the board gave an error (also
 *  after some readings, or for firmware without the command), or the reply is not whole. */
fun collectReportTemps(lines: List<String>): List<TempReading>? {
    val readings = mutableListOf<TempReading>()
    for (line in lines) {
        if (Protocol.parseReportReply(line) is ReportReply.Error) return null
        when (val got = Protocol.parseReportTempsLine(line)) {
            is TempsLine.Reading -> readings.add(got.reading)
            is TempsLine.End -> return readings.takeIf { got.count == it.size }
            null -> {}
        }
    }
    return null
}

/** The estimated water temperature in °C, one decimal, from the readings and the report's lengths
 *  (on the readings' time base); null with too few readings to tell. */
fun waterTemp(readings: List<TempReading>?, lengths: List<SwimLine.Length>): Double? {
    if (readings == null || lengths.isEmpty()) return null
    val settled = tenths(lengths[0].start) + WATER_SETTLE_S * 10
    fun inLength(t: Long) = lengths.any { t >= tenths(it.start) && t <= tenths(it.start) + tenths(it.secs) }
    val water = readings
        .filter { tenths(it.t) >= settled && inLength(tenths(it.t)) }
        .mapNotNull { r -> r.imu?.let(::tenths) }
        .sorted()
    if (water.size < WATER_MIN_READINGS) return null
    val median = (water[(water.size - 1) / 2] + water[water.size / 2]) / 2.0
    return (median + WATER_OFFSET_C * 10).roundToLong() / 10.0
}
