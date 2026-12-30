# Plan: the game on a Switch, the GBA screens on Android

The goal: the game runs on a Nintendo Switch (and a Switch 2 where that's possible), and each player's GBA is on an Android phone or tablet, or
on another Switch.

## What changes, and what doesn't

The Wii U app works because its processor is a PowerPC, like the GameCube's. The game's own code runs on it directly. A Switch has an ARM64
processor, so **that code has to be translated first**. This is the largest and riskiest part of the project. Everything else is a port.

| Part | On a Switch | Effort |
| --- | --- | --- |
| The game's code (4.4 MB of PowerPC) | Translated to C ahead of time, and compiled for ARM64 | Large, risky |
| `app/source/graphics` (GX to GX2) | New, or gcn-recomp's OpenGL renderer. The GX2 one can't be reused | Large |
| `app/source/system`, `switch.s` | Threads, clock and interrupts again, for translated code | Medium |
| `gba/`, the GBA emulator | As it is. It already builds without warnings for a little-endian processor | Small |
| `app/source/sound/mixer.h`, `movies/`, `saves/` | The logic stays. Numbers in the game's memory need their bytes swapped | Medium |
| `controllers/` | New, with libnx: Joy-Cons, Pro Controllers, single Joy-Cons sideways | Small |
| `handhelds/` and `handheld/*.h` | The protocol stays. The 3DS's radio (`nn_uds`) becomes UDP over Wi-Fi | Small, **begun** |
| Android app | New | Medium, **begun** |

## Decisions

**Translate ahead of time, don't emulate.** A complete GameCube emulator is too slow on a Switch 1. A translator needs to know where functions
begin, and [fsa-decomp](https://github.com/sh1ftmaker/fsa) has exactly that: 11,557 functions, in `symbols.txt`. A native port of the
decompiled source would be nicer, but 65% of the code matches so far, and that source assumes 32-bit big-endian memory everywhere.

**Start from [gcn-recomp](https://github.com/ethannicholas/gcn-recomp)** (MIT, so it fits our GPL). It turns PowerPC into C, reads fsa-decomp's
kind of symbol file, keeps memory big-endian, and already runs on ARM64 with OpenGL ES 3.2. The alternatives:
DolRecomp (GPL-3, C and LLVM, only the processor part) is the fallback for the translator, and
[Aurora](https://github.com/encounter/aurora) (MIT) for the graphics, but that needs WebGPU, which a Switch doesn't have.

**The PC comes first.** The same translated game runs in a window on Linux. Most faults can be found there, with real tools. The Switch only
begins once the game can be played on the PC.

**The phone only shows and sends.** The GBAs stay on the console, as with the 3DS. The game talks to each GBA in every frame and holds the next
frame until they answer, so a GBA emulated on the phone would put Wi-Fi's delay into the game's own speed. Buttons and pictures can be a few
milliseconds late without harm.

**One protocol, one source.** Android and the second Switch compile the same C++ headers as the 3DS app. Only screen, sound and buttons differ.

## Switch 2: what's possible

There's no custom firmware for the Switch 2, but there are ways to start programs as an ordinary app: an offline exploit
[reported to work on both consoles](https://www.notebookcheck.net/Switch-2-Developer-unveils-a-universal-exploit-that-works-entirely-offline.1347373.0.html),
and ns2jb, which [firmware 23.5.0 is reported to close](https://www.nintendolife.com/news/2026/11/switch-2-supposedly-jailbroken-via-software-only-exploit).
A [homebrew launcher](https://www.notebookcheck.net/Nintendo-Switch-2-Homebrew-Launcher-reportedly-demonstrated-as-jailbreak-app-disappears-from-eShop-listings.1432482.0.html)
has been shown with it.

That suits this port. All its code is compiled beforehand, so it doesn't have to make code while it runs, which an ordinary app may not do.

- **Switch 1 with Atmosphère comes first**, as it's the slower one and the one we can test on.
- **Switch 2 has a build of its own**, with [ounce-devkit](https://github.com/ouncebrew/ounce-devkit), as a Switch 1's OpenGL driver doesn't know its
  graphics chip. It compiles from the same source. Open questions: does its launcher give a program 700 MB of memory, and is the picture right?

## Sharing it

The Wii U's setup page fills the game's own words into a finished app. That doesn't work here, as the translated code is made from the game and is
a different program. Nothing translated may be in the repository or a release. So each player's computer has to translate their own disc:
at first with a script and a container that has the compilers (`translated/make-game.sh`), later perhaps with a translator that writes ARM64 directly and runs in the browser.

## Steps

Each one ends with something that can be checked. The first two don't depend on each other.

**A. The second screen on Android**

1. ✅ UDP instead of the 3DS's wireless: `companion/lan.h`, with finding the console, four places and coming back after a dropout.
2. ✅ The console's side without anything of the Wii U: `companion/host.h`. The Switch app will use it as it is.
3. ✅ A host for the PC, which shows a test picture or runs the real GBA emulator with a BIOS: `companion/desk`.
4. ✅ An Android app: picture, sound, touch buttons, game controllers. Tried on a OnePlus 5T with the game on a PC.
5. Try it on real phones: delay, Wi-Fi dropouts, four at once. *Done when a button shows within 50 ms on an ordinary 5 GHz network.*
6. ✅ Rumble, and the TV's picture and sound on the phone (`companion/tv-host.h`, `tv-player.h`), as the 3DS has them but up to 640 by 480.
7. ✅ The same for a second Switch or PC: `companion/screen`. Tried with the real game, on a PC and in a Switch emulator, not on a Switch yet.
8. Console to console without a router, with the Switch's own wireless.

**B. The game on ARM64**

1. ✅ Translate `main.dol` with gcn-recomp and `symbols.txt`: all 11,557 functions compile.
2. ✅ Start it on the PC. Title, menus, making a save, the story and walking around work, with gcn-recomp's own graphics, sound and memory card.
3. ✅ Connect the four GBAs, at the serial port: `translated/source/gbas.cpp`. The game sends its program to them and it runs. Each GBA has a thread
   of its own, with the same answers bit for bit as without. On the PC four GBAs hold the game's thread up for 0.85 ms a frame instead of 1.73.
4. ✅ Connect `companion/host.h`. In Android's emulator the app plays the real game, with the inside of a cave on its screen.
5. ✅ What *Reunited* adds: GBA screens beside the game, four controllers, formations, rumble, an options menu, sharp pixels, GBA tunes on the TV,
   and movies and maps drawn by native code. Native maps send the graphics chip the same bytes as the game's own.
6. Compare with the Wii U: pictures, sound, saves. `saves/fsa-save.gci` has the same form, but has yet to be tried there.
7. The PAL release. This needs a PAL disc, and the places of its functions: fsa-decomp only has those of the US release.

**C. The Switch**

1. Measure first: four GBAs and the translated game on a real Switch 1, without a picture. *If the game and the GBAs take more than 12 of a frame's
   16.7 ms, the GBAs need a faster way to run before anything else.* This can begin right after B1.
2. ✅ The app: libnx, and OpenGL from devkitPro's Mesa. deko3d only if OpenGL is too slow. In the emulator Ryujinx it runs, up to and in a level. That says
   nothing about its speed on a console.
3. The screens: TV mode as on the Wii U. In handheld mode player 1's GBA next to the game.
4. The setup for players.

## Risks

| Risk | How we'd notice | What then |
| --- | --- | --- |
| A Switch 1 is too slow for the game and four GBAs. It has three cores at 1.02 GHz for us | C1 | Leave out waiting GBAs' pictures as now, a higher clock, or a translator for the GBAs' code too |
| Translated code and the thread switching don't agree | B2 | gcn-recomp has a way for this. Its other games use the same Nintendo library |
| gcn-recomp is young, and has one author | Any time | Keep our own copy at a fixed commit. DolRecomp is the fallback |
| Wi-Fi: phones save power and packets come in bursts | A5 | A low-latency lock (in the app already), 5 GHz, or the Switch's own network |
| A Switch 2's launcher gives too little memory, or has no OpenGL | The first try there | Switch 1 is the target |

## What's needed from you

- Tries on the Switch 1: `translated/README.md` says how. `log.txt` next to the app has the frame rate and what went wrong
