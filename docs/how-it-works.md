# How it works

## The game runs by itself

The Wii U's processor understands nearly every instruction of the GameCube's. So the game's program isn't emulated: it's taken
apart, moved, and linked into a Wii U app.

1. The **fsa-decomp** project knows how the disc's program is made up of functions and variables, and where addresses are used.
2. `setup/relink.py` links it together again, and checks that it's still the disc's program, byte for byte.
3. `setup/embed.py` turns that into a part of the app. It makes addresses follow when the console puts the app somewhere else,
   sends writes to the graphics chip to a buffer, and leads 128 functions to ours. Those are in `app/replaced-functions.txt`:
   mostly the lowest layer of Nintendo's library, where a GameCube's hardware would be used.

In the app's code, a function called `game_OSGetTime` replaces the game's `OSGetTime`. `game(at::OSInit)` calls one of the game's.

## What stands in for a GameCube

All of this is in `app/source`.

| Folder | What it does | Begin with |
| --- | --- | --- |
| `system/` | Starting and closing, the clock and interrupts, the disc, logs and tests | `interrupts.cpp` |
| `graphics/` | Reads the graphics chip's commands and draws them with the Wii U's (GX2) | `commands.cpp`, then `draw.cpp` |
| `gba-link/` | The four GBAs, and the game's link to them | `gba.cpp` |
| `controllers/` | All controllers, and who plays with which | `players.cpp` |
| `sound/` | Mixes the game's sounds, as its sound chip's program did, and plays the GBAs' tunes on the controllers | `sound.cpp` |
| `movies/` | Decodes the game's movies, faster than its own code | `movie.h` |
| `saves/` | A memory card that's a file on the SD card | `card.cpp` |

**Interrupts.** The game's threads, timers and callbacks are its own. A GameCube interrupts the program whenever something is
done. Here that happens only when the game allows interrupts, which it does all the time. Then `interrupts.cpp` looks at what's
due and calls the game's own handler.

**Two stacks.** The game's threads have small stacks. Anything that uses the console's system goes through `onOurStack(...)`.

**Graphics.** The game writes commands to a buffer. When it waits for the chip, `gx.h` reads them and `draw.cpp` sends the same
picture to the Wii U's chip, at twice the size in both directions. The GameCube's color settings become small programs for the
chip, made while playing by `gx_shader.h`. What stays the same between pictures is kept: textures, and most of the maps.

The drawing is in six files that share `drawing.h`: `draw.cpp` (each draw and its settings), `batches.cpp` (the vertices on their
way to the chip), `soft-layers.cpp` (mist, glows and haze, drawn smaller when there's a lot of them), `two-in-one.cpp` (two draws
over the whole picture as one), `copies.cpp` (showing the picture, and textures made from it) and `draw-start.cpp`.

**When it gets too much.** The game always does all its steps, so it never slows down because of drawing. Instead, up to three
pictures in a row are left out. The GBA screens in use go on being shown.

**Sound.** The game mixes its music in blocks of 18 milliseconds, and `sound.cpp` keeps about 44 milliseconds ahead of what's heard.
When the graphics chip holds everything up, a block can come late. Then `sound-chip.cpp` waits for it, as playing the last one again
crackles. On a GameCube the game also drops a note when its sound is late. Here it doesn't. A GameCube has a chip for the mixing, so
the game goes on meanwhile. Here a thread on the first or third core does it, while the game goes on in the same way.

**The GBAs.** Each runs on a thread of its own: players 1 and 3 on the first processor core, players 2 and 4 on the third. The
game and its drawing have the second. Every frame the game exchanges data with each GBA, and `interrupts.cpp` holds
the next frame back for a moment if they haven't answered yet, or the game would think the cable was pulled out.

## The setup page

The finished app contains the game's code, so it can't be shared. `setup/make_setup_page.py` takes that out again. For each word
of the app, the page only knows whether it comes from the disc or is ours. In someone's browser it reads the missing words from
their own disc, and a checksum proves that the app is exactly the one that was built. Icons are made from the disc's title movie.

## Things that are easy to get wrong

- A real console refuses to load or store floats at odd addresses. The Cemu emulator doesn't, so it won't show that mistake.
  `app/checks/aligned.py` looks for one kind of it after each build.
- A section that wants to start at a multiple of 64 KB makes the console refuse the app with error 160-2203.
- Under the HOME menu, drawing anything hangs the console. `tick()` in `main.cpp` waits there.
- The order in which things are closed matters. `stopParts()` in `main.cpp` has the one that works.
- Give nothing in the game's way a lot of time: if its GBAs don't answer for about half a second, it takes them for unplugged.
