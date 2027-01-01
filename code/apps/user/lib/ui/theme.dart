// The app's colours, following the phone's light or dark mode.
import 'package:material_ui/material_ui.dart';

const _seed = Color(0xFF0077B6); // pool blue

ThemeData _theme(Brightness brightness) => ThemeData(
  colorScheme: ColorScheme.fromSeed(seedColor: _seed, brightness: brightness),
);

final lightTheme = _theme(Brightness.light);
final darkTheme = _theme(Brightness.dark);

/* The developer app's report colours (its ui/Theme.kt). */
typedef _Report = ({Color time, Color distance, Color pace, Color count});

const _Report _light = (
  time: Color(0xFF8A6500),
  distance: Color(0xFF1F5FBF),
  pace: Color(0xFF0B766C),
  count: Color(0xFF6A44C2),
);
const _Report _dark = (
  time: Color(0xFFF2DC3C),
  distance: Color(0xFF5EAAFF),
  pace: Color(0xFF4FD8C8),
  count: Color(0xFFB69CFF),
);

/// The colour of a report tile's number, by the tile's key.
Color tileColor(ThemeData theme, String key) {
  final report = theme.brightness == Brightness.dark ? _dark : _light;
  return switch (key) {
    'swim' || 'elapsed' => report.time,
    'distance' => report.distance,
    'pace' => report.pace,
    'lengths' || 'pool' => report.count,
    _ => theme.colorScheme.onSurface,
  };
}
