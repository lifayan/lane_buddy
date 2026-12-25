package dev.lapbuddy.bringup.rec

import org.junit.Assert.assertEquals
import org.junit.Test

class StartAllTest {
    private val a = Board("a", "XIAO-F89D (Alice)", recording = true, busy = false)
    private val b = Board("b", "XIAO-7D74", recording = false, busy = false)
    private val c = Board("c", "XIAO-1111", recording = false, busy = false)
    private val d = Board("d", "XIAO-2222", recording = false, busy = true)

    @Test
    fun targets_are_idle_boards_not_busy() {
        assertEquals(listOf(b, c), StartAll.targets(listOf(a, b, c, d)))
    }

    @Test
    fun held_are_the_not_downloaded_replies() {
        val replies = listOf(StartReply("recording not downloaded, use force"), StartReply(null))
        assertEquals(listOf(b), StartAll.held(listOf(b, c), replies))
        assertEquals(emptyList<Board>(), StartAll.held(listOf(b, c), listOf(StartReply("flash error"), StartReply(null))))
    }

    @Test
    fun question_for_one_and_for_several() {
        assertEquals(
            "XIAO-F89D (Alice) has a recording that was not downloaded. Record over it and start anyway?\n\n" +
                "Cancel starts only the other boards.",
            StartAll.question(listOf(a)),
        )
        assertEquals(
            "XIAO-F89D (Alice), XIAO-7D74 have recordings that were not downloaded. Record over them and start anyway?\n\n" +
                "Cancel starts only the other boards.",
            StartAll.question(listOf(a, b)),
        )
    }

    @Test
    fun button_text() {
        assertEquals("Start the other 1", StartAll.buttonText(idle = 1, connected = 3))
        assertEquals("Start all", StartAll.buttonText(idle = 3, connected = 3))
        assertEquals("Start all", StartAll.buttonText(idle = 0, connected = 3))
    }
}
