// The options menu. The game stands still while it's open
#pragma once
#include <cstdint>
bool updateMenu(uint32_t keys); // What anyone holds, with KEY_MENU for the menu itself. Returns if it's open
bool menuHoldsGame(); // The picture behind it has to be shown again and again
void menuPictureShown(); // The game has drawn one
void applyChoices();
