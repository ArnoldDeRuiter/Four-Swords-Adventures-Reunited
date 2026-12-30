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
    uint8_t type, player, version, flags; // The player from 1, or 0 if there's no place. The flags are only for companion/
};
enum : uint8_t { SHAKES = 1, IN_USE = 2 }; // Flags: the device shakes, and its GBA shows more than that one should look at the TV
// Among the buttons: it can play sound, it shows the TV's picture (tv.h) too, it wants 60 of those a second instead of 30, and the TV's
// sound (music.h)
static const uint32_t HEARS = 1 << 16, WATCHES = 1 << 17, FAST = 1 << 18, MUSIC = 1 << 19,
                      MENDS = 1 << 21; // It knows TV_MEND (tv.h), since 1.1.1. The touch screen is 20
static const uint32_t DRAWS = 1 << 12; // It can draw the TV's picture itself (drawn.h), and wants to. 23 and 24 (and 22) meant that with older forms, which were never public
static const uint32_t BENDS = 1 << 22; // It knows ground that a wave goes through, and rows of small things (drawn.h, drawn-rows.h)
static const uint32_t PACKS = 1 << 13; // It knows packed packets of the GBA's screen (screen.h)
static const uint32_t KEYS = 0xFF10CFFF; // What hidKeysHeld() uses: the buttons, the touch screen, a New 3DS's C-Stick (24 to 27) and the Circle Pad
static_assert(!(KEYS & (HEARS | WATCHES | FAST | MUSIC | MENDS | DRAWS | PACKS | BENDS)), "24 was the C-Stick to the right, held all the time");
struct State { // From the 3DS, 60 times a second
    uint8_t type, why; // What the system said when it lost the network the last time: its state and why (4 bits each)
    uint16_t number;
    uint32_t buttons;
    // For the report: how many of the TV's pictures were shown, and then pieces that came too late (8 bits), the most milliseconds between two
    // looks at the network (8), milliseconds of work for one picture (8), whether it has a third core (1), and its percent of the second (7)
    uint32_t shown, about;
    // Since 1.1.1, so it may be missing: how often the TV's sound ran dry and began again, blocks of it that never came, and packets that
    // couldn't be sent
    uint16_t begun, holes;
    uint32_t errors;
    // While it draws the TV's picture itself: what its graphics chip (16 bits up) and its processor need for one, in 10 us. May be missing too
    uint32_t drawing;
};
static const int OLD_STATE = 16, STATE_WITH_SOUND = 24;
