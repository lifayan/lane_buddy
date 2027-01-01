import 'dart:async';
import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:lanebuddy/app/swim_controller.dart';
import 'package:lanebuddy/board/board_client.dart';
import 'package:lanebuddy/board/shell.dart';
import 'package:lanebuddy/store/models.dart';
import 'package:lanebuddy/store/swim_store.dart';

import 'fake_board.dart';

const _a = 'XIAO-F89D';
const _b = 'XIAO-1A2B';
final _at = fakeAt;

void main() {
  late Directory dir;
  late SwimStore store;
  late FakeBoards boards;
  late FakeBoard a;
  late FakeBoard b;
  late SwimController controller;
  var waits = 0;
  FutureOr<void> Function()? onWait;

  setUp(() async {
    dir = Directory.systemTemp.createTempSync('swim_controller');
    store = await SwimStore.open(dir);
    store.addBoard(const PairedBoard(name: _a, remoteId: '1'));
    store.addBoard(const PairedBoard(name: _b, remoteId: '2'));
    a = FakeBoard();
    b = FakeBoard();
    boards = FakeBoards()..found.addAll({_a: a, _b: b});
    waits = 0;
    onWait = null;
    controller = SwimController(
      store,
      boards,
      now: () => _at,
      wait: (_) async {
        waits++;
        await onWait?.call();
      },
    );
  });
  tearDown(() => dir.deleteSync(recursive: true));

  Iterable<(String, int)> held() =>
      store.swims.expand((s) => s.reports).map((r) => (r.board, r.number));

  group('start', () {
    test('start on two boards creates one swim', () async {
      final out = await controller.startSwim();
      expect(out.started, [_a, _b]);
      expect(out.notFound, isEmpty);
      expect(out.full, isEmpty);
      expect(store.swims.single.boards, [_a, _b]);
      expect(store.swims.single.startedAt, _at);
      expect(controller.swimming, isTrue);
      // the clock is set first, so that the report has its time
      expect(a.log, ['clock', 'start']);
    });

    test('a board not found does not block', () async {
      boards.found.remove(_b);
      final out = await controller.startSwim();
      expect(out.started, [_a]);
      expect(out.notFound, [_b]);
      expect(store.swims.single.boards, [_a]);
      expect(controller.boardStates, {
        _a: BoardState.inRange,
        _b: BoardState.away,
      });
    });

    test('a full board is reported and not started', () async {
      b.startResult = StartResult.full;
      final out = await controller.startSwim();
      expect(out.started, [_a]);
      expect(out.full, [_b]);
      expect(store.swims.single.boards, [_a]);
    });

    test('no swim when no board starts', () async {
      a.startResult = StartResult.full;
      b.startResult = const StartFailed('imu not ready');
      final out = await controller.startSwim();
      expect(out.started, isEmpty);
      expect(out.failed, {_b: 'imu not ready'});
      expect(store.swims, isEmpty);
      expect(controller.swimming, isFalse);
    });

    test('already recording counts as started', () async {
      a.startResult = StartResult.alreadyRecording;
      final out = await controller.startSwim();
      expect(out.started, [_a, _b]);
      expect(store.swims, hasLength(1));
    });

    test('a skipped board is not started', () async {
      final out = await controller.startSwim(skip: {_b});
      expect(out.started, [_a]);
      expect(b.log, isEmpty);
    });

    test('starting again adds a board to the swim, not a swim', () async {
      b.startResult = StartResult.full;
      await controller.startSwim();
      b.startResult = StartResult.started;
      a.log.clear();
      final out = await controller.startSwim();
      expect(out.started, [_a, _b]);
      expect(a.log, isEmpty);
      expect(store.swims, hasLength(1));
      await controller.stopSwim();
      expect(b.log, contains('stop'));
    });

    test('two presses make one swim', () async {
      await Future.wait([controller.startSwim(), controller.startSwim()]);
      expect(store.swims, hasLength(1));
      expect(a.log.where((l) => l == 'start'), hasLength(1));
    });

    test('start sends the settings first', () async {
      store.setSettings(
        const Settings(pool: 50, rest: 20, poolByUser: true, restByUser: true),
      );
      await controller.startSwim();
      expect(a.log, ['clock', 'pool 50.0', 'rest 20.0', 'start']);
    });
  });

  group('stop', () {
    test('stop then sync files both reports into the swim', () async {
      await controller.startSwim();
      a.add(1);
      b.add(7, off: const Duration(seconds: 2));
      await controller.stopSwim();
      expect(controller.swimming, isFalse);
      expect(a.log, contains('stop'));
      expect(b.log, contains('stop'));
      expect(store.swims, hasLength(1));
      expect(held(), unorderedEquals([(_a, 1), (_b, 7)]));
      expect(store.swims.single.reports.first.tempLines, [
        'report temps end 0',
      ]);
      expect(waits, 0);
    });

    test('a board that stopped by itself is stopped', () async {
      await controller.startSwim(skip: {_b});
      a.stopError = BoardError('not recording');
      a.add(1, status: 'in progress');
      onWait = () => a.add(1);
      await controller.stopSwim();
      expect(controller.swimming, isFalse);
      expect(waits, greaterThan(0));
      expect(held(), [(_a, 1)]);
    });

    test('Start is refused while the boards are being stopped', () async {
      await controller.startSwim(skip: {_b});
      final answer = Completer<void>();
      a.stopAnswer = answer.future;
      final stop = controller.stopSwim();
      expect(controller.stopping, isTrue);
      final out = await controller.startSwim();
      expect(out.stopping, isTrue);
      expect(out.started, isEmpty);
      expect(b.log, isEmpty);
      answer.complete();
      await stop;
      expect(a.log.where((l) => l == 'start'), hasLength(1));
      expect(store.swims, hasLength(1));
      expect(controller.stopping, isFalse);
    });

    test('Start works while the reports are still coming in', () async {
      await controller.startSwim(skip: {_b});
      a.add(1, status: 'in progress');
      onWait = () async {
        expect(controller.stopping, isFalse);
        expect(controller.swimming, isFalse);
        final out = await controller.startSwim();
        expect(out.stopping, isFalse);
        expect(out.started, [_a, _b]);
      };
      await controller.stopSwim();
      // what is in progress now is the new swim: no more retries
      expect(waits, 1);
      expect(controller.swimming, isTrue);
      expect(store.swims, hasLength(2));
      expect(b.log, contains('start'));
    });

    test('a board out of range at Stop syncs later', () async {
      await controller.startSwim();
      boards.found.remove(_b);
      b.add(7);
      a.add(1);
      await controller.stopSwim();
      expect(controller.swimming, isFalse);
      expect(held(), [(_a, 1)]);
      boards.found[_b] = b;
      await controller.sync(_b);
      expect(store.swims, hasLength(1));
      expect(held(), [(_a, 1), (_b, 7)]);
    });

    test('a report still settling after Stop is waited for', () async {
      await controller.startSwim(skip: {_b});
      a.add(1, status: 'in progress');
      onWait = () {
        if (waits == 2) a.add(1);
      };
      await controller.stopSwim();
      expect(waits, 2);
      expect(held(), [(_a, 1)]);
    });

    test('the wait after Stop ends', () async {
      await controller.startSwim(skip: {_b});
      a.add(1, status: 'in progress');
      await controller.stopSwim();
      expect(waits, 20);
      expect(held(), isEmpty);
    });
  });

  group('relaunch', () {
    Future<SwimController> relaunch() async =>
        SwimController(await SwimStore.open(dir), boards, now: () => _at);

    test('the swim under way is still there to stop', () async {
      await controller.startSwim();
      final id = store.swims.single.id;
      final again = await relaunch();
      expect(again.swimming, isTrue);
      a.add(1);
      b.add(7);
      await again.stopSwim();
      expect(a.log, contains('stop'));
      expect(b.log, contains('stop'));
      final swim = again.store.swims.single;
      expect(swim.id, id);
      expect(swim.reports.map((r) => r.board), unorderedEquals([_a, _b]));
      expect((await relaunch()).swimming, isFalse);
    });

    test('a board added to the swim is still there to stop', () async {
      b.startResult = StartResult.full;
      await controller.startSwim();
      b.startResult = StartResult.started;
      await controller.startSwim();
      b.log.clear();
      await (await relaunch()).stopSwim();
      expect(b.log, contains('stop'));
    });

    test('Stop ends the swim though a board did not answer', () async {
      await controller.startSwim();
      boards.found.clear();
      await controller.stopSwim();
      expect((await relaunch()).swimming, isFalse);
    });
  });

  group('sync', () {
    test('sync resumes after a dropped link', () async {
      a.add(1);
      a.add(2, off: const Duration(hours: 1));
      a.add(3, off: const Duration(hours: 2));
      a.reportErrors[2] = LinkLost();
      await controller.sync(_a);
      expect(held(), [(_a, 1)]);
      expect(controller.boardStates[_a], BoardState.away);
      a.reportErrors.clear();
      a.log.clear();
      await controller.sync(_a);
      expect(held(), unorderedEquals([(_a, 1), (_a, 2), (_a, 3)]));
      expect(a.log.where((l) => l.startsWith('show')), ['show 2', 'show 3']);
    });

    test('in-progress report waits', () async {
      a.add(1, status: 'in progress');
      await controller.sync(_a);
      expect(held(), isEmpty);
      expect(a.log, isNot(contains('show 1')));
      a.add(1);
      await controller.sync(_a);
      expect(held(), [(_a, 1)]);
    });

    test('an incomplete report is taken', () async {
      a.add(1, status: 'incomplete');
      await controller.sync(_a);
      expect(held(), [(_a, 1)]);
    });

    test('a report that cannot be read does not stop the others', () async {
      a.add(1);
      a.add(2, off: const Duration(hours: 1));
      a.reportErrors[1] = BoardError('flash error (-5)');
      await controller.sync(_a);
      expect(held(), [(_a, 2)]);
    });

    test(
      'a board error on the readings files the report without them',
      () async {
        a.add(1);
        a.tempsError = BoardError('flash error (-5)');
        await controller.sync(_a);
        expect(store.swims.single.reports.single.tempLines, isEmpty);
      },
    );

    test('readings that arrived incomplete are asked again', () async {
      a.add(1);
      a.tempsError = TempsIncomplete();
      await controller.sync(_a);
      expect(held(), isEmpty);
      a.tempsError = null;
      await controller.sync(_a);
      expect(store.swims.single.reports.single.tempLines, isNotEmpty);
    });

    test('a silent board on the readings files nothing', () async {
      a.add(1);
      a.tempsError = Quiet('report temps 1', const []);
      await controller.sync(_a);
      expect(held(), isEmpty);
    });

    test('sync pushes the settings only when they differ', () async {
      store.setSettings(
        const Settings(pool: 50, rest: 15, poolByUser: true, restByUser: true),
      );
      await controller.sync(_a);
      expect(a.log.take(3), ['clock', 'pool 50.0', 'list']);
      a.log.clear();
      await controller.sync(_a);
      expect(a.log.take(2), ['clock', 'list']);
      store.setSettings(
        const Settings(rest: 20, poolByUser: true, restByUser: true),
      );
      a.log.clear();
      await controller.sync(_a);
      expect(a.log.take(4), ['clock', 'pool null', 'rest 20.0', 'list']);
    });

    test('a board keeps its pool while the swimmer has set none', () async {
      a.poolSet = 50;
      var heard = 0;
      controller.addListener(() => heard++);
      await controller.sync(_a);
      expect(store.settings.pool, 50);
      expect(store.settings.poolByUser, isFalse);
      expect(a.poolSet, 50);
      expect(a.log.where((l) => l.startsWith('pool')), isEmpty);
      expect(heard, greaterThan(0));
      // a board without a pool does not unset what was taken over
      await controller.sync(_b);
      expect(store.settings.pool, 50);
      expect(b.log.where((l) => l.startsWith('pool')), isEmpty);
    });

    test('the pool the swimmer set goes to the board', () async {
      a.poolSet = 50;
      store.setSettings(const Settings(pool: 25, poolByUser: true));
      await controller.sync(_a);
      expect(a.poolSet, 25);
      expect(store.settings.pool, 25);
    });

    test('a board keeps its rest while the swimmer has set none', () async {
      a.restSet = 20;
      await controller.sync(_a);
      expect(store.settings.rest, 20);
      expect(store.settings.restByUser, isFalse);
      expect(a.log.where((l) => l.startsWith('rest')), isEmpty);
    });

    test('the rest the swimmer set goes to the board', () async {
      a.restSet = 20;
      store.setSettings(const Settings(rest: 12, restByUser: true));
      await controller.sync(_a);
      expect(a.restSet, 12);
      expect(store.settings.rest, 12);
    });

    test('a pool set while the board is being asked wins', () async {
      a.poolSet = 50;
      a.onPool = () =>
          store.setSettings(const Settings(pool: 25, poolByUser: true));
      await controller.sync(_a);
      expect(store.settings.pool, 25);
      expect(a.poolSet, 25);
    });

    test('readings incomplete 3 syncs in a row: filed without them', () async {
      a.add(1);
      a.tempsError = TempsIncomplete();
      await controller.sync(_a);
      await controller.sync(_a);
      expect(held(), isEmpty);
      await controller.sync(_a);
      expect(store.swims.single.reports.single.tempLines, isEmpty);
    });

    test('two syncs at once read a report once', () async {
      a.add(1);
      await Future.wait([controller.sync(_a), controller.sync(_a)]);
      expect(a.log.where((l) => l == 'show 1'), hasLength(1));
    });

    test('a board not found is away, and one not paired is left', () async {
      boards.found.remove(_a);
      await controller.sync(_a);
      await controller.sync('XIAO-0000');
      expect(controller.boardStates[_a], BoardState.away);
    });

    test('listeners hear of a filed report', () async {
      var heard = 0;
      controller.addListener(() => heard = store.swims.length);
      a.add(1);
      await controller.sync(_a);
      expect(heard, 1);
    });
  });

  group('delete and correct', () {
    Future<String> swimOfBoth() async {
      a.add(1);
      b.add(7);
      await controller.sync(_a);
      await controller.sync(_b);
      return store.swims.single.id;
    }

    test(
      'delete swim deletes on boards in range and later on the others',
      () async {
        final id = await swimOfBoth();
        boards.found.remove(_b);
        await controller.deleteSwim(id);
        expect(store.swims, isEmpty);
        expect(a.saved, isEmpty);
        expect(b.saved.keys, [7]);
        boards.found[_b] = b;
        b.log.clear();
        await controller.sync(_b);
        // the delete goes before the import, so the report is not fetched again (the
        // second list is cleanup's)
        expect(b.log, ['clock', 'delete 7', 'list', 'list']);
        expect(store.pendingDeletes(_b), isEmpty);
        expect(store.swims, isEmpty);
      },
    );

    test('a report of a deleted swim that arrives later is deleted', () async {
      await controller.startSwim();
      a.add(1);
      boards.found.remove(_b);
      await controller.stopSwim();
      await controller.deleteSwim(store.swims.single.id);
      boards.found[_b] = b;
      b.add(7);
      await controller.sync(_b);
      expect(store.swims, isEmpty);
      expect(b.saved, isEmpty);
      expect(store.pendingDeletes(_b), isEmpty);
    });

    test('a delete the board no longer needs is forgotten', () async {
      final id = await swimOfBoth();
      a.saved.clear();
      await controller.deleteSwim(id);
      expect(store.pendingDeletes(_a), isEmpty);
    });

    test('a delete that fails otherwise is kept', () async {
      final id = await swimOfBoth();
      a.deleteError = BoardError('flash error (-5)');
      await controller.deleteSwim(id);
      expect(store.pendingDeletes(_a), hasLength(1));
      expect(store.swims, isEmpty);
    });

    test('no report storage keeps what is queued', () async {
      final id = await swimOfBoth();
      a.deleteError = BoardError('no report storage');
      b.poolError = BoardError('no report storage');
      await controller.correctPool(id, 25);
      expect(store.pendingPools(_b), hasLength(1));
      await controller.deleteSwim(id);
      expect(store.pendingDeletes(_a), hasLength(1));
    });

    test('a pool correction goes to the boards', () async {
      final id = await swimOfBoth();
      b.saved.clear();
      a.log.clear();
      await controller.correctPool(id, 25);
      expect(store.swims.single.pool, 25);
      expect(a.log, contains('report pool 1 25.0'));
      expect(store.pendingPools(_a), isEmpty);
      expect(store.pendingPools(_b), isEmpty);
    });
  });

  group('cleanup', () {
    test('cleanup deletes only reports the phone has', () async {
      for (var n = 1; n <= 3; n++) {
        a.add(n, off: Duration(hours: n));
      }
      a.reportErrors[1] = BoardError('flash error (-5)');
      a.slots = 0;
      await controller.sync(_a);
      expect(a.saved.keys, [1]);
      expect(held(), unorderedEquals([(_a, 2), (_a, 3)]));
    });

    test('cleanup takes the oldest 5 and stops when there is room', () async {
      for (var n = 1; n <= 12; n++) {
        a.add(n, off: Duration(hours: n));
      }
      a.slots = 2;
      await controller.sync(_a);
      expect(a.saved.keys, unorderedEquals([6, 7, 8, 9, 10, 11, 12]));
    });

    test('no cleanup with 5 free', () async {
      a.add(1);
      a.slots = 5;
      await controller.sync(_a);
      expect(a.saved.keys, [1]);
    });
  });

  group('recordings', () {
    test('a failure to list them reaches the caller', () async {
      a.recordingsError = BoardError('no recording list');
      await expectLater(controller.recordings(_a), throwsA(isA<BoardError>()));
      boards.found.remove(_a);
      await expectLater(controller.recordings(_a), throwsA(isA<LinkLost>()));
      expect(controller.boardStates[_a], BoardState.away);
    });

    test('erase goes to the board', () async {
      await controller.eraseRecording(_a, 3);
      expect(a.log, ['erase 3']);
    });
  });
}
