# The second screens on Android, a Switch or a PC

A player's GBA on a phone, a tablet, another Switch or another PC, over Wi-Fi: its picture and sound, and buttons to touch or a game controller. It's part of
[the plan for the Switch](../docs/switch-android-plan.md). It joins the game in [`translated/`](../translated/README.md) on a PC or a Switch, or
the test console in `desk/`. The Wii U app doesn't know it, as that one speaks the 3DS's own wireless.

| | What it is |
| --- | --- |
| `lan.h` | Carries the packets of `../handheld/` with UDP: finding the console, four places, coming back after a dropout |
| `host.h` | The console's side. The game uses it |
| `player.h` | The device's side. Every app uses it |
| `tv-host.h`, `tv-player.h` | The TV's picture and sound for devices that ask for them: 320 by 240, or four of those in step |
| `desk/` | A console on the PC, with a test picture or the real GBA emulator |
| `checks/` | Tests both sides against each other, with lost and broken packets |
| `mixer.h` | The GBA's and the TV's sound together |
| `android/` | The app for Android |
| `screen/` | The app for a Switch, Switch 2 or PC. It has nothing of the game in it |

## Trying it

    make && build/four-swords-desk                          # or with --bios gba_bios.bin
    cd android && ./gradlew assembleDebug                   # needs the Android SDK, and Java 17 or 21
    adb install app/build/outputs/apk/debug/app-debug.apk

Both have to be in the same network, and the PC's firewall has to let UDP port 45164 in. The app looks for the console by itself. Where the network
doesn't allow that, enter its address. In Android's emulator the PC is `10.0.2.2`.

If the phone doesn't shake when you're hit, media vibration is off in Android's own settings. Turn it on there, or touch the picture and change
"Vibrate: auto" to "Vibrate: always", which shakes the phone the way an alarm does.

Touching the picture shows what can be chosen: the GBA alone or with the TV's picture and sound, 30 or 60 of those a second, the size and
sharp or smooth dots. Held upright, both pictures are shown. Held sideways, the TV's is shown until something happens on the GBA. C with a direction
chooses a formation, like the GameCube's C-stick, and Start with Select opens the game's options. The small button by the
directional pad turns it into a stick: drag from it in any direction, as far as you like, and it follows your finger. The touch buttons disappear while a controller is used, and
come back when the screen is touched. `make check` runs the tests.

## On a second Switch or PC

    cd screen && cmake -S . -B build && cmake --build build && build/four-swords-screen

For Windows it's the container of `translated/windows.Dockerfile`, with `-DCMAKE_TOOLCHAIN_FILE=/work/translated/windows.cmake`.

For a Switch, use devkitPro's container as in [`translated/`](../translated/README.md), with `-DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/Switch.cmake`. For
a Switch 2 it's the container of `translated/switch2.Dockerfile`, with `/opt/devkitpro/libounce/cmake/Switch2.cmake`. Everything it can do is in
[the main README](../README.md#a-second-switch-or-pc).

There's no password: anyone in the same network can take a free place.
