import 'package:flutter_test/flutter_test.dart';
import 'package:lanebuddy/board/protocol.dart';
import 'package:lanebuddy/report/repool.dart';

import 'cases.dart';

// Printed by the board's own formatter (firmware/reporting/src/swim_report.c), built on the
// host, for the same three lengths with each pool.
const _board50 = [
  'swim position wrist',
  'swim pool 50 m',
  'swim len 1: set 1, 0.0 s, 50.0 s, 72 strokes, part, stops 0, stroke ?, 53 m',
  'swim len 2: set 1, 53.0 s, 46.9 s, 68 strokes, full, stops 0, stroke freestyle, 50 m',
  'swim len 3: set 2, 120.0 s, 30.0 s, 22 strokes, part, stops 1, stroke backstroke, breaths 4, 16 m',
  'swim end 3 lengths, 1 full, 119 m, dropped 0',
];
const _board33 = [
  'swim position wrist',
  'swim pool 33.3 m',
  'swim len 1: set 1, 0.0 s, 50.0 s, 72 strokes, part, stops 0, stroke ?, 35 m',
  'swim len 2: set 1, 53.0 s, 46.9 s, 68 strokes, full, stops 0, stroke freestyle, 33.3 m',
  'swim len 3: set 2, 120.0 s, 30.0 s, 22 strokes, part, stops 1, stroke backstroke, breaths 4, 11 m',
  'swim end 3 lengths, 1 full, 79.3 m, dropped 0',
];

String _len(int n, int strokes, String kind) =>
    'swim len $n: set 1, 0.0 s, 30.0 s, $strokes strokes, $kind, stops 0, stroke ?';

void main() {
  test('another pool gives the board\'s own lines', () {
    expect(repoolLines(_board50, 33.3), _board33);
    expect(repoolLines(_board33, 50), _board50);
    expect(repoolLines(_board50, 50), _board50);
  });

  test('unset drops the metres, and a pool brings them back', () {
    final unset = repoolLines(_board50, null);
    expect(unset[1], 'swim pool unset');
    expect(
      unset[4],
      'swim len 3: set 2, 120.0 s, 30.0 s, 22 strokes, part, stops 1, stroke backstroke, breaths 4',
    );
    expect(unset.last, 'swim end 3 lengths, 1 full, dropped 0');
    expect(repoolLines(unset, 50), _board50);
  });

  // The shared cases with part lengths have hand-written distances, which the board would not
  // print; those with full lengths only (or no lengths) are as it prints them.
  test('the shared reports keep their lines with their own pool', () {
    var seen = 0;
    for (final c
        in (protocolCases['reportSummary'] as List)
            .cast<Map<String, dynamic>>()) {
      final lines = (c['lines'] as List).cast<String>();
      if (lines.any((l) => l.contains(', part,'))) continue;
      final pool = lines
          .map(parseSwimLine)
          .whereType<SwimPool>()
          .single
          .metres
          ?.toDouble();
      expect(repoolLines(lines, pool), lines, reason: c['name'] as String);
      seen++;
    }
    expect(seen, greaterThanOrEqualTo(6));
  });

  test('a half metre of a part length rounds to even', () {
    List<String> part(int strokes) => repoolLines([
      'swim pool unset',
      _len(1, 4, 'full'),
      _len(2, strokes, 'part'),
      'swim end 2 lengths, 1 full, dropped 0',
    ], 25);
    // 2 of 4 strokes of 25 m is 12.5, 6 of 4 is 37.5
    expect(part(2)[2], endsWith(', 12 m'));
    expect(part(6)[2], endsWith(', 38 m'));
    expect(part(6).last, 'swim end 2 lengths, 1 full, 63 m, dropped 0');
  });

  test('without a full length no length has metres', () {
    expect(
      repoolLines([
        'swim pool unset',
        _len(1, 4, 'part'),
        'swim end 1 lengths, 0 full, dropped 2, truncated',
      ], 25),
      [
        'swim pool 25 m',
        _len(1, 4, 'part'),
        'swim end 1 lengths, 0 full, 0 m, dropped 2, truncated',
      ],
    );
  });

  test('the header line of report show gets the new distance', () {
    const head = 'report 3: time unknown, complete, 3 lengths';
    final at50 = repoolLines(['$head, 119 m', ..._board50], 50);
    expect(at50, ['$head, 119 m', ..._board50]);
    expect(repoolLines(at50, 33.3), ['$head, 79.3 m', ..._board33]);
    final unset = repoolLines(at50, null);
    expect(unset.first, '$head, pool unset');
    expect(repoolLines(unset, 50), at50);
  });
}
