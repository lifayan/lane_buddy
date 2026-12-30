package dev.lapbuddy.bringup.rec

/**
 * Decides which shell lines reach the console: the traffic the Boards tab makes by itself (status
 * polls, live data, battery reads) is hidden, everything else is shown. A port of onLine() in
 * code/bt-web/js/board.js, without its download rules. The flags say what is running now.
 */
class ConsoleFilter {
    @Volatile var pollRunning = false
    @Volatile var liveRunning = false
    @Volatile var batteryBusy = false
    @Volatile var tempBusy = false
    /** An action (start, stop, delete) is running; its `rec info` refresh is hidden. */
    @Volatile var actionBusy = false
    /** The card's own `rec list` is running; its lines are shown as the list. */
    @Volatile var listBusy = false

    fun show(line: String): Boolean {
        if (batteryBusy && (line == "$ test battery" || Protocol.parseBattery(line) != null)) return false
        if (tempBusy && (line == "$ temp" || Protocol.parseTempLine(line) != null)) return false
        if (line.startsWith("rec live ") || line == "$ rec live" || line.startsWith("$ rec live ")) return false
        if (liveRunning && line == "rec: error, not recording") return false
        if (listBusy && (line == "$ rec list" || Protocol.parseRecListLine(line) != null)) return false
        if (line.startsWith("$ ")) {
            if (line == "$ rec info" && (pollRunning || actionBusy)) return false
            return true
        }
        if (pollRunning && line.startsWith("rec: ") && Protocol.parseStatus(line)?.state == RecState.RECORDING) return false
        return true
    }
}
