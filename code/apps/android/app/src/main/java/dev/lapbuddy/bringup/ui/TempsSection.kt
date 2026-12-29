package dev.lapbuddy.bringup.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextMeasurer
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.lapbuddy.bringup.rec.SwimLine
import dev.lapbuddy.bringup.rec.TempReading
import dev.lapbuddy.bringup.rec.clockText
import dev.lapbuddy.bringup.rec.degreeTicks
import dev.lapbuddy.bringup.rec.lengthAt
import dev.lapbuddy.bringup.rec.minuteTicks
import dev.lapbuddy.bringup.rec.tempRuns
import dev.lapbuddy.bringup.rec.tempsSpan
import java.util.Locale
import kotlin.math.abs

// The report screen's Temperatures section, as the page's (code/bt-web/js/temps-chart.js): a line
// chart of IMU and chip on one °C axis over minutes from the start, swim lengths shaded, a readout
// that follows a finger on the chart; then the readings table, which is the chart's table view.

private val SENSORS = listOf<Pair<String, (TempReading) -> Double?>>("IMU" to { it.imu }, "Chip" to { it.chip })

private fun degrees(c: Double?) = if (c == null) "—" else String.format(Locale.US, "%.1f", c)
private fun tick(v: Double) = if (v % 1.0 == 0.0) "${v.toLong()}" else "$v"

/** The section in a LazyColumn: the heading, legend and chart, then the readings table in a box
 *  of its own that scrolls inside (as the page's), so the screen's item gaps stay out of it.
 *  Nothing without readings (older firmware, or none saved). */
fun LazyListScope.tempsSection(readings: List<TempReading>?, lengths: List<SwimLine.Length>) {
    if (readings.isNullOrEmpty()) return
    item(key = "temps-chart") { TempsChart(readings, lengths) }
    item(key = "temps-table") { TempsTable(readings, lengths) }
}

/* The header, then up to about ten rows in view; more scroll inside, laid out lazily. */
@Composable
private fun TempsTable(readings: List<TempReading>, lengths: List<SwimLine.Length>) {
    Column {
        TempsRow("From start", "IMU °C", "Chip °C", "Length", head = true)
        LazyColumn(Modifier.fillMaxWidth().heightIn(max = 320.dp)) {
            items(readings.size, key = { it }) { i ->
                val r = readings[i]
                TempsRow(clockText(r.t), degrees(r.imu), degrees(r.chip), lengthAt(r.t, lengths)?.toString() ?: "")
            }
        }
    }
}

@Composable
private fun TempsRow(time: String, imu: String, chip: String, length: String, head: Boolean = false) {
    val c = reportColors()
    val color = if (head) c.muted else c.ink
    val weight = if (head) FontWeight.SemiBold else FontWeight.Normal
    Column {
        Row(Modifier.fillMaxWidth().padding(vertical = 4.dp)) {
            for (text in listOf(time, imu, chip, length)) {
                Text(text, color = color, fontWeight = weight, fontSize = 14.sp, textAlign = TextAlign.End, modifier = Modifier.weight(1f))
            }
        }
        HorizontalDivider(color = c.line)
    }
}

@Composable
private fun LegendKey(color: Color, name: String, band: Boolean = false) {
    val c = reportColors()
    Row(verticalAlignment = Alignment.CenterVertically) {
        Box(
            Modifier.size(if (band) 12.dp else 18.dp, if (band) 12.dp else 2.dp)
                .background(color, RoundedCornerShape(if (band) 2.dp else 1.dp)),
        )
        Text(" $name", color = c.ink, fontSize = 14.sp)
    }
}

@Composable
private fun TempsChart(readings: List<TempReading>, lengths: List<SwimLine.Length>) {
    val c = reportColors()
    val measurer = rememberTextMeasurer()
    var at by remember(readings) { mutableStateOf<Int?>(null) }
    val count = "${readings.size} ${if (readings.size == 1) "reading" else "readings"}"
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Text("Temperatures", fontSize = 18.sp, fontWeight = FontWeight.SemiBold, color = c.ink, modifier = Modifier.semantics { heading() })
        Text("$count, minutes from the start", color = c.muted, fontSize = 14.sp)
        Row(horizontalArrangement = Arrangement.spacedBy(16.dp)) {
            LegendKey(c.imu, "IMU")
            LegendKey(c.chip, "Chip")
            LegendKey(c.band, "Swim lengths", band = true)
        }
        // the readout: values first, the time and length after
        val r = at?.let { readings[it] }
        Text(
            if (r == null) "Touch the chart to read a time."
            else "${degrees(r.imu)}° IMU · ${degrees(r.chip)}° chip — +${clockText(r.t)} from start" +
                (lengthAt(r.t, lengths)?.let { ", length $it" } ?: ""),
            color = if (r == null) c.muted else c.ink, fontSize = 14.sp,
            fontWeight = if (r == null) FontWeight.Normal else FontWeight.SemiBold,
        )
        Canvas(
            Modifier.fillMaxWidth().height(210.dp)
                .semantics { contentDescription = "IMU and chip temperature in °C over the recording, swim lengths shaded. The readings are in the table below." }
                .pointerInput(readings) {
                    val left = PAD_LEFT.dp.toPx()
                    val plotW = size.width - left - PAD_RIGHT.dp.toPx()
                    val span = tempsSpan(readings, lengths)
                    fun nearest(x: Float): Int {
                        val t = (x - left) / plotW * span
                        return readings.indices.minBy { abs(readings[it].t - t) }
                    }
                    awaitEachGesture {
                        val down = awaitFirstDown()
                        at = nearest(down.position.x)
                        while (true) {
                            val event = awaitPointerEvent()
                            val change = event.changes.firstOrNull() ?: break
                            if (!change.pressed) break
                            at = nearest(change.position.x)
                        }
                    }
                },
        ) { drawTemps(readings, lengths, at, c, measurer) }
    }
}

private const val PAD_LEFT = 30
private const val PAD_RIGHT = 80
private const val PAD_TOP = 18
private const val PAD_BOTTOM = 24

private fun DrawScope.drawTemps(readings: List<TempReading>, lengths: List<SwimLine.Length>, at: Int?, c: ReportColors, measurer: TextMeasurer) {
    val left = PAD_LEFT.dp.toPx()
    val right = size.width - PAD_RIGHT.dp.toPx()
    val top = PAD_TOP.dp.toPx()
    val bottom = size.height - PAD_BOTTOM.dp.toPx()
    val values = readings.flatMap { listOfNotNull(it.imu, it.chip) }
    val yTicks = degreeTicks(values.minOrNull() ?: 20.0, values.maxOrNull() ?: 30.0)
    val yMin = yTicks.first()
    val yMax = yTicks.last()
    val span = tempsSpan(readings, lengths)
    fun x(t: Double) = (left + t / span * (right - left)).toFloat()
    fun y(v: Double) = (top + (1 - (v - yMin) / (yMax - yMin)) * (bottom - top)).toFloat()
    val tickStyle = TextStyle(color = c.muted, fontSize = 11.sp)
    val endStyle = TextStyle(color = c.ink, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
    fun label(text: String, style: TextStyle, px: Float, py: Float, alignX: Float, alignY: Float = 0.5f) {
        val m = measurer.measure(text, style)
        drawText(m, topLeft = Offset(px - m.size.width * alignX, py - m.size.height * alignY))
    }

    for (l in lengths) {
        val x0 = x(l.start)
        drawRect(c.band, Offset(x0, top), Size((x(l.start + l.secs) - x0).coerceAtLeast(1f), bottom - top))
    }
    for (v in yTicks) {
        drawLine(c.line, Offset(left, y(v)), Offset(right, y(v)), 1f)
        label(tick(v), tickStyle, left - 4.dp.toPx(), y(v), 1f)
    }
    drawLine(c.line, Offset(left, bottom), Offset(right, bottom), 1f)
    label("°C", tickStyle, left - 4.dp.toPx(), top - 10.dp.toPx(), 1f)
    for (m in minuteTicks(span)) label(tick(m), tickStyle, x(m * 60), bottom + 4.dp.toPx(), 0.5f, 0f)
    label("min", tickStyle, right + 4.dp.toPx(), bottom + 4.dp.toPx(), 0f, 0f)

    val line = Stroke(2.dp.toPx(), cap = StrokeCap.Round, join = StrokeJoin.Round)
    val colors = listOf(c.imu, c.chip)
    val ends = SENSORS.map { (_, pick) -> readings.lastOrNull { pick(it) != null }?.let { pick(it)!! } }
    for ((k, sensor) in SENSORS.withIndex()) {
        val pick = sensor.second
        for (run in tempRuns(readings, pick)) {
            if (run.size == 1) {
                dot(colors[k], c.bg, Offset(x(run[0].t), y(pick(run[0])!!)))
                continue
            }
            val path = Path()
            run.forEachIndexed { i, r -> if (i == 0) path.moveTo(x(r.t), y(pick(r)!!)) else path.lineTo(x(r.t), y(pick(r)!!)) }
            drawPath(path, colors[k], style = line)
        }
    }
    // end labels, unless they would touch: then the legend names the lines
    val (a, b) = ends
    val apart = a == null || b == null || abs(y(a) - y(b)) >= 15.dp.toPx()
    if (apart) {
        for ((k, v) in ends.withIndex()) {
            if (v == null) continue
            drawLine(colors[k], Offset(right + 5.dp.toPx(), y(v)), Offset(right + 13.dp.toPx(), y(v)), 2.dp.toPx(), StrokeCap.Round)
            label("${SENSORS[k].first} ${degrees(v)}°", endStyle, right + 16.dp.toPx(), y(v), 0f)
        }
    }
    at?.let { i ->
        val r = readings[i]
        drawLine(c.muted, Offset(x(r.t), top), Offset(x(r.t), bottom), 1f)
        for ((k, sensor) in SENSORS.withIndex()) sensor.second(r)?.let { dot(colors[k], c.bg, Offset(x(r.t), y(it))) }
    }
}

/* A marker: 8 dp across, with a 2 dp ring of the surface. */
private fun DrawScope.dot(color: Color, surface: Color, at: Offset) {
    drawCircle(surface, 6.dp.toPx(), at)
    drawCircle(color, 4.dp.toPx(), at)
}
