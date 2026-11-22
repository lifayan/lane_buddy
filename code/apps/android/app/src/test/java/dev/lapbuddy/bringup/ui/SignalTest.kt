package dev.lapbuddy.bringup.ui

import org.junit.Assert.assertEquals
import org.junit.Test

class SignalTest {
    @Test fun bars_match_the_design_sketch() {
        assertEquals("▂▄▆█", signalBars(-48))
        assertEquals("▂▄▆", signalBars(-63))
        assertEquals("▂▄", signalBars(-81))
    }

    @Test fun bar_boundaries() {
        assertEquals(4, barCount(-60))
        assertEquals(3, barCount(-61))
        assertEquals(3, barCount(-70))
        assertEquals(2, barCount(-71))
        assertEquals(2, barCount(-85))
        assertEquals(1, barCount(-86))
        assertEquals(1, barCount(-110))
    }
}
