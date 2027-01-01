// The little of the phone's Bluetooth that the board link uses, so the link can be tested
// without a phone: [BleRadio], and [ReactiveBleRadio] on flutter_reactive_ble.
import 'dart:async';

/// A connection's state, as the radio reports it.
enum RadioLinkState { connecting, connected, disconnected }

/// A device seen advertising.
class RadioDevice {
  const RadioDevice({required this.id, required this.name});

  /// The Bluetooth id: the address on Android, the CoreBluetooth identifier on iPhones.
  final String id;

  /// The advertised name, empty when it has none.
  final String name;
}

/// The phone cannot look for or reach boards: Bluetooth is off, or the swimmer refused the
/// nearby-devices permission.
class BluetoothUnavailable implements Exception {
  const BluetoothUnavailable(this.why);

  final String why;

  @override
  String toString() => 'BluetoothUnavailable: $why';
}

abstract class BleRadio {
  /// Asks for the permissions looking needs, where the phone asks for them, and checks that
  /// Bluetooth is on. Throws [BluetoothUnavailable].
  Future<void> ready();

  /// Every advertisement seen while listening; errors when the phone cannot look. Listeners
  /// share one scan, which stops when the last one cancels; the cancel completes once it has
  /// stopped.
  Stream<RadioDevice> scan();

  /// Connects to the device. Its states until the link is gone (then the stream is done, or
  /// errors when the connect failed). Cancelling the subscription disconnects, and completes once
  /// the phone has let go of the device, so that another Bluetooth client can connect to it.
  Stream<RadioLinkState> connect(String id, {required Duration timeout});

  /// Asks the connected device for a larger MTU where the phone does not negotiate one itself
  /// (Android); nothing elsewhere. May throw; the link works without it.
  Future<void> askLargerMtu(String id);

  /// Finds the shell service (Nordic UART) of the connected device. True when its write
  /// characteristic takes writes without response. Throws when the device has no shell service.
  Future<bool> shellService(String id);

  /// The shell's notifications (TX) of the connected device; subscribes on listen.
  Stream<List<int>> shellOutput(String id);

  /// Writes to the shell (RX) of the connected device.
  Future<void> shellInput(
    String id,
    List<int> bytes, {
    required bool withoutResponse,
  });
}
