// The report summary against the shared cases, as code/bt-web/test reads them.
import 'package:flutter_test/flutter_test.dart';
import 'package:lanebuddy/board/board_client.dart';
import 'package:lanebuddy/board/protocol.dart';
import 'package:lanebuddy/report/summary.dart';

import 'cases.dart';

List<Map<String, dynamic>> section(Object? list) =>
    (list! as List).cast<Map<String, dynamic>>();

/// The cases name a zone; Dart has no zone database. Shanghai has no summer time.
const offsets = {'Asia/Shanghai': Duration(hours: 8)};

Map<String, Object?> asJson(ReportSummary s) => {
  'strokes': [
    for (final x in s.strokes) {'name': x.name, 'metres': x.metres},
  ],
  'span': s.span == null ? null : {'from': s.span!.from, 'to': s.span!.to},
  'rests': [
    for (final r in s.rests)
      {'afterLength': r.afterLength, 'seconds': r.seconds, 'text': r.text},
  ],
  'tiles': [
    for (final t in s.tiles)
      {
        'key': t.key,
        'label': t.label,
        'value': t.value,
        'unit': t.unit,
        if (t.sub != null) 'sub': t.sub,
      },
  ],
};

void main() {
  group('reportSummary', () {
    final cases = section(protocolCases['reportSummary']);
    test('has cases', () => expect(cases, isNotEmpty));
    for (final c in cases) {
      test('${c['name']}', () {
        final report = collectReport((c['lines'] as List).cast<String>())!;
        final temps = c['temps'] as String?;
        final startMs = c['startMs'] as int?;
        final got = reportSummary(
          BoardReport(
            number: 1,
            time: null,
            status: 'complete',
            lines: const [],
            position: report.position,
            pool: report.pool,
            lengths: report.lengths,
            end: report.end,
            temps: temps == null ? null : parseReportTempLine(temps),
          ),
          start: startMs == null
              ? null
              : DateTime.fromMillisecondsSinceEpoch(startMs),
          water: (c['water'] as num?)?.toDouble(),
          utcOffset: offsets[c['zone']]!,
        );
        expect(asJson(got), c['want']);
      });
    }
  });

  group('waterTemp', () {
    final cases = section(protocolCases['waterTemp']);
    test('has cases', () => expect(cases, isNotEmpty));
    for (final c in cases) {
      test('${c['name']}', () {
        final readings = [
          for (final r in (c['readings'] as List).cast<List<dynamic>>())
            TempReading(n: 0, t: r[0] as num, imu: r[1] as num?, chip: 31),
        ];
        final lengths = [
          for (final l in (c['lengths'] as List).cast<List<dynamic>>())
            SwimLen(
              n: 1,
              set: 1,
              start: l[0] as num,
              secs: l[1] as num,
              strokes: 0,
              full: true,
              stops: 0,
              stroke: '?',
              breaths: null,
              metres: null,
            ),
        ];
        expect(waterTemp(readings, lengths), c['want']);
      });
    }
    test('no readings to use', () => expect(waterTemp(null, const []), null));
  });

  group('reportTemps reply', () {
    final cases = section((protocolCases['reportTemps'] as Map)['reply']);
    test('has cases', () => expect(cases, isNotEmpty));
    for (final c in cases) {
      test('${c['name']}', () {
        final got = collectReportTemps((c['lines'] as List).cast<String>());
        expect(
          got == null
              ? null
              : [
                  for (final r in got) {'t': r.t, 'imu': r.imu, 'chip': r.chip},
                ],
          c['want'],
        );
      });
    }
  });
}
