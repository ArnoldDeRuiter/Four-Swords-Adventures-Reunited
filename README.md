# Four Swords Adventures: Reunited

I loved the Four Swords games when I was younger. *The Legend of Zelda: Four Swords Adventures* on the GameCube is hard to play
properly now: you need four people, four Game Boy Advances and four link cables. This gets it running on a Wii U with none of that.

![Four players in Shadow Battle: the game on the left, and two players inside a house on their own GBA screens on the right](docs/pictures/shadow-battle.jpg)

The game is on the left of the TV, and each player's GBA screen is next to it. When someone walks into a house or a cave, they show
up on their own little screen, like they did on a real GBA. If player 1 uses the GamePad, their GBA screen is on the GamePad.

It plays both Hyrulean Adventure and Shadow Battle, with one to four players. You can use the GamePad, Wii Remotes, Classic and Pro
Controllers, or GameCube controllers with a USB adapter, and mix them.

You need:

- a Wii U with Aroma
- an ISO of your own US copy of the game
- the BIOS from your own GBA

None of those are included here, so please don't ask for them.

To play, get `four-swords-setup.html` from the [latest release](../../releases/latest) and open it in a browser. The
[player's guide](docs/playing.md) has the setup steps.

It has only been tested on one Wii U so far, so if something breaks on yours, I'd like to hear about it.

## License

GNU General Public License, version 3 or later. See [LICENSE](LICENSE), and [credits](docs/credits.md) for whose work this uses.

## For programmers

The game isn't emulated. Its own code runs on the Wii U's processor, which understands the GameCube's, and whatever used the
GameCube's hardware is replaced. Only the GBAs are emulated.

| Folder | What's in it |
| --- | --- |
| `app/` | The Wii U app: what stands in for the GameCube around the game |
| `gba/` | The GBA emulator, as one library |
| `setup/` | Prepares the game's code for the app, and makes the setup page that players use |
| `docs/` | Guides |
| `private/` | Your own disc, its code, saves and test results. **Never share this folder** |

- [How it works](docs/how-it-works.md)
- [Building it](docs/building.md)
- [Whose work it's based on, and licenses](docs/credits.md)
