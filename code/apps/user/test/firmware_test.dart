import 'dart:async';
import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:lanebuddy/app/swim_controller.dart';
import 'package:lanebuddy/board/board_client.dart';
import 'package:lanebuddy/board/firmware.dart';
import 'package:lanebuddy/board/protocol.dart';
import 'package:lanebuddy/board/shell.dart';
import 'package:lanebuddy/store/models.dart';
import 'package:lanebuddy/store/swim_store.dart';
import 'package:lanebuddy/ui/firmware_section.dart';
import 'package:material_ui/material_ui.dart';
import 'package:mcumgr_flutter/mcumgr_flutter.dart' show ProgressUpdate;

import 'fake_board.dart';
import 'fake_updater.dart';

const _a = 'XIAO-F89D';
const _b = 'XIAO-7D74';

FirmwareVersion _v(int major, int minor, int patch) =>
    FirmwareVersion(major: major, minor: minor, patch: patch);

/// MAJOR.MINOR.PATCH of the firmware's Zephyr VERSION file.
String _firmwareVersion() {
  final text = File('../../firmware/recording/bringup/VERSION')
      .readAsStringSync();
  String field(String name) =>
      RegExp('^$name = (\\d+)\$', multiLine: true).firstMatch(text)![1]!;
  return '${field('VERSION_MAJOR')}.${field('VERSION_MINOR')}.'
      '${field('PATCHLEVEL')}';
}

void main() {
  group('needsUpdate', () {
    test('older board is offered an update', () {
      expect(needsUpdate(_v(0, 0, 1), _v(0, 0, 2)), isTrue);
      expect(needsUpdate(_v(0, 9, 9), _v(1, 0, 0)), isTrue);
      expect(needsUpdate(_v(1, 1, 9), _v(1, 2, 0)), isTrue);
    });

    test('same version is not', () {
      expect(needsUpdate(_v(0, 0, 1), _v(0, 0, 1)), isFalse);
    });

    test('newer board is not offered an update', () {
      expect(needsUpdate(_v(0, 0, 2), _v(0, 0, 1)), isFalse);
      expect(needsUpdate(_v(1, 0, 0), _v(0, 9, 9)), isFalse);
    });

    test('old firmware (0.0.0) is offered an update', () {
      expect(needsUpdate(_v(0, 0, 0), _v(0, 0, 1)), isTrue);
    });
  });

  group('the bundled firmware', () {
    test('version.txt is the firmware VERSION', () {
      final bundled = File('assets/firmware/version.txt').readAsStringSync();
      expect(bundled.trim(), _firmwareVersion());
      expect(parseFirmwareVersion(bundled), isNotNull);
    });

    test('the image header carries the same version', () {
      final image = File('assets/firmware/lanebuddy.bin').readAsBytesSync();
      final header = imageVersion(image);
      expect(header, isNotNull);
      expect(versionText(header!), _firmwareVersion());
    });
  });

  group('controller', () {
    late Directory dir;
    late SwimStore store;
    late FakeBoards boards;
    late FakeBoard a;
    late SwimController controller;
    var waits = 0;
    FutureOr<void> Function()? onWait;
    final newer = _v(0, 0, 2);
    var clock = fakeAt;

    setUp(() async {
      dir = Directory.systemTemp.createTempSync('firmware');
      store = await SwimStore.open(dir);
      store.addBoard(const PairedBoard(name: _a, remoteId: 'AA:01'));
      store.addBoard(const PairedBoard(name: _b, remoteId: 'AA:02'));
      a = FakeBoard();
      boards = FakeBoards()..found.addAll({_a: a, _b: FakeBoard()});
      waits = 0;
      onWait = null;
      clock = fakeAt;
      controller = SwimController(
        store,
        boards,
        now: () => clock,
        wait: (d) async {
          clock = clock.add(d);
          waits++;
          await onWait?.call();
        },
      );
    });
    tearDown(() => dir.deleteSync(recursive: true));

    test('reads a board\'s version, null when it is not found', () async {
      expect(await controller.firmwareVersion(_a), isNotNull);
      boards.found.remove(_a);
      expect(await controller.firmwareVersion(_a), isNull);
    });

    test('the shell link is dropped and the board left alone during the '
        'update', () async {
      String? sentTo;
      await controller.updateFirmware(
        _a,
        want: newer,
        upload: (remoteId) async {
          sentTo = remoteId;
          expect(boards.disconnected, [_a]);
          expect(controller.updating, {_a});
          a.log.clear();
          await controller.sync(_a);
          expect(a.log, isEmpty);
          a.firmware = newer;
        },
      );
      expect(sentTo, 'AA:01');
      expect(controller.updating, isEmpty);
    });

    test('gives the version the board comes back with', () async {
      final v = await controller.updateFirmware(
        _a,
        want: newer,
        upload: (_) async => a.firmware = newer,
      );
      expect(versionText(v!), '0.0.2');
    });

    test('waits for the board to come back after its reset', () async {
      onWait = () {
        if (waits == 3) boards.found[_a] = a;
      };
      final v = await controller.updateFirmware(
        _a,
        want: newer,
        upload: (_) async {
          boards.found.remove(_a);
          a.firmware = newer;
        },
      );
      expect(versionText(v!), '0.0.2');
      expect(waits, 3);
    });

    test('a board that does not come back with the new version is given up '
        'on', () async {
      final v = await controller.updateFirmware(
        _a,
        want: newer,
        upload: (_) async {},
      );
      // the old firmware, which MCUboot kept
      expect(versionText(v!), '0.0.1');
      // looked for every 3 s for 90 s
      expect(waits, 30);
      expect(
        await controller.updateFirmware(
          _a,
          want: newer,
          upload: (_) async => boards.found.remove(_a),
        ),
        isNull,
      );
    });

    test('the board is held until it is back from its reset', () async {
      final held = <bool>[];
      onWait = () => held.add(controller.updating.contains(_a));
      a.log.clear();
      final v = await controller.updateFirmware(
        _a,
        want: newer,
        upload: (_) async => a.firmware = newer,
      );
      expect(versionText(v!), '0.0.2');
      expect(held, [true]);
      // the controller's own look for the board is let through
      expect(a.log, contains('version'));
      expect(controller.updating, isEmpty);
    });

    test('gives up after about 90 s, however long each look takes', () async {
      // each connect takes as long as a connect timeout
      boards.onConnect = () => clock = clock.add(const Duration(seconds: 10));
      await controller.updateFirmware(_a, want: newer, upload: (_) async {});
      final looked = clock.difference(fakeAt);
      // less the connect for the recording check
      expect(looked - const Duration(seconds: 10), const Duration(seconds: 91));
      expect(waits, 7);
    });

    test('a failed upload leaves the board usable', () async {
      await expectLater(
        controller.updateFirmware(
          _a,
          want: newer,
          upload: (_) async => throw Exception('link lost'),
        ),
        throwsException,
      );
      expect(controller.updating, isEmpty);
      a.log.clear();
      await controller.sync(_a);
      expect(a.log, contains('clock'));
    });

    test('no update while swimming', () async {
      await controller.startSwim();
      await expectLater(
        controller.updateFirmware(_a, want: newer, upload: (_) async {}),
        throwsA(isA<UpdateRefused>()),
      );
      expect(boards.disconnected, isEmpty);
    });

    test('no update while the board is recording', () async {
      a.recs.add(
        const RecItem(
          number: 1,
          state: 'recording',
          samples: 10,
          rateHz: 104,
          seconds: 1,
          downloaded: false,
          blocks: 1,
        ),
      );
      await expectLater(
        controller.updateFirmware(_a, want: newer, upload: (_) async {}),
        throwsA(isA<UpdateRefused>()),
      );
      expect(boards.disconnected, isEmpty);
    });

    test('a board not found is not updated', () async {
      boards.found.remove(_a);
      await expectLater(
        controller.updateFirmware(_a, want: newer, upload: (_) async {}),
        throwsA(isA<LinkLost>()),
      );
      expect(boards.disconnected, isEmpty);
    });

    test('firmware without the recordings list is still updated', () async {
      a.firmware = oldFirmware;
      a.recordingsError = BoardError('rec: command not found');
      final v = await controller.updateFirmware(
        _a,
        want: newer,
        upload: (_) async => a.firmware = newer,
      );
      expect(versionText(v!), '0.0.2');
    });
  });

  group('settings', () {
    late Directory dir;
    late SwimStore store;
    late FakeBoards boards;
    late FakeBoard a;
    late FakeBoard b;
    late SwimController controller;
    late FakeUpdater updater;

    setUp(() async {
      dir = Directory.systemTemp.createTempSync('firmware_section');
      store = await SwimStore.open(dir);
      store.addBoard(const PairedBoard(name: _a, remoteId: 'AA:01'));
      store.addBoard(const PairedBoard(name: _b, remoteId: 'AA:02'));
      a = FakeBoard();
      b = FakeBoard()..firmware = oldFirmware;
      boards = FakeBoards()..found.addAll({_a: a, _b: b});
      var clock = fakeAt;
      controller = SwimController(
        store,
        boards,
        now: () => clock,
        wait: (d) async => clock = clock.add(d),
      );
      updater = FakeUpdater();
    });
    tearDown(() => dir.deleteSync(recursive: true));

    Future<void> open(WidgetTester tester, {String app = '0.0.1'}) async {
      await tester.pumpWidget(
        MaterialApp(
          home: Scaffold(
            body: FirmwareSection(
              controller: controller,
              firmware: fakeFirmware(updater, version: app),
            ),
          ),
        ),
      );
      await tester.pumpAndSettle();
    }

    Finder updateButton() => find.widgetWithText(TextButton, 'Update');

    Future<void> startUpdate(WidgetTester tester) async {
      await tester.tap(updateButton());
      await tester.pumpAndSettle();
      await tester.tap(find.widgetWithText(TextButton, 'Update').last);
      await tester.pumpAndSettle();
    }

    testWidgets('shows each board\'s firmware and offers the older one the '
        'update', (tester) async {
      await open(tester);
      expect(find.text(_a), findsOneWidget);
      expect(find.text('Firmware 0.0.1'), findsOneWidget);
      expect(find.text('Firmware older than 0.0.1'), findsOneWidget);
      expect(updateButton(), findsOneWidget);
    });

    testWidgets('a board newer than the app\'s firmware is not offered it', (
      tester,
    ) async {
      a.firmware = _v(0, 0, 2);
      b.firmware = _v(0, 0, 2);
      await open(tester);
      expect(find.text('Firmware 0.0.2'), findsNWidgets(2));
      expect(updateButton(), findsNothing);
    });

    testWidgets('a board not found says so', (tester) async {
      boards.found.remove(_b);
      await open(tester);
      expect(find.text('Not found'), findsOneWidget);
      expect(updateButton(), findsNothing);
    });

    testWidgets('warns first, and Cancel does nothing', (tester) async {
      await open(tester);
      await tester.tap(updateButton());
      await tester.pumpAndSettle();
      expect(
        find.text('Keep the board close. This takes about a minute.'),
        findsOneWidget,
      );
      await tester.tap(find.text('Cancel'));
      await tester.pumpAndSettle();
      expect(updater.sentTo, isEmpty);
      expect(boards.disconnected, isEmpty);
    });

    testWidgets('updates with progress, then shows the new version', (
      tester,
    ) async {
      await open(tester);
      await startUpdate(tester);
      expect(updater.sentTo, ['AA:02']);
      expect(updater.images.single, fakeImage);
      expect(boards.disconnected, [_b]);
      expect(updateButton(), findsNothing);
      updater.running!.add(0.5);
      await tester.pump();
      await tester.pump();
      final bar = tester.widget<LinearProgressIndicator>(
        find.byType(LinearProgressIndicator),
      );
      expect(bar.value, 0.5);
      b.firmware = _v(0, 0, 1);
      await updater.running!.close();
      await tester.pumpAndSettle();
      expect(find.text('Updated to 0.0.1'), findsOneWidget);
      expect(find.byType(LinearProgressIndicator), findsNothing);
      expect(updateButton(), findsNothing);
    });

    testWidgets('a failed update says so and can be tried again', (
      tester,
    ) async {
      await open(tester);
      await startUpdate(tester);
      updater.running!.addError(Exception('lost'));
      await tester.pumpAndSettle();
      expect(find.text('Update did not finish. Try again.'), findsOneWidget);
      expect(find.byType(LinearProgressIndicator), findsNothing);
      expect(updateButton(), findsOneWidget);
    });

    testWidgets('a board that comes back with its old firmware is a failed '
        'update', (tester) async {
      await open(tester);
      await startUpdate(tester);
      await updater.running!.close();
      await tester.pumpAndSettle();
      expect(find.text('Update did not finish. Try again.'), findsOneWidget);
      expect(updateButton(), findsOneWidget);
    });

    testWidgets('an update that goes quiet is given up on', (tester) async {
      await open(tester);
      await startUpdate(tester);
      updater.running!.add(0.1);
      await tester.pump(const Duration(seconds: 61));
      await tester.pumpAndSettle();
      expect(find.text('Update did not finish. Try again.'), findsOneWidget);
      expect(updater.cancelled, isTrue);
    });

    testWidgets('settings opened again during an update shows it, then the '
        'new version', (tester) async {
      await open(tester);
      await startUpdate(tester);
      await tester.pumpWidget(const SizedBox());
      await tester.pumpWidget(
        MaterialApp(
          home: Scaffold(
            body: FirmwareSection(
              controller: controller,
              firmware: fakeFirmware(updater),
            ),
          ),
        ),
      );
      // not settled: the bar keeps moving
      await tester.pump();
      await tester.pump();
      expect(find.text('Updating'), findsOneWidget);
      expect(updateButton(), findsNothing);
      b.firmware = _v(0, 0, 1);
      await updater.running!.close();
      await tester.pumpAndSettle();
      expect(find.text('Firmware 0.0.1'), findsNWidgets(2));
    });

    testWidgets('a stopped update holds the board until the update has let '
        'go of it', (tester) async {
      updater.letGo = Completer<void>();
      await open(tester);
      await startUpdate(tester);
      updater.running!.add(0.1);
      await tester.pump(const Duration(seconds: 61));
      await tester.pump();
      expect(updater.cancelled, isTrue);
      expect(controller.updating, {_b});
      expect(find.text('Update did not finish. Try again.'), findsNothing);
      updater.letGo!.complete();
      await tester.pumpAndSettle();
      expect(controller.updating, isEmpty);
      expect(find.text('Update did not finish. Try again.'), findsOneWidget);
    });

    testWidgets('an update that never lets go is not waited on for ever', (
      tester,
    ) async {
      updater.letGo = Completer<void>();
      await open(tester);
      await startUpdate(tester);
      updater.running!.addError(Exception('lost'));
      await tester.pump();
      expect(controller.updating, {_b});
      await tester.pump(const Duration(seconds: 11));
      await tester.pumpAndSettle();
      expect(controller.updating, isEmpty);
      expect(find.text('Update did not finish. Try again.'), findsOneWidget);
    });

    testWidgets('no update while swimming', (tester) async {
      store.setActiveSwim(ActiveSwim('s', const [_a]));
      await open(tester);
      expect(find.text('Firmware older than 0.0.1'), findsOneWidget);
      expect(updateButton(), findsNothing);
    });

    testWidgets('no update while the board is recording', (tester) async {
      b.recs.add(
        const RecItem(
          number: 1,
          state: 'recording',
          samples: 10,
          rateHz: 104,
          seconds: 1,
          downloaded: false,
          blocks: 1,
        ),
      );
      await open(tester);
      await startUpdate(tester);
      await tester.pumpAndSettle();
      expect(updater.sentTo, isEmpty);
      expect(
        find.text('The board is recording. Update it after the swim.'),
        findsOneWidget,
      );
    });
  });

  group('McumgrUpdater', () {
    late List<String> log;
    late List<FakeManager> made;
    late McumgrUpdater updater;

    setUp(() {
      log = [];
      made = [];
      updater = McumgrUpdater(
        managerFor: (id) async {
          final m = FakeManager(log, 'm${made.length + 1}');
          made.add(m);
          return m;
        },
      );
    });

    test('a finished update removes its manager, without erasing the board\'s '
        'settings', () async {
      final got = <double>[];
      final done = updater
          .update('AA:01', fakeImage)
          .listen(got.add)
          .asFuture<void>();
      await pumpEventQueue();
      made.single.progress.add(ProgressUpdate(50, 100, DateTime(2027)));
      await pumpEventQueue();
      await made.single.states.close();
      await done;
      await updater.released('AA:01');
      expect(got, [0.5]);
      expect(log, ['m1 update erase=false', 'm1 kill', 'm1 killed']);
    });

    test('a failed update gives the error and removes its manager', () async {
      final done = updater.update('AA:01', fakeImage).drain<void>();
      await pumpEventQueue();
      made.single.states.addError('lost');
      await expectLater(done, throwsA('lost'));
      await updater.released('AA:01');
      expect(log, ['m1 update erase=false', 'm1 kill', 'm1 killed']);
    });

    test(
      'cancelling stops the native update and removes its manager',
      () async {
        final sub = updater.update('AA:01', fakeImage).listen((_) {});
        await pumpEventQueue();
        unawaited(sub.cancel());
        await updater.released('AA:01');
        expect(log, [
          'm1 update erase=false',
          'm1 cancel',
          'm1 kill',
          'm1 killed',
        ]);
      },
    );

    test('a new update begins only once the last manager is gone', () async {
      final sub = updater.update('AA:01', fakeImage).listen((_) {});
      await pumpEventQueue();
      made.single.killing = Completer<void>();
      unawaited(sub.cancel());
      await pumpEventQueue();
      var released = false;
      unawaited(updater.released('AA:01').then((_) => released = true));
      final again = updater.update('AA:01', fakeImage).listen((_) {});
      await pumpEventQueue();
      expect(made, hasLength(1));
      expect(released, isFalse);
      made.single.killing!.complete();
      await pumpEventQueue();
      expect(released, isTrue);
      expect(made, hasLength(2));
      expect(log, [
        'm1 update erase=false',
        'm1 cancel',
        'm1 kill',
        'm1 killed',
        'm2 update erase=false',
      ]);
      await again.cancel();
    });
  });
}
