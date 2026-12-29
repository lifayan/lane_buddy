package dev.lapbuddy.bringup.rec

import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.Locale
import kotlin.math.roundToInt
import kotlin.math.roundToLong

// The numbers at the top of a swim report, live or saved: distance per stroke, the time span and
// the tiles, as display texts. The same as code/bt-web/js/report-summary.js; the shared cases are
// "reportSummary" in code/bt-web/test/protocol-cases.json.

/** [metres] is null without a pool length. */
data class StrokeDistance(val name: String, val metres: Double?)

/** Local "HH:mm". */
data class TimeSpan(val from: String, val to: String)

data class SummaryTile(val key: String, val label: String, val value: String, val unit: String, val sub: String? = null)

/** The rest after length [afterLength], before the next set: [seconds], and [text] as `M:SS`, or
 *  `H:MM:SS` from an hour. */
data class SetRest(val afterLength: Int, val seconds: Double, val text: String)

data class ReportSummary(
    val strokes: List<StrokeDistance>,
    val span: TimeSpan?,
    val rests: List<SetRest>,
    val tiles: List<SummaryTile>,
)

private const val UNKNOWN = "—"
private val CLOCK = DateTimeFormatter.ofPattern("HH:mm", Locale.US)

private fun tenths(value: Double) = (value * 10).roundToLong() // the board's values have one decimal

private fun degrees(c: Double?) = c?.let { String.format(Locale.US, "%.1f", it) } ?: UNKNOWN

private fun strokeName(stroke: String) = when (stroke) {
    "freestyle" -> "Freestyle"
    "backstroke" -> "Backstroke"
    else -> "Unknown stroke"
}

/* H:MM:SS */
private fun duration(tenths: Long): String {
    val s = (tenths + 5) / 10
    return String.format(Locale.US, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60)
}

/* M:SS under an hour, H:MM:SS from an hour. */
private fun restText(tenths: Long): String {
    val s = (tenths + 5) / 10
    return if (s >= 3600) duration(tenths) else String.format(Locale.US, "%d:%02d", s / 60, s % 60)
}

/** The rests between sets: wherever the set number changes, from the end of the set's last length
 *  (start + time) to the start of the next set's first length. */
fun reportRests(lengths: List<SwimLine.Length>): List<SetRest> =
    lengths.zipWithNext().filter { (a, b) -> a.set != b.set }.map { (a, b) ->
        val gap = (tenths(b.start) - tenths(a.start) - tenths(a.secs)).coerceAtLeast(0)
        SetRest(a.n, gap / 10.0, restText(gap))
    }

/** The sum of the rests, as the Total rest tile shows it. */
fun restTotal(rests: List<SetRest>): String = restText(rests.sumOf { tenths(it.seconds) })

/* The largest distance first; by lengths without a pool length. */
private fun strokeList(lengths: List<SwimLine.Length>) =
    lengths.groupBy { it.stroke }.map { (stroke, of) ->
        val metres = of.mapNotNull { it.metres }.takeIf { it.isNotEmpty() }?.sumOf(::tenths)
        Triple(stroke, metres, of.size)
    }
        .sortedWith(compareByDescending<Triple<String, Long?, Int>> { it.second ?: 0L }.thenByDescending { it.third })
        .map { (stroke, metres) -> StrokeDistance(strokeName(stroke), metres?.let { it / 10.0 }) }

private fun tile(key: String, label: String, value: String?, unit: String = "") =
    if (value == null) SummaryTile(key, label, UNKNOWN, "") else SummaryTile(key, label, value, unit)

/** The summary of [report]. [startMs] is when it started, null when unknown; [temps] are a saved
 *  report's; [water] its estimated water temperature ([waterTemp]), null without one. The temp
 *  tile is Water temp with an estimate, else Board temp with the board's median. */
fun reportSummary(
    report: SwimReport,
    startMs: Long?,
    temps: ReportTemps?,
    zone: ZoneId = ZoneId.systemDefault(),
    water: Double? = null,
): ReportSummary {
    val lengths = report.lengths
    val metres = report.end.metres
    val first = lengths.firstOrNull()
    val lastEnd = lengths.lastOrNull()?.let { tenths(it.start) + tenths(it.secs) } ?: 0
    val swim = lengths.sumOf { tenths(it.secs) }
    val full = lengths.filter { it.full }
    val rests = reportRests(lengths)
    // seconds per 100 m
    val pace = metres?.takeIf { it > 0 }?.let { (swim * 10 / it).roundToInt() }

    val tiles = mutableListOf(
        tile("swim", "Swim time", duration(swim)),
        tile("elapsed", "Elapsed time", first?.let { duration(lastEnd - tenths(it.start)) }),
        tile("distance", "Distance", metres?.let { metresText(it, grouped = true) }, "M"),
        tile("pace", "Avg. pace", pace?.let { String.format(Locale.US, "%d'%02d\"", it / 60, it % 60) }, "/100m"),
        tile("lengths", "Lengths", "${lengths.size}"),
        tile("pool", "Pool length", report.pool?.let { metresText(it, grouped = true) }, "M"),
        tile("sets", "Sets", "${lengths.distinctBy { it.set }.size}"),
        tile("rest", "Total rest", restTotal(rests)),
        tile(
            "strokes", "Avg. strokes",
            full.takeIf { it.isNotEmpty() }?.let { of -> "${of.map { it.strokes }.average().roundToInt()}" },
            "/length",
        ),
    )
    val imu = temps?.imu
    val board = imu?.median?.let { "start ${degrees(imu.start)}, end ${degrees(imu.end)}" }
    val chip = temps?.chip?.median?.let { "chip ${degrees(it)}°" }
    if (water != null) {
        val parts = listOfNotNull(board?.let { "board median ${degrees(imu.median)}°, $it" }, chip).joinToString(", ")
        val sub = listOf("estimated", parts).filter { it.isNotEmpty() }.joinToString(" · ")
        tiles += tile("temp", "Water temp", "${degrees(water)}°").copy(sub = sub)
    } else if (board != null) {
        tiles += tile("temp", "Board temp", "${degrees(imu.median)}°").copy(sub = listOfNotNull(board, chip).joinToString(", "))
    }

    fun clock(ms: Long) = Instant.ofEpochMilli(ms).atZone(zone).format(CLOCK)
    val span = if (startMs == null || first == null) null
    else TimeSpan(clock(startMs + tenths(first.start) * 100), clock(startMs + lastEnd * 100))
    return ReportSummary(strokeList(lengths), span, rests, tiles)
}
