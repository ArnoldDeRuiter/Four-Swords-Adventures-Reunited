// What the game's sound chip works out before a program goes to a GBA. Nothing here needs a console
#pragma once
#include <algorithm>
#include <cstdint>

inline uint32_t programKey(int color, int speed, uint32_t length) {
    // As the sound chip's program does it, after Dolphin's description
    uint16_t a, b;
    if (speed < 0) a = ((~speed + 3) << 1) | (color << 4);
    else if (!speed) a = (color << 1) | 0x70;
    else a = ((speed - 1) << 1) | (color << 4);
    const uint16_t size = (std::max<int32_t>((length + 7) & ~7, 0x200) - 0x200) >> 3;
    uint32_t t = (((uint32_t(size) << 16) | 0x3F80) & 0x3F80FFFF) << 1;
    t += uint32_t(int16_t(int8_t(t >> 8)) & size) << 16;
    b = t >> 16;
    a |= (size & 0x4000) >> 14;
    t = ((a & 0xFF) << 16) + ((b & 0xFF) << 16) + (b << 8);
    a |= ((t >> 8) & 0xFF00) | 0x8080;
    b |= 0x8080;
    const uint32_t mask = b & 0x200 ? 0x6F646573 : 0x6177614B;
    return (uint32_t(a) << 16 | b) ^ mask;
}
// The sound chip's part of starting a GBA. Returns the first key
inline uint32_t gbaKey(const uint8_t *c, int color, int speed, uint32_t length, uint32_t *second) {
    *second = programKey(color, speed, length);
    return (c[0] | c[1] << 8 | c[2] << 16 | uint32_t(c[3]) << 24) ^ 0x6F646573;
}
