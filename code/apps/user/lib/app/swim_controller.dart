// Start, Stop, sync, delete and cleanup across the swimmer's boards. The screens read it and
// listen to it.
import 'package:flutter/foundation.dart';

import '../board/board_client.dart';
import '../board/firmware.dart';
import '../board/protocol.dart';
import '../board/shell.dart';
import '../store/models.dart';
import '../store/swim_store.dart';

/// The way to the boards.
abstract class Boards {
  /// The client of a connected board, null when it is not found. Asked again before each task,
  /// so a client whose link was lost must not be given again.
  Future<BoardClient?> connect(PairedBoard b);

  /// Drops the board's link, once a connect under way has finished.
  Future<void> disconnect(PairedBoard b);
}

/// A firmware update that was not begun: a swim is in progress, or the board is recording.
class UpdateRefused implements Exception {
  const UpdateRefused(this.reason);

  final String reason;

  @override
  String toString() => 'UpdateRefused: $reason';
}

enum BoardState { inRange, away }

/// What [SwimController.startSwim] did, by board name.
class StartOutcome {
  const StartOutcome({
    this.started = const [],
    this.notFound = const [],
    this.full = const [],
    this.failed = const {},
    this.stopping = false,
  });

  /// The boards now recording.
  final List<String> started;
  final List<String> notFound;

  /// Their recording storage is full.
  final List<String> full;

  /// The boards that answered and would not start, with their reason.
  final Map<String, String> failed;

  /// Nothing was started: the boards were still being stopped.
  final bool stopping;
}

/// Reports are deleted from a board with fewer free places than this.
const _roomFor = 5;
const _deleteAtOnce = 5;

final _noSuchReport = RegExp(r'^no report \d+$');

// A swim just stopped is "in progress" until the board has settled it (reports.js RETRY_MS).
const _settle = Duration(seconds: 3);
const _settleTries = 20;

// A report whose readings arrive incomplete this many syncs in a row is filed without them.
const _tempsTries = 3;

// After a firmware update the board resets and MCUboot swaps the images in: it is looked for
// every few seconds until it answers, for at most about a minute and a half (the last look,
// with its connect timeout, may end up to 13 s after that).
const _backAfter = Duration(seconds: 3);
const _backFor = Duration(seconds: 90);

class SwimController extends ChangeNotifier {
  SwimController(
    this.store,
    this._boards, {
    DateTime Function()? now,
    Future<void> Function(Duration)? wait,
  }) : _now = now ?? DateTime.now,
       _wait = wait ?? Future<void>.delayed;

  final SwimStore store;
  final Boards _boards;
  final DateTime Function() _now;
  final Future<void> Function(Duration) _wait;

  final _states = <String, BoardState>{};

  Future<StartOutcome>? _starting;

  /// The `rec stop` round under way.
  Future<List<({String board, bool settles})>>? _stopping;

  /// The last sync asked of each board: one runs at a time.
  final _syncs = <String, Future<bool>>{};

  final _updating = <String>{};

  /// How many syncs in a row a report's readings arrived incomplete, by board and number. In
  /// memory only: counted anew after the app is closed.
  final _shortTemps = <(String, int), int>{};

  /// Every paired board; away until it has answered.
  Map<String, BoardState> get boardStates => {
    for (final b in store.boards) b.name: _states[b.name] ?? BoardState.away,
  };

  /// Kept in the store, so also true after the app was closed during a swim.
  bool get swimming => store.activeSwim != null;

  /// The boards are being told to stop: Start is refused.
  bool get stopping => _stopping != null;

  /// The boards whose firmware is being updated: nothing connects to them meanwhile.
  Set<String> get updating => Set.unmodifiable(_updating);

  /// Starts every paired board not in [skip]; one that cannot does not hold up the others.
  /// While swimming, starts those not yet recording, into the same swim. While [stopping],
  /// starts nothing and says so ([StartOutcome.stopping]).
  Future<StartOutcome> startSwim({Set<String> skip = const {}}) {
    if (stopping) return Future.value(const StartOutcome(stopping: true));
    return _starting ??= _start(skip).whenComplete(() => _starting = null);
  }

  Future<StartOutcome> _start(Set<String> skip) async {
    final recording = store.activeSwim?.boards ?? const [];
    final boards = [
      for (final b in store.boards)
        if (!skip.contains(b.name) && !recording.contains(b.name)) b,
    ];
    DateTime? at;
    final results = await Future.wait([
      for (final b in boards)
        _startBoard(b).then((r) {
          // the reports' times are when the boards started, not when Start was pressed
          if (r is Started || r is AlreadyRecording) at ??= _now();
          return r;
        }),
    ]);
    final started = <String>[];
    final notFound = <String>[];
    final full = <String>[];
    final failed = <String, String>{};
    for (var i = 0; i < boards.length; i++) {
      final name = boards[i].name;
      switch (results[i]) {
        case null:
          notFound.add(name);
        case Started() || AlreadyRecording():
          started.add(name);
        case BoardFull():
          full.add(name);
        case StartFailed(:final reason):
          failed[name] = reason;
      }
    }
    final all = [...recording, ...started];
    if (started.isNotEmpty) {
      final id = store.activeSwim?.id ?? store.startSwim(at!, started).id;
      store.setActiveSwim(ActiveSwim(id, all));
    }
    notifyListeners();
    return StartOutcome(
      started: all,
      notFound: notFound,
      full: full,
      failed: failed,
    );
  }

  /* Null when the board cannot be reached. */
  Future<StartResult?> _startBoard(PairedBoard b) async {
    final client = await _connect(b);
    if (client == null) return null;
    try {
      // the swim uses the board's clock and settings, so they go first
      await _prepare(client);
      return await client.start();
    } on LinkLost {
      _setState(b.name, BoardState.away);
      return null;
    } on Quiet {
      return null;
    } on BoardError catch (e) {
      return StartResult.failed(e.reason);
    }
  }

  /// Stops the boards of the swim that are in range and takes their reports; the others sync on
  /// their next connect, having stopped by themselves. [stopping] and [swimming] are false as
  /// soon as every board has answered or failed to; the future completes after the reports are
  /// in. A call while the boards are being stopped completes with that round.
  Future<void> stopSwim() async {
    if (_stopping case final running?) {
      await running;
      return;
    }
    final round = _stopping = _stopBoards();
    notifyListeners();
    final List<({String board, bool settles})> reached;
    try {
      reached = await round;
      // also when a board did not answer: it stops by itself after lying still
      store.setActiveSwim(null);
    } finally {
      _stopping = null;
      notifyListeners();
    }
    await Future.wait([
      for (final r in reached) _syncAfterStop(r.board, settles: r.settles),
    ]);
  }

  /* The boards that answered, and whether each is no longer recording. */
  Future<List<({String board, bool settles})>> _stopBoards() async {
    await _starting;
    final recording = store.activeSwim?.boards ?? const [];
    final boards = [
      for (final b in store.boards)
        if (recording.contains(b.name)) b,
    ];
    final stopped = await Future.wait(boards.map(_stopBoard));
    return [
      for (var i = 0; i < boards.length; i++)
        if (stopped[i] case final settles?)
          (board: boards[i].name, settles: settles),
    ];
  }

  /* Null when the board cannot be reached, else whether it is no longer recording. */
  Future<bool?> _stopBoard(PairedBoard b) async {
    final client = await _connect(b);
    if (client == null) return null;
    try {
      await client.stop();
      return true;
    } on BoardError catch (e) {
      // it had stopped by itself, after lying still
      return e.reason == 'not recording';
    } on LinkLost {
      _setState(b.name, BoardState.away);
      return null;
    } on Quiet {
      return null;
    }
  }

  Future<void> _syncAfterStop(String board, {required bool settles}) async {
    var unsettled = await _sync(board);
    for (var i = 0; i < _settleTries && settles && unsettled; i++) {
      await _wait(_settle);
      if (swimming) return; // what is in progress now is the next swim
      unsettled = await _sync(board);
    }
  }

  /// Brings the phone and a board up to date: its clock and settings, the deletes and pool
  /// corrections it has not heard of, the reports the phone does not have, and room on the
  /// board. What the link cuts off is done by a later call.
  Future<void> sync(String board) => _sync(board);

  /* True when a report was left because it is still in progress. */
  Future<bool> _sync(String board) {
    final before = _syncs[board] ?? Future.value(false);
    Future<bool> run(Object? _) => _syncBoard(board);
    return _syncs[board] = before.then(run, onError: run);
  }

  Future<bool> _syncBoard(String name) async {
    final board = _paired(name);
    if (board == null) return false;
    final client = await _connect(board);
    if (client == null) return false;
    try {
      await _prepare(client);
      await _tell(client, name);
      final unsettled = await _import(client, name);
      // a report just filed may be of a deleted or corrected swim
      await _tell(client, name);
      await _cleanUp(client, name);
      return unsettled;
    } on LinkLost {
      _setState(name, BoardState.away);
    } on Quiet {
      // the next sync goes on from here
    } on BoardError {
      // no report list: likewise
    }
    return false;
  }

  /* The clock, and the pool and rest: what the swimmer set goes to a board that differs;
     what they never set is taken over from the board. A board that refuses one still gives
     its reports. The settings are read after the board has answered: the swimmer may have set
     one meanwhile. */
  Future<void> _prepare(BoardClient client) async {
    // the board keeps one decimal
    int? tenths(double? x) => x == null ? null : (x * 10).round();
    for (final step in <Future<void> Function()>[
      () => client.setClock(_now()),
      () async {
        final board = await client.pool();
        final s = store.settings;
        if (s.poolByUser) {
          if (tenths(board) != tenths(s.pool)) await client.setPool(s.pool);
        } else if (board != null && board != s.pool) {
          // a board without a pool does not unset one taken over from another
          _takeOver(pool: board);
        }
      },
      () async {
        final board = await client.rest();
        final s = store.settings;
        if (s.restByUser) {
          if (tenths(board) != tenths(s.rest)) await client.setRest(s.rest);
        } else if (board != s.rest) {
          _takeOver(rest: board);
        }
      },
    ]) {
      try {
        await step();
      } on BoardError {
        // tried again on the next connect
      }
    }
  }

  void _takeOver({double? pool, double? rest}) {
    final s = store.settings;
    store.setSettings(
      Settings(
        pool: pool ?? s.pool,
        rest: rest ?? s.rest,
        poolByUser: s.poolByUser,
        restByUser: s.restByUser,
      ),
    );
    notifyListeners();
  }

  /* The queued deletes and pool corrections. */
  Future<void> _tell(BoardClient client, String board) async {
    for (final d in store.pendingDeletes(board)) {
      if (await _done(() => client.deleteReport(d.number))) {
        store.doneDelete(board, d.number);
      }
    }
    for (final p in store.pendingPools(board)) {
      if (await _done(() => client.setReportPool(p.number, p.metres))) {
        store.donePool(p);
      }
    }
  }

  /* Whether there is nothing left to tell: done, or the board no longer has the report. */
  Future<bool> _done(Future<void> Function() tell) async {
    try {
      await tell();
      return true;
    } on BoardError catch (e) {
      // not 'no report storage', after which the report may still be there
      return _noSuchReport.hasMatch(e.reason);
    }
  }

  Future<bool> _import(BoardClient client, String board) async {
    var unsettled = false;
    for (final entry in (await client.reports()).items) {
      if (store.has(board, entry.number)) continue;
      // an incomplete report, cut off by a power loss, is as complete as it will get
      if (entry.status == 'in progress') {
        unsettled = true;
        continue;
      }
      try {
        final report = await client.report(entry.number);
        if (report.status == 'in progress') {
          unsettled = true;
          continue;
        }
        var temps = TempsListing.empty;
        try {
          temps = await client.reportTemps(entry.number);
          _shortTemps.remove((board, entry.number));
        } on TempsIncomplete {
          // asked again on the next sync, but not for ever
          final key = (board, entry.number);
          final tries = (_shortTemps[key] ?? 0) + 1;
          _shortTemps[key] = tries;
          if (tries < _tempsTries) rethrow;
        } on BoardError {
          // a swim is not held back for its temperatures
          _shortTemps.remove((board, entry.number));
        }
        if (store.file(board, report, temps.lines) == FileResult.added) {
          notifyListeners();
        }
      } on BoardError {
        // this one waits for the next sync; the others do not
      }
    }
    return unsettled;
  }

  /* Deletes the board's oldest reports that the phone has while it is short of room. */
  Future<void> _cleanUp(BoardClient client, String board) async {
    final tried = <int>{};
    while (true) {
      final list = await client.reports();
      if (!list.full && list.free >= _roomFor) return;
      final oldest = list.items
          .map((e) => e.number)
          .where((n) => store.has(board, n) && !tried.contains(n))
          .take(_deleteAtOnce)
          .toList();
      if (oldest.isEmpty) return;
      for (final n in oldest) {
        tried.add(n);
        await _done(() => client.deleteReport(n));
      }
    }
  }

  /// Removes the swim from the phone at once, and from the boards as they are reached.
  Future<void> deleteSwim(String id) async {
    store.deleteSwim(id);
    notifyListeners();
    await _syncAll((b) => store.pendingDeletes(b).isNotEmpty);
  }

  /// Corrects the swim's pool on the phone at once, and on the boards as they are reached.
  Future<void> correctPool(String id, double? m) async {
    store.correctPool(id, m);
    notifyListeners();
    await _syncAll((b) => store.pendingPools(b).isNotEmpty);
  }

  Future<void> _syncAll(bool Function(String board) wanted) => Future.wait([
    for (final b in store.boards)
      if (wanted(b.name)) _sync(b.name),
  ]);

  /// The board's recordings, newest first. Throws [BoardError] (firmware without the list),
  /// [LinkLost] (also when the board is not found) or [Quiet].
  Future<List<RecItem>> recordings(String board) =>
      _on(board, (client) => client.recordings());

  /// Throws as [recordings] does.
  Future<void> eraseRecording(String board, int n) async {
    await _on(board, (client) => client.eraseRecording(n));
    notifyListeners();
  }

  Future<T> _on<T>(
    String name,
    Future<T> Function(BoardClient) run, {
    bool updating = false,
  }) async {
    final board = _paired(name);
    final client = board == null
        ? null
        : await _connect(board, updating: updating);
    if (client == null) throw LinkLost();
    try {
      return await run(client);
    } on LinkLost {
      _setState(name, BoardState.away);
      rethrow;
    }
  }

  /// The board's firmware version; null when it is not found or does not answer.
  Future<FirmwareVersion?> firmwareVersion(String board) => _version(board);

  /* [updating]: also of a board held for its update. */
  Future<FirmwareVersion?> _version(
    String board, {
    bool updating = false,
  }) async {
    try {
      return await _on(board, (client) => client.version(), updating: updating);
    } on LinkLost {
      return null;
    } on Quiet {
      return null;
    } on BoardError {
      return null;
    }
  }

  /// Updates the board's firmware: [upload] is given the board's Bluetooth id while the shell
  /// link is dropped and nothing else connects to the board; a failed [upload] must not return
  /// before the update has let go of the board. Then waits for the board to come back from its
  /// reset and gives the version it reports: [want], or the old one when the new firmware did
  /// not take (MCUboot keeps the old one). Null when the board did not come back. The board is
  /// in [updating] until then.
  /// Throws [UpdateRefused] while swimming or when the board is recording (nothing is done),
  /// and what [upload] throws.
  Future<FirmwareVersion?> updateFirmware(
    String name, {
    required FirmwareVersion want,
    required Future<void> Function(String remoteId) upload,
  }) async {
    final board = _paired(name);
    if (board == null) throw LinkLost();
    void mayBegin() {
      if (swimming || stopping) throw const UpdateRefused('swimming');
      if (_updating.contains(name)) throw const UpdateRefused('updating');
    }

    mayBegin();
    if (await _recording(name)) throw const UpdateRefused('recording');
    // again, after the board was asked
    mayBegin();
    _updating.add(name);
    notifyListeners();
    try {
      // a sync is let finish rather than cut off
      await _syncs[name]?.catchError((Object _) => false);
      await _boards.disconnect(board);
      await upload(board.remoteId);
      final until = _now().add(_backFor);
      FirmwareVersion? seen;
      while (true) {
        await _wait(_backAfter);
        seen = await _version(name, updating: true) ?? seen;
        if (seen != null && sameVersion(seen, want)) break;
        if (!_now().isBefore(until)) break;
      }
      return seen;
    } finally {
      _updating.remove(name);
      notifyListeners();
    }
  }

  /* Firmware without the recordings list is taken as not recording. */
  Future<bool> _recording(String name) async {
    try {
      final recs = await recordings(name);
      return recs.any((r) => r.state == 'recording');
    } on BoardError {
      return false;
    }
  }

  PairedBoard? _paired(String name) =>
      store.boards.where((b) => b.name == name).firstOrNull;

  /* [updating]: also a board held for its update, which is otherwise left alone. */
  Future<BoardClient?> _connect(PairedBoard b, {bool updating = false}) async {
    // its firmware is being updated: neither in range nor away
    if (!updating && _updating.contains(b.name)) return null;
    BoardClient? client;
    try {
      client = await _boards.connect(b);
    } on Exception {
      // Bluetooth off, out of range: not found
    }
    _setState(b.name, client == null ? BoardState.away : BoardState.inRange);
    return client;
  }

  void _setState(String board, BoardState state) {
    if (_states[board] == state) return;
    _states[board] = state;
    notifyListeners();
  }
}
