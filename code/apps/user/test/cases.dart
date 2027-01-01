// The board protocol cases shared with bt-web and the Android app. `flutter test` runs with the
// package root as the working directory.
import 'dart:convert';
import 'dart:io';

final Map<String, dynamic> protocolCases = jsonDecode(
  File('../../bt-web/test/protocol-cases.json').readAsStringSync(),
) as Map<String, dynamic>;
