// Settings' firmware part: each board's firmware version, and Update for a board whose firmware is
// older than the app's. Nothing is offered unasked.
import 'dart:async';

import 'package:material_ui/material_ui.dart';

import '../app/swim_controller.dart';
import '../board/firmware.dart';
import '../board/protocol.dart';
import '../store/models.dart';
import 'format.dart';

/// An update that gives no progress for this long has stopped.
const _quietLimit = Duration(seconds: 60);

/// A stopped update is waited on this long to let go of the board.
const _letGoLimit = Duration(seconds: 10);

const _failed = 'Update did not finish. Try again.';

enum _Step { looking, notFound, shown, sending, restarting, updated, failed }

class _Board {
  var step = _Step.looking;
  FirmwareVersion? version;

  /// The share of the image sent.
  double progress = 0;

  /// Why the last update did not finish.
  String message = _failed;
}

class FirmwareSection extends StatefulWidget {
  const FirmwareSection({
    super.key = const Key('firmware-section'),
    required this.controller,
    required this.firmware,
  });

  final SwimController controller;
  final AppFirmware firmware;

  @override
  State<FirmwareSection> createState() => _FirmwareSectionState();
}

class _FirmwareSectionState extends State<FirmwareSection> {
  SwimController get _controller => widget.controller;
  FirmwareVersion get _app => widget.firmware.version;
  final _boards = <String, _Board>{};

  /// The boards being updated when last seen, also those begun before this screen opened.
  late var _updating = _controller.updating;

  @override
  void initState() {
    super.initState();
    _controller.addListener(_changed);
    for (final b in _controller.store.boards) {
      if (!_updating.contains(b.name)) _look(b.name);
    }
  }

  @override
  void dispose() {
    _controller.removeListener(_changed);
    super.dispose();
  }

  void _changed() {
    if (!mounted) return;
    final updating = _controller.updating;
    for (final name in _updating.difference(updating)) {
      // an update begun before this screen opened: the board is back
      final step = _of(name).step;
      if (step == _Step.looking || step == _Step.notFound) _look(name);
    }
    _updating = updating;
    setState(() {});
  }

  _Board _of(String name) => _boards.putIfAbsent(name, _Board.new);

  Future<void> _look(String name) async {
    final v = await _controller.firmwareVersion(name);
    if (!mounted) return;
    setState(() {
      final board = _of(name);
      board.version = v;
      board.step = v == null ? _Step.notFound : _Step.shown;
    });
  }

  Future<void> _update(PairedBoard b) async {
    final yes = await showDialog<bool>(
      context: context,
      builder: (context) => AlertDialog(
        title: Text('Update ${boardName(b)}?'),
        content: const Text('Keep the board close. This takes about a minute.'),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(context, false),
            child: const Text('Cancel'),
          ),
          TextButton(
            onPressed: () => Navigator.pop(context, true),
            child: const Text('Update'),
          ),
        ],
      ),
    );
    if (yes != true || !mounted) return;
    final board = _of(b.name);
    void show(void Function() change) {
      if (mounted) setState(change);
    }

    show(() {
      board.step = _Step.sending;
      board.progress = 0;
    });
    try {
      final image = await widget.firmware.image();
      final back = await _controller.updateFirmware(
        b.name,
        want: _app,
        upload: (remoteId) async {
          final updater = widget.firmware.updater;
          try {
            await _send(
              updater.update(remoteId, image),
              (p) => show(() => board.progress = p),
            );
          } on Object {
            // the board stays held until the update has let go of it
            await _within(updater.released(remoteId), _letGoLimit);
            rethrow;
          }
          show(() => board.step = _Step.restarting);
        },
      );
      show(() {
        if (back != null) board.version = back;
        if (back != null && sameVersion(back, _app)) {
          board.step = _Step.updated;
        } else {
          board.step = _Step.failed;
          board.message = _failed;
        }
      });
    } on UpdateRefused catch (e) {
      show(() {
        board.step = _Step.failed;
        board.message = e.reason == 'recording'
            ? 'The board is recording. Update it after the swim.'
            : _failed;
      });
    } on Object {
      // also when the board was not found: MCUboot still runs the old firmware
      show(() {
        board.step = _Step.failed;
        board.message = _failed;
      });
    }
  }

  /* Completes when [future] does, or after [limit]. */
  Future<void> _within(Future<void> future, Duration limit) {
    final done = Completer<void>();
    final timer = Timer(limit, done.complete);
    future.whenComplete(() {
      timer.cancel();
      if (!done.isCompleted) done.complete();
    }).ignore();
    return done.future;
  }

  /* Completes when the update is done, errors when it failed or went quiet. Does not wait for
     a stopped update to be cancelled, so that nothing is left spinning. */
  Future<void> _send(Stream<double> update, void Function(double) progress) {
    final done = Completer<void>();
    Timer? quiet;
    late final StreamSubscription<double> sub;
    void fail(Object e, [StackTrace? s]) {
      quiet?.cancel();
      if (!done.isCompleted) done.completeError(e, s);
    }

    void arm() {
      quiet?.cancel();
      quiet = Timer(_quietLimit, () {
        unawaited(sub.cancel());
        fail(TimeoutException('no progress', _quietLimit));
      });
    }

    sub = update.listen(
      (p) {
        arm();
        progress(p);
      },
      onError: fail,
      onDone: () {
        quiet?.cancel();
        if (!done.isCompleted) done.complete();
      },
      cancelOnError: true,
    );
    arm();
    return done.future;
  }

  @override
  Widget build(BuildContext context) => Column(
    children: [for (final b in _controller.store.boards) _tile(b, _of(b.name))],
  );

  Widget _tile(PairedBoard b, _Board board) {
    final v = board.version;
    final elsewhere =
        _controller.updating.contains(b.name) &&
        (board.step == _Step.looking || board.step == _Step.notFound);
    final busy =
        elsewhere ||
        board.step == _Step.sending ||
        board.step == _Step.restarting;
    final offer =
        v != null &&
        needsUpdate(v, _app) &&
        !busy &&
        board.step != _Step.updated &&
        !_controller.swimming &&
        !_controller.stopping;
    final Widget subtitle = elsewhere
        ? _progress('Updating', null)
        : switch (board.step) {
            _Step.looking => const Text('Looking for the board'),
            _Step.notFound => const Text('Not found'),
            _Step.shown => Text(firmwareLabel(v!)),
            _Step.sending => _progress('Updating', board.progress),
            _Step.restarting => _progress('Restarting the board', null),
            _Step.updated => Text('Updated to ${versionText(_app)}'),
            _Step.failed => Text(board.message),
          };
    return ListTile(
      title: Text(boardName(b)),
      subtitle: subtitle,
      trailing: offer
          ? TextButton(onPressed: () => _update(b), child: const Text('Update'))
          : null,
    );
  }

  Widget _progress(String text, double? value) => Column(
    crossAxisAlignment: CrossAxisAlignment.start,
    children: [
      Text(text),
      const SizedBox(height: 8),
      LinearProgressIndicator(value: value),
    ],
  );
}
