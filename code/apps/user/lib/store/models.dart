// What the phone keeps: the paired boards, the swimmer's settings, the swims with their boards'
// reports, and what is still to be told to a board.
import '../board/board_client.dart' show BoardReport;
import '../report/repool.dart';

class PairedBoard {
  const PairedBoard({required this.name, required this.remoteId, this.label});

  factory PairedBoard.fromJson(Map<String, dynamic> j) => PairedBoard(
    name: j['name'] as String,
    remoteId: j['remoteId'] as String,
    label: j['label'] as String?,
  );

  /// The Bluetooth name (`XIAO-xxxx`), never the label: swims and their reports are kept under
  /// it.
  final String name;

  /// The Bluetooth id to connect to.
  final String remoteId;

  /// The board's label, to show in place of [name]; null without one.
  final String? label;

  Map<String, Object?> toJson() => {
    'name': name,
    'remoteId': remoteId,
    'label': label,
  };
}

class Settings {
  const Settings({
    this.pool,
    this.rest = 15,
    this.poolByUser = false,
    this.restByUser = false,
  });

  factory Settings.fromJson(Map<String, dynamic> j) => Settings(
    pool: (j['pool'] as num?)?.toDouble(),
    rest: (j['rest'] as num).toDouble(),
    // absent in a file from before they were kept
    poolByUser: j['poolByUser'] as bool? ?? false,
    restByUser: j['restByUser'] as bool? ?? false,
  );

  /// Metres, null when not set.
  final double? pool;

  /// The rest threshold in seconds.
  final double rest;

  /// Set by the swimmer in the app: the app's value then goes to the boards. Until then the
  /// app takes over the board's.
  final bool poolByUser;
  final bool restByUser;

  Map<String, Object?> toJson() => {
    'pool': pool,
    'rest': rest,
    'poolByUser': poolByUser,
    'restByUser': restByUser,
  };
}

DateTime? _time(Object? s) => s == null ? null : DateTime.parse(s as String);

/// A swim's corrected pool, [metres] null for unset.
typedef _Correction = ({double? metres});

/// One board's report of a swim, as its lines; [report] parses them, with the swim's corrected
/// pool.
class StoredReport {
  StoredReport({
    required this.board,
    required this.number,
    required this.time,
    required List<String> lines,
    required List<String> tempLines,
  }) : lines = List.unmodifiable(lines),
       tempLines = List.unmodifiable(tempLines),
       _correction = null;

  StoredReport._in(StoredReport r, this._correction)
    : board = r.board,
      number = r.number,
      time = r.time,
      lines = r.lines,
      tempLines = r.tempLines;

  factory StoredReport.fromJson(Map<String, dynamic> j) => StoredReport(
    board: j['board'] as String,
    number: j['number'] as int,
    time: _time(j['time']),
    lines: (j['lines'] as List).cast<String>(),
    tempLines: (j['tempLines'] as List).cast<String>(),
  );

  final String board;
  final int number;

  /// The start, UTC; null when the board had no clock.
  final DateTime? time;

  /// The `report show` lines, as the board sent them.
  final List<String> lines;

  /// The `report temps` lines, empty without readings.
  final List<String> tempLines;

  final _Correction? _correction;

  BoardReport get report {
    final c = _correction;
    return BoardReport.parse(
      number,
      c == null ? lines : repoolLines(lines, c.metres),
    )!;
  }

  Map<String, Object?> toJson() => {
    'board': board,
    'number': number,
    'time': time?.toIso8601String(),
    'lines': lines,
    'tempLines': tempLines,
  };
}

class Swim {
  Swim({
    required this.id,
    required this.startedAt,
    required List<String> boards,
    required List<StoredReport> reports,
    this.pool,
    this.poolCorrected = false,
  }) : boards = List.unmodifiable(boards),
       reports = List.unmodifiable([
         for (final r in reports)
           StoredReport._in(r, poolCorrected ? (metres: pool) : null),
       ]);

  factory Swim.fromJson(Map<String, dynamic> j) => Swim(
    id: j['id'] as String,
    startedAt: _time(j['startedAt']),
    boards: (j['boards'] as List).cast<String>(),
    reports: [
      for (final r in j['reports'] as List)
        StoredReport.fromJson(r as Map<String, dynamic>),
    ],
    pool: (j['pool'] as num?)?.toDouble(),
    poolCorrected: j['poolCorrected'] as bool,
  );

  final String id;

  /// UTC; null when the swim is from a report without a time.
  final DateTime? startedAt;

  /// The boards it was started on.
  final List<String> boards;
  final List<StoredReport> reports;

  /// The corrected pool length in metres; null when never corrected, or corrected to unset
  /// ([poolCorrected] tells which).
  final double? pool;
  final bool poolCorrected;

  Map<String, Object?> toJson() => {
    'id': id,
    'startedAt': startedAt?.toIso8601String(),
    'boards': boards,
    'reports': [for (final r in reports) r.toJson()],
    'pool': pool,
    'poolCorrected': poolCorrected,
  };
}

/// The swim under way, from Start until Stop: its id and the boards recording it.
class ActiveSwim {
  ActiveSwim(this.id, List<String> boards) : boards = List.unmodifiable(boards);

  factory ActiveSwim.fromJson(Map<String, dynamic> j) =>
      ActiveSwim(j['id'] as String, (j['boards'] as List).cast<String>());

  final String id;
  final List<String> boards;

  Map<String, Object?> toJson() => {'id': id, 'boards': boards};
}

/// What is left of a deleted swim, so that a report of it that arrives later is deleted too.
class DeletedSwim {
  DeletedSwim({
    required this.startedAt,
    required List<String> boards,
    required List<PendingDelete> reports,
  }) : boards = List.unmodifiable(boards),
       reports = List.unmodifiable(reports);

  factory DeletedSwim.fromJson(Map<String, dynamic> j) => DeletedSwim(
    startedAt: _time(j['startedAt']),
    boards: (j['boards'] as List).cast<String>(),
    reports: [
      for (final r in j['reports'] as List)
        PendingDelete.fromJson(r as Map<String, dynamic>),
    ],
  );

  final DateTime? startedAt;
  final List<String> boards;

  /// The reports it held, and those that arrived since, by board and number.
  final List<PendingDelete> reports;

  Map<String, Object?> toJson() => {
    'startedAt': startedAt?.toIso8601String(),
    'boards': boards,
    'reports': [for (final r in reports) r.toJson()],
  };
}

/// A report still to be deleted on its board.
class PendingDelete {
  const PendingDelete(this.board, this.number);

  factory PendingDelete.fromJson(Map<String, dynamic> j) =>
      PendingDelete(j['board'] as String, j['number'] as int);

  final String board;
  final int number;

  Map<String, Object?> toJson() => {'board': board, 'number': number};

  @override
  bool operator ==(Object other) =>
      other is PendingDelete && other.board == board && other.number == number;

  @override
  int get hashCode => Object.hash(board, number);
}

/// A pool correction still to be told to a board.
class PendingPool {
  const PendingPool(this.board, this.number, this.metres);

  factory PendingPool.fromJson(Map<String, dynamic> j) => PendingPool(
    j['board'] as String,
    j['number'] as int,
    (j['metres'] as num?)?.toDouble(),
  );

  final String board;
  final int number;

  /// Null to unset the report's pool.
  final double? metres;

  Map<String, Object?> toJson() => {
    'board': board,
    'number': number,
    'metres': metres,
  };

  @override
  bool operator ==(Object other) =>
      other is PendingPool &&
      other.board == board &&
      other.number == number &&
      other.metres == metres;

  @override
  int get hashCode => Object.hash(board, number, metres);
}
