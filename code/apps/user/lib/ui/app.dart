// The app: home, or Swimming while a swim is in progress (also after a relaunch). The boards are
// synced when the app opens or comes back, after pairing, and on a pull on home; the controller
// never syncs by itself.
import 'dart:async';

import 'package:material_ui/material_ui.dart';

import '../app/swim_controller.dart';
import '../board/firmware.dart';
import '../board/scanner.dart';
import 'format.dart';
import 'full_board_sheet.dart';
import 'home_screen.dart';
import 'swimming_screen.dart';
import 'theme.dart';

class LaneBuddyApp extends StatefulWidget {
  const LaneBuddyApp({
    super.key,
    required this.controller,
    required this.scanner,
    required this.firmware,
  });

  final SwimController controller;
  final BoardScanner scanner;
  final AppFirmware firmware;

  @override
  State<LaneBuddyApp> createState() => _LaneBuddyAppState();
}

class _LaneBuddyAppState extends State<LaneBuddyApp>
    with WidgetsBindingObserver {
  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    syncAll(widget.controller);
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    super.dispose();
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state == AppLifecycleState.resumed) syncAll(widget.controller);
  }

  @override
  Widget build(BuildContext context) => MaterialApp(
    title: 'LaneBuddy',
    theme: lightTheme,
    darkTheme: darkTheme,
    home: _Root(
      controller: widget.controller,
      scanner: widget.scanner,
      firmware: widget.firmware,
    ),
  );
}

class _Root extends StatefulWidget {
  const _Root({
    required this.controller,
    required this.scanner,
    required this.firmware,
  });

  final SwimController controller;
  final BoardScanner scanner;
  final AppFirmware firmware;

  @override
  State<_Root> createState() => _RootState();
}

class _RootState extends State<_Root> {
  SwimController get _controller => widget.controller;

  /// Stop was pressed: home at once, while the boards are told.
  var _leaving = false;
  var _starting = false;

  /// The boards' states when last seen, to sync a board as it comes into range.
  late var _states = _controller.boardStates;

  @override
  void initState() {
    super.initState();
    _controller.addListener(_changed);
  }

  @override
  void dispose() {
    _controller.removeListener(_changed);
    super.dispose();
  }

  void _changed() {
    if (!_controller.swimming) _leaving = false;
    final states = _controller.boardStates;
    for (final MapEntry(key: name, value: state) in states.entries) {
      // e.g. Start reached a board that was away: its reports and deletes need not wait
      if (state == BoardState.inRange && _states[name] != BoardState.inRange) {
        _controller.sync(name);
      }
    }
    _states = states;
    setState(() {});
  }

  @override
  Widget build(BuildContext context) {
    if (_controller.swimming && !_leaving) {
      return SwimmingScreen(onStop: _stop);
    }
    return HomeScreen(
      controller: _controller,
      scanner: widget.scanner,
      firmware: widget.firmware,
      starting: _starting,
      onStart: _start,
    );
  }

  void _stop() {
    setState(() => _leaving = true);
    _controller.stopSwim().catchError((Object _) {
      // the swim is still in progress: offer Stop again
      if (mounted) setState(() => _leaving = false);
    });
  }

  Future<void> _start() async {
    setState(() => _starting = true);
    try {
      var outcome = await _controller.startSwim();
      while (mounted) {
        _tell(outcome);
        final again = <String>{};
        for (final board in outcome.full) {
          if (!mounted) return;
          final choice = await showFullBoardSheet(
            context,
            controller: _controller,
            board: board,
          );
          if (choice == FullBoardChoice.swimWith) again.add(board);
        }
        if (again.isEmpty || !mounted) return;
        outcome = await _controller.startSwim(
          skip: {
            for (final b in _controller.store.boards)
              if (!again.contains(b.name)) b.name,
          },
        );
      }
    } finally {
      if (mounted) setState(() => _starting = false);
    }
  }

  /* Says once what did not start. */
  void _tell(StartOutcome outcome) {
    final boards = _controller.store.boards;
    String names(Iterable<String> of) =>
        joinNames([for (final n in of) shownName(boards, n)]);
    final lines = <String>[
      if (outcome.stopping) 'The last swim is still being stopped. Try again.',
      if (outcome.notFound.isNotEmpty)
        outcome.started.isEmpty
            ? '${names(outcome.notFound)} not found'
            : '${names(outcome.notFound)} not found: '
                  'swimming with ${names(outcome.started)}',
      for (final board in outcome.failed.keys)
        '${shownName(boards, board)} did not start',
    ];
    if (lines.isEmpty) return;
    ScaffoldMessenger.of(context).showSnackBar(
      SnackBar(
        content: Text(lines.join('\n')),
        duration: const Duration(seconds: 6),
      ),
    );
  }
}
