package dev.lapbuddy.bringup.rec

// The board's recordings (`rec list`): reading the list, the card's decisions about it and the
// texts it shows. A port of code/bt-web/js/rec-list.js without Download (the app does not
// download recordings), tested as the page's is. Firmware with several recordings keeps them in
// 60 blocks of 21,840 samples.

const val BLOCK_SAMPLES = 21_840

/** The page says "download or delete"; the app can only delete. */
const val STORAGE_FULL = "Storage full: delete a recording to record"

/** `rec list`'s recordings, newest first, and the free and reusable blocks. */
data class RecList(val recordings: List<Recording>, val free: Int)

/** What the card knows of the board's list (the page's undefined / null / list). */
sealed interface ListState {
    /** Not read yet, or the last read failed. */
    data object Unknown : ListState
    /** Firmware with one recording and no `rec list`. */
    data object OldFirmware : ListState
    data class Shown(val list: RecList) : ListState
}

private val NOT_KNOWN = Regex("command not found|unknown parameter|wrong parameter") // older firmware's shell

private fun isListDone(line: String) = Protocol.parseRecListLine(line) is RecListLine.End ||
    Protocol.parseError(line) != null || NOT_KNOWN.containsMatchIn(line) ||
    line.trim() == "Subcommands:" // older firmware may print rec's help

/** Reads `rec list` through [command] (text, isDone → lines). Null for older firmware without
 *  the command. Throws the board's error, or when a line went missing. */
suspend fun readRecList(command: suspend (String, (String) -> Boolean) -> List<String>): RecList? {
    val lines = command("rec list", ::isListDone)
    val last = lines.lastOrNull() ?: return null
    Protocol.parseError(last)?.let { throw Exception(it) }
    val end = Protocol.parseRecListLine(last) as? RecListLine.End ?: return null
    val recordings = lines.mapNotNull { Protocol.parseRecListLine(it) as? Recording }
    if (recordings.size != end.count) throw Exception("the recording list arrived incomplete")
    return RecList(recordings.sortedByDescending { it.number }, end.free)
}

/** The recording `rec start … force` deletes, as the board chooses it: the oldest downloaded
 *  one, else the oldest. Never the running one. Null when there is none. */
fun forceVictim(recordings: List<Recording>): Recording? {
    val done = recordings.filter { it.state != RecState.RECORDING }.sortedBy { it.number }
    return done.firstOrNull { it.downloaded } ?: done.firstOrNull()
}

/** "Room for about 2 h 41 min" for this many free blocks at [rateHz], or [STORAGE_FULL]. */
fun roomText(freeBlocks: Int, rateHz: Int): String {
    if (freeBlocks <= 0) return STORAGE_FULL
    val min = freeBlocks.toLong() * BLOCK_SAMPLES / rateHz / 60
    val h = min / 60
    val room = if (h > 0) "$h h" + (if (min % 60 > 0) " ${min % 60} min" else "") else "$min min"
    return "Room for about $room"
}

/** True for a `rec start` error that `force` would get past: storage full, or on older firmware
 *  its one recording not downloaded. */
fun isStorageFull(err: String?): Boolean = err != null && ("storage full" in err || "not downloaded" in err)

/** "recording 7 (4:12, not downloaded)" */
private fun named(r: Recording) = "recording ${r.number} (${clock(r.seconds)}, ${if (r.downloaded) "downloaded" else "not downloaded"})"

/** Start's question before forcing; [victim] null on older firmware with one recording. A forced
 *  recording keeps forcing at its joins, so it may delete more than the one named. */
fun forcePrompt(title: String, victim: Recording?): String =
    if (victim == null) "The recording on $title has not been downloaded. Record over it?"
    else "Storage on $title is full. Start anyway deletes ${named(victim)}, " +
        "and older recordings too if this one runs out of room."

/** A board Start all holds back until asked, and what forcing it deletes (null: older firmware). */
data class HeldBoard(val title: String, val victim: Recording?)

private fun andList(names: List<String>) =
    if (names.size < 2) names.joinToString("") else names.dropLast(1).joinToString(", ") + " and " + names.last()

/** Start all's one question for every board that is full. */
fun startAllPrompt(held: List<HeldBoard>): String {
    val cancel = "\n\nCancel starts only the other boards."
    val titles = andList(held.map { it.title })
    if (held.all { it.victim == null }) {
        val what = if (held.size == 1) "has a recording that was" else "have recordings that were"
        return "$titles $what not downloaded. Record over and start anyway?$cancel"
    }
    val lines = held.joinToString("\n") { "${it.title}: ${it.victim?.let(::named) ?: "its recording that was not downloaded"}" }
    return "Storage is full on $titles. Start anyway deletes:\n$lines\n" +
        "and older recordings too if a recording runs out of room.$cancel"
}

/** Delete's question; louder for a recording not downloaded. */
fun deletePrompt(title: String, r: Recording): String {
    val what = "ecording ${r.number} (${clock(r.seconds)})"
    return if (r.downloaded) "Delete r$what from $title?"
    else "R$what on $title has not been downloaded. Delete it from the board anyway?"
}

/** A row's two texts. */
data class RowText(val name: String, val detail: String)

/** A row's texts; [liveSeconds] is the running recording's time from the status poll, fresher
 *  than the list's. */
fun recordingText(r: Recording, liveSeconds: Double? = null): RowText {
    val name = "Recording ${r.number}"
    if (r.state == RecState.RECORDING) return RowText(name, "recording · ${clock(liveSeconds ?: r.seconds)}")
    val parts = mutableListOf(clock(r.seconds), "${r.rateHz} Hz", if (r.downloaded) "downloaded" else "not downloaded")
    if (r.state == RecState.INCOMPLETE) parts += "cut off by a reset"
    return RowText(name, parts.joinToString(" · "))
}

/* ---------- the card's decisions ---------- */

/** The card's one-recording Delete shows unless a list is shown: on older firmware, and also
 *  while the list is unknown (not read yet, or the read failed), since bare `rec erase` acts on
 *  the newest recording on any firmware. */
fun showsOldButtons(state: ListState): Boolean = state !is ListState.Shown

/** What a forced start would do, after a fresh `rec list` ([readOk] false when it failed). */
sealed interface ForceChoice {
    /** Ask, naming [victim] (null on older firmware, whose question names none). */
    data class Delete(val victim: Recording?) : ForceChoice
    /** Refuse the start, so a recording is never deleted unnamed. */
    data class Refuse(val error: String) : ForceChoice
}

fun forceChoice(state: ListState, readOk: Boolean): ForceChoice {
    if (state == ListState.OldFirmware) return ForceChoice.Delete(null)
    if (!readOk || state !is ListState.Shown) {
        return ForceChoice.Refuse("could not read the list of recordings, so the one a forced start would delete is unknown")
    }
    return forceVictim(state.list.recordings)?.let { ForceChoice.Delete(it) }
        ?: ForceChoice.Refuse("storage full and no recording to delete")
}

/** The line under the list; [full] shows it in the danger colour. */
data class Room(val text: String, val full: Boolean)

/** The room left at the rate the next recording uses (the running one's while recording, else
 *  [pickedRate]), free from the status poll when it has it. Storage full is [Room.full] only
 *  when not recording. */
fun roomState(status: RecStatus?, list: RecList, pickedRate: Int): Room {
    val free = status?.free ?: list.free
    val running = list.recordings.firstOrNull { it.state == RecState.RECORDING }
    val recording = status?.state == RecState.RECORDING || running != null
    var text = when {
        free <= 0 && recording -> "No room left after this recording."
        free <= 0 -> STORAGE_FULL
        else -> "${roomText(free, running?.rateHz ?: pickedRate)}."
    }
    if (list.recordings.isEmpty()) text = "Nothing recorded. $text"
    if (status != null && status.dropped > 0) text += " ${count(status.dropped)} samples dropped."
    return Room(text, free <= 0 && !recording)
}
