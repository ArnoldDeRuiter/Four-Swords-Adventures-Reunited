// The game's picture once more, at the size a 3DS shows it. The graphics chip shrinks it, and nobody waits for that
#pragma once
#include <atomic>
#include <cstdint>
const int SMALL_WIDTH = 320, SMALL_HEIGHT = 240, SMALL_LINE = SMALL_WIDTH * 4;
extern std::atomic<int> smallEvery; // One of so many of the TV's frames, 0 for none, or -1 to only keep the last one for the menu

const uint8_t *newestSmall(); // For one thread: the newest that's done, or null if there's no new one. It stays as it is until
                              // the next. Red, green, blue and unused, a byte each

// --- For copies.cpp and tv.cpp ---
struct PartOf;
void drawSmall(const PartOf &game); // If one is due
void drawSmallAgain(); // While the game stands still for the menu: the last one, with the menu as it is now
void smallIsSent(); // After the chip was given all of that picture's commands
