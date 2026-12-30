package dev.lapbuddy.bringup.rec

import java.io.File
import java.time.ZoneId
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/** The CSV and file name of code/bt-web/test/protocol-cases.json "reportCsv", as the web page. */
class ReportCsvTest {
    private val cases = JSONObject(File(System.getProperty("protocolCases")!!).readText()).getJSONArray("reportCsv")
        .let { a -> List(a.length()) { a.getJSONObject(it) } }

    private fun lines(c: JSONObject) = c.getJSONArray("lines").let { a -> List(a.length()) { a.getString(it) } }

    private fun info(lines: List<String>) =
        lines.firstNotNullOfOrNull { Protocol.parseReportListLine(it) as? ReportListLine.Report }

    @Test
    fun `every shared case`() {
        for (c in cases) {
            val name = c.getString("name")
            val lines = lines(c)
            val zone = ZoneId.of(c.getString("zone"))
            val info = info(lines)
            val temp = lines.firstNotNullOfOrNull(Protocol::parseReportTempLine)
            val readings = collectReportTemps(lines)
            assertEquals(name, c.getString("csv"), reportCsv(collectReport(lines)!!, info, temp, zone, readings))
            assertEquals(
                name, c.getString("file"),
                reportFileName(c.getString("board"), c.getString("label"), info, c.getLong("now"), zone),
            )
        }
    }

    @Test
    fun `a cell with a comma or a quote is quoted`() {
        val report = collectReport(lines(cases.last()))!!
        val odd = report.copy(lengths = listOf(report.lengths[0].copy(stroke = "a,\"b\"")))
        assertTrue(reportCsv(odd).endsWith(",0,\"a,\"\"b\"\"\",,50,\n"))
    }

    @Test
    fun `a reading that rounds to minus zero is 0_0`() {
        val lines = lines(cases.first { info(lines(it)) != null })
        val csv = reportCsv(collectReport(lines)!!, info(lines), readings = listOf(TempReading(0.0, -0.04, -0.0)))
        assertTrue(csv, csv.endsWith("\n0.0,0.0,0.0\n"))
    }
}
