// The TV's picture: the game, the GBA screens beside it, messages and the options menu. As app/source/graphics/tv.cpp on the Wii U.
// All of it is for the thread that draws
#pragma once
#include <cstdint>

extern uint32_t playersThere; // Whose controller is there, a bit each
extern uint32_t playersOnDevices; // Who sees their GBA on a device, so it isn't on the TV
extern bool showSpeed;

void placeGame(int width, int height, int rect[4]); // Where the game goes in the window: x, y, width, height
void drawTv(int width, int height); // Everything else, over it
void showMessage(const char *first, const char *second, int seconds, int player = -1);

struct MenuLine {
    const char *name, *value; // Without a value it's a bar
    int level, most;
};
static const int MENU_LINES = 7;
void showMenu(const MenuLine *lines, int count, int chosen);
void hideMenu();
