// The firmware update without Bluetooth: the test says how far it got and how it ended.
import 'dart:async';
import 'dart:typed_data';

import 'package:lanebuddy/board/firmware.dart';
import 'package:mcumgr_flutter/mcumgr_flutter.dart';

class FakeUpdater implements FirmwareUpdater {
  /// The Bluetooth ids updated, in order.
  final sentTo = <String>[];
  final images = <Uint8List>[];

  /// The update under way: add progress, an error, or close it.
  StreamController<double>? running;

  /// Called as an update starts.
  void Function(String remoteId)? onUpdate;

  var cancelled = false;

  /// What [released] gives; already complete when null.
  Completer<void>? letGo;

  @override
  Future<void> released(String remoteId) => letGo?.future ?? Future.value();

  @override
  Stream<double> update(String remoteId, Uint8List image) {
    sentTo.add(remoteId);
    images.add(image);
    onUpdate?.call(remoteId);
    final out = running = StreamController<double>(
      onCancel: () => cancelled = true,
    );
    return out.stream;
  }
}

final fakeImage = Uint8List.fromList([1, 2, 3]);

AppFirmware fakeFirmware(FakeUpdater updater, {String version = '0.0.1'}) =>
    AppFirmware(
      version: parseFirmwareVersion(version)!,
      image: () async => fakeImage,
      updater: updater,
    );

/// The library's manager of one board, as McumgrUpdater uses it.
class FakeManager implements FirmwareUpdateManager {
  FakeManager(this.log, this.name);

  /// Shared by the managers of a test: what was asked of each, in order.
  final List<String> log;
  final String name;
  final states = StreamController<FirmwareUpgradeState>.broadcast();
  final progress = StreamController<ProgressUpdate>.broadcast();

  /// kill() completes when this does.
  Completer<void>? killing;

  @override
  Stream<FirmwareUpgradeState> setup() => states.stream;

  @override
  Stream<ProgressUpdate> get progressStream => progress.stream;

  @override
  Future<void> updateWithImageData({
    required Uint8List imageData,
    Uint8List? hash,
    FirmwareUpgradeConfiguration? configuration,
  }) async {
    log.add('$name update erase=${configuration!.eraseAppSettings}');
  }

  /// The native side closes the state stream when cancelled.
  @override
  Future<void> cancel() async {
    log.add('$name cancel');
    await states.close();
  }

  @override
  Future<void> kill() async {
    log.add('$name kill');
    await killing?.future;
    log.add('$name killed');
  }

  @override
  dynamic noSuchMethod(Invocation invocation) => super.noSuchMethod(invocation);
}
