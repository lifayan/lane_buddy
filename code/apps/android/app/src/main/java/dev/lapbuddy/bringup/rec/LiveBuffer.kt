package dev.lapbuddy.bringup.rec

import kotlin.math.ceil

/**
 * The newest samples for the live charts: the last [windowS] seconds before the newest sample,
 * by sample index (so a gap after a reconnect drops the old samples). Like LiveStore in
 * code/bt-web/js/chart.js. Not thread-safe: one session's coroutines use it.
 */
class LiveBuffer(val windowS: Int = 10) {
    private val index = ArrayDeque<Int>()
    private val values = ArrayDeque<FloatArray>()
    var rateHz = 104.0
        private set

    fun reset(rateHz: Double) {
        this.rateHz = if (rateHz > 0) rateHz else 104.0
        index.clear()
        values.clear()
    }

    /** Adds the rows of 6 in [samples], the first at sample index [first]; ignores ones it has. */
    fun push(first: Int, samples: FloatArray) {
        val last = index.lastOrNull() ?: -1
        for (k in 0 until samples.size / 6) {
            val i = first + k
            if (i <= last) continue
            index.addLast(i)
            values.addLast(samples.copyOfRange(k * 6, k * 6 + 6))
        }
        val newest = index.lastOrNull() ?: return
        val span = ceil(windowS * rateHz).toInt()
        while (index.first() <= newest - span) {
            index.removeFirst()
            values.removeFirst()
        }
    }

    val newest: Int? get() = index.lastOrNull()

    /** (sample index, 6 values) oldest first. */
    fun rows(): List<Pair<Int, FloatArray>> = index.zip(values)
}
