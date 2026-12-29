package dev.lapbuddy.bringup.ui

import android.content.res.Configuration
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.addPathNodes
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.withStyle
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.lapbuddy.bringup.rec.ReportSummary
import dev.lapbuddy.bringup.rec.SetRest
import dev.lapbuddy.bringup.rec.StrokeDistance
import dev.lapbuddy.bringup.rec.SummaryTile
import dev.lapbuddy.bringup.rec.TimeSpan
import dev.lapbuddy.bringup.rec.strokeText
import dev.lapbuddy.bringup.rec.swimKind

// The summary block of a swim report, live or saved, as the web page's report-view.js: a round swim
// icon with the strokes and time span, then two columns of tiles, label above a big coloured number
// with a small unit, thin lines between the rows.

/* A stroked 32×32 icon from SVG path data; the swim icon is the web page's. */
private fun strokeIcon(name: String, size: Int, width: Float, vararg paths: String, dot: String? = null): ImageVector {
    val b = ImageVector.Builder(name, size.dp, size.dp, size.toFloat(), size.toFloat())
    for (d in paths) {
        b.addPath(
            addPathNodes(d), stroke = SolidColor(Color.Black), strokeLineWidth = width,
            strokeLineCap = StrokeCap.Round, strokeLineJoin = StrokeJoin.Round,
        )
    }
    dot?.let { b.addPath(addPathNodes(it), fill = SolidColor(Color.Black)) }
    return b.build()
}

private const val WAVE = "c2.2 0 2.2-1.6 4.4-1.6s2.2 1.6 4.4 1.6 2.2-1.6 4.4-1.6 2.2 1.6 4.4 1.6 2.2-1.6 4.4-1.6 2.2 1.6 4.4 1.6"

internal val SwimIcon = strokeIcon(
    "swim", 32, 2.4f, "M5 15.5l7.5-4.5 5 4-4.5 3", "M3.5 21.5$WAVE", "M3.5 26.5$WAVE",
    dot = "M20.2 8.5a2.8 2.8 0 1 0 5.6 0a2.8 2.8 0 1 0 -5.6 0",
)
internal val BackIcon = strokeIcon("back", 24, 2.2f, "M15 5l-7 7 7 7")
internal val ShareIcon = strokeIcon("share", 24, 2f, "M12 3v12", "M7.5 7.5L12 3l4.5 4.5", "M5 12v7a2 2 0 0 0 2 2h10a2 2 0 0 0 2-2v-7")

private fun numberColor(key: String, c: ReportColors): Color = when (key) {
    "swim", "elapsed" -> c.time
    "distance" -> c.distance
    "pace" -> c.pace
    "lengths", "pool" -> c.count
    else -> c.ink
}

/** The block for [summary]; [position] as the report gives it. */
@Composable
fun ReportSummaryBlock(summary: ReportSummary, position: String, modifier: Modifier = Modifier) {
    val c = reportColors()
    Column(modifier) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.size(72.dp).background(c.iconBg, CircleShape), contentAlignment = Alignment.Center) {
                Icon(SwimIcon, contentDescription = null, tint = c.icon, modifier = Modifier.size(34.dp))
            }
            Spacer(Modifier.width(16.dp))
            Column {
                Text(swimKind(position), color = c.ink, fontWeight = FontWeight.SemiBold, fontSize = 16.sp)
                for (s in summary.strokes) Text(strokeText(s), color = c.ink, fontSize = 16.sp)
                summary.span?.let { Text("${it.from} – ${it.to}", color = c.muted, fontSize = 16.sp) }
            }
        }
        Spacer(Modifier.size(16.dp))
        for ((row, pair) in summary.tiles.chunked(2).withIndex()) {
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(20.dp)) {
                for (tile in pair) {
                    Column(Modifier.weight(1f)) {
                        if (row > 0) HorizontalDivider(color = c.line)
                        Tile(tile, c)
                    }
                }
                if (pair.size == 1) Spacer(Modifier.weight(1f))
            }
        }
    }
}

@Composable
private fun Tile(tile: SummaryTile, c: ReportColors) {
    val color = numberColor(tile.key, c)
    val small = tile.key == "pace" || tile.key == "strokes"
    // read as one: "Avg. pace, 1'58" /100m"
    Column(Modifier.padding(vertical = 10.dp).semantics(mergeDescendants = true) {}) {
        Text(tile.label, color = c.ink, fontSize = 16.sp, fontWeight = FontWeight.Medium)
        Text(
            buildAnnotatedString {
                append(tile.value)
                if (tile.unit.isNotEmpty()) {
                    withStyle(SpanStyle(fontSize = if (small) 13.sp else 15.sp, fontWeight = if (small) FontWeight.SemiBold else FontWeight.Bold)) {
                        append(" ${tile.unit}")
                    }
                }
            },
            color = color,
            fontSize = 30.sp,
            lineHeight = 34.sp,
            fontWeight = FontWeight.Bold,
        )
        tile.sub?.let { Text(it, color = c.muted, fontSize = 14.sp) }
    }
}

/* ---------- previews ---------- */

private val PREVIEW = ReportSummary(
    strokes = listOf(StrokeDistance("Freestyle", 450.0), StrokeDistance("Backstroke", 50.0)),
    span = TimeSpan("18:13", "18:41"),
    rests = listOf(SetRest(5, 1105.0, "18:25")),
    tiles = listOf(
        SummaryTile("swim", "Swim time", "0:09:51", ""),
        SummaryTile("elapsed", "Elapsed time", "0:28:16", ""),
        SummaryTile("distance", "Distance", "500", "M"),
        SummaryTile("pace", "Avg. pace", "1'58\"", "/100m"),
        SummaryTile("lengths", "Lengths", "10", ""),
        SummaryTile("pool", "Pool length", "50", "M"),
        SummaryTile("sets", "Sets", "2", ""),
        SummaryTile("rest", "Total rest", "18:25", ""),
        SummaryTile("strokes", "Avg. strokes", "22", "/length"),
        SummaryTile("temp", "Board temp", "21.4°", "", "start 21.4, end 21.5, chip 31.8°"),
    ),
)

@Preview(name = "Summary, light", widthDp = 380)
@Preview(name = "Summary, dark", widthDp = 380, uiMode = Configuration.UI_MODE_NIGHT_YES or Configuration.UI_MODE_TYPE_NORMAL)
@Composable
private fun SummaryPreview() {
    LanebuddyTheme {
        ReportTheme {
            Surface(color = reportColors().bg) {
                ReportSummaryBlock(PREVIEW, "wrist", Modifier.padding(16.dp))
            }
        }
    }
}
