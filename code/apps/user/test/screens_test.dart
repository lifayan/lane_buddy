import 'dart:async';
import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:lanebuddy/app/swim_controller.dart';
import 'package:lanebuddy/board/board_client.dart';
import 'package:lanebuddy/board/firmware.dart';
import 'package:lanebuddy/board/protocol.dart';
import 'package:lanebuddy/board/scanner.dart';
import 'package:lanebuddy/store/models.dart';
import 'package:lanebuddy/store/swim_store.dart';
import 'package:lanebuddy/ui/app.dart';
import 'package:material_ui/material_ui.dart';

import 'fake_board.dart';
import 'fake_updater.dart';

const _a = 'XIAO-F89D';
const _b = 'XIAO-7D74';

class FakeScanner implements BoardScanner {
  final found = StreamController<List<FoundBoard>>.broadcast();

  /// Looks begun, and looks stopped.
  var scans = 0;
  var stops = 0;

  /// Completes a look's stop: cancelling waits for it, unless null.
  Completer<void>? stop;

  @override
  Stream<List<FoundBoard>> scan() {
    scans++;
    StreamSubscription<List<FoundBoard>>? sub;
    late final StreamController<List<FoundBoard>> out;
    out = StreamController<List<FoundBoard>>(
      onListen: () => sub = found.stream.listen(out.add, onError: out.addError),
      onCancel: () async {
        // not awaited: a broadcast cancel completes outside the test's fake time
        sub?.cancel();
        await stop?.future;
        stops++;
      },
    );
    return out.stream;
  }
}

RecItem _rec(int n, {required num seconds, required bool downloaded}) =>
    RecItem(
      number: n,
      state: 'stored',
      samples: 1000,
      rateHz: 104,
      seconds: seconds,
      downloaded: downloaded,
      blocks: 10,
    );

/// Every text on the screen, tooltips among them.
List<String> _texts(WidgetTester tester) => [
  for (final t in tester.widgetList<Text>(find.byType(Text)))
    t.data ?? t.textSpan!.toPlainText(),
  for (final t in tester.widgetList<Tooltip>(find.byType(Tooltip)))
    t.message ?? '',
];

final _developerWords = RegExp(
  r'\b(rec|NUS|SMP|force|DFU|MCUboot|mcumgr|image|slot)\b|firm cycles',
  caseSensitive: false,
);

void main() {
  late Directory dir;
  late SwimStore store;
  late FakeBoards boards;
  late FakeBoard a;
  late FakeBoard b;
  late SwimController controller;
  late FakeScanner scanner;
  late FakeUpdater updater;

  setUp(() async {
    dir = Directory.systemTemp.createTempSync('screens');
    store = await SwimStore.open(dir);
    store.addBoard(const PairedBoard(name: _a, remoteId: '1'));
    store.addBoard(const PairedBoard(name: _b, remoteId: '2'));
    a = FakeBoard();
    b = FakeBoard();
    boards = FakeBoards()..found.addAll({_a: a, _b: b});
    controller = SwimController(store, boards, now: () => fakeAt);
    scanner = FakeScanner();
    updater = FakeUpdater();
  });
  tearDown(() => dir.deleteSync(recursive: true));

  Future<void> open(WidgetTester tester) async {
    await tester.pumpWidget(
      LaneBuddyApp(
        controller: controller,
        scanner: scanner,
        firmware: fakeFirmware(updater),
      ),
    );
    await tester.pumpAndSettle();
  }

  /// Lets a snack bar go away, so that no timer is left.
  Future<void> waitOut(WidgetTester tester) async {
    await tester.pump(const Duration(seconds: 10));
    await tester.pumpAndSettle();
  }

  /// The pairing screen's progress bar never settles.
  Future<void> settleLooking(WidgetTester tester) async {
    for (var i = 0; i < 10; i++) {
      await tester.pump(const Duration(milliseconds: 100));
    }
  }

  testWidgets('home shows Start swim and the boards by name', (tester) async {
    await open(tester);
    expect(find.text('LaneBuddy'), findsOneWidget);
    expect(find.text('Start swim'), findsOneWidget);
    expect(find.text(_a), findsOneWidget);
    expect(find.text(_b), findsOneWidget);
    expect(find.byTooltip('Settings'), findsOneWidget);
    // the app syncs the paired boards when it opens
    expect(a.log, contains('clock'));
    expect(b.log, contains('clock'));
  });

  testWidgets('a board with a label is shown by its label', (tester) async {
    store.addBoard(const PairedBoard(name: _b, remoteId: '2', label: 'Blue'));
    await open(tester);
    expect(find.text('Blue'), findsOneWidget);
    expect(find.text(_b), findsNothing);
  });

  testWidgets('home shows the latest swim and the history', (tester) async {
    a.add(1);
    a.add(2, off: const Duration(days: -3, hours: -6));
    await open(tester);
    expect(find.textContaining('Latest swim'), findsOneWidget);
    expect(find.text('History'), findsOneWidget);
    expect(find.textContaining('29 Dec'), findsOneWidget);
    expect(find.text('50 m'), findsNWidgets(2));
    await tester.tap(find.textContaining('Latest swim'));
    await tester.pumpAndSettle();
    expect(find.byKey(const Key('report')), findsOneWidget);
  });

  testWidgets('swimming shows only Swimming and Stop swim', (tester) async {
    await open(tester);
    await tester.tap(find.text('Start swim'));
    await tester.pumpAndSettle();
    expect(_texts(tester)..sort(), ['Stop swim', 'Swimming']);
    expect(controller.swimming, isTrue);
  });

  testWidgets('a swim in progress opens on Swimming', (tester) async {
    await controller.startSwim();
    await open(tester);
    expect(_texts(tester)..sort(), ['Stop swim', 'Swimming']);
  });

  testWidgets('Stop returns home at once; Start waits for the boards', (
    tester,
  ) async {
    final answer = Completer<void>();
    a.stopAnswer = answer.future;
    await open(tester);
    await tester.tap(find.text('Start swim'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Stop swim'));
    await tester.pumpAndSettle();
    expect(find.text('Start swim'), findsOneWidget);
    final start = find.ancestor(
      of: find.text('Start swim'),
      matching: find.byType(FilledButton),
    );
    expect(tester.widget<FilledButton>(start).onPressed, isNull);
    answer.complete();
    await tester.pumpAndSettle();
    expect(tester.widget<FilledButton>(start).onPressed, isNotNull);
    expect(controller.swimming, isFalse);
  });

  testWidgets('a board that comes into range is synced once', (tester) async {
    boards.found.remove(_b);
    await open(tester);
    expect(controller.boardStates[_b], BoardState.away);
    boards.found[_b] = b;
    await tester.tap(find.text('Start swim'));
    await tester.pumpAndSettle();
    // one sync lists the reports twice: to import, then to make room
    expect(b.log.where((l) => l == 'list'), hasLength(2));
    await controller.sync(_a);
    await tester.pumpAndSettle();
    expect(b.log.where((l) => l == 'list'), hasLength(2));
  });

  testWidgets('a board not found shows the not-found message once', (
    tester,
  ) async {
    await open(tester);
    boards.found.remove(_b);
    await tester.tap(find.text('Start swim'));
    await tester.pumpAndSettle();
    const message = '$_b not found: swimming with $_a';
    expect(find.text(message), findsOneWidget);
    await waitOut(tester);
    expect(find.text(message), findsNothing);
    expect(find.text('Swimming'), findsOneWidget);
    await tester.pump(const Duration(seconds: 30));
    expect(find.text(message), findsNothing);
  });

  testWidgets('a full board opens the sheet with its recordings', (
    tester,
  ) async {
    b.startResult = StartResult.full;
    b.recs.addAll([
      _rec(2, seconds: 1830, downloaded: true),
      _rec(1, seconds: 95, downloaded: false),
    ]);
    await open(tester);
    await tester.tap(find.text('Start swim'));
    await tester.pumpAndSettle();
    expect(
      find.text('$_b is full. Delete some old recordings to swim with it.'),
      findsOneWidget,
    );
    expect(find.text('30:30'), findsOneWidget);
    expect(find.text('1:35'), findsOneWidget);
    expect(find.text('Saved to computer'), findsOneWidget);
    expect(find.text('Delete'), findsNWidgets(2));
    expect(find.text('Start without $_b'), findsOneWidget);

    await tester.tap(find.text('Delete').first);
    await tester.pumpAndSettle();
    expect(b.log, contains('erase 2'));
    expect(find.text('30:30'), findsNothing);

    // after a delete the swimmer can swim with it
    b.startResult = StartResult.started;
    await tester.tap(find.text('Swim with $_b'));
    await tester.pumpAndSettle();
    expect(store.activeSwim!.boards, [_a, _b]);
    expect(find.text('Swimming'), findsOneWidget);
  });

  testWidgets('Start without a full board swims with the others', (
    tester,
  ) async {
    b.startResult = StartResult.full;
    await open(tester);
    await tester.tap(find.text('Start swim'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Start without $_b'));
    await tester.pumpAndSettle();
    expect(store.activeSwim!.boards, [_a]);
    expect(_texts(tester)..sort(), ['Stop swim', 'Swimming']);
  });

  testWidgets('a full board with old firmware says so and never crashes', (
    tester,
  ) async {
    b.startResult = StartResult.full;
    b.recordingsError = BoardError('no recording list');
    await open(tester);
    await tester.tap(find.text('Start swim'));
    await tester.pumpAndSettle();
    expect(find.textContaining('Update its firmware'), findsOneWidget);
    expect(find.text('Start without $_b'), findsOneWidget);
  });

  testWidgets('settings shows boards, pool length, rest time and firmware', (
    tester,
  ) async {
    await open(tester);
    await tester.tap(find.byTooltip('Settings'));
    await tester.pumpAndSettle();
    expect(find.text('Boards'), findsOneWidget);
    // under Boards and under Firmware
    expect(find.text(_a), findsNWidgets(2));
    expect(find.text('Pair a board'), findsOneWidget);
    expect(find.text('Pool length'), findsOneWidget);
    expect(find.text('Not set'), findsOneWidget);
    expect(find.text('Rest time'), findsOneWidget);
    expect(find.text('15 s'), findsOneWidget);
    await tester.scrollUntilVisible(find.text('Firmware'), 100);
    expect(find.byKey(const Key('firmware-section')), findsOneWidget);
    expect(find.text('Firmware 0.0.1'), findsNWidgets(2));
  });

  testWidgets('settings sets the pool length and tells the boards', (
    tester,
  ) async {
    await open(tester);
    await tester.tap(find.byTooltip('Settings'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Pool length'));
    await tester.pumpAndSettle();
    await tester.enterText(find.byType(TextField), '25');
    await tester.tap(find.text('Save'));
    await tester.pumpAndSettle();
    expect(store.settings.pool, 25);
    expect(find.text('25 m'), findsOneWidget);
    expect(a.log, contains('pool 25.0'));
  });

  testWidgets('settings shows what is taken over from a board', (tester) async {
    await open(tester);
    await tester.tap(find.byTooltip('Settings'));
    await tester.pumpAndSettle();
    a.poolSet = 50;
    await controller.sync(_a);
    await tester.pumpAndSettle();
    expect(find.text('50 m'), findsOneWidget);
  });

  testWidgets('settings keeps who set what', (tester) async {
    await open(tester);
    await tester.tap(find.byTooltip('Settings'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Pool length'));
    await tester.pumpAndSettle();
    await tester.enterText(find.byType(TextField), '25');
    await tester.tap(find.text('Save'));
    await tester.pumpAndSettle();
    expect(store.settings.poolByUser, isTrue);
    expect(store.settings.restByUser, isFalse);
    await tester.drag(find.byType(Slider), const Offset(100, 0));
    await tester.pumpAndSettle();
    expect(store.settings.restByUser, isTrue);
    expect(store.settings.poolByUser, isTrue);
  });

  testWidgets('settings forgets a board', (tester) async {
    await open(tester);
    await tester.tap(find.byTooltip('Settings'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Forget').last);
    await tester.pumpAndSettle();
    await tester.tap(find.widgetWithText(TextButton, 'Forget').last);
    await tester.pumpAndSettle();
    expect(store.boards.map((b) => b.name), [_a]);
  });

  testWidgets('Try again looks again once the last look has stopped', (
    tester,
  ) async {
    await open(tester);
    await tester.tap(find.byTooltip('Settings'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Pair a board'));
    await settleLooking(tester);
    expect(scanner.scans, 1);
    scanner.found.addError(Exception('off'));
    await tester.pumpAndSettle();
    expect(find.textContaining('Turn on Bluetooth'), findsOneWidget);
    scanner.stop = Completer<void>();
    await tester.tap(find.text('Try again'));
    await settleLooking(tester);
    expect(scanner.scans, 1, reason: 'the old look is still stopping');
    scanner.stop!.complete();
    await settleLooking(tester);
    expect(scanner.scans, 2);
    expect(scanner.stops, 1);
    await tester.pageBack();
    await tester.pumpAndSettle();
  });

  testWidgets('pairing adds the board and syncs it', (tester) async {
    store.forgetBoard(_b);
    await open(tester);
    await tester.tap(find.byTooltip('Settings'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Pair a board'));
    await settleLooking(tester);
    scanner.found.add(const [
      FoundBoard(name: _a, remoteId: '1'),
      FoundBoard(name: _b, remoteId: '2'),
    ]);
    await settleLooking(tester);
    // a board already paired is not offered again
    expect(find.text(_a), findsNothing);
    b.log.clear();
    await tester.tap(find.text(_b));
    await tester.pumpAndSettle();
    expect(store.boards.map((b) => b.name), [_a, _b]);
    expect(b.log, contains('clock'));
    expect(find.text('Boards'), findsOneWidget);
  });

  const note = 'Worn on the head: lengths and distance are estimates for now.';

  /// Every text with "≈" or the note, on home, the report and the lengths.
  /// Also the pace texts of home and the report.
  Future<
    ({
      List<String> home,
      List<String> report,
      List<String> lengths,
      List<String> pace,
    })
  >
  estimates(WidgetTester tester) async {
    List<String> paces() => [
      for (final t in _texts(tester))
        if (t.contains('/100')) t,
    ];

    List<String> marked() => [
      for (final t in _texts(tester))
        if (t.contains('≈') || t == note) t,
    ];

    await open(tester);
    final home = marked();
    final pace = paces();
    await tester.tap(find.textContaining('Latest swim'));
    await tester.pumpAndSettle();
    final report = marked();
    pace.addAll(paces());
    await tester.scrollUntilVisible(find.text('Show more'), 100);
    await tester.tap(find.text('Show more'));
    await tester.pumpAndSettle();
    return (home: home, report: report, lengths: marked(), pace: pace);
  }

  testWidgets('a head report shows its distances as estimates', (tester) async {
    tester.view.physicalSize = const Size(400, 2400);
    tester.view.devicePixelRatio = 1;
    addTearDown(tester.view.reset);
    a.add(1, position: 'head');
    a.add(2, off: const Duration(days: -3), position: 'head');
    final seen = await estimates(tester);
    // the latest swim's distance and pace, and the history row
    expect(seen.home, ['≈ 50 m', '1 length · ≈ 1:40 /100 m', '≈ 50 m']);
    // the top stroke line, the note, the Distance and pace tiles and the Sets
    // card
    expect(seen.report, [
      'Freestyle (≈ 50 m)',
      note,
      '≈ 50 M',
      '≈ 1\'40"/100m',
      '≈ 50 m · 0:50',
    ]);
    expect(seen.lengths, [note]);
    expect(
      tester.getTopLeft(find.text(note)).dy,
      lessThan(tester.getTopLeft(find.text('Stroke')).dy),
    );
  });

  testWidgets('a wrist report shows no estimate', (tester) async {
    a.add(1);
    a.add(2, off: const Duration(days: -3));
    final seen = await estimates(tester);
    expect([...seen.home, ...seen.report, ...seen.lengths], isEmpty);
    expect(seen.pace, ['1 length · 1:40 /100 m', '1\'40"/100m']);
  });

  testWidgets('a swim with a wrist and a head report shows the wrist one', (
    tester,
  ) async {
    b.add(1, position: 'head');
    a.add(1);
    final seen = await estimates(tester);
    expect(store.swims, hasLength(1));
    expect(store.swims.single.reports, hasLength(2));
    expect([...seen.home, ...seen.report, ...seen.lengths], isEmpty);
  });

  testWidgets('no developer words', (tester) async {
    final seen = <String>[];
    void look() => seen.addAll(_texts(tester));

    a.add(1);
    // the latest swim, worn on the head
    a.add(2, off: const Duration(days: 1), position: 'head');
    b.startResult = StartResult.full;
    b.recs.add(_rec(1, seconds: 60, downloaded: true));
    b.firmware = oldFirmware;
    await open(tester);
    look(); // home
    await tester.tap(find.byTooltip('Settings'));
    await tester.pumpAndSettle();
    look(); // settings
    await tester.scrollUntilVisible(
      find.text('Firmware older than 0.0.1'),
      100,
    );
    await tester.ensureVisible(find.widgetWithText(TextButton, 'Update'));
    await tester.pumpAndSettle();
    look(); // firmware
    await tester.tap(find.widgetWithText(TextButton, 'Update'));
    await tester.pumpAndSettle();
    look(); // the warning
    await tester.tap(find.widgetWithText(TextButton, 'Update').last);
    await tester.pumpAndSettle();
    updater.running!.add(0.5);
    await tester.pump();
    await tester.pump();
    look(); // updating
    updater.running!.addError(Exception('lost'));
    await tester.pumpAndSettle();
    expect(find.text('Update did not finish. Try again.'), findsOneWidget);
    look(); // failed
    await tester.scrollUntilVisible(find.text('Pair a board'), -100);
    await tester.tap(find.text('Pair a board'));
    await settleLooking(tester);
    look(); // pairing
    scanner.found.addError(Exception('off'));
    await tester.pumpAndSettle();
    look();
    await tester.pageBack();
    await tester.pumpAndSettle();
    await tester.pageBack();
    await tester.pumpAndSettle();
    await tester.tap(find.textContaining('Latest swim'));
    await tester.pumpAndSettle();
    look(); // report
    await tester.scrollUntilVisible(find.text('Show more'), 100);
    await tester.tap(find.text('Show more'));
    await tester.pumpAndSettle();
    look(); // lengths
    await tester.pageBack();
    await tester.pumpAndSettle();
    await tester.pageBack();
    await tester.pumpAndSettle();
    await tester.tap(find.text('Start swim'));
    await tester.pumpAndSettle();
    look(); // full board sheet
    await tester.tap(find.text('Start without $_b'));
    await tester.pumpAndSettle();
    look(); // swimming

    // on the report and on the lengths
    expect(seen.where((t) => t == note), hasLength(2));
    for (final text in seen) {
      expect(_developerWords.hasMatch(text), isFalse, reason: text);
    }
  });
}
