// What the app hears from the game, and tells it. The game's side is on its own thread
#pragma once
#include <atomic>
#include <cstdint>

// A formation of the four Links, for which the game has the C-Stick
enum : uint32_t { FORMATION_UP = 1, FORMATION_DOWN = 2, FORMATION_LEFT = 4, FORMATION_RIGHT = 8 };
extern std::atomic<uint32_t> formationsWanted[4];
extern std::atomic<uint32_t> gameFrames;

// Rumble. The game doesn't say who it's for, so it also looks at whose hearts went down
extern std::atomic<bool> gameShakes; // The game wants it now
extern std::atomic<uint32_t> gameShakeCount; // How often it began, as some last a single frame
extern std::atomic<uint32_t> hitCount[4]; // How often each player was hit
extern std::atomic<int> hitLength[4]; // Milliseconds that the last one should be felt, or 0 if the game's options say no rumble
