package dev.lapbuddy.bringup.rec

import java.time.Instant
import java.time.ZoneId

// The Reports tab's list and the report screen's texts. The same as code/bt-web/js/report-view.js.

/** A connected board's saved reports as the board lists them (oldest first); null until read. */
data class ReportBoard(val address: String, val name: String, val label: String, val reports: List<ReportListLine.Report>?)

/** One board's group in the list: titled by its label or else its name, reports newest first.
 *  [loaded] once a list was read. */
data class ReportGroup(val address: String, val title: String, val reports: List<ReportListLine.Report>, val loaded: Boolean)

fun reportGroups(boards: List<ReportBoard>): List<ReportGroup> = boards.map { b ->
    ReportGroup(b.address, b.label.ifBlank { b.name }, b.reports.orEmpty().asReversed(), b.reports != null)
}

/** "complete, 10 lengths, 500 m". */
fun reportRowText(report: ReportListLine.Report): String {
    val lengths = "${report.lengths} ${if (report.lengths == 1) "length" else "lengths"}"
    val distance = report.metres?.let { "${metresText(it, grouped = true)} m" } ?: "pool unset"
    return "${report.status}, $lengths, $distance"
}

/** A saved report's start in ms since 1970, null when the board's clock was not set. */
fun reportStartMs(info: ReportListLine.Report): Long? =
    info.time?.let { runCatching { Instant.parse(it).toEpochMilli() }.getOrNull() }

private val DAYS = listOf("Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun")
private val MONTHS = listOf("Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec")

/** The report screen's heading: "Tue, 29 Dec" local, or "Report N" when the time is unknown. */
fun screenTitle(info: ReportListLine.Report, zone: ZoneId = ZoneId.systemDefault()): String {
    val ms = reportStartMs(info) ?: return "Report ${info.number}"
    val at = Instant.ofEpochMilli(ms).atZone(zone)
    return "${DAYS[at.dayOfWeek.value - 1]}, ${at.dayOfMonth} ${MONTHS[at.monthValue - 1]}"
}

/** "Freestyle (450 m)", the name alone without a pool length. */
fun strokeText(stroke: StrokeDistance): String =
    stroke.metres?.let { "${stroke.name} (${metresText(it, grouped = true)} m)" } ?: stroke.name

/** "Pool swim · wrist". */
fun swimKind(position: String): String =
    "Pool swim · ${if (position == "wrist" || position == "head") position else "position unknown"}"

/** The line under the screen's heading: which board and report. */
fun boardLine(title: String, info: ReportListLine.Report): String =
    "$title · report ${info.number}, ${info.status}" + if (info.time == null) ", time unknown" else ""
