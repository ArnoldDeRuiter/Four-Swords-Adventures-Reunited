# Four Swords Adventures: Reunited

*The Legend of Zelda: Four Swords Adventures* on the GameCube is hard to play because: you need four people, four Game Boy Advances and four link cables. It was hard enough to do 15-20 years ago. This gets it running on a Wii U with none of that.

![Four players in Shadow Battle](docs/pictures/shadow-battle.jpg)

The game is on the left of the TV, with each player's GBA screen is next to it. When someone walks into a house or a cave, they show
up on their own little screen, like they did on a real GBA. If player 1 uses the GamePad, their GBA screen is on the GamePad. These screens will also adjust size as needed. If only 1 person is inside, their GBA screen grows in size!

You can use the GamePad, Wii Remotes (and Nunchuk), Classic and Pro Controllers, or GameCube controllers with a USB adapter, and mix them. Going to see if I can get the OG GBA working too, soon. Only the GBAs are emulated. These controllers also have working speakers (not perfect but atleast adjustable) and rumble (for the controllers that can).

<img width="1920" height="1080" alt="Menu" src="https://github.com/user-attachments/assets/78afcea6-e09e-4e9b-9cf7-8116c010ed98" />


<details>
<summary> Sharpness Comparison</summary>

| Before | After |
| ------------- | ------------- |
| <img width="854" height="480" alt="Original_Graphics" src="https://github.com/user-attachments/assets/d8a778c4-d7ae-4fb4-a6ef-46bee735aa3a" /> | <img width="854" height="480" alt="Sharpened_graphics" src="https://github.com/user-attachments/assets/7ea9cf67-cc9b-478d-b93b-c646fde24660" /> |

</details>

You need:

- a Wii U with Aroma
- an ISO of your own US copy of the game
- your own GBA bios

None of those are included here, and you shouldn't ask for them.

To play, download `four-swords-setup.html` from the [latest release](../../releases/latest) and open it in a browser. The
[player's guide](docs/playing.md) has the setup steps.

This method has only been tested on my own WiiU, and with Firefox and Brave so please let me know if there is any trouble. This was also done with Linux Mint 27, but I doubt the OS would matter.

## License

GNU General Public License, version 3 or later. See [LICENSE](LICENSE), and [credits](docs/credits.md) for whose work this uses.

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
