// lanebuddy, the swimmer app: one swimmer, one to three boards.
import 'package:flutter/services.dart';
import 'package:material_ui/material_ui.dart';
import 'package:path_provider/path_provider.dart';

import 'app/swim_controller.dart';
import 'board/ble_transport.dart';
import 'board/firmware.dart';
import 'store/swim_store.dart';
import 'ui/app.dart';

Future<void> main() async {
  WidgetsFlutterBinding.ensureInitialized();
  final store = await SwimStore.open(await getApplicationSupportDirectory());
  final controller = SwimController(store, BleBoards());
  final firmware = await AppFirmware.load(rootBundle, McumgrUpdater());
  runApp(
    LaneBuddyApp(
      controller: controller,
      scanner: BleScanner(),
      firmware: firmware,
    ),
  );
}
