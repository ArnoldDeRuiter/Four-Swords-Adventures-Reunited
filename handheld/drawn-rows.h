// Many small things in a row that only differ in their place and color, as in a waterfall's mist: hundreds of them, all of which move a little in each
// picture. Each is said as what's different from the same one in an earlier drawing that the 3DS surely has. That's mostly one byte for each number
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace Drawn {
struct Sprite { // The first corner, how far away the two next ones are (the fourth makes it a parallelogram), depth and alpha
    static const int NUMBERS = 8, FINE = 2048; // Steps from the middle of the picture to its edge. Depth: the upper 16 of its 24 bits
    int32_t v[NUMBERS];
};
typedef std::vector<Sprite> Sprites;
static const uint32_t MOST_SPRITES = 8192;

inline uint32_t folded(int32_t d) { return uint32_t(d) << 1 ^ uint32_t(d >> 31); } // 0 -1 1 -2 2 as 0 1 2 3 4
inline int32_t unfolded(uint32_t u) { return int32_t(u >> 1) ^ -int32_t(u & 1); }
static const uint32_t ALONE = 255; // Nothing like it was there: it's told from the one before it in this row

inline void writeSprites(const Sprites &before, const Sprites &is, std::vector<uint8_t> &to) {
    static const int REACH = 32;
    const auto off = [](const Sprite &a, const Sprite &b) {
        int o = 0;
        for (int i = 0; i < 6; i++) o += std::abs(a.v[i] - b.v[i]);
        return o + std::abs(a.v[6] - b.v[6]) / 2 + std::abs(a.v[7] - b.v[7]) / 4;
    };
    static const Sprite none = {};
    to.push_back(is.size() >> 8), to.push_back(is.size());
    int next = 0; // Which one it most likely is
    for (size_t i = 0; i < is.size(); i++) {
        const Sprite &s = is[i];
        int best = -1, least = 160; // Else it's another one
        const auto look = [&](int k) {
            if (k < 0 || k >= int(before.size())) return;
            const int o = off(s, before[k]);
            if (o < least) least = o, best = k;
        };
        look(next);
        if (least > 60) for (int k = 1; k <= REACH && least > 20; k++) look(next + k), look(next - k);
        const Sprite &from = best >= 0 ? before[best] : i ? is[i - 1] : none;
        to.push_back(best >= 0 ? folded(best - next) : ALONE);
        if (best >= 0) next = best + 1;
        for (int k = 0; k < Sprite::NUMBERS; k++) {
            const uint32_t d = folded(s.v[k] - from.v[k]);
            if (d < 255) to.push_back(d);
            else to.push_back(255), to.push_back(d >> 16), to.push_back(d >> 8), to.push_back(d);
        }
    }
}
inline bool readSprites(const Sprites &before, const uint8_t *p, uint32_t size, Sprites &to) {
    const uint8_t *const end = p + size;
    if (size < 2) return false;
    const uint32_t count = p[0] << 8 | p[1];
    p += 2;
    if (count > MOST_SPRITES || count * (1 + Sprite::NUMBERS) > size) return false;
    to.resize(count);
    static const Sprite none = {};
    int next = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (end - p < 1 + Sprite::NUMBERS) return false;
        const uint32_t which = *p++;
        const Sprite *from = i ? &to[i - 1] : &none;
        if (which != ALONE) {
            next += unfolded(which);
            if (next < 0 || next >= int(before.size())) return false;
            from = &before[next++];
        }
        for (int k = 0; k < Sprite::NUMBERS; k++) {
            if (p == end) return false;
            uint32_t d = *p++;
            if (d == 255) {
                if (end - p < 3) return false;
                d = p[0] << 16 | p[1] << 8 | p[2], p += 3;
            }
            to[i].v[k] = from->v[k] + unfolded(d);
        }
    }
    return p == end;
}
}
