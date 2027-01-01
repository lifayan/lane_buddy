// The swims on the phone, in one file, swims.json. Every change is written at once, to a
// temporary file that is then renamed over it.
import 'dart:convert';
import 'dart:io';

import '../board/board_client.dart' show BoardReport;
import 'models.dart';

/// What [SwimStore.file] did with a report.
enum FileResult {
  added,

  /// Already on the phone.
  duplicate,

  /// Of a swim the swimmer deleted: not taken.
  deleted,
}

/// How far a report's time may be from the start of its swim.
const _startSlack = Duration(seconds: 60);

const _positions = ['wrist', 'head', '?'];

class SwimStore {
  SwimStore._(this._file);

  /// Reads the store in [dir], empty without one. A file that cannot be read throws, so that it
  /// is not written over.
  static Future<SwimStore> open(Directory dir) async {
    final store = SwimStore._(File('${dir.path}/swims.json'));
    if (await store._file.exists()) {
      store._load(
        jsonDecode(await store._file.readAsString()) as Map<String, dynamic>,
      );
    }
    return store;
  }

  final File _file;

  var _boards = <PairedBoard>[];
  var _settings = const Settings();
  var _nextId = 1;
  ActiveSwim? _active;

  /// In the order they were made.
  var _swims = <Swim>[];
  var _deleted = <DeletedSwim>[];
  var _deletes = <PendingDelete>[];
  var _pools = <PendingPool>[];

  List<PairedBoard> get boards => List.unmodifiable(_boards);

  /// Replaces a board with the same name or Bluetooth id.
  void addBoard(PairedBoard board) {
    _boards = [
      ..._boards.where(
        (b) => b.name != board.name && b.remoteId != board.remoteId,
      ),
      board,
    ];
    _save();
  }

  /// Its swims stay, as does what is still to be told to it.
  void forgetBoard(String name) {
    _boards = _boards.where((b) => b.name != name).toList();
    _save();
  }

  Settings get settings => _settings;

  void setSettings(Settings settings) {
    _settings = settings;
    _save();
  }

  /// Null when no swim is under way.
  ActiveSwim? get activeSwim => _active;

  /// Kept, so that Stop is still offered after the app was closed; null once stopped.
  void setActiveSwim(ActiveSwim? swim) {
    _active = swim;
    _save();
  }

  /// Newest first; those without a time last, the last filed first.
  List<Swim> get swims {
    final order = {for (var i = 0; i < _swims.length; i++) _swims[i].id: i};
    return List.unmodifiable(
      [..._swims]..sort((a, b) {
        final x = a.startedAt;
        final y = b.startedAt;
        var by = 0;
        if (x != null && y != null) {
          by = y.compareTo(x);
        } else if (x != null || y != null) {
          by = x == null ? 1 : -1;
        }
        return by != 0 ? by : order[b.id]! - order[a.id]!;
      }),
    );
  }

  Swim startSwim(DateTime at, List<String> boards) {
    final swim = _newSwim(at.toUtc(), boards, const []);
    _save();
    return swim;
  }

  /// Puts a board's report into the swim it belongs to, among those within 60 s of it without a
  /// report from that board: the nearest one started on the board, else the nearest one, else a
  /// new one. Deleted swims are matched by the same rule: a report that would have joined one is
  /// not taken, and its delete is queued.
  ///
  /// A report is known by its board and number: a board does not use a number twice.
  FileResult file(String board, BoardReport r, List<String> tempLines) {
    final key = PendingDelete(board, r.number);
    if (_deleted.any((d) => d.reports.contains(key))) return FileResult.deleted;
    if (has(board, r.number)) return FileResult.duplicate;
    final report = StoredReport(
      board: board,
      number: r.number,
      time: r.time,
      lines: r.lines,
      tempLines: tempLines,
    );
    final time = r.time;
    bool free(Swim s) => !s.reports.any((x) => x.board == board);
    bool gap(DeletedSwim d) => !d.reports.any((x) => x.board == board);
    var at = _nearest(
      time,
      _swims,
      (s) => s.startedAt,
      (s) => s.boards.contains(board) && free(s),
    );
    var gone = _nearest(
      time,
      _deleted,
      (d) => d.startedAt,
      (d) => d.boards.contains(board) && gap(d),
    );
    // none started on the board: any, the deleted ones by the same rule
    if (at == null && gone == null) {
      at = _nearest(time, _swims, (s) => s.startedAt, free);
      gone = _nearest(time, _deleted, (d) => d.startedAt, gap);
    }
    // on a tie the swim still here wins: a delete on a board cannot be undone
    if (gone != null && (at == null || gone.off < at.off)) {
      final d = _deleted[gone.index];
      _deleted[gone.index] = DeletedSwim(
        startedAt: d.startedAt,
        boards: d.boards,
        reports: [...d.reports, key],
      );
      _deletes.add(key);
      _save();
      return FileResult.deleted;
    }
    if (at == null) {
      _newSwim(time, [board], [report]);
    } else {
      final swim = _swims[at.index];
      _swims[at.index] = Swim(
        id: swim.id,
        startedAt: swim.startedAt,
        boards: swim.boards,
        reports: [...swim.reports, report],
        pool: swim.pool,
        poolCorrected: swim.poolCorrected,
      );
      if (swim.poolCorrected) {
        _pools.add(PendingPool(board, r.number, swim.pool));
      }
    }
    _save();
    return FileResult.added;
  }

  /// Whether the report is on the phone.
  bool has(String board, int number) => _swims.any(
    (s) => s.reports.any((r) => r.board == board && r.number == number),
  );

  /// Removes the swim, and queues the delete of each of its reports on its board; those that
  /// arrive later are deleted then ([file]).
  void deleteSwim(String id) {
    final at = _swims.indexWhere((s) => s.id == id);
    if (at < 0) return;
    final swim = _swims.removeAt(at);
    final keys = [
      for (final r in swim.reports) PendingDelete(r.board, r.number),
    ];
    _deleted.add(
      DeletedSwim(
        startedAt: swim.startedAt,
        boards: swim.boards,
        reports: keys,
      ),
    );
    _deletes.addAll(keys);
    for (final key in keys) {
      _pools.removeWhere((p) => p.board == key.board && p.number == key.number);
    }
    _save();
  }

  List<PendingDelete> pendingDeletes(String board) =>
      List.unmodifiable(_deletes.where((d) => d.board == board));

  void doneDelete(String board, int number) {
    _deletes.remove(PendingDelete(board, number));
    _save();
  }

  /// Corrects the swim's pool, [m] null or not above 0 for unset: its reports show it at once,
  /// also those filed later, and it is queued for their boards.
  void correctPool(String id, double? m) {
    final at = _swims.indexWhere((s) => s.id == id);
    if (at < 0) return;
    final metres = m != null && m > 0 ? m : null;
    final swim = _swims[at];
    for (final r in swim.reports) {
      _pools.removeWhere((p) => p.board == r.board && p.number == r.number);
      _pools.add(PendingPool(r.board, r.number, metres));
    }
    _swims[at] = Swim(
      id: swim.id,
      startedAt: swim.startedAt,
      boards: swim.boards,
      reports: swim.reports,
      pool: metres,
      poolCorrected: true,
    );
    _save();
  }

  List<PendingPool> pendingPools(String board) =>
      List.unmodifiable(_pools.where((p) => p.board == board));

  /// The board has [done]; a later correction of the same report stays queued.
  void donePool(PendingPool done) {
    _pools.remove(done);
    _save();
  }

  /// The report to show first: worn on the wrist before the head before unknown, then with more
  /// full lengths, then more lengths, then the board named first in the swim. Null while the
  /// swim has no report.
  static StoredReport? best(Swim s) {
    if (s.reports.isEmpty) return null;
    int board(StoredReport r) {
      final at = s.boards.indexOf(r.board);
      return at < 0 ? s.boards.length : at;
    }

    List<int> rank(StoredReport r) {
      final report = r.report;
      return [
        _positions.indexOf(report.position),
        -report.lengths.where((l) => l.full).length,
        -report.lengths.length,
        board(r),
      ];
    }

    return s.reports.reduce((a, b) {
      final x = rank(a);
      final y = rank(b);
      for (var i = 0; i < x.length; i++) {
        if (x[i] != y[i]) return x[i] < y[i] ? a : b;
      }
      return a;
    });
  }

  Swim _newSwim(
    DateTime? startedAt,
    List<String> boards,
    List<StoredReport> reports,
  ) {
    final swim = Swim(
      id: '${_nextId++}',
      startedAt: startedAt,
      boards: boards,
      reports: reports,
    );
    _swims.add(swim);
    return swim;
  }

  /// The item [fits] whose start is nearest [time] and within 60 s of it.
  static ({int index, Duration off})? _nearest<T>(
    DateTime? time,
    List<T> items,
    DateTime? Function(T) startedAt,
    bool Function(T) fits,
  ) {
    if (time == null) return null;
    ({int index, Duration off})? nearest;
    for (var i = 0; i < items.length; i++) {
      final started = startedAt(items[i]);
      if (started == null || !fits(items[i])) continue;
      final off = time.difference(started).abs();
      if (off <= _startSlack && (nearest == null || off < nearest.off)) {
        nearest = (index: i, off: off);
      }
    }
    return nearest;
  }

  void _load(Map<String, dynamic> j) {
    List<T> list<T>(String key, T Function(Map<String, dynamic>) of) => [
      for (final x in j[key] as List) of(x as Map<String, dynamic>),
    ];
    _boards = list('boards', PairedBoard.fromJson);
    _settings = Settings.fromJson(j['settings'] as Map<String, dynamic>);
    _nextId = j['nextId'] as int;
    final active = j['activeSwim'] as Map<String, dynamic>?;
    _active = active == null ? null : ActiveSwim.fromJson(active);
    _swims = list('swims', Swim.fromJson);
    _deleted = list('deletedSwims', DeletedSwim.fromJson);
    _deletes = list('pendingDeletes', PendingDelete.fromJson);
    _pools = list('pendingPools', PendingPool.fromJson);
  }

  void _save() {
    final temp = File('${_file.path}.tmp');
    temp.writeAsStringSync(
      jsonEncode({
        'boards': [for (final b in _boards) b.toJson()],
        'settings': _settings.toJson(),
        'nextId': _nextId,
        'activeSwim': _active?.toJson(),
        'swims': [for (final s in _swims) s.toJson()],
        'deletedSwims': [for (final d in _deleted) d.toJson()],
        'pendingDeletes': [for (final d in _deletes) d.toJson()],
        'pendingPools': [for (final p in _pools) p.toJson()],
      }),
      flush: true,
    );
    temp.renameSync(_file.path);
  }
}
