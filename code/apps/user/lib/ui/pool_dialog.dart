// Asks for a pool length, 5 to 100 metres with one decimal, or "Not set". Pops the answer as
// `(metres: double?)`, or nothing when cancelled.
import 'package:material_ui/material_ui.dart';

/// "25", "33.3".
String poolText(double m) =>
    m.toStringAsFixed(1).replaceFirst(RegExp(r'\.0$'), '');

class PoolDialog extends StatefulWidget {
  const PoolDialog({super.key, required this.title, required this.current});

  final String title;

  final double? current;

  @override
  State<PoolDialog> createState() => _PoolDialogState();
}

class _PoolDialogState extends State<PoolDialog> {
  late final _field = TextEditingController(
    text: widget.current == null ? '' : poolText(widget.current!),
  );
  String? _error;

  @override
  void dispose() {
    _field.dispose();
    super.dispose();
  }

  void _submit() {
    final m = double.tryParse(_field.text.trim().replaceAll(',', '.'));
    if (m == null || m < 5 || m > 100) {
      setState(() => _error = 'A length from 5 to 100 metres');
      return;
    }
    Navigator.pop(context, (metres: (m * 10).round() / 10));
  }

  @override
  Widget build(BuildContext context) => AlertDialog(
    title: Text(widget.title),
    content: TextField(
      controller: _field,
      autofocus: true,
      keyboardType: const TextInputType.numberWithOptions(decimal: true),
      decoration: InputDecoration(suffixText: 'm', errorText: _error),
      onSubmitted: (_) => _submit(),
    ),
    actions: [
      TextButton(
        onPressed: () => Navigator.pop(context, (metres: null)),
        child: const Text('Not set'),
      ),
      TextButton(
        onPressed: () => Navigator.pop(context),
        child: const Text('Cancel'),
      ),
      TextButton(onPressed: _submit, child: const Text('Save')),
    ],
  );
}
