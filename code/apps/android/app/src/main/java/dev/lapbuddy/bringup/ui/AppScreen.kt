package dev.lapbuddy.bringup.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import dev.lapbuddy.bringup.ble.LapbuddyBle
import dev.lapbuddy.bringup.rec.BoardHub

private val TABS = listOf("Boards" to "▦", "Console" to "›_", "Swims" to "≈", "Reports" to "☰")

/** Bottom tabs Boards / Console / Swims / Reports; Add board covers them with the scan list until a board is picked. */
@Composable
fun AppScreen(hub: BoardHub, ble: LapbuddyBle, asker: Asker, resumeCount: Int) {
    asker.Dialog()
    var tab by rememberSaveable { mutableIntStateOf(0) }
    var adding by rememberSaveable { mutableStateOf(false) }
    // the board whose saved report is open on the Reports tab; kept across tab changes
    var reportBoard by rememberSaveable { mutableStateOf<String?>(null) }

    if (adding) {
        BackHandler { adding = false }
        ScanRoute(ble, resumeCount, onBack = { adding = false }) { found ->
            hub.add(found.name, found.address)
            adding = false
            tab = 0
        }
        return
    }
    Scaffold(
        bottomBar = {
            NavigationBar {
                TABS.forEachIndexed { i, (name, mark) ->
                    NavigationBarItem(selected = tab == i, onClick = { tab = i }, icon = { Text(mark) }, label = { Text(name) })
                }
            }
        },
    ) { padding ->
        Box(Modifier.fillMaxSize().padding(padding)) {
            when (tab) {
                0 -> BoardsScreen(hub, asker, onAddBoard = { adding = true })
                1 -> ConsoleScreen(hub)
                2 -> SwimsScreen(hub)
                else -> ReportsScreen(hub, asker, reportBoard) { reportBoard = it }
            }
        }
    }
}
