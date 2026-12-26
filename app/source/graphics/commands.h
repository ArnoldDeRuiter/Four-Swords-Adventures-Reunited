// The commands the game sends to its graphics chip: collected while it makes them, and drawn when it waits
#pragma once
#include "gx.h"
extern Gx gx; // What the chip was told so far
extern uint32_t skippedPictures, chipWasBusy, redrawnPictures; // For the reports
extern "C" uint8_t *game_pipe; // Where the game writes next
bool startCommands(); // Before the game starts, but after startDrawing
void runCommands(); // Draws all there is
void drawPiece(); // Draws for half a millisecond, or until a GBA has answered
bool drawingWaits(); // There's more to draw, which was left for when the game has nothing else to do
void replayPictures(int count); // For tests: draws frame1.bin and so on again, and measures how long it takes
