// The board's commands as typed calls: those of code/bt-web/js/reports.js, swim.js, rec-list.js
// and board.js, with their wait times. Every call throws BoardError for an error the board
// replies with or a reply that arrived incomplete, and LinkLost or Quiet from the shell.
import '../report/summary.dart' show collectReportTemps;
import 'protocol.dart';
import 'shell.dart';

const _clockQuiet = Duration(seconds: 3);
const _quiet = Duration(
  seconds: 10,
); // reports.js QUIET_MS, and swimQuiet in swim.js
const _deleteQuiet = Duration(seconds: 60); // reports.js DELETE_QUIET_MS
// Older firmware answers `report temps` with report's help text: give up soon after it.
const _helpQuiet = Duration(milliseconds: 500);

/// `swim: error, <reason>`, or the shell's own reply from firmware without the command.
final _swimFailed = RegExp(r'^swim: (?:error, (.*)|(command not found))$');

/// An older firmware's shell saying it does not know the command.
final _notKnown = RegExp(
  r'command not found|unknown parameter|wrong parameter',
);

bool _isHelp(String line) => line.trim() == 'Subcommands:';

class BoardError implements Exception {
  BoardError(this.reason);

  final String reason;

  @override
  String toString() => reason;
}

/// `report temps` lost some of its lines on the way: not the board's `report: error`, and worth
/// asking again.
class TempsIncomplete extends BoardError {
  TempsIncomplete() : super('the readings arrived incomplete');
}

/// The reply to Start.
sealed class StartResult {
  const StartResult();

  static const StartResult started = Started();
  static const StartResult alreadyRecording = AlreadyRecording();

  /// The board's recording storage is full; nothing was overwritten.
  static const StartResult full = BoardFull();
  const factory StartResult.failed(String reason) = StartFailed;
}

class Started extends StartResult {
  const Started();
}

class AlreadyRecording extends StartResult {
  const AlreadyRecording();
}

class BoardFull extends StartResult {
  const BoardFull();
}

class StartFailed extends StartResult {
  const StartFailed(this.reason);

  final String reason;
}

/// `report list`.
class ReportList {
  const ReportList({
    required this.items,
    required this.free,
    required this.full,
  });

  /// Oldest first.
  final List<ReportEntry> items;
  final int free;
  final bool full;
}

/// `report temps <n>`.
class TempsListing {
  const TempsListing({required this.lines, required this.readings});

  static const empty = TempsListing(lines: [], readings: []);

  /// From the first reading line through `report temps end`, as the board sent them.
  final List<String> lines;
  final List<TempReading> readings;
}

/// {position, pool, lengths, end} from the swim lines among these, null when some are missing:
/// collectReport of code/bt-web/js/swim.js.
({String position, double? pool, List<SwimLen> lengths, SwimEnd end})?
collectReport(List<String> lines) {
  final got = lines.map(parseSwimLine).nonNulls.toList();
  final position = got.whereType<SwimPosition>().firstOrNull;
  final pool = got.whereType<SwimPool>().firstOrNull;
  final lengths = got.whereType<SwimLen>().toList();
  final end = got.lastOrNull;
  if (position == null ||
      pool == null ||
      end is! SwimEnd ||
      lengths.length != end.lengths) {
    return null;
  }
  for (var i = 0; i < lengths.length; i++) {
    if (lengths[i].n != i + 1) return null;
  }
  return (
    position: position.position,
    pool: pool.metres?.toDouble(),
    lengths: lengths,
    end: end,
  );
}

/// One saved report of a board.
class BoardReport {
  const BoardReport({
    required this.number,
    required this.time,
    required this.status,
    required this.lines,
    required this.position,
    required this.pool,
    required this.lengths,
    required this.end,
    required this.temps,
  });

  /// The report in the reply lines of `report show <number>`, null when some are missing.
  static BoardReport? parse(int number, List<String> lines) {
    final info = lines
        .map(parseReportListLine)
        .whereType<ReportEntry>()
        .where((e) => e.number == number)
        .firstOrNull;
    final temps = lines.map(parseReportTempLine).nonNulls.firstOrNull;
    final report = collectReport(lines);
    if (info == null || temps == null || report == null) return null;
    final time = info.time;
    return BoardReport(
      number: number,
      time: time == null ? null : DateTime.parse(time),
      status: info.status,
      lines: lines,
      position: report.position,
      pool: report.pool,
      lengths: report.lengths,
      end: report.end,
      temps: temps,
    );
  }

  final int number;

  /// The start, UTC; null when the board had no clock.
  final DateTime? time;

  /// 'complete', 'incomplete' or 'in progress'.
  final String status;

  /// The `report show` lines as the board sent them.
  final List<String> lines;

  /// 'wrist', 'head' or '?'.
  final String position;
  final double? pool;
  final List<SwimLen> lengths;
  final SwimEnd end;
  final ReportTemp? temps;
}

/// A number as a command takes it: "50", "33.3".
String _number(double x) =>
    x.toStringAsFixed(1).replaceFirst(RegExp(r'\.0$'), '');

class BoardClient {
  BoardClient(this._shell);

  final Shell _shell;

  /// 0.0.0 for firmware older than the `version` command.
  Future<FirmwareVersion> version() async {
    const unknown = 'version: command not found';
    final lines = await _shell.command(
      'version',
      (l) => parseVersion(l) != null || l == unknown,
    );
    return parseVersion(lines.last) ??
        const FirmwareVersion(major: 0, minor: 0, patch: 0);
  }

  Future<void> setClock(DateTime now) async {
    final lines = await _shell.command(
      'clock set ${now.millisecondsSinceEpoch ~/ 1000}',
      (l) => parseClockLine(l) != null,
      quiet: _clockQuiet,
    );
    final reply = parseClockLine(lines.last);
    if (reply is ClockError) throw BoardError(reply.error);
  }

  /// Metres, null when unset.
  Future<double?> pool() => _pool('swim pool');

  Future<void> setPool(double? m) =>
      _pool('swim pool ${m == null ? 'off' : _number(m)}');

  /// The rest threshold in seconds.
  Future<double> rest() => _rest('swim rest');

  Future<void> setRest(double s) => _rest('swim rest ${_number(s)}');

  /// Never forces: a full board answers [StartResult.full].
  Future<StartResult> start() async {
    final reply = await _rec('rec start 104');
    final error = parseError(reply);
    if (error == null) {
      return reply.contains('rec: recording')
          ? StartResult.started
          : StartResult.failed(reply);
    }
    if (error.contains('already recording')) {
      return StartResult.alreadyRecording;
    }
    // "not downloaded": older firmware's one recording
    if (error.contains('storage full') || error.contains('not downloaded')) {
      return StartResult.full;
    }
    return StartResult.failed(error);
  }

  Future<void> stop() => _recDone('rec stop');

  Future<ReportList> reports() async {
    final lines = await _report(
      'report list',
      (l) => parseReportListLine(l) is ReportListEnd,
    );
    final got = lines.map(parseReportListLine).nonNulls.toList();
    final items = got.whereType<ReportEntry>().toList();
    final end = got.last as ReportListEnd;
    if (items.length != end.count) {
      throw BoardError('the list arrived incomplete');
    }
    return ReportList(items: items, free: end.free, full: end.full);
  }

  Future<BoardReport> report(int n) async {
    final lines = await _report(
      'report show $n',
      (l) => parseSwimLine(l) is SwimEnd,
    );
    // the command's echo is not the report's
    final report = BoardReport.parse(
      n,
      lines.where((l) => !l.startsWith(r'$ ')).toList(),
    );
    if (report == null) throw BoardError('the report arrived incomplete');
    return report;
  }

  /// Empty for firmware without the command. An error or an incomplete listing is thrown, so
  /// that a report is not kept without readings the board has.
  Future<TempsListing> reportTemps(int n) async {
    List<String> lines;
    try {
      lines = await _shell.command(
        'report temps $n',
        (l) =>
            parseReportTempsLine(l) is TempsEnd ||
            parseReportReply(l) is ReportError ||
            _notKnown.hasMatch(l),
        quietFor: (got) => got.any(_isHelp) ? _helpQuiet : _quiet,
      );
    } on Quiet catch (e) {
      if (e.lines.any(_isHelp)) return TempsListing.empty;
      rethrow;
    }
    if (_notKnown.hasMatch(lines.last)) return TempsListing.empty;
    _throwReportError(lines.last);
    final readings = collectReportTemps(lines);
    if (readings == null) throw TempsIncomplete();
    // the listing has ended, so there is a reading or end line to start from
    final first = lines.indexWhere((l) => parseReportTempsLine(l) != null);
    return TempsListing(lines: lines.sublist(first), readings: readings);
  }

  Future<void> deleteReport(int n) => _report(
    'report delete $n',
    (l) => parseReportReply(l) is ReportDeleted,
    quiet: _deleteQuiet,
  );

  /// Corrects a saved report's pool; null forgets it.
  Future<void> setReportPool(int n, double? m) => _report(
    'report pool $n ${m == null ? 'off' : _number(m)}',
    (l) => parseReportReply(l) is ReportPoolSet,
  );

  /// The board's recordings, newest first.
  Future<List<RecItem>> recordings() async {
    final lines = await _shell.command(
      'rec list',
      (l) =>
          parseRecListLine(l) is RecListEnd ||
          parseError(l) != null ||
          _notKnown.hasMatch(l) ||
          _isHelp(l),
    );
    final end = parseRecListLine(lines.last);
    if (end is! RecListEnd) {
      throw BoardError(parseError(lines.last) ?? 'no recording list');
    }
    final items = lines.map(parseRecListLine).whereType<RecItem>().toList();
    if (items.length != end.count) {
      throw BoardError('the recording list arrived incomplete');
    }
    return items..sort((a, b) => b.number.compareTo(a.number));
  }

  Future<void> eraseRecording(int n) => _recDone('rec erase $n');

  /* The one-line reply of a `rec` command. */
  Future<String> _rec(String text) async =>
      (await _shell.command(text, (l) => l.contains('rec: '))).last;

  Future<void> _recDone(String text) async {
    final error = parseError(await _rec(text));
    if (error != null) throw BoardError(error);
  }

  void _throwReportError(String line) {
    final reply = parseReportReply(line);
    if (reply is ReportError) throw BoardError(reply.reason);
  }

  /* The reply lines up to the one isLast accepts, or the board's `report: error` thrown. */
  Future<List<String>> _report(
    String text,
    bool Function(String) isLast, {
    Duration quiet = _quiet,
  }) async {
    final lines = await _shell.command(
      text,
      (l) => isLast(l) || parseReportReply(l) is ReportError,
      quiet: quiet,
    );
    _throwReportError(lines.last);
    return lines;
  }

  Future<String> _swim(String text, bool Function(String) isLast) async {
    final lines = await _shell.command(
      text,
      (l) => isLast(l) || _swimFailed.hasMatch(l),
      quiet: _quiet,
    );
    final failed = _swimFailed.firstMatch(lines.last);
    if (failed != null) throw BoardError(failed[1] ?? failed[2]!);
    return lines.last;
  }

  Future<double?> _pool(String text) async {
    final line = await _swim(text, (l) => parseSwimLine(l) is SwimPool);
    return (parseSwimLine(line)! as SwimPool).metres?.toDouble();
  }

  Future<double> _rest(String text) async {
    final line = await _swim(text, (l) => parseSwimRest(l) != null);
    return parseSwimRest(line)!.seconds.toDouble();
  }
}
