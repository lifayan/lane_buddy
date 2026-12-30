package dev.lapbuddy.bringup.rec

import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.Locale

// A swim report as CSV, live or saved: `key,value` summary lines, an empty line, then one row per
// length, and for a saved report with temperature readings an empty line and one row each. The same text as code/bt-web/js/report-csv.js; the shared cases are "reportCsv" in
// code/bt-web/test/protocol-cases.json.

private val COLUMNS =
    listOf("length", "set", "start s", "time s", "strokes", "full", "stops", "stroke", "breaths", "distance m", "rest after s")
private val TEMP_COLUMNS = listOf("time s", "imu C", "chip C")
private val DATE = DateTimeFormatter.ofPattern("yyyy-MM-dd HH:mm", Locale.US)
private val STAMP = DateTimeFormatter.ofPattern("yyyy-MM-dd-HHmm", Locale.US)
private val UNSAFE = Regex("[^A-Za-z0-9_-]+")

private fun cell(text: String) =
    if (text.any { it in ",\"\r\n" }) "\"${text.replace("\"", "\"\"")}\"" else text

/* The board's UTC text in local time, null without one. */
private fun local(time: String?, zone: ZoneId) =
    time?.let { runCatching { Instant.parse(it).atZone(zone) }.getOrNull() }

private fun decimal(value: Double?) = value?.let { String.format(Locale.US, "%.1f", it) } ?: ""

private fun metres(value: Double?) = value?.let { metresText(it) }

private fun sensorRows(name: String, sensor: SensorTemp?) =
    if (sensor == null) emptyList() else listOf(
        "$name temp C" to decimal(sensor.median),
        "$name temp start C" to decimal(sensor.start),
        "$name temp end C" to decimal(sensor.end),
    )

/** The CSV of [report]; a saved report also has its [info] and [temp], and its [readings] (null
 *  for firmware without `report temps`). */
fun reportCsv(
    report: SwimReport,
    info: ReportListLine.Report? = null,
    temp: ReportTemps? = null,
    zone: ZoneId = ZoneId.systemDefault(),
    readings: List<TempReading>? = null,
): String {
    val end = report.end
    val rests = reportRests(report.lengths)
    val restAfter = rests.associateBy { it.afterLength }
    val summary = buildList {
        if (info != null) {
            add("report" to "${info.number}")
            add("date" to (local(info.time, zone)?.format(DATE) ?: "time unknown"))
            add("status" to info.status)
        }
        add("position" to report.position)
        add("pool m" to (metres(report.pool) ?: "unset"))
        add("lengths" to "${end.lengths}")
        add("full lengths" to "${end.full}")
        add("distance m" to (metres(end.metres) ?: ""))
        add("rest time" to restTotal(rests))
        add("dropped samples" to "${end.dropped}")
        if (end.truncated) add("truncated" to "yes")
        if (info != null && temp != null) {
            addAll(sensorRows("imu", temp.imu))
            addAll(sensorRows("chip", temp.chip))
        }
        if (info != null) add("water temp C" to decimal(waterTemp(readings, report.lengths)))
    }
    val rows = report.lengths.map { l ->
        listOf(
            "${l.n}", "${l.set}", decimal(l.start), decimal(l.secs), "${l.strokes}",
            if (l.full) "full" else "part", "${l.stops}", l.stroke, l.breaths?.toString() ?: "",
            metres(l.metres) ?: "", decimal(restAfter[l.n]?.seconds),
        )
    }
    val temps = if (info == null || readings.isNullOrEmpty()) emptyList()
    else listOf(emptyList(), TEMP_COLUMNS) + readings.map { listOf(decimal(it.t), decimal(it.imu), decimal(it.chip)) }
    val table = summary.map { listOf(it.first, it.second) } + listOf(emptyList(), COLUMNS) + rows + temps
    return table.joinToString("") { row -> row.joinToString(",", transform = ::cell) + "\n" }
}

/** lanebuddy-<label or board name>-report-<n>-<local start>.csv for a saved report ([info]), or
 *  -swim-<local time of [now]>.csv for the live one. Only letters, digits, - and _ are kept; a
 *  label with none of them left gives way to the board's name. */
fun reportFileName(
    board: String,
    label: String,
    info: ReportListLine.Report?,
    now: Long,
    zone: ZoneId = ZoneId.systemDefault(),
): String {
    fun safe(text: String) = text.replace(UNSAFE, "-").trim('-')
    val at = if (info != null) local(info.time, zone) else Instant.ofEpochMilli(now).atZone(zone)
    val what = if (info != null) "report-${info.number}" else "swim"
    val who = safe(label).ifEmpty { safe(board) }
    return "lanebuddy-$who-$what-${at?.format(STAMP) ?: "time-unknown"}.csv"
}

/** The CSV of an opened saved report, its readings included. */
fun savedReportCsv(opened: OpenedReport, zone: ZoneId = ZoneId.systemDefault()): String =
    reportCsv(opened.report, opened.info, opened.temp, zone, opened.readings)
