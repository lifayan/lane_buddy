package dev.lapbuddy.bringup

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.lifecycle.viewmodel.compose.viewModel
import dev.lapbuddy.bringup.ble.LapbuddyBle
import dev.lapbuddy.bringup.ui.BoardScreen
import dev.lapbuddy.bringup.ui.BoardViewModel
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
                        // Which board is open; session gives every visit its own ViewModel,
                        // so reopening a board makes a fresh connection.
                        var open by rememberSaveable { mutableStateOf<List<String>?>(null) }
                        var session by rememberSaveable { mutableIntStateOf(0) }
                        val board = open
                        if (board == null) {
                            ScanRoute(ble, resumeCount.intValue) { found ->
                                session++
                                open = listOf(found.name, found.address)
                            }
                        } else {
                            val (name, address) = board
                            val vm = viewModel(key = "$address#$session") { BoardViewModel(ble.connect(address)) }
                            val leave = {
                                vm.disconnect()
                                open = null
                            }
                            BackHandler(onBack = leave)
                            BoardScreen(name, vm, onLeave = leave)
                        }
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
