// One GBA's screen: turns its pictures into textures for the TV, and works out whether the player is looking at it.
//
// While a player is on the TV, their GBA shows a nearly plain picture that says so. There's no need to draw that 60 times a
// second, which leaves more time for the GBAs that are in use.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <malloc.h>
#include <coreinit/cache.h>

class GbaScreen {
public:
    static const int WIDTH = 240, HEIGHT = 160, ROW = 256; // The chip wants rows of 256
    std::atomic<uint32_t *> shown{ nullptr }; // The newest picture
    std::atomic<bool> inUse{ false };
    uint32_t count = 0; // Of pictures
    int blackFor = 0; // Pictures

    void convert(const uint32_t *frame) {
        // From 5 bits each of red, green and blue, with red the lowest, to what the graphics chip reads
        if (!pictures[0])
            for (uint32_t *&p : pictures) p = (uint32_t *)memalign(256, ROW * HEIGHT * 4);
        static const Colors colors;
        uint32_t *to = pictures[++count & 3];
        for (int y = 0; y < HEIGHT; y++) {
            const uint32_t *in = frame + y * ROW;
            uint32_t *out = to + y * ROW;
            for (int x = 0; x < WIDTH; x += 8) {
                asm volatile("dcbz 0,%0" : : "b"(out + x) : "memory"); // All of it is written, so don't read it first
                for (int k = x; k < x + 8; k++) out[k] = colors.low[in[k] & 1023] | colors.high[in[k] >> 10 & 31];
            }
        }
        DCFlushRange(to, ROW * HEIGHT * 4);
        shown = to;
    }

    // One look in four is enough while the screen stays in use
    bool needsLook() const { return !inUse || changing || blackFor || !(count & 3); }

    void look(const uint32_t *frame) {
        // Plain means nearly all one color. A change counts once it lasts, as screens fade
        uint32_t common = 0;
        int votes = 0, same = 0, seen = 0, lit = 0;
        eachSample(frame, [&](uint32_t c) {
            if (!votes) common = c;
            votes += c == common ? 1 : -1;
            lit += (c & 0x739C) != 0;
        });
        eachSample(frame, [&](uint32_t c) {
            seen++;
            same += c == common;
        });
        plain = same * 100 >= seen * 85;
        waiting = plain && common;
        if (waiting) hasWaited = true;
        const bool use = hasWaited && !plain;
        if (use == inUse) changing = 0;
        else if (++changing >= (use ? 6 : 20)) {
            inUse = use;
            changing = 0;
        }
        litDots = lit;
        blackFor = lit > 60 ? 0 : blackFor + 1;
    }

    enum Pace { EVERY_FRAME, IN_USE, WAITING };
    Pace pace() const {
        if (!hasWaited || changing || (!plain && !inUse)) return EVERY_FRAME; // Something may be about to change
        return inUse ? IN_USE : waiting ? WAITING : EVERY_FRAME;
    }
    int litDots = 0; // Of those looked at

private:
    struct Colors {
        uint32_t low[1024], high[32]; // For the lowest 10 bits and the rest
        Colors() {
            for (uint32_t i = 0; i < 1024; i++) low[i] = full(i & 31) << 24 | full(i >> 5) << 16 | 0xFF;
            for (uint32_t i = 0; i < 32; i++) high[i] = full(i) << 8;
        }
        static uint32_t full(uint32_t v) { return v * 2 * 255 / 63; }
    };
    template <typename Each> static void eachSample(const uint32_t *frame, Each each) {
        for (int y = 0; y < HEIGHT; y++)
            for (int x = y % 7; x < WIDTH; x += 7) each(frame[y * ROW + x] & 0x7FFF);
    }
    uint32_t *pictures[4] = {}; // Four, as the graphics chip may still be reading the last ones
    bool hasWaited = false; // It has said to look at the TV before
    bool plain = false, waiting = false;
    int changing = 0; // For how many looks it has been the other way
};
