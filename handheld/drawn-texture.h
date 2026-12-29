// Turns one of the game's textures, as it came (drawn-maker.h), into one for the 3DS's graphics chip. Nothing here needs a console
#pragma once
#include <vector>
#include "../app/source/graphics/gx_front.h"
#include "drawn.h"

namespace Drawn {
struct Texture {
    int w = 0, h = 0, format = 0; // The format as the 3DS counts them: 0 has 32 bits, 2 is 5551, 5 grey with alpha, 9 the same with 4 bits each
    int wrapS = 0, wrapT = 0; // 0 stops at the edge, 2 repeats, 3 mirrors
    bool smooth = false;
};
static const int STRENGTH = 295; // Colors are that much stronger, in 256ths, as in the pictures that the Wii U packs: a 3DS shows all of them weaker than a TV

inline uint32_t stronger(uint32_t c) { // Red highest, then green, blue and alpha
    const int r = c >> 24, g = c >> 16 & 255, b = c >> 8 & 255, light = (r * 77 + g * 150 + b * 29) >> 8;
    const auto more = [&](int v) { return uint32_t(std::min(255, std::max(0, light + ((v - light) * STRENGTH >> 8)))); };
    return more(r) << 24 | more(g) << 16 | more(b) << 8 | (c & 255);
}
inline uint32_t to5551(uint32_t c) { return (c >> 27) << 11 | (c >> 19 & 31) << 6 | (c >> 11 & 31) << 1 | (c >> 7 & 1); }
inline int bytesOf(int format) { return format == 0 ? 4 : format == 9 ? 1 : 2; }

// The 3DS shows the game at about half its size. With a texture of half the size too, and a quarter, its chip has much less to read, and no dots are left out
inline int smallerOnes(int w, int h) { return std::min(w, h) >= 32 ? 2 : std::min(w, h) >= 16 ? 1 : 0; }
inline void halve(const uint8_t *from, int w, int h, int format, uint8_t *to) {
    const int bytes = bytesOf(format);
    // In the order of a Z, four dots in a row are a square, and four blocks make one of the next
    for (int y = 0; y < h / 8; y++)
        for (int x = 0; x < w / 8; x++, from += 64 * bytes) {
            uint8_t *o = to + ((y / 2 * (w / 16) + x / 2) * 64 + (y % 2 * 2 + x % 2) * 16) * bytes;
            for (int i = 0; i < 16; i++, o += bytes) {
                uint32_t sum[4] = {};
                if (format == 0) {
                    const uint8_t *const p = from + i * 16;
                    const uint32_t alpha = p[0] + p[4] + p[8] + p[12];
                    for (int k = 1; k < 4; k++) o[k] = alpha ? (p[k] * p[0] + p[4 + k] * p[4] + p[8 + k] * p[8] + p[12 + k] * p[12] + alpha / 2) / alpha : p[k];
                    o[0] = (alpha + 2) / 4;
                }
                else if (format == 2) {
                    uint16_t c[4], v = 0;
                    memcpy(c, from + i * 8, 8);
                    for (uint16_t d : c) if (d & 1) sum[0] += d >> 11, sum[1] += d >> 6 & 31, sum[2] += d >> 1 & 31, sum[3]++;
                    if (sum[3] >= 2) v = (sum[0] + sum[3] / 2) / sum[3] << 11 | (sum[1] + sum[3] / 2) / sum[3] << 6 | (sum[2] + sum[3] / 2) / sum[3] << 1 | 1;
                    memcpy(o, &v, 2);
                }
                else if (format == 5) {
                    const uint8_t *const p = from + i * 8;
                    o[0] = (p[0] + p[2] + p[4] + p[6] + 2) / 4, o[1] = (p[1] + p[3] + p[5] + p[7] + 2) / 4;
                }
                else {
                    const uint8_t *const p = from + i * 4;
                    for (int k = 0; k < 4; k++) sum[0] += p[k] >> 4, sum[1] += p[k] & 15;
                    o[0] = (sum[0] + 2) / 4 << 4 | (sum[1] + 2) / 4;
                }
            }
        }
}
// How much of the 3DS's memory it will take there, or a little more
inline uint32_t roomFor(const uint8_t *raw, uint32_t size) {
    In in = { raw, raw + size };
    const int format = in.one(), paletteFormat = in.one();
    in.one();
    const int order = in.one(), w = in.two(), h = in.two(), colors = in.two();
    in.two();
    uint32_t across = 8, down = 8;
    while (int(across) < w) across *= 2;
    while (int(down) < h) down *= 2;
    int bytes = format == 6 || order != 0xE4 ? 4 : 2;
    if (bytes == 2 && (format == 5 || colors)) // With something that's only half to be seen through it needs 32 bits
        for (const uint8_t *p = in.p, *const end = colors ? in.p + colors : raw + size; p + 1 < end; p += 2) {
            const int alpha = GxFront::fade(p[0] << 8 | p[1], colors ? paletteFormat : 2) & 255;
            if (alpha && alpha != 255) {
                bytes = 4;
                break;
            }
        }
    uint32_t all = 0;
    for (int i = 0; i <= smallerOnes(across, down); i++) all += across * down * bytes >> i * 2;
    return all + 256;
}
inline bool largest(const uint8_t *raw, uint32_t size, Texture &t, std::vector<uint8_t> &out);
// The texture, and then the smaller ones
inline bool texture(const uint8_t *raw, uint32_t size, Texture &t, std::vector<uint8_t> &out) {
    if (!largest(raw, size, t, out)) return false;
    size_t from = 0;
    for (int i = 0, w = t.w, h = t.h; i < smallerOnes(t.w, t.h); i++, w /= 2, h /= 2) {
        const size_t bytes = w * h * bytesOf(t.format);
        out.resize(from + bytes + bytes / 4);
        halve(&out[from], w, h, t.format, &out[from + bytes]);
        from += bytes;
    }
    return true;
}
inline bool largest(const uint8_t *raw, uint32_t size, Texture &t, std::vector<uint8_t> &out) {
    In in = { raw, raw + size };
    const int format = in.one(), paletteFormat = in.one(), how = in.one(), order = in.one(), w = in.two(), h = in.two(), colors = in.two();
    in.two();
    const uint8_t *const palette = in.p, *const data = in.p + colors;
    if (in.bad || !w || !h || w > 512 || h > 512 || format > 14 || size != 12u + colors + GxFront::textureBytes(w, h, format)) return false;
    static const uint8_t wraps[4] = { 0, 2, 3, 0 };
    t = {};
    t.wrapS = wraps[how & 3], t.wrapT = wraps[how >> 2 & 3], t.smooth = how >> 4 & 1;
    for (t.w = 8; t.w < w;) t.w *= 2;
    for (t.h = 8; t.h < h;) t.h *= 2;

    // Its dots in blocks of 8 by 8, each in the order of a Z within a Z
    static uint8_t places[64];
    if (!places[63])
        for (int i = 0; i < 64; i++) places[((i >> 1 & 1) | (i >> 2 & 2) | (i >> 3 & 4)) * 8 + ((i & 1) | (i >> 1 & 2) | (i >> 2 & 4))] = i;
    const bool plain = order == 0xE4; // Red from red and so on
    if (format == 8 && plain && w == t.w && h == t.h) {
        // Most are of this kind: 16 colors, in blocks of 8 by 8 too
        uint32_t c[16];
        bool solid = true;
        for (int i = 0; i < 16; i++) {
            c[i] = stronger(GxFront::fade(palette[i * 2] << 8 | palette[i * 2 + 1], paletteFormat));
            solid &= !(c[i] & 255) || (c[i] & 255) == 255;
        }
        t.format = solid ? 2 : 0;
        out.resize(t.w * t.h * bytesOf(t.format));
        const uint8_t *p = data;
        uint32_t whole[16];
        uint16_t half[16];
        for (int i = 0; i < 16; i++) whole[i] = c[i], half[i] = to5551(c[i]);
        const auto fill = [&](auto *to, const auto *from) {
            for (int block = 0; block < t.w * t.h / 64; block++, to += 64)
                for (int i = 0; i < 64; i += 2, p++) to[places[i]] = from[*p >> 4], to[places[i + 1]] = from[*p & 15];
        };
        solid ? fill((uint16_t *)out.data(), half) : fill((uint32_t *)out.data(), whole);
        return true;
    }
    static Gx g; // It finds the texture through the game's memory, which is only this one here
    static const uint8_t *memory;
    memory = raw;
    g.memory = [](uint32_t a) { return memory + a; };
    static std::vector<uint32_t> px;
    px.assign(w * h, 0);
    const GxFront::Texture from = { uint32_t(data - raw), w, h, format, paletteFormat, uint32_t(palette - raw), 0, 0, false };
    if (!GxFront::decode(g, from, px.data(), w)) return false;
    bool grey = true, solid = true, few = true;
    for (uint32_t &c : px) {
        if (!plain) c = (c >> (24 - (order & 3) * 8) & 255) << 24 | (c >> (24 - (order >> 2 & 3) * 8) & 255) << 16 | (c >> (24 - (order >> 4 & 3) * 8) & 255) << 8 | (c >> (24 - (order >> 6) * 8) & 255);
        grey &= (c >> 16) == (c >> 24) * 257;
        grey &= (c >> 24) == (c >> 8 & 255);
        solid &= !(c & 255) || (c & 255) == 255;
        few &= !((c ^ c >> 4) & 0x0F0F0F0F);
    }
    if (!grey) for (uint32_t &c : px) c = stronger(c);
    t.format = grey ? few ? 9 : 5 : solid ? 2 : 0;
    const int bytes = bytesOf(t.format);
    out.resize(t.w * t.h * bytes);
    for (int y = 0; y < t.h; y++) {
        // Past its size the last ones go on, or all of a tiny one again
        const uint32_t *const line = &px[(h < 8 ? y % h : std::min(y, h - 1)) * w];
        uint8_t *const row = &out[(y / 8 * t.w * 8) * bytes];
        for (int x = 0; x < t.w; x++) {
            const uint32_t c = line[w < 8 ? x % w : std::min(x, w - 1)];
            uint8_t *const to = row + (x / 8 * 64 + places[y % 8 * 8 + x % 8]) * bytes;
            if (t.format == 0) memcpy(to, &c, 4);
            else if (t.format == 9) *to = (c >> 12 & 15) << 4 | (c >> 4 & 15);
            else {
                const uint16_t v = t.format == 2 ? to5551(c) : c & 0xFFFF;
                memcpy(to, &v, 2);
            }
        }
    }
    return true;
}

// Which parts of a map are on the screen. The game draws all of a room each time, and most of it is outside
class Parts {
public:
    static const int PART = 48; // Corners: whole triangles and whole squares
    void make(const Dot *dots, int count) {
        boxes.clear();
        for (int from = 0; from < count; from += PART) {
            Box b;
            for (int k = 0; k < 3; k++) b.least[k] = 1e9f, b.most[k] = -1e9f;
            for (int i = from; i < std::min(count, from + PART); i++) {
                Dot d = dots[i];
                for (int k = 0; k < 3; k++) b.least[k] = std::min(b.least[k], float(d.number(k))), b.most[k] = std::max(b.most[k], float(d.number(k)));
            }
            boxes.push_back(b);
        }
    }
    // Tells run(first, count) for each row of corners to draw. A small gap is drawn too, as beginning anew costs more
    template <typename Run> void seen(const Draw &d, const MeshHead &h, Run run, const Ground *g = nullptr) const { // With the ground, those that it may move into sight too
        float by[2][3], more[2] = {};
        for (int i = 0; i < 2 && g; i++) for (int k = 0; k < 3; k++) more[i] += fabsf(d.place[i][k]) * g->most[k] / 8;
        for (int i = 0; i < 2; i++) for (int k = 0; k < 3; k++) by[i][k] = ldexpf(d.place[i][k], -h.shifts[k]);
        int from = -1, to = 0;
        for (int n = 0; n < int(boxes.size()); n++) {
            const Box &b = boxes[n];
            bool out = false;
            for (int i = 0; i < 2; i++) {
                float least = d.place[i][3], most = least;
                for (int k = 0; k < 3; k++) {
                    const float p = by[i][k] * b.least[k], q = by[i][k] * b.most[k];
                    least += std::min(p, q), most += std::max(p, q);
                }
                out |= least - more[i] > 1.01f || most + more[i] < -1.01f;
            }
            if (out) continue;
            if (from >= 0 && n - to > 1) run(from * PART, (to - from) * PART), from = -1;
            if (from < 0) from = n;
            to = n + 1;
        }
        if (from >= 0) run(from * PART, std::min<int>(h.count, to * PART) - from * PART);
    }
private:
    struct Box { float least[3], most[3]; };
    std::vector<Box> boxes;
};
}
