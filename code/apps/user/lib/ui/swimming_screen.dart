// While swimming: only "Swimming" and Stop.
import 'package:material_ui/material_ui.dart';

class SwimmingScreen extends StatelessWidget {
  const SwimmingScreen({super.key, required this.onStop});

  final VoidCallback onStop;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    return Scaffold(
      body: SafeArea(
        child: Padding(
          padding: const EdgeInsets.all(24),
          child: Column(
            children: [
              Expanded(
                child: Center(
                  child: Text('Swimming', style: theme.textTheme.displaySmall),
                ),
              ),
              SizedBox(
                width: double.infinity,
                height: 64,
                child: FilledButton(
                  onPressed: onStop,
                  child: const Text('Stop swim'),
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }
}
