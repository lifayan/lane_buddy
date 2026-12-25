package dev.lapbuddy.bringup.rec

/** What Start all needs to know about one board. */
data class Board(val id: String, val title: String, val recording: Boolean, val busy: Boolean)

/** A board's answer to `rec start`: its error text, or null once it is recording. */
data class StartReply(val error: String?)

/** Start all's rules, as startAll() in code/bt-web/js/app.js. */
object StartAll {
    /** The connected boards Start all sends to: not recording and not in the middle of an action. */
    fun targets(boards: List<Board>): List<Board> = boards.filter { !it.recording && !it.busy }

    /** The targets that refused because their last recording was not downloaded. */
    fun held(targets: List<Board>, replies: List<StartReply>): List<Board> =
        targets.filterIndexed { i, _ -> replies[i].error?.contains("not downloaded") == true }

    /** The one question asked about all held boards together. */
    fun question(held: List<Board>): String {
        val names = held.joinToString(", ") { it.title }
        val what = if (held.size == 1) {
            "has a recording that was not downloaded. Record over it"
        } else {
            "have recordings that were not downloaded. Record over them"
        }
        return "$names $what and start anyway?\n\nCancel starts only the other boards."
    }

    fun buttonText(idle: Int, connected: Int): String =
        if (idle in 1 until connected) "Start the other $idle" else "Start all"
}
