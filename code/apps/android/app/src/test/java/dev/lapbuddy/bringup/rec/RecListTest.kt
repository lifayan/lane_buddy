package dev.lapbuddy.bringup.rec

import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test

/** The card's recording list, as code/bt-web/test/rec-list.test.js tests the page's (without Download). */
class RecListTest {
    /** Replies up to the first line isDone accepts, else throws as the link does on silence. */
    private class Shell(private val lines: List<String>) {
        val sent = mutableListOf<String>()
        suspend fun command(text: String, isDone: (String) -> Boolean): List<String> {
            sent += text
            val end = lines.indexOfFirst(isDone)
            if (end < 0) throw Exception("no reply to '$text'")
            return lines.subList(0, end + 1)
        }
    }

    private fun read(lines: List<String>) = runBlocking { readRecList(Shell(lines)::command) }

    private fun rec(number: Long, state: RecState = RecState.STORED, downloaded: Boolean = false, seconds: Double = 1.0, rateHz: Int = 104, samples: Int = 5) =
        Recording(number, state, samples, rateHz, seconds, downloaded, 1)

    private val items = listOf(
        "rec item 3: stored, 23100 samples, 104 Hz, 222.1 s, downloaded yes, blocks 2",
        "rec item 4: stored (incomplete), 21840 samples, 104 Hz, 210.0 s, downloaded no, blocks 2",
        "rec item 5: recording, 1234 samples, 104 Hz, 11.9 s, downloaded no, blocks 1",
    )

    @Test
    fun rec_list_is_read_up_to_its_end_line_newest_first() = runBlocking {
        val shell = Shell(listOf("$ rec list") + items + listOf("rec list end 3, free 55 of 60 blocks", "later"))
        val r = readRecList(shell::command)!!
        assertEquals(listOf("rec list"), shell.sent)
        assertEquals(listOf(5L, 4L, 3L), r.recordings.map { it.number })
        assertEquals(55, r.free)
        assertEquals(RecState.INCOMPLETE, r.recordings[1].state)
    }

    @Test
    fun a_console_line_in_the_middle_of_the_list_is_skipped() {
        val r = read(listOf(items[0], "rec: stopped, still for 10 min", items[1], "rec list end 2, free 56 of 60 blocks"))!!
        assertEquals(listOf(4L, 3L), r.recordings.map { it.number })
    }

    @Test
    fun an_empty_board_lists_nothing() {
        assertEquals(RecList(emptyList(), 60), read(listOf("rec list end 0, free 60 of 60 blocks")))
    }

    private fun assertThrows(want: String, block: () -> Unit) {
        try {
            block()
            fail("expected an error with '$want'")
        } catch (e: Exception) {
            assertTrue(e.message, e.message!!.contains(want))
        }
    }

    @Test
    fun a_list_missing_a_line_is_refused() =
        assertThrows("incomplete") { read(listOf(items[0], "rec list end 2, free 56 of 60 blocks")) }

    @Test
    fun the_boards_error_is_thrown() = assertThrows("flash error") { read(listOf("rec: error, flash error")) }

    @Test
    fun older_firmware_without_rec_list_gives_null() {
        assertNull(read(listOf("rec: command not found")))
        assertNull(read(listOf("rec: wrong parameter count")))
        assertNull(read(listOf("rec: unknown parameter: list")))
        // or the rec help text, without waiting for the link to time out
        assertNull(read(listOf("rec - Motion recorder: rec [info|start|stop|read|erase|live]", "Subcommands:", "  info   : Recording status")))
    }

    @Test
    fun force_takes_the_oldest_downloaded_recording_first() {
        val list = listOf(rec(9, RecState.RECORDING), rec(8, downloaded = true), rec(7), rec(6, downloaded = true))
        assertEquals(6L, forceVictim(list)!!.number)
    }

    @Test
    fun force_takes_the_oldest_when_none_is_downloaded_never_the_running_one() {
        assertEquals(10L, forceVictim(listOf(rec(12), rec(11, RecState.INCOMPLETE), rec(10)))!!.number)
        assertNull(forceVictim(listOf(rec(2, RecState.RECORDING))))
        assertNull(forceVictim(emptyList()))
    }

    @Test
    fun room_is_free_blocks_of_21840_samples_at_the_rate() {
        assertEquals("Room for about 3 h 30 min", roomText(60, 104))
        assertEquals("Room for about 2 h 41 min", roomText(46, 104)) // 9660 s
        assertEquals("Room for about 3 min", roomText(1, 104))
        assertEquals("Room for about 7 min", roomText(1, 52))
        assertEquals("Room for about 59 min", roomText(17, 104))
        assertEquals(STORAGE_FULL, roomText(0, 104))
    }

    @Test
    fun storage_full_says_delete_in_the_app() {
        // the app has no Download: it says delete only (the page says "download or delete")
        assertEquals("Storage full: delete a recording to record", STORAGE_FULL)
    }

    @Test
    fun start_errors_that_a_force_would_get_past() {
        assertTrue(isStorageFull("storage full (rec start force)"))
        assertTrue(isStorageFull("recording not downloaded (rec start force)")) // older firmware
        assertFalse(isStorageFull("already recording"))
        assertFalse(isStorageFull(null))
    }

    @Test
    fun the_force_prompt_names_the_recording_it_deletes() {
        val t = forcePrompt("XIAO-7D74 (head)", rec(7, seconds = 252.0))
        assertTrue(t, t.startsWith("Storage on XIAO-7D74 (head) is full."))
        assertTrue(t, "recording 7 (4:12, not downloaded)" in t)
        assertTrue("recording 3 (1:00, downloaded)" in forcePrompt("X", rec(3, seconds = 60.0, downloaded = true)))
        // a forced recording keeps forcing at its joins, so it may take more than the one named
        assertEquals(
            "Storage on XIAO-7D74 (head) is full. Start anyway deletes recording 7 (4:12, not downloaded), " +
                "and older recordings too if this one runs out of room.",
            t,
        )
        // older firmware
        assertTrue(forcePrompt("X", null).endsWith("has not been downloaded. Record over it?"))
    }

    @Test
    fun delete_asks_first_louder_for_a_recording_not_downloaded() {
        assertEquals("Delete recording 8 (37:26) from X?", deletePrompt("X", rec(8, seconds = 2246.0, downloaded = true)))
        assertEquals(
            "Recording 7 (4:12) on X has not been downloaded. Delete it from the board anyway?",
            deletePrompt("X", rec(7, seconds = 252.0)),
        )
    }

    @Test
    fun each_row_shows_number_length_rate_and_downloaded() {
        assertEquals(RowText("Recording 8", "37:26 · 104 Hz · downloaded"), recordingText(rec(8, seconds = 2246.0, downloaded = true)))
        assertEquals(RowText("Recording 7", "4:12 · 52 Hz · not downloaded"), recordingText(rec(7, seconds = 252.0, rateHz = 52)))
        assertEquals(
            RowText("Recording 4", "3:30 · 104 Hz · not downloaded · cut off by a reset"),
            recordingText(rec(4, RecState.INCOMPLETE, seconds = 210.0)),
        )
        // the running one shows the time so far, from the 1 s status poll when there is one
        val running = rec(9, RecState.RECORDING, seconds = 11.9)
        assertEquals(RowText("Recording 9", "recording · 12:40"), recordingText(running, 760.0))
        assertEquals(RowText("Recording 9", "recording · 0:12"), recordingText(running))
        assertEquals("1:02:05 · 104 Hz · downloaded", recordingText(rec(1, seconds = 3725.0, downloaded = true)).detail)
    }

    @Test
    fun start_all_asks_once_naming_each_boards_recording() {
        val t = startAllPrompt(listOf(HeldBoard("XIAO-A (head)", rec(7, seconds = 252.0)), HeldBoard("XIAO-B", rec(3, seconds = 60.0))))
        assertTrue(t, t.startsWith("Storage is full on XIAO-A (head) and XIAO-B."))
        assertTrue(t, "XIAO-A (head): recording 7 (4:12, not downloaded)" in t)
        assertTrue(t, "XIAO-B: recording 3 (1:00, not downloaded)" in t)
        assertTrue(t, t.startsWith("Storage is full on XIAO-A (head) and XIAO-B. Start anyway deletes:\n"))
        assertTrue(t, "\nand older recordings too if a recording runs out of room.\n\nCancel" in t)
        assertTrue(t, t.endsWith("Cancel starts only the other boards."))
        // a board without the list (older firmware) keeps the old words
        assertTrue(startAllPrompt(listOf(HeldBoard("OLD", null))).startsWith("OLD has a recording that was not downloaded. Record over and start anyway?"))
        assertTrue(
            startAllPrompt(listOf(HeldBoard("A", null), HeldBoard("B", null), HeldBoard("C", null)))
                .startsWith("A, B and C have recordings that were not downloaded."),
        )
        val mixed = startAllPrompt(listOf(HeldBoard("A", rec(2)), HeldBoard("OLD", null)))
        assertTrue(mixed, "OLD: its recording that was not downloaded" in mixed)
    }

    private val full = RecList(listOf(rec(9, rateHz = 52, seconds = 60.0, samples = 10), rec(8, seconds = 252.0, samples = 10)), free = 0)

    @Test
    fun the_old_buttons_show_unless_a_list_is_shown() {
        assertTrue(showsOldButtons(ListState.OldFirmware))
        assertTrue(showsOldButtons(ListState.Unknown)) // not read yet, or the read failed
        assertFalse(showsOldButtons(ListState.Shown(full)))
        assertFalse(showsOldButtons(ListState.Shown(RecList(emptyList(), 60))))
    }

    @Test
    fun force_a_fresh_list_names_the_victim() {
        assertEquals(ForceChoice.Delete(full.recordings[1]), forceChoice(ListState.Shown(full), readOk = true))
    }

    @Test
    fun force_older_firmware_keeps_the_old_question_with_no_victim() {
        assertEquals(ForceChoice.Delete(null), forceChoice(ListState.OldFirmware, readOk = true))
        assertEquals(ForceChoice.Delete(null), forceChoice(ListState.OldFirmware, readOk = false))
    }

    private fun refused(c: ForceChoice): String = (c as? ForceChoice.Refuse)?.error ?: throw AssertionError("not refused: $c")

    @Test
    fun force_a_failed_list_read_refuses_even_with_an_older_list_in_hand() {
        assertTrue("could not read the list of recordings" in refused(forceChoice(ListState.Shown(full), readOk = false)))
        assertTrue("could not read the list of recordings" in refused(forceChoice(ListState.Unknown, readOk = false)))
        assertTrue("could not read the list of recordings" in refused(forceChoice(ListState.Unknown, readOk = true)))
    }

    @Test
    fun force_nothing_to_delete_refuses() {
        val running = RecList(listOf(rec(3, RecState.RECORDING)), 0)
        assertTrue("no recording" in refused(forceChoice(ListState.Shown(running), readOk = true)))
    }

    private fun status(state: RecState, free: Int?, dropped: Int = 0) =
        RecStatus(state, 0, null, null, null, false, dropped, null, free = free)

    @Test
    fun room_free_from_the_status_poll_when_it_has_one_else_the_list() {
        val list = RecList(emptyList(), 10)
        assertEquals("Nothing recorded. Room for about 2 h 41 min.", roomState(status(RecState.IDLE, 46), list, 104).text)
        assertEquals("Nothing recorded. Room for about 35 min.", roomState(status(RecState.IDLE, null), list, 104).text)
        assertEquals("Nothing recorded. Room for about 35 min.", roomState(null, list, 104).text)
    }

    @Test
    fun room_the_picked_rate_on_an_idle_board_the_running_one_while_recording() {
        val list = RecList(listOf(rec(2, downloaded = true)), 1)
        assertEquals("Room for about 3 min.", roomState(status(RecState.STORED, 1), list, 104).text)
        assertEquals("Room for about 7 min.", roomState(status(RecState.STORED, 1), list, 52).text)
        val running = RecList(listOf(rec(3, RecState.RECORDING, rateHz = 52)), 1)
        assertEquals("Room for about 7 min.", roomState(status(RecState.RECORDING, 1), running, 104).text)
    }

    @Test
    fun room_storage_full_in_the_danger_colour_only_when_not_recording() {
        assertEquals(Room(STORAGE_FULL, full = true), roomState(status(RecState.STORED, 0), full, 104))
        val running = RecList(listOf(rec(3, RecState.RECORDING)), 0)
        assertEquals(Room("No room left after this recording.", full = false), roomState(status(RecState.RECORDING, 0), running, 104))
    }

    @Test
    fun room_dropped_samples_are_added() {
        assertEquals(
            "Room for about 3 h 30 min. 1,200 samples dropped.",
            roomState(status(RecState.STORED, 60, dropped = 1200), RecList(listOf(full.recordings[0]), 60), 104).text,
        )
    }
}
