// The reply lines of the board's shell, ported from code/bt-web/js/protocol.js and cleanLine from
// code/bt-web/js/ble.js. All three parsers (web page, Android app, this one) are held to the cases
// in code/bt-web/test/protocol-cases.json.
//
// Every parser returns null for a line that is not its own. `toJson()` gives the object the web
// page's parser gives, which is what the cases' `want` holds.

// ---- shell lines ----

final _ansi = RegExp(r'\x1b\[[0-9;]*[A-Za-z]');
final _prompt = RegExp(r'^\w+:~\$ ?');

/// A shell line without terminal escapes. The board's echo of a command comes back after its
/// prompt; it is returned as `$ <command>` so it never parses as a reply.
String cleanLine(String raw) {
  final s = raw.replaceAll(_ansi, '').replaceAll('\r', '').trimRight();
  return _prompt.hasMatch(s) ? '\$ ${s.replaceFirst(_prompt, '')}' : s;
}

int _int(Match m, int group) => int.parse(m[group]!);
num _num(Match m, int group) => num.parse(m[group]!);
num? _optional(String? s) => s == null ? null : num.parse(s);

// ---- rec ----

final _statusHead = RegExp(
  r'rec: (idle|recording|stored \(incomplete\)|stored), (\d+) samples(.*)$',
);
final _statusRate = RegExp(r'^(\d+) Hz$');
final _statusSeconds = RegExp(r'^(\d+(?:\.\d+)?) s$');
final _statusMax = RegExp(r'^max (\d+) samples$');
final _statusDropped = RegExp(r'^dropped (\d+)$');
final _statusFree = RegExp(r'^free (\d+) of \d+ blocks$');
final _statusDownloaded = RegExp(r'^downloaded (yes|no)$');

/// The `rec info` status line.
class BoardStatus {
  const BoardStatus({
    required this.state,
    required this.samples,
    required this.rateHz,
    required this.seconds,
    required this.maxSamples,
    required this.downloaded,
    required this.dropped,
    required this.damaged,
    required this.free,
    required this.link,
  });

  /// 'idle', 'recording', 'stored' or 'incomplete'.
  final String state;
  final int samples;
  final int? rateHz;
  final num? seconds;
  final int? maxSamples;
  final bool downloaded;
  final int dropped;

  /// Nothing to download, only Delete (erase) helps.
  final bool damaged;

  /// Free and reusable blocks; null on older firmware.
  final int? free;
  final String? link;

  Map<String, Object?> toJson() => {
    'state': state,
    'samples': samples,
    'rateHz': rateHz,
    'seconds': seconds,
    'maxSamples': maxSamples,
    'downloaded': downloaded,
    'dropped': dropped,
    'damaged': damaged,
    'free': free,
    'link': link,
  };
}

/// The `rec info` status line. Each field after the sample count is read on its own, so a field
/// this app does not know is skipped rather than making the whole line unreadable.
BoardStatus? parseStatus(String line) {
  final m = _statusHead.firstMatch(line.trim());
  if (m == null) return null;
  // ", link ..." is always last and has commas of its own
  final rest = m[3]!;
  final linkAt = rest.indexOf(', link ');
  final link = linkAt >= 0 ? rest.substring(linkAt + 7) : null;
  final fields = (linkAt >= 0 ? rest.substring(0, linkAt) : rest)
      .split(', ')
      .where((f) => f.isNotEmpty)
      .toList();
  String? get(RegExp re) {
    for (final f in fields) {
      final r = re.firstMatch(f);
      if (r != null) return r[1];
    }
    return null;
  }

  int? getInt(RegExp re) {
    final s = get(re);
    return s == null ? null : int.parse(s);
  }

  return BoardStatus(
    state: m[1] == 'stored (incomplete)' ? 'incomplete' : m[1]!,
    samples: _int(m, 2),
    rateHz: getInt(_statusRate),
    seconds: _optional(get(_statusSeconds)),
    maxSamples: getInt(_statusMax),
    downloaded: get(_statusDownloaded) == 'yes',
    dropped: getInt(_statusDropped) ?? 0,
    damaged: fields.contains('damaged'),
    free: getInt(_statusFree),
    link: link,
  );
}

final _recItem = RegExp(
  r'^rec item (\d+): (recording|stored \(incomplete\)|stored), (\d+) samples, (\d+) Hz, (\d+(?:\.\d+)?) s, downloaded (yes|no), blocks (\d+)$',
);
final _recListEnd = RegExp(r'^rec list end (\d+), free (\d+) of \d+ blocks$');

/// A line of `rec list`.
sealed class RecListLine {
  const RecListLine();
  Map<String, Object?> toJson();
}

class RecItem extends RecListLine {
  const RecItem({
    required this.number,
    required this.state,
    required this.samples,
    required this.rateHz,
    required this.seconds,
    required this.downloaded,
    required this.blocks,
  });

  final int number;

  /// 'stored', 'incomplete' or 'recording'.
  final String state;
  final int samples;
  final int rateHz;
  final num seconds;
  final bool downloaded;
  final int blocks;

  @override
  Map<String, Object?> toJson() => {
    'kind': 'item',
    'number': number,
    'state': state,
    'samples': samples,
    'rateHz': rateHz,
    'seconds': seconds,
    'downloaded': downloaded,
    'blocks': blocks,
  };
}

class RecListEnd extends RecListLine {
  const RecListEnd({required this.count, required this.free});

  final int count;

  /// Free and reusable blocks.
  final int free;

  @override
  Map<String, Object?> toJson() => {
    'kind': 'end',
    'count': count,
    'free': free,
  };
}

RecListLine? parseRecListLine(String line) {
  final t = line.trim();
  var m = _recItem.firstMatch(t);
  if (m != null) {
    return RecItem(
      number: _int(m, 1),
      state: m[2] == 'stored (incomplete)' ? 'incomplete' : m[2]!,
      samples: _int(m, 3),
      rateHz: _int(m, 4),
      seconds: _num(m, 5),
      downloaded: m[6] == 'yes',
      blocks: _int(m, 7),
    );
  }
  m = _recListEnd.firstMatch(t);
  return m == null ? null : RecListEnd(count: _int(m, 1), free: _int(m, 2));
}

final _recError = RegExp(r'rec: error, (.*)$');

/// `rec: error, <reason>` → reason, else null.
String? parseError(String line) => _recError.firstMatch(line.trim())?[1];

// ---- swim ----
// The swim report's lines, formatted in firmware/reporting/src/swim_report.c.

final _swimPosition = RegExp(r'^swim position (wrist|head|\?)$');
final _swimPool = RegExp(r'^swim pool (?:unset|(\d+(?:\.\d)?) m)$');
final _swimLen = RegExp(
  r'^swim len (\d+): set (\d+), (\d+\.\d) s, (\d+\.\d) s, (\d+) strokes, (full|part), stops (\d+), stroke (freestyle|backstroke|\?)(?:, breaths (\d+))?(?:, (\d+(?:\.\d)?) m)?$',
);
final _swimEnd = RegExp(
  r'^swim end (\d+) lengths, (\d+) full, (?:(\d+(?:\.\d)?) m, )?dropped (\d+)(, truncated)?$',
);
final _swimRest = RegExp(r'^swim rest (\d+(?:\.\d)?) s$');
final _swimSaving = RegExp(
  r'^swim (?:saving report (\d+)|not saved, report storage (full|error))$',
);

/// The reply to `swim rest` ("swim rest 15 s").
class SwimRest {
  const SwimRest({required this.seconds});

  final num seconds;

  Map<String, Object?> toJson() => {'seconds': seconds};
}

SwimRest? parseSwimRest(String line) {
  final m = _swimRest.firstMatch(line);
  return m == null ? null : SwimRest(seconds: _num(m, 1));
}

/// One line of `swim report` or the reply to `swim pool`.
sealed class SwimLine {
  const SwimLine();
  Map<String, Object?> toJson();
}

class SwimPosition extends SwimLine {
  const SwimPosition({required this.position});

  /// 'wrist', 'head' or '?'.
  final String position;

  @override
  Map<String, Object?> toJson() => {'kind': 'position', 'position': position};
}

class SwimPool extends SwimLine {
  const SwimPool({required this.metres});

  final num? metres;

  @override
  Map<String, Object?> toJson() => {'kind': 'pool', 'metres': metres};
}

class SwimLen extends SwimLine {
  const SwimLen({
    required this.n,
    required this.set,
    required this.start,
    required this.secs,
    required this.strokes,
    required this.full,
    required this.stops,
    required this.stroke,
    required this.breaths,
    required this.metres,
  });

  final int n;
  final int set;
  final num start;
  final num secs;
  final int strokes;
  final bool full;
  final int stops;

  /// 'freestyle', 'backstroke' or '?'.
  final String stroke;
  final int? breaths;
  final num? metres;

  @override
  Map<String, Object?> toJson() => {
    'kind': 'len',
    'n': n,
    'set': set,
    'start': start,
    'secs': secs,
    'strokes': strokes,
    'full': full,
    'stops': stops,
    'stroke': stroke,
    'breaths': breaths,
    'metres': metres,
  };
}

class SwimEnd extends SwimLine {
  const SwimEnd({
    required this.lengths,
    required this.full,
    required this.metres,
    required this.dropped,
    required this.truncated,
  });

  final int lengths;
  final int full;
  final num? metres;
  final int dropped;
  final bool truncated;

  @override
  Map<String, Object?> toJson() => {
    'kind': 'end',
    'lengths': lengths,
    'full': full,
    'metres': metres,
    'dropped': dropped,
    'truncated': truncated,
  };
}

/// What the board leaves out (pool, breaths, metres) is null.
SwimLine? parseSwimLine(String line) {
  var m = _swimPosition.firstMatch(line);
  if (m != null) return SwimPosition(position: m[1]!);
  m = _swimPool.firstMatch(line);
  if (m != null) return SwimPool(metres: _optional(m[1]));
  m = _swimLen.firstMatch(line);
  if (m != null) {
    final breaths = m[9];
    return SwimLen(
      n: _int(m, 1),
      set: _int(m, 2),
      start: _num(m, 3),
      secs: _num(m, 4),
      strokes: _int(m, 5),
      full: m[6] == 'full',
      stops: _int(m, 7),
      stroke: m[8]!,
      breaths: breaths == null ? null : int.parse(breaths),
      metres: _optional(m[10]),
    );
  }
  m = _swimEnd.firstMatch(line);
  if (m != null) {
    return SwimEnd(
      lengths: _int(m, 1),
      full: _int(m, 2),
      metres: _optional(m[3]),
      dropped: _int(m, 4),
      truncated: m[5] != null,
    );
  }
  return null;
}

/// The line `swim report` adds about saving the swim.
class SwimSaving {
  const SwimSaving({required this.state, required this.number});

  /// 'saving', 'full' or 'error'.
  final String state;

  /// The report's number while saving, else null.
  final int? number;

  Map<String, Object?> toJson() => {'state': state, 'number': number};
}

SwimSaving? parseSwimSaving(String line) {
  final m = _swimSaving.firstMatch(line);
  if (m == null) return null;
  return m[1] != null
      ? SwimSaving(state: 'saving', number: _int(m, 1))
      : SwimSaving(state: m[2]!, number: null);
}

// ---- version ----
// The board's `version` command (firmware/recording/bringup/src/version_shell.c).

final _version = RegExp(r'^version (\d+)\.(\d+)\.(\d+)$');

class FirmwareVersion {
  const FirmwareVersion({
    required this.major,
    required this.minor,
    required this.patch,
  });

  final int major;
  final int minor;
  final int patch;

  Map<String, Object?> toJson() => {
    'major': major,
    'minor': minor,
    'patch': patch,
  };
}

/// Null for any other line, including the reply of firmware without the command.
FirmwareVersion? parseVersion(String line) {
  final m = _version.firstMatch(line);
  return m == null
      ? null
      : FirmwareVersion(
          major: _int(m, 1),
          minor: _int(m, 2),
          patch: _int(m, 3),
        );
}

/// What a board's details say for a reply line to `version`; null for a line that is not one.
String? firmwareText(String line) {
  if (line == 'version: command not found') return 'Firmware older than 0.0.1';
  final v = parseVersion(line);
  return v == null ? null : 'Firmware ${v.major}.${v.minor}.${v.patch}';
}

// ---- label ----
// The board's `label` command (firmware/recording/bringup/src/label.c).

final _label = RegExp(r'^label: (.+)$');

class BoardLabel {
  const BoardLabel({required this.label});

  /// Null when the board has no label.
  final String? label;

  Map<String, Object?> toJson() => {'label': label};
}

/// A `label: <text>` reply line. Null for an error and for the reply of firmware without the
/// command.
BoardLabel? parseLabel(String line) {
  final text = _label.firstMatch(line)?[1];
  if (text == null ||
      text.startsWith('error, ') ||
      text == 'command not found') {
    return null;
  }
  return BoardLabel(label: text == 'none' ? null : text);
}

// ---- clock, temp and report ----
// Report lines are formatted in firmware/recording/bringup/src/logic/report_lines.c, the others
// in logic/clock_temp_fmt.c.

final _clock = RegExp(r'^clock (\d+|unset)$');
final _clockError = RegExp(r'^clock: (?:error, (.*)|(command not found))$');

/// The reply to `clock`.
sealed class ClockLine {
  const ClockLine();
  Map<String, Object?> toJson();
}

class ClockTime extends ClockLine {
  const ClockTime({required this.unix});

  /// Null when the clock is unset.
  final int? unix;

  @override
  Map<String, Object?> toJson() => {'unix': unix};
}

class ClockError extends ClockLine {
  const ClockError({required this.error});

  final String error;

  @override
  Map<String, Object?> toJson() => {'error': error};
}

ClockLine? parseClockLine(String line) {
  final m = _clock.firstMatch(line);
  if (m != null) return ClockTime(unix: m[1] == 'unset' ? null : _int(m, 1));
  final e = _clockError.firstMatch(line);
  return e == null ? null : ClockError(error: e[1] ?? e[2]!);
}

const _deg = r'(-?\d+\.\d|\?)';
const _sensor = '$_deg C \\(start $_deg, end $_deg\\)';

num? _degrees(String s) => s == '?' ? null : num.parse(s);

final _report = RegExp(
  r'^report (\d+): (time unknown|\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ), (complete|incomplete|in progress), (\d+) lengths, (?:pool unset|(\d+(?:\.\d)?) m)$',
);
final _reportEnd = RegExp(r'^report end (\d+) reports, (?:(\d+) free|full)$');
final _reportTemp = RegExp('^report temp imu $_sensor, chip $_sensor\$');
final _reading = RegExp(
  '^report temp (\\d+): (\\d+\\.\\d) s, imu $_deg C, chip $_deg C\$',
);
final _tempsEnd = RegExp(r'^report temps end (\d+)$');
final _reportDeleted = RegExp(r'^report (\d+) deleted$');
final _reportPool = RegExp(r'^report (\d+) pool (?:unset|(\d+(?:\.\d)?) m)$');
final _reportError = RegExp(r'^report: (?:error, (.*)|(command not found))$');

/// A line of `report list` (also the first of `report show`).
sealed class ReportListLine {
  const ReportListLine();
  Map<String, Object?> toJson();
}

class ReportEntry extends ReportListLine {
  const ReportEntry({
    required this.number,
    required this.time,
    required this.status,
    required this.lengths,
    required this.metres,
  });

  final int number;

  /// UTC as the board writes it; null when the board had no clock.
  final String? time;

  /// 'complete', 'incomplete' or 'in progress'.
  final String status;
  final int lengths;

  /// Null without a pool.
  final num? metres;

  @override
  Map<String, Object?> toJson() => {
    'kind': 'report',
    'number': number,
    'time': time,
    'status': status,
    'lengths': lengths,
    'metres': metres,
  };
}

class ReportListEnd extends ReportListLine {
  const ReportListEnd({
    required this.count,
    required this.free,
    required this.full,
  });

  final int count;
  final int free;
  final bool full;

  @override
  Map<String, Object?> toJson() => {
    'kind': 'end',
    'count': count,
    'free': free,
    'full': full,
  };
}

ReportListLine? parseReportListLine(String line) {
  var m = _report.firstMatch(line);
  if (m != null) {
    return ReportEntry(
      number: _int(m, 1),
      time: m[2] == 'time unknown' ? null : m[2],
      status: m[3]!,
      lengths: _int(m, 4),
      metres: _optional(m[5]),
    );
  }
  m = _reportEnd.firstMatch(line);
  if (m == null) return null;
  return ReportListEnd(
    count: _int(m, 1),
    free: int.parse(m[2] ?? '0'),
    full: m[2] == null,
  );
}

/// One sensor's temperatures over a swim, °C.
class SensorTemps {
  const SensorTemps({
    required this.median,
    required this.start,
    required this.end,
  });

  final num? median;
  final num? start;
  final num? end;

  Map<String, Object?> toJson() => {
    'median': median,
    'start': start,
    'end': end,
  };
}

/// The temperature line of `report show`; a sensor is null when nothing was read.
class ReportTemp {
  const ReportTemp({required this.imu, required this.chip});

  final SensorTemps? imu;
  final SensorTemps? chip;

  Map<String, Object?> toJson() => {
    'imu': imu?.toJson(),
    'chip': chip?.toJson(),
  };
}

ReportTemp? parseReportTempLine(String line) {
  if (line == 'report temp none') {
    return const ReportTemp(imu: null, chip: null);
  }
  final m = _reportTemp.firstMatch(line);
  if (m == null) return null;
  SensorTemps? sensor(int at) => m[at] == '?'
      ? null
      : SensorTemps(
          median: _degrees(m[at]!),
          start: _degrees(m[at + 1]!),
          end: _degrees(m[at + 2]!),
        );
  return ReportTemp(imu: sensor(1), chip: sensor(4));
}

/// A line of `report temps`.
sealed class ReportTempsLine {
  const ReportTempsLine();
  Map<String, Object?> toJson();
}

class TempReading extends ReportTempsLine {
  const TempReading({
    required this.n,
    required this.t,
    required this.imu,
    required this.chip,
  });

  final int n;

  /// Seconds from the recording's start.
  final num t;

  /// Null for a failed sensor, as is [chip].
  final num? imu;
  final num? chip;

  @override
  Map<String, Object?> toJson() => {
    'kind': 'reading',
    'n': n,
    't': t,
    'imu': imu,
    'chip': chip,
  };
}

class TempsEnd extends ReportTempsLine {
  const TempsEnd({required this.count});

  final int count;

  @override
  Map<String, Object?> toJson() => {'kind': 'end', 'count': count};
}

/// Null for any other line, an error among them.
ReportTempsLine? parseReportTempsLine(String line) {
  var m = _reading.firstMatch(line);
  if (m != null) {
    return TempReading(
      n: _int(m, 1),
      t: _num(m, 2),
      imu: _degrees(m[3]!),
      chip: _degrees(m[4]!),
    );
  }
  m = _tempsEnd.firstMatch(line);
  return m == null ? null : TempsEnd(count: _int(m, 1));
}

/// The reply to `report delete` or `report pool`, or any report error.
sealed class ReportReply {
  const ReportReply();
  Map<String, Object?> toJson();
}

class ReportDeleted extends ReportReply {
  const ReportDeleted({required this.number});

  final int number;

  @override
  Map<String, Object?> toJson() => {'kind': 'deleted', 'number': number};
}

class ReportsDeletedAll extends ReportReply {
  const ReportsDeletedAll();

  @override
  Map<String, Object?> toJson() => {'kind': 'deletedAll'};
}

class ReportPoolSet extends ReportReply {
  const ReportPoolSet({required this.number, required this.metres});

  final int number;

  /// Null when the pool was unset.
  final num? metres;

  @override
  Map<String, Object?> toJson() => {
    'kind': 'pool',
    'number': number,
    'metres': metres,
  };
}

class ReportError extends ReportReply {
  const ReportError({required this.reason});

  final String reason;

  @override
  Map<String, Object?> toJson() => {'kind': 'error', 'reason': reason};
}

ReportReply? parseReportReply(String line) {
  if (line == 'report deleted all') return const ReportsDeletedAll();
  var m = _reportDeleted.firstMatch(line);
  if (m != null) return ReportDeleted(number: _int(m, 1));
  m = _reportPool.firstMatch(line);
  if (m != null) {
    return ReportPoolSet(number: _int(m, 1), metres: _optional(m[2]));
  }
  m = _reportError.firstMatch(line);
  return m == null ? null : ReportError(reason: m[1] ?? m[2]!);
}
