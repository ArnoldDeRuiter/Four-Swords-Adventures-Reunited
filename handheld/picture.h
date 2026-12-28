// Unpacks the TV's picture for a 3DS: a JPEG of 320 by 240, or 640 for the screen's wide mode, with half the colors' detail (4:2:0), made for speed on
// the oldest 3DS. Each row of 16 lines stands by itself (a restart marker after each), so one that's lost harms no other.
// Nothing here needs a console
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#ifdef __ARM_FEATURE_SIMD32
#include <arm_acle.h>
#endif

class PictureReader {
public:
    static const int HEIGHT = 240, ROWS = 15;
    bool draws = true; // Only for measuring
    bool turned = false; // Before begin(): for planes() instead of piece()

    // Reads everything before the picture. Returns where the rows begin, or null if it's of another kind
    const uint8_t *begin(const uint8_t *p, const uint8_t *end) {
        for (p += 2; p + 4 < end;) {
            const int kind = p[1], size = p[2] << 8 | p[3];
            const uint8_t *d = p + 4, *next = p + 2 + size;
            if (p[0] != 0xFF || size < 2 || next > end) return nullptr;
            if (kind == 0xDB) while (next - d >= 65) readQuality(d);
            else if (kind == 0xC4) while (next - d >= 17 && readTable(d, next));
            else if (kind == 0xC0) {
                if (size < 17 || (d[1] << 8 | d[2]) != HEIGHT || (d[3] << 8 | d[4]) != 320 || d[5] != 3 || d[7] != 0x22 || d[10] != 0x11 || d[13] != 0x11)
                    return nullptr;
                for (int i = 0; i < 3; i++) quality[i] = d[8 + i * 3] & 3;
            }
            else if (kind >= 0xC1 && kind <= 0xCF) return nullptr;
            else if (kind == 0xDA) return next;
            p = next;
        }
        return nullptr;
    }
    // Reads a part of a row into a screen whose lines go upwards from the lower left corner
    void piece(const uint8_t *p, const uint8_t *end, int number, int from, int to, uint16_t *screen) {
        input = { p, end, 0, 0 };
        int before[3] = {};
        for (int x = from; x < to; x += 16) {
            for (int i = 0; i < 4; i++) block<false>(light[i], 8, 0, before[0]);
            const bool blue = block<false>(color[0], 8, 1, before[1]), red = block<false>(color[1], 8, 2, before[2]);
            uint16_t *to = screen + x * HEIGHT + HEIGHT - 1 - number * 16;
            if (!draws) continue;
            if (blue && red) draw<true>(to);
            else draw<false>(to);
        }
    }

    // The same into three planes for the 3DS's color chip (Y2R): the light of all dots, and blue and red of each four. They lie as the screen
    // does, a line for each column of the picture and upwards, so that the chip can write right into the screen's memory
    static const int LIGHTS = 320 * HEIGHT, COLORS = LIGHTS / 4;
    void planes(const uint8_t *p, const uint8_t *end, int number, int from, int to, uint8_t *lights, uint8_t *blue, uint8_t *red) {
        input = { p, end, 0, 0 };
        int before[3] = {};
        for (int x = from; x < to; x += 16) {
            for (int i = 0; i < 4; i++) {
                uint8_t *const at = lights + (x + (i & 1) * 8) * HEIGHT + HEIGHT - 8 - number * 16 - (i >> 1) * 8;
                block<true>(at, HEIGHT, 0, before[0]);
                dither(at);
            }
            const int where = x / 2 * (HEIGHT / 2) + HEIGHT / 2 - 8 - number * 8;
            block<true>(blue + where, HEIGHT / 2, 1, before[1]);
            block<true>(red + where, HEIGHT / 2, 2, before[2]);
        }
    }
    static const int MORE = 48; // What the chip should add to red and blue besides, in 32nds: with dither() that rounds them right
    static void convert(const uint8_t *lights, const uint8_t *blue, const uint8_t *red, uint16_t *screen, int gain = 256) { // What the chip does, if it can't be used
        for (int x = 0; x < 320; x++)
            for (int y = 0; y < HEIGHT; y++) {
                const int l = *lights++, i = x / 2 * (HEIGHT / 2) + y / 2, u = blue[i] - 128, v = red[i] - 128;
                const int r = limited(l + ((v * 359 + MORE * 8) >> 8)), g = limited(l - ((u * 88 + v * 183) >> 8)), b = limited(l + ((u * 454 + MORE * 8) >> 8));
                *screen++ = limited(r * gain >> 8) >> 3 << 11 | limited(g * gain >> 8) >> 2 << 5 | limited(b * gain >> 8) >> 3;
            }
    }

private:
    static uint32_t addAll(uint32_t a, uint32_t b) { // Four numbers of 8 bits
#ifdef __ARM_FEATURE_SIMD32
        return __uqadd8(a, b);
#else
        uint32_t r = 0;
        for (int i = 0; i < 32; i += 8) r |= uint32_t(std::min<uint32_t>((a >> i & 255) + (b >> i & 255), 255)) << i;
        return r;
#endif
    }
    static void dither(uint8_t *to) { // The screen has fewer steps than the picture, so neighbors round differently, which hides that
        for (int y = 0; y < 8; y++, to += HEIGHT) {
            uint32_t a, b;
            const uint32_t more = y & 1 ? 0x01020102 : 0x03000300;
            memcpy(&a, to, 4), memcpy(&b, to + 4, 4);
            a = addAll(a, more), b = addAll(b, more);
            memcpy(to, &a, 4), memcpy(to + 4, &b, 4);
        }
    }

    struct Table {
        uint16_t fast[512]; // Length and value for the next 9 bits, or 0 if it's longer
        int16_t whole[512]; // With the number after it: bits in all, zeros before it (4 bits each) and the number. 0 if that's longer
        int32_t most[18], shift[17];
        uint8_t values[256];
    } tables[2][2]; // DC and AC, for light and color
    struct Step { // For each value in a block, in the order they come
        int32_t by; // With the transform's own factors
        uint32_t marks; // Where it goes (6 bits), then its column (8), its column again if it isn't in the first line (8), and whether it's in the lower half
    } steps[4][64];
    int quality[3];
    uint8_t light[4][64], color[2][64];
    struct Input { // While a block is read it's a copy, which the compiler can keep in the processor
        const uint8_t *at, *stop;
        uint32_t bits; // The next ones, from the top
        int count;

        void more() { // At least 25 bits. After the end, or a marker, come zeros
            while (count <= 24) {
                uint32_t b = 0;
                if (at < stop) {
                    b = *at;
                    if (b != 0xFF) at++;
                    else if (at + 1 < stop && !at[1]) at += 2;
                    else b = 0;
                }
                bits |= b << (24 - count);
                count += 8;
            }
        }
        int symbol(const Table &t) {
            if (count < 16) more();
            if (const int f = t.fast[bits >> 23]) {
                bits <<= f >> 8, count -= f >> 8;
                return f & 255;
            }
            const int32_t next = bits >> 16;
            int length = 10;
            while (length < 17 && next >= t.most[length]) length++;
            if (length > 16) return count = 0, bits = 0, 0; // Broken
            const int v = t.values[((next >> (16 - length)) + t.shift[length]) & 255];
            bits <<= length, count -= length;
            return v;
        }
        int number(int size) {
            if (!size) return 0;
            if (count < size) more();
            const int v = bits >> (32 - size);
            bits <<= size, count -= size;
            return v < 1 << (size - 1) ? v - (1 << size) + 1 : v;
        }
    } input;

    static int order(int i) {
        static const uint8_t all[64] = { 0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,
            7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47,
            55, 62, 63 };
        return all[i];
    }
    void readQuality(const uint8_t *&d) {
        static const float factor[8] = { 1, 1.387039845f, 1.306562965f, 1.175875602f, 1, 0.785694958f, 0.541196100f, 0.275899379f };
        Step *to = steps[*d++ & 3];
        for (int i = 0; i < 64; i++) {
            const int one = order(i), n = turned ? one % 8 * 8 + one / 8 : one;
            to[i].by = int32_t(*d++ * factor[n / 8] * factor[n % 8] * 512 + 0.5f); // 12 bits below the point, less 3 for the transform
            to[i].marks = n | 256u << (n % 8) | (n > 7 ? 65536u << (n % 8) : 0) | (n > 31 ? 1u << 24 : 0);
        }
    }
    bool readTable(const uint8_t *&d, const uint8_t *end) {
        Table &t = tables[*d >> 4 & 1][*d & 1];
        const uint8_t *lengths = d + 1;
        int all = 0;
        for (int i = 0; i < 16; i++) all += lengths[i];
        if (all > 256 || end - d < 17 + all) return false;
        d += 17;
        memset(&t, 0, sizeof(t));
        int code = 0, n = 0;
        for (int length = 1; length <= 16; length++) {
            t.shift[length] = n - code;
            for (int i = 0; i < lengths[length - 1]; i++, n++, code++) {
                t.values[n] = d[n];
                if (length <= 9)
                    for (int k = 0; k < 1 << (9 - length); k++) t.fast[(code << (9 - length) | k) & 511] = length << 8 | d[n];
            }
            t.most[length] = code << (16 - length);
            code <<= 1;
        }
        t.most[17] = 0x7FFFFFFF;
        for (int i = 0; i < 512; i++) {
            const int length = t.fast[i] >> 8, size = t.fast[i] & 15, zeros = t.fast[i] >> 4 & 15;
            if (!length || !size || length + size > 9) continue;
            int v = i >> (9 - length - size) & ((1 << size) - 1);
            if (v < 1 << (size - 1)) v -= (1 << size) - 1;
            t.whole[i] = v * 256 + zeros * 16 + length + size;
        }
        d += n;
        return true;
    }
    // Turned: each line that's written is one of the picture's columns, upwards. Returns whether it has only one color
    template <bool TURNED> bool block(uint8_t *to, int stride, int part, int &before) {
        const Table &dc = tables[0][part > 0], &ac = tables[1][part > 0];
        const Step *step = steps[quality[part]];
        Input in = input;
        before += in.number(in.symbol(dc) & 15);
        const int32_t first = before * step[0].by + (128 << 12) + (1 << 11);
        int32_t c[64];
        uint32_t marks = 0;
        for (int i = 1; i < 64; i++) {
            if (in.count < 16) in.more();
            int v;
            if (const int f = ac.whole[in.bits >> 23]) {
                // The number fits into the same 9 bits, as most do
                in.bits <<= f & 15, in.count -= f & 15;
                i += f >> 4 & 15;
                v = f >> 8;
            }
            else {
                const int s = in.symbol(ac);
                if (!(s & 15)) {
                    if (s != 0xF0) break;
                    i += 15;
                    continue;
                }
                i += s >> 4;
                v = in.number(s & 15);
            }
            if (i > 63) break;
            if (!marks) memset(c, 0, sizeof(c));
            const Step t = step[i];
            c[t.marks & 63] = v * t.by;
            marks |= t.marks;
        }
        input = in;
        if (!marks) { // One color, as much of the picture is
            if (!TURNED) return memset(to, limited(first >> 12), 64), true;
            const uint32_t four = limited(first >> 12) * 0x01010101u;
            for (int y = 0; y < 8; y++, to += stride) memcpy(to, &four, 4), memcpy(to + 4, &four, 4);
            return true;
        }
        c[0] = first;
        const uint32_t used = marks >> 8 & 255, columns = marks >> 16 & 255; // Which have any, and which more than their first
        if (marks >> 24) transform<false, TURNED>(c, columns, used, to, stride);
        else transform<true, TURNED>(c, columns, used, to, stride);
        return false;
    }
    static int limited(int v) {
#ifdef __arm__
        int r;
        asm("usat %0, #8, %1" : "=r"(r) : "r"(v));
        return r;
#else
        return v < 0 ? 0 : v > 255 ? 255 : v;
#endif
    }
    static int32_t times(int32_t v, int32_t by) {
#ifdef __ARM_FEATURE_SIMD32
        int32_t high; // The compiler would take the slower one that keeps all 64 bits
        asm("smmul %0, %1, %2" : "=r"(high) : "r"(v << 3), "r"(by << 13));
        return high;
#else
        return int64_t(v << 3) * (by << 13) >> 32;
#endif
    }
    template <int NEXT, bool HALF, class To> static void eight(const int32_t *c, To to) { // By Arai, Agui and Nakajima. Half: the last four are zero
        const int32_t c4 = HALF ? 0 : c[4 * NEXT], c5 = HALF ? 0 : c[5 * NEXT], c6 = HALF ? 0 : c[6 * NEXT], c7 = HALF ? 0 : c[7 * NEXT];
        const int32_t a = c[0] + c4, b = c[0] - c4, d = c[2 * NEXT] + c6, e = times(c[2 * NEXT] - c6, 92682) - d;
        const int32_t t0 = a + d, t3 = a - d, t1 = b + e, t2 = b - e;
        const int32_t z13 = c5 + c[3 * NEXT], z10 = c5 - c[3 * NEXT], z11 = c[NEXT] + c7, z12 = c[NEXT] - c7;
        const int32_t t7 = z11 + z13, z5 = times(z10 + z12, 121095), t6 = z5 - times(z10, 171254) - t7, t5 = times(z11 - z13, 92682) - t6,
                      t4 = z5 - times(z12, 70936) - t5;
        to(0, t0 + t7), to(7, t0 - t7);
        to(1, t1 + t6), to(6, t1 - t6);
        to(2, t2 + t5), to(5, t2 - t5);
        to(3, t3 + t4), to(4, t3 - t4);
    }
    static int dot(int32_t v) { // Without what's below the point, from 0 to 255
#ifdef __arm__
        int d;
        asm("usat %0, #8, %1, asr #12" : "=r"(d) : "r"(v));
        return d;
#else
        return limited(v >> 12);
#endif
    }
    template <bool HALF, bool TURNED> static void transform(int32_t *c, uint32_t columns, uint32_t used, uint8_t *to, int stride) {
        if (!TURNED) stride = 8;
        if (!columns) { // All lines are the same
            const auto put = [to](int x, int32_t v) { to[TURNED ? 7 - x : x] = dot(v); };
            if (used & 0xF0) eight<1, false>(c, put);
            else eight<1, true>(c, put);
            uint32_t a, b;
            memcpy(&a, to, 4), memcpy(&b, to + 4, 4);
            for (int y = 1; y < 8; y++) to += stride, memcpy(to, &a, 4), memcpy(to + 4, &b, 4);
            return;
        }
        if (!(used & 0xFE)) { // Each line has one color
            eight<8, HALF>(c, [to, stride](int y, int32_t v) {
                const uint32_t four = dot(v) * 0x01010101u;
                memcpy(to + y * stride, &four, 4), memcpy(to + y * stride + 4, &four, 4);
            });
            return;
        }
        for (int x = 0; x < 8; x++) {
            if (columns >> x & 1) eight<8, HALF>(c + x, [to = c + x](int y, int32_t v) { to[y * 8] = v; });
            else if ((used >> x & 1) || !x) for (int y = 1; y < 8; y++) c[y * 8 + x] = c[x];
        }
        if (used & 0xF0) lines<false, TURNED>(c, to, stride);
        else lines<true, TURNED>(c, to, stride);
    }
    template <bool HALF, bool TURNED> static void lines(const int32_t *c, uint8_t *to, int stride) {
        for (int y = 0; y < 8; y++, c += 8, to += stride) eight<1, HALF>(c, [to](int x, int32_t v) { to[TURNED ? 7 - x : x] = dot(v); });
    }
    // Two numbers with 16 bits each, for two dots. The processor adds and limits both at once
    static uint32_t both(int v) {
#ifdef __ARM_FEATURE_SIMD32
        uint32_t r;
        asm("pkhbt %0, %1, %1, lsl #16" : "=r"(r) : "r"(v));
        return r;
#else
        return (v & 0xFFFF) | uint32_t(v) << 16;
#endif
    }
    static uint32_t add(uint32_t a, uint32_t b) {
#ifdef __ARM_FEATURE_SIMD32
        return __usat16(__sadd16(a, b), 8);
#else
        return limited(int16_t(a + b)) | limited(int16_t((a >> 16) + (b >> 16))) << 16;
#endif
    }
    static uint32_t colors(uint32_t r, uint32_t g, uint32_t b) { return (r & 0xF800F8) << 8 | (g & 0xFC00FC) << 3 | (b >> 3 & 0x1F001F); }
    static void two(uint16_t *to, uint32_t dots) { // At once
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        dots = dots << 16 | dots >> 16; // Only in tests
#endif
        memcpy(to, &dots, 4);
    }
    struct Shift { uint32_t red, green, blue; }; // What a color adds to the light of two dots, one above the other
    static Shift shift(int u, int v) {
        u -= 128, v -= 128;
        const int r = small(v, 359) >> 8, g = -((small(u, 88) + small(v, 183)) >> 8), b = small(u, 454) >> 8;
        return { both(r), both(g), both(b) };
    }
    static int small(int a, int b) { // Without this the compiler makes it of shifts and additions
#ifdef __ARM_FEATURE_SIMD32
        int r;
        asm("smulbb %0, %1, %2" : "=r"(r) : "r"(a), "r"(b));
        return r;
#else
        return a * b;
#endif
    }
    static uint32_t apart(uint32_t v) {
#ifdef __ARM_FEATURE_SIMD32
        return __uxtb16(v);
#else
        return v & 0xFF00FF;
#endif
    }
    static uint32_t load(const uint8_t *l) { // Two by two dots: the lower two, then the upper two
        uint16_t low, high;
        memcpy(&low, l + 8, 2), memcpy(&high, l, 2);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        low = __builtin_bswap16(low), high = __builtin_bswap16(high); // Only in tests
#endif
        return low | uint32_t(high) << 16;
    }
    template <bool ONE> void draw(uint16_t *to) { // One: the light changes, but not the color
        // Two by two dots have the same color, but each its own light
        Shift s = shift(color[0][0], color[1][0]);
        for (int x = 0; x < 16; x += 2, to += HEIGHT * 2) {
            const uint8_t *l = light[x >> 3] + (x & 7), *b = color[0] + (x >> 1), *r = color[1] + (x >> 1);
            uint16_t *p = to;
            for (int y = 0; y < 8; y++, l += 16, b += 8, r += 8, p -= 2) {
                if (y == 4) l = light[2 + (x >> 3)] + (x & 7);
                if (!ONE) s = shift(*b, *r);
                const uint32_t dots = load(l), a = apart(dots), c = apart(dots >> 8);
                // The screen has fewer steps of each color than the picture, so neighbors round differently, which hides that
                const uint32_t a5 = a + 6, a6 = a + 3, c5 = c + 0x40002, c6 = c + 0x20001;
                two(p - 1, colors(add(a5, s.red), add(a6, s.green), add(a5, s.blue)));
                two(p + HEIGHT - 1, colors(add(c5, s.red), add(c6, s.green), add(c5, s.blue)));
            }
        }
    }
};
