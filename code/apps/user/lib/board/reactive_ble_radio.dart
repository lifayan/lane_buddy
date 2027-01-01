// BleRadio on flutter_reactive_ble, and the nearby-devices permissions through
// permission_handler (Android 12 and later; an iPhone asks by itself when Bluetooth is first
// used). Not unit tested: it only passes calls on; the board link above it is tested over a fake.
import 'dart:async';
import 'dart:io';

import 'package:flutter_reactive_ble/flutter_reactive_ble.dart';
import 'package:permission_handler/permission_handler.dart';

import 'ble_radio.dart';

final _nus = Uuid.parse('6e400001-b5a3-f393-e0a9-e50e24dcca9e');
final _nusRx = Uuid.parse(
  '6e400002-b5a3-f393-e0a9-e50e24dcca9e',
); // phone -> board (write)
final _nusTx = Uuid.parse(
  '6e400003-b5a3-f393-e0a9-e50e24dcca9e',
); // board -> phone (notify)

/// Asked for on Android after connecting; the board's shell replies then come in fewer, larger
/// notifications.
const _mtu = 247;

/// How long to wait for the phone to say whether Bluetooth is on.
const _statusWait = Duration(seconds: 2);

/// How long to wait for the phone to report a cancelled connection as disconnected.
const _disconnectWait = Duration(seconds: 2);

/// Android reports the disconnect before it has closed its side of the link; this is left for
/// that before another client (the firmware update) connects.
const _releaseSettle = Duration(seconds: 1);

class ReactiveBleRadio implements BleRadio {
  ReactiveBleRadio([FlutterReactiveBle? ble])
    : _ble = ble ?? FlutterReactiveBle();

  /// The one the app uses: the library allows one scan at a time, so the pairing screen and the
  /// board link share it.
  static final shared = ReactiveBleRadio();

  final FlutterReactiveBle _ble;

  @override
  Future<void> ready() async {
    if (Platform.isAndroid) {
      // granted at once before Android 12
      final asked = await [
        Permission.bluetoothScan,
        Permission.bluetoothConnect,
      ].request();
      if (!asked.values.every((s) => s.isGranted)) {
        throw const BluetoothUnavailable('permission refused');
      }
    }
    await _ble.initialize();
    final status = await _ble.statusStream
        .firstWhere((s) => s != BleStatus.unknown)
        .timeout(_statusWait, onTimeout: () => BleStatus.unknown);
    switch (status) {
      case BleStatus.poweredOff:
      case BleStatus.unsupported:
        throw BluetoothUnavailable(status.name);
      case BleStatus.unauthorized:
        // on Android the status may lag the permission just granted; the scan itself fails
        // when it really is refused
        if (!Platform.isAndroid) throw BluetoothUnavailable(status.name);
      case BleStatus.unknown:
      case BleStatus.locationServicesDisabled:
      case BleStatus.ready:
        break;
    }
  }

  // One scan shared by every listener.
  StreamController<RadioDevice>? _scan;
  StreamSubscription<DiscoveredDevice>? _scanning;
  Future<void> _scanStopped = Future.value();

  @override
  Stream<RadioDevice> scan() {
    final scan = _scan ??= StreamController<RadioDevice>.broadcast(
      onListen: _startScan,
      onCancel: _stopScan,
    );
    return _Cancelled(scan.stream, () => _scanStopped);
  }

  Future<void> _startScan() async {
    final scan = _scan!;
    await _scanStopped;
    if (!scan.hasListener || _scanning != null) return;
    _scanning = _ble
        .scanForDevices(
          // not filtered by service: the board has it only in its scan response
          withServices: const [],
          scanMode: ScanMode.lowLatency,
          // the manifest says the scan is not used for location (Android 12 and later)
          requireLocationServicesEnabled: false,
        )
        .listen(
          (d) => scan.add(RadioDevice(id: d.id, name: d.name)),
          onError: scan.addError,
        );
  }

  Future<void> _stopScan() {
    final scanning = _scanning;
    _scanning = null;
    return _scanStopped = (scanning?.cancel() ?? Future<void>.value())
        .catchError((Object _) {});
  }

  @override
  Stream<RadioLinkState> connect(String id, {required Duration timeout}) {
    StreamSubscription<ConnectionStateUpdate>? sub;
    var connected = false;
    var disconnected = false;
    late final StreamController<RadioLinkState> out;
    out = StreamController<RadioLinkState>(
      onListen: () {
        sub = _ble
            .connectToDevice(
              id: id,
              servicesWithCharacteristicsToDiscover: {
                _nus: [_nusRx, _nusTx],
              },
              connectionTimeout: timeout,
            )
            .listen(
              (u) {
                switch (u.connectionState) {
                  case DeviceConnectionState.connecting:
                    out.add(RadioLinkState.connecting);
                  case DeviceConnectionState.connected:
                    connected = true;
                    out.add(RadioLinkState.connected);
                  case DeviceConnectionState.disconnecting:
                    break;
                  case DeviceConnectionState.disconnected:
                    disconnected = true;
                    if (u.failure != null) {
                      out.addError(Exception(u.failure!.message));
                    }
                    out.add(RadioLinkState.disconnected);
                }
              },
              onError: out.addError,
              onDone: out.close,
            );
      },
      onCancel: () async {
        // watched before cancelling, as the report may come at once
        final gone = disconnected
            ? Future<void>.value()
            : _ble.connectedDeviceStream
                  .firstWhere(
                    (u) =>
                        u.deviceId == id &&
                        u.connectionState == DeviceConnectionState.disconnected,
                  )
                  .timeout(_disconnectWait)
                  .then<void>((_) {}, onError: (Object _) {});
        try {
          // the library disconnects when the last listener cancels
          await sub?.cancel();
        } on Object {
          // already gone
        }
        await gone;
        if (connected) await Future<void>.delayed(_releaseSettle);
      },
    );
    return out.stream;
  }

  @override
  Future<void> askLargerMtu(String id) async {
    // an iPhone negotiates the MTU itself
    if (!Platform.isAndroid) return;
    await _ble.requestMtu(deviceId: id, mtu: _mtu);
  }

  @override
  Future<bool> shellService(String id) async {
    var services = await _ble.getDiscoveredServices(id);
    if (!services.any((s) => s.id == _nus)) {
      await _ble.discoverAllServices(id);
      services = await _ble.getDiscoveredServices(id);
    }
    final nus = services.firstWhere((s) => s.id == _nus);
    final rx = nus.characteristics.firstWhere((c) => c.id == _nusRx);
    nus.characteristics.firstWhere((c) => c.id == _nusTx);
    return rx.isWritableWithoutResponse;
  }

  @override
  Stream<List<int>> shellOutput(String id) => _ble.subscribeToCharacteristic(
    QualifiedCharacteristic(
      serviceId: _nus,
      characteristicId: _nusTx,
      deviceId: id,
    ),
  );

  @override
  Future<void> shellInput(
    String id,
    List<int> bytes, {
    required bool withoutResponse,
  }) {
    final rx = QualifiedCharacteristic(
      serviceId: _nus,
      characteristicId: _nusRx,
      deviceId: id,
    );
    return withoutResponse
        ? _ble.writeCharacteristicWithoutResponse(rx, value: bytes)
        : _ble.writeCharacteristicWithResponse(rx, value: bytes);
  }
}

/// A stream whose subscriptions' cancel also waits for [stopped].
class _Cancelled<T> extends Stream<T> {
  _Cancelled(this._source, this._stopped);

  final Stream<T> _source;
  final Future<void> Function() _stopped;

  @override
  bool get isBroadcast => _source.isBroadcast;

  @override
  StreamSubscription<T> listen(
    void Function(T event)? onData, {
    Function? onError,
    void Function()? onDone,
    bool? cancelOnError,
  }) => _CancelledSubscription(
    _source.listen(
      onData,
      onError: onError,
      onDone: onDone,
      cancelOnError: cancelOnError,
    ),
    _stopped,
  );
}

class _CancelledSubscription<T> implements StreamSubscription<T> {
  _CancelledSubscription(this._inner, this._stopped);

  final StreamSubscription<T> _inner;
  final Future<void> Function() _stopped;

  @override
  Future<void> cancel() async {
    await _inner.cancel();
    await _stopped();
  }

  @override
  void onData(void Function(T data)? handleData) => _inner.onData(handleData);

  @override
  void onError(Function? handleError) => _inner.onError(handleError);

  @override
  void onDone(void Function()? handleDone) => _inner.onDone(handleDone);

  @override
  void pause([Future<void>? resumeSignal]) => _inner.pause(resumeSignal);

  @override
  void resume() => _inner.resume();

  @override
  bool get isPaused => _inner.isPaused;

  @override
  Future<E> asFuture<E>([E? futureValue]) => _inner.asFuture(futureValue);
}
