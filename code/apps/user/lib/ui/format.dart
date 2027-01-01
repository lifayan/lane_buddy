// Texts the screens share: board names, dates, lists of names.
import '../store/models.dart';

/// Shown with the report of a board worn on the head.
const headNote =
    'Worn on the head: lengths and distance are estimates for now.';

/// A distance, or the pace worked out from it, marked "≈" when it is from a board worn on the head: head lap counting is not
/// tuned yet. [position]: the report's, 'wrist', 'head' or '?'.
String distanceText(String distance, String position) =>
    position == 'head' ? '≈ $distance' : distance;

/// The board's label when it has one, else its Bluetooth name.
String boardName(PairedBoard b) => b.label ?? b.name;

/// The name to show for a board known by its Bluetooth name.
String shownName(List<PairedBoard> boards, String name) => boardName(
  boards.firstWhere(
    (b) => b.name == name,
    orElse: () => PairedBoard(name: name, remoteId: ''),
  ),
);

/// "A", "A and B", "A, B and C".
String joinNames(List<String> names) => names.length < 2
    ? names.join()
    : '${names.sublist(0, names.length - 1).join(', ')} and ${names.last}';

const _months = [
  'Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', //
  'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec',
];

String _two(int n) => '$n'.padLeft(2, '0');

const _weekdays = ['Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat', 'Sun'];

/// "Fri, 1 Jan", with the year when it is not this year's; "No date" without a time.
String swimDateText(DateTime? at, DateTime now) => at == null
    ? 'No date'
    : '${_weekdays[at.toLocal().weekday - 1]}, ${dayText(at, now)}';

/// "28 Dec", with the year when it is not this year's.
String dayText(DateTime at, DateTime now) {
  final local = at.toLocal();
  final day = '${local.day} ${_months[local.month - 1]}';
  return local.year == now.year ? day : '$day ${local.year}';
}

/// "today 18:05", "yesterday 07:30", "28 Dec 18:05".
String whenText(DateTime at, DateTime now) {
  final local = at.toLocal();
  final today = DateTime(now.year, now.month, now.day);
  final day = DateTime(local.year, local.month, local.day);
  final clock = '${_two(local.hour)}:${_two(local.minute)}';
  final days = today.difference(day).inHours ~/ 24;
  if (days == 0) return 'today $clock';
  if (days == 1) return 'yesterday $clock';
  return '${dayText(at, now)} $clock';
}

/// M:SS under an hour, H:MM:SS from an hour.
String durationText(num seconds) {
  final s = seconds.round();
  final mmss = '${_two(s ~/ 60 % 60)}:${_two(s % 60)}';
  return s >= 3600 ? '${s ~/ 3600}:$mmss' : '${s ~/ 60}:${_two(s % 60)}';
}
