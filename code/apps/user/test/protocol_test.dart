import 'package:flutter_test/flutter_test.dart';
import 'package:lanebuddy/board/protocol.dart';

import 'cases.dart';

List<Map<String, dynamic>> section(Object? list) =>
    (list! as List).cast<Map<String, dynamic>>();

/// One test per case: what [parse] gives for the line must equal the case's `want`.
void check(String name, Object? list, Object? Function(String) parse) {
  final cases = section(list);
  group(name, () {
    test('has cases', () => expect(cases, isNotEmpty));
    for (final c in cases) {
      test('${c['line']}', () => expect(parse(c['line'] as String), c['want']));
    }
  });
}

void main() {
  check('swim', protocolCases['swim'], (l) => parseSwimLine(l)?.toJson());
  check(
    'swimRest',
    protocolCases['swimRest'],
    (l) => parseSwimRest(l)?.toJson(),
  );
  check(
    'reportList',
    protocolCases['reportList'],
    (l) => parseReportListLine(l)?.toJson(),
  );
  check(
    'reportTemp',
    protocolCases['reportTemp'],
    (l) => parseReportTempLine(l)?.toJson(),
  );
  // `reportTemps.reply` is about gathering a whole listing, which is the board client's job.
  check(
    'reportTemps',
    (protocolCases['reportTemps'] as Map)['line'],
    (l) => parseReportTempsLine(l)?.toJson(),
  );
  check(
    'reportReply',
    protocolCases['reportReply'],
    (l) => parseReportReply(l)?.toJson(),
  );
  check(
    'swimSaving',
    protocolCases['swimSaving'],
    (l) => parseSwimSaving(l)?.toJson(),
  );
  check(
    'recList',
    protocolCases['recList'],
    (l) => parseRecListLine(l)?.toJson(),
  );
  check('error', protocolCases['error'], parseError);
  check('clock', protocolCases['clock'], (l) => parseClockLine(l)?.toJson());
  check('label', protocolCases['label'], (l) => parseLabel(l)?.toJson());
  check('version', protocolCases['version'], (l) => parseVersion(l)?.toJson());
  check('versionText', protocolCases['versionText'], firmwareText);

  // status.want lists only the fields to check.
  group('status', () {
    final cases = section(protocolCases['status']);
    test('has cases', () => expect(cases, isNotEmpty));
    for (final c in cases) {
      test('${c['line']}', () {
        final got = parseStatus(c['line'] as String)?.toJson();
        final want = c['want'] as Map<String, dynamic>?;
        if (want == null) {
          expect(got, isNull);
          return;
        }
        expect(got, isNotNull);
        for (final e in want.entries) {
          expect(got, containsPair(e.key, e.value));
        }
      });
    }
  });

  group('clean', () {
    final cases = section(protocolCases['clean']);
    test('has cases', () => expect(cases, isNotEmpty));
    for (final c in cases) {
      test(
        '${c['want']}',
        () => expect(cleanLine(c['raw'] as String), c['want']),
      );
    }
  });
}
