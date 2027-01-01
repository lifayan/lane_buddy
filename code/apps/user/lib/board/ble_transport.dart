// The board's shell link over Bluetooth (Nordic UART Service), as BoardLink of
// code/bt-web/js/ble.js: the paired boards' clients for the swim controller, and the scan for
// pairing. The phone's Bluetooth is behind BleRadio (flutter_reactive_ble in the app).
import 'dart:async';

import '../app/swim_controller.dart';
import '../store/models.dart';
import 'ble_radio.dart';
import 'board_client.dart';
import 'reactive_ble_radio.dart';
import 'scanner.dart';
import 'shell.dart';

/// The board enables its shell once notifications are on.
const _shellWait = Duration(milliseconds: 500);

/// A board out of range is "not found" after this.
const _connectTimeout = Duration(seconds: 10);

/// The radio's own connect timeout: below [_connectTimeout], so that the radio gives up first and
/// the overall timeout does not land in the middle of letting go of a failed connect.
const _radioConnectTimeout = Duration(seconds: 7);

/// An MTU request without an answer is given up after this, to leave the rest of
/// [_connectTimeout] for the shell.
const _mtuWait = Duration(seconds: 2);

/// One connected board's bytes.
class BleTransport implements Transport {
  BleTransport._(this._radio, this._id, this._connection);

  /// Connects to the board and opens its shell, within 10 s. Connects to the board's stored id;
  /// when the phone cannot connect to that id (an iPhone that has not seen the board since it
  /// started, say), looks for the board by its name and connects to what it finds. Throws when
  /// the board cannot be reached or has no shell service.
  static Future<BleTransport> open(BleRadio radio, PairedBoard b) async {
    final opening = _Opening(radio);
    try {
      return await opening.run(b).timeout(_connectTimeout);
    } catch (_) {
      await opening.abort();
      rethrow;
    }
  }

  final BleRadio _radio;
  final String _id;
  final StreamSubscription<RadioLinkState> _connection;
  StreamSubscription<List<int>>? _output;
  var _withoutResponse = false;

  // Not broadcast: what arrives before the shell listens is kept for it.
  final _received = StreamController<List<int>>();
  final _disconnected = StreamController<void>();
  var _lost = false;

  /// True once the link has dropped or was closed; it is not used again.
  bool get lost => _lost;

  @override
  Stream<List<int>> get received => _received.stream;

  @override
  Stream<void> get disconnected => _disconnected.stream;

  @override
  Future<void> write(List<int> bytes) {
    if (_lost) return Future.error(LinkLost());
    return _radio.shellInput(_id, bytes, withoutResponse: _withoutResponse);
  }

  /// Disconnects; completes once the phone has let go of the board.
  @override
  Future<void> close() async {
    _drop();
    try {
      await _output?.cancel();
    } on Object {
      // a dying link's notifications
    } finally {
      try {
        await _connection.cancel();
      } on Object {
        // already gone
      }
    }
  }

  void _drop() {
    if (_lost) return;
    _lost = true;
    _disconnected.add(null);
  }
}

/// One [BleTransport.open] under way: what it has started, so that a timeout or failure can stop
/// it all. Once aborted it starts nothing more: [run] checks after every wait, and fails.
class _Opening {
  _Opening(this._radio);

  final BleRadio _radio;
  StreamSubscription<RadioLinkState>? _connection;
  StreamSubscription<RadioDevice>? _scan;
  BleTransport? _link;
  var _aborted = false;

  /* The connect or scan being waited for, failed by abort so that run ends. */
  Completer<Object?>? _waiting;

  void _check() {
    if (_aborted) throw LinkLost();
  }

  Future<BleTransport> run(PairedBoard b) async {
    var id = b.remoteId;
    try {
      await _connect(id);
    } on Object {
      _check();
      await _letGoOfConnection();
      _check();
      id = await _find(b.name);
      _check();
      await _connect(id);
    }
    _check();
    final link = BleTransport._(_radio, id, _connection!);
    _link = link;
    _onDrop = link._drop;
    try {
      // a larger MTU makes report downloads faster; the link works without it
      try {
        await _radio.askLargerMtu(id).timeout(_mtuWait);
      } on Object {
        // stays at the default
      }
      if (link._lost) throw LinkLost();
      _check();
      link._withoutResponse = await _radio.shellService(id);
      if (link._lost) throw LinkLost();
      _check();
      link._output = _radio.shellOutput(id).listen(link._received.add);
      await Future<void>.delayed(_shellWait);
      if (link._lost) throw LinkLost();
      _check();
      return link;
    } catch (_) {
      await link.close();
      rethrow;
    }
  }

  /* What a drop after the connect does: nothing until the link exists. */
  void Function() _onDrop = () {};

  /* Completes once connected; errors when the connect fails or the link drops before. */
  Future<void> _connect(String id) {
    _check();
    final connected = Completer<Object?>();
    _waiting = connected;
    void gone(Object error) {
      if (!connected.isCompleted) {
        connected.completeError(error);
      } else {
        _onDrop();
      }
    }

    _connection = _radio
        .connect(id, timeout: _radioConnectTimeout)
        .listen(
          (s) {
            if (s == RadioLinkState.connected && !connected.isCompleted) {
              connected.complete(null);
            } else if (s == RadioLinkState.disconnected) {
              gone(LinkLost());
            }
          },
          onError: (Object e) => gone(e),
          onDone: () => gone(LinkLost()),
        );
    return connected.future;
  }

  /* The id of the first board seen with the name. */
  Future<String> _find(String name) {
    _check();
    final found = Completer<Object?>();
    _waiting = found;
    _scan = _radio.scan().listen(
      (d) {
        if (d.name == name && !found.isCompleted) found.complete(d.id);
      },
      onError: (Object e) {
        if (!found.isCompleted) found.completeError(e);
      },
    );
    return found.future.then((id) => id! as String).whenComplete(() async {
      final scan = _scan;
      _scan = null;
      await scan?.cancel();
    });
  }

  Future<void> _letGoOfConnection() async {
    final c = _connection;
    _connection = null;
    try {
      await c?.cancel();
    } on Object {
      // already gone
    }
  }

  Future<void> abort() async {
    _aborted = true;
    final waiting = _waiting;
    if (waiting != null && !waiting.isCompleted) {
      waiting.completeError(LinkLost());
    }
    final scan = _scan;
    _scan = null;
    await scan?.cancel();
    final link = _link;
    if (link != null) {
      await link.close();
    } else {
      await _letGoOfConnection();
    }
  }
}

/// The paired boards over Bluetooth. A board keeps its link until the link drops; then the next
/// [connect] connects again.
class BleBoards implements Boards {
  BleBoards({BleRadio? radio}) : _radio = radio ?? ReactiveBleRadio.shared;

  final BleRadio _radio;
  final _links = <String, ({BleTransport link, BoardClient client})>{};
  final _connecting = <String, Future<BoardClient?>>{};

  @override
  Future<BoardClient?> connect(PairedBoard b) {
    final open = _links[b.name];
    if (open != null && !open.link.lost) return Future.value(open.client);
    // two tasks asking at once share one connect (the block must not give back the removed
    // future: whenComplete would wait for it, that is for itself)
    return _connecting[b.name] ??= _open(b).whenComplete(() {
      _connecting.remove(b.name);
    });
  }

  Future<BoardClient?> _open(PairedBoard b) async {
    final gone = _links.remove(b.name);
    // a dropped link still lets go of the board before the next connect
    await gone?.link.close();
    final BleTransport link;
    try {
      link = await BleTransport.open(_radio, b);
    } on Object {
      // out of range, Bluetooth off, no permission: not found
      return null;
    }
    final client = BoardClient(Shell(link));
    // dropped before the shell listened: the shell knows (the drop was kept for it), but the
    // client is not given
    if (link.lost) {
      await link.close();
      return null;
    }
    _links[b.name] = (link: link, client: client);
    return client;
  }

  /// Lets a connect under way finish, then drops the board's link and waits until the phone has
  /// let go of the board, so that another Bluetooth client (the firmware update) can connect.
  @override
  Future<void> disconnect(PairedBoard b) async {
    await _connecting[b.name];
    final open = _links.remove(b.name);
    try {
      await open?.link.close();
    } on Object {
      // already gone
    }
  }

  /// Drops every link.
  Future<void> closeAll() async {
    final links = _links.values.toList();
    _links.clear();
    await Future.wait(links.map((l) => l.link.close()));
  }
}

/// Looks for boards by their Bluetooth names (the board advertises its name; the shell service
/// is only in its scan response, so the scan is not filtered by service). On Android 12 and later
/// the phone asks the swimmer for the nearby-devices permissions when looking starts.
class BleScanner implements BoardScanner {
  BleScanner({BleRadio? radio}) : _radio = radio ?? ReactiveBleRadio.shared;

  final BleRadio _radio;

  /* The last look's stopping: a new look starts after it. */
  Future<void> _stopped = Future.value();

  @override
  Stream<List<FoundBoard>> scan() {
    StreamSubscription<RadioDevice>? results;
    var cancelled = false;
    late final StreamController<List<FoundBoard>> out;
    out = StreamController<List<FoundBoard>>(
      onListen: () async {
        final seen = <String, FoundBoard>{};
        try {
          await _stopped;
          await _radio.ready();
        } on Object catch (e) {
          if (!cancelled) out.addError(e);
          return;
        }
        if (cancelled) return;
        results = _radio.scan().listen((d) {
          if (!isBoardName(d.name)) return;
          if (seen[d.name]?.remoteId == d.id) return;
          seen[d.name] = FoundBoard(name: d.name, remoteId: d.id);
          out.add(seen.values.toList());
        }, onError: out.addError);
      },
      onCancel: () {
        cancelled = true;
        final stop = results?.cancel() ?? Future<void>.value();
        return _stopped = stop.catchError((Object _) {});
      },
    );
    return out.stream;
  }
}
