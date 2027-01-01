// The sets of a report, as the report screen's Sets card shows them.
import 'package:flutter_test/flutter_test.dart';
import 'package:lanebuddy/board/protocol.dart';
import 'package:lanebuddy/report/sets.dart';

SwimLen _len(
  int n,
  int set,
  num start,
  num secs, {
  String stroke = 'freestyle',
  num? metres = 50,
}) => SwimLen(
  n: n,
  set: set,
  start: start,
  secs: secs,
  strokes: 20,
  full: true,
  stops: 0,
  stroke: stroke,
  breaths: null,
  metres: metres,
);

void main() {
  test('sets group lengths and carry the rest', () {
    final sets = swimSets([
      _len(1, 1, 0, 40.1, stroke: 'backstroke'),
      _len(2, 1, 40.1, 40.2),
      _len(3, 1, 80.3, 40.3),
      _len(4, 2, 200.6, 50, stroke: '?'),
      _len(5, 3, 260.6, 45),
    ], 50);

    expect(sets.map((s) => s.number), [1, 2, 3]);
    // the largest distance first
    expect(sets[0].strokes, ['Freestyle', 'Backstroke']);
    expect(sets[1].strokes, ['Unknown stroke']);
    expect(sets.map((s) => s.metres), [150, 50, 50]);
    expect(sets[0].seconds, 120.6);
    expect(sets[0].rest!.text, '1:20');
    expect(sets[1].rest!.text, '0:10');
    expect(sets[2].rest, isNull);
  });

  test('without a pool length a set has no distance', () {
    final sets = swimSets([_len(1, 1, 0, 40, metres: null)], null);
    expect(sets.single.metres, isNull);
  });

  test('no lengths, no sets', () {
    expect(swimSets(const [], 50), isEmpty);
  });
}
