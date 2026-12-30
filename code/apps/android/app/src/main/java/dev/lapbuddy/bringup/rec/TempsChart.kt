package dev.lapbuddy.bringup.rec

import java.util.Locale
import kotlin.math.ceil
import kotlin.math.floor
import kotlin.math.roundToLong

// What the report screen's Temperatures chart and table are drawn from, the same rules as
// code/bt-web/js/temps-chart.js: a `?` reading breaks its line, ticks at clean steps, times from
// the recording's start.

private val DEGREE_STEPS = listOf(0.5, 1.0, 2.0, 5.0, 10.0, 20.0, 50.0)
private val MINUTE_STEPS = listOf(0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 20.0, 30.0, 60.0, 120.0)

private fun round1(x: Double) = (x * 10).roundToLong() / 10.0

/** The runs of readings with a value for one sensor ([pick]), split at each reading without one. */
fun tempRuns(readings: List<TempReading>, pick: (TempReading) -> Double?): List<List<TempReading>> {
    val runs = mutableListOf<List<TempReading>>()
    var run = mutableListOf<TempReading>()
    for (r in readings) {
        if (pick(r) == null) {
            if (run.isNotEmpty()) runs += run
            run = mutableListOf()
        } else {
            run += r
        }
    }
    if (run.isNotEmpty()) runs += run
    return runs
}

/** The number of the length a reading at [t] s falls in, null outside every length. */
fun lengthAt(t: Double, lengths: List<SwimLine.Length>): Int? =
    lengths.firstOrNull { t >= it.start && t <= it.start + it.secs }?.n

/** M:SS from the recording's start, H:MM:SS from an hour. */
fun clockText(t: Double): String {
    val s = Math.round(t)
    val m = s / 60
    return if (m >= 60) String.format(Locale.US, "%d:%02d:%02d", m / 60, m % 60, s % 60) else String.format(Locale.US, "%d:%02d", m, s % 60)
}

private fun ticks(from: Double, to: Double, step: Double): List<Double> {
    val got = mutableListOf<Double>()
    var i = 0
    while (from + i * step <= to + step / 1000) got += round1(from + i++ * step)
    return got
}

/** The °C axis's ticks over [lo]..[hi]: at most 5 steps, a range of at least 2 °C. */
fun degreeTicks(lo: Double, hi: Double): List<Double> {
    var a = lo
    var b = hi
    if (b - a < 2) { a -= 1; b += 1 }
    val step = DEGREE_STEPS.firstOrNull { (b - a) / it <= 5 } ?: DEGREE_STEPS.last()
    return ticks(floor(a / step) * step, ceil(b / step) * step, step)
}

/** The minutes axis's ticks from 0 to [tMax] seconds: at most 6 steps. */
fun minuteTicks(tMax: Double): List<Double> {
    val minutes = tMax / 60
    val step = MINUTE_STEPS.firstOrNull { minutes / it <= 6 } ?: MINUTE_STEPS.last()
    return ticks(0.0, minutes, step)
}

/** The chart's time span in seconds: the last reading or the last length's end, at least 60 s. */
fun tempsSpan(readings: List<TempReading>, lengths: List<SwimLine.Length>): Double =
    maxOf(60.0, readings.lastOrNull()?.t ?: 0.0, lengths.lastOrNull()?.let { it.start + it.secs } ?: 0.0)

private fun celsius(name: String, c: Double?) = if (c == null) "$name —" else String.format(Locale.US, "%s %.1f °C", name, c)

/** The readout of a reading, the same words as the page's: the sensors, then the time from the
 *  start (not a time of day) and the length it falls in. */
fun readoutText(r: TempReading, lengths: List<SwimLine.Length>): String =
    listOf(celsius("IMU", r.imu), celsius("Chip", r.chip), "+${clockText(r.t)} from start" + (lengthAt(r.t, lengths)?.let { ", length $it" } ?: ""))
        .joinToString(", ")
