// The numbers at the top of a swim report, as display texts: code/bt-web/js/report-summary.js,
// and the temperature readings' functions of report-temps.js. The web page, the Android app and
// this one are held to the "reportSummary", "reportTemps" and "waterTemp" cases in
// code/bt-web/test/protocol-cases.json.
import '../board/board_client.dart' show BoardReport;
import '../board/protocol.dart';

const _unknown = '—';
const _strokes = {
  'freestyle': 'Freestyle',
  'backstroke': 'Backstroke',
  '?': 'Unknown stroke',
};

/// Only the board's (IMU) readings taken in a length, this long after the first length started,
/// count: until then the board is still settling to the water.
const _waterSettleS = 300;
const _waterMinReadings = 3;

/// Added to the median; to be set after a swim in water of a known temperature.
const _waterOffsetC = 0.0;

class StrokeDistance {
  const StrokeDistance(this.name, this.metres);

  final String name;

  /// Null without a pool length.
  final num? metres;
}

/// The local times of day, HH:mm, a swim's lengths span.
class TimeSpan {
  const TimeSpan(this.from, this.to);

  final String from;
  final String to;
}

/// The rest between two sets.
class Rest {
  const Rest(this.afterLength, this.seconds, this.text);

  final int afterLength;
  final num seconds;
  final String text;
}

class Tile {
  const Tile(this.key, this.label, this.value, [this.unit = '', this.sub]);

  final String key;
  final String label;
  final String value;
  final String unit;

  /// A second line, on the temperature tile only.
  final String? sub;
}

class ReportSummary {
  const ReportSummary({
    required this.strokes,
    required this.span,
    required this.rests,
    required this.tiles,
  });

  final List<StrokeDistance> strokes;

  /// Null when the start is unknown or there is no length.
  final TimeSpan? span;
  final List<Rest> rests;
  final List<Tile> tiles;
}

// JavaScript's Math.round: halves go up, also below zero.
int _round(num x) => (x + 0.5).floor();

int _tenths(num x) => _round(x * 10); // the board's values have one decimal

String _two(int n) => '$n'.padLeft(2, '0');

/// A number as JavaScript's toLocaleString('en-US') writes it: "1,500", "66.6".
String metresText(num m) {
  final parts = m.toStringAsFixed(3).replaceFirst(RegExp(r'\.?0+$'), '');
  final dot = parts.indexOf('.');
  final whole = dot < 0 ? parts : parts.substring(0, dot);
  return whole.replaceAll(RegExp(r'(?<=\d)(?=(\d{3})+$)'), ',') +
      (dot < 0 ? '' : parts.substring(dot));
}

/// A temperature with one decimal; one that rounds to minus zero is "0.0".
String oneDecimal(num c) {
  final text = c.toStringAsFixed(1);
  return text == '-0.0' ? '0.0' : text;
}

String _degrees(num? c) => c == null ? _unknown : oneDecimal(c);

/// H:MM:SS
String _duration(int tenths) {
  final s = _round(tenths / 10);
  return '${s ~/ 3600}:${_two(s ~/ 60 % 60)}:${_two(s % 60)}';
}

/// M:SS under an hour, H:MM:SS from an hour.
String _restText(int tenths) {
  final s = _round(tenths / 10);
  return s >= 3600 ? _duration(tenths) : '${s ~/ 60}:${_two(s % 60)}';
}

/// The rests added up, as a rest is written.
String restTotal(List<Rest> rests) =>
    _restText(rests.fold(0, (sum, x) => sum + _tenths(x.seconds)));

/// HH:mm, in the phone's zone or at [utcOffset].
String _clock(int ms, Duration? utcOffset) {
  final at = utcOffset == null
      ? DateTime.fromMillisecondsSinceEpoch(ms)
      : DateTime.fromMillisecondsSinceEpoch(ms, isUtc: true).add(utcOffset);
  return '${_two(at.hour)}:${_two(at.minute)}';
}

/// The rests between sets: wherever the set number changes, from the end of the set's last
/// length (start + time) to the start of the next set's first length.
List<Rest> reportRests(List<SwimLen> lengths) {
  final rests = <Rest>[];
  for (var i = 1; i < lengths.length; i++) {
    final a = lengths[i - 1];
    final b = lengths[i];
    if (a.set == b.set) continue;
    final gap = _tenths(b.start) - _tenths(a.start) - _tenths(a.secs);
    final rest = gap > 0 ? gap : 0;
    rests.add(Rest(a.n, rest / 10, _restText(rest)));
  }
  return rests;
}

/* The largest distance first; by lengths without a pool length. */
List<StrokeDistance> strokeList(List<SwimLen> lengths) {
  final got = <String, ({int count, int? tenths})>{};
  for (final l in lengths) {
    final s = got[l.stroke] ?? (count: 0, tenths: null);
    final metres = l.metres;
    got[l.stroke] = (
      count: s.count + 1,
      tenths: metres == null ? s.tenths : (s.tenths ?? 0) + _tenths(metres),
    );
  }
  // List.sort is not stable: ties keep the order the strokes were first swum
  final order = got.keys.toList();
  final sorted = [...order]
    ..sort((a, b) {
      final x = got[a]!;
      final y = got[b]!;
      var by = (y.tenths ?? 0) - (x.tenths ?? 0);
      if (by == 0) by = y.count - x.count;
      return by != 0 ? by : order.indexOf(a) - order.indexOf(b);
    });
  return [
    for (final stroke in sorted)
      StrokeDistance(
        _strokes[stroke]!,
        got[stroke]!.tenths == null ? null : got[stroke]!.tenths! / 10,
      ),
  ];
}

/// The summary of a report. [start]: when it started, null when unknown; [water]: its estimated
/// water temperature ([waterTemp]), null without one. The temperature tile is Water temp with an
/// estimate, else Board temp with the board's median. The span is in the phone's local time, or
/// at [utcOffset] when given.
ReportSummary reportSummary(
  BoardReport r, {
  DateTime? start,
  double? water,
  Duration? utcOffset,
}) {
  final lengths = r.lengths;
  final first = lengths.firstOrNull;
  final last = lengths.lastOrNull;
  final lastEnd = last == null ? 0 : _tenths(last.start) + _tenths(last.secs);
  final swim = lengths.fold(0, (sum, l) => sum + _tenths(l.secs));
  final full = lengths.where((l) => l.full).toList();
  final rests = reportRests(lengths);
  final metres = r.end.metres;
  // seconds per 100 m
  final pace = metres == null || metres == 0
      ? null
      : _round(swim * 10 / metres);

  Tile tile(String key, String label, String? value, [String unit = '']) =>
      value == null
      ? Tile(key, label, _unknown)
      : Tile(key, label, value, unit);

  final tiles = [
    tile('swim', 'Swim time', _duration(swim)),
    tile(
      'elapsed',
      'Elapsed time',
      first == null ? null : _duration(lastEnd - _tenths(first.start)),
    ),
    tile(
      'distance',
      'Distance',
      metres == null ? null : metresText(metres),
      'M',
    ),
    tile(
      'pace',
      'Avg. pace',
      pace == null ? null : "${pace ~/ 60}'${_two(pace % 60)}\"",
      '/100m',
    ),
    tile('lengths', 'Lengths', '${lengths.length}'),
    tile(
      'pool',
      'Pool length',
      r.pool == null ? null : metresText(r.pool!),
      'M',
    ),
    tile('sets', 'Sets', '${lengths.map((l) => l.set).toSet().length}'),
    tile('rest', 'Total rest', restTotal(rests)),
    tile(
      'strokes',
      'Avg. strokes',
      full.isEmpty
          ? null
          : '${_round(full.fold(0, (sum, l) => sum + l.strokes) / full.length)}',
      '/length',
    ),
  ];

  final imu = r.temps?.imu;
  final chip = r.temps?.chip?.median;
  final board = imu?.median == null
      ? ''
      : 'start ${_degrees(imu!.start)}, end ${_degrees(imu.end)}';
  final chipText = chip == null ? '' : 'chip ${_degrees(chip)}°';
  String join(List<String> parts, String by) =>
      parts.where((p) => p.isNotEmpty).join(by);
  if (water != null) {
    final parts = join([
      if (board.isNotEmpty) 'board median ${_degrees(imu!.median)}°, $board',
      chipText,
    ], ', ');
    tiles.add(
      Tile(
        'temp',
        'Water temp',
        '${_degrees(water)}°',
        '',
        join(['estimated', parts], ' · '),
      ),
    );
  } else if (board.isNotEmpty) {
    tiles.add(
      Tile(
        'temp',
        'Board temp',
        '${_degrees(imu!.median)}°',
        '',
        join([board, chipText], ', '),
      ),
    );
  }

  final startMs = start?.millisecondsSinceEpoch;
  return ReportSummary(
    strokes: strokeList(lengths),
    span: startMs == null || first == null
        ? null
        : TimeSpan(
            _clock(startMs + _tenths(first.start) * 100, utcOffset),
            _clock(startMs + lastEnd * 100, utcOffset),
          ),
    rests: rests,
    tiles: tiles,
  );
}

/// The readings of the `report temps` reply lines; null when the board gave an error (also after
/// some readings, or for firmware without the command), or the reply is not whole.
List<TempReading>? collectReportTemps(List<String> lines) {
  final readings = <TempReading>[];
  for (final line in lines) {
    if (parseReportReply(line) is ReportError) return null;
    switch (parseReportTempsLine(line)) {
      case TempsEnd(:final count):
        return count == readings.length ? readings : null;
      case final TempReading reading:
        readings.add(reading);
      case null:
    }
  }
  return null;
}

/// The estimated water temperature in °C, one decimal, from the readings and the report's
/// lengths (on the readings' time base); null with too few readings to tell.
double? waterTemp(List<TempReading>? readings, List<SwimLen> lengths) {
  if (readings == null || lengths.isEmpty) return null;
  final settled = _tenths(lengths.first.start) + _waterSettleS * 10;
  bool inLength(int t) => lengths.any(
    (l) => t >= _tenths(l.start) && t <= _tenths(l.start) + _tenths(l.secs),
  );
  final water = [
    for (final r in readings)
      if (r.imu != null && _tenths(r.t) >= settled && inLength(_tenths(r.t)))
        _tenths(r.imu!),
  ]..sort();
  if (water.length < _waterMinReadings) return null;
  final median =
      (water[(water.length - 1) >> 1] + water[water.length >> 1]) / 2;
  return _round(median + _waterOffsetC * 10) / 10;
}
