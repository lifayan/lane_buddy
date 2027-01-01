// Pairing: the boards near the phone that are not paired yet. Looking for them is when the
// phone asks for the nearby-devices permissions (Android 12 and later).
import 'dart:async';

import 'package:material_ui/material_ui.dart';

import '../app/swim_controller.dart';
import '../board/scanner.dart';
import '../store/models.dart';

class PairScreen extends StatefulWidget {
  const PairScreen({
    super.key,
    required this.controller,
    required this.scanner,
  });

  final SwimController controller;
  final BoardScanner scanner;

  @override
  State<PairScreen> createState() => _PairScreenState();
}

class _PairScreenState extends State<PairScreen> {
  StreamSubscription<List<FoundBoard>>? _scan;
  var _found = <FoundBoard>[];
  var _failed = false;

  @override
  void initState() {
    super.initState();
    _look();
  }

  /* Looks again once the last look has stopped: the phone has one scan at a time. */
  Future<void> _look() async {
    final last = _scan;
    _scan = null;
    setState(() => _failed = false);
    await last?.cancel();
    if (!mounted) return;
    _scan = widget.scanner.scan().listen(
      (found) => setState(() => _found = found),
      onError: (Object _) {
        if (mounted) setState(() => _failed = true);
      },
    );
  }

  @override
  void dispose() {
    _scan?.cancel();
    super.dispose();
  }

  void _pair(FoundBoard b) {
    final controller = widget.controller;
    controller.store.addBoard(PairedBoard(name: b.name, remoteId: b.remoteId));
    // its clock, settings and reports
    controller.sync(b.name);
    Navigator.of(context).pop();
  }

  @override
  Widget build(BuildContext context) {
    final paired = {for (final b in widget.controller.store.boards) b.name};
    final offered = _found.where((b) => !paired.contains(b.name)).toList();
    final text = Theme.of(context).textTheme;

    return Scaffold(
      appBar: AppBar(title: const Text('Pair a board')),
      body: ListView(
        padding: const EdgeInsets.all(16),
        children: [
          if (_failed) ...[
            Text(
              'Could not look for boards. Turn on Bluetooth and allow '
              'LaneBuddy to find nearby devices.',
              style: text.bodyLarge,
            ),
            Align(
              alignment: Alignment.centerLeft,
              child: TextButton(
                onPressed: _look,
                child: const Text('Try again'),
              ),
            ),
          ] else ...[
            Text(
              'Switch the board on and hold it near the phone.',
              style: text.bodyLarge,
            ),
            const SizedBox(height: 16),
            const LinearProgressIndicator(),
          ],
          const SizedBox(height: 8),
          for (final b in offered)
            ListTile(
              contentPadding: EdgeInsets.zero,
              leading: const Icon(Icons.watch),
              title: Text(b.name),
              onTap: () => _pair(b),
            ),
        ],
      ),
    );
  }
}
