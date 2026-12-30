package dev.lapbuddy.bringup.rec

import java.io.File
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

/** The readings and water estimate of code/bt-web/test/protocol-cases.json "reportTemps" and
 *  "waterTemp", as the web page. */
class TempReadingsTest {
    private val cases = JSONObject(File(System.getProperty("protocolCases")!!).readText())

    private fun objects(a: JSONArray) = List(a.length()) { a.getJSONObject(it) }

    private fun section(name: String) = objects(cases.getJSONObject("reportTemps").getJSONArray(name))

    private fun lines(c: JSONObject) = c.getJSONArray("lines").let { a -> List(a.length()) { a.getString(it) } }

    private fun JSONObject.doubleOrNull(key: String): Double? = if (isNull(key)) null else getDouble(key)

    private fun reading(o: JSONObject) = TempReading(o.getDouble("t"), o.doubleOrNull("imu"), o.doubleOrNull("chip"))

    @Test
    fun `every shared line`() {
        for (c in section("line")) {
            val line = c.getString("line")
            val want = if (c.isNull("want")) null else c.getJSONObject("want").let { w ->
                if (w.getString("kind") == "end") TempsLine.End(w.getInt("count"))
                else TempsLine.Reading(w.getInt("n"), reading(w))
            }
            assertEquals(line, want, Protocol.parseReportTempsLine(line))
            if (want != null) assertNull(line, Protocol.parseReportTempLine(line))
        }
    }

    @Test
    fun `every shared reply`() {
        for (c in section("reply")) {
            val want = if (c.isNull("want")) null else objects(c.getJSONArray("want")).map(::reading)
            assertEquals(c.getString("name"), want, collectReportTemps(lines(c)))
        }
    }

    @Test
    fun `every shared water case`() {
        for (c in objects(cases.getJSONArray("waterTemp"))) {
            val r = c.getJSONArray("readings")
            val readings = List(r.length()) { i ->
                val v = r.getJSONArray(i)
                TempReading(v.getDouble(0), if (v.isNull(1)) null else v.getDouble(1), 31.0)
            }
            val l = c.getJSONArray("lengths")
            val lengths = List(l.length()) { i ->
                val v = l.getJSONArray(i)
                SwimLine.Length(i + 1, 1, v.getDouble(0), v.getDouble(1), 20, true, 0, "freestyle", null, null)
            }
            val want = if (c.isNull("want")) null else c.getDouble("want")
            assertEquals(c.getString("name"), want, waterTemp(readings, lengths))
        }
    }
}
