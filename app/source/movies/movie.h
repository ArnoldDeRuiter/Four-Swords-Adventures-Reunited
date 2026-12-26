// Decodes a picture of the game's movies (THP): a baseline JPEG with 4:2:0 colors, in which FF bytes aren't escaped.
// The result is three textures of one byte per dot, in tiles of 8 by 4, as the game's own decoder makes them
#pragma once
#include <cstdint>
#include <cstring>

class MovieDecoder {
public:
    int width = 0, height = 0;
    // Zero, or the number the game's decoder gives for what's wrong
    int decode(const uint8_t *in, uint8_t *y, uint8_t *u, uint8_t *v) {
        if (in[0] != 0xFF || in[1] != 0xD8) return 3;
        in += 2;
        while (true) {
            if (in[0] != 0xFF) return 3;
            while (*in == 0xFF) in++;
            int marker = *in++, length = in[0] << 8 | in[1];
            const uint8_t *p = in + 2, *end = in + length;
            in = end;
            if (marker == 0xDB)
                while (p < end) {
                    if (*p & 0xFC) return 11;
                    int16_t *q = quant[*p++];
                    for (int i = 0; i < 64; i++) q[i] = *p++;
                }
            else if (marker == 0xC4)
                while (p < end) {
                    if (*p & 0xEE) return 11;
                    Table &t = tables[*p >> 4][*p & 1];
                    p = t.make(p + 1, *p >> 4);
                    if (!p) return 11;
                }
            else if (marker == 0xC0) {
                height = p[1] << 8 | p[2];
                width = p[3] << 8 | p[4];
                if (p[0] != 8 || p[5] != 3 || p[7] != 0x22 || p[10] != 0x11 || p[13] != 0x11 || (width | height) & 15) return 19;
                for (int i = 0; i < 3; i++) parts[i].quant = quant[p[8 + i * 3] & 3];
            }
            else if (marker == 0xDA) {
                if (p[0] != 3 || !width) return 12;
                for (int i = 0; i < 3; i++) parts[i].dc = &tables[0][p[2 + i * 2] >> 4 & 1], parts[i].ac = &tables[1][p[2 + i * 2] & 1];
                break;
            }
            else if (marker == 0xDD) {
                if (p[0] | p[1]) return 11;
            } // Restarts aren't used in this game
            else if (marker < 0xE0 || (marker > 0xEF && marker != 0xFE)) return 11;
        }
        data = in;
        at = 0;
        int last[3] = {};
        const int row = width * 4, half = row / 2; // Bytes in a row of tiles
        for (int my = 0; my < height / 16; my++) {
            for (int mx = 0; mx < width / 16; mx++) {
                uint8_t *to = y + my * row * 4 + mx * 64;
                block(parts[0], last[0], to, row);
                block(parts[0], last[0], to + 32, row);
                block(parts[0], last[0], to + row * 2, row);
                block(parts[0], last[0], to + row * 2 + 32, row);
                block(parts[1], last[1], u + my * half * 2 + mx * 32, half);
                block(parts[2], last[2], v + my * half * 2 + mx * 32, half);
            }
            if (at > 8 * 0x40000) return 0; // Damaged: far more than any picture has
        }
        return 0;
    }

private:
    static constexpr int FAST = 9;
    struct Table {
        uint32_t fast[1 << FAST]; // By the next bits: the value << 16, how far to skip << 8, and all its bits; 0 when it's longer
        int32_t limit[18], offset[17];
        uint8_t values[256];
        uint8_t was[272];
        bool ready = false;
        const uint8_t *make(const uint8_t *p, int ac) {
            int n = 0;
            for (int i = 0; i < 16; i++) n += p[i];
            if (n > 256) return nullptr;
            const uint8_t *end = p + 16 + n;
            if (ready && !memcmp(was, p, 16 + n)) return end; // Movies keep theirs
            memcpy(was, p, 16 + n);
            ready = true;
            memset(values, 0, sizeof(values));
            memcpy(values, p + 16, n);
            memset(fast, 0, sizeof(fast));
            int code = 0, k = 0;
            for (int bits = 1; bits <= 16; bits++) {
                offset[bits] = k - code;
                for (int i = 0; i < p[bits - 1]; i++, k++, code++) {
                    if (bits > FAST) continue;
                    int run = values[k] >> 4, size = values[k] & 15, rest = FAST - bits;
                    if (!ac) run = 0, size = values[k];
                    for (int x = 0; x < 1 << rest; x++) {
                        uint32_t &f = fast[(code << rest | x) & ((1 << FAST) - 1)];
                        if (size && size <= rest) {
                            int value = x >> (rest - size);
                            if (!(value >> (size - 1))) value -= (1 << size) - 1;
                            f = uint32_t(value) << 16 | run << 12 | (bits + size); // All of it
                        }
                        else f = uint32_t(run) << 12 | size << 8 | 0x80 | bits;
                    }
                }
                limit[bits] = code << (16 - bits);
                code <<= 1;
            }
            limit[17] = 0x7FFFFFFF;
            return end;
        }
    } tables[2][2];
    struct Part {
        int16_t *quant;
        const Table *dc, *ac;
    } parts[3];
    int16_t quant[4][64];
    const uint8_t *data;
    uint32_t at;

    // At least the next 25 bits, from the top
    uint32_t peek() const {
        uint32_t w;
        memcpy(&w, data + (at >> 3), 4);
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
        w = __builtin_bswap32(w);
#endif
        return w << (at & 7);
    }
    int extra(int size) {
        if (!size) return 0;
        uint32_t w = peek();
        at += size;
        int value = w >> (32 - size);
        return w >> 31 ? value : value - (1 << size) + 1;
    }
    // Gives the value, and how many zeros come before it
    int next(const Table &t, bool ac, int &run, int &size) {
        uint32_t w = peek(), f = t.fast[w >> (32 - FAST)];
        if (__builtin_expect(f && !(f & 0x80), 1)) {
            at += f & 0x3F;
            run = f >> 12 & 15;
            size = 1;
            return int32_t(f) >> 16;
        }
        if (f) {
            at += f & 0x3F;
            run = f >> 12 & 15;
            size = f >> 8 & 15;
            return extra(size);
        }
        int code = w >> 16, bits = FAST + 1;
        while (bits < 17 && code >= t.limit[bits]) bits++;
        if (bits > 16) {
            at += 16;
            run = size = 0;
            return 0;
        }
        uint8_t symbol = t.values[((code >> (16 - bits)) + t.offset[bits]) & 255];
        at += bits;
        run = ac ? symbol >> 4 : 0;
        size = symbol & 15;
        return extra(size);
    }

    void block(const Part &p, int &last, uint8_t *to, int row) {
        static const uint8_t order[64] = { 0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20,
            13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60,
            61, 54, 47, 55, 62, 63 };
        int run, size;
        last += next(*p.dc, false, run, size);
        int32_t c[64];
        uint32_t columns = 0, below = 0;
        int places = 0; // Which columns have anything, and which have more than their first
        int dc = last * p.quant[0], k = 1;
        for (; k < 64; k++) {
            int value = next(*p.ac, true, run, size);
            if (!size) {
                if (run != 15) break;
                k += 15;
                continue;
            }
            k += run;
            if (k > 63) break;
            if (!columns) memset(c, 0, sizeof(c));
            int place = order[k];
            c[place] = value * p.quant[k];
            columns |= 1 << (place & 7);
            places |= place;
            if (place > 7) below |= 1 << (place & 7);
        }
        if (!columns) {
            // One color
            uint32_t color = clamp(((dc + 4) >> 3) + 128) * 0x01010101u;
            uint32_t *a = (uint32_t *)to, *b = (uint32_t *)(to + row);
            for (int i = 0; i < 8; i++) a[i] = b[i] = color;
            return;
        }
        c[0] = dc;
        columns |= 1;
        inverse(c, columns, below, places < 32, to, row);
    }

    static int clamp(int v) { return unsigned(v) > 255 ? ~(v >> 31) & 255 : v; }
    // One direction of the transform, exact to 13 bits
    template <typename F> static void turn(int a, int b, int c, int d, int e, int f, int g, int h, int add, F out) {
        int z1 = (c + g) * 4433, t2 = z1 - g * 15137, t3 = z1 + c * 6270;
        int t0 = ((a + e) << 13) + add, t1 = ((a - e) << 13) + add;
        int s0 = t0 + t3, s3 = t0 - t3, s1 = t1 + t2, s2 = t1 - t2;
        int y1 = h + b, y2 = f + d, y3 = h + d, y4 = f + b, y5 = (y3 + y4) * 9633;
        y1 *= -7373;
        y2 *= -20995;
        y3 = y3 * -16069 + y5;
        y4 = y4 * -3196 + y5;
        int o0 = h * 2446 + y1 + y3, o1 = f * 16819 + y2 + y4, o2 = d * 25172 + y2 + y3, o3 = b * 12299 + y1 + y4;
        out(s0 + o3, s1 + o2, s2 + o1, s3 + o0, s3 - o0, s2 - o1, s1 - o2, s0 - o3);
    }
    static void inverse(int32_t *c, uint32_t columns, uint32_t below, bool low, uint8_t *to, int row) {
        for (int x = 0; x < 8; x++) {
            if (!(columns >> x & 1)) continue;
            int32_t *p = c + x;
            if (!(below >> x & 1)) {
                int v = p[0] << 2;
                for (int y = 0; y < 64; y += 8) p[y] = v;
                continue;
            }
            auto put = [p](int a, int b, int c, int d, int e, int f, int g, int h) {
                p[0] = a >> 11;
                p[8] = b >> 11;
                p[16] = c >> 11;
                p[24] = d >> 11;
                p[32] = e >> 11;
                p[40] = f >> 11;
                p[48] = g >> 11;
                p[56] = h >> 11;
            };
            if (low) turn(p[0], p[8], p[16], p[24], 0, 0, 0, 0, 1 << 10, put);
            else turn(p[0], p[8], p[16], p[24], p[32], p[40], p[48], p[56], 1 << 10, put);
        }
        const int half = (128 << 18) + (1 << 17);
        for (int y = 0; y < 8; y++, c += 8, to += 8) {
            if (y == 4) to += row - 32;
            auto put = [to](int a, int b, int c, int d, int e, int f, int g, int h) {
                a >>= 18;
                b >>= 18;
                c >>= 18;
                d >>= 18;
                e >>= 18;
                f >>= 18;
                g >>= 18;
                h >>= 18;
                if (unsigned(a | b | c | d | e | f | g | h) > 255)
                    a = clamp(a), b = clamp(b), c = clamp(c), d = clamp(d), e = clamp(e), f = clamp(f), g = clamp(g), h = clamp(h);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
                ((uint32_t *)to)[0] = a << 24 | b << 16 | c << 8 | d;
                ((uint32_t *)to)[1] = e << 24 | f << 16 | g << 8 | h;
#else
                to[0] = a;
                to[1] = b;
                to[2] = c;
                to[3] = d;
                to[4] = e;
                to[5] = f;
                to[6] = g;
                to[7] = h;
#endif
            };
            if (columns < 16) turn(c[0], c[1], c[2], c[3], 0, 0, 0, 0, half, put); // Often the finest are empty
            else turn(c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], half, put);
        }
    }
};
