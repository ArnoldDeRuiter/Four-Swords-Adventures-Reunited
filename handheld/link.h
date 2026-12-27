// What the Wii U and a 3DS send each other, besides the GBA's screen (screen.h). All numbers are big-endian, as on the Wii U
#pragma once
#include <cstdint>

static const uint32_t GAME_ID = 0x00F5A100; // Both sides only see networks with this number
static const uint8_t KIND = 1, CHANNEL = 1; // The channel is one of the data's, not of the radio's
static const char PASSWORD[] = "four swords companion";
static const int MOST_BYTES = 1478; // In a packet

enum : uint8_t { STATE = 4, SEAT = 7 }; // A packet's first byte. 5 and 6 are in screen.h, 8 in sound.h, 9 and 10 in tv.h, 11 in music.h

static const uint8_t VERSION = 1; // Goes up when both apps have to be new. The 3DS says so if it isn't the same
struct Seat { // Twice a second, from the game
    uint8_t type, player, version, unused; // The player from 1, or 0 if there's no place
};
// Among the buttons: it can play sound, it shows the TV's picture (tv.h) too, it wants 60 of those a second instead of 30, and the TV's
// sound (music.h)
static const uint32_t HEARS = 1 << 16, WATCHES = 1 << 17, FAST = 1 << 18, MUSIC = 1 << 19;
struct State { // From the 3DS, 60 times a second
    uint8_t type, why; // What the system said when it lost the network the last time: its state and why (4 bits each)
    uint16_t number;
    uint32_t buttons;
    // For the report: how many of the TV's pictures were shown, and then pieces that came too late (8 bits), the most milliseconds between two
    // looks at the network (8), milliseconds of work for one picture (8), whether it has a third core (1), and its percent of the second (7)
    uint32_t shown, about;
};
