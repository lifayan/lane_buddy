package dev.lapbuddy.bringup

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.ui.Modifier
import dev.lapbuddy.bringup.ble.LapbuddyBle
import dev.lapbuddy.bringup.ui.ScanRoute

class MainActivity : ComponentActivity() {
    private val resumeCount = mutableIntStateOf(0)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val ble = LapbuddyBle(this)
        setContent {
            MaterialTheme {
                Surface(Modifier.fillMaxSize()) {
                    Surface(Modifier.safeDrawingPadding()) {
                        // The board screen arrives in Task 5; tapping a board does nothing yet.
                        ScanRoute(ble, resumeCount.intValue, onOpen = {})
                    }
                }
            }
        }
    }

    override fun onResume() {
        super.onResume()
        resumeCount.intValue++
    }
}
