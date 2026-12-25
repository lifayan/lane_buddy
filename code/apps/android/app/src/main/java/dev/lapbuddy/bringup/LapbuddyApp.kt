package dev.lapbuddy.bringup

import android.app.Application
import dev.lapbuddy.bringup.ble.LapbuddyBle
import dev.lapbuddy.bringup.rec.BoardHub
import dev.lapbuddy.bringup.rec.BoardSession
import dev.lapbuddy.bringup.rec.PrefsLabels
import dev.lapbuddy.bringup.ui.Asker
import kotlinx.coroutines.MainScope

/** Holds the boards for as long as the app runs, so tabs and screen rotation keep the connections. */
class LapbuddyApp : Application() {
    lateinit var ble: LapbuddyBle
        private set
    lateinit var hub: BoardHub
        private set
    /** Questions asked during board actions; lives with the app so a rotation does not lose one. */
    val asker = Asker()

    override fun onCreate() {
        super.onCreate()
        val scope = MainScope()
        ble = LapbuddyBle(this)
        hub = BoardHub(
            newSession = { name, address -> BoardSession(name, address, { ble.connect(address) }, scope, { hub.rate.value }) },
            labels = PrefsLabels(this),
            scope = scope,
        )
    }
}
