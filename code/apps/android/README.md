# lapbuddy Android app

Phone app for lapbuddy. Lives next to the firmware (`../../firmware`) and talks to the
device over BLE. For now it is the bring-up test app (`LaneBuddy Dev`), see
`../../docs/2026-11-21-ble-test-app-design.md`.

Build and run the unit tests with Android Studio's JDK:

    export JAVA_HOME="/Applications/Android Studio.app/Contents/jbr/Contents/Home"
    ./gradlew :app:assembleDebug :app:testDebugUnitTest
