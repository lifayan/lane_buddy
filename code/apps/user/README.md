# LaneBuddy swimmer app

The phone app for one swimmer who wears one to three lanebuddy boards (XIAO nRF54L15). It pairs
the boards over Bluetooth, starts and stops a swim on all of them, brings their swim reports to
the phone, and shows the swims. Android first; the iOS build compiles but is not tested on a
phone yet.

The design is in `code/docs/2027-01-01-user-app-design.md`.

## Layout

- `lib/board/`: the board's shell protocol, the typed board client, and the Bluetooth link
  (`ble_transport.dart`, Nordic UART Service; the phone's Bluetooth through `flutter_reactive_ble`
  in `reactive_ble_radio.dart`, behind `ble_radio.dart` so the link is tested over a fake).
- `lib/report/`: the swim summary numbers, the same as the web page's.
- `lib/store/`: the swims, boards and settings kept on the phone (`swims.json`).
- `lib/app/swim_controller.dart`: Start, Stop, sync and delete across the boards.
- `lib/ui/`: the screens.

## Tests

```sh
tool/test.sh
```

runs every unit and widget test, the protocol cases shared with the web page
(`code/bt-web/test/protocol-cases.json`) among them. Extra arguments go to `flutter test`, for
example `tool/test.sh test/screens_test.dart`.

## Bundled firmware

The app carries the board firmware it offers as an update. After a firmware build
(`code/scripts/build.sh`), run `tool/bundle_firmware.sh` to put it into the app. Bump the
firmware's `VERSION` (`code/firmware/recording/bringup/VERSION`) for every change that is
bundled: boards are updated by version.

## Building

```sh
flutter build apk --debug
flutter build ios --debug --no-codesign
```
