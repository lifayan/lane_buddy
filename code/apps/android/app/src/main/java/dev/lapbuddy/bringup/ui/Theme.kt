package dev.lapbuddy.bringup.ui

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.ui.graphics.Color

/** The app's theme: dark when the phone is. */
@Composable
fun LanebuddyTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = if (isSystemInDarkTheme()) darkColorScheme() else lightColorScheme(), content = content)
}

/**
 * The report surfaces' colours (the Reports tab, the report screen, the live summary block): the
 * web page's `.rs` values in code/bt-web/style.css. Every number colour is at least 4.5:1 on [bg].
 */
@Immutable
data class ReportColors(
    val bg: Color,
    val ink: Color,
    val muted: Color,
    val line: Color,
    val raise: Color,
    val action: Color,
    val danger: Color,
    val iconBg: Color,
    val icon: Color,
    val time: Color,
    val distance: Color,
    val pace: Color,
    val count: Color,
    /** The Temperatures chart: IMU and chip lines (categorical slots 1-2, validated light and dark
     *  as on the page), and the swim lengths' shading. */
    val imu: Color,
    val chip: Color,
    val band: Color,
)

// muted is darker than the page's #557685, which is 4.47:1 on raise (the list's groups); #527381 is
// 4.67:1 on raise and 5.09:1 on bg.
val LightReportColors = ReportColors(
    bg = Color(0xFFFFFFFF), ink = Color(0xFF0E3B53), muted = Color(0xFF527381), line = Color(0xFFD5E5E8),
    raise = Color(0xFFEEF7F8), action = Color(0xFF1D6A86), danger = Color(0xFFCF2F3A),
    iconBg = Color(0xFFDCEDEF), icon = Color(0xFF1D6A86),
    time = Color(0xFF8A6500), distance = Color(0xFF1F5FBF), pace = Color(0xFF0B766C), count = Color(0xFF6A44C2),
    imu = Color(0xFF257DE0), chip = Color(0xFFF47230), band = Color(0xFFE4EFF3),
)

val DarkReportColors = ReportColors(
    bg = Color(0xFF0B1418), ink = Color(0xFFEEF5F7), muted = Color(0xFF9DB3BC), line = Color(0xFF23343B),
    raise = Color(0xFF15242A), action = Color(0xFF7CC7DC), danger = Color(0xFFFF8A8F),
    iconBg = Color(0xFF12343F), icon = Color(0xFF4FD8C8),
    time = Color(0xFFF2DC3C), distance = Color(0xFF5EAAFF), pace = Color(0xFF4FD8C8), count = Color(0xFFB69CFF),
    imu = Color(0xFF338CED), chip = Color(0xFFE76624), band = Color(0xFF16272E),
)

/**
 * Text colours fixed by meaning: check results and the recording time. Each is at least 4.5:1 on
 * the Material surface (#FEF7FF light, #141218 dark) and surfaceContainer (#F3EDF7, #211F26),
 * except light pass at 4.46:1 on surfaceContainer, where it never sits.
 */
@Immutable
data class StatusColors(val pass: Color, val fail: Color, val skip: Color, val wait: Color, val recording: Color)

val LightStatusColors = StatusColors(
    pass = Color(0xFF2E7D32), fail = Color(0xFFC62828), skip = Color(0xFF666666), wait = Color(0xFF9A5B00),
    recording = Color(0xFFC62828),
)

val DarkStatusColors = StatusColors(
    pass = Color(0xFF81C784), fail = Color(0xFFEF9A9A), skip = Color(0xFFBDBDBD), wait = Color(0xFFEF8F00),
    recording = Color(0xFFEF9A9A),
)

@Composable
fun statusColors(): StatusColors = if (isSystemInDarkTheme()) DarkStatusColors else LightStatusColors

@Composable
fun reportColors(): ReportColors = if (isSystemInDarkTheme()) DarkReportColors else LightReportColors

/** The Material colours under a report surface follow its palette: buttons, fields, lines, errors. */
@Composable
fun ReportTheme(content: @Composable () -> Unit) {
    val c = reportColors()
    val scheme = MaterialTheme.colorScheme.copy(
        primary = c.action,
        onPrimary = c.bg,
        background = c.bg,
        onBackground = c.ink,
        surface = c.bg,
        onSurface = c.ink,
        onSurfaceVariant = c.muted,
        surfaceVariant = c.raise,
        outline = c.action,
        outlineVariant = c.line,
        error = c.danger,
    )
    MaterialTheme(colorScheme = scheme, content = content)
}
