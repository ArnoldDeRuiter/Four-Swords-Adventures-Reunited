# The game for processors that aren't a PowerPC

The game's own code, translated to C by [gcn-recomp](gcn-recomp/README.md) and compiled for the PC or a Switch. The GBAs come from `../gba`, and
their screens go to Android devices with `../companion`. [The plan](../docs/switch-android-plan.md) has what works and what doesn't yet.

**What this builds contains the game. Never share it.** It stays in `build/` and `build-switch/`, which git ignores.

## Before building

- Your own US disc (`G4SE01`) as an ISO or CISO, in `../private/disc/`
- `gba_bios.bin` in `../private/bios/`
- `git clone https://github.com/sh1ftmaker/fsa ../private/fsa-decomp`

## PC

SDL2, CMake and Python are needed.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j8
cd ../private && ../translated/build/four-swords
```

It saves to `saves/` in the folder it's started in. `FOUR_SWORDS_GBAS=1` in front gives player 1 a GBA without a phone.

## Switch

With [devkitPro](https://devkitpro.org)'s container:

```
docker run --rm -u $(id -u) -e HOME=/tmp -v $PWD/..:/work -w /work/translated devkitpro/devkita64 bash -c "
  cmake -G Ninja -S . -B build-switch -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/Switch.cmake
  ninja -C build-switch"
```

Put these together in `switch/four-swords/` on the SD card:

- `four-swords.nro` from `build-switch/`
- your disc, with any name that ends in `.iso` or `.ciso`
- `gba_bios.bin`

**Start the homebrew menu by holding R while opening a game.** From the album there's too little memory. An Android device on the same Wi-Fi
joins by itself, and that player then has a GBA. Without one, player 1 plays with the controller.

`log.txt` in that folder has the frame rate every two seconds. `options.txt` can hold options, one a line: `--scale=1` draws at the
GameCube's own size, `--log=os,gx` writes down more, and `FOUR_SWORDS_GBAS=15` plugs in all four GBAs without
devices, to see whether the console is fast enough. `FOUR_SWORDS_THREADS=0` runs them on the game's thread, to compare.
