# Building it

This is for changing the program. To play, you only need [the setup page](playing.md).

## What you need

- Linux, Python 3, and [devkitPro](https://devkitpro.org) with **devkitPPC** and **wut** in `/opt/devkitpro`
- [fsa-decomp](https://github.com/999sian/fsa-decomp) and what it needs itself (its README says)
- Your own US disc image, and your GBA's BIOS file

## Once

1. Put your files in `private/` as `game.iso` and `gba_bios.bin`.
2. Get fsa-decomp into `private/fsa-decomp`, give it your disc, and build it as its README describes. Afterwards
   `private/fsa-decomp/build/G4SE01/obj` has the pieces of the program.

## Every time

    make -C app             # the app:              app/build/play/four-swords.wuhb
    make -C app page        # the setup page:       private/setup/four-swords-setup.html

The first time this also prepares the game's code and builds the GBA emulator, which takes half a minute. After changing something
in `gba/`, run `make -C gba -j4` first.

`-j3` builds several files at once. The build ends with three checks: that the console can place the app, that the package holds
it, and that no write to the graphics buffer would fail on a real console.

## What may be shared

- The setup page, and everything outside `private/`
- **Not** the finished app (`app/build`), as it contains the game's code, and nothing from `private/`

## Style

`app/.clang-format` has the layout.
