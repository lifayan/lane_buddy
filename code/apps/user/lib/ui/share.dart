// Hands a CSV to the phone's share sheet.
import 'dart:convert';
import 'dart:ui' show Rect;

import 'package:share_plus/share_plus.dart';

/// [origin]: where the sheet opens from, which an iPad needs.
typedef ShareCsv = Future<void> Function(
  String fileName,
  String csv,
  Rect? origin,
);

Future<void> shareCsv(String fileName, String csv, Rect? origin) async {
  await SharePlus.instance.share(
    ShareParams(
      files: [XFile.fromData(utf8.encode(csv), mimeType: 'text/csv')],
      // XFile.fromData drops its own name
      fileNameOverrides: [fileName],
      sharePositionOrigin: origin,
    ),
  );
}
