// What the rest of the app shares with the four GBAs. All of it can be used from any thread
#pragma once
#include <atomic>
#include <cstdint>
#include "../../companion/host.h"
#include "../gcn-recomp/runtime/hw/pad.h"

enum : uint32_t { KEY_A = 1, KEY_B = 2, KEY_SELECT = 4, KEY_START = 8, KEY_RIGHT = 16, KEY_LEFT = 32, KEY_UP = 64, KEY_DOWN = 128, KEY_R = 256, KEY_L = 512,
    KEY_MENU = 0x10000 };

extern CompanionHost devices; // Phones and the like that joined
extern std::atomic<uint32_t> gbaKeysHeld[4]; // Besides what g_pads has
extern std::atomic<uint32_t> gbasWanted; // Players with a controller, a bit each. FOUR_SWORDS_GBAS goes before it
extern std::atomic<int> gbaVolume; // Of the GBAs' tunes on the TV, from 0 to 10

bool gbasPossible(); // There's a BIOS
bool gbaPlugged(int port);
bool gbaInUse(int port); // Its player looks at it, instead of at the TV
bool gbaHasPicture(int port);
template <typename Use> uint32_t gbaPicture(int port, uint32_t seen, Use use); // use(240 by 160 dots of 15 bits), if there's a newer one than seen
void mixGbas(int16_t *out, int frames); // Adds their tunes to the TV's sound

inline uint32_t padKeys(const PadState &pad) { // A GameCube controller as a GBA's keys
    static const uint16_t map[10] = { PAD_A, PAD_B, PAD_Z | PAD_X, PAD_START, PAD_RIGHT, PAD_LEFT, PAD_UP, PAD_DOWN, PAD_R, PAD_L | PAD_Y };
    if (!pad.connected) return 0;
    uint32_t keys = 0;
    for (int k = 0; k < 10; k++) keys |= (pad.buttons & map[k]) ? 1u << k : 0;
    if (keys & 0xF0) return keys;
    const int x = pad.stick_x - 128, y = pad.stick_y - 128, most = std::max(abs(x), abs(y)); // The stick as eight equal directions
    if (x * x + y * y < 45 * 45) return keys;
    if (abs(x) * 1000 > most * 414) keys |= x > 0 ? KEY_RIGHT : KEY_LEFT;
    if (abs(y) * 1000 > most * 414) keys |= y > 0 ? KEY_UP : KEY_DOWN;
    return keys;
}

// One GBA's screen, and whether its player is looking at it. As app/source/gba-link/screen.h does it for the Wii U
class GbaScreen {
public:
    static const int WIDTH = 240, HEIGHT = 160, ROW = 256;
    std::atomic<bool> inUse{ false };
    std::atomic<uint32_t> count{ 0 }; // Of pictures

    void take(const uint32_t *frame) {
        uint16_t *to = pictures[newest ^ 1];
        for (int y = 0; y < HEIGHT; y++)
            for (int x = 0; x < WIDTH; x++) *to++ = frame[y * ROW + x] & 0x7FFF;
        {
            std::lock_guard<std::mutex> guard(lock);
            newest ^= 1;
            count++;
        }
        if (!inUse || changing || !(count & 3)) look(frame);
    }
    template <typename Use> uint32_t show(uint32_t seen, Use use) {
        std::lock_guard<std::mutex> guard(lock);
        if (count != seen) use(pictures[newest]);
        return count;
    }
    bool canRest() const { return hasWaited && !changing && !inUse && waiting; } // It only says to look at the TV

private:
    std::mutex lock;
    uint16_t pictures[2][WIDTH * HEIGHT] = {};
    int newest = 0, changing = 0; // For how many looks it has been the other way
    bool hasWaited = false, waiting = false;

    template <typename Each> static void eachSample(const uint32_t *frame, Each each) {
        for (int y = 0; y < HEIGHT; y++)
            for (int x = y % 7; x < WIDTH; x += 7) each(frame[y * ROW + x] & 0x7FFF);
    }
    void look(const uint32_t *frame) {
        // Plain means nearly all one color. A change counts once it lasts, as screens fade
        uint32_t common = 0;
        int votes = 0, same = 0, seen = 0;
        eachSample(frame, [&](uint32_t c) {
            if (!votes) common = c;
            votes += c == common ? 1 : -1;
        });
        eachSample(frame, [&](uint32_t c) { seen++, same += c == common; });
        const bool plain = same * 100 >= seen * 85;
        waiting = plain && common;
        if (waiting) hasWaited = true;
        const bool use = hasWaited && !plain;
        if (use == inUse) changing = 0;
        else if (++changing >= (use ? 6 : 20)) inUse = use, changing = 0;
    }
};
extern GbaScreen gbaScreens[4];
template <typename Use> uint32_t gbaPicture(int port, uint32_t seen, Use use) { return gbaScreens[port].show(seen, use); }
