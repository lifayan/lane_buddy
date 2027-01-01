// Home: the boards, Start swim, the latest swim and the history.
import 'package:material_ui/material_ui.dart';

import '../app/swim_controller.dart';
import '../board/firmware.dart';
import '../board/scanner.dart';
import '../report/summary.dart';
import '../store/models.dart';
import '../store/swim_store.dart';
import 'format.dart';
import 'pair_screen.dart';
import 'report_screen.dart';
import 'settings_screen.dart';

/// Syncs every paired board; completes when all have been tried.
Future<void> syncAll(SwimController controller) => Future.wait([
  for (final b in controller.store.boards) controller.sync(b.name),
]);

class HomeScreen extends StatefulWidget {
  const HomeScreen({
    super.key,
    required this.controller,
    required this.scanner,
    required this.firmware,
    required this.starting,
    required this.onStart,
  });

  final SwimController controller;
  final BoardScanner scanner;
  final AppFirmware firmware;

  /// Start was pressed and the boards have not all answered.
  final bool starting;
  final VoidCallback onStart;

  @override
  State<HomeScreen> createState() => _HomeScreenState();
}

class _HomeScreenState extends State<HomeScreen> {
  SwimController get _controller => widget.controller;

  Future<void> _push(Widget screen) async {
    await Navigator.of(context).push(MaterialPageRoute(builder: (_) => screen));
    // boards and settings may have changed
    if (mounted) setState(() {});
  }

  @override
  Widget build(BuildContext context) {
    final store = _controller.store;
    final boards = store.boards;
    final states = _controller.boardStates;
    final swims = store.swims;
    final now = DateTime.now();
    final canStart =
        boards.isNotEmpty && !_controller.stopping && !widget.starting;

    return Scaffold(
      appBar: AppBar(
        title: const Text('LaneBuddy'),
        actions: [
          IconButton(
            icon: const Icon(Icons.settings),
            tooltip: 'Settings',
            onPressed: () => _push(
              SettingsScreen(
                controller: _controller,
                scanner: widget.scanner,
                firmware: widget.firmware,
              ),
            ),
          ),
        ],
      ),
      body: RefreshIndicator(
        onRefresh: () => syncAll(_controller),
        child: ListView(
          padding: const EdgeInsets.all(16),
          children: [
            if (boards.isEmpty)
              Align(
                alignment: Alignment.centerLeft,
                child: TextButton(
                  onPressed: () => _push(
                    PairScreen(
                      controller: _controller,
                      scanner: widget.scanner,
                    ),
                  ),
                  child: const Text('Pair a board'),
                ),
              )
            else
              Wrap(
                spacing: 8,
                runSpacing: 8,
                children: [
                  for (final b in boards)
                    _BoardChip(
                      name: boardName(b),
                      inRange: states[b.name] == BoardState.inRange,
                    ),
                ],
              ),
            const SizedBox(height: 16),
            SizedBox(
              height: 56,
              child: FilledButton(
                onPressed: canStart ? widget.onStart : null,
                child: const Text('Start swim'),
              ),
            ),
            if (swims.isNotEmpty) ...[
              const SizedBox(height: 24),
              _LatestSwim(
                swim: swims.first,
                now: now,
                onTap: () => _push(
                  ReportScreen(swims.first.id, controller: _controller),
                ),
              ),
            ],
            if (swims.length > 1) ...[
              const SizedBox(height: 24),
              Text('History', style: Theme.of(context).textTheme.titleMedium),
              for (final swim in swims.skip(1))
                ListTile(
                  contentPadding: EdgeInsets.zero,
                  title: Text(
                    swim.startedAt == null
                        ? 'No date'
                        : dayText(swim.startedAt!, now),
                  ),
                  trailing: Text(
                    _distance(SwimStore.best(swim)),
                    style: Theme.of(context).textTheme.bodyLarge,
                  ),
                  onTap: () =>
                      _push(ReportScreen(swim.id, controller: _controller)),
                ),
            ],
          ],
        ),
      ),
    );
  }
}

class _BoardChip extends StatelessWidget {
  const _BoardChip({required this.name, required this.inRange});

  final String name;
  final bool inRange;

  @override
  Widget build(BuildContext context) {
    final colors = Theme.of(context).colorScheme;
    return Chip(
      avatar: Icon(
        inRange ? Icons.circle : Icons.circle_outlined,
        size: 12,
        color: inRange ? colors.primary : colors.outline,
      ),
      label: Text(name),
      backgroundColor: inRange ? colors.primaryContainer : null,
    );
  }
}

ReportSummary? _summary(Swim swim) {
  final best = SwimStore.best(swim);
  return best == null
      ? null
      : reportSummary(best.report, start: swim.startedAt);
}

String _tile(ReportSummary s, String key) =>
    s.tiles.firstWhere((t) => t.key == key).value;

const _unknown = '—';

String _distance(StoredReport? best) {
  if (best == null) return _unknown;
  final value = _tile(reportSummary(best.report), 'distance');
  return value == _unknown
      ? value
      : distanceText('$value m', best.report.position);
}

class _LatestSwim extends StatelessWidget {
  const _LatestSwim({
    required this.swim,
    required this.now,
    required this.onTap,
  });

  final Swim swim;
  final DateTime now;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final text = Theme.of(context).textTheme;
    final summary = _summary(swim);
    final position = SwimStore.best(swim)?.report.position;
    final pool = summary == null ? _unknown : _tile(summary, 'pool');
    final title = [
      'Latest swim',
      if (swim.startedAt != null) whenText(swim.startedAt!, now),
      if (pool != _unknown) '$pool m',
    ].join(' · ');

    return Card(
      margin: EdgeInsets.zero,
      child: InkWell(
        onTap: onTap,
        child: Padding(
          padding: const EdgeInsets.all(16),
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Text(title, style: text.titleSmall),
              const SizedBox(height: 8),
              if (summary == null)
                Text("Waiting for the boards' reports", style: text.bodyMedium)
              else
                ..._numbers(summary, position!, text),
            ],
          ),
        ),
      ),
    );
  }

  List<Widget> _numbers(ReportSummary s, String position, TextTheme text) {
    final distance = _tile(s, 'distance');
    var elapsed = _tile(s, 'elapsed');
    if (elapsed.startsWith('0:')) elapsed = elapsed.substring(2);
    final lengths = int.parse(_tile(s, 'lengths'));
    final pace = _tile(s, 'pace');
    final second = [
      '$lengths ${lengths == 1 ? 'length' : 'lengths'}',
      if (pace != _unknown)
        distanceText(
          '${pace.replaceAll("'", ':').replaceAll('"', '')} /100 m',
          position,
        ),
    ].join(' · ');
    return [
      Row(
        children: [
          Text(
            distance == _unknown
                ? distance
                : distanceText('$distance m', position),
            style: text.headlineMedium,
          ),
          const Spacer(),
          Text(elapsed, style: text.headlineMedium),
        ],
      ),
      const SizedBox(height: 4),
      Text(second, style: text.bodyMedium),
    ];
  }
}
