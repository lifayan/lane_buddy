package dev.lapbuddy.bringup.rec

import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.Base64

// The board's `rec` shell protocol: status lines, checked live lines, the 12-byte samples and the
// battery check line. A port of code/bt-web/js/protocol.js; both are tested against
// code/bt-web/test/protocol-cases.json. Formats are defined in firmware/recording/bringup/src/logic/rec_format.c.

enum class RecState { IDLE, RECORDING, STORED, INCOMPLETE }

/** The `rec info` status line. Fields the board did not send are null (or false / 0). */
data class RecStatus(
    val state: RecState,
    val samples: Int,
    val rateHz: Int?,
    val seconds: Double?,
    val maxSamples: Int?,
    val downloaded: Boolean,
    val dropped: Int,
    val link: String?,
    /** The stored recording is unreadable: nothing to download or recompute, only erase helps. */
    val damaged: Boolean = false,
    /** Free and reusable blocks (of 60), null on firmware with one recording. */
    val free: Int? = null,
)

/** A line of `rec list`. */
sealed class RecListLine {
    /** One recording; [state] is STORED, INCOMPLETE or RECORDING. Numbers go up to 2^32 - 1. */
    data class Item(
        val number: Long,
        val state: RecState,
        val samples: Int,
        val rateHz: Int,
        val seconds: Double,
        val downloaded: Boolean,
        val blocks: Int,
    ) : RecListLine()
    /** [free]: the free and reusable blocks. */
    data class End(val count: Int, val free: Int) : RecListLine()
}

/** One recording of `rec list`. */
typealias Recording = RecListLine.Item

/** The newest samples while recording: rows of 6, ax ay az (m/s²) then gx gy gz (rad/s). */
class LiveChunk(val first: Int, val count: Int, val samples: FloatArray)

/** The battery check's reading; [volts] null when the board could not measure. */
data class Battery(val volts: Double?, val ok: Boolean, val note: String)

/** A `version` reply. */
data class Version(val major: Int, val minor: Int, val patch: Int)

/** A `label:` reply; [label] is null for `label: none`. */
data class LabelReply(val label: String?)

/** One line of `swim report` or the reply to `swim pool`. What the board leaves out (pool,
 *  breaths, metres) is null. */
sealed class SwimLine {
    data class Position(val position: String) : SwimLine()
    data class Pool(val metres: Double?) : SwimLine()
    data class Length(
        val n: Int,
        val set: Int,
        val start: Double,
        val secs: Double,
        val strokes: Int,
        val full: Boolean,
        val stops: Int,
        /** "freestyle", "backstroke" or "?". */
        val stroke: String,
        val breaths: Int?,
        val metres: Double?,
    ) : SwimLine()
    data class End(val lengths: Int, val full: Int, val metres: Double?, val dropped: Long, val truncated: Boolean) : SwimLine()
}

/** The reply to `clock`: [unix] is null when the board's clock is unset, or with an [error]. */
data class ClockReply(val unix: Long? = null, val error: String? = null)

/** The `temp` reply in °C, null for a sensor that failed. */
data class Temps(val imu: Double?, val chip: Double?)

/** A line of `report list` (and the first of `report show`). */
sealed class ReportListLine {
    /** [time] is UTC ("2026-12-29T09:31:00Z"), null when the board had no clock; [status] is
     *  "complete", "incomplete" or "in progress"; [metres] is null without a pool length. */
    data class Report(val number: Int, val time: String?, val status: String, val lengths: Int, val metres: Double?) :
        ReportListLine()
    data class End(val count: Int, val free: Int, val full: Boolean) : ReportListLine()
}

/** One sensor's temperatures over a saved swim; a value the board did not read is null. */
data class SensorTemp(val median: Double?, val start: Double?, val end: Double?)

/** `report show`'s temperature line; a sensor with nothing read is null. */
data class ReportTemps(val imu: SensorTemp?, val chip: SensorTemp?)

/** A line of `report temps`; an error is a [ReportReply.Error]. */
sealed class TempsLine {
    data class Reading(val n: Int, val reading: TempReading) : TempsLine()
    data class End(val count: Int) : TempsLine()
}

/** The reply to `report delete` or `report pool`, or any report error. */
sealed class ReportReply {
    data class Deleted(val number: Int) : ReportReply()
    data object DeletedAll : ReportReply()
    data class Pool(val number: Int, val metres: Double?) : ReportReply()
    data class Error(val reason: String) : ReportReply()
}

enum class SaveState { SAVING, FULL, ERROR }

/** The line `swim report` adds about saving the swim; [number] only while saving. */
data class SwimSaving(val state: SaveState, val number: Int?)

class CrcMismatch(at: Int) : Exception("CRC mismatch in line at $at")

object Protocol {
    const val SAMPLE_SIZE = 12

    private val CRC_TABLE = LongArray(256) { n ->
        var c = n.toLong()
        repeat(8) { c = if (c and 1L != 0L) 0xEDB88320L xor (c ushr 1) else c ushr 1 }
        c
    }

    /** CRC-32 (IEEE, as zlib.crc32), unsigned. */
    fun crc32(bytes: ByteArray): Long {
        var c = 0xFFFFFFFFL
        for (b in bytes) c = CRC_TABLE[((c xor b.toLong()) and 0xFF).toInt()] xor (c ushr 8)
        return c xor 0xFFFFFFFFL
    }

    private val STATUS_HEAD = Regex("rec: (idle|recording|stored \\(incomplete\\)|stored), (\\d+) samples(.*)$")

    /** The `rec info` status line, or null for any other line. Unknown fields are skipped. */
    fun parseStatus(line: String): RecStatus? {
        val m = STATUS_HEAD.find(line.trim()) ?: return null
        val rest = m.groupValues[3]
        // ", link ..." is always last and has commas of its own
        val linkAt = rest.indexOf(", link ")
        val link = if (linkAt >= 0) rest.substring(linkAt + 7) else null
        val fields = (if (linkAt >= 0) rest.substring(0, linkAt) else rest).split(", ").filter { it.isNotEmpty() }
        fun get(re: Regex): String? = fields.firstNotNullOfOrNull { re.matchEntire(it)?.groupValues?.get(1) }
        return RecStatus(
            state = when (m.groupValues[1]) {
                "idle" -> RecState.IDLE
                "recording" -> RecState.RECORDING
                "stored" -> RecState.STORED
                else -> RecState.INCOMPLETE
            },
            samples = m.groupValues[2].toInt(),
            rateHz = get(Regex("(\\d+) Hz"))?.toInt(),
            seconds = get(Regex("(\\d+(?:\\.\\d+)?) s"))?.toDouble(),
            maxSamples = get(Regex("max (\\d+) samples"))?.toInt(),
            downloaded = get(Regex("downloaded (yes|no)")) == "yes",
            dropped = get(Regex("dropped (\\d+)"))?.toInt() ?: 0,
            link = link,
            damaged = "damaged" in fields,
            free = get(Regex("free (\\d+) of \\d+ blocks"))?.toInt(),
        )
    }

    private val REC_ITEM = Regex(
        "^rec item (\\d+): (recording|stored \\(incomplete\\)|stored), (\\d+) samples, (\\d+) Hz, " +
            "(\\d+(?:\\.\\d+)?) s, downloaded (yes|no), blocks (\\d+)$",
    )
    private val REC_LIST_END = Regex("^rec list end (\\d+), free (\\d+) of \\d+ blocks$")

    /** A line of `rec list`, null for any other line. As parseRecListLine in protocol.js. */
    fun parseRecListLine(line: String): RecListLine? {
        val t = line.trim()
        REC_ITEM.find(t)?.groupValues?.let { g ->
            return RecListLine.Item(
                number = g[1].toLong(),
                state = when (g[2]) {
                    "recording" -> RecState.RECORDING
                    "stored" -> RecState.STORED
                    else -> RecState.INCOMPLETE
                },
                samples = g[3].toInt(),
                rateHz = g[4].toInt(),
                seconds = g[5].toDouble(),
                downloaded = g[6] == "yes",
                blocks = g[7].toInt(),
            )
        }
        val m = REC_LIST_END.find(t) ?: return null
        return RecListLine.End(m.groupValues[1].toInt(), m.groupValues[2].toInt())
    }

    private val ERROR = Regex("rec: error, (.*)$")

    /** `rec: error, <reason>` → reason, else null. */
    fun parseError(line: String): String? = ERROR.find(line.trim())?.groupValues?.get(1)

    /* The board's `version` command (firmware/recording/bringup/src/version_shell.c). */
    private val VERSION = Regex("^version (\\d+)\\.(\\d+)\\.(\\d+)$")

    /** A `version <major>.<minor>.<patch>` line; null for any other line, including the reply of
     *  firmware without the command. */
    fun parseVersion(line: String): Version? {
        val m = VERSION.find(line) ?: return null
        val (major, minor, patch) = m.destructured
        return Version(major.toIntOrNull() ?: return null, minor.toIntOrNull() ?: return null, patch.toIntOrNull() ?: return null)
    }

    /** What a board's details say for a reply line to `version`; null for a line that is not one. */
    fun firmwareText(line: String): String? {
        if (line == "version: command not found") return "Firmware older than 0.0.1"
        return parseVersion(line)?.let { "Firmware ${it.major}.${it.minor}.${it.patch}" }
    }

    /* The board's `label` command (firmware/recording/bringup/src/label.c). */
    private const val LABEL_MAX_BYTES = 40
    private val LABEL = Regex("^label: (.+)$")
    private val LABEL_ERROR = Regex("^label: error, (.*)$")
    private const val LABEL_SAFE = " _.,()+=/-"

    /** A `label: <text>` or `label: none` reply; null for any other line, including an error and
     *  the reply of firmware without the command. */
    fun parseLabel(line: String): LabelReply? {
        val v = LABEL.find(line)?.groupValues?.get(1) ?: return null
        if (v.startsWith("error, ") || v == "command not found") return null
        return LabelReply(if (v == "none") null else v)
    }

    /** `label: error, <reason>` → reason, else null. */
    fun parseLabelError(line: String): String? = LABEL_ERROR.find(line)?.groupValues?.get(1)

    /** The command that stores this label (or clears it, for blank text), null when it is more
     *  than the board takes. As labelCommand in protocol.js: the board's shell drops bytes
     *  >= 0x80 and eats quotes, backslashes and wildcards, so those go as \xHH escapes. */
    fun labelCommand(text: String): String? {
        val bytes = text.trim().toByteArray(Charsets.UTF_8)
        if (bytes.isEmpty()) return "label clear"
        if (bytes.size > LABEL_MAX_BYTES) return null
        val out = bytes.joinToString("") { b ->
            val c = (b.toInt() and 0xFF).toChar()
            if (c in 'a'..'z' || c in 'A'..'Z' || c in '0'..'9' || c in LABEL_SAFE) c.toString()
            else "\\x%02x".format(b.toInt() and 0xFF)
        }
        return "label set \"" + (if (out.startsWith("-")) " " else "") + out + "\""
    }

    private val LIVE = Regex("rec live (\\d+) ([A-Za-z0-9+/=]*) ([0-9a-f]{8})$")

    /** A `rec live <first> <base64> <crc32>` line, null for any other line; throws [CrcMismatch]. */
    fun parseLiveLine(line: String): LiveChunk? {
        val m = LIVE.find(line.trim()) ?: return null
        val at = m.groupValues[1].toInt()
        val bytes = Base64.getDecoder().decode(m.groupValues[2])
        if (crc32(bytes) != m.groupValues[3].toLong(16)) throw CrcMismatch(at)
        val samples = decodeSamples(bytes)
        return LiveChunk(at, samples.size / 6, samples)
    }

    /** Samples as rows of [ax, ay, az (m/s²), gx, gy, gz (rad/s)]; a trailing partial sample is dropped. */
    fun decodeSamples(bytes: ByteArray): FloatArray {
        val n = bytes.size / SAMPLE_SIZE
        val b = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        return FloatArray(n * 6) { i ->
            val raw = b.getShort(i * 2).toFloat()
            if (i % 6 < 3) raw / 100f else raw / 1000f
        }
    }

    private val BATTERY = Regex("\\[(PASS|FAIL|SKIP|WAIT)] battery\\s+(.*)$")
    private val VOLTS = Regex("^(\\d+(?:\\.\\d+)?) V(?:, (.*))?$")

    /** The battery check line ("[PASS] battery  4.10 V"), null for any other line. */
    fun parseBattery(line: String): Battery? {
        val m = BATTERY.find(line.trim()) ?: return null
        val v = VOLTS.find(m.groupValues[2])
        return Battery(
            volts = v?.groupValues?.get(1)?.toDouble(),
            ok = m.groupValues[1] == "PASS",
            note = if (v != null) v.groupValues[2] else m.groupValues[2],
        )
    }

    /* The swim report's lines, formatted in firmware/reporting/src/swim_report.c. */
    private val SWIM_POSITION = Regex("^swim position (wrist|head|\\?)$")
    private val SWIM_POOL = Regex("^swim pool (?:unset|(\\d+(?:\\.\\d)?) m)$")
    private val SWIM_REST = Regex("^swim rest (\\d+(?:\\.\\d)?) s$")
    private val SWIM_LEN = Regex(
        "^swim len (\\d+): set (\\d+), (\\d+\\.\\d) s, (\\d+\\.\\d) s, (\\d+) strokes, (full|part), " +
            "stops (\\d+), stroke (freestyle|backstroke|\\?)(?:, breaths (\\d+))?(?:, (\\d+(?:\\.\\d)?) m)?$",
    )
    private val SWIM_END = Regex("^swim end (\\d+) lengths, (\\d+) full, (?:(\\d+(?:\\.\\d)?) m, )?dropped (\\d+)(, truncated)?$")

    /** The seconds in the reply to `swim rest` ("swim rest 15 s"), null for any other line. */
    fun parseSwimRest(line: String): Double? = SWIM_REST.find(line)?.groupValues?.get(1)?.toDouble()

    /** A swim report or pool line, null for any other line. As parseSwimLine in protocol.js. */
    fun parseSwimLine(line: String): SwimLine? {
        SWIM_POSITION.find(line)?.let { return SwimLine.Position(it.groupValues[1]) }
        SWIM_POOL.find(line)?.let { return SwimLine.Pool(it.groups[1]?.value?.toDouble()) }
        SWIM_LEN.find(line)?.let { m ->
            val g = m.groupValues
            return SwimLine.Length(
                n = g[1].toInt(), set = g[2].toInt(), start = g[3].toDouble(), secs = g[4].toDouble(),
                strokes = g[5].toInt(), full = g[6] == "full", stops = g[7].toInt(), stroke = g[8],
                breaths = m.groups[9]?.value?.toInt(), metres = m.groups[10]?.value?.toDouble(),
            )
        }
        val m = SWIM_END.find(line) ?: return null
        val g = m.groupValues
        return SwimLine.End(g[1].toInt(), g[2].toInt(), m.groups[3]?.value?.toDouble(), g[4].toLong(), m.groups[5] != null)
    }

    /* The clock, temp and report commands. Report lines are formatted in
     * firmware/recording/bringup/src/logic/report_lines.c, the others in logic/clock_temp_fmt.c. */
    private val CLOCK = Regex("^clock (\\d+|unset)$")
    private val CLOCK_ERROR = Regex("^clock: (?:error, (.*)|(command not found))$")

    /** The reply to `clock`, null for any other line. */
    fun parseClockLine(line: String): ClockReply? {
        CLOCK.find(line)?.let { return ClockReply(unix = it.groupValues[1].toLongOrNull()) }
        val m = CLOCK_ERROR.find(line) ?: return null
        return ClockReply(error = m.groups[1]?.value ?: m.groupValues[2])
    }

    private const val DEG = "(-?\\d+\\.\\d|\\?)"
    private const val SENSOR = "$DEG C \\(start $DEG, end $DEG\\)"
    private val TEMP = Regex("^temp imu $DEG C, chip $DEG C$")
    private val REPORT_TEMP = Regex("^report temp imu $SENSOR, chip $SENSOR$")

    /** The `temp` reply, null for any other line. */
    fun parseTempLine(line: String): Temps? =
        TEMP.find(line)?.let { Temps(it.groupValues[1].toDoubleOrNull(), it.groupValues[2].toDoubleOrNull()) }

    private val REPORT = Regex(
        "^report (\\d+): (time unknown|\\d{4}-\\d\\d-\\d\\dT\\d\\d:\\d\\d:\\d\\dZ), (complete|incomplete|in progress), " +
            "(\\d+) lengths, (?:pool unset|(\\d+(?:\\.\\d)?) m)$",
    )
    private val REPORT_END = Regex("^report end (\\d+) reports, (?:(\\d+) free|full)$")

    /** A line of `report list` (also the first of `report show`), null for any other line. */
    fun parseReportListLine(line: String): ReportListLine? {
        REPORT.find(line)?.let { m ->
            val g = m.groupValues
            return ReportListLine.Report(
                number = g[1].toInt(), time = g[2].takeIf { it != "time unknown" }, status = g[3],
                lengths = g[4].toInt(), metres = m.groups[5]?.value?.toDouble(),
            )
        }
        val m = REPORT_END.find(line) ?: return null
        val free = m.groups[2]?.value?.toInt()
        return ReportListLine.End(m.groupValues[1].toInt(), free ?: 0, free == null)
    }

    /** The temperature line of `report show`, null for any other line. */
    fun parseReportTempLine(line: String): ReportTemps? {
        if (line == "report temp none") return ReportTemps(null, null)
        val g = REPORT_TEMP.find(line)?.groupValues ?: return null
        fun sensor(at: Int) =
            if (g[at] == "?") null
            else SensorTemp(g[at].toDoubleOrNull(), g[at + 1].toDoubleOrNull(), g[at + 2].toDoubleOrNull())
        return ReportTemps(sensor(1), sensor(4))
    }

    private val READING = Regex("^report temp (\\d+): (\\d+\\.\\d) s, imu $DEG C, chip $DEG C$")
    private val TEMPS_END = Regex("^report temps end (\\d+)$")

    /** A line of `report temps`, null for any other line. */
    fun parseReportTempsLine(line: String): TempsLine? {
        READING.find(line)?.let {
            val g = it.groupValues
            return TempsLine.Reading(g[1].toInt(), TempReading(g[2].toDouble(), g[3].toDoubleOrNull(), g[4].toDoubleOrNull()))
        }
        return TEMPS_END.find(line)?.let { TempsLine.End(it.groupValues[1].toInt()) }
    }

    private val REPORT_DELETED = Regex("^report (\\d+) deleted$")
    private val REPORT_POOL = Regex("^report (\\d+) pool (?:unset|(\\d+(?:\\.\\d)?) m)$")
    private val REPORT_ERROR = Regex("^report: (?:error, (.*)|(command not found))$")

    /** The reply to `report delete` or `report pool`, or any report error; null for any other line. */
    fun parseReportReply(line: String): ReportReply? {
        if (line == "report deleted all") return ReportReply.DeletedAll
        REPORT_DELETED.find(line)?.let { return ReportReply.Deleted(it.groupValues[1].toInt()) }
        REPORT_POOL.find(line)?.let { return ReportReply.Pool(it.groupValues[1].toInt(), it.groups[2]?.value?.toDouble()) }
        val m = REPORT_ERROR.find(line) ?: return null
        return ReportReply.Error(m.groups[1]?.value ?: m.groupValues[2])
    }

    private val SWIM_SAVING = Regex("^swim (?:saving report (\\d+)|not saved, report storage (full|error))$")

    /** The line `swim report` adds about saving the swim, null for any other line. */
    fun parseSwimSaving(line: String): SwimSaving? {
        val m = SWIM_SAVING.find(line) ?: return null
        m.groups[1]?.let { return SwimSaving(SaveState.SAVING, it.value.toInt()) }
        return SwimSaving(if (m.groupValues[2] == "full") SaveState.FULL else SaveState.ERROR, null)
    }

    private val ANSI = Regex("\u001B\\[[0-9;]*[A-Za-z]")
    private val PROMPT = Regex("^\\w+:~\\$ ?")

    /** A shell line without escapes; the board's echo after its prompt becomes "$ <command>". */
    fun cleanLine(raw: String): String {
        val s = raw.replace(ANSI, "").replace("\r", "").trimEnd()
        return if (PROMPT.containsMatchIn(s)) "$ " + s.replaceFirst(PROMPT, "") else s
    }

    /** True for a one-line `rec ...` reply ("rec: <status>" or "rec: error, ..."). */
    fun isRecReply(line: String): Boolean = line.contains("rec: ")
}
