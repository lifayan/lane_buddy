// The Bluetooth link over a fake radio: connecting, reconnecting, letting go for the firmware
// update, and looking for boards.
import 'dart:async';

import 'package:fake_async/fake_async.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:lanebuddy/board/ble_radio.dart';
import 'package:lanebuddy/board/ble_transport.dart';
import 'package:lanebuddy/board/shell.dart';
import 'package:lanebuddy/store/models.dart';

/// One connect asked of the radio.
class FakeConnection {
  FakeConnection(this.id);

  final String id;
  final states = StreamController<RadioLinkState>();
  var cancelled = false;

  /// Completes the cancel: the phone has let go.
  final released = Completer<void>();
  var letGo = false;

  void connected() => states.add(RadioLinkState.connected);

  /// The link drops.
  void drop() {
    states.add(RadioLinkState.disconnected);
    states.close();
  }

  /// The connect failed.
  void fail() => states.addError(Exception('failed'));
}

class FakeRadio implements BleRadio {
  final connections = <FakeConnection>[];

  /// The ids that connect at once; others wait for the test.
  final reachable = <String>{};

  /// The ids whose connect fails at once (unknown to the phone).
  final unknown = <String>{};

  /// Releases a cancelled connection at once, unless false.
  var releaseAtOnce = true;

  /// Whether the shell takes writes without response.
  var withoutResponse = true;

  var hasShell = true;
  Object? notReady;

  final outputs = <String, StreamController<List<int>>>{};
  final writes = <({String id, List<int> bytes, bool withoutResponse})>[];

  StreamController<RadioDevice>? scanning;
  var scans = 0;
  var scanStops = 0;

  /// Completes a scan's stop: cancelling waits for it, unless null.
  Completer<void>? scanStop;

  @override
  Future<void> ready() async {
    if (notReady != null) throw notReady!;
  }

  @override
  Stream<RadioDevice> scan() {
    scans++;
    final c = StreamController<RadioDevice>(
      onCancel: () async {
        scanning = null;
        await scanStop?.future;
        scanStops++;
      },
    );
    scanning = c;
    return c.stream;
  }

  @override
  Stream<RadioLinkState> connect(String id, {required Duration timeout}) {
    final c = FakeConnection(id);
    connections.add(c);
    timeouts.add(timeout);
    c.states.onListen = () {
      c.states.add(RadioLinkState.connecting);
      if (unknown.contains(id)) c.fail();
      if (reachable.contains(id)) c.connected();
    };
    c.states.onCancel = () async {
      c.cancelled = true;
      if (releaseAtOnce) c.released.complete();
      await c.released.future;
      c.letGo = true;
    };
    return c.states.stream;
  }

  @override
  Future<bool> shellService(String id) async {
    if (!hasShell) throw Exception('no shell service');
    return withoutResponse;
  }

  /// The ids whose shell output was let go.
  final outputsCancelled = <String>[];

  /// Letting go of the shell output throws, as on a dying link.
  var outputCancelThrows = false;

  /// The ids asked for a larger MTU, and whether asking fails.
  final mtuAsked = <String>[];
  var mtuFails = false;

  /// The phone never answers the request.
  var mtuHangs = false;

  /// The timeout each connect was given.
  final timeouts = <Duration>[];

  @override
  Future<void> askLargerMtu(String id) async {
    mtuAsked.add(id);
    if (mtuFails) throw Exception('mtu refused');
    if (mtuHangs) await Completer<void>().future;
  }

  @override
  Stream<List<int>> shellOutput(String id) =>
      (outputs[id] = StreamController<List<int>>(
        onCancel: () async {
          outputsCancelled.add(id);
          if (outputCancelThrows) throw Exception('gone');
        },
      )).stream;

  @override
  Future<void> shellInput(
    String id,
    List<int> bytes, {
    required bool withoutResponse,
  }) async {
    writes.add((id: id, bytes: bytes, withoutResponse: withoutResponse));
  }
}

const _board = PairedBoard(name: 'XIAO-AB12', remoteId: 'AA:BB');

void main() {
  late FakeRadio radio;
  setUp(() => radio = FakeRadio()..reachable.add('AA:BB'));

  group('BleTransport.open', () {
    test('subscribes to the shell and waits 500 ms before giving the link', () {
      fakeAsync((async) {
        BleTransport? link;
        BleTransport.open(radio, _board).then((l) => link = l);
        async.elapse(const Duration(milliseconds: 100));
        expect(radio.outputs.keys, ['AA:BB']);
        async.elapse(const Duration(milliseconds: 350));
        expect(link, isNull);
        async.elapse(const Duration(milliseconds: 100));
        expect(link, isNotNull);
        expect(radio.connections.single.id, 'AA:BB');
      });
    });

    test('writes without response when the shell allows it, else with', () {
      fakeAsync((async) {
        late BleTransport link;
        BleTransport.open(radio, _board).then((l) => link = l);
        async.elapse(const Duration(seconds: 1));
        link.write([1, 2]);
        radio.withoutResponse = false;
        BleTransport.open(radio, _board).then((l) => link = l);
        async.elapse(const Duration(seconds: 1));
        link.write([3]);
        async.flushMicrotasks();
        expect(radio.writes.map((w) => w.withoutResponse), [true, false]);
        expect(radio.writes.first.bytes, [1, 2]);
      });
    });

    test('keeps the bytes that arrive before anyone listens', () {
      fakeAsync((async) {
        late BleTransport link;
        BleTransport.open(radio, _board).then((l) => link = l);
        async.elapse(const Duration(milliseconds: 100));
        radio.outputs['AA:BB']!.add([0x41]);
        async.elapse(const Duration(seconds: 1));
        radio.outputs['AA:BB']!.add([0x42]);
        async.flushMicrotasks();
        final got = <int>[];
        link.received.listen(got.addAll);
        async.flushMicrotasks();
        expect(got, [0x41, 0x42]);
      });
    });

    test('a drop before anyone listens is still told, and a command fails', () {
      fakeAsync((async) {
        late BleTransport link;
        BleTransport.open(radio, _board).then((l) => link = l);
        async.elapse(const Duration(seconds: 1));
        radio.connections.single.drop();
        async.flushMicrotasks();
        expect(link.lost, isTrue);
        final shell = Shell(link);
        Object? error;
        shell.command('version', (_) => true).catchError((Object e) {
          error = e;
          return <String>[];
        });
        async.flushMicrotasks();
        expect(error, isA<LinkLost>());
      });
    });

    test('a drop during the wait fails the open and lets go', () {
      fakeAsync((async) {
        Object? error;
        BleTransport.open(radio, _board).catchError((Object e) {
          error = e;
          return Future<BleTransport>.error(e);
        }).ignore();
        async.elapse(const Duration(milliseconds: 200));
        radio.connections.single.drop();
        async.elapse(const Duration(seconds: 1));
        expect(error, isA<LinkLost>());
        expect(radio.connections.single.cancelled, isTrue);
      });
    });

    test(
      'asks for a larger MTU after connecting; a refusal does not matter',
      () {
        fakeAsync((async) {
          radio.mtuFails = true;
          BleTransport? link;
          BleTransport.open(radio, _board).then((l) => link = l);
          async.elapse(const Duration(seconds: 1));
          expect(radio.mtuAsked, ['AA:BB']);
          expect(link, isNotNull);
        });
      },
    );

    test('an MTU request without an answer is given up after 2 s', () {
      fakeAsync((async) {
        radio.mtuHangs = true;
        BleTransport? link;
        BleTransport.open(radio, _board).then((l) => link = l);
        async.elapse(const Duration(milliseconds: 1900));
        expect(radio.outputs, isEmpty);
        async.elapse(const Duration(milliseconds: 700));
        expect(link, isNotNull);
      });
    });

    test('the radio gives up on a connect before the 10 s are over', () {
      fakeAsync((async) {
        BleTransport.open(radio, _board);
        async.elapse(const Duration(seconds: 1));
        expect(radio.timeouts.single, lessThan(const Duration(seconds: 10)));
      });
    });

    test(
      'timed out while letting go of the failed connect: starts nothing more',
      () {
        fakeAsync((async) {
          radio
            ..releaseAtOnce = false
            ..unknown.add('AA:BB');
          Object? error;
          BleTransport.open(radio, _board).catchError((Object e) {
            error = e;
            return Future<BleTransport>.error(e);
          }).ignore();
          async.elapse(const Duration(seconds: 11));
          expect(error, isNotNull);
          radio.connections.single.released.complete();
          async.elapse(const Duration(seconds: 11));
          expect(radio.scans, 0);
          expect(radio.connections, hasLength(1));
        });
      },
    );

    test('timed out while the scan stops: connects to nothing', () {
      fakeAsync((async) {
        radio
          ..reachable.clear()
          ..unknown.add('AA:BB')
          ..scanStop = Completer<void>();
        Object? error;
        BleTransport.open(radio, _board).catchError((Object e) {
          error = e;
          return Future<BleTransport>.error(e);
        }).ignore();
        async.elapse(const Duration(seconds: 9));
        radio.scanning!.add(const RadioDevice(id: 'NEW-ID', name: 'XIAO-AB12'));
        async.elapse(const Duration(seconds: 2));
        expect(error, isNotNull);
        radio.scanStop!.complete();
        async.elapse(const Duration(seconds: 11));
        expect(radio.connections, hasLength(1));
        expect(radio.scanning, isNull);
        expect(radio.scanStops, 1);
      });
    });

    test(
      'close lets go of the connection even when the shell output throws',
      () {
        fakeAsync((async) {
          late BleTransport link;
          BleTransport.open(radio, _board).then((l) => link = l);
          async.elapse(const Duration(seconds: 1));
          radio.outputCancelThrows = true;
          link.close().catchError((Object _) {});
          async.flushMicrotasks();
          expect(radio.outputsCancelled, ['AA:BB']);
          expect(radio.connections.single.cancelled, isTrue);
        });
      },
    );

    test('no shell service fails the open and disconnects', () {
      fakeAsync((async) {
        radio.hasShell = false;
        Object? error;
        BleTransport.open(radio, _board).catchError((Object e) {
          error = e;
          return Future<BleTransport>.error(e);
        }).ignore();
        async.elapse(const Duration(seconds: 1));
        expect(error, isNotNull);
        expect(radio.connections.single.cancelled, isTrue);
      });
    });

    test('an id the phone does not know: looks for the board by name', () {
      fakeAsync((async) {
        radio.reachable
          ..clear()
          ..add('NEW-ID');
        radio.unknown.add('AA:BB');
        BleTransport? link;
        BleTransport.open(radio, _board).then((l) => link = l);
        async.elapse(const Duration(milliseconds: 100));
        expect(radio.connections.first.cancelled, isTrue);
        expect(radio.scanning, isNotNull);
        radio.scanning!.add(const RadioDevice(id: 'X', name: 'XIAO-FFFF'));
        radio.scanning!.add(const RadioDevice(id: 'NEW-ID', name: 'XIAO-AB12'));
        async.elapse(const Duration(seconds: 1));
        expect(radio.scanning, isNull, reason: 'the scan stops');
        expect(radio.connections.map((c) => c.id), ['AA:BB', 'NEW-ID']);
        expect(link, isNotNull);
      });
    });

    test('not found within 10 s: fails and stops everything', () {
      fakeAsync((async) {
        radio.reachable.clear();
        radio.unknown.add('AA:BB');
        Object? error;
        BleTransport.open(radio, _board).catchError((Object e) {
          error = e;
          return Future<BleTransport>.error(e);
        }).ignore();
        async.elapse(const Duration(milliseconds: 9900));
        expect(error, isNull);
        async.elapse(const Duration(milliseconds: 200));
        expect(error, isNotNull);
        expect(radio.scanning, isNull);
        expect(radio.connections.every((c) => c.cancelled), isTrue);
      });
    });

    test(
      'a board that does not answer the connect: 10 s, then disconnected',
      () {
        fakeAsync((async) {
          radio.reachable.clear();
          Object? error;
          BleTransport.open(radio, _board).catchError((Object e) {
            error = e;
            return Future<BleTransport>.error(e);
          }).ignore();
          async.elapse(const Duration(seconds: 11));
          expect(error, isNotNull);
          expect(radio.connections.single.cancelled, isTrue);
        });
      },
    );
  });

  group('BleBoards', () {
    test('two connects at once share one link', () {
      fakeAsync((async) {
        final boards = BleBoards(radio: radio);
        final got = <Object?>[];
        boards.connect(_board).then(got.add);
        boards.connect(_board).then(got.add);
        async.elapse(const Duration(seconds: 1));
        expect(radio.connections, hasLength(1));
        expect(got, hasLength(2));
        expect(got[0], isNotNull);
        expect(identical(got[0], got[1]), isTrue);
        // and again later, while it is up
        boards.connect(_board).then(got.add);
        async.flushMicrotasks();
        expect(identical(got[2], got[0]), isTrue);
        expect(radio.connections, hasLength(1));
      });
    });

    test('a lost link is not given again: connects anew', () {
      fakeAsync((async) {
        final boards = BleBoards(radio: radio);
        final got = <Object?>[];
        boards.connect(_board).then(got.add);
        async.elapse(const Duration(seconds: 1));
        radio.connections.single.drop();
        async.flushMicrotasks();
        boards.connect(_board).then(got.add);
        async.elapse(const Duration(seconds: 1));
        expect(radio.connections, hasLength(2));
        expect(got[1], isNotNull);
        expect(identical(got[0], got[1]), isFalse);
      });
    });

    test('a link that drops as it opens gives no client', () {
      fakeAsync((async) {
        final boards = BleBoards(radio: radio);
        final got = <Object?>[];
        boards.connect(_board).then(got.add);
        async.elapse(const Duration(milliseconds: 499));
        radio.connections.single.drop();
        async.elapse(const Duration(seconds: 1));
        expect(got, [null]);
      });
    });

    test('not found gives null', () {
      fakeAsync((async) {
        radio.reachable.clear();
        final boards = BleBoards(radio: radio);
        final got = <Object?>[];
        boards.connect(_board).then(got.add);
        async.elapse(const Duration(seconds: 11));
        expect(got, [null]);
      });
    });

    test('disconnect waits for a connect under way, then lets go fully', () {
      fakeAsync((async) {
        radio.releaseAtOnce = false;
        final boards = BleBoards(radio: radio);
        boards.connect(_board);
        async.elapse(const Duration(milliseconds: 100));
        var done = false;
        boards.disconnect(_board).then((_) => done = true);
        async.flushMicrotasks();
        final c = radio.connections.single;
        expect(c.cancelled, isFalse, reason: 'the connect finishes first');
        async.elapse(const Duration(seconds: 1));
        expect(c.cancelled, isTrue);
        expect(done, isFalse, reason: 'the phone has not let go yet');
        c.released.complete();
        async.flushMicrotasks();
        expect(done, isTrue);
        expect(c.letGo, isTrue);
        expect(radio.outputsCancelled, ['AA:BB']);
        // the next connect is a new link
        radio.releaseAtOnce = true;
        boards.connect(_board);
        async.elapse(const Duration(seconds: 1));
        expect(radio.connections, hasLength(2));
      });
    });

    test('a command under way when the link is closed fails', () {
      fakeAsync((async) {
        late BleTransport link;
        BleTransport.open(radio, _board).then((l) => link = l);
        async.elapse(const Duration(seconds: 1));
        final shell = Shell(link);
        Object? error;
        shell.command('version', (_) => false).catchError((Object e) {
          error = e;
          return <String>[];
        });
        async.flushMicrotasks();
        link.close();
        async.flushMicrotasks();
        expect(error, isA<LinkLost>());
        expect(radio.connections.single.cancelled, isTrue);
      });
    });
  });

  group('BleScanner', () {
    test('offers the boards by name, once each', () {
      fakeAsync((async) {
        final seen = <List<String>>[];
        BleScanner(radio: radio)
            .scan()
            .listen((l) => seen.add(l.map((b) => b.name).toList()));
        async.flushMicrotasks();
        radio.scanning!.add(const RadioDevice(id: '1', name: 'XIAO-0001'));
        radio.scanning!.add(const RadioDevice(id: '2', name: 'Pixel Buds'));
        radio.scanning!.add(const RadioDevice(id: '3', name: ''));
        radio.scanning!.add(const RadioDevice(id: '1', name: 'XIAO-0001'));
        radio.scanning!.add(const RadioDevice(id: '4', name: 'SWIM-0002'));
        async.flushMicrotasks();
        expect(seen.last, ['XIAO-0001', 'SWIM-0002']);
      });
    });

    test('Bluetooth off or no permission is an error', () {
      fakeAsync((async) {
        radio.notReady = const BluetoothUnavailable('off');
        Object? error;
        BleScanner(radio: radio)
            .scan()
            .listen((_) {}, onError: (Object e) => error = e);
        async.flushMicrotasks();
        expect(error, isA<BluetoothUnavailable>());
        expect(radio.scans, 0);
      });
    });

    test('cancelling waits for the scan to stop', () {
      fakeAsync((async) {
        radio.scanStop = Completer<void>();
        final sub = BleScanner(radio: radio).scan().listen((_) {});
        async.flushMicrotasks();
        expect(radio.scans, 1);
        var stopped = false;
        sub.cancel().then((_) => stopped = true);
        async.flushMicrotasks();
        expect(stopped, isFalse);
        radio.scanStop!.complete();
        async.flushMicrotasks();
        expect(stopped, isTrue);
        expect(radio.scanStops, 1);
      });
    });

    test('a new look starts only once the last one has stopped', () {
      fakeAsync((async) {
        radio.scanStop = Completer<void>();
        final scanner = BleScanner(radio: radio);
        final sub = scanner.scan().listen((_) {});
        async.flushMicrotasks();
        sub.cancel();
        scanner.scan().listen((_) {});
        async.flushMicrotasks();
        expect(radio.scans, 1);
        radio.scanStop!.complete();
        async.flushMicrotasks();
        expect(radio.scans, 2);
      });
    });
  });
}
