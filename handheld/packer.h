// Packs the TV's picture for a 3DS: a JPEG of 320 by 240 with half the colors' detail (4:2:0), made for speed. Each row of 16 lines
// stands by itself, so rows can be packed at the same time on different cores, and a lost one harms no other. handheld/picture.h
// unpacks it. A row is cut in two pieces, which stand by themselves too: see tv.h. Nothing here needs a console
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

class PicturePacker {
public:
    static const int WIDTH = 320, HEIGHT = 240, ROWS = 15, MOST_IN_ROW = 32768;
    uint8_t head[700]; // Comes before the first row
    int headSize = 0;

    int sharp = 0; // How much stronger edges get in pieces, in 32nds. Shrinking a picture makes it a little soft
    int color = 256; // How strong the colors get, in 256ths. Small colored things lose some, and a 3DS shows all colors weaker than a TV

    void begin(int quality) { // From 1 to 100, as in other programs
        static const uint8_t LIGHT[64] = { 16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55, 14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22,
            29, 51, 87, 80, 62, 18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92, 49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95,
            98, 112, 100, 103, 99 };
        static const uint8_t COLOR[64] = { 17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99,
            99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
            99, 99, 99 };
        static const float FACTOR[8] = { 1, 1.387039845f, 1.306562965f, 1.175875602f, 1, 0.785694958f, 0.541196100f, 0.275899379f };
        uint8_t *h = head;
        auto put = [&](std::initializer_list<int> bytes) { for (int b : bytes) *h++ = b; };
        put({ 0xFF, 0xD8, 0xFF, 0xDB, 0, 132 });
        for (int part = 0; part < 2; part++) {
            *h++ = part;
            // Eyes notice coarser colors much less than coarser light, which gets the room instead
            const int q = part ? std::max(1, quality * 3 / 4) : quality, scale = q < 50 ? 5000 / q : 200 - q * 2;
            uint8_t steps[64];
            for (int n = 0; n < 64; n++) {
                steps[n] = std::clamp(((part ? COLOR : LIGHT)[n] * scale + 50) / 100, 1, 255);
                // The transform gives 8 times too much, times these factors, with 2 bits below the point
                const float all = steps[n] * 8 * 4 * FACTOR[n / 8] * FACTOR[n % 8];
                parts[part].by[n] = 65536 / all + 0.5f;
                parts[part].least[n] = std::max(1, int(all / 2));
            }
            for (int i = 0; i < 64; i++) *h++ = steps[order(i)];
        }
        put({ 0xFF, 0xC0, 0, 17, 8, HEIGHT >> 8, HEIGHT & 255, WIDTH >> 8, WIDTH & 255, 3, 1, 0x22, 0, 2, 0x11, 1, 3, 0x11, 1 });
        for (int part = 0; part < 2; part++) {
            for (int ac = 0; ac < 2; ac++) {
                const uint8_t *lengths = LENGTHS[part * 2 + ac], *values = ac ? part ? COLOR_AC : LIGHT_AC : DC;
                int count = 0, code = 0;
                for (int i = 0; i < 16; i++) count += lengths[i];
                put({ 0xFF, 0xC4, (19 + count) >> 8, (19 + count) & 255, ac << 4 | part });
                memcpy(h, lengths, 16), h += 16;
                memcpy(h, values, count), h += count;
                Code *to = ac ? parts[part].ac : parts[part].dc;
                for (int length = 1, n = 0; length <= 16; length++, code <<= 1)
                    for (int i = 0; i < lengths[length - 1]; i++, n++) to[values[n]] = { uint16_t(code++), uint16_t(length) };
            }
        }
        put({ 0xFF, 0xDD, 0, 4, 0, WIDTH / 16, 0xFF, 0xDA, 0, 12, 3, 1, 0, 2, 0x11, 3, 0x11, 0, 63, 0 });
        headSize = h - head;
    }

    // Packs 16 lines of a part that's so many dots wide, into at most so many bytes. It leaves out fine details if there are too many. The dots
    // are red, green, blue and unused, a byte each. Several threads may do this at once.
    // Needs MOST_IN_ROW bytes to work in. Edges: on which sides the picture ends, so that no dots are there to compare with
    enum { LEFT = 1, RIGHT = 2, ABOVE = 4, BELOW = 8, ALONE = 15 };
    int piece(const uint8_t *dots, int bytesInLine, int width, uint8_t *to, int most, int edges = ALONE) const {
        int size = 0;
        int16_t lights[18 * LINE];
        if (sharp) sharpen(dots, bytesInLine, width, edges, lights);
        for (int details : { 64, 28, 10, 3, 1 }) {
            Writer w{ to };
            pack(w, dots, bytesInLine, width, details, sharp ? lights + LINE + 1 : nullptr);
            size = w.to - to;
            if (size <= most) return size;
        }
        return 0;
    }

private:
    struct Writer;
    void pack(Writer &w, const uint8_t *line, int bytesInLine, int width, int details, const int16_t *sharpened = nullptr) const {
        int before[3] = {};
        int32_t light[4][64], color[2][64];
        for (int x = 0; x < width; x += 16, line += 64) {
            for (int i = 0; i < 4; i++) {
                const uint8_t *p = line + (i & 1) * 32 + (i >> 1) * 8 * bytesInLine;
                split(p, bytesInLine, this->color, light[i], color[0] + (i & 1) * 4 + (i >> 1) * 32, color[1] + (i & 1) * 4 + (i >> 1) * 32);
                if (!sharpened) continue;
                const int16_t *from = sharpened + x + (i & 1) * 8 + (i >> 1) * 8 * LINE;
                for (int y = 0; y < 8; y++, from += LINE)
                    for (int k = 0; k < 8; k++) light[i][y * 8 + k] = from[k];
            }
            for (int i = 0; i < 4; i++) block(w, light[i], parts[0], before[0], details);
            for (int i = 0; i < 2; i++) block(w, color[i], parts[1], before[1 + i], details);
        }
        w.end();
    }

    static const int LINE = WIDTH / 2 + 2; // Pieces are at most half as wide as the picture
    static int lightOf(const uint8_t *d) { return (d[0] * 19595 + d[1] * 38470 + d[2] * 7471 + 8192) >> 14; } // 2 bits below the point
    void sharpen(const uint8_t *dots, int bytesInLine, int width, int edges, int16_t *to) const {
        // Each dot moves away from the four around it. The new ones stand one line and one dot into the room
        int16_t before[18 * LINE];
        for (int y = 0; y < 18; y++) {
            const int line = std::clamp(y - 1, edges & ABOVE ? 0 : -1, edges & BELOW ? 15 : 16);
            const uint8_t *from = dots + line * bytesInLine;
            int16_t *l = before + y * LINE;
            for (int x = 0; x < width; x++) l[x + 1] = lightOf(from + x * 4);
            l[0] = edges & LEFT ? l[1] : lightOf(from - 4);
            l[width + 1] = edges & RIGHT ? l[width] : lightOf(from + width * 4);
        }
        for (int y = 1; y < 17; y++) {
            const int16_t *l = before + y * LINE;
            int16_t *t = to + y * LINE;
            for (int x = 1; x <= width; x++)
                t[x] = std::clamp(l[x] + (((l[x] * 4 - l[x - 1] - l[x + 1] - l[x - LINE] - l[x + LINE]) * sharp + 16) >> 5), 0, 1020) - 512;
        }
    }

    struct Code {
        uint16_t bits, length;
    };
    struct Part {
        int32_t by[64], least[64]; // What to multiply with, and what's not zero after that
        Code dc[16], ac[256];
    } parts[2] = {};

    struct Writer {
        uint8_t *to;
        uint32_t bits = 0; // From the top
        int count = 0;
        void add(uint32_t value, int length) { // Up to 24
            bits |= value << (32 - length) >> count;
            count += length;
            while (count >= 8) {
                const uint8_t b = bits >> 24;
                *to++ = b;
                if (b == 0xFF) *to++ = 0;
                bits <<= 8;
                count -= 8;
            }
        }
        void end() {
            if (count) add((1 << (8 - count)) - 1, 8 - count);
        }
    };

    static int order(int i) {
        static const uint8_t all[64] = { 0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21,
            28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };
        return all[i];
    }
    static int stronger(int v, int by) { return std::clamp((v * by + 128) >> 8, -510, 510); }
    // Light of 8 by 8 dots, and the colors of each four together. All with 2 bits below the point
    static void split(const uint8_t *p, int bytesInLine, int strong, int32_t *light, int32_t *blue, int32_t *red) {
        for (int y = 0; y < 8; y += 2, p += bytesInLine * 2, light += 16, blue += 8, red += 8) {
            const uint8_t *q = p + bytesInLine;
            for (int x = 0; x < 8; x += 2) {
                int r = 0, g = 0, b = 0;
                auto dot = [&](const uint8_t *d) {
                    r += d[0], g += d[1], b += d[2];
                    return ((d[0] * 19595 + d[1] * 38470 + d[2] * 7471 + 8192) >> 14) - 512;
                };
                light[x] = dot(p + x * 4), light[x + 1] = dot(p + x * 4 + 4);
                light[x + 8] = dot(q + x * 4), light[x + 9] = dot(q + x * 4 + 4);
                blue[x / 2] = stronger((r * -11059 + g * -21709 + b * 32768 + 32768) >> 16, strong);
                red[x / 2] = stronger((r * 32768 + g * -27439 + b * -5329 + 32768) >> 16, strong);
            }
        }
    }
    static int32_t times(int32_t v, int32_t by) { return int64_t(v << 3) * (by << 13) >> 32; }
    template <int NEXT> static void eight(int32_t *c) { // By Arai, Agui and Nakajima
        const int32_t s0 = c[0] + c[7 * NEXT], d0 = c[0] - c[7 * NEXT], s1 = c[NEXT] + c[6 * NEXT], d1 = c[NEXT] - c[6 * NEXT],
                      s2 = c[2 * NEXT] + c[5 * NEXT], d2 = c[2 * NEXT] - c[5 * NEXT], s3 = c[3 * NEXT] + c[4 * NEXT], d3 = c[3 * NEXT] - c[4 * NEXT];
        const int32_t a = s0 + s3, b = s0 - s3, d = s1 + s2, e = s1 - s2, z = times(e + b, 46341);
        c[0] = a + d, c[4 * NEXT] = a - d, c[2 * NEXT] = b + z, c[6 * NEXT] = b - z;
        const int32_t t0 = d3 + d2, t1 = d2 + d1, t2 = d1 + d0, z5 = times(t0 - t2, 25080), z2 = times(t0, 35468) + z5, z4 = times(t2, 85627) + z5,
                      z3 = times(t1, 46341), z11 = d0 + z3, z13 = d0 - z3;
        c[5 * NEXT] = z13 + z2, c[3 * NEXT] = z13 - z2, c[NEXT] = z11 + z4, c[7 * NEXT] = z11 - z4;
    }
    static int bitsOf(uint32_t v) { return 32 - __builtin_clz(v); }
    static void number(Writer &w, const Code &c, uint32_t v, bool negative, int size) { // The code, then the number, in one go
        // Below zero all of its bits are the other way round
        w.add(uint32_t(c.bits) << size | (v ^ (negative ? (1u << size) - 1 : 0)), c.length + size);
    }
    static void block(Writer &w, int32_t *c, const Part &part, int &before, int details) {
        for (int i = 0; i < 8; i++) eight<1>(c + i * 8);
        for (int i = 0; i < 8; i++) eight<8>(c + i);
        const int dc = (c[0] * part.by[0] + 32768) >> 16, more = dc - before;
        before = dc;
        if (more) {
            const uint32_t v = std::abs(more);
            const int size = bitsOf(v);
            number(w, part.dc[size], v, more < 0, size);
        }
        else w.add(part.dc[0].bits, part.dc[0].length);
        int zeros = 0;
        for (int i = 1; i < details; i++) {
            const int n = order(i), size = std::abs(c[n]);
            if (size < part.least[n]) {
                zeros++;
                continue;
            }
            const int v = (size * part.by[n] + 32768) >> 16;
            if (!v) {
                zeros++;
                continue;
            }
            for (; zeros > 15; zeros -= 16) w.add(part.ac[0xF0].bits, part.ac[0xF0].length);
            const int bits = bitsOf(v);
            number(w, part.ac[zeros << 4 | bits], v, c[n] < 0, bits);
            zeros = 0;
        }
        if (zeros || details < 64) w.add(part.ac[0].bits, part.ac[0].length);
    }

    // The codes that every JPEG program knows
    static constexpr uint8_t LENGTHS[4][16] = { { 0, 1, 5, 1, 1, 1, 1, 1, 1 }, { 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 125 },
        { 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1 }, { 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 119 } };
    static constexpr uint8_t DC[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
    static constexpr uint8_t LIGHT_AC[162] = { 1, 2, 3, 0, 4, 17, 5, 18, 33, 49, 65, 6, 19, 81, 97, 7, 34, 113, 20, 50, 129, 145,
        161, 8, 35, 66, 177, 193, 21, 82, 209, 240, 36, 51, 98, 114, 130, 9, 10, 22, 23, 24, 25, 26, 37, 38, 39, 40, 41, 42, 52,
        53, 54, 55, 56, 57, 58, 67, 68, 69, 70, 71, 72, 73, 74, 83, 84, 85, 86, 87, 88, 89, 90, 99, 100, 101, 102, 103, 104, 105,
        106, 115, 116, 117, 118, 119, 120, 121, 122, 131, 132, 133, 134, 135, 136, 137, 138, 146, 147, 148, 149, 150, 151, 152,
        153, 154, 162, 163, 164, 165, 166, 167, 168, 169, 170, 178, 179, 180, 181, 182, 183, 184, 185, 186, 194, 195, 196, 197,
        198, 199, 200, 201, 202, 210, 211, 212, 213, 214, 215, 216, 217, 218, 225, 226, 227, 228, 229, 230, 231, 232, 233, 234,
        241, 242, 243, 244, 245, 246, 247, 248, 249, 250 };
    static constexpr uint8_t COLOR_AC[162] = { 0, 1, 2, 3, 17, 4, 5, 33, 49, 6, 18, 65, 81, 7, 97, 113, 19, 34, 50, 129, 8, 20,
        66, 145, 161, 177, 193, 9, 35, 51, 82, 240, 21, 98, 114, 209, 10, 22, 36, 52, 225, 37, 241, 23, 24, 25, 26, 38, 39, 40,
        41, 42, 53, 54, 55, 56, 57, 58, 67, 68, 69, 70, 71, 72, 73, 74, 83, 84, 85, 86, 87, 88, 89, 90, 99, 100, 101, 102, 103,
        104, 105, 106, 115, 116, 117, 118, 119, 120, 121, 122, 130, 131, 132, 133, 134, 135, 136, 137, 138, 146, 147, 148, 149,
        150, 151, 152, 153, 154, 162, 163, 164, 165, 166, 167, 168, 169, 170, 178, 179, 180, 181, 182, 183, 184, 185, 186, 194,
        195, 196, 197, 198, 199, 200, 201, 202, 210, 211, 212, 213, 214, 215, 216, 217, 218, 226, 227, 228, 229, 230, 231, 232,
        233, 234, 242, 243, 244, 245, 246, 247, 248, 249, 250 };
};
