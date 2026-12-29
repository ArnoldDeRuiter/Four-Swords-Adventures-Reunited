// What people choose in the options menu, remembered in choices.txt
#pragma once
enum PlayerOne { USES_BOTH, USES_CONTROLLER, USES_DEVICE }; // With both, the first device that joins is their GBA, and their controller still works
enum Rumble { FOR_PLAYER_ONE, FOR_EVERYONE, WHEN_HIT }; // The first two also have explosions and the like
static const int MOST_VOLUME = 10;
struct Choices { // Each is the number of a word in choices.cpp and in the menu, but for the volume
    int sharp = true; // Pixel art with crisp pixels, or as smooth as on a GameCube
    int fine = true; // Drawn at twice the GameCube's resolution, or at its own, which is less work for the graphics chip
    int playerOne = USES_BOTH;
#if defined(__SWITCH__) || defined(__WEBOS__)
    int phoneTv = false; // How large the TV's picture is that phones can show
#else
    int phoneTv = true;
#endif
    int rumble = WHEN_HIT; // The game's own options turn it off
    int gbaVolume = MOST_VOLUME; // Of the GBAs' tunes on the TV
    int showSpeed = false;
#ifdef FOUR_SWORDS_FAST_CLOUDS
    int fastClouds = true; // Leaves out what's outside the picture, or draws all of it as the game does
#endif
};
extern Choices choices;
void readChoices();
void saveChoices();
