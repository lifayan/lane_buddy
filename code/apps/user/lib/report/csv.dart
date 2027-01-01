// A swim report as CSV, as the web page writes it: code/bt-web/js/report-csv.js, held to the
// "reportCsv" cases in code/bt-web/test/protocol-cases.json.
import '../board/board_client.dart' show BoardReport;
import '../board/protocol.dart';
import 'summary.dart';

const _columns = [
  'length', 'set', 'start s', 'time s', 'strokes', 'full', 'stops', 'stroke', //
  'breaths', 'distance m', 'rest after s',
];
const _tempColumns = ['time s', 'imu C', 'chip C'];

String _decimal(num? value) => value == null ? '' : oneDecimal(value);
String _two(int n) => '$n'.padLeft(2, '0');

/// A number as JavaScript writes it: 50, not 50.0.
String _number(num? x) => x == null
    ? ''
    : x == x.truncateToDouble()
    ? '${x.toInt()}'
    : '$x';

String _cell(Object? value) {
  final text = '${value ?? ''}';
  return text.contains(RegExp('[",\r\n]'))
      ? '"${text.replaceAll('"', '""')}"'
      : text;
}

/* The date and time of day, in the phone's zone or at [utcOffset]. */
({String date, String hour, String minute}) _local(
  DateTime time,
  Duration? utcOffset,
) {
  final at = utcOffset == null ? time.toLocal() : time.toUtc().add(utcOffset);
  return (
    date: '${at.year}-${_two(at.month)}-${_two(at.day)}',
    hour: _two(at.hour),
    minute: _two(at.minute),
  );
}

List<List<Object?>> _sensorRows(String name, SensorTemps? sensor) => [
  if (sensor != null) ...[
    ['$name temp C', _decimal(sensor.median)],
    ['$name temp start C', _decimal(sensor.start)],
    ['$name temp end C', _decimal(sensor.end)],
  ],
];

/// The CSV of [report]. [saved]: the saved report it is from, with its number, time, status and
/// temperatures; null for a live one. [readings]: as [collectReportTemps] gives them.
String reportCsv(
  ({String position, double? pool, List<SwimLen> lengths, SwimEnd end})
  report, {
  BoardReport? saved,
  List<TempReading>? readings,
  Duration? utcOffset,
}) {
  final (:position, :pool, :lengths, :end) = report;
  final rests = reportRests(lengths);
  final restAfter = {
    for (final r in rests) r.afterLength: r.seconds.toStringAsFixed(1),
  };
  final summary = <List<Object?>>[];
  if (saved != null) {
    final time = saved.time;
    final at = time == null ? null : _local(time, utcOffset);
    summary.addAll([
      ['report', saved.number],
      [
        'date',
        at == null ? 'time unknown' : '${at.date} ${at.hour}:${at.minute}',
      ],
      ['status', saved.status],
    ]);
  }
  summary.addAll([
    ['position', position],
    ['pool m', pool == null ? 'unset' : _number(pool)],
    ['lengths', end.lengths],
    ['full lengths', end.full],
    ['distance m', _number(end.metres)],
    ['rest time', restTotal(rests)],
    ['dropped samples', end.dropped],
    if (end.truncated) ['truncated', 'yes'],
  ]);
  if (saved != null) {
    summary.addAll([
      ..._sensorRows('imu', saved.temps?.imu),
      ..._sensorRows('chip', saved.temps?.chip),
      ['water temp C', _decimal(waterTemp(readings, lengths))],
    ]);
  }
  final rows = [
    for (final l in lengths)
      [
        l.n,
        l.set,
        l.start.toStringAsFixed(1),
        l.secs.toStringAsFixed(1),
        l.strokes,
        l.full ? 'full' : 'part',
        l.stops,
        l.stroke,
        l.breaths,
        _number(l.metres),
        restAfter[l.n],
      ],
  ];
  final temps = <List<Object?>>[
    if (saved != null && readings != null && readings.isNotEmpty) ...[
      [],
      _tempColumns,
      for (final r in readings)
        [r.t.toStringAsFixed(1), _decimal(r.imu), _decimal(r.chip)],
    ],
  ];
  final all = <List<Object?>>[...summary, [], _columns, ...rows, ...temps];
  return '${all.map((row) => row.map(_cell).join(',')).join('\n')}\n';
}

/// `lanebuddy-<label or board name>-report-<n>-<local start>.csv` for a saved report, or
/// `-swim-<local time of [now]>.csv` for a live one. Only letters, digits, - and _ are kept; a
/// label with none of them left gives way to the board's name.
String reportFileName(
  String board,
  String? label, {
  BoardReport? saved,
  DateTime? now,
  Duration? utcOffset,
}) {
  String safe(String? text) => (text ?? '')
      .replaceAll(RegExp('[^A-Za-z0-9_-]+'), '-')
      .replaceAll(RegExp(r'^-+|-+$'), '');
  final time = saved == null ? (now ?? DateTime.now()) : saved.time;
  final at = time == null ? null : _local(time, utcOffset);
  final stamp = at == null
      ? 'time-unknown'
      : '${at.date}-${at.hour}${at.minute}';
  final what = saved == null ? 'swim' : 'report-${saved.number}';
  final name = safe(label).isEmpty ? safe(board) : safe(label);
  return 'lanebuddy-$name-$what-$stamp.csv';
}
