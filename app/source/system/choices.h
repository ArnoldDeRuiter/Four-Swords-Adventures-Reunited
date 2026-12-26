// What people choose in the options menu, remembered in choices.txt
#pragma once
enum PlayerOne { USES_GAMEPAD, USES_REMOTE, USES_GAMECUBE };
enum Rumble { FOR_PLAYER_ONE, FOR_EVERYONE, WHEN_HIT }; // The first two also have explosions and the like
const int MOST_VOLUME = 10;
struct Choices { // Each is the number of a word in choices.cpp and in the menu, but for the volume
    int sharp = true; // Pixel art with crisp pixels, or as smooth as on a GameCube
    int playerOne = USES_GAMEPAD; // Only the GamePad shows their GBA itself. With the others it's on the TV
    int rumble = WHEN_HIT; // The game's own options turn it off
    int remoteSound = true; // GBA tunes on the Wii Remotes' speakers, or else on the TV
    int remoteVolume = MOST_VOLUME; // From 1
    int showSpeed = false;
};
extern Choices choices;
void readChoices();
void saveChoices();
