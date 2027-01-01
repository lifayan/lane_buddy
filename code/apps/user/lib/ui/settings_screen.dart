// Settings: the boards (pair, forget), the pool length and rest time sent to every board, and
// the firmware.
import 'package:material_ui/material_ui.dart';

import '../app/swim_controller.dart';
import '../board/firmware.dart';
import '../board/scanner.dart';
import '../store/models.dart';
import 'firmware_section.dart';
import 'format.dart';
import 'home_screen.dart';
import 'pair_screen.dart';
import 'pool_dialog.dart';

const _restMin = 10.0;
const _restMax = 25.0;

class SettingsScreen extends StatefulWidget {
  const SettingsScreen({
    super.key,
    required this.controller,
    required this.scanner,
    required this.firmware,
  });

  final SwimController controller;
  final BoardScanner scanner;
  final AppFirmware firmware;

  @override
  State<SettingsScreen> createState() => _SettingsScreenState();
}

class _SettingsScreenState extends State<SettingsScreen> {
  SwimController get _controller => widget.controller;
  double? _dragRest;

  /* Keeps the settings and tells the boards in range. */
  void _save(Settings settings) {
    _controller.store.setSettings(settings);
    setState(() {});
    syncAll(_controller);
  }

  Future<void> _pair() async {
    await Navigator.of(context).push(
      MaterialPageRoute(
        builder: (_) =>
            PairScreen(controller: _controller, scanner: widget.scanner),
      ),
    );
    if (mounted) setState(() {});
  }

  Future<void> _forget(PairedBoard b) async {
    final yes = await showDialog<bool>(
      context: context,
      builder: (context) => AlertDialog(
        title: Text('Forget ${boardName(b)}?'),
        content: const Text('Its swims stay on the phone.'),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(context, false),
            child: const Text('Cancel'),
          ),
          TextButton(
            onPressed: () => Navigator.pop(context, true),
            child: const Text('Forget'),
          ),
        ],
      ),
    );
    if (yes != true) return;
    _controller.store.forgetBoard(b.name);
    setState(() {});
  }

  Future<void> _editPool() async {
    var settings = _controller.store.settings;
    final result = await showDialog<({double? metres})>(
      context: context,
      builder: (_) => PoolDialog(title: 'Pool length', current: settings.pool),
    );
    if (result == null) return;
    // read again: a board may have been synced while the dialog was up
    settings = _controller.store.settings;
    _save(
      Settings(
        pool: result.metres,
        rest: settings.rest,
        poolByUser: true,
        restByUser: settings.restByUser,
      ),
    );
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: _controller,
    builder: (context, _) => _screen(context),
  );

  Widget _screen(BuildContext context) {
    final store = _controller.store;
    final settings = store.settings;
    final rest = _dragRest ?? settings.rest.clamp(_restMin, _restMax);
    final header = Theme.of(context).textTheme.titleSmall
        ?.copyWith(color: Theme.of(context).colorScheme.primary);
    Widget section(String title) => Padding(
      padding: const EdgeInsets.fromLTRB(16, 24, 16, 8),
      child: Text(title, style: header),
    );

    return Scaffold(
      appBar: AppBar(title: const Text('Settings')),
      body: ListView(
        children: [
          section('Boards'),
          for (final b in store.boards)
            ListTile(
              title: Text(boardName(b)),
              trailing: TextButton(
                onPressed: () => _forget(b),
                child: const Text('Forget'),
              ),
            ),
          ListTile(
            leading: const Icon(Icons.add),
            title: const Text('Pair a board'),
            onTap: _pair,
          ),
          const Divider(),
          ListTile(
            title: const Text('Pool length'),
            trailing: Text(
              settings.pool == null
                  ? 'Not set'
                  : '${poolText(settings.pool!)} m',
            ),
            onTap: _editPool,
          ),
          ListTile(
            title: const Text('Rest time'),
            subtitle: const Text('A pause this long starts a new set'),
            trailing: Text('${rest.round()} s'),
          ),
          Slider(
            min: _restMin,
            max: _restMax,
            divisions: (_restMax - _restMin).round(),
            value: rest.toDouble(),
            label: '${rest.round()} s',
            onChanged: (v) => setState(() => _dragRest = v),
            onChangeEnd: (v) {
              _dragRest = null;
              final now = store.settings;
              _save(
                Settings(
                  pool: now.pool,
                  rest: v.roundToDouble(),
                  poolByUser: now.poolByUser,
                  restByUser: true,
                ),
              );
            },
          ),
          const Divider(),
          section('Firmware'),
          FirmwareSection(controller: _controller, firmware: widget.firmware),
          const SizedBox(height: 24),
        ],
      ),
    );
  }
}
