// Builds the Wii U graphics chip's (Latte) pixel shaders from a GameCube's color settings.
// Colors go from 0 to 1 instead of 0 to 255.
#pragma once
#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include "gx.h"

// Everything about the settings that changes the program itself, and not just its numbers
struct GxShaderKey {
    uint32_t v[60];
    bool operator<(const GxShaderKey &o) const { return memcmp(v, o.v, sizeof(v)) < 0; }
};

namespace GxAsm {
    struct Src {
        int sel = 248, chan = 0;
        bool neg = false, abs = false;
        float value = 0;
    }; // Registers from 0, uniforms from 256
    struct Op {
        int inst, dst, chan;
        bool write, clamp;
        Src s[3];
    };
    struct Val {
        int sel = 248;
        int ch[4] = { 0, 1, 2, 3 };
        bool neg = false, abs = false;
        float value = 0;
    }; // A source for several channels
}

struct GxShader {
    // Uniforms: the color registers (0 to 3), constants (4 to 7), then alpha test limits and depth to add (8),
    // and for each stage its texture coordinates' scale (16 up) and indirect matrix rows (32 up, two each)
    enum { COLORS = 0, CONSTANTS = 4, LIMITS = 8, WRAPS = 9, SCALES = 16, INDIRECT = 32, UNIFORMS = 64 };
    std::vector<uint32_t> code; // Little endian words
    std::vector<int> inputs; // What comes from the vertices, in register order: 0 and 1 are colors, 2 to 9 coordinates
    int registers = 0;
    bool kills = false, depth = false;
    std::string text; // For the assembler, to check

    static bool indirectOn(const Gx &g, int s) { return (g.bp[0] >> 16 & 7) && (g.bp[0x10 + s] & 0x17FE00); }
    static GxShaderKey key(const Gx &g, const bool(*projected)) {
        GxShaderKey k = {};
        int stages = (g.bp[0] >> 10 & 15) + 1;
        k.v[0] = stages | (g.bp[0] >> 16 & 7) << 8 | (g.bp[0xF5] & 15) << 16;
        k.v[1] = g.bp[0xF3] >> 16 & 0xFF;
        if (indirects(g)) k.v[2] = g.bp[0x27] & 0xFFFFFF;
        for (int i = 0; i < 8; i++) k.v[3] |= projected[i] << i;
        for (int i = 0; i < 8; i++) k.v[4 + i / 4] |= (g.bp[0xF6 + i] & 15) << (i % 4 * 4);
        for (int s = 0; s < stages; s++) {
            uint32_t order = g.bp[0x28 + s / 2] >> (s & 1 ? 12 : 0) & 0x3FF, ks = g.bp[0xF6 + s / 2] >> (s & 1 ? 14 : 4) & 0x3FF;
            const bool crisp = sharp && isPixelArt(g, s);
            k.v[8 + s * 3] = order | ks << 10 | scaled(g, s) << 20 | uint32_t(crisp) << 21;
            k.v[9 + s * 3] = g.bp[0xC0 + s * 2] & 0xFFFFFF;
            k.v[10 + s * 3] = g.bp[0xC1 + s * 2] & 0xFFFFFF;
            if (indirectOn(g, s))
                k.v[6] |= 1 << s, k.v[9 + s * 3] |= (g.bp[0x10 + s] & 3) << 24 | (g.bp[0x10 + s] >> 20 & 1) << 26,
                    k.v[10 + s * 3] |= ((g.bp[0x10 + s] >> 13 & 7) == 6) << 24 | ((g.bp[0x10 + s] >> 16 & 7) == 6) << 25;
        }
        for (int i = 0; i < 4; i++)
            for (int c = 0; c < 4; c++)
                if (uint32_t(g.colors[i][c]) > 255) k.v[6] |= 1 << ((c < 3 ? 16 : 20) + i);
        return k;
    }
    // Two of the color registers can come with the vertices, in place of their colors if no stage uses those. Then draws that
    // only differ in these registers can go to the chip together
    enum { CARRIED = 7, FIRST_CARRIED = 1 }; // Where the key says so, and the first of the two registers
    // Their second one can also bring a layer for one texture map, whose number plus one the key has from bit 8 on. The register's red
    // is then moved up by two for each layer, and by a half so that rounding can't reach the next one. (See "Stacks" in textures.cpp)
    static float withLayer(float red, int layer) { return red + 0.5f + 2 * layer; }
    static bool canCarry(const Gx &g) {
        for (int s = 0; s <= int(g.bp[0] >> 10 & 15); s++)
            if ((g.bp[0x28 + s / 2] >> (s & 1 ? 12 : 0) >> 7 & 7) < 2) return false;
        return true;
    }
    // Shows pixel art with crisp pixels instead of smoothing it all over. That's all the art with a palette of 256 colors; mist,
    // light and textures of shapes have other formats, and look better smooth
    static inline bool sharp = false;
    static bool isPixelArt(const Gx &g, int s) {
        const uint32_t order = g.bp[0x28 + s / 2] >> (s & 1 ? 12 : 0), map = order & 7;
        const uint32_t mode = g.bp[(map < 4 ? 0x80 : 0xA0) + (map & 3)], format = g.bp[(map < 4 ? 0x88 : 0xA8) + (map & 3)] >> 20 & 15;
        return (order & 64) && !indirectOn(g, s) && format == 8 && (mode >> 4 & 1);
    }
    static bool indirects(const Gx &g) {
        for (int s = 0; s <= int(g.bp[0] >> 10 & 15); s++)
            if (indirectOn(g, s)) return true;
        return false;
    }
    static uint32_t scaled(const Gx &g, int s) {
        // Whether coordinates count texels of another size than the stage's texture
        uint32_t order = g.bp[0x28 + s / 2] >> (s & 1 ? 12 : 0);
        if (!(order & 64)) return 0;
        int map = order & 7, coord = order >> 3 & 7;
        uint32_t size = g.bp[(map < 4 ? 0x88 : 0xA8) + (map & 3)];
        return (g.bp[0x30 + coord * 2] & 0xFFFF) != (size & 1023) || (g.bp[0x31 + coord * 2] & 0xFFFF) != (size >> 10 & 1023);
    }
    static void uniforms(const Gx &g, float (*u)[4]) {
        for (int i = 0; i < 4; i++)
            for (int k = 0; k < 4; k++) u[COLORS + i][k] = g.colors[i][k] / 255.0f, u[CONSTANTS + i][k] = g.constants[i][k] / 255.0f;
        u[WRAPS][0] = 255 / 256.0f;
        u[WRAPS][1] = 0.5f / 256;
        u[WRAPS][2] = 256 / 255.0f;
        u[WRAPS][3] = -0.5f / 255;
        u[LIMITS][0] = g.bp[0xF3] & 255;
        u[LIMITS][1] = g.bp[0xF3] >> 8 & 255;
        u[LIMITS][2] = (g.bp[0xF4] & 0xFFFFFF) / 16777215.0f;
        u[LIMITS][3] = 0;
        for (int s = 0; s <= int(g.bp[0] >> 10 & 15); s++) {
            uint32_t order = g.bp[0x28 + s / 2] >> (s & 1 ? 12 : 0);
            int map = order & 7, coord = order >> 3 & 7;
            uint32_t size = g.bp[(map < 4 ? 0x88 : 0xA8) + (map & 3)];
            float w = (size & 1023) + 1, h = (size >> 10 & 1023) + 1;
            u[SCALES + s][0] = ((g.bp[0x30 + coord * 2] & 0xFFFF) + 1) / w;
            u[SCALES + s][1] = ((g.bp[0x31 + coord * 2] & 0xFFFF) + 1) / h;
            u[SCALES + s][2] = w;
            u[SCALES + s][3] = h;
            // How far each part of the indirect texture's color moves the coordinates
            float m[2][4] = {};
            if (indirectOn(g, s)) indirectRows(g, s, m);
            for (int k = 0; k < 4; k++) u[INDIRECT + s * 2][k] = m[0][k] / w, u[INDIRECT + s * 2 + 1][k] = m[1][k] / h;
        }
    }
    static void indirectRows(const Gx &g, int s, float (*m)[4]) {
        // Texels moved for each part from 0 to 1 (alpha, blue, green), and moved always
        uint32_t c = g.bp[0x10 + s];
        int index = (c >> 9 & 3) - 1;
        if (index < 0 || (c >> 11 & 3)) return;
        const uint32_t *b = g.bp + 6 + index * 3;
        auto part = [](uint32_t v) { return (int32_t(v << 21) >> 21) / 1024.0f; };
        int exponent = int((b[0] >> 22 & 3) | (b[1] >> 22 & 3) << 2 | (b[2] >> 22 & 3) << 4) - 17;
        float scale = exponent >= 0 ? float(1ull << exponent) : 1.0f / float(1ull << -exponent), bias = (c >> 2 & 3) ? 1 : -128;
        for (int k = 0; k < 3; k++) {
            m[0][k] = part(b[k] & 0x7FF) * scale * 255;
            m[1][k] = part(b[k] >> 11 & 0x7FF) * scale * 255;
            if (c >> (4 + k) & 1) m[0][3] += m[0][k] / 255 * bias, m[1][3] += m[1][k] / 255 * bias;
        }
    }

    explicit GxShader(const GxShaderKey &k) {
        for (int i = 0; i < 128; i++) packed[i] = i;
        build(k.v);
        int next = 0, first = int(inputs.size());
        for (int i = 0; i < 128; i++)
            if (i < first || seen[i]) packed[i] = next++;
        code.clear();
        inputs.clear();
        clauses.clear();
        text.clear();
        registers = line = 0;
        build(k.v);
    }
    struct Tap {
        float x, y, weight;
    };
    // Not from the game: the sum of a texture's colors at some places around each dot, for a finer way to make it smaller (small-picture.cpp)
    explicit GxShader(const std::vector<Tap> &taps) {
        for (int i = 0; i < 128; i++) packed[i] = i;
        inputs = { 2 };
        const int count = int(taps.size()), SUM = count + 1;
        for (int i = 0; i < count; i++) {
            Group place = vec(ADD, 1 + i, 1, reg(0), fixed(taps[i].x));
            const Group down = vec(ADD, 1 + i, 2, reg(0), fixed(taps[i].y));
            place.insert(place.end(), down.begin(), down.end());
            emit(place);
        }
        for (int i = 0; i < count; i++) sample(1 + i, 1 + i, 0);
        for (int i = 0; i < count; i++)
            emit(i ? vec(MULADD, SUM, 15, reg(1 + i), fixed(taps[i].weight), reg(SUM), i == count - 1) : vec(MUL, SUM, 15, reg(1), fixed(taps[0].weight)));
        finish(SUM);
    }

private:
    enum {
        ADD = 0,
        MUL = 1,
        MAX = 3,
        SETE = 8,
        SETGT = 9,
        SETGE = 10,
        SETNE = 11,
        FRACT = 16,
        FLOOR = 20,
        MOV = 25,
        KILLE = 44,
        DOT4 = 80,
        RECIP = 102,
        MULADD = 0x110
    };
    typedef GxAsm::Src Src;
    typedef GxAsm::Op Op;
    typedef GxAsm::Val Val;
    typedef std::vector<Op> Group;
    struct Clause {
        bool texture;
        std::vector<uint32_t> words;
        std::string text;
    };
    std::vector<Clause> clauses;
    int line = 0, packed[128];
    bool seen[128] = {};
    int place(int r) {
        seen[r] = true;
        registers = std::max(registers, packed[r] + 1);
        return packed[r];
    }

    static bool same(const Val &a, const Val &b) {
        return a.sel == b.sel && a.value == b.value && a.neg == b.neg && (a.sel >= 248 || !memcmp(a.ch, b.ch, sizeof(a.ch)));
    }
    static Val fixed(float v) {
        Val r;
        r.sel = v == 0 ? 248 : v == 1 ? 249 : v == 0.5f ? 252 : 253;
        r.value = v;
        return r;
    }
    static Val reg(int n, const char *swizzle = "xyzw") {
        Val r;
        r.sel = n;
        for (int i = 0; i < 4; i++) {
            char c = swizzle[strlen(swizzle) == 1 ? 0 : i];
            r.ch[i] = c == 'w' ? 3 : c - 'x';
        }
        return r;
    }
    static Val minus(Val v) {
        v.neg = !v.neg;
        return v;
    }
    static Val without(int n) { // Its sign
        Val r = reg(n);
        r.abs = true;
        return r;
    }
    static Group vec(int inst, int dst, int mask, Val a, Val b = Val(), Val c = Val(), bool clamp = false) {
        Group g;
        const Val *v[3] = { &a, &b, &c };
        for (int i = 0; i < 4; i++)
            if (mask >> i & 1) {
                Op o = { inst, dst, i, true, clamp, {} };
                for (int k = 0; k < 3; k++)
                    o.s[k].sel = v[k]->sel,
                    o.s[k].chan = v[k]->sel == 253            ? i
                        : v[k]->sel >= 248 && v[k]->sel < 256 ? 0
                                                              : v[k]->ch[i],
                    o.s[k].neg = v[k]->neg, o.s[k].abs = v[k]->abs, o.s[k].value = v[k]->value;
                g.push_back(o);
            }
        return g;
    }
    static int sources(int inst) { return inst >= 0x100 ? 3 : inst == MOV || inst == FRACT || inst == FLOOR || inst == RECIP ? 1 : 2; }

    static bool fits(const Group &a, const Group &b) {
        // Whether two groups can run as one: no channel written twice, and every register channel read once a cycle
        int read[3][4], constants[2] = { -1, -1 };
        bool wrote[4] = {};
        int literals = 0;
        for (auto &c : read)
            for (int &r : c) r = -1;
        for (const Group *g : { &a, &b })
            for (const Op &o : *g) {
                if (o.inst == RECIP || o.inst == KILLE || o.inst == DOT4 || wrote[o.chan]) return false;
                wrote[o.chan] = true;
                for (int k = 0; k < sources(o.inst); k++) {
                    const Src &s = o.s[k];
                    if (s.sel < 128) {
                        int &r = read[k][s.chan];
                        if (r >= 0 && r != s.sel) return false;
                        r = s.sel;
                    }
                    else if (s.sel == 253) {
                        if (++literals > 4) return false;
                    }
                    else if (s.sel >= 256) {
                        int pair = s.sel * 2 + s.chan / 2, i = 0;
                        while (i < 2 && constants[i] >= 0 && constants[i] != pair) i++;
                        if (i == 2) return false;
                        constants[i] = pair;
                    }
                }
            }
        return true;
    }

    Clause &alu(size_t room) {
        // A clause holds at most 128 slots
        if (clauses.empty() || clauses.back().texture || clauses.back().words.size() / 2 + room > 120) clauses.push_back({ false, {}, "" });
        return clauses.back();
    }
    void emit(Group g) {
        std::sort(g.begin(), g.end(), [](const Op &a, const Op &b) {
            return (a.inst == RECIP) * 4 + a.chan < (b.inst == RECIP) * 4 + b.chan; // That one has a place of its own, after the others
        });
        Clause &c = alu(g.size() + 2);
        uint32_t literals[4] = {};
        int used = 0;
        char part[300];
        for (size_t i = 0; i < g.size(); i++) {
            Op o = g[i];
            if (o.write) o.dst = place(o.dst);
            else o.dst = 0;
            uint32_t w[2] = { i + 1 == g.size() ? 0x80000000u : 0, 0 };
            int n = sources(o.inst);
            const char *name = o.inst == ADD ? "ADD"
                : o.inst == MUL              ? "MUL"
                : o.inst == MAX              ? "MAX"
                : o.inst == SETE             ? "SETE"
                : o.inst == SETGT            ? "SETGT"
                : o.inst == SETGE            ? "SETGE"
                : o.inst == SETNE            ? "SETNE"
                : o.inst == FRACT            ? "FRACT"
                : o.inst == FLOOR            ? "FLOOR"
                : o.inst == MOV              ? "MOV"
                : o.inst == KILLE            ? "KILLE"
                : o.inst == DOT4             ? "DOT4"
                : o.inst == RECIP            ? "RECIP_IEEE"
                                             : "MULADD";
            char dst[16];
            snprintf(dst, sizeof(dst), "R%d.%c", o.dst, "xyzw"[o.chan]);
            int at = i
                ? snprintf(part, sizeof(part), "       %c: %s %s", o.inst == RECIP ? 't' : "xyzw"[o.chan], name, o.write ? dst : "____")
                : snprintf(
                      part, sizeof(part), "%5d  %c: %s %s", line, o.inst == RECIP ? 't' : "xyzw"[o.chan], name, o.write ? dst : "____");
            for (int k = 0; k < n; k++) {
                Src s = o.s[k];
                if (s.sel < 128) s.sel = place(s.sel);
                if (s.sel == 253)
                    s.chan = used++, memcpy(&literals[s.chan], &s.value, 4); // Literals take the words after the group in order
                uint32_t bits = s.sel | s.chan << 10 | s.neg << 12;
                if (k == 0) w[0] |= bits;
                else if (k == 1) w[0] |= bits << 13;
                else w[1] |= bits;
                const char *neg = s.neg ? "-" : "";
                const char *bar = s.abs ? "|" : "";
                if (s.sel < 128) at += snprintf(part + at, sizeof(part) - at, ", %s%sR%d.%c%s", neg, bar, s.sel, "xyzw"[s.chan], bar);
                else if (s.sel >= 256) at += snprintf(part + at, sizeof(part) - at, ", %sC%d.%c", neg, s.sel - 256, "xyzw"[s.chan]);
                else if (s.sel == 253)
                    at += snprintf(
                        part + at, sizeof(part) - at, ", %s(0x%08X, %.9gf).%c", neg, unsigned(literals[s.chan]), s.value, "xyzw"[s.chan]);
                else at += snprintf(part + at, sizeof(part) - at, ", %s%s", neg, s.sel == 248 ? "0.0f" : s.sel == 249 ? "1.0f" : "0.5f");
            }
            if (o.clamp) snprintf(part + at, sizeof(part) - at, " CLAMP");
            w[1] |= uint32_t(o.dst) << 21 | o.chan << 29 | uint32_t(o.clamp) << 31;
            if (o.inst >= 0x100) w[1] |= (o.inst & 31) << 13;
            else w[1] |= o.inst << 7 | o.write << 4 | o.s[0].abs | o.s[1].abs << 1;
            c.words.push_back(w[0]);
            c.words.push_back(w[1]);
            c.text += part;
            c.text += "\n";
        }
        for (int i = 0; i < (used + 1) / 2 * 2; i++) c.words.push_back(literals[i]);
        line++;
    }
    void emitBoth(std::vector<Group> a, std::vector<Group> b) {
        // Two lists of groups that don't depend on each other, except that both finish at the same time
        while (a.size() < b.size()) a.insert(a.begin(), Group());
        while (b.size() < a.size()) b.insert(b.begin(), Group());
        for (size_t i = 0; i < a.size(); i++) {
            if (a[i].empty() || b[i].empty()) {
                emit(a[i].empty() ? b[i] : a[i]);
                continue;
            }
            if (fits(a[i], b[i])) {
                Group g = a[i];
                g.insert(g.end(), b[i].begin(), b[i].end());
                emit(g);
                continue;
            }
            // The last ones write registers the other may still read, so those go through a spare one
            if (i + 1 == a.size() && a[i][0].dst == b[i][0].dst) {
                Group later = vec(MOV, a[i][0].dst, 7, reg(SPARE));
                for (Op &o : a[i]) o.dst = SPARE;
                emit(a[i]);
                emit(b[i]);
                emit(later);
            }
            else if (i + 1 == a.size()) {
                int to = a[i][0].dst;
                for (Op &o : a[i]) o.dst = SPARE;
                emit(a[i]);
                emit(b[i]);
                emit(vec(MOV, to, 7, reg(SPARE)));
            }
            else {
                emit(a[i]);
                emit(b[i]);
            }
        }
    }
    enum { SAMPLE = 16, SLOPE_ACROSS = 7, SLOPE_DOWN = 8 };
    void sharpen(int dst, int coord, int stage, bool isScaled, int map) {
        // Moves the coordinates to the middle of their texel, except for a last bit at its edge as wide as a pixel of the
        // picture, where the chip mixes it with the next one. Without that, pixels would have uneven sizes and flicker
        const Val scale = reg(256 + SCALES + stage), size = reg(256 + SCALES + stage, "zwzw");
        const Val from = isScaled ? reg(dst) : reg(coord);
        const Val fromLow = reg(from.sel, "xyxy"), sizeHigh = reg(size.sel, "zwzw");
        const int XY = 3, ZW = 12;
        auto both = [](Group a, const Group &b) {
            a.insert(a.end(), b.begin(), b.end());
            return a;
        };
        auto divide = [](int to, int chan, const Val &by) {
            Op o = { RECIP, to, chan, true, false, {} };
            o.s[0].sel = by.sel;
            o.s[0].chan = by.ch[chan];
            return Group{ o };
        };
        // T.xy: how many texels a pixel covers, from how the coordinates differ between neighbors, and then how sharp to be.
        // The zw parts: where between the middles of two texels it is, from 0 to 1, and where it should be. U.xy: a texel's size.
        // Every pixel art dot goes through this, so each step does as much as the chip can do at once
        sample(T, coord, map, SLOPE_ACROSS);
        sample(U, coord, map, SLOPE_DOWN);
        emit(vec(MAX, T, XY, without(T), without(U)));
        const Group place = vec(MULADD, SPARE, ZW, sizeHigh, fromLow, fixed(-0.5f));
        emit(both(isScaled ? both(vec(MUL, T, XY, reg(T), scale), place) : place, divide(U, 0, size)));
        emit(
            both(both(vec(MULADD, T, XY, reg(T), size, fixed(1 / 1024.0f)), vec(FRACT, U, ZW, reg(SPARE))), divide(U, 1, size))); // Never 0
        emit(both(vec(ADD, SPARE, ZW, reg(U), fixed(-0.5f)), divide(T, 0, reg(T))));
        emit(divide(T, 1, reg(T)));
        emit(vec(MAX, T, XY, reg(T), fixed(1))); // Art that is made smaller stays as it was
        emit(vec(MULADD, SPARE, ZW, reg(SPARE), reg(T, "xyxy"), fixed(0.5f), true));
        emit(vec(ADD, U, ZW, reg(SPARE), minus(reg(U))));
        emit(vec(MULADD, dst, XY, reg(U, "zwzw"), reg(U), from));
    }
    void sample(int dst, int src, int map, int inst = SAMPLE) {
        const bool layer = map == stacked;
        if (layer) emit(vec(MOV, src, 4, reg(LAYER, "x"))); // Nothing needs the third coordinate anymore
        const bool slope = inst != SAMPLE; // Those need all four parts of the source, or Cemu can't translate them
        if (clauses.empty() || !clauses.back().texture || clauses.back().words.size() / 4 >= 8) clauses.push_back({ true, {}, "" });
        Clause &c = clauses.back();
        dst = place(dst);
        src = place(src);
        c.words.insert(c.words.end(),
            { uint32_t(inst | map << 8 | src << 16),
                uint32_t(dst | 0 << 9 | 1 << 12 | 2 << 15 | 3 << 18) | (layer ? 0xB0000000u : 0xF0000000u),
                uint32_t(map << 15 | 0 << 20 | 1 << 23 | (slope || layer ? 2 : 4) << 26) | (slope ? 3u : 4u) << 29, 0 });
        char part[80];
        snprintf(part, sizeof(part), "%5d  %s R%d, R%d.xy%s, t%d, s%d%s\n", line++,
            inst == SAMPLE             ? "SAMPLE"
                : inst == SLOPE_ACROSS ? "GET_GRADIENTS_H"
                                       : "GET_GRADIENTS_V",
            dst, src,
            slope       ? "zw"
                : layer ? "z0"
                        : "00",
            map, map, layer ? " UNNORM(Z)" : "");
        c.text += part;
    }

    enum {
        REGS = 10,
        KONST = 14,
        TEXTURE = 18,
        T = 34,
        U = 35,
        SPARE = 36,
        WHERE = 37,
        MOVED = 38,
        STAGEK = 39,
        BUMP = 40,
        WRAPPED = 41,
        LAYER = 45
    }; // Wrapped: four of them
    int stacked = -1; // The texture map with layers

    std::vector<Group> combine(uint32_t e, int dst, int mask, Val a, Val b, Val c, Val d) {
        // d plus or minus the mix of a and b, with a bias and a scale
        std::vector<Group> out;
        const Val zero = fixed(0), one = fixed(1);
        bool minusMix = e >> 18 & 1, clamp = e >> 19 & 1;
        int bias = e >> 16 & 3, scale = e >> 20 & 3;
        bool noD = same(d, zero), last = !bias && !scale;
        auto put = [&](int inst, Val x, Val y = Val(), Val z = Val(), bool end = false) {
            out.push_back(vec(inst, end ? dst : T, mask, x, y, z, end && clamp));
        };
        auto sign = [&](Val v) { return minusMix ? minus(v) : v; };
        if (same(c, zero) || same(a, b)) b = c = zero;
        else if (same(c, one)) a = b, b = c = zero;
        if (same(c, zero)) {
            // Just a
            if (same(a, zero)) put(MOV, d, Val(), Val(), last);
            else if (noD) put(MOV, sign(a), Val(), Val(), last);
            else put(ADD, sign(a), d, Val(), last);
        }
        else if (same(a, zero)) {
            if (noD) put(MUL, sign(b), c, Val(), last);
            else put(MULADD, sign(b), c, d, last);
        }
        else {
            bool simple = same(b, zero);
            if (!simple) put(ADD, b, minus(a));
            Val difference = simple ? minus(a) : reg(T);
            if (noD && !minusMix) put(MULADD, difference, c, a, last);
            else {
                put(MULADD, difference, c, a);
                put(noD ? MOV : ADD, sign(reg(T)), d, Val(), last);
            }
        }
        if (bias) put(ADD, reg(T), fixed(bias == 1 ? 128 / 255.0f : -128 / 255.0f), Val(), !scale);
        if (scale) put(MUL, reg(T), fixed(scale == 1 ? 2 : scale == 2 ? 4 : 0.5f), Val(), true);
        return out;
    }
    void compare(uint32_t e, int dst, int mask, Val a, Val b, Val c, Val d, Val colorA, Val colorB) {
        // Adds c to d where a is above b, or the same
        int mode = e >> 20 & 3;
        bool each = mode == 3;
        int parts = each ? mask : mode == 0 ? 1 : mode == 1 ? 3 : 7;
        emit(vec(MULADD, T, parts, each ? a : colorA, fixed(255), fixed(0.5f)));
        emit(vec(MULADD, U, parts, each ? b : colorB, fixed(255), fixed(0.5f)));
        emit(vec(FLOOR, T, parts, reg(T)));
        emit(vec(FLOOR, U, parts, reg(U)));
        for (int k = 1; !each && k <= mode; k++)
            for (int r : { T, U }) emit(vec(MULADD, r, 1, reg(r, k == 1 ? "y" : "z"), fixed(k == 1 ? 256 : 65536), reg(r)));
        emit(vec((e >> 18 & 1) ? SETE : SETGT, T, each ? mask : 1, reg(T), reg(U)));
        emit(vec(MULADD, dst, mask, reg(T, each ? "xyzw" : "x"), c, d, e >> 19 & 1));
    }

    void wrap(int dst, int src, int mask) {
        // Mixing and the final color only see the lowest 8 bits of a value
        emit(vec(MULADD, dst, mask, reg(src), reg(256 + WRAPS, "x"), reg(256 + WRAPS, "y")));
        emit(vec(FRACT, dst, mask, reg(dst)));
        emit(vec(MULADD, dst, mask, reg(dst), reg(256 + WRAPS, "z"), reg(256 + WRAPS, "w")));
    }
    static bool goesOver(uint32_t e, bool noMix, bool noD, bool dOver) {
        // Whether a stage's result can be outside of 0 to 255
        if (e >> 19 & 1) return false;
        if (dOver) return true;
        int bias = e >> 16 & 3, scale = e >> 20 & 3;
        if (bias == 3) return !noD;
        if (bias) return true;
        if (noMix && scale != 1 && scale != 2) return false;
        return (e >> 18 & 1) || (scale == 3 ? false : scale ? true : !noD);
    }

    void build(const uint32_t *k) {
        int stages = k[0] & 255;
        auto order = [&](int s) { return k[8 + s * 3] & 0x3FF; };
        auto isSharp = [&](int s) { return k[8 + s * 3] >> 21 & 1; };
        auto konst = [&](int s) { return k[8 + s * 3] >> 10 & 0x3FF; };
        auto swapTable = [&](int t) {
            static char s[5];
            for (int i = 0; i < 4; i++) s[i] = "xyzw"[k[4 + t / 2] >> (t % 2 * 8 + i * 2) & 3];
            return s;
        };
        // The registers go in order: inputs, color registers, constants, textures, spare ones
        int where[10];
        for (int &x : where) x = -1;
        auto need = [&](int i) {
            if (where[i] < 0) where[i] = 0;
        };
        for (int s = 0; s < stages; s++) {
            int channel = order(s) >> 7 & 7;
            if (channel < 2) need(channel);
            if (order(s) & 64) need(2 + (order(s) >> 3 & 7));
            if (k[6] >> s & 1) need(2 + (k[2] >> ((k[9 + s * 3] >> 24 & 3) * 6 + 3) & 7));
        }
        if (k[CARRIED]) need(0), need(1);
        for (int i = 0; i < 10; i++)
            if (!where[i]) where[i] = int(inputs.size()), inputs.push_back(i);
        if (inputs.empty()) inputs.push_back(0);
        registers = int(inputs.size());

        stacked = int(k[CARRIED] >> 8) - 1;
        if (stacked >= 0) {
            const int color = where[1];
            emit(vec(MUL, LAYER, 1, reg(color), fixed(0.5f)));
            emit(vec(FLOOR, LAYER, 1, reg(LAYER)));
            emit(vec(MULADD, color, 1, reg(LAYER), fixed(-2), reg(color)));
            emit(vec(ADD, color, 1, reg(color), fixed(-0.5f)));
        }
        // Divide the coordinates that need it
        for (int i = 0; i < 8; i++)
            if (where[2 + i] >= 0 && (k[3] >> i & 1)) {
                Op o = { RECIP, T, 0, true, false, {} };
                o.s[0].sel = where[2 + i];
                o.s[0].chan = 2;
                emit({ o });
                emit(vec(MUL, where[2 + i], 3, reg(where[2 + i]), reg(T, "x")));
            }
        // Read every texture first: a stage that reads the same as an earlier one shares it
        int read[16];
        for (int s = 0; s < stages; s++) {
            read[s] = -1;
            if (!(order(s) & 64) || (k[6] >> s & 1)) continue;
            for (int e = 0; e < s; e++)
                if (read[e] >= 0 && (order(e) & 0x7F) == (order(s) & 0x7F)) read[s] = read[e];
            if (read[s] < 0) read[s] = TEXTURE + s;
        }
        for (int s = 0; s < stages; s++)
            if (read[s] == TEXTURE + s && (k[8 + s * 3] >> 20 & 1))
                emit(vec(MUL, read[s], 3, reg(where[2 + (order(s) >> 3 & 7)]), reg(256 + SCALES + s)));
        for (int s = 0; s < stages; s++)
            if (read[s] == TEXTURE + s && isSharp(s))
                sharpen(read[s], where[2 + (order(s) >> 3 & 7)], s, k[8 + s * 3] >> 20 & 1, order(s) & 7);
        for (int s = 0; s < stages; s++)
            if (read[s] == TEXTURE + s) sample(read[s], (k[8 + s * 3] >> 20 & 3) ? read[s] : where[2 + (order(s) >> 3 & 7)], order(s) & 7);
        // Then those moved by another texture
        for (int s = 0; s < stages; s++)
            if (k[6] >> s & 1) {
                int stage = k[9 + s * 3] >> 24 & 3, map = k[2] >> (stage * 6) & 7, from = where[2 + (k[2] >> (stage * 6 + 3) & 7)];
                sample(BUMP, from, map);
                for (int row = 0; row < 2; row++) {
                    Group g;
                    Val color = reg(BUMP, "wzyx"), m = reg(256 + INDIRECT + s * 2 + row);
                    for (int i = 0; i < 4; i++) {
                        Op o = { DOT4, WHERE, i, i == row, false, {} };
                        o.s[0].sel = i < 3 ? color.sel : 249;
                        o.s[0].chan = i < 3 ? color.ch[i] : 0;
                        o.s[1].sel = m.sel;
                        o.s[1].chan = i;
                        g.push_back(o);
                    }
                    emit(g);
                }
                if (k[9 + s * 3] >> 26 & 1) emit(vec(ADD, WHERE, 3, reg(WHERE), reg(MOVED)));
                emit(vec(MOV, MOVED, 3, reg(WHERE)));
                if (!(order(s) & 64)) continue;
                int coord = where[2 + (order(s) >> 3 & 7)];
                for (int i = 0; i < 2; i++)
                    if (!(k[10 + s * 3] >> (24 + i) & 1)) {
                        if (k[8 + s * 3] >> 20 & 1) emit(vec(MULADD, WHERE, 1 << i, reg(coord), reg(256 + SCALES + s), reg(WHERE)));
                        else emit(vec(ADD, WHERE, 1 << i, reg(WHERE), reg(coord)));
                    }
                read[s] = TEXTURE + s;
                sample(read[s], WHERE, order(s) & 7);
            }

        // Load the registers and constants that get used
        uint32_t loaded = 0, konstants = 0;
        for (int s = 0; s < stages; s++) {
            uint32_t c = k[9 + s * 3], a = k[10 + s * 3];
            for (int i = 0; i < 4; i++) {
                int v = c >> (i * 4) & 15;
                if (v < 8) loaded |= 1 << (v / 2);
                v = a >> (4 + i * 3) & 7;
                if (v < 4) loaded |= 1 << v;
            }
            int kc = konst(s) & 31, ka = konst(s) >> 5;
            if (kc >= 12) konstants |= 1 << (kc & 3);
            if (ka >= 16) konstants |= 1 << (ka & 3);
        }
        loaded |= 1 << (k[9 + (stages - 1) * 3] >> 22 & 3) | 1 << (k[10 + (stages - 1) * 3] >> 22 & 3);
        for (int i = 0; i < 4; i++)
            if (loaded >> i & 1) {
                const int color = i - FIRST_CARRIED;
                const bool carried = k[CARRIED] && (color == 0 || color == 1);
                emit(vec(MOV, REGS + i, 15, reg(carried ? where[color] : 256 + COLORS + i)));
            }
        for (int i = 0; i < 4; i++)
            if (konstants >> i & 1) emit(vec(MOV, KONST + i, 15, reg(256 + CONSTANTS + i)));

        uint32_t over = k[6] >> 16 & 255; // Registers that may hold more than 8 bits: 4 for the colors, 4 for the alphas
        for (int s = 0; s < stages; s++) {
            uint32_t ce = k[9 + s * 3], ae = k[10 + s * 3], wrapped = 0;
            for (int i = 0; i < 6; i++) {
                // The registers this stage mixes
                int v = i < 3 ? ce >> (4 + i * 4) & 15 : (ae >> (7 + (i - 3) * 3) & 7) * 2 + 1;
                if (v > 7) continue;
                int part = v / 2 + (v & 1) * 4;
                if (over >> part & 1 && !(wrapped >> part & 1)) wrap(WRAPPED + v / 2, REGS + v / 2, v & 1 ? 8 : 7), wrapped |= 1 << part;
            }
            int kc = konst(s) & 31, ka = konst(s) >> 5, channel = order(s) >> 7 & 7;
            std::string texels = swapTable(ae >> 2 & 3), lit = swapTable(ae & 3);
            auto pick = [&](const std::string &t, int alpha) { return alpha ? std::string(1, t[3]) : t; };
            auto texture = [&](int alpha) { return read[s] < 0 ? fixed(1) : reg(read[s], pick(texels, alpha).c_str()); };
            auto raster = [&](int alpha) { return channel < 2 ? reg(where[channel], pick(lit, alpha).c_str()) : fixed(0); };
            auto constant = [&](int sel) {
                if (sel < 8) return fixed((8 - sel) / 8.0f);
                if (sel < 12) return fixed(0);
                if (sel < 16) return reg(KONST + (sel & 3));
                return reg(KONST + (sel & 3), sel < 20 ? "x" : sel < 24 ? "y" : sel < 28 ? "z" : "w");
            };
            Val kcolor = constant(kc), kalpha = ka >= 12 && ka < 16 ? fixed(0) : constant(ka);
            // Constants that would need their own word go through a register, as groups have few of those
            if (kcolor.sel == 253) emit(vec(MOV, STAGEK, 7, kcolor)), kcolor = reg(STAGEK);
            if (kalpha.sel == 253) emit(vec(MOV, STAGEK, 8, kalpha)), kalpha = reg(STAGEK, "w");
            auto color = [&](int v, bool mixed = true) {
                if (v < 8) return reg((mixed && wrapped >> (v / 2 + (v & 1) * 4) & 1 ? WRAPPED : REGS) + v / 2, v & 1 ? "w" : "xyzw");
                switch (v) {
                    case 8: return texture(0);
                    case 9: return texture(1);
                    case 10: return raster(0);
                    case 11: return raster(1);
                    case 12: return fixed(1);
                    case 13: return fixed(0.5f);
                    case 14: return kcolor;
                }
                return fixed(0);
            };
            auto alpha = [&](int v, bool mixed = true) {
                return v < 4 ? reg((mixed && wrapped >> (v + 4) & 1 ? WRAPPED : REGS) + v, "w")
                    : v == 4 ? texture(1)
                    : v == 5 ? raster(1)
                    : v == 6 ? kalpha
                             : fixed(0);
            };
            Val ca = color(ce >> 12 & 15), cb = color(ce >> 8 & 15), cc = color(ce >> 4 & 15), cd = color(ce & 15, false);
            Val aa = alpha(ae >> 13 & 7), ab = alpha(ae >> 10 & 7), ac = alpha(ae >> 7 & 7), ad = alpha(ae >> 4 & 7, false);
            int colorTo = REGS + (ce >> 22 & 3), alphaTo = REGS + (ae >> 22 & 3);
            int cv = ce & 15, av = ae >> 4 & 7;
            bool colorOver = goesOver(ce, (ce >> 8 & 0xFF) == 0xFF, cv == 15, cv < 8 && over >> (cv / 2 + (cv & 1) * 4) & 1),
                 alphaOver = goesOver(ae, (ae >> 10 & 63) == 63, av == 7, av < 4 && over >> (av + 4) & 1);
            uint32_t bits[2] = { 1u << (ce >> 22 & 3), 16u << (ae >> 22 & 3) };
            over = (over & ~(bits[0] | bits[1])) | (colorOver ? bits[0] : 0) | (alphaOver ? bits[1] : 0);
            bool colorCompares = (ce >> 16 & 3) == 3, alphaCompares = (ae >> 16 & 3) == 3;
            if (!colorCompares && !alphaCompares) {
                emitBoth(combine(ce, colorTo, 7, ca, cb, cc, cd), combine(ae, alphaTo, 8, aa, ab, ac, ad));
                continue;
            }
            // Both results wait in a spare register, as each may need what the other replaces
            if (colorCompares) compare(ce, SPARE, 7, ca, cb, cc, cd, ca, cb);
            else
                for (Group &g : combine(ce, SPARE, 7, ca, cb, cc, cd)) emit(g);
            if (alphaCompares) compare(ae, SPARE, 8, aa, ab, ac, ad, ca, cb);
            else
                for (Group &g : combine(ae, SPARE, 8, aa, ab, ac, ad)) emit(g);
            emit(vec(MOV, colorTo, 7, reg(SPARE)));
            emit(vec(MOV, alphaTo, 8, reg(SPARE)));
        }
        int colorOut = REGS + (k[9 + (stages - 1) * 3] >> 22 & 3), alphaOut = REGS + (k[10 + (stages - 1) * 3] >> 22 & 3);
        if (alphaOut != colorOut) emit(vec(MOV, colorOut, 8, reg(alphaOut)));
        if (over >> (colorOut - REGS) & 1) wrap(colorOut, colorOut, 7);
        if (over >> (alphaOut - REGS + 4) & 1) wrap(colorOut, colorOut, 8);

        // The alpha test
        int f0 = k[1] & 7, f1 = k[1] >> 3 & 7, logic = k[1] >> 6 & 3;
        bool always = (logic == 0 && f0 == 7 && f1 == 7) || (logic == 1 && (f0 == 7 || f1 == 7)) ||
            (logic == 2 && ((f0 == 7 && f1 == 0) || (f0 == 0 && f1 == 7))) || (logic == 3 && f0 == f1 && (f0 == 0 || f0 == 7));
        if (!always) {
            kills = true;
            emit(vec(MULADD, T, 4, reg(colorOut, "w"), fixed(255), fixed(0.5f)));
            emit(vec(FLOOR, T, 4, reg(T)));
            for (int i = 0; i < 2; i++) {
                int f = i ? f1 : f0;
                Val a = reg(T, "z"), limit = reg(256 + LIMITS);
                if (f == 0 || f == 7) emit(vec(MOV, T, 1 << i, fixed(f ? 1 : 0)));
                else if (f == 1 || f == 3) emit(vec(f == 1 ? SETGT : SETGE, T, 1 << i, limit, a));
                else emit(vec(f == 2 ? SETE : f == 4 ? SETGT : f == 5 ? SETNE : SETGE, T, 1 << i, a, limit));
            }
            emit(vec(logic == 0 ? MUL : logic == 1 ? MAX : logic == 2 ? SETNE : SETE, T, 1, reg(T, "x"), reg(T, "y")));
            Op o = { KILLE, 0, 0, false, false, {} };
            o.s[0].sel = T;
            emit({ o });
        }
        // Depth from the last stage's texture
        int from = read[stages - 1];
        if ((k[0] >> 18 & 3) && from >= 0) {
            depth = true;
            int type = k[0] >> 16 & 3;
            if (type == 2) {
                emit(vec(MUL, T, 1, reg(from), fixed(255 * 65536 / 16777215.0f)));
                emit(vec(MULADD, T, 1, reg(from, "y"), fixed(255 * 256 / 16777215.0f), reg(T)));
                emit(vec(MULADD, T, 1, reg(from, "z"), fixed(255 / 16777215.0f), reg(T)));
            }
            else if (type == 1) {
                emit(vec(MUL, T, 1, reg(from, "w"), fixed(255 * 256 / 16777215.0f)));
                emit(vec(MULADD, T, 1, reg(from), fixed(255 / 16777215.0f), reg(T)));
            }
            else emit(vec(MUL, T, 1, reg(from, "w"), fixed(255 / 16777215.0f)));
            emit(vec(ADD, T, 1, reg(T), reg(256 + LIMITS, "z"), Val(), true));
        }
        finish(colorOut);
    }

    void finish(int color) {
        // The control program comes first, then the arithmetic from slot 32, then the texture reads from a multiple of 16
        std::vector<int> at(clauses.size());
        int next = std::max(32, (int(clauses.size()) + 2 + 15) / 16 * 16);
        for (size_t i = 0; i < clauses.size(); i++)
            if (!clauses[i].texture) at[i] = next, next += int(clauses[i].words.size()) / 2;
        for (Clause &c : clauses)
            if (c.texture) {
                next = (next + 15) / 16 * 16;
                break;
            }
        for (size_t i = 0; i < clauses.size(); i++)
            if (clauses[i].texture) at[i] = next, next += int(clauses[i].words.size()) / 2;
        code.assign(next * 2, 0);
        int n = 0;
        char part[100];
        for (size_t i = 0; i < clauses.size(); i++, n++) {
            Clause &c = clauses[i];
            int size = int(c.words.size()) / (c.texture ? 4 : 2);
            code[n * 2] = at[i];
            code[n * 2 + 1] = c.texture ? 0x80C00000u | (size - 1) << 10 : 0xA0000000u | (size - 1) << 18;
            std::copy(c.words.begin(), c.words.end(), code.begin() + at[i] * 2);
            snprintf(part, sizeof(part), "%02d %s: ADDR(%d) CNT(%d)%s\n", n, c.texture ? "TEX" : "ALU", at[i], size,
                c.texture ? " VALID_PIX" : "");
            text += part + c.text;
        }
        color = place(color);
        auto exportTo = [&](int target, int r, int swizzle, bool last) {
            code[n * 2] = target | r << 15;
            code[n * 2 + 1] = swizzle | (last ? 40u << 23 | 1 << 21 : 39u << 23) | 0x80000000u;
            n++;
        };
        exportTo(0, color, 0x688, !depth);
        if (depth) exportTo(61, place(T), 0, true);
        snprintf(part, sizeof(part), "%02d EXP_DONE: PIX0, R%d\nEND_OF_PROGRAM\n", int(clauses.size()), color);
        text += part;
    }
};
