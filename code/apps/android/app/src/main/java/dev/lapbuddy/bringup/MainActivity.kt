package dev.lapbuddy.bringup

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.material3.Surface
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.ui.Modifier
import dev.lapbuddy.bringup.ui.AppScreen
import dev.lapbuddy.bringup.ui.LanebuddyTheme

class MainActivity : ComponentActivity() {
    private val resumeCount = mutableIntStateOf(0)
    private val app get() = application as LapbuddyApp

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge() // system bar icons follow the light or dark theme
        setContent {
            LanebuddyTheme {
                Surface(Modifier.fillMaxSize()) {
                    Surface(Modifier.safeDrawingPadding()) {
                        AppScreen(app.hub, app.ble, app.asker, resumeCount.intValue)
                    }
                }
            }
        }
    }

    // Live charts and status polls run only while the app is on screen; boards keep recording.
    override fun onStart() {
        super.onStart()
        app.hub.setVisible(true)
    }

    override fun onStop() {
        app.hub.setVisible(false)
        super.onStop()
    }

    override fun onResume() {
        super.onResume()
        resumeCount.intValue++
    }
}
