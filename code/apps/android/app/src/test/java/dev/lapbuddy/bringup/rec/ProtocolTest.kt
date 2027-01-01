package dev.lapbuddy.bringup.rec

import java.io.File
import kotlin.math.abs
import kotlin.math.max
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test

/**
 * Checks [Protocol] against code/bt-web/test/protocol-cases.json, the cases the web page's tests
 * use too, so the app and the page read the board the same way.
 */
class ProtocolTest {
    private val cases = JSONObject(File(System.getProperty("protocolCases")!!).readText())

    private fun section(name: String): List<JSONObject> {
        val a = cases.getJSONArray(name)
        return List(a.length()) { a.getJSONObject(it) }
    }

    private fun JSONObject.optNullable(key: String): Any? = if (isNull(key)) null else get(key)

    private fun assertNear(want: JSONArray, got: FloatArray, what: String) {
        assertEquals("$what: length", want.length(), got.size)
        for (i in 0 until want.length()) {
            val w = want.getDouble(i)
            assertTrue("$what[$i]: ${got[i]} vs $w", abs(got[i] - w) <= 1e-6 * max(1.0, abs(w)))
        }
    }

    private fun assertThrowsCrc(line: String, parse: (String) -> Any?) {
        try {
            parse(line)
            fail("$line: expected a CRC error")
        } catch (e: CrcMismatch) {
            assertTrue(e.message!!.contains("CRC"))
        }
    }

    @Test
    fun crc32() {
        for (c in section("crc32")) {
            assertEquals(c.getString("ascii"), c.getString("crc").toLong(16), Protocol.crc32(c.getString("ascii").toByteArray()))
        }
    }

    @Test
    fun status() {
        for (c in section("status") + section("damaged")) {
            val line = c.getString("line")
            val got = Protocol.parseStatus(line)
            if (c.isNull("want")) {
                assertNull(line, got)
                continue
            }
            got ?: fail("$line: not read")
            val want = c.getJSONObject("want")
            for (key in want.keys()) {
                val w = want.optNullable(key)
                val g: Any? = when (key) {
                    "state" -> got!!.state.name.lowercase()
                    "samples" -> got!!.samples
                    "rateHz" -> got!!.rateHz
                    "seconds" -> got!!.seconds
                    "maxSamples" -> got!!.maxSamples
                    "downloaded" -> got!!.downloaded
                    "dropped" -> got!!.dropped
                    "link" -> got!!.link
                    "damaged" -> got!!.damaged
                    "free" -> got!!.free
                    else -> fail("unknown field $key")
                }
                if (w is Number && g is Number) assertEquals("$line: $key", w.toDouble(), g.toDouble(), 1e-9)
                else assertEquals("$line: $key", w, g)
            }
        }
    }

    @Test
    fun error() {
        for (c in section("error")) {
            assertEquals(c.getString("line"), c.optNullable("want"), Protocol.parseError(c.getString("line")))
        }
    }

    @Test
    fun live() {
        for (c in section("live")) {
            val line = c.getString("line")
            if (c.has("throws")) {
                assertThrowsCrc(line, Protocol::parseLiveLine)
                continue
            }
            val got = Protocol.parseLiveLine(line)
            if (c.isNull("want")) {
                assertNull(line, got)
                continue
            }
            val want = c.getJSONObject("want")
            assertEquals(line, want.getInt("first"), got!!.first)
            assertEquals(line, want.getInt("count"), got.count)
            assertNear(want.getJSONArray("samples"), got.samples, line)
        }
    }

    @Test
    fun decode() {
        for (c in section("decode")) {
            val b = c.getJSONArray("bytes")
            val bytes = ByteArray(b.length()) { b.getInt(it).toByte() }
            assertNear(c.getJSONArray("want"), Protocol.decodeSamples(bytes), "decode")
        }
    }

    @Test
    fun battery() {
        for (c in section("battery")) {
            val line = c.getString("line")
            val got = Protocol.parseBattery(line)
            if (c.isNull("want")) {
                assertNull(line, got)
                continue
            }
            val want = c.getJSONObject("want")
            val volts = if (want.isNull("volts")) null else want.getDouble("volts")
            assertEquals(line, Battery(volts, want.getBoolean("ok"), want.getString("note")), got)
        }
    }

    @Test
    fun label() {
        for (c in section("label")) {
            val line = c.getString("line")
            val want = if (c.isNull("want")) null else LabelReply(c.getJSONObject("want").optNullable("label") as String?)
            assertEquals(line, want, Protocol.parseLabel(line))
        }
    }

    @Test
    fun swimRest() {
        for (c in section("swimRest")) {
            val line = c.getString("line")
            val want = if (c.isNull("want")) null else c.getJSONObject("want").getDouble("seconds")
            assertEquals(line, want, Protocol.parseSwimRest(line))
        }
    }

    @Test
    fun swim() {
        for (c in section("swim")) {
            val line = c.getString("line")
            assertEquals(line, if (c.isNull("want")) null else swimWant(c.getJSONObject("want")), Protocol.parseSwimLine(line))
        }
    }

    private fun swimWant(w: JSONObject): SwimLine {
        fun metres() = if (w.isNull("metres")) null else w.getDouble("metres")
        return when (val kind = w.getString("kind")) {
            "position" -> SwimLine.Position(w.getString("position"))
            "pool" -> SwimLine.Pool(metres())
            "len" -> SwimLine.Length(
                w.getInt("n"), w.getInt("set"), w.getDouble("start"), w.getDouble("secs"), w.getInt("strokes"),
                w.getBoolean("full"), w.getInt("stops"), w.getString("stroke"),
                if (w.isNull("breaths")) null else w.getInt("breaths"), metres(),
            )
            "end" -> SwimLine.End(w.getInt("lengths"), w.getInt("full"), metres(), w.getLong("dropped"), w.getBoolean("truncated"))
            else -> error("unknown kind $kind")
        }
    }

    @Test
    fun labelError() {
        for (c in section("labelError")) {
            assertEquals(c.getString("line"), c.optNullable("want"), Protocol.parseLabelError(c.getString("line")))
        }
    }

    @Test
    fun version() {
        for (c in section("version")) {
            val line = c.getString("line")
            val want = if (c.isNull("want")) {
                null
            } else {
                c.getJSONObject("want").let { Version(it.getInt("major"), it.getInt("minor"), it.getInt("patch")) }
            }
            assertEquals(line, want, Protocol.parseVersion(line))
        }
    }

    @Test
    fun versionText() {
        for (c in section("versionText")) {
            assertEquals(c.getString("line"), c.optNullable("want"), Protocol.firmwareText(c.getString("line")))
        }
    }

    @Test
    fun labelCommand() {
        for (c in section("labelCommand")) {
            assertEquals(c.getString("text"), c.optNullable("want"), Protocol.labelCommand(c.getString("text")))
        }
    }

    @Test
    fun clean() {
        for (c in section("clean")) {
            assertEquals(c.getString("raw"), c.getString("want"), Protocol.cleanLine(c.getString("raw")))
        }
    }

    /* Each case's parse result against its `want`, built by [expected] (null stays null). */
    private fun check(name: String, expected: (JSONObject) -> Any, parse: (String) -> Any?) {
        for (c in section(name)) {
            val line = c.getString("line")
            assertEquals(line, if (c.isNull("want")) null else expected(c.getJSONObject("want")), parse(line))
        }
    }

    private fun JSONObject.doubleOrNull(key: String): Double? = if (isNull(key)) null else getDouble(key)

    @Test
    fun clock() = check("clock", { w ->
        ClockReply(
            unix = if (w.isNull("unix")) null else w.getLong("unix"),
            error = w.optNullable("error") as String?,
        )
    }, Protocol::parseClockLine)

    @Test
    fun temp() = check("temp", { Temps(it.doubleOrNull("imu"), it.doubleOrNull("chip")) }, Protocol::parseTempLine)

    @Test
    fun recList() = check("recList", { w ->
        if (w.getString("kind") == "end") {
            RecListLine.End(w.getInt("count"), w.getInt("free"))
        } else {
            RecListLine.Item(
                number = w.getLong("number"),
                state = RecState.valueOf(w.getString("state").uppercase()),
                samples = w.getInt("samples"),
                rateHz = w.getInt("rateHz"),
                seconds = w.getDouble("seconds"),
                downloaded = w.getBoolean("downloaded"),
                blocks = w.getInt("blocks"),
            )
        }
    }, Protocol::parseRecListLine)

    @Test
    fun reportList() = check("reportList", { w ->
        if (w.getString("kind") == "end") {
            ReportListLine.End(w.getInt("count"), w.getInt("free"), w.getBoolean("full"))
        } else {
            ReportListLine.Report(
                w.getInt("number"), w.optNullable("time") as String?, w.getString("status"), w.getInt("lengths"),
                w.doubleOrNull("metres"),
            )
        }
    }, Protocol::parseReportListLine)

    @Test
    fun reportTemp() = check("reportTemp", { w ->
        fun sensor(key: String) = if (w.isNull(key)) null else w.getJSONObject(key).let {
            SensorTemp(it.doubleOrNull("median"), it.doubleOrNull("start"), it.doubleOrNull("end"))
        }
        ReportTemps(sensor("imu"), sensor("chip"))
    }, Protocol::parseReportTempLine)

    @Test
    fun reportReply() = check("reportReply", { w ->
        when (val kind = w.getString("kind")) {
            "deleted" -> ReportReply.Deleted(w.getInt("number"))
            "deletedAll" -> ReportReply.DeletedAll
            "pool" -> ReportReply.Pool(w.getInt("number"), w.doubleOrNull("metres"))
            "error" -> ReportReply.Error(w.getString("reason"))
            else -> error("unknown kind $kind")
        }
    }, Protocol::parseReportReply)

    @Test
    fun swimSaving() = check("swimSaving", { w ->
        SwimSaving(
            SaveState.valueOf(w.getString("state").uppercase()),
            if (w.isNull("number")) null else w.getInt("number"),
        )
    }, Protocol::parseSwimSaving)

    @Test
    fun echo_is_not_a_reply() {
        assertFalse(Protocol.isRecReply("$ rec info"))
        assertTrue(Protocol.isRecReply("rec: idle, 0 samples"))
        assertArrayEquals(FloatArray(0), Protocol.decodeSamples(ByteArray(5)), 0f)
    }
}
