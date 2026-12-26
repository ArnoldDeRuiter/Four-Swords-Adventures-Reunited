// The game only ever has one rumble, for player 1, as a real GBA can't. Here everyone can feel it, and whoever is hit has their own
#pragma once
#include <cstdint>
void startRumble(); // Once: makes sure that nothing rumbles under the HOME menu
void updateRumble(const int *controllers); // Once a frame. What each player last used: Wii Remotes 0-3, ports 4-7, the GamePad 8, or -1
void stopRumble(); // Until the next update
extern uint32_t rumbles, shakes, hits[4]; // For the reports: how often it began, how often for everyone, and for each player's hits
