// The sets of a report: the lengths swum without a rest.
import '../board/protocol.dart';
import 'summary.dart';

class SetRow {
  const SetRow({
    required this.number,
    required this.strokes,
    required this.metres,
    required this.seconds,
    required this.rest,
  });

  /// The board's set number.
  final int number;

  /// The strokes' names, the one swum furthest first.
  final List<String> strokes;

  /// Null without a pool length.
  final num? metres;

  /// The lengths' times added up.
  final num seconds;

  /// The rest after it; null after the last set.
  final Rest? rest;
}

/// The sets of [lengths], in order. [pool]: the report's pool length, null when not set.
List<SetRow> swimSets(List<SwimLen> lengths, double? pool) {
  final rests = {for (final r in reportRests(lengths)) r.afterLength: r};
  final sets = <List<SwimLen>>[];
  for (final l in lengths) {
    if (sets.isEmpty || sets.last.last.set != l.set) sets.add([]);
    sets.last.add(l);
  }
  // the board's values have one decimal: added as tenths
  int tenths(num x) => (x * 10).round();
  return [
    for (final set in sets)
      SetRow(
        number: set.first.set,
        strokes: [for (final s in strokeList(set)) s.name],
        metres: pool == null
            ? null
            : set.fold(0, (sum, l) => sum + tenths(l.metres ?? 0)) / 10,
        seconds: set.fold(0, (sum, l) => sum + tenths(l.secs)) / 10,
        rest: rests[set.last.n],
      ),
  ];
}
