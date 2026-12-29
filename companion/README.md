# The second screens on Android

A player's GBA on a phone or tablet, over Wi-Fi: its picture and sound, and buttons to touch or a game controller. It's part of
[the plan for the Switch](../docs/switch-android-plan.md). There's no game for it to join yet, only the test console in `desk/`. The Wii U app
doesn't know it either, as that one speaks the 3DS's own wireless.

| | What it is |
| --- | --- |
| `lan.h` | Carries the packets of `../handheld/` with UDP: finding the console, four places, coming back after a dropout |
| `host.h` | The console's side. The Switch app will use it |
| `player.h` | The device's side. The Android app uses it, and one for a second Switch can too |
| `desk/` | A console on the PC, with a test picture or the real GBA emulator |
| `checks/` | Tests both sides against each other, with lost and broken packets |
| `android/` | The app |

## Trying it

    make && build/four-swords-desk                          # or with --bios gba_bios.bin
    cd android && ./gradlew assembleDebug                   # needs the Android SDK, and Java 17 or 21
    adb install app/build/outputs/apk/debug/app-debug.apk

Both have to be in the same network, and the PC's firewall has to let UDP port 45164 in. The app looks for the console by itself. Where the network
doesn't allow that, enter its address. In Android's emulator the PC is `10.0.2.2`.

Touching the picture changes between as large as it fits and all dots equally large. The touch buttons disappear while a controller is used, and
come back when the screen is touched. `make check` runs the tests.

There's no password: anyone in the same network can take a free place.
