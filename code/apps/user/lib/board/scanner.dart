// Finding the boards near the phone, for pairing.

/// A board seen nearby.
class FoundBoard {
  const FoundBoard({required this.name, required this.remoteId});

  /// The Bluetooth name (`XIAO-xxxx`, `SWIM-xxxx`).
  final String name;

  /// The Bluetooth id to connect to.
  final String remoteId;
}

abstract class BoardScanner {
  /// Every board seen since listening began, each time one more is seen. Errors when the phone
  /// cannot look (Bluetooth off, permission refused). Looking stops when the listener cancels.
  Stream<List<FoundBoard>> scan();
}

/// The boards' Bluetooth names start with one of these.
const boardNamePrefixes = ['XIAO-', 'SWIM-'];

bool isBoardName(String name) => boardNamePrefixes.any(name.startsWith);
