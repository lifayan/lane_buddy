package dev.lapbuddy.bringup.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.width
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.unit.dp
import dev.lapbuddy.bringup.rec.LiveBuffer
import java.util.Locale
import kotlin.math.abs
import kotlin.math.max

/** Series colours for x, y, z: the web page's, checked for colour-blind separation on white. */
val AXIS_COLORS = listOf(Color(0xFF257DE0), Color(0xFFF47230), Color(0xFF00B894))

/**
 * The last [LiveBuffer.windowS] seconds of three columns (x, y, z from [offset]), newest at the
 * right, scaled to fit with at least [minSpan] of range. [tick] changes when the buffer does.
 */
@Composable
fun LiveChart(live: LiveBuffer, tick: Int, offset: Int, unit: String, minSpan: Float, label: String) {
    val rows = live.rows()
    val newest = rows.lastOrNull()
    val grid = MaterialTheme.colorScheme.outlineVariant // light or dark
    val zero = MaterialTheme.colorScheme.outline
    Column(Modifier.fillMaxWidth()) {
        Canvas(
            Modifier.fillMaxWidth().height(120.dp).semantics { contentDescription = "$label x, y and z over the last ${live.windowS} seconds" },
        ) {
            @Suppress("UNUSED_EXPRESSION") tick // redraw when the buffer changes
            drawRect(grid, style = Stroke(1f))
            if (rows.isEmpty()) return@Canvas
            var lo = Float.MAX_VALUE
            var hi = -Float.MAX_VALUE
            for ((_, v) in rows) for (k in 0..2) {
                lo = minOf(lo, v[offset + k])
                hi = maxOf(hi, v[offset + k])
            }
            val mid = (lo + hi) / 2
            val half = max(hi - lo, minSpan) / 2 * 1.1f
            lo = mid - half
            hi = mid + half
            val span = (live.windowS * live.rateHz).toFloat()
            val last = rows.last().first
            fun x(i: Int) = size.width * (1f - (last - i) / span)
            fun y(v: Float) = size.height * (1f - (v - lo) / (hi - lo))
            if (lo < 0 && hi > 0) drawLine(zero, Offset(0f, y(0f)), Offset(size.width, y(0f)), 1f)
            for (k in 0..2) {
                val path = Path()
                rows.forEachIndexed { n, (i, v) ->
                    if (n == 0) path.moveTo(x(i), y(v[offset + k])) else path.lineTo(x(i), y(v[offset + k]))
                }
                drawPath(path, AXIS_COLORS[k], style = Stroke(2.dp.toPx()))
            }
        }
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text("$label ($unit)", style = MaterialTheme.typography.labelSmall, modifier = Modifier.weight(1f))
            if (newest != null) {
                for (k in 0..2) {
                    Text("■", color = AXIS_COLORS[k], style = MaterialTheme.typography.labelSmall)
                    val v = newest.second[offset + k]
                    Text(
                        " ${"xyz"[k]} ${String.format(Locale.US, "%.2f", if (abs(v) < 0.005f) 0f else v)}",
                        fontFamily = FontFamily.Monospace,
                        style = MaterialTheme.typography.labelSmall,
                    )
                    Spacer(Modifier.width(8.dp))
                }
            }
        }
    }
}
