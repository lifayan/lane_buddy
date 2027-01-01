// A report's lines with another pool length, so that a correction shows before the board is
// reached: the distances as the board works them out, in single precision (length_metres,
// swim_report_metres and put_metres in code/firmware/reporting/src/swim_report.c).
import 'dart:typed_data';

import '../board/protocol.dart';

final _single = Float32List(1);

double _f(double x) {
  _single[0] = x;
  return _single[0];
}

/// rintf and lrintf: halves to even.
int _rint(double x) {
  final below = x.floor();
  final over = x - below;
  return over > 0.5 || (over == 0.5 && below.isOdd) ? below + 1 : below;
}

/// Metres as the board writes them: whole when whole, else one decimal.
String _metres(double m) {
  final t = _rint(_f(m * 10));
  return t % 10 == 0 ? '${t ~/ 10}' : '${t ~/ 10}.${t % 10}';
}

final _lenMetres = RegExp(r', \d+(?:\.\d)? m$');
final _endMetres = RegExp(r'(full, )(?:\d+(?:\.\d)? m, )?(dropped )');
final _headerDistance = RegExp(r', (?:pool unset|\d+(?:\.\d)? m)$');

/// [lines] (the `report show` reply) corrected to [pool] metres, null or not above 0 for unset.
/// The pool is taken with one decimal, as the board is told it.
List<String> repoolLines(List<String> lines, double? pool) {
  final set = pool != null && pool > 0;
  final m = set ? _f(double.parse(pool.toStringAsFixed(1))) : 0.0;
  final text = set ? '${_metres(m)} m' : 'unset';

  final full = lines
      .map(parseSwimLine)
      .whereType<SwimLen>()
      .where((l) => l.full);
  final nFull = full.length;
  // the line's strokes are twice the board's cycles
  final fullCycles = full.fold(0, (sum, l) => sum + l.strokes ~/ 2);

  var total = 0.0;
  final out = [
    for (final line in lines)
      switch (parseSwimLine(line)) {
        SwimPool() => 'swim pool $text',
        final SwimLen len => () {
          final bare = line.replaceFirst(_lenMetres, '');
          if (!set || !(len.full || fullCycles > 0)) return bare;
          final metres = len.full
              ? m
              : _rint(_f(_f(_f((len.strokes ~/ 2) * m) * nFull) / fullCycles))
                    .toDouble();
          total = _f(total + metres);
          return '$bare, ${_metres(metres)} m';
        }(),
        SwimEnd() => line.replaceFirstMapped(
          _endMetres,
          (x) => '${x[1]}${set ? '${_metres(total)} m, ' : ''}${x[2]}',
        ),
        _ => line,
      },
  ];
  // the header of `report show` comes first but carries the total, as `report list` does
  final distance = set ? '${_metres(total)} m' : 'pool unset';
  return [
    for (final line in out)
      parseReportListLine(line) is ReportEntry
          ? line.replaceFirst(_headerDistance, ', $distance')
          : line,
  ];
}
