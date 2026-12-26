# The GBA emulator

This runs the four Game Boy Advances that Four Swords Adventures needs. It comes from NooDS by Hydr8gon, in
michyprima's version for the Wii U, and was cut down for this game in December 2026. License: see `LICENSE` (GNU General Public License).

`make -j4` builds it as one piece, `build-wiiu/emulator.o`, which the app in `../app` links. It takes about half a minute.

| Files | What they are |
|---|---|
| `core` | One GBA: its parts, and the schedule of what happens when |
| `interpreter*` | The processor |
| `memory`, `dma`, `timers`, `input` | The rest of the chip |
| `gba_serial` | The link to the GameCube ("JOY bus"), with commands from the app |
| `gpu`, `gpu_2d` | The screen |
| `spu` | The sound chip: its tones, wave and noise |

What's different from NooDS:

- The Nintendo DS and DSi, cartridges, recorded sound, saved states and the settings are gone. These GBAs have no cartridge. They start the
  real BIOS, which gets its program from the game
- `Interpreter::skipFsaWait` leaves out the time in which this game's GBA program only waits
- `Gpu2D::drawFast` is a faster way of drawing the pictures this game uses, with `drawAny` for all others
