// A board and the way to it as the swim controller sees them: saved reports, settings and
// what it was told, without Bluetooth.
import 'package:lanebuddy/app/swim_controller.dart';
import 'package:lanebuddy/board/board_client.dart';
import 'package:lanebuddy/board/protocol.dart';
import 'package:lanebuddy/store/models.dart';

final fakeAt = DateTime.utc(2027, 1, 1, 18, 5);

BoardReport fakeReport(
  int number,
  String status,
  DateTime time, {
  String position = 'wrist',
}) {
  final iso = '${time.toIso8601String().split('.').first}Z';
  final lines = [
    'report $number: $iso, $status, 1 lengths, 50 m',
    'report temp none',
    'swim position $position',
    'swim pool 50 m',
    'swim len 1: set 1, 60.0 s, 50.0 s, 20 strokes, full, stops 0, '
        'stroke freestyle, 50 m',
    'swim end 1 lengths, 1 full, 50 m, dropped 0',
  ];
  return BoardReport.parse(number, lines)!;
}

/// A board as the client shows it: its reports, its settings and what it was told.
class FakeBoard implements BoardClient {
  /// What was asked of it, in order.
  final log = <String>[];
  final saved = <int, BoardReport>{};

  /// Free report slots; null for plenty.
  int? slots;
  double? poolSet;
  double restSet = 15;
  StartResult startResult = StartResult.started;
  Object? stopError;

  /// Stop is answered when this completes.
  Future<void>? stopAnswer;
  Object? tempsError;
  Object? deleteError;
  Object? poolError;
  Object? recordingsError;

  /// Its recordings, newest first.
  final recs = <RecItem>[];

  /// Thrown by [report] of this number.
  final reportErrors = <int, Object>{};

  void add(
    int number, {
    String status = 'complete',
    Duration off = Duration.zero,
    String position = 'wrist',
  }) {
    saved[number] = fakeReport(
      number,
      status,
      fakeAt.add(off),
      position: position,
    );
  }

  FirmwareVersion firmware = const FirmwareVersion(
    major: 0,
    minor: 0,
    patch: 1,
  );

  @override
  Future<FirmwareVersion> version() async {
    log.add('version');
    return firmware;
  }

  @override
  Future<void> setClock(DateTime now) async => log.add('clock');

  /// Called while the pool is being asked.
  void Function()? onPool;

  @override
  Future<double?> pool() async {
    final answer = poolSet;
    onPool?.call();
    return answer;
  }

  @override
  Future<void> setPool(double? m) async {
    log.add('pool $m');
    poolSet = m;
  }

  @override
  Future<double> rest() async => restSet;

  @override
  Future<void> setRest(double s) async {
    log.add('rest $s');
    restSet = s;
  }

  @override
  Future<StartResult> start() async {
    log.add('start');
    return startResult;
  }

  @override
  Future<void> stop() async {
    log.add('stop');
    await stopAnswer;
    if (stopError case final e?) throw e;
  }

  @override
  Future<ReportList> reports() async {
    log.add('list');
    final free = slots ?? 200;
    return ReportList(
      items: [
        for (final n in saved.keys.toList()..sort())
          ReportEntry(
            number: n,
            time: null,
            status: saved[n]!.status,
            lengths: 1,
            metres: 50,
          ),
      ],
      free: free,
      full: free == 0,
    );
  }

  @override
  Future<BoardReport> report(int n) async {
    log.add('show $n');
    if (reportErrors[n] case final e?) throw e;
    return saved[n]!;
  }

  @override
  Future<TempsListing> reportTemps(int n) async {
    if (tempsError case final e?) throw e;
    return const TempsListing(lines: ['report temps end 0'], readings: []);
  }

  @override
  Future<void> deleteReport(int n) async {
    log.add('delete $n');
    if (deleteError case final e?) throw e;
    if (saved.remove(n) == null) throw BoardError('no report $n');
    if (slots != null) slots = slots! + 1;
  }

  @override
  Future<void> setReportPool(int n, double? m) async {
    log.add('report pool $n $m');
    if (poolError case final e?) throw e;
    if (!saved.containsKey(n)) throw BoardError('no report $n');
  }

  @override
  Future<List<RecItem>> recordings() async {
    if (recordingsError case final e?) throw e;
    return List.of(recs);
  }

  @override
  Future<void> eraseRecording(int n) async {
    log.add('erase $n');
    recs.removeWhere((r) => r.number == n);
  }
}

class FakeBoards implements Boards {
  final found = <String, FakeBoard>{};

  /// The boards whose link was dropped, in order.
  final disconnected = <String>[];

  /// Called at each connect, e.g. to let the clock run as a connect timeout would.
  void Function()? onConnect;

  @override
  Future<BoardClient?> connect(PairedBoard b) async {
    onConnect?.call();
    return found[b.name];
  }

  @override
  Future<void> disconnect(PairedBoard b) async => disconnected.add(b.name);
}
