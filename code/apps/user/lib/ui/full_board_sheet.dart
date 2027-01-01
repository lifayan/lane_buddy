// A board whose recording storage is full: never overwritten. The swimmer deletes some of its
// recordings and swims with it, or starts without it.
import 'package:material_ui/material_ui.dart';

import '../app/swim_controller.dart';
import '../board/board_client.dart';
import '../board/protocol.dart';
import 'format.dart';

enum FullBoardChoice { swimWith, without }

/// Null when the sheet was dismissed: the swim goes on without the board.
Future<FullBoardChoice?> showFullBoardSheet(
  BuildContext context, {
  required SwimController controller,
  required String board,
}) => showModalBottomSheet<FullBoardChoice>(
  context: context,
  isScrollControlled: true,
  showDragHandle: true,
  builder: (_) => FullBoardSheet(controller: controller, board: board),
);

class FullBoardSheet extends StatefulWidget {
  const FullBoardSheet({
    super.key,
    required this.controller,
    required this.board,
  });

  final SwimController controller;

  /// Its Bluetooth name.
  final String board;

  @override
  State<FullBoardSheet> createState() => _FullBoardSheetState();
}

class _FullBoardSheetState extends State<FullBoardSheet> {
  List<RecItem>? _items;
  String? _problem;
  var _deleted = 0;
  var _busy = false;

  String get _name => shownName(widget.controller.store.boards, widget.board);

  @override
  void initState() {
    super.initState();
    _load();
  }

  Future<void> _load() async {
    setState(() {
      _busy = true;
      _problem = null;
    });
    try {
      final items = await widget.controller.recordings(widget.board);
      if (mounted) setState(() => _items = items);
    } on BoardError {
      if (mounted) {
        setState(
          () => _problem =
              "$_name can't list its recordings. "
              'Update its firmware in Settings.',
        );
      }
    } on Object {
      // the link lost, no answer, or not found
      if (mounted) {
        setState(() => _problem = 'Lost $_name. Bring it close and try again.');
      }
    } finally {
      if (mounted) setState(() => _busy = false);
    }
  }

  Future<void> _delete(RecItem item) async {
    setState(() => _busy = true);
    try {
      await widget.controller.eraseRecording(widget.board, item.number);
      _deleted++;
    } on Object {
      // the list below says what is left
    }
    if (mounted) await _load();
  }

  @override
  Widget build(BuildContext context) {
    final text = Theme.of(context).textTheme;
    final items = _items;
    return SafeArea(
      child: ConstrainedBox(
        constraints: BoxConstraints(
          maxHeight: MediaQuery.sizeOf(context).height * 0.8,
        ),
        child: Padding(
          padding: const EdgeInsets.fromLTRB(16, 0, 16, 16),
          child: Column(
            mainAxisSize: MainAxisSize.min,
            crossAxisAlignment: CrossAxisAlignment.stretch,
            children: [
              Text(
                '$_name is full. Delete some old recordings to swim with it.',
                style: text.titleMedium,
              ),
              const SizedBox(height: 8),
              if (_problem != null) ...[
                Text(_problem!, style: text.bodyMedium),
                Align(
                  alignment: Alignment.centerLeft,
                  child: TextButton(
                    onPressed: _busy ? null : _load,
                    child: const Text('Try again'),
                  ),
                ),
              ] else if (items == null)
                const Padding(
                  padding: EdgeInsets.all(16),
                  child: Center(child: CircularProgressIndicator()),
                )
              else
                Flexible(
                  child: ListView(
                    shrinkWrap: true,
                    children: [
                      for (final item in items)
                        ListTile(
                          contentPadding: EdgeInsets.zero,
                          title: Text(durationText(item.seconds)),
                          subtitle: item.downloaded
                              ? const Text('Saved to computer')
                              : null,
                          trailing: item.state == 'recording'
                              ? null
                              : TextButton(
                                  onPressed: _busy ? null : () => _delete(item),
                                  child: const Text('Delete'),
                                ),
                        ),
                    ],
                  ),
                ),
              const SizedBox(height: 8),
              if (_deleted > 0)
                FilledButton(
                  onPressed: _busy
                      ? null
                      : () => Navigator.pop(context, FullBoardChoice.swimWith),
                  child: Text('Swim with $_name'),
                ),
              OutlinedButton(
                onPressed: () =>
                    Navigator.pop(context, FullBoardChoice.without),
                child: Text('Start without $_name'),
              ),
            ],
          ),
        ),
      ),
    );
  }
}
