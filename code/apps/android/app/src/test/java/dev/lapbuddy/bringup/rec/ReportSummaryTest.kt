package dev.lapbuddy.bringup.rec

import java.io.File
import java.time.ZoneId
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/** The summary numbers of code/bt-web/test/protocol-cases.json "reportSummary", as the web page. */
class ReportSummaryTest {
    private val cases = JSONObject(File(System.getProperty("protocolCases")!!).readText()).getJSONArray("reportSummary")
        .let { a -> List(a.length()) { a.getJSONObject(it) } }

    private fun lines(c: JSONObject) = c.getJSONArray("lines").let { a -> List(a.length()) { a.getString(it) } }

    private fun <T> list(o: JSONObject, key: String, item: (JSONObject) -> T) =
        o.getJSONArray(key).let { a -> List(a.length()) { item(a.getJSONObject(it)) } }

    private fun text(o: JSONObject, key: String) = if (o.has(key)) o.getString(key) else null

    private fun want(o: JSONObject) = ReportSummary(
        strokes = list(o, "strokes") {
            StrokeDistance(it.getString("name"), if (it.isNull("metres")) null else it.getDouble("metres"))
        },
        span = if (o.isNull("span")) null else o.getJSONObject("span").let { TimeSpan(it.getString("from"), it.getString("to")) },
        rests = list(o, "rests") { SetRest(it.getInt("afterLength"), it.getDouble("seconds"), it.getString("text")) },
        tiles = list(o, "tiles") {
            SummaryTile(it.getString("key"), it.getString("label"), it.getString("value"), it.getString("unit"), text(it, "sub"))
        },
    )

    @Test
    fun `every shared case`() {
        for (c in cases) {
            val startMs = if (c.isNull("startMs")) null else c.getLong("startMs")
            val temps = if (c.isNull("temps")) null else Protocol.parseReportTempLine(c.getString("temps"))
            val water = if (!c.has("water") || c.isNull("water")) null else c.getDouble("water")
            val summary = reportSummary(collectReport(lines(c))!!, startMs, temps, ZoneId.of(c.getString("zone")), water)
            assertEquals(c.getString("name"), want(c.getJSONObject("want")), summary)
        }
    }

    @Test
    fun `a water temp that rounds to minus zero shows as 0_0`() {
        val c = cases.first()
        val temps = ReportTemps(SensorTemp(-0.04, -0.01, 0.2), null)
        val tile = reportSummary(collectReport(lines(c))!!, null, temps, ZoneId.of("UTC"), -0.04).tiles.single { it.key == "temp" }
        assertEquals("0.0°", tile.value)
        assertTrue(tile.sub!!, tile.sub!!.startsWith("estimated · board median 0.0°, start 0.0, end 0.2"))
    }
}
