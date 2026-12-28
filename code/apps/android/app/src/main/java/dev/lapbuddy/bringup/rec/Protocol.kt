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
)

/** The newest samples while recording: rows of 6, ax ay az (m/s²) then gx gy gz (rad/s). */
class LiveChunk(val first: Int, val count: Int, val samples: FloatArray)

/** The battery check's reading; [volts] null when the board could not measure. */
data class Battery(val volts: Double?, val ok: Boolean, val note: String)

/** A `label:` reply; [label] is null for `label: none`. */
data class LabelReply(val label: String?)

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
        )
    }

    private val ERROR = Regex("rec: error, (.*)$")

    /** `rec: error, <reason>` → reason, else null. */
    fun parseError(line: String): String? = ERROR.find(line.trim())?.groupValues?.get(1)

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
