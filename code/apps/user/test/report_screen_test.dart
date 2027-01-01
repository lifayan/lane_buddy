// The report and lengths screens, and the shared CSV they share a report as.
import 'dart:io';
import 'dart:math';

import 'package:flutter_test/flutter_test.dart';
import 'package:lanebuddy/app/swim_controller.dart';
import 'package:lanebuddy/board/board_client.dart';
import 'package:lanebuddy/board/protocol.dart';
import 'package:lanebuddy/report/csv.dart';
import 'package:lanebuddy/report/summary.dart';
import 'package:lanebuddy/store/models.dart';
import 'package:lanebuddy/store/swim_store.dart';
import 'package:lanebuddy/ui/format.dart';
import 'package:lanebuddy/ui/report_screen.dart';
import 'package:lanebuddy/ui/theme.dart';
import 'package:material_ui/material_ui.dart';

import 'cases.dart';
import 'fake_board.dart';

const _a = 'XIAO-F89D';
const _b = 'XIAO-7D74';

/// The cases name a zone; Dart has no zone database. Shanghai has no summer time.
const _offsets = {'Asia/Shanghai': Duration(hours: 8), 'UTC': Duration.zero};

final _cases = (protocolCases['reportCsv'] as List)
    .cast<Map<String, dynamic>>();

List<String> _lines(Map<String, dynamic> c) =>
    (c['lines'] as List).cast<String>();

bool _isTempReply(String line) =>
    line.startsWith('report temp ') && line.contains(RegExp(r' s, imu ')) ||
    line.startsWith('report temps ');

/// A report of [sets] sets of two 50 m lengths, each 40 s, 80 s apart.
List<String> _reportLines(
  int number, {
  int sets = 5,
  String position = 'wrist',
  List<String> strokes = const ['freestyle', 'backstroke', '?'],
}) {
  final lengths = [
    for (var i = 0; i < sets * 2; i++)
      'swim len ${i + 1}: set ${i ~/ 2 + 1}, '
          '${(i ~/ 2) * 160 + (i % 2) * 40}.0 s, 40.0 s, 20 strokes, full, '
          'stops 0, stroke ${strokes[(i ~/ 2) % strokes.length]}, 50 m',
  ];
  final n = lengths.length;
  return [
    'report $number: 2027-01-01T04:00:00Z, complete, $n lengths, ${n * 50} m',
    'report temp none',
    'swim position $position',
    'swim pool 50 m',
    ...lengths,
    'swim end $n lengths, $n full, ${n * 50} m, dropped 0',
  ];
}

void main() {
  group('the CSV of the shared cases', () {
    for (final c in _cases) {
      test('${c['name']}', () {
        final all = _lines(c);
        final lines = all.where((l) => !_isTempReply(l)).toList();
        final entry = lines
            .map(parseReportListLine)
            .whereType<ReportEntry>()
            .firstOrNull;
        final saved = entry == null
            ? null
            : BoardReport.parse(entry.number, lines)!;
        final report = collectReport(lines)!;
        final offset = _offsets[c['zone']]!;
        expect(
          reportCsv(
            report,
            saved: saved,
            readings: collectReportTemps(all.where(_isTempReply).toList()),
            utcOffset: offset,
          ),
          c['csv'],
        );
        final label = c['label'] as String;
        expect(
          reportFileName(
            c['board'] as String,
            label.isEmpty ? null : label,
            saved: saved,
            now: DateTime.fromMillisecondsSinceEpoch(c['now'] as int),
            utcOffset: offset,
          ),
          c['file'],
        );
      });
    }
  });

  test('the date of a swim', () {
    final now = DateTime(2027, 1, 2);
    expect(swimDateText(DateTime(2027, 1, 1, 18), now), 'Fri, 1 Jan');
    expect(swimDateText(DateTime(2026, 12, 29), now), 'Tue, 29 Dec 2026');
    expect(swimDateText(null, now), 'No date');
  });

  test('the tile colours pass WCAG AA on both themes', () {
    double luminance(Color c) {
      double f(double v) =>
          v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4).toDouble();
      return 0.2126 * f(c.r) + 0.7152 * f(c.g) + 0.0722 * f(c.b);
    }

    double contrast(Color a, Color b) {
      final x = luminance(a) + 0.05;
      final y = luminance(b) + 0.05;
      return x > y ? x / y : y / x;
    }

    for (final theme in [lightTheme, darkTheme]) {
      for (final key in [
        'swim', 'elapsed', 'distance', 'pace', 'lengths', 'pool', 'sets', //
      ]) {
        final color = tileColor(theme, key);
        final c = theme.colorScheme;
        for (final back in [c.surface, c.surfaceContainerLow]) {
          expect(
            contrast(color, back),
            greaterThanOrEqualTo(4.5),
            reason: '$key on ${theme.brightness}',
          );
        }
      }
    }
    expect(tileColor(lightTheme, 'swim'), const Color(0xFF8A6500));
    expect(tileColor(darkTheme, 'pool'), const Color(0xFFB69CFF));
    expect(tileColor(lightTheme, 'sets'), lightTheme.colorScheme.onSurface);
  });

  group('screens', () {
    late Directory dir;
    late SwimStore store;
    late SwimController controller;
    late List<(String, String)> shared;

    setUp(() async {
      dir = Directory.systemTemp.createTempSync('report');
      store = await SwimStore.open(dir);
      store.addBoard(const PairedBoard(name: _a, remoteId: '1'));
      store.addBoard(const PairedBoard(name: _b, remoteId: '2', label: 'Head'));
      controller = SwimController(store, FakeBoards(), now: () => fakeAt);
      shared = [];
    });
    tearDown(() => dir.deleteSync(recursive: true));

    void file(String board, List<String> lines, {List<String>? temps}) {
      final number = int.parse(lines.first.split(RegExp('[ :]'))[1]);
      store.file(
        board,
        BoardReport.parse(number, lines)!,
        temps ?? const ['report temps end 0'],
      );
    }

    /* The report of the latest swim, pushed over a first page. */
    Future<void> open(WidgetTester tester, {String? id}) async {
      tester.view.physicalSize = const Size(400, 2400);
      tester.view.devicePixelRatio = 1;
      addTearDown(tester.view.reset);
      final swim = id ?? store.swims.first.id;
      await tester.pumpWidget(
        MaterialApp(
          theme: lightTheme,
          home: Builder(
            builder: (context) => TextButton(
              onPressed: () => Navigator.of(context).push(
                MaterialPageRoute(
                  builder: (_) => ReportScreen(
                    swim,
                    controller: controller,
                    share: (name, csv, origin) async => shared.add((name, csv)),
                  ),
                ),
              ),
              child: const Text('open'),
            ),
          ),
        ),
      );
      await tester.tap(find.text('open'));
      await tester.pumpAndSettle();
    }

    List<String> tiles(WidgetTester tester) => [
      for (final w in tester.allWidgets)
        if (w.key case ValueKey<String>(:final value)
            when value.startsWith('tile-'))
          value.substring(5),
    ];

    Finder inTile(String key, String text) => find.descendant(
      of: find.byKey(ValueKey('tile-$key')),
      matching: find.textContaining(text, findRichText: true),
    );

    testWidgets('report shows the tiles in order', (tester) async {
      file(_a, _reportLines(1));
      await open(tester);
      expect(tiles(tester), [
        'swim', 'elapsed', 'distance', 'pace', 'lengths', 'pool', 'sets', //
        'rest', 'strokes',
      ]);
      expect(inTile('distance', '500 M'), findsOneWidget);
      expect(inTile('swim', '0:06:40'), findsOneWidget);
      // two columns
      double left(String key) =>
          tester.getTopLeft(find.byKey(ValueKey('tile-$key'))).dx;
      double top(String key) =>
          tester.getTopLeft(find.byKey(ValueKey('tile-$key'))).dy;
      expect(top('elapsed'), top('swim'));
      expect(left('distance'), left('swim'));
      expect(left('pace'), left('elapsed'));
      expect(find.text('Pool swim · wrist'), findsOneWidget);
      expect(find.text('Freestyle (200 m)'), findsOneWidget);
      expect(find.text('Backstroke (200 m)'), findsOneWidget);
      expect(find.text('Unknown stroke (100 m)'), findsOneWidget);
    });

    testWidgets('the sets card shows the first three sets', (tester) async {
      file(_a, _reportLines(1));
      await open(tester);
      expect(find.text('Sets'), findsNWidgets(2)); // the tile and the card
      expect(find.byKey(const ValueKey('set-3')), findsOneWidget);
      expect(find.byKey(const ValueKey('set-4')), findsNothing);
      // between the sets shown only
      expect(find.text('Rest 1:20'), findsNWidgets(2));
      expect(find.text('Show more'), findsOneWidget);
    });

    testWidgets('a swim with no lengths has no sets card', (tester) async {
      file(_a, _reportLines(1, sets: 0));
      await open(tester);
      expect(find.byType(Card), findsNothing);
      expect(find.text('Show more'), findsNothing);
    });

    testWidgets('board chips switch the report', (tester) async {
      file(_b, _reportLines(4, sets: 2, position: 'head'));
      file(_a, _reportLines(1));
      expect(store.swims, hasLength(1));
      await open(tester);
      // the wrist is the best, though the head board was filed first
      ChoiceChip chip(String name) =>
          tester.widget(find.widgetWithText(ChoiceChip, name));
      expect(chip(_a).selected, isTrue);
      expect(chip('Head').selected, isFalse);
      expect(inTile('lengths', '10'), findsOneWidget);
      await tester.tap(find.text('Head'));
      await tester.pumpAndSettle();
      expect(chip('Head').selected, isTrue);
      expect(inTile('lengths', '4'), findsOneWidget);
      expect(find.text('Pool swim · head'), findsOneWidget);
      // the lengths follow the chosen board
      await tester.tap(find.text('Show more'));
      await tester.pumpAndSettle();
      expect(find.byKey(const ValueKey('length-4')), findsOneWidget);
      expect(find.byKey(const ValueKey('length-5')), findsNothing);
    });

    testWidgets('show more opens the lengths screen', (tester) async {
      file(_a, _reportLines(1, sets: 1));
      await open(tester);
      await tester.tap(find.text('Show more'));
      await tester.pumpAndSettle();
      expect(find.text('Lengths'), findsOneWidget);
      for (final head in ['#', 'Stroke', 'Time', 'Strokes']) {
        expect(find.text(head), findsOneWidget);
      }
      expect(find.text('40.0 s'), findsNWidgets(2));
      expect(find.text('full'), findsNWidgets(2));
      expect(find.text('Set 1'), findsOneWidget);
    });

    testWidgets('every length row shows its stroke', (tester) async {
      file(_a, _reportLines(1));
      await open(tester);
      await tester.tap(find.text('Show more'));
      await tester.pumpAndSettle();
      final strokes = ['Freestyle', 'Backstroke', 'Unknown stroke'];
      for (var n = 1; n <= 10; n++) {
        expect(
          find.descendant(
            of: find.byKey(ValueKey('length-$n')),
            matching: find.text(strokes[(n - 1) ~/ 2 % 3]),
          ),
          findsOneWidget,
          reason: 'length $n',
        );
      }
      expect(find.text('Rest 1:20'), findsNWidgets(4));
    });

    testWidgets('Unknown stroke, never ?', (tester) async {
      file(_a, _reportLines(1, position: '?', strokes: ['?']));
      await open(tester);
      void look() {
        for (final t in tester.widgetList<Text>(find.byType(Text))) {
          final text = t.data ?? t.textSpan!.toPlainText();
          expect(text.contains('?'), isFalse, reason: text);
        }
      }

      look();
      expect(find.text('Pool swim'), findsOneWidget);
      expect(find.text('Unknown stroke (500 m)'), findsOneWidget);
      await tester.tap(find.text('Show more'));
      await tester.pumpAndSettle();
      look();
      expect(find.text('Unknown stroke'), findsNWidgets(10));
    });

    testWidgets('a swim without reports waits for the boards', (tester) async {
      store.startSwim(fakeAt, [_a]);
      await open(tester);
      expect(find.text('Waiting for the boards'), findsOneWidget);
      expect(find.byType(ChoiceChip), findsNothing);
      // a report that arrives is shown at once
      file(_a, [
        for (final l in _reportLines(1))
          l.replaceFirst('2027-01-01T04:00:00Z', '2027-01-01T18:05:00Z'),
      ]);
      await controller.correctPool(store.swims.first.id, 25);
      await tester.pumpAndSettle();
      expect(find.text('Waiting for the boards'), findsNothing);
      expect(inTile('distance', '250 M'), findsOneWidget);
    });

    testWidgets('share writes the CSV of the shared cases', (tester) async {
      // without a time, so the same in every zone
      final c = _cases.firstWhere((c) => '${c['name']}'.startsWith('no clock'));
      store.addBoard(
        PairedBoard(name: _a, remoteId: '1', label: c['label'] as String),
      );
      file(_a, _lines(c));
      await open(tester);
      await tester.tap(find.byTooltip('Share'));
      await tester.pumpAndSettle();
      expect(shared, [(c['file'] as String, c['csv'] as String)]);
    });

    Future<void> menu(WidgetTester tester, String item) async {
      await tester.tap(find.byType(PopupMenuButton<ReportMenu>));
      await tester.pumpAndSettle();
      await tester.tap(find.text(item));
      await tester.pumpAndSettle();
    }

    testWidgets('delete asks, then leaves the screen', (tester) async {
      file(_a, _reportLines(1));
      await open(tester);
      await menu(tester, 'Delete swim');
      expect(
        find.text('Delete this swim from the phone and its boards?'),
        findsOneWidget,
      );
      await tester.tap(find.text('Cancel'));
      await tester.pumpAndSettle();
      expect(store.swims, hasLength(1));

      await menu(tester, 'Delete swim');
      await tester.tap(find.text('Delete'));
      await tester.pumpAndSettle();
      expect(store.swims, isEmpty);
      expect(store.pendingDeletes(_a), hasLength(1));
      expect(find.byType(ReportScreen), findsNothing);
      expect(find.text('open'), findsOneWidget);
    });

    testWidgets('the pool length is corrected and unset', (tester) async {
      file(_a, _reportLines(1));
      await open(tester);
      await menu(tester, 'Correct pool length');
      await tester.enterText(find.byType(TextField), '4');
      await tester.tap(find.text('Save'));
      await tester.pumpAndSettle();
      expect(find.text('A length from 5 to 100 metres'), findsOneWidget);
      await tester.enterText(find.byType(TextField), '33.3');
      await tester.tap(find.text('Save'));
      await tester.pumpAndSettle();
      expect(store.swims.single.pool, 33.3);
      expect(inTile('pool', '33.3 M'), findsOneWidget);

      await menu(tester, 'Correct pool length');
      await tester.tap(find.text('Not set'));
      await tester.pumpAndSettle();
      expect(store.swims.single.poolCorrected, isTrue);
      expect(store.swims.single.pool, isNull);
      expect(inTile('distance', '—'), findsOneWidget);
      expect(find.text('Freestyle'), findsWidgets);
    });
  });
}
