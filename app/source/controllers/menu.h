// The options menu: any controller opens it, and the game stands still behind it
#pragma once
#include <cstdint>
bool updateMenu(
    uint32_t keys); // Once a frame, with what all controllers hold down. Returns if it's open, so that the game hears no buttons
void menuPictureShown(); // After each picture of the game, the only moment to stand still. Stays here while the menu is open
