# Four Swords Adventures: Reunited

*The Legend of Zelda: Four Swords Adventures* on the GameCube is hard to play: you need four people, four Game Boy Advances and four link cables. It was hard enough to do 15-20 years ago. This gets it running with none of that: on a Wii U, a PC, an LG TV, a Switch or a Switch 2, with a 3DS, an Android phone or a second Switch as your GBA.

**[PiersonMD's Four Swords Adventures: Reunited](https://github.com/PiersonMD/Four-Swords-Adventures-Reunited) is where this comes from**: the Wii U and 3DS versions, and everything they do. This fork adds [the PC, LG TV, Switch and Android versions](#pc-lg-tv-switch-and-android), and follows the original. [Who made what](#who-made-what) is below.

## Wii U and 3DS

![Four players in Shadow Battle](docs/pictures/shadow-battle.jpg)

The game is on the left of the TV, with each player's GBA screen next to it. When someone walks into a house or a cave, they show
up on their own little screen, like they did on a real GBA. If player 1 uses the GamePad, their GBA screen is on the GamePad. These screens will also adjust size as needed. If only 1 person is inside, their GBA screen grows in size!

You can use the GamePad, Wii Remotes (and Nunchuk), Classic and Pro Controllers, or GameCube controllers with a USB adapter, and mix them. Only the GBAs are emulated. The Wii Remotes and the GamePad also play the GBA sounds on their speakers (not perfect but at least adjustable on the Wii Remotes), and there's rumble (for the controllers that can).

3DS, N3DS and 2DS support has been added!

By pressing down on the right stick (gamepad), or - & + (wiimote), or z & start (gamecube), or start & select (3DS) you can open the menu for extra options.

<details>

<summary> Extra Menu </summary>

The game pauses while the menu is open, don't mind the fps drop.
  
![Menu Screen](docs/pictures/Menu.jpg)
  
</details>



<details>
<summary> Sharpness Comparison</summary>

| Before | After |
| ------------- | ------------- |
| ![Before Sharpness](docs/pictures/Original_Graphics.jpg) | ![After Sharpness](docs/pictures/Sharpened_graphics.jpg)  |

</details>

A Nintendo 3DS works as a controller too, with the Companion app. It shows the game on its upper screen and your own GBA on the lower one, like the GameCube and GBA did together. The [player's guide](docs/playing.md#playing-with-a-nintendo-3ds) says how.

For the Wii U you need:

- a Wii U with Aroma
- an ISO of your own US or PAL copy of the game
- your own GBA bios

None of those are included here, and you shouldn't ask for them.

To play on a Wii U, download `four-swords-setup.html` from [our latest release](../../releases/latest) and open it in a browser. The 3DS app is there too. They're
PiersonMD's own files, and [their releases](https://github.com/PiersonMD/Four-Swords-Adventures-Reunited/releases/latest) may have a newer version. The
[player's guide](docs/playing.md) has the setup steps.

PiersonMD tested this on their own Wii U, with Firefox and Brave. If there is any trouble with the Wii U or 3DS version, please tell them [there](https://github.com/PiersonMD/Four-Swords-Adventures-Reunited/issues).

<details>
<summary> More Screenshots </summary>

![Waterfall](docs/pictures/Waterfall-stability.jpg)

![Grass on fire](docs/pictures/Fire-big.jpg)

![Reading a sign in a cave](docs/pictures/Cave.jpg)

![One player in a cave](docs/pictures/One-in-a-cave.jpg)

</details>


## PC, LG TV, Switch and Android

![The game on a PC, with two players in a cave on their GBA screens](docs/pictures/pc-game.jpg)

The game runs on one machine, on its screen or TV. Everyone's GBA is shown beside the game, or on a device in their hands. Up to four people can
play, and every mix of controllers, phones and second consoles works.

### What works where

| | Runs the game | Is a GBA screen and controller | Tried on |
| --- | --- | --- | --- |
| **PC (Linux)** | Yes | Yes, `four-swords-screen` | A real PC, both |
| **PC (Windows 10 or 11, 64-bit)** | Yes | Yes, `four-swords-screen.exe` | Wine on Linux, both: up to and in a level, and joining each other. **Not on a real Windows PC yet** |
| **Android 8 or newer** | No | Yes, the app | A OnePlus 5T with the game on a PC |
| **Switch 1** with homebrew | Yes | Yes, the app | A Switch emulator (Ryujinx), both. **Not on a console yet** |
| **Switch 2** with homebrew | Built, **not tried yet** | Built, **not tried yet** | Only compiled. It's the same code as for Switch 1 |
| **LG TV** with webOS, rooted or in developer mode | Yes | No | A rooted LG G5 with webOS 10, up to the second level, with a phone as GBA. Best with Detail on Fast |

![The Switch version, in the emulator Ryujinx](docs/pictures/switch-game.jpg)

If you try a real Switch, please say how it went, with `log.txt` from the game's folder.

### Getting it

The [latest release](../../releases/latest) has the apps for the second screens (Android, Windows, Linux, Switch and Switch 2), and PiersonMD's files for the Wii U and
3DS. **The game itself isn't in there**, for any machine, as those files have Nintendo's code in them. Your own computer makes it from your own disc:

1. Get this repository on Linux, with Git, CMake, Python, a C++ compiler and SDL2 (`sudo apt install git cmake g++ python3 libsdl2-dev`). For
   everything but the Linux version you need Docker too. On Windows, do this in WSL 2 with Docker Desktop. That way hasn't been tried yet.
2. Put your US disc, as an ISO or CISO, in `private/disc/`, and `gba_bios.bin` in `private/bios/`.
3. Run one of these:

   ```
   translated/make-game.sh pc        # Linux
   translated/make-game.sh windows
   translated/make-game.sh switch
   translated/make-game.sh switch2
   translated/make-game.sh webos
   ```

4. **Linux**: `cd private && ../translated/build/four-swords`. **Windows**: copy the `four-swords` folder from `private/windows/` to any folder you
   can write in, and start `four-swords.exe`. Saves and `log.txt` go beside it. **Switch**: copy the `switch` folder from `private/sd-card-switch/` (or
   `private/sd-card-switch2/`) to the SD card, and start it from the homebrew menu. On a Switch 1, open that menu by holding R while opening a
   game. From the album there's too little memory. **LG TV**: copy the `four-swords` folder from
   `private/usb-webos/` to the top folder of a USB stick, install the `.ipk` in it on the TV (with
   [webOS Dev Manager](https://github.com/webosbrew/dev-manager-desktop) or `ares-install`), and leave the stick in the TV. Saves and
   `log.txt` go in that folder too. If it doesn't find the stick,
   see [the notes for LG TVs](translated/README.md#lg-tv).

Never share what this makes. The PAL release doesn't work here yet, only on the Wii U.

### Joining with a phone or a second console

Both have to be in the same network. Start the game, open the app, and it finds the game by itself. The first device becomes player 1's GBA, whose
controller still works too, and the next ones are the players without a controller. After a dropout you get your place back.

If it keeps looking, enter the address of the machine with the game, which the game shows when it starts, and check that machine's firewall.

> **Linux: the firewall has to let the devices in.** With ufw on, devices keep saying *Looking for the game...* until you allow UDP port 45164:
>
> ```
> sudo ufw allow from 192.168.1.0/24 to any port 45164 proto udp comment 'Four Swords'
> ```
>
> Change `192.168.1.0/24` if your network has other addresses (`ip -4 addr` shows yours). To close it after playing:
>
> ```
> sudo ufw delete allow from 192.168.1.0/24 to any port 45164 proto udp
> ```
>
> There's no password, so anyone in that network can join while the game runs. With firewalld it's `sudo firewall-cmd --add-port=45164/udp`, until
> the next restart. A Switch needs none of this.

**Windows** asks about its firewall when the game starts. Allow it on private networks, or devices can't join. The game isn't signed, so Windows may
also warn that it doesn't know who made it.

### Screens

| Where | What it shows |
| --- | --- |
| The game's own screen or TV | The game, with the GBA of everyone who has no device beside it. They grow when someone goes into a cave or a house |
| A device, on *GBA only* | Your own GBA |
| A device, on *GBA + TV* | The TV's picture and sound, and your GBA as soon as something happens there. On a phone held upright both are always shown |
| A second Switch or PC, on *Side by side* | Both, always |

### Options in the game

**Start and Select together** opens them: + and - on a Switch, or F1 on a PC. The game waits meanwhile.

| Option | Choices |
| --- | --- |
| Picture | **Sharp**: crisp pixels. *Original*: as smooth as on a GameCube |
| Detail | **Fine**: drawn at twice the GameCube's resolution. *Fast*: at its own, which is less work, for a TV or Switch that drops pictures |
| Player 1 Uses | **Both**: the first device is player 1's GBA, and their controller works too. *Controller*, or *Phone* |
| TV on Phones | How sharp the TV's picture on devices is. *Sharp* is 640 by 480, *Fast* 320 by 240. **Sharp** on a PC, **Fast** on a Switch |
| Rumble | **When Hit**: whoever is hit. *Everyone* or *Player 1 Only* also have explosions and the like |
| GBA Volume | The GBAs' tunes on the TV |
| Show FPS | **Off** or *On* |

They are kept in `choices.txt`, next to the saves folder. On an LG TV one more line there is read when the game starts: `clouds fast` leaves out the clouds outside the picture, and `clouds original` draws all of them, as the game itself does. Both look the same.

![The options on a PC](docs/pictures/pc-menu.jpg)

### Buttons

| | GBA | PC keyboard | Switch controller | Single Joy-Con, sideways |
| --- | --- | --- | --- | --- |
| Move | D-pad | Arrows | Left stick or D-pad | Stick |
| A, B | A, B | X, Z | A, B (or Y) | Right and lowest button |
| L, R | L, R | Q, W | L, R (or ZL, ZR) | SL, SR |
| Start | Start | Enter | + | + or - |
| Select | Select | Backspace, C or D | - or X | Press the stick |
| Formations | | I, J, K, L | Right stick | |
| Full screen | | F11 | | |

On a PC, Xbox, PlayStation, Switch and GameCube controllers (with the USB adapter) work. Each one that's connected is the next player.

![The game on an LG TV](docs/pictures/tv-game.jpg)

On an LG TV, its remote is player 1: the arrows move, OK is A and channel down is B. Channel up is Start, and pressing it twice quickly opens
the options. Back and Home leave the game, which keeps running. On a remote with colored buttons, red is Start, green Select and yellow R, and blue
opens the options.
On a keyboard connected to the TV, Enter is A and Space is Start; the other keys are as on a PC. A controller, a keyboard or a phone plays better, as
the remote has no L, R, Select or formations without colored buttons.

The TV's screen saver stays away while someone plays on a phone or controller. Two minutes after the last button it may come, as usual.

### The Android app

| Looking for the game | GBA only | GBA + TV, held upright |
| --- | --- | --- |
| ![Looking for the game](docs/pictures/phone-searching.jpg) | ![The GBA alone](docs/pictures/phone-gba.jpg) | ![The TV's picture above the GBA](docs/pictures/phone-gba-tv.jpg) |

Held sideways, here with the stick instead of the D-pad:

| Looking for the game | GBA only |
| --- | --- |
| ![Looking for the game](docs/pictures/phone-wide-searching.jpg) | ![The GBA alone](docs/pictures/phone-wide-gba.jpg) |

| GBA + TV, outside | GBA + TV, in a cave |
| --- | --- |
| ![The TV's picture](docs/pictures/phone-wide-tv.jpg) | ![The GBA, with the TV's picture in the corner](docs/pictures/phone-wide-gba-tv.jpg) |

- **Touch buttons**, or a game controller. The touch buttons go away while you use a controller, and come back when you touch the screen.
- **D-pad or stick**: the small button by the D-pad changes it. Drag from the stick as far as you like, and Link follows your finger.
- **C** with a direction puts the four Links in a formation, like the GameCube's C-stick.
- **The buttons fade away** after a minute without a touch, so they don't burn into an OLED screen. Touch the screen to get them back.
- **Tap the picture** for its options:

| Option | Choices |
| --- | --- |
| Screens | *GBA only* or *GBA + TV*, with the TV's sound |
| TV speed | *TV 30 FPS* or *TV 60 FPS* |
| Size | *Fill screen*, or *Even dots*: every dot equally large |
| Dots | *Sharp* or *Smooth* |
| Vibration | *Vibrate: auto* does what Android's settings say. *Vibrate: always* shakes the phone even if they have vibration off for games |

### A second Switch or PC

**Four Swords Screen** makes a second Switch, Switch 2 or PC a player's GBA. It has nothing of the game in it, and needs no disc or BIOS. Put
`four-swords-screen.nro` in the SD card's `switch` folder. The album's homebrew menu is enough for it. On a PC, start `four-swords-screen`
(`four-swords-screen.exe` on Windows, one file with everything in it), with the game's address after it if you like.

The buttons are those above. **Press the left stick** (SL and SR together on a sideways Joy-Con), touch the screen, or press F1 on a PC for its options:

| Option | Choices |
| --- | --- |
| Screens | *GBA*, **GBA + TV** or *Side by side* |
| TV Picture | **30 FPS** or *60 FPS* |
| GBA Size | **Fill screen** or *Even dots* |
| GBA Dots | **Sharp** or *Smooth* |
| Rumble | **On** or *Off* |
| Game's Address | Empty: it looks for the game by itself |

| Side by side | Options |
| --- | --- |
| ![Side by side](docs/pictures/screen-side-by-side.jpg) | ![The options](docs/pictures/screen-menu.jpg) |

It needs a network with a router. Two consoles can't connect directly yet.

### Saves

`saves/fsa-save.gci`, in the folder the game is started in. It has the same form as the Wii U's, so it should work on both, but that hasn't been tried.

More: [building and testing the game](translated/README.md), [the second screens](companion/README.md), [what's planned](docs/switch-android-plan.md).

## What's in this repository

| Folder | What's in it |
| --- | --- |
| `app/` | The Wii U app: what stands in for the GameCube around the game |
| `gba/` | The GBA emulator, as one library |
| `handheld/` | The Companion app for the 3DS |
| `companion/` | The second screens on Android, a Switch or a PC, for the game on PC and Switch |
| `translated/` | The game for PC, LG TV and Switch: its code translated from PowerPC |
| `setup/` | Prepares the game's code for the app, and makes the setup page that players use |
| `docs/` | Guides |
| `private/` | Your own disc, its code, saves and test results. **Never share this folder** |

- [How it works](docs/how-it-works.md)


## Who made what

- **PiersonMD** made Four Swords Adventures: Reunited, for the Wii U and 3DS: the GBA screens beside the game, the controllers, the graphics fixes and the setup page. Most of what's special about this started there.
- **ArnoldDeRuiter** added the PC, LG TV, Switch and Switch 2 versions, and the second screens for Android, Switch and PC. Claude, Anthropic's AI, wrote much of that code with them.

PiersonMD keeps the original to the Wii U and 3DS, as they can't test and maintain the others, and links to them from there. So please ask about the PC, LG TV, Switch and Android versions [here](../../issues), not there.

**Never share a finished build of the game**, for any machine. It has Nintendo's code in it. Everyone makes it from their own disc.

## License

GNU General Public License, version 3 or later. See [LICENSE](LICENSE), and [credits](docs/credits.md) for whose work this uses.


- [Whose work it's based on, and licenses](docs/credits.md)
