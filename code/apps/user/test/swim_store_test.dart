import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:lanebuddy/board/board_client.dart';
import 'package:lanebuddy/report/summary.dart';
import 'package:lanebuddy/store/models.dart';
import 'package:lanebuddy/store/swim_store.dart';

const _a = 'XIAO-F89D';
const _b = 'XIAO-1A2B';

BoardReport _report(
  int number, {
  String? time = '2027-01-01T18:05:02Z',
  String position = 'wrist',
  int full = 2,
  int part = 0,
}) {
  final n = full + part;
  final lines = [
    'report $number: ${time ?? 'time unknown'}, complete, $n lengths, ${n * 50} m',
    'report temp none',
    'swim position $position',
    'swim pool 50 m',
    for (var i = 1; i <= n; i++)
      'swim len $i: set 1, ${i * 60}.0 s, 50.0 s, 20 strokes, '
          '${i <= full ? 'full' : 'part'}, stops 0, stroke freestyle, 50 m',
    'swim end $n lengths, $full full, ${n * 50} m, dropped 0',
  ];
  return BoardReport.parse(number, lines)!;
}

final _at = DateTime.utc(2027, 1, 1, 18, 5);

void main() {
  late Directory dir;
  late SwimStore store;

  setUp(() async {
    dir = Directory.systemTemp.createTempSync('swim_store');
    store = await SwimStore.open(dir);
  });
  tearDown(() => dir.deleteSync(recursive: true));

  test('report files into the swim started with it', () {
    final swim = store.startSwim(_at, [_a, _b]);
    expect(store.file(_a, _report(1), []), FileResult.added);
    expect(
      store.file(_b, _report(7, time: '2027-01-01T18:05:01Z'), []),
      FileResult.added,
    );
    expect(store.swims, hasLength(1));
    expect(store.swims.single.id, swim.id);
    expect(store.swims.single.startedAt, _at);
    expect(store.swims.single.reports.map((r) => (r.board, r.number)), [
      (_a, 1),
      (_b, 7),
    ]);
  });

  test('a report with no matching swim is its own swim', () {
    store.startSwim(_at, [_a]);
    // more than 60 s away, for a board that was in the swim and one that was not
    store.file(_a, _report(1, time: '2027-01-01T18:06:01Z'), []);
    store.file(_b, _report(1, time: '2027-01-01T18:03:59Z'), []);
    expect(store.swims, hasLength(3));
    expect(store.swims.first.startedAt, DateTime.utc(2027, 1, 1, 18, 6, 1));
    expect(store.swims.first.boards, [_a]);
  });

  test('60 s away still matches, and the nearest swim wins', () {
    final first = store.startSwim(_at, [_a]);
    final second = store.startSwim(_at.add(const Duration(seconds: 70)), [_a]);
    store.file(_a, _report(1, time: '2027-01-01T18:04:00Z'), []);
    store.file(_a, _report(2, time: '2027-01-01T18:05:40Z'), []);
    Swim of(Swim s) => store.swims.firstWhere((x) => x.id == s.id);
    expect(of(first).reports.map((r) => r.number), [1]);
    expect(of(second).reports.map((r) => r.number), [2]);
  });

  test('time unknown is its own swim', () {
    store.startSwim(_at, [_a]);
    store.file(_a, _report(1, time: null), []);
    store.file(_a, _report(2, time: null), []);
    expect(store.swims, hasLength(3));
    expect(store.swims.first.startedAt, _at);
    // swims without a time come after the others, the last filed first
    expect(store.swims.skip(1).map((s) => s.startedAt), [null, null]);
    expect(store.swims.skip(1).map((s) => s.reports.single.number), [2, 1]);
  });

  test('swims are newest first', () {
    store.file(_a, _report(2, time: '2027-01-01T19:00:00Z'), []);
    store.file(_a, _report(1, time: '2026-12-30T19:00:00Z'), []);
    store.file(_a, _report(3, time: '2027-01-02T19:00:00Z'), []);
    expect(store.swims.map((s) => s.reports.single.number), [3, 2, 1]);
  });

  test('no duplicates, deleted stays deleted', () {
    expect(store.has(_a, 1), isFalse);
    expect(store.file(_a, _report(1), []), FileResult.added);
    expect(store.has(_a, 1), isTrue);
    expect(store.has(_b, 1), isFalse);
    expect(store.file(_a, _report(1), []), FileResult.duplicate);
    expect(store.swims.single.reports, hasLength(1));

    store.deleteSwim(store.swims.single.id);
    expect(store.file(_a, _report(1), []), FileResult.deleted);
    expect(store.swims, isEmpty);
    expect(store.has(_a, 1), isFalse);
  });

  test('delete queues a board delete per report', () {
    store.startSwim(_at, [_a, _b]);
    store.file(_a, _report(1), []);
    store.file(_b, _report(7), []);
    final swim = store.swims.single;
    store.correctPool(swim.id, 25);
    store.deleteSwim(swim.id);

    expect(store.pendingDeletes(_a), [const PendingDelete(_a, 1)]);
    expect(store.pendingDeletes(_b), [const PendingDelete(_b, 7)]);
    // nothing left to correct
    expect(store.pendingPools(_a), isEmpty);
    store.doneDelete(_a, 1);
    expect(store.pendingDeletes(_a), isEmpty);
    expect(store.pendingDeletes(_b), hasLength(1));
    expect(store.file(_a, _report(1), []), FileResult.deleted);
  });

  test('correct pool queues a board update and changes the numbers', () {
    store.startSwim(_at, [_a, _b]);
    store.file(_a, _report(1), []);
    store.file(_b, _report(7), []);
    final id = store.swims.single.id;
    store.correctPool(id, 25);

    expect(store.swims.single.pool, 25);
    for (final stored in store.swims.single.reports) {
      expect(stored.lines, _report(stored.number).lines);
      final report = stored.report;
      expect(report.pool, 25);
      final summary = reportSummary(report);
      String tile(String key) =>
          summary.tiles.firstWhere((t) => t.key == key).value;
      expect(tile('pool'), '25');
      expect(tile('distance'), '50');
      expect(summary.strokes.single.metres, 50);
    }
    expect(store.pendingPools(_a), [const PendingPool(_a, 1, 25)]);
    expect(store.pendingPools(_b), [const PendingPool(_b, 7, 25)]);

    // a later correction replaces the queued one, and finishing the old one keeps it
    final old = store.pendingPools(_a).single;
    store.correctPool(id, null);
    expect(store.pendingPools(_a), [const PendingPool(_a, 1, null)]);
    expect(store.swims.single.reports.first.report.pool, isNull);
    store.donePool(old);
    expect(store.pendingPools(_a), hasLength(1));
    store.donePool(store.pendingPools(_a).single);
    expect(store.pendingPools(_a), isEmpty);
    expect(store.pendingPools(_b), hasLength(1));
  });

  test('best prefers a wrist report, then more full lengths', () {
    StoredReport best(List<(String, BoardReport)> reports) {
      return SwimStore.best(
        Swim(
          id: 'x',
          startedAt: _at,
          boards: const [_a, _b],
          reports: [
            for (final (board, r) in reports)
              StoredReport(
                board: board,
                number: r.number,
                time: r.time,
                lines: r.lines,
                tempLines: const [],
              ),
          ],
        ),
      )!;
    }

    final head = _report(1, position: 'head', full: 9);
    final unknown = _report(2, position: '?', full: 0);
    final wrist = _report(3, full: 1);
    expect(best([(_a, head), (_b, wrist)]).number, 3);
    expect(best([(_a, unknown), (_b, head)]).number, 1);
    expect(
      best([(_a, _report(1, full: 2, part: 3)), (_b, _report(2, full: 3))])
          .number,
      2,
    );
    expect(
      best([(_a, _report(1, full: 2)), (_b, _report(2, full: 2, part: 1))])
          .number,
      2,
    );
    // a tie: the board earlier in the swim's boards, whatever the filing order
    expect(best([(_b, _report(2)), (_a, _report(1))]).board, _a);
  });

  test('a swim with no report yet has no best one', () {
    expect(SwimStore.best(store.startSwim(_at, [_a])), isNull);
  });

  test('a swim takes one report from each board', () {
    final swim = store.startSwim(_at, [_a]);
    store.file(_a, _report(1), []);
    store.file(_a, _report(2, time: '2027-01-01T18:05:30Z'), []);
    expect(store.swims, hasLength(2));
    final first = store.swims.firstWhere((s) => s.id == swim.id);
    expect(first.reports.map((r) => r.number), [1]);
    expect(store.swims.first.reports.single.number, 2);
  });

  test('boards started without the app make one swim', () {
    store.file(_a, _report(1), []);
    store.file(_b, _report(7, time: '2027-01-01T18:06:02Z'), []);
    expect(store.swims.single.reports.map((r) => (r.board, r.number)), [
      (_a, 1),
      (_b, 7),
    ]);
    // 61 s from the swim's start
    store.file('XIAO-0003', _report(1, time: '2027-01-01T18:06:03Z'), []);
    expect(store.swims, hasLength(2));
  });

  test('the swim started on the board comes before a nearer one', () {
    store.file(_b, _report(7, time: '2027-01-01T18:05:02Z'), []);
    final started = store.startSwim(_at.subtract(const Duration(seconds: 20)), [
      _a,
    ]);
    store.file(_a, _report(1), []);
    final swim = store.swims.firstWhere((s) => s.id == started.id);
    expect(swim.reports.single.board, _a);
  });

  test('a late report of a deleted swim is deleted on its board', () async {
    final swim = store.startSwim(_at, [_a, _b]);
    store.file(_a, _report(1), []);
    store.deleteSwim(swim.id);
    store.doneDelete(_a, 1);

    // tombstones are kept in the file
    final again = await SwimStore.open(dir);
    expect(again.file(_b, _report(7), []), FileResult.deleted);
    expect(again.swims, isEmpty);
    expect(again.pendingDeletes(_b), [const PendingDelete(_b, 7)]);
    // seen again: still deleted, and not queued twice
    again.doneDelete(_b, 7);
    expect(again.file(_b, _report(7), []), FileResult.deleted);
    expect(again.pendingDeletes(_b), isEmpty);
    expect(again.file(_a, _report(1), []), FileResult.deleted);
    // the deleted swim had its report from each board: the next one is another swim
    expect(
      again.file(_b, _report(8, time: '2027-01-01T18:05:40Z'), []),
      FileResult.added,
    );
    expect(again.pendingDeletes(_b), isEmpty);
  });

  test('a swim deleted before any report takes its reports with it', () {
    store.deleteSwim(store.startSwim(_at, [_a]).id);
    expect(store.file(_a, _report(1), []), FileResult.deleted);
    expect(store.pendingDeletes(_a), [const PendingDelete(_a, 1)]);
    // another time is not that swim's
    expect(
      store.file(_a, _report(2, time: '2027-01-01T18:07:00Z'), []),
      FileResult.added,
    );
  });

  // without the delete these two make one swim ('boards started without the app make one swim')
  test('a late report from another board of a deleted swim is deleted too', () {
    store.file(_a, _report(1), []);
    store.deleteSwim(store.swims.single.id);
    expect(
      store.file(_b, _report(7, time: '2027-01-01T18:05:04Z'), []),
      FileResult.deleted,
    );
    expect(store.pendingDeletes(_b), [const PendingDelete(_b, 7)]);
    expect(store.swims, isEmpty);
  });

  test('a nearer swim wins over a deleted one', () {
    final gone = store.startSwim(_at, [_a]);
    final kept = store.startSwim(_at.add(const Duration(seconds: 30)), [_a]);
    store.deleteSwim(gone.id);
    expect(
      store.file(_a, _report(1, time: '2027-01-01T18:05:28Z'), []),
      FileResult.added,
    );
    expect(store.swims.single.id, kept.id);
    expect(store.pendingDeletes(_a), isEmpty);
  });

  test('a report filed after a pool correction is corrected too', () async {
    final swim = store.startSwim(_at, [_a, _b]);
    expect(swim.pool, isNull);
    store.file(_a, _report(1), []);
    store.correctPool(swim.id, 25);
    store.file(_b, _report(7), []);

    final again = await SwimStore.open(dir);
    final late = again.swims.single.reports.last;
    expect(late.lines, _report(7).lines);
    expect(late.report.pool, 25);
    expect(late.report.end.metres, 50);
    expect(again.pendingPools(_b), [const PendingPool(_b, 7, 25)]);
  });

  test('a pool of 0 or less unsets it', () async {
    final swim = store.startSwim(_at, [_a, _b]);
    store.file(_a, _report(1), []);
    for (final m in [0.0, -1.0]) {
      store.correctPool(swim.id, m);
      expect(store.swims.single.pool, isNull);
      expect(store.pendingPools(_a), [const PendingPool(_a, 1, null)]);
    }
    store.file(_b, _report(7), []);
    expect(store.pendingPools(_b), [const PendingPool(_b, 7, null)]);

    final again = await SwimStore.open(dir);
    for (final r in again.swims.single.reports) {
      expect(r.report.pool, isNull);
    }
  });

  test('a board keeps its Bluetooth name when it gets a label', () async {
    store.addBoard(const PairedBoard(name: _a, remoteId: '1'));
    store.file(_a, _report(1), []);
    store.addBoard(
      const PairedBoard(name: _a, remoteId: '1', label: 'Left wrist'),
    );
    final again = await SwimStore.open(dir);
    expect(again.boards.single.name, _a);
    expect(again.boards.single.label, 'Left wrist');
    expect(again.has(_a, 1), isTrue);
  });

  test('paired boards and settings', () {
    expect(store.settings.pool, isNull);
    expect(store.settings.rest, 15);
    store.addBoard(const PairedBoard(name: _a, remoteId: '1'));
    store.addBoard(const PairedBoard(name: _b, remoteId: '2'));
    // paired again under another name
    store.addBoard(const PairedBoard(name: 'Head', remoteId: '1'));
    expect(store.boards.map((b) => b.name), [_b, 'Head']);
    store.forgetBoard(_b);
    expect(store.boards.map((b) => b.remoteId), ['1']);
    store.setSettings(const Settings(pool: 33.3, rest: 20));
    expect(store.settings.pool, 33.3);
    expect(store.settings.rest, 20);
  });

  test('who set the settings survives reopening', () async {
    store.setSettings(const Settings(pool: 25, poolByUser: true));
    final again = await SwimStore.open(dir);
    expect(again.settings.poolByUser, isTrue);
    expect(again.settings.restByUser, isFalse);
  });

  test('a store from before the set-by-swimmer flags loads', () async {
    File('${dir.path}/swims.json').writeAsStringSync(
      '{"boards":[],"settings":{"pool":25,"rest":12},"nextId":1,'
      '"activeSwim":null,"swims":[],"deletedSwims":[],'
      '"pendingDeletes":[],"pendingPools":[]}',
    );
    final again = await SwimStore.open(dir);
    expect(again.settings.pool, 25);
    expect(again.settings.rest, 12);
    expect(again.settings.poolByUser, isFalse);
    expect(again.settings.restByUser, isFalse);
  });

  test('store survives reopening', () async {
    store.addBoard(const PairedBoard(name: _a, remoteId: '1'));
    store.setSettings(const Settings(pool: 25, rest: 12));
    store.startSwim(_at, [_a, _b]);
    store.file(_a, _report(1), ['report temps end 0']);
    store.file(_a, _report(2, time: null), []);
    store.file(_a, _report(3, time: '2027-01-01T10:00:00Z'), []);
    store.deleteSwim(store.swims.firstWhere((s) => s.startedAt != _at).id);
    store.correctPool(store.swims.firstWhere((s) => s.startedAt == _at).id, 25);
    expect(File('${dir.path}/swims.json').existsSync(), isTrue);
    expect(dir.listSync(), hasLength(1));

    final again = await SwimStore.open(dir);
    expect(again.boards.single.name, _a);
    expect(again.boards.single.remoteId, '1');
    expect(again.settings.pool, 25);
    expect(again.settings.rest, 12);
    expect(again.swims.map((s) => s.id), store.swims.map((s) => s.id));
    final swim = again.swims.firstWhere((s) => s.startedAt == _at);
    expect(swim.boards, [_a, _b]);
    final report = swim.reports.single;
    expect(report.time, DateTime.utc(2027, 1, 1, 18, 5, 2));
    expect(report.tempLines, ['report temps end 0']);
    expect(report.report.pool, 25);
    expect(again.pendingDeletes(_a), store.pendingDeletes(_a));
    expect(again.pendingDeletes(_a), hasLength(1));
    expect(again.pendingPools(_a), [const PendingPool(_a, 1, 25)]);
    final deleted = again.pendingDeletes(_a).single.number;
    expect(again.file(_a, _report(deleted), []), FileResult.deleted);
    // ids are not reused
    final next = again.startSwim(_at, [_a]);
    expect(store.swims.map((s) => s.id), isNot(contains(next.id)));
  });
}
