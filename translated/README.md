# The game for processors that aren't a PowerPC

The game's own code, translated to C by [gcn-recomp](gcn-recomp/README.md) and compiled for the PC or a Switch. The GBAs come from `../gba`, and
their screens go to Android devices with `../companion`. [The plan](../docs/switch-android-plan.md) has what works and what doesn't yet.

**What this builds contains the game. Never share it.** It stays in `build/` and `build-switch/`, which git ignores.

## Before building

- Your own US disc (`G4SE01`) as an ISO or CISO, in `../private/disc/`
- `gba_bios.bin` in `../private/bios/`
- `git clone https://github.com/sh1ftmaker/fsa ../private/fsa-decomp`

## The short way

`./make-game.sh pc`, `windows`, `switch`, `switch2` or `webos` does everything below. All but `pc` need Docker.

## PC

SDL2, CMake and Python are needed.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j8
cd ../private && ../translated/build/four-swords
```

It saves to `saves/fsa-save.gci` in the folder it's started in, in the same form as the Wii U app.

## Windows

`./make-game.sh windows` cross-compiles it on Linux, with MinGW-w64 and SDL2 from `windows.Dockerfile`. It makes one `four-swords.exe` for 64-bit Windows 10
and 11 that needs no other files but the disc (any name that ends in `.iso` or `.ciso`) and `gba_bios.bin` beside it. `options.txt`, `log.txt` and `saves`
are there too. If it can't start, it says why in a window.

It was only tried in Wine. For tests there, `GCN_NO_MESSAGES=1` leaves such windows out.

## Playing

- **Controllers**: each one that's connected is the next player, and has a GBA of its own. Their GBA screens are beside the game, and grow when
  someone goes into a cave or a house. A GameCube adapter works on the PC.
- **Phones**: the first one that joins shows player 1's GBA, and that player's controller still works. The next ones are players without a
  controller. *Player 1 Uses* in the options changes that.
- **Formations**: the right stick. On a phone, hold C and push a direction.
- **Options**: Start and Select together, or F1.
- **Keyboard**, for player 1: arrows, X is A, Z is B, Enter is Start, Backspace is Select, Q is L, W is R, and I, J, K and L are the formations.
  F11 is the full screen.

## Switch

With [devkitPro](https://devkitpro.org)'s container:

```
docker run --rm -u $(id -u) -e HOME=/tmp -v $PWD/..:/work -w /work/translated devkitpro/devkita64 bash -c "
  cmake -G Ninja -S . -B build-switch -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/Switch.cmake
  ninja -C build-switch"
```

A Switch 2 needs a build of its own, with ounce-devkit: `./make-game.sh switch2`. It compiles, but hasn't been started on one yet.

Put these together in `switch/four-swords/` on the SD card:

- `four-swords.nro` from `build-switch/`
- your disc, with any name that ends in `.iso` or `.ciso`
- `gba_bios.bin`

**Start the homebrew menu by holding R while opening a game.** From the album there's too little memory. An Android device on the same Wi-Fi
joins by itself. *TV on Phones* in the options is on Fast here, as a sharp picture for them takes four times as long to pack.

`log.txt` in that folder has the frame rate every two seconds. `options.txt` can hold options, one a line: `--scale=1` draws at the
GameCube's own size, `--log=os,gx` writes down more, and `FOUR_SWORDS_GBAS=15` plugs in all four GBAs without
devices, to see whether the console is fast enough. `FOUR_SWORDS_THREADS=0` runs them on the game's thread, to compare.

## LG TV

`./make-game.sh webos` makes an `.ipk` for webOS, with the webosbrew toolchain. Programs on these TVs are 32-bit and use OpenGL ES, so `webos.cmake`
turns that on. The package has no SDL in it: the toolchain's can't open a window, the TV's own (2.0.14) can. For the same graphics on a PC, build with `-DGCN_GL_ES=ON`.

The package holds no disc or BIOS. The game looks for a folder called `four-swords` with the disc and `gba_bios.bin` in it: on a USB stick, in
`/media/internal`, in `/media/developer`, and in the app's own folder.

### If the app doesn't see the stick

webOS runs each app in a closed-off folder of its own (a jail), `/var/palm/jail/org.reunited.fourswords`. A stick that was plugged in
after that folder was set up is empty for the app. When the app finds no game, it asks Homebrew Channel to link the stick into that folder, and
looks again. That needs a rooted TV. By hand, over SSH as root, with the app closed:

    for m in /tmp/usb/*/*; do mkdir -p "/var/palm/jail/org.reunited.fourswords$m" && mount --bind "$m" "/var/palm/jail/org.reunited.fourswords$m"; done

On a TV without root, restart the TV with the stick plugged in.

Or copy `four-swords` into the app's own folder, `/media/developer/apps/usr/palm/applications/org.reunited.fourswords/`.

### Its files

`options.txt`, `log.txt` and `saves` are beside the disc if the app can write there, and otherwise in its home folder. The log's first lines say where.

## Testing

These go in front of the command, or into `options.txt`:

| | |
| --- | --- |
| `FOUR_SWORDS_PRESS="1@900:A+UP:10,..."` | Player 1 holds A and up for 10 frames from frame 900 on |
| `FOUR_SWORDS_STAGE=2600:1:1` | Goes to level 1-1 at that frame, `FOUR_SWORDS_ROOM=1:1` to one of its rooms |
| `FOUR_SWORDS_PLACE=2@3300:448:352` | Puts player 2 somewhere in the room, `FOUR_SWORDS_HURT=2@3400` hurts them |
| `FOUR_SWORDS_TV=folder` | Saves what's on the screen, every `FOUR_SWORDS_TV_EVERY` frames |
| `FOUR_SWORDS_TV_FROM=2600` | Only from that frame of the game on, also for the two below |
| `FOUR_SWORDS_WHITE=x:y:width:height` | Logs how many white dots are there in every picture, to catch flickering text |
| `FOUR_SWORDS_SLOW=18` | Makes each picture take that many milliseconds longer, like a slower machine |
| `FOUR_SWORDS_MAPS=check` | Compares our maps with the game's own, byte for byte |
| `FOUR_SWORDS_CLOUDS=check` | Compares our clouds with the game's own, byte for byte. Needs a build with `-DFOUR_SWORDS_FAST_CLOUDS=ON` |
| `SDL_AUDIODRIVER=dummy` | Plays without a sound device, and `GCN_WAV=file` records it |
