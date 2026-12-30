package dev.lapbuddy.bringup.ui

import android.content.ContentResolver
import android.content.ContentValues
import android.provider.MediaStore
import android.widget.Toast
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.platform.LocalContext
import dev.lapbuddy.bringup.rec.BoardHub
import dev.lapbuddy.bringup.rec.BoardSession
import dev.lapbuddy.bringup.rec.OpenedReport
import dev.lapbuddy.bringup.rec.SwimReport
import dev.lapbuddy.bringup.rec.reportCsv
import dev.lapbuddy.bringup.rec.reportFileName
import dev.lapbuddy.bringup.rec.savedReportCsv
import kotlin.coroutines.cancellation.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

/** Saves [report] (with [saved] for a saved one) to the phone's Downloads folder and says where. */
@Composable
internal fun DownloadCsvButton(hub: BoardHub, s: BoardSession, report: SwimReport, saved: OpenedReport? = null) {
    val download = rememberDownload(hub, s, report, saved)
    OutlinedButton(onClick = download) { Text("Download report") }
}

/** What Download report does, for a button or the report screen's share icon. */
@Composable
internal fun rememberDownload(hub: BoardHub, s: BoardSession, report: SwimReport, saved: OpenedReport? = null): () -> Unit {
    val context = LocalContext.current.applicationContext
    return {
        hub.launch {
            // a saved report waits for its readings, still on their way just after it opened;
            // closed or switched meanwhile → no file, rather than one without its readings
            val opened = saved?.let {
                s.reportForDownload()?.takeIf { o -> o.info.number == it.info.number } ?: return@launch
            }
            val csv = if (opened != null) savedReportCsv(opened) else reportCsv(report)
            val name = reportFileName(s.name, s.label, opened?.info, System.currentTimeMillis())
            val message = try {
                val stored = withContext(Dispatchers.IO) { saveToDownloads(context.contentResolver, name, csv) }
                "Saved $stored to Downloads"
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                "Could not save $name: ${e.message}"
            }
            Toast.makeText(context, message, Toast.LENGTH_LONG).show()
        }
    }
}

/* Writes a new file in Downloads and returns its name, which Android changes if it is taken.
 * A file that could not be written whole is removed. */
private fun saveToDownloads(resolver: ContentResolver, name: String, text: String): String {
    val values = ContentValues().apply {
        put(MediaStore.Downloads.DISPLAY_NAME, name)
        put(MediaStore.Downloads.MIME_TYPE, "text/csv")
        put(MediaStore.Downloads.IS_PENDING, 1)
    }
    val uri = resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values)
        ?: throw Exception("Downloads refused the file")
    try {
        resolver.openOutputStream(uri)?.use { it.write(text.toByteArray()) } ?: throw Exception("the file did not open")
        resolver.update(uri, ContentValues().apply { put(MediaStore.Downloads.IS_PENDING, 0) }, null, null)
    } catch (e: Exception) {
        resolver.delete(uri, null, null)
        throw e
    }
    // the file is written; a name that cannot be read back is only reported as asked for
    return runCatching {
        resolver.query(uri, arrayOf(MediaStore.Downloads.DISPLAY_NAME), null, null, null)
            ?.use { if (it.moveToFirst()) it.getString(0) else null }
    }.getOrNull() ?: name
}
