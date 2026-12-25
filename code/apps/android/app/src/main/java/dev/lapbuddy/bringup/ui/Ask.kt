package dev.lapbuddy.bringup.ui

import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import kotlinx.coroutines.CompletableDeferred

/** A yes/no question a coroutine can wait on; [Dialog] shows the open one. */
@Stable
class Asker {
    private class Question(val text: String, val yes: String, val answer: CompletableDeferred<Boolean>)
    private var open by mutableStateOf<Question?>(null)

    suspend fun ask(text: String, yes: String): Boolean {
        val q = Question(text, yes, CompletableDeferred())
        open = q
        return try {
            q.answer.await()
        } finally {
            if (open === q) open = null
        }
    }

    @Composable
    fun Dialog() {
        val q = open ?: return
        AlertDialog(
            onDismissRequest = { q.answer.complete(false) },
            text = { Text(q.text) },
            confirmButton = { TextButton(onClick = { q.answer.complete(true) }) { Text(q.yes) } },
            dismissButton = { TextButton(onClick = { q.answer.complete(false) }) { Text("Cancel") } },
        )
    }
}
