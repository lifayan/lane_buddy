// The board's shell over an abstract byte link, one command at a time: BoardLink.command of
// code/bt-web/js/ble.js.
import 'dart:async';
import 'dart:convert';

import 'protocol.dart';

/// The bytes to and from one connected board (Nordic UART over Bluetooth).
abstract class Transport {
  /// The bytes from the board. Listened to once, by the shell; the Bluetooth link's stream is
  /// single-subscription and keeps what arrives before the shell listens.
  Stream<List<int>> get received;
  Future<void> write(List<int> bytes);
  Future<void> close();

  /// An event when the link is gone. Listened to once, by the shell; the Bluetooth link's
  /// stream is single-subscription and keeps a drop that comes before the shell listens.
  Stream<void> get disconnected;
}

/// The link dropped, or had dropped before the command.
class LinkLost implements Exception {
  @override
  String toString() => 'disconnected';
}

/// No line arrived for the command's quiet time.
class Quiet implements Exception {
  Quiet(this.command, this.lines);

  final String command;

  /// The lines that had arrived.
  final List<String> lines;

  @override
  String toString() => "no reply to '$command'";
}

const _chunk = 20; // fits the smallest ATT MTU; commands are short

class Shell {
  Shell(this._transport) {
    _transport.received.listen(_data);
    _transport.disconnected.listen((_) => _drop());
  }

  final Transport _transport;
  final _bytes = <int>[];
  _Waiter? _waiter;
  Future<void> _queue = Future.value();
  bool _lost = false;

  /// Sends text and gives the reply lines up to the one [isDone] accepts. Throws [Quiet] when no
  /// line arrives for [quiet] (or for what [quietFor] says of the lines so far), and [LinkLost]
  /// on a disconnect. Commands run one after another.
  Future<List<String>> command(
    String text,
    bool Function(String line) isDone, {
    Duration quiet = const Duration(seconds: 5),
    Duration Function(List<String> lines)? quietFor,
  }) {
    final result = _queue.then(
      (_) => _run(text, isDone, quietFor ?? (_) => quiet),
    );
    _queue = result.then<void>((_) {}, onError: (Object _) {});
    return result;
  }

  Future<List<String>> _run(
    String text,
    bool Function(String) isDone,
    Duration Function(List<String>) quietFor,
  ) {
    if (_lost) return Future.error(LinkLost());
    final waiter = _Waiter(text, isDone, quietFor);
    _waiter = waiter;
    waiter.arm();
    _write('$text\r\n').catchError((Object _) => waiter.fail(LinkLost()));
    return waiter.done.future.whenComplete(() {
      waiter.timer?.cancel();
      _waiter = null;
    });
  }

  Future<void> _write(String text) async {
    final bytes = utf8.encode(text);
    for (var i = 0; i < bytes.length; i += _chunk) {
      final end = i + _chunk < bytes.length ? i + _chunk : bytes.length;
      await _transport.write(bytes.sublist(i, end));
    }
  }

  // Split into lines before decoding: a character may be cut between two notifications.
  void _data(List<int> data) {
    for (final byte in data) {
      if (byte != 0x0a) {
        _bytes.add(byte);
        continue;
      }
      final line = cleanLine(utf8.decode(_bytes, allowMalformed: true));
      _bytes.clear();
      if (line != '' && line != r'$ ') _waiter?.push(line);
    }
  }

  void _drop() {
    _lost = true;
    _bytes.clear();
    _waiter?.fail(LinkLost());
  }
}

class _Waiter {
  _Waiter(this.text, this.isDone, this.quietFor);

  final String text;
  final bool Function(String) isDone;
  final Duration Function(List<String>) quietFor;
  final lines = <String>[];
  final done = Completer<List<String>>();
  Timer? timer;

  void arm() {
    timer?.cancel();
    timer = Timer(quietFor(lines), () => fail(Quiet(text, lines)));
  }

  void push(String line) {
    if (done.isCompleted) return;
    lines.add(line);
    if (isDone(line)) {
      timer?.cancel();
      done.complete(lines);
    } else {
      arm();
    }
  }

  void fail(Object error) {
    if (done.isCompleted) return;
    timer?.cancel();
    done.completeError(error);
  }
}
