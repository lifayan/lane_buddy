package dev.lapbuddy.bringup.ble

/** A lapbuddy board seen while scanning. */
data class FoundBoard(val name: String, val address: String, val rssi: Int, val lastSeenMs: Long)

/** Boards seen in recent scan results: lapbuddy names only, latest sighting per address. */
class BoardList(private val staleMs: Long = 5_000) {
    private val boards = HashMap<String, FoundBoard>()

    fun seen(name: String?, address: String, rssi: Int, nowMs: Long) {
        if (!isLapbuddyName(name)) return
        boards[address] = FoundBoard(name!!, address, rssi, nowMs)
    }

    /** Boards seen within the last 5 s, strongest signal first. */
    fun visible(nowMs: Long): List<FoundBoard> {
        boards.values.removeAll { nowMs - it.lastSeenMs > staleMs }
        return boards.values.sortedByDescending { it.rssi }
    }

    companion object {
        fun isLapbuddyName(name: String?): Boolean =
            name != null && (name.startsWith("XIAO-") || name.startsWith("SWIM-"))
    }
}
