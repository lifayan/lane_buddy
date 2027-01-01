// The firmware the app carries, and putting it on a board: MCUmgr over Bluetooth, through Nordic's
// own library (upload, test, reset). MCUboot swaps the image in on the reset, and the new firmware
// confirms itself once it is up; an image that never gets that far is swapped back out.
import 'dart:async';
import 'dart:typed_data';

import 'package:flutter/services.dart';
import 'package:mcumgr_flutter/mcumgr_flutter.dart';
// not exported by the library itself
import 'package:mcumgr_flutter/models/firmware_upgrade_mode.dart';

import 'protocol.dart';

/// Written by tool/bundle_firmware.sh.
const firmwareImageAsset = 'assets/firmware/lanebuddy.bin';
const firmwareVersionAsset = 'assets/firmware/version.txt';

/// Firmware without the `version` command.
const oldFirmware = FirmwareVersion(major: 0, minor: 0, patch: 0);

int compareVersions(FirmwareVersion a, FirmwareVersion b) {
  if (a.major != b.major) return a.major.compareTo(b.major);
  if (a.minor != b.minor) return a.minor.compareTo(b.minor);
  return a.patch.compareTo(b.patch);
}

/// True only when the board's firmware is older than the app's: a board flashed with a newer
/// one is left alone.
bool needsUpdate(FirmwareVersion board, FirmwareVersion app) =>
    compareVersions(board, app) < 0;

bool sameVersion(FirmwareVersion a, FirmwareVersion b) =>
    compareVersions(a, b) == 0;

/// `0.0.1`.
String versionText(FirmwareVersion v) => '${v.major}.${v.minor}.${v.patch}';

/// What settings says for a board's firmware.
String firmwareLabel(FirmwareVersion v) => sameVersion(v, oldFirmware)
    ? 'Firmware older than 0.0.1'
    : 'Firmware ${versionText(v)}';

final _versionText = RegExp(r'^(\d+)\.(\d+)\.(\d+)$');

/// `0.0.1` (version.txt), else null.
FirmwareVersion? parseFirmwareVersion(String text) {
  final m = _versionText.firstMatch(text.trim());
  return m == null
      ? null
      : FirmwareVersion(
          major: int.parse(m[1]!),
          minor: int.parse(m[2]!),
          patch: int.parse(m[3]!),
        );
}

const _imageMagic = 0x96f3b83d;

/// The version in a signed image's MCUboot header (ih_ver at offset 20), null when the bytes are
/// not a signed image.
FirmwareVersion? imageVersion(Uint8List image) {
  if (image.length < 28) return null;
  final header = ByteData.sublistView(image);
  if (header.getUint32(0, Endian.little) != _imageMagic) return null;
  return FirmwareVersion(
    major: header.getUint8(20),
    minor: header.getUint8(21),
    patch: header.getUint16(22, Endian.little),
  );
}

/// The firmware inside the app, and the way to put it on a board.
class AppFirmware {
  const AppFirmware({
    required this.version,
    required this.image,
    required this.updater,
  });

  final FirmwareVersion version;

  /// The signed image, read when an update starts.
  final Future<Uint8List> Function() image;
  final FirmwareUpdater updater;

  /// From the app's assets.
  static Future<AppFirmware> load(
    AssetBundle bundle,
    FirmwareUpdater updater,
  ) async {
    final text = await bundle.loadString(firmwareVersionAsset);
    final version = parseFirmwareVersion(text);
    if (version == null) {
      throw FormatException('bad $firmwareVersionAsset', text);
    }
    return AppFirmware(
      version: version,
      updater: updater,
      image: () async {
        final data = await bundle.load(firmwareImageAsset);
        return data.buffer.asUint8List(data.offsetInBytes, data.lengthInBytes);
      },
    );
  }
}

/// Puts an image on a board.
abstract class FirmwareUpdater {
  /// Connects to the board by its Bluetooth id, which must not be held by the shell link. Gives
  /// the share of the image sent (0 to 1), and completes once the board has been told to test the
  /// image and has reset. Errors when the update stopped; the board then still runs its old
  /// firmware. Cancelling the subscription stops the update.
  Stream<double> update(String remoteId, Uint8List image);

  /// Completes once nothing of an update of this board is left running, also of one stopped by
  /// cancelling: until then another Bluetooth client must not connect to it.
  Future<void> released(String remoteId);
}

/// Makes the library's manager of one board (the library's own factory outside tests).
typedef UpdateManagerFor = Future<FirmwareUpdateManager> Function(
  String remoteId,
);

Future<FirmwareUpdateManager> _libraryManager(String remoteId) =>
    FirmwareUpdateManagerFactory().getUpdateManager(remoteId);

/// Nordic's MCUmgr library, which makes its own Bluetooth connection: the Bluetooth id is the
/// address on Android and the CoreBluetooth identifier on iPhones, as flutter_reactive_ble gives
/// them.
class McumgrUpdater implements FirmwareUpdater {
  McumgrUpdater({this._managerFor = _libraryManager});

  final UpdateManagerFor _managerFor;

  /// Per board, the stopping and removing of its last manager. The library keeps one manager
  /// per board and refuses (silently) to make a second while the first is there, so a new update
  /// begins only after the last one's manager is gone.
  final _releasing = <String, Future<void>>{};

  static const _configuration = FirmwareUpgradeConfiguration(
    // upload, test, reset: the new firmware confirms itself (main.c)
    firmwareUpgradeMode: FirmwareUpgradeMode.testOnly,
    // the library's default would erase the board's settings (pool, rest, label)
    eraseAppSettings: false,
    // one packet of at most the link's MTU at a time, as the desktop tool sends: about 16 s for
    // 260 KB. Pipelining would be faster but the board's buffers are not sized for it.
    pipelineDepth: 1,
    reassemblyBufferSize: 0,
  );

  @override
  Future<void> released(String remoteId) =>
      _releasing[remoteId] ?? Future.value();

  @override
  Stream<double> update(String remoteId, Uint8List image) {
    FirmwareUpdateManager? manager;
    var stopped = false;
    var gone = false;

    /* Stops the native update (when still running) and removes the manager, once. */
    void release() {
      final m = manager;
      if (m == null || gone) return;
      gone = true;
      _releasing[remoteId] = () async {
        if (stopped) {
          try {
            await m.cancel();
          } on Object {
            // not running
          }
        }
        try {
          await m.kill();
        } on Object {
          // gone already
        }
      }();
    }

    final out = StreamController<double>();
    out.onCancel = () {
      stopped = true;
      release();
    };
    out.onListen = () async {
      try {
        await released(remoteId);
        if (stopped) return;
        manager = await _managerFor(remoteId);
        if (stopped) return;
        final m = manager!;
        // closes when the update is done, errors when it failed
        final done = m.setup().drain<void>()..ignore();
        final progress = m.progressStream.listen((p) {
          if (p.imageSize > 0 && !out.isClosed) {
            out.add(p.bytesSent / p.imageSize);
          }
        });
        try {
          await m.updateWithImageData(
            imageData: image,
            configuration: _configuration,
          );
          await done;
        } finally {
          await progress.cancel();
        }
      } on Object catch (e, s) {
        if (!stopped) out.addError(e, s);
      } finally {
        release();
        if (!stopped) await out.close();
      }
    };
    return out.stream;
  }
}
