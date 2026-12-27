# Playing Four Swords Adventures: Reunited

## What you need

- A Wii U with the **Aroma** environment, and its SD card with about 1.5 GB free
- A disc image (`.iso`) of your own **US** copy of the game. It says `G4SE01` at its start
- The **BIOS file of your own Game Boy Advance**, `gba_bios.bin`. It's exactly 16 KB
- The setup page, `four-swords-setup.html`
- If you like: a Nintendo 3DS or 2DS with **custom firmware**, for each player who wants to use one

## Setting it up

1. Put the Wii U's SD card in your computer.
2. Open `four-swords-setup.html` in a browser. It works without the internet, and nothing leaves your computer.
3. Choose your ISO and your BIOS file. The page will notify you right away if one of them isn't the right one.
4. Press **Write to the SD card** (in Chrome or Edge) and choose the card itself, not a folder on it. This takes a few minutes.
   In other browsers, press **Download as a zip** and unpack that onto the card. The zip doesn't include the game, so copy your
   ISO into `wiiu/apps/four-swords-reunited` too. It has to stay there, as the game is read from it while you play.
5. Safely eject the card, put the card back into the Wii U, and open **Four Swords Adventures: Reunited**.

When there's a new version, do the same again. An ISO that's already on the card can stay. Your saved games will carry over.

## Controllers

The GamePad is player 1, and Wii Remotes 1 to 3 are players 2 to 4. Everyone can have a Wii Remote too.

In the options, choose what player 1 uses.

GameCube controllers work with Nintendo's USB adapter, and with cheaper ones that have a Wii U mode. Plug in both of its cables. Port 1 is
player 1, port 2 is player 2, and so on. You can plug them in and out while playing, the screens will adjust in real time.

| Game Boy Advance | GamePad, Pro and Classic Controller | Wiimote, sideways | Wii Remote and Nunchuk | GameCube controller |
| --- | --- | --- | --- | --- |
| Move | D-pad or left stick | D-pad | Stick or D-pad | Stick or D-pad |
| A | A | 2 | A | A |
| B | B | 1 | B | B |
| L | L | A | Z | L |
| R | R | B | C | R |
| Start | + | + | + | Start |
| Select | − | − | − | Z |

## Options

To open the options, click the right stick of a GamePad or Pro Controller, or press + and − together on any controller (Start and Z on a GameCube controller). The game stands still meanwhile, and every controller works in the menu. Up and
down choose a line, A changes it, and B closes the options (2 and 1 on a sideways Wii Remote). The app remembers your choices.

| Option | What it does |
| --- | --- |
| Picture | **Sharp** gives the pixel art crisp edges. **Original** is as smooth as on a GameCube |
| Player 1 uses | **GamePad**: their GBA is on it. **Wii Remote**: remotes 1 to 4 are players 1 to 4. **GameCube**: port 1 of the adapter, and Wii Remotes 1 to 3 are players 2 to 4. With these two, player 1's GBA is on the TV. **Nintendo 3DS**: the first 3DS that joins. You can only choose this while the option Nintendo 3DS is on |
| Rumble | **When hit**: only the player who is hit feels it. **Everyone**: explosions and the like too, for all. **Player 1 only**: the same, but only for player 1. The game's own options turn rumble off |
| Remote sound | The short tunes of the GBAs on the Wii Remotes' speakers. If it's off, they're on the TV |
| Remote volume | How loud that is. Connected remotes beep when you change it |
| Show FPS | How fast the game runs, in a corner of the TV |
| Nintendo 3DS | **On**: 3DS systems can join. It's off at first, and then nothing runs for it |

## Playing with a Nintendo 3DS

The Companion app turns a 3DS into a player's controller. The TV's picture is on the upper screen, and that player's GBA is on the
lower one. The two consoles talk directly, so you don't need a router or the internet.

1. Get the 3DS app from the same release as the setup page, in one of two forms:
   - **For the HOME Menu**: copy `four-swords-companion.cia` to the 3DS's SD card and install it there with **FBI**. You can delete the file afterwards.
   - **For the Homebrew Launcher**: put `four-swords-companion.3dsx` into the folder `3ds` on the 3DS's SD card.
2. Start the game on the Wii U, open the options, and turn on **Nintendo 3DS**.
3. On the 3DS, turn wireless on and open **Four Swords Adventures: Companion**. It finds the Wii U by itself.

When there's a new version, update the Wii U and every 3DS. A new `.cia` replaces the old one when you install it.

Each 3DS becomes the next free player, and their GBA isn't on the TV as long as the 3DS is connected. For player 1, set **Player 1 uses** to Nintendo 3DS. The buttons are the GBA's, the Circle Pad
works like the D-pad, and Start and Select together open the options.

| On the 3DS | What it does |
| --- | --- |
| X | Turns the TV's picture off and on. While it's off, the GBA is large on the upper screen |
| Y | Shows how it runs, and two settings that you change by touching them |
| Touching the GBA's picture | Fills the screen's width, or shows it at its real size |
| TV Sound | The game's music and sounds on the 3DS. It's off at first, as it takes a little speed. Your GBA's own sounds always play |
| FPS Limit | 30 or 60 of the TV's pictures a second. 60 is for the New 3DS and New 2DS, and looks a little less sharp |

The picture gets less sharp for a moment when a lot moves or the connection is weak. Stay in the same room as the Wii U. The app
remembers your settings.

It has been tested with one Nintendo 3DS XL. Other models should work, and I'd like to hear how it goes.

## The screens

A GBA screen becomes large while its player needs it, as in a house or a cave. If player 1 has the GamePad, theirs is there.
When someone's controller is unplugged or off, their waiting screen disappears until it's back.
The TV says so too, with the player's number in their color, and it warns when the battery of a Wii Remote or Pro Controller is low.

When a GBA screen comes on, its player hears a short tune from their own GamePad or Wii Remote. Pro and GameCube controllers have
no speaker, so for them it's on the TV.

At the start, each GBA shows its logo for a while, as a real one does when it's plugged in.

## Saving

The game saves by itself where it always did, and when you choose to. **Wait a few seconds after saving before you turn the
console off**, and close the app from the HOME menu rather than with the power button. Your save is
`wiiu/apps/four-swords-reunited/fsa-save.gci` on the SD card. Copy that file somewhere safe now and then.

## If something's wrong

| What you see | What to do |
| --- | --- |
| "There's no ISO of the game on the SD card" | Copy your ISO into `wiiu/apps/four-swords-reunited` |
| "The ISO isn't the US version" | Only the US version (`G4SE01`) works |
| "There's no gba_bios.bin on the SD card" | Copy your BIOS file there, with exactly that name |
| The app isn't in the Wii U Menu | Check that Aroma is running, and that `four-swords.wuhb` is in `wiiu/apps/four-swords-reunited` |
| A controller doesn't do anything | Look at "Player 1 uses" in the options |
| The 3DS keeps looking for the Wii U | Start the game first, and turn on Nintendo 3DS in its options. Check that wireless is on, on the 3DS |
| "The two apps don't match" on the 3DS | One of them is older. Get the setup page and the 3DS app from the same release |
| The 3DS has no sound | Turn its volume up. If its list says "Sound: Not Possible", restart the 3DS and open the app again |
| A GameCube adapter does nothing | Set its switch to Wii U, and plug in both of its cables, make sure it is plugged into the correct port |
| The app stops with a text that starts with CRASH | Take a photo of it, and keep `crash.txt` and `boot-log.txt` from the app's folder |
