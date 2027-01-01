// A swim's report, as Apple's Fitness app shows a pool swim: the strokes and time span, the
// numbers in two columns, and the first sets; the lengths are behind "Show more". One board's
// report at a time, the best one first.
import 'dart:async';

import 'package:material_ui/material_ui.dart';

import '../app/swim_controller.dart';
import '../report/csv.dart';
import '../report/sets.dart';
import '../report/summary.dart';
import '../store/models.dart';
import '../store/swim_store.dart';
import 'format.dart';
import 'lengths_screen.dart';
import 'pool_dialog.dart';
import 'share.dart';
import 'theme.dart';

/// How many sets the card shows.
const _setsShown = 3;

enum ReportMenu { pool, delete }

class ReportScreen extends StatefulWidget {
  const ReportScreen(
    this.swimId, {
    super.key = const Key('report'),
    required this.controller,
    this.share = shareCsv,
  });

  final String swimId;
  final SwimController controller;
  final ShareCsv share;

  @override
  State<ReportScreen> createState() => _ReportScreenState();
}

class _ReportScreenState extends State<ReportScreen> {
  SwimController get _controller => widget.controller;

  /// The board picked with a chip; null to follow the best.
  String? _board;

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: _controller,
    builder: (context, _) {
      final swim = _controller.store.swims
          .where((s) => s.id == widget.swimId)
          .firstOrNull;
      // deleted: the screen is on its way out
      if (swim == null) return Scaffold(appBar: AppBar());
      final stored =
          swim.reports.where((r) => r.board == _board).firstOrNull ??
          SwimStore.best(swim);
      return Scaffold(
        appBar: AppBar(
          title: Text(swimDateText(swim.startedAt, DateTime.now())),
          actions: [
            Builder(
              builder: (context) => IconButton(
                icon: const Icon(Icons.share),
                tooltip: 'Share',
                onPressed: stored == null
                    ? null
                    : () => _share(context, stored),
              ),
            ),
            PopupMenuButton<ReportMenu>(
              onSelected: (item) => switch (item) {
                ReportMenu.pool => _correctPool(swim, stored),
                ReportMenu.delete => _delete(),
              },
              itemBuilder: (_) => const [
                PopupMenuItem(
                  value: ReportMenu.pool,
                  child: Text('Correct pool length'),
                ),
                PopupMenuItem(
                  value: ReportMenu.delete,
                  child: Text('Delete swim'),
                ),
              ],
            ),
          ],
        ),
        body: stored == null
            ? const Center(child: Text('Waiting for the boards'))
            : SingleChildScrollView(
                padding: const EdgeInsets.all(16),
                child: _report(swim, stored),
              ),
      );
    },
  );

  Widget _report(Swim swim, StoredReport stored) {
    final report = stored.report;
    final summary = reportSummary(
      report,
      start: report.time ?? swim.startedAt,
      water: waterTemp(collectReportTemps(stored.tempLines), report.lengths),
    );
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        Wrap(
          spacing: 8,
          runSpacing: 8,
          children: [
            for (final r in swim.reports)
              ChoiceChip(
                label: Text(shownName(_controller.store.boards, r.board)),
                selected: r.board == stored.board,
                onSelected: (_) => setState(() => _board = r.board),
              ),
          ],
        ),
        const SizedBox(height: 16),
        _TopBlock(position: report.position, summary: summary),
        const SizedBox(height: 16),
        if (report.position == 'head') ...[
          const Text(headNote),
          const SizedBox(height: 16),
        ],
        for (var i = 0; i < summary.tiles.length; i += 2)
          Padding(
            padding: const EdgeInsets.only(bottom: 16),
            child: Row(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Expanded(child: _TileView(summary.tiles[i], report.position)),
                const SizedBox(width: 16),
                Expanded(
                  child: i + 1 < summary.tiles.length
                      ? _TileView(summary.tiles[i + 1], report.position)
                      : const SizedBox.shrink(),
                ),
              ],
            ),
          ),
        // no lengths, no sets: nothing to show more of either
        if (report.lengths.isNotEmpty)
          _SetsCard(
            sets: swimSets(report.lengths, report.pool),
            position: report.position,
            onMore: () => Navigator.of(context).push(
              MaterialPageRoute(
                builder: (_) => LengthsScreen(
                  widget.swimId,
                  board: stored.board,
                  controller: _controller,
                ),
              ),
            ),
          ),
      ],
    );
  }

  Future<void> _share(BuildContext button, StoredReport stored) async {
    final box = button.findRenderObject() as RenderBox;
    final origin = box.localToGlobal(Offset.zero) & box.size;
    final report = stored.report;
    final label = _controller.store.boards
        .where((b) => b.name == stored.board)
        .firstOrNull
        ?.label;
    try {
      await widget.share(
        reportFileName(stored.board, label, saved: report),
        reportCsv(
          (
            position: report.position,
            pool: report.pool,
            lengths: report.lengths,
            end: report.end,
          ),
          saved: report,
          readings: collectReportTemps(stored.tempLines),
        ),
        origin,
      );
    } on Exception {
      if (!mounted) return;
      ScaffoldMessenger.of(context).showSnackBar(
        const SnackBar(content: Text('The report could not be shared')),
      );
    }
  }

  Future<void> _correctPool(Swim swim, StoredReport? stored) async {
    final result = await showDialog<({double? metres})>(
      context: context,
      builder: (_) => PoolDialog(
        title: 'Correct pool length',
        current: stored == null ? swim.pool : stored.report.pool,
      ),
    );
    if (result == null) return;
    // shown at once; the boards are told as they are reached
    unawaited(_controller.correctPool(widget.swimId, result.metres));
  }

  Future<void> _delete() async {
    final yes = await showDialog<bool>(
      context: context,
      builder: (context) => AlertDialog(
        content: const Text('Delete this swim from the phone and its boards?'),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(context, false),
            child: const Text('Cancel'),
          ),
          TextButton(
            onPressed: () => Navigator.pop(context, true),
            child: const Text('Delete'),
          ),
        ],
      ),
    );
    if (yes != true || !mounted) return;
    unawaited(_controller.deleteSwim(widget.swimId));
    Navigator.of(context).pop();
  }
}

class _TopBlock extends StatelessWidget {
  const _TopBlock({required this.position, required this.summary});

  /// 'wrist', 'head' or '?'.
  final String position;
  final ReportSummary summary;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    final span = summary.span;
    return Row(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        CircleAvatar(
          radius: 28,
          backgroundColor: theme.colorScheme.primaryContainer,
          child: Icon(Icons.pool, color: theme.colorScheme.onPrimaryContainer),
        ),
        const SizedBox(width: 16),
        Expanded(
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Text(
                position == '?' ? 'Pool swim' : 'Pool swim · $position',
                style: theme.textTheme.titleMedium,
              ),
              for (final s in summary.strokes)
                Text(
                  s.metres == null
                      ? s.name
                      : '${s.name} (${distanceText('${metresText(s.metres!)} m', position)})',
                ),
              if (span != null)
                Text(
                  '${span.from} – ${span.to}',
                  style: theme.textTheme.bodySmall,
                ),
            ],
          ),
        ),
      ],
    );
  }
}

class _TileView extends StatelessWidget {
  _TileView(this.tile, this.position)
    : super(key: ValueKey('tile-${tile.key}'));

  final Tile tile;
  final String position;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    final color = tileColor(theme, tile.key);
    // "500 M", but 1'58"/100m
    final space = tile.unit.startsWith('/100') ? '' : ' ';
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        Text(tile.label, style: theme.textTheme.bodyMedium),
        Text.rich(
          TextSpan(
            // an unknown value has no unit, and nothing to mark; the pace is
            // worked out from the distance
            text:
                (tile.key == 'distance' || tile.key == 'pace') &&
                    tile.unit.isNotEmpty
                ? distanceText(tile.value, position)
                : tile.value,
            style: theme.textTheme.headlineMedium?.copyWith(color: color),
            children: [
              if (tile.unit.isNotEmpty)
                TextSpan(
                  text: '$space${tile.unit}',
                  style: theme.textTheme.titleSmall?.copyWith(color: color),
                ),
            ],
          ),
        ),
        if (tile.sub != null) Text(tile.sub!, style: theme.textTheme.bodySmall),
      ],
    );
  }
}

class _SetsCard extends StatelessWidget {
  const _SetsCard({
    required this.sets,
    required this.position,
    required this.onMore,
  });

  final List<SetRow> sets;
  final String position;
  final VoidCallback onMore;

  @override
  Widget build(BuildContext context) {
    final text = Theme.of(context).textTheme;
    final shown = sets.take(_setsShown).toList();
    return Card(
      margin: EdgeInsets.zero,
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            Text('Sets', style: text.titleMedium),
            for (var i = 0; i < shown.length; i++) ...[
              // between the sets only
              if (i > 0 && shown[i - 1].rest != null)
                Padding(
                  padding: const EdgeInsets.only(top: 8),
                  child: Text(
                    'Rest ${shown[i - 1].rest!.text}',
                    style: text.bodySmall,
                  ),
                ),
              Padding(
                key: ValueKey('set-${shown[i].number}'),
                padding: const EdgeInsets.only(top: 8),
                child: Row(
                  children: [
                    Expanded(child: Text(shown[i].strokes.join(', '))),
                    const SizedBox(width: 8),
                    Text(
                      [
                        if (shown[i].metres != null)
                          distanceText(
                            '${metresText(shown[i].metres!)} m',
                            position,
                          ),
                        durationText(shown[i].seconds),
                      ].join(' · '),
                    ),
                  ],
                ),
              ),
            ],
            Align(
              alignment: Alignment.centerLeft,
              child: TextButton(
                onPressed: onMore,
                child: const Text('Show more'),
              ),
            ),
          ],
        ),
      ),
    );
  }
}
