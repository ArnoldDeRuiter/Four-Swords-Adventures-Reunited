// The game's disc, which is an ISO file in the app's folder
#pragma once
#include <cstdint>
const char *openDisc(); // game.iso, or else the first ISO there. Returns what's wrong, or null
uint32_t readDisc(uint8_t *to, uint32_t length, uint32_t offset); // 1 if all of it was read
void discDone(); // Tells the game that what it asked for is done
extern volatile uint32_t discReads;
extern volatile double discBytes;
