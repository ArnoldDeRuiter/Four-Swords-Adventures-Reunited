// Who plays with what, and what each player presses
#pragma once
#include <cstdint>
// Buttons as the GBA numbers them, and one more
enum : uint32_t {
    KEY_A = 1,
    KEY_B = 2,
    KEY_SELECT = 4,
    KEY_START = 8,
    KEY_RIGHT = 0x10,
    KEY_LEFT = 0x20,
    KEY_UP = 0x40,
    KEY_DOWN = 0x80,
    KEY_MENU = 0x10000
};
uint32_t readControllers(); // What any of them holds down now; KEY_MENU is a right stick's click, or Start and Select together
extern int batteries[4]; // Of the Wii Remotes and Pro Controllers, from 0 to 4. -1 if it isn't known
void updatePlayers(); // Once a frame
extern uint32_t formationsWanted[4]; // By each player with a right stick (gamecube.h)
extern uint32_t buttonPresses[4]; // By each player, for the reports
extern char seatText[100]; // Who plays with what, in words
