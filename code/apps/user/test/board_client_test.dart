import 'package:fake_async/fake_async.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:lanebuddy/board/board_client.dart';
import 'package:lanebuddy/board/shell.dart';

import 'fake_transport.dart';

const entry = 'report 7: 2026-12-29T09:31:00Z, complete, 2 lengths, 100 m';
const show = [
  entry,
  'report temp imu 21.4 C (start 21.4, end 21.5), chip 31.8 C (start 31.8, end 31.8)',
  'swim position wrist',
  'swim pool 50 m',
  'swim len 1: set 1, 10.0 s, 55.0 s, 20 strokes, full, stops 0, stroke freestyle, 50 m',
  'swim len 2: set 1, 65.0 s, 56.0 s, 21 strokes, full, stops 0, stroke backstroke, 50 m',
  'swim end 2 lengths, 2 full, 100 m, dropped 0',
];

(BoardClient, FakeTransport) board([
  Map<String, List<String>> script = const {},
]) {
  final t = FakeTransport(script);
  return (BoardClient(Shell(t)), t);
}

/// What [run] has given after the fake clock moved by [wait]: the value, the error, or null
/// while it is still waiting.
Object? after(
  Duration wait,
  Map<String, List<String>> script,
  Future<Object?> Function(BoardClient) run,
) {
  Object? got;
  fakeAsync((clock) {
    final (client, _) = board(script);
    run(client).then<void>(
      (v) => got = v ?? 'done',
      onError: (Object e) {
        got = e;
      },
    );
    clock.elapse(wait);
  });
  return got;
}

const second = Duration(seconds: 1);
const ms = Duration(milliseconds: 1);

void main() {
  group('start', () {
    test('start sends rec start 104 and never force', () async {
      final (client, t) = board({
        'rec start 104': ['rec: recording, 104 Hz'],
      });
      expect(await client.start(), StartResult.started);
      expect(t.commands, ['rec start 104']);
    });

    test('start maps "rec: error, storage full" to full', () async {
      final (client, t) = board({
        'rec start 104': ['rec: error, storage full (rec start force)'],
      });
      expect(await client.start(), StartResult.full);
      expect(t.commands, ['rec start 104']);
    });

    test(
      'start maps "rec: error, already recording" to alreadyRecording',
      () async {
        final (client, _) = board({
          'rec start 104': ['rec: error, already recording'],
        });
        expect(await client.start(), StartResult.alreadyRecording);
      },
    );

    test('another error is failed, with the reason', () async {
      final (client, _) = board({
        'rec start 104': ['rec: error, imu not ready'],
      });
      final got = await client.start();
      expect(got, isA<StartFailed>());
      expect((got as StartFailed).reason, 'imu not ready');
    });
  });

  test('stop sends rec stop, and throws the board\'s error', () async {
    final (ok, t) = board({
      'rec stop': ['rec: stored, 100 samples, 104 Hz, 0.9 s, downloaded no'],
    });
    await ok.stop();
    expect(t.commands, ['rec stop']);
    final (bad, _) = board({
      'rec stop': ['rec: error, not recording'],
    });
    await expectLater(
      bad.stop(),
      throwsA(
        isA<BoardError>().having((e) => e.reason, 'reason', 'not recording'),
      ),
    );
  });

  group('version', () {
    test('reads the version', () async {
      final (client, _) = board({
        'version': ['version 1.2.3'],
      });
      final v = await client.version();
      expect([v.major, v.minor, v.patch], [1, 2, 3]);
    });

    test('old firmware has version 0.0.0', () async {
      final (client, _) = board({
        'version': ['version: command not found'],
      });
      final v = await client.version();
      expect([v.major, v.minor, v.patch], [0, 0, 0]);
    });
  });

  group('settings', () {
    test('setClock sends the Unix seconds', () async {
      final (client, t) = board({
        'clock set 1798528380': ['clock 1798528380'],
      });
      await client.setClock(DateTime.fromMillisecondsSinceEpoch(1798528380999));
      expect(t.commands, ['clock set 1798528380']);
      expect(t.writes, [20, 2]);
      expect(t.written, 'clock set 1798528380\r\n'.codeUnits);
    });

    test('a clock error is thrown', () async {
      final (client, _) = board({
        'clock set 1': ['clock: error, time must be UTC Unix seconds'],
      });
      await expectLater(
        client.setClock(DateTime.fromMillisecondsSinceEpoch(1000)),
        throwsA(isA<BoardError>()),
      );
    });

    test('pool and rest are read and set', () async {
      final (client, t) = board({
        'swim pool': ['swim pool unset'],
        'swim pool 50': ['swim pool 50 m'],
        'swim pool 33.3': ['swim pool 33.3 m'],
        'swim pool off': ['swim pool unset'],
        'swim rest': ['swim rest 15 s'],
        'swim rest 20.5': ['swim rest 20.5 s'],
      });
      expect(await client.pool(), null);
      await client.setPool(50);
      await client.setPool(33.3);
      await client.setPool(null);
      expect(await client.rest(), 15.0);
      await client.setRest(20.5);
      expect(t.commands, [
        'swim pool',
        'swim pool 50',
        'swim pool 33.3',
        'swim pool off',
        'swim rest',
        'swim rest 20.5',
      ]);
    });

    test('a swim error is thrown', () async {
      final (client, _) = board({
        'swim pool 500': ['swim: error, pool must be 5 to 100 m, or off'],
      });
      await expectLater(client.setPool(500), throwsA(isA<BoardError>()));
    });
  });

  group('reports', () {
    test('reports parses list and free', () async {
      final (client, _) = board({
        'report list': [
          entry,
          'report 8: time unknown, in progress, 0 lengths, pool unset',
          'report end 2 reports, 241 free',
        ],
      });
      final got = await client.reports();
      expect(got.items.map((r) => r.number), [7, 8]);
      expect(got.items.last.status, 'in progress');
      expect(got.free, 241);
      expect(got.full, false);
    });

    test('a full list', () async {
      final (client, _) = board({
        'report list': ['report end 0 reports, full'],
      });
      final got = await client.reports();
      expect(got.items, isEmpty);
      expect(got.full, true);
    });

    test('a list with a line lost is an error', () async {
      final (client, _) = board({
        'report list': [entry, 'report end 2 reports, 241 free'],
      });
      await expectLater(client.reports(), throwsA(isA<BoardError>()));
    });

    test('report(7) parses report show lines', () async {
      final (client, _) = board({'report show 7': show});
      final r = await client.report(7);
      expect(r.number, 7);
      expect(r.time, DateTime.utc(2026, 12, 29, 9, 31));
      expect(r.status, 'complete');
      expect(r.lines, show);
      expect(r.position, 'wrist');
      expect(r.pool, 50.0);
      expect(r.lengths.map((l) => l.stroke), ['freestyle', 'backstroke']);
      expect(r.end.metres, 100);
      expect(r.temps!.imu!.median, 21.4);
    });

    test('report(7) with a line lost is an error', () async {
      final (client, _) = board({
        'report show 7': [...show]..removeAt(4),
      });
      await expectLater(client.report(7), throwsA(isA<BoardError>()));
    });

    test('a report error is thrown with its reason', () async {
      final (client, _) = board({
        'report show 9': ['report: error, no report 9'],
      });
      await expectLater(
        client.report(9),
        throwsA(
          isA<BoardError>().having((e) => e.reason, 'reason', 'no report 9'),
        ),
      );
    });

    test('reportTemps gives the readings and the lines as sent', () async {
      const lines = [
        'report temp 1: 0.0 s, imu 25.0 C, chip 34.2 C',
        'report temp 2: 30.0 s, imu ? C, chip 33.0 C',
        'report temps end 2',
      ];
      final (client, _) = board({'report temps 7': lines});
      final got = await client.reportTemps(7);
      expect(got.lines, lines);
      expect(got.readings.map((r) => r.imu), [25.0, null]);
    });

    test('reportTemps: no readings has the end line only', () async {
      final (client, _) = board({
        'report temps 7': ['report temps end 0'],
      });
      final got = await client.reportTemps(7);
      expect(got.lines, ['report temps end 0']);
      expect(got.readings, isEmpty);
    });

    test('reportTemps: an error or a lost row is thrown', () async {
      for (final reply in [
        ['report: error, no report 7'],
        ['report temps end 2'],
      ]) {
        final (client, _) = board({'report temps 7': reply});
        await expectLater(client.reportTemps(7), throwsA(isA<BoardError>()));
      }
    });

    test('reportTemps: a lost row is told apart from a board error', () async {
      final (lost, _) = board({
        'report temps 7': ['report temps end 2'],
      });
      await expectLater(lost.reportTemps(7), throwsA(isA<TempsIncomplete>()));
      final (refused, _) = board({
        'report temps 7': ['report: error, no report 7'],
      });
      await expectLater(
        refused.reportTemps(7),
        throwsA(isNot(isA<TempsIncomplete>())),
      );
    });

    test('reportTemps: firmware without the command has none', () async {
      final (client, _) = board({
        'report temps 7': ['report: wrong parameter: temps'],
      });
      final got = await client.reportTemps(7);
      expect(got.lines, isEmpty);
      expect(got.readings, isEmpty);
    });

    test('reportTemps: firmware that answers with its help has none', () {
      final script = {
        'report temps 7': [
          'report - Saved swim reports',
          'Subcommands:',
          '  list  : Saved swim reports',
        ],
      };
      expect(after(ms * 400, script, (c) => c.reportTemps(7)), null);
      final got = after(ms * 600, script, (c) => c.reportTemps(7));
      expect((got! as TempsListing).lines, isEmpty);
      expect((got as TempsListing).readings, isEmpty);
    });

    test('delete and correct pool', () async {
      final (client, t) = board({
        'report delete 7': ['report 7 deleted'],
        'report pool 7 25': ['report 7 pool 25 m'],
        'report pool 7 off': ['report 7 pool unset'],
      });
      await client.deleteReport(7);
      await client.setReportPool(7, 25);
      await client.setReportPool(7, null);
      expect(t.commands, [
        'report delete 7',
        'report pool 7 25',
        'report pool 7 off',
      ]);
    });
  });

  group('recordings', () {
    const item =
        'rec item 3: stored, 100 samples, 104 Hz, 1.0 s, downloaded no, blocks 1';

    test('lists them newest first', () async {
      final (client, _) = board({
        'rec list': [
          item,
          'rec item 4: stored (incomplete), 5 samples, 104 Hz, 0.1 s, downloaded yes, blocks 1',
          'rec list end 2, free 40 of 60 blocks',
        ],
      });
      final got = await client.recordings();
      expect(got.map((r) => r.number), [4, 3]);
    });

    test('a lost line or an error is thrown', () async {
      for (final reply in [
        [item, 'rec list end 2, free 40 of 60 blocks'],
        ['rec: error, not on this board'],
        ['rec: wrong parameter: list'],
      ]) {
        final (client, _) = board({'rec list': reply});
        await expectLater(client.recordings(), throwsA(isA<BoardError>()));
      }
    });

    test('eraseRecording sends rec erase <n>', () async {
      final (client, t) = board({
        'rec erase 3': ['rec: idle, 0 samples, free 60 of 60 blocks'],
      });
      await client.eraseRecording(3);
      expect(t.commands, ['rec erase 3']);
    });
  });

  group('link', () {
    test('a dropped link throws LinkLost', () async {
      final (client, t) = board();
      final waiting = expectLater(client.reports(), throwsA(isA<LinkLost>()));
      await pumpEventQueue();
      t.drop();
      await waiting;
      // and nothing more is sent on it
      await expectLater(client.version(), throwsA(isA<LinkLost>()));
      expect(t.commands, ['report list']);
    });

    test('a silent board throws Quiet after the quiet time', () {
      expect(after(second * 9, const {}, (c) => c.reports()), null);
      expect(after(second * 11, const {}, (c) => c.reports()), isA<Quiet>());
    });

    test('the wait times', () {
      void waits(int seconds, Future<Object?> Function(BoardClient) run) {
        expect(after(second * seconds - ms, const {}, run), null);
        expect(after(second * seconds + ms, const {}, run), isA<Quiet>());
      }

      waits(5, (c) => c.start());
      waits(3, (c) => c.setClock(DateTime(2027)));
      waits(10, (c) => c.pool());
      waits(10, (c) => c.report(1));
      waits(60, (c) => c.deleteReport(1));
    });

    test('every line starts the quiet time again', () {
      fakeAsync((clock) {
        final t = FakeTransport();
        Object? got;
        Shell(t)
            .command('x', (l) => l == 'end', quiet: second * 5)
            .then((v) => got = v);
        for (final line in ['a', 'b', 'end']) {
          clock.elapse(second * 4);
          t.send([line]);
        }
        clock.flushMicrotasks();
        expect(got, [r'$ x', 'a', 'b', 'end']);
      });
    });

    test('commands run one after another', () async {
      final t = FakeTransport({
        'a': ['A'],
        'b': ['B'],
      });
      final shell = Shell(t);
      final a = shell.command('a', (l) => l == 'A');
      final b = shell.command('b', (l) => l == 'B');
      expect(t.commands, isNot(contains('b')));
      expect(await a, [r'$ a', 'A']);
      expect(await b, [r'$ b', 'B']);
    });

    test('a failed command does not stop the next', () {
      fakeAsync((clock) {
        final t = FakeTransport({
          'b': ['B'],
        });
        final shell = Shell(t);
        Object? first, later;
        shell
            .command('a', (l) => false)
            .then<void>(
              (_) {},
              onError: (Object e) {
                first = e;
              },
            );
        shell.command('b', (l) => l == 'B').then((v) => later = v);
        clock.elapse(second * 6);
        expect(first, isA<Quiet>());
        expect(later, [r'$ b', 'B']);
      });
    });
  });
}
