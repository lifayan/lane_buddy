package dev.lapbuddy.bringup.rec

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class LiveBufferTest {
    private fun rows(n: Int) = FloatArray(n * 6) { it.toFloat() }

    @Test
    fun keeps_only_the_window_before_the_newest() {
        val b = LiveBuffer(windowS = 1)
        b.reset(10.0)
        assertNull(b.newest)
        b.push(0, rows(15))
        assertEquals((5..14).toList(), b.rows().map { it.first })
        assertEquals(listOf(30f, 31f, 32f, 33f, 34f, 35f), b.rows().first().second.toList())
        b.push(100, rows(1))
        assertEquals(listOf(100), b.rows().map { it.first })
        assertEquals(100, b.newest)
    }

    @Test
    fun repeated_samples_are_ignored() {
        val b = LiveBuffer()
        b.reset(104.0)
        b.push(0, rows(3))
        b.push(1, rows(3))
        assertEquals(listOf(0, 1, 2, 3), b.rows().map { it.first })
    }

    @Test
    fun reset_empties_and_sets_rate() {
        val b = LiveBuffer()
        b.push(0, rows(2))
        b.reset(52.0)
        assertEquals(52.0, b.rateHz, 0.0)
        assertEquals(emptyList<Int>(), b.rows().map { it.first })
    }
}
