// A board made of scripted reply lines, as the Bluetooth shell sends them: the command echoed
// after the prompt, terminal escapes, CR LF, and the bytes cut without regard for lines.
import 'dart:async';
import 'dart:convert';

import 'package:lanebuddy/board/shell.dart';

class FakeTransport implements Transport {
  FakeTransport([this.script = const {}]);

  /// Command → reply lines. A command not named gets its echo and nothing else.
  final Map<String, List<String>> script;

  /// The commands written, without their CR LF.
  final commands = <String>[];

  /// The size of every write.
  final writes = <int>[];

  /// Every byte written.
  final written = <int>[];

  final _received = StreamController<List<int>>.broadcast();
  final _disconnected = StreamController<void>.broadcast();
  final _pending = <int>[];

  @override
  Stream<List<int>> get received => _received.stream;

  @override
  Stream<void> get disconnected => _disconnected.stream;

  @override
  Future<void> write(List<int> bytes) async {
    writes.add(bytes.length);
    written.addAll(bytes);
    _pending.addAll(bytes);
    if (_pending.isEmpty || _pending.last != 10) return;
    // a newline without its carriage return stays in the command, so no script matches
    final text = utf8.decode(_pending);
    final command = text.endsWith('\r\n')
        ? text.substring(0, text.length - 2)
        : text;
    _pending.clear();
    commands.add(command);
    send([command], prompt: true);
    final reply = script[command];
    if (reply != null) send(reply);
  }

  /// Sends lines from the board, 7 bytes at a time.
  void send(List<String> lines, {bool prompt = false}) {
    final bytes = utf8.encode(
      lines
          .map((l) => '${prompt ? '\x1b[1;32muart:~\$ \x1b[m' : ''}$l\r\n')
          .join(),
    );
    scheduleMicrotask(() {
      for (var i = 0; i < bytes.length; i += 7) {
        _received.add(
          bytes.sublist(i, i + 7 > bytes.length ? bytes.length : i + 7),
        );
      }
    });
  }

  void drop() => _disconnected.add(null);

  @override
  Future<void> close() async => drop();
}
