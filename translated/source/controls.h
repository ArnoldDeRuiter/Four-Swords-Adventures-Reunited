// The controllers in people's hands, up to four. Each keeps its number while it's there
#pragma once
#include <cstdint>
union SDL_Event;

struct Controller { // As a GameCube one: the buttons of hw/pad.h, and sticks from -100 to 100
    bool there, weak; // Its battery is nearly empty
    bool click; // Of the left stick, or SL and SR together on a sideways Joy-Con. The app for a second screen opens its menu with it
    uint16_t buttons;
    int x, y, cx, cy;
};
void startControls();
bool controlsEvent(const SDL_Event &e); // True if it was for this
void readControls(Controller (&to)[4]);
void shakeControl(int number, bool on); // Each time around
extern const char *const MENU_HELP; // Which buttons open the menu
