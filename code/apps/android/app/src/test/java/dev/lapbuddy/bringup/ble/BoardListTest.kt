package dev.lapbuddy.bringup.ble

import org.junit.Assert.assertEquals
import org.junit.Test

class BoardListTest {
    @Test fun only_xiao_and_swim_names_are_kept() {
        val list = BoardList()
        list.seen("XIAO-EAEA", "AA", -60, 0)
        list.seen("SWIM-3F2A", "BB", -70, 0)
        list.seen("Pixel Buds", "CC", -40, 0)
        list.seen(null, "DD", -40, 0)
        list.seen("xiao-1234", "EE", -40, 0)
        assertEquals(listOf("XIAO-EAEA", "SWIM-3F2A"), list.visible(0).map { it.name })
    }

    @Test fun sorted_by_signal_strongest_first() {
        val list = BoardList()
        list.seen("XIAO-0001", "A", -80, 0)
        list.seen("XIAO-0002", "B", -50, 0)
        list.seen("XIAO-0003", "C", -65, 0)
        assertEquals(listOf(-50, -65, -80), list.visible(0).map { it.rssi })
    }

    @Test fun same_address_is_updated_not_duplicated() {
        val list = BoardList()
        list.seen("XIAO-EAEA", "A", -80, 0)
        list.seen("XIAO-EAEA", "A", -55, 1000)
        assertEquals(listOf(FoundBoard("XIAO-EAEA", "A", -55, 1000)), list.visible(1000))
    }

    @Test fun boards_unseen_for_more_than_5_s_are_dropped() {
        val list = BoardList()
        list.seen("XIAO-0001", "A", -60, 0)
        list.seen("XIAO-0002", "B", -60, 2000)
        assertEquals(listOf("A", "B"), list.visible(5000).map { it.address }.sorted())
        assertEquals(listOf("B"), list.visible(5001).map { it.address })
    }
}
