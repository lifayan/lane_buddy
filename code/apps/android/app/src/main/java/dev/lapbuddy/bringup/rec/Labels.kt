package dev.lapbuddy.bringup.rec

import android.content.Context

/** The label a person gives a board (a body position or a swimmer), by board name. "" if none.
 *  The board keeps its own (`label`); these serve boards the phone can't reach or that can't. */
interface Labels {
    fun get(name: String): String
    /** A blank label removes it. */
    fun set(name: String, label: String)
}

/** Labels kept on this phone. */
class PrefsLabels(context: Context) : Labels {
    private val prefs = context.applicationContext.getSharedPreferences("labels", Context.MODE_PRIVATE)

    override fun get(name: String): String = prefs.getString(key(name), null) ?: ""

    override fun set(name: String, label: String) {
        val edit = prefs.edit()
        if (label.isBlank()) edit.remove(key(name)) else edit.putString(key(name), label.trim())
        edit.apply()
    }

    private fun key(name: String) = "board-label:$name"
}
