// Every length of one board's report, set by set, with the rests between the sets.
import 'package:material_ui/material_ui.dart';

import '../app/swim_controller.dart';
import '../board/protocol.dart';
import '../report/summary.dart';
import 'format.dart';

class LengthsScreen extends StatelessWidget {
  const LengthsScreen(
    this.swimId, {
    super.key,
    required this.board,
    required this.controller,
  });

  final String swimId;
  final String board;
  final SwimController controller;

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: controller,
    builder: (context, _) {
      final stored = controller.store.swims
          .where((s) => s.id == swimId)
          .firstOrNull
          ?.reports
          .where((r) => r.board == board)
          .firstOrNull;
      return Scaffold(
        appBar: AppBar(title: const Text('Lengths')),
        body: ListView(
          padding: const EdgeInsets.all(16),
          children: [
            if (stored?.report.position == 'head')
              const Padding(
                padding: EdgeInsets.only(bottom: 16),
                child: Text(headNote),
              ),
            if (stored != null) ..._rows(context, stored.report.lengths),
          ],
        ),
      );
    },
  );

  List<Widget> _rows(BuildContext context, List<SwimLen> lengths) {
    final text = Theme.of(context).textTheme;
    final rests = {for (final r in reportRests(lengths)) r.afterLength: r};
    return [
      DefaultTextStyle.merge(
        style: text.labelLarge,
        child: const _Row('#', 'Stroke', 'Time', 'Strokes', 'Full'),
      ),
      const Divider(),
      for (var i = 0; i < lengths.length; i++) ...[
        if (i == 0 || lengths[i - 1].set != lengths[i].set)
          Padding(
            padding: const EdgeInsets.only(top: 8, bottom: 4),
            child: Text('Set ${lengths[i].set}', style: text.titleSmall),
          ),
        _Row(
          key: ValueKey('length-${lengths[i].n}'),
          '${lengths[i].n}',
          // the board's words are lower case; "?" is never shown
          strokeList([lengths[i]]).single.name,
          '${lengths[i].secs.toStringAsFixed(1)} s',
          '${lengths[i].strokes}',
          lengths[i].full ? 'full' : 'partial',
        ),
        if (rests[lengths[i].n] case final rest?)
          Padding(
            padding: const EdgeInsets.only(top: 8),
            child: Text('Rest ${rest.text}', style: text.bodySmall),
          ),
      ],
    ];
  }
}

class _Row extends StatelessWidget {
  const _Row(
    this.n,
    this.stroke,
    this.time,
    this.strokes,
    this.full, {
    super.key,
  });

  final String n;
  final String stroke;
  final String time;
  final String strokes;
  final String full;

  @override
  Widget build(BuildContext context) => Padding(
    padding: const EdgeInsets.symmetric(vertical: 4),
    child: Row(
      children: [
        Expanded(flex: 2, child: Text(n)),
        Expanded(flex: 6, child: Text(stroke)),
        Expanded(flex: 4, child: Text(time)),
        Expanded(flex: 3, child: Text(strokes)),
        Expanded(flex: 3, child: Text(full)),
      ],
    ),
  );
}
