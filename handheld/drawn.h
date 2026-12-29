// Instead of the TV's picture, the game's drawing itself: the 3DS's graphics chip does it then, which leaves its processor almost nothing to do.
// It travels like a picture (tv.h), as one row of bytes over as many pieces as it takes, with DRAWN as its quality. Everything a drawing needs is
// in it or was confirmed before, so one that gets lost does no harm. The game's textures and maps come once, squeezed, and stay on the 3DS under
// a number. app/source/handhelds/drawn-maker.h makes all this. Nothing here needs a console
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "squeeze.h"
#include "drawn-rows.h"

namespace Drawn {
static const uint8_t DRAWN = 200, FORM = 6; // The latter goes up when the format changes, and what the 3DS doesn't know isn't drawn
static const int BODIES = 8; // So many of the last drawings are kept on both sides, as the next one only says what's different from one of those
static const int TEXTURES = 255, MESHES = 64, CHUNK = 8192, WIDTH = 608, HEIGHT = 448; // The size of the game's picture

// What all of that may take of the 3DS's memory. It has about 26 MB for it, and needs some while things arrive. With 255 textures and no limit it ran full (2026-12-27)
#ifndef DRAWN_MEMORY // Tests try less
#define DRAWN_MEMORY (19 << 20)
#endif
static const uint32_t MEMORY = DRAWN_MEMORY;

struct Out {
    std::vector<uint8_t> &to;
    void one(uint32_t v) { to.push_back(v); }
    void two(uint32_t v) { one(v >> 8), one(v); }
    void four(uint32_t v) { two(v >> 16), two(v); }
    void real(float f) { uint32_t v; memcpy(&v, &f, 4), four(v); }
    void bytes(const void *d, size_t n) { to.insert(to.end(), (const uint8_t *)d, (const uint8_t *)d + n); }
};
struct In { // Past its end there are zeros
    const uint8_t *p, *end;
    bool bad = false;
    bool has(uint32_t n) { return uint32_t(end - p) >= n || (bad = true, p = end, false); }
    uint32_t one() { return has(1) ? *p++ : 0; }
    uint32_t two() { const uint32_t v = one() << 8; return v | one(); }
    uint32_t four() { const uint32_t v = two() << 16; return v | two(); }
    float real() { const uint32_t v = four(); float f; return memcpy(&f, &v, 4), f; }
    const uint8_t *bytes(uint32_t n) { return has(n) ? (p += n) - n : nullptr; }
};

struct Step { uint16_t sources[2], functions[2], scales[2]; uint32_t operands, color; }; // How the 3DS's chip mixes colors, as it counts it
struct State {
    uint8_t steps, depth, writes, blends, from, to, alpha, limit; // Depth and alpha: how it compares. Writes: 1 colors, 2 depth, 4 alpha
    Step step[6];
};
enum : uint8_t { FIRST = 1, SECOND = 2, ONE_COLOR = 4, ONE_DEPTH = 8, WINDOW = 16, TRIANGLES = 32, WIDE = 64, MESH = 128, BENT = ONE_DEPTH, ROW = MESH | WIDE }; // What a draw has. Bent: a mesh that follows the ground's waves. Row: many small things (drawn-rows.h)
static const uint16_t THIRD = 256; // In the same row, but only sent if there's a second
struct Corner { float x, y, z, u, v, u2, v2, u3, v3; uint8_t color[4]; }; // x and y from -1 to 1 and upwards, z from -1 (near) to 0
struct Dot { // Of a mesh; each kind of number has a scale of its own. Everything is at a multiple of 4 bytes, for the 3DS's graphics chip
    int16_t x, y, z, unused, u, v, u2, v2;
    uint8_t color[4];
    int16_t &number(int i) { return (&x)[i < 3 ? i : i + 1]; }
};
struct Draw {
    uint16_t flags;
    uint8_t textures[3];
    uint16_t state, count, window[4]; // The window: left, top, right and bottom, in the game's dots
    uint8_t mesh;
    float place[3][4], coords[2][2][7]; // For meshes: the matrix, and for each coordinate what u, v and 1, and x, y, z and unused bring
    float tint[4];
};
// All of the game's ground hangs on one net of points, 8 of the game's dots apart. A hammer's blow sends a wave through it, which moves the points and makes
// them lighter or darker. The meshes stay as they are, and a drawing says where each point is instead, if any isn't in its usual place
struct Ground {
    static const int ACROSS = 65, POINTS = ACROSS * ACROSS;
    enum { UP = 1, ASIDE = 2, LIGHT = 4 };
    int16_t moved[3][POINTS] = {}; // In eighths of the game's dots
    int8_t light[POINTS] = {}; // How much more than the usual 128
    int most[3] = {}; // The largest of each
    int left = 0, top = 0, wide = 0, high = 0; // Outside of this nothing is moved
    template <typename Each> void each(Each run) { for (int y = top; y < top + high; y++) for (int x = left; x < left + wide; x++) run(y * ACROSS + x, x > left, y > top); }
    void clear() {
        each([&](int i, bool, bool) { moved[0][i] = moved[1][i] = moved[2][i] = light[i] = 0; });
        most[0] = most[1] = most[2] = wide = high = 0;
    }
    // Waves are smooth, so each point is close to what its neighbours before it say
    template <typename T> static int guess(const T *of, int i, bool x, bool y) { return x && y ? of[i - 1] + of[i - ACROSS] - of[i - ACROSS - 1] : x ? of[i - 1] : y ? of[i - ACROSS] : 0; }
    void write(Out &o) {
        const int what = (most[2] ? UP : 0) | (most[0] || most[1] ? ASIDE : 0) | LIGHT;
        for (int v : { left, top, wide, high, what }) o.one(v);
        for (int k : { 2, 0, 1 }) {
            if (!(what & (k == 2 ? UP : ASIDE))) continue;
            for (int part : { 8, 0 }) each([&](int i, bool x, bool y) { const int d = moved[k][i] - guess(moved[k], i, x, y); o.one((d < 0 ? ~d * 2 + 1 : d * 2) >> part); });
        }
        each([&](int i, bool x, bool y) { o.one(light[i] - guess(light, i, x, y)); });
    }
    void read(In &d) {
        clear();
        left = d.one(), top = d.one(), wide = d.one(), high = d.one();
        const int what = d.one();
        if (left + wide > ACROSS || top + high > ACROSS) d.bad = true;
        if (d.bad) return void(wide = high = 0);
        const int count = wide * high;
        for (int k : { 2, 0, 1 }) {
            if (!(what & (k == 2 ? UP : ASIDE))) continue;
            const uint8_t *p = d.bytes(count * 2);
            if (!p) return clear();
            each([&](int i, bool x, bool y) {
                const int v = p[0] << 8 | p[count];
                p++;
                moved[k][i] = guess(moved[k], i, x, y) + (v & 1 ? ~(v >> 1) : v >> 1);
                most[k] = std::max<int>(most[k], abs(moved[k][i]));
            });
        }
        const uint8_t *p = d.bytes(count);
        if (!p) return clear();
        each([&](int i, bool x, bool y) { light[i] = *p++ + guess(light, i, x, y); });
    }
};

static const int IN_USE = (TEXTURES + MESHES + 7) / 8; // Bytes that say which places are in use, the textures' first
enum { TEXTURE_CHUNK, MESH_CHUNK, TIGHT = 128 }; // Tight: it has fewer bits, too (Squeeze::tighten), after its size without that

// What a mesh begins with. Then come its numbers, each kind for itself, as the difference to the same corner of the four before, high bytes first
struct MeshHead { bool triangles; uint32_t count; int8_t shifts[7]; };
static const uint32_t FAR_BACK = 1u << 31; // With the size of a drawing: how it was squeezed (Squeeze::HALF). Only for apps that know waves, which are as new
static const uint32_t WITH_ROWS = 1u << 30; // After it come its sprites, and in the last 4 bytes how many bytes those have
static const int BUFFER = 13; // A step's source: what the second step made, from the fourth on
static const int MESH_HEAD = 12;

class Reader {
public:
    uint32_t missing = 0, broken = 0; // Drawings that lacked something, and what made no sense
    void forget() {
        for (Kept &k : kept) k = {};
        for (Body &b : bodies) b = {};
    }
    // `sink` gets drop(whether it's a mesh, slot) for what isn't needed any more, texture(slot, raw, size), mesh(slot, raw, size), and for the drawing begin(red, green, blue, alpha), state(number, State), and for each
    // draw room_(count), which returns where they should go, or null, and then draw(Draw). Returns whether there was a whole drawing
    // Without `draws` only what later ones need is read
    template <typename Sink> bool read(const uint8_t *data, uint32_t size, Sink &sink, bool draws = true) {
        In in = { data, data + size };
        if (in.one() != FORM) return broken++, false;
        const bool drawing = in.one();
        int chunks = in.one();
        if (in.one()) {
            for (int i = 0; i < TEXTURES + MESHES; i++) if (kept[i].id >= 0) sink.drop(i >= TEXTURES, i >= TEXTURES ? i - TEXTURES : i);
            forget();
        }
        if (const uint8_t *const used = in.bytes(IN_USE))
            for (int i = 0; i < TEXTURES + MESHES; i++)
                if (!(used[i / 8] >> i % 8 & 1) && kept[i].id >= 0) kept[i] = {}, sink.drop(i >= TEXTURES, i >= TEXTURES ? i - TEXTURES : i);
        while (chunks-- && !in.bad) chunk(in, sink);
        if (!drawing || in.bad) return broken += in.bad, false;
        // Also if it isn't drawn: the next ones may be made from it
        const uint32_t whole = in.four(), how = in.four(), loose = how & ~(FAR_BACK | WITH_ROWS), packed = in.four();
        const int id = in.two(), base = in.two();
        const uint8_t *from = in.bytes(packed);
        if (!from || whole > 1 << 20 || loose > 1 << 20) return broken++, false;
        if (loose != packed) {
            room.resize(loose);
            if (!Squeeze::loosen(from, packed, room.data(), loose)) return broken++, false;
            from = room.data();
        }
        Body &body = bodies[id % BODIES];
        const Body *const before = base ? &bodies[base % BODIES] : nullptr;
        if (before && (before->id != base || before == &body)) return broken++, false;
        body.id = id, body.is.resize(whole), body.sprites.clear();
        uint32_t drawn = loose;
        if (how & WITH_ROWS) {
            static const Sprites none;
            if (loose < 4) return body.id = 0, broken++, false;
            In last = { from + loose - 4, from + loose };
            const uint32_t rows = last.four();
            if (rows > loose - 4 || !readSprites(before ? before->sprites : none, from + loose - 4 - rows, rows, body.sprites)) return body.id = 0, broken++, false;
            drawn -= 4 + rows;
        }
        sprites = &body.sprites, sprite = 0;
        if (!Squeeze::undo(before ? before->is.data() : nullptr, before ? before->is.size() : 0, from, drawn, body.is.data(), whole, true, how & FAR_BACK)) return body.id = 0, broken++, false;
        if (!draws) return false;
        In d = { body.is.data(), body.is.data() + whole };
        const int states = d.two(), count = d.two();
        const uint32_t clear = d.four();
        sink.begin(clear >> 24, clear >> 16 & 255, clear >> 8 & 255, clear & 255);
        for (int i = 0; i < states && !d.bad; i++) sink.state(i, readState(d));
        bool lacks = false;
        bends = false;
        for (int i = 0; i < count && !d.bad; i++) lacks |= !draw(d, states, sink);
        if (bends && !d.bad) ground.read(d), sink.bend(ground);
        missing += lacks, broken += d.bad;
        return !d.bad;
    }

private:
    struct Kept { std::vector<uint8_t> raw, packed; uint32_t got = 0; int id = -1, base = -1; bool there = false; } kept[TEXTURES + MESHES];
    struct Body { std::vector<uint8_t> is; Sprites sprites; int id = 0; } bodies[BODIES]; // The last drawings, by their numbers. 0 is none
    std::vector<uint8_t> room;
    const Sprites *sprites = nullptr; // Of the drawing that's being read, and the next one
    uint32_t sprite = 0;
    Ground ground;
    bool bends = false;

    template <typename Sink> void chunk(In &in, Sink &sink) {
        const int how = in.one(), kind = how & 127, slot = in.one(), base = in.one(), id = in.two();
        const uint32_t whole = in.four(), packed = in.four(), part = in.one(), size = std::min<uint32_t>(CHUNK, packed - std::min(packed, part * CHUNK));
        const uint8_t *const from = in.bytes(size);
        const int most = kind == MESH_CHUNK ? MESHES : TEXTURES, first = kind == MESH_CHUNK ? TEXTURES : 0;
        if (!from || kind > MESH_CHUNK || slot >= most || packed > CHUNK * 32 || whole > 2 << 20) return void(broken++);
        Kept &k = kept[first + slot];
        if (k.id != id) k = {}, k.id = id, k.packed.resize(packed);
        if (k.there || k.packed.size() != packed || k.got >> part & 1) return;
        memcpy(k.packed.data() + part * CHUNK, from, size);
        k.got |= 1u << part;
        const uint32_t parts = (packed + CHUNK - 1) / CHUNK;
        if (k.got != (parts > 31 ? ~0u : (1u << parts) - 1)) return;
        k.raw.resize(whole);
        const std::vector<uint8_t> *before = base < most ? &kept[first + base].raw : nullptr;
        const uint8_t *data = k.packed.data();
        uint32_t loose = packed;
        if (how & TIGHT) {
            In head = { data, data + packed };
            loose = head.four();
            if (head.bad || loose > 2 << 20) return void(broken++);
            room.resize(loose);
            if (!Squeeze::loosen(head.p, packed - 4, room.data(), loose)) return void(broken++);
            data = room.data();
        }
        k.there = Squeeze::undo(before ? before->data() : nullptr, before ? before->size() : 0, data, loose, k.raw.data(), whole);
        std::vector<uint8_t>().swap(k.packed);
        if (!k.there) return void(broken++);
        if (kind == MESH_CHUNK) sink.mesh(slot, k.raw.data(), whole);
        else sink.texture(slot, k.raw.data(), whole);
    }
    static State readState(In &d) {
        State s = {};
        for (uint8_t *b : { &s.steps, &s.depth, &s.writes, &s.blends, &s.from, &s.to, &s.alpha, &s.limit }) *b = d.one();
        if (s.steps > 6) return d.bad = true, s;
        for (int i = 0; i < s.steps; i++) {
            Step &t = s.step[i];
            for (int k = 0; k < 2; k++) t.sources[k] = d.two(), t.functions[k] = d.two(), t.scales[k] = d.two();
            t.operands = d.four(), t.color = d.four();
        }
        return s;
    }
    // The same as at the end of draw(), for most of them: a battle has thousands of these corners in each picture. False if there aren't enough bytes
    static bool quick(In &d, const Draw &o, Corner *c) {
        const int n = o.count;
        const uint32_t depths = o.flags & ONE_DEPTH ? 1 : n, colors = o.flags & ONE_COLOR ? 1 : n;
        const uint32_t size = n * 4 * (1 + !!(o.flags & FIRST) + !!(o.flags & SECOND) + !!(o.flags & THIRD)) + depths * 3 + colors * 4;
        if (!n || uint32_t(d.end - d.p) < size) return false;
        const uint8_t *p = d.p;
        d.p += size;
        const int each = o.flags & TRIANGLES ? 3 : 4;
        const auto pairs = [&](float Corner::*x, float Corner::*y, float by) { // Each from the first of its shape, and that from the first of the one before
            uint32_t a = 0, b = 0;
            for (int i = 0, left = 0; i < n; i++) {
                uint32_t v;
                memcpy(&v, p, 4), p += 4;
                v = __builtin_bswap32(v);
                const uint32_t to = (v >> 16) + a, up = v + b;
                if (!left--) a = to, b = up, left = each - 1;
                c[i].*x = int16_t(to) * by, c[i].*y = int16_t(up) * by;
            }
        };
        pairs(&Corner::x, &Corner::y, 1 / 8192.0f);
        for (int i = 0; i < n; i++) {
            if (i < int(depths)) c[i].z = (int32_t(p[0] << 16 | p[1] << 8 | p[2]) - 0x1000000) / 16777216.0f, p += 3;
            else c[i].z = c[0].z;
        }
        if (o.flags & FIRST) pairs(&Corner::u, &Corner::v, 1 / 4096.0f);
        if (o.flags & SECOND) pairs(&Corner::u2, &Corner::v2, 1 / 4096.0f);
        if (o.flags & THIRD) pairs(&Corner::u3, &Corner::v3, 1 / 4096.0f);
        for (int i = 0; i < n; i++) {
            memcpy(c[i].color, p, 4);
            if (i < int(colors) - 1) p += 4;
        }
        return true;
    }
    template <typename Sink> bool row(In &d, Draw &o, bool there, Sink &sink) {
        float at[4][2];
        uint8_t color[3];
        for (auto &c : at) for (float &f : c) f = int16_t(d.two()) / 4096.0f;
        for (uint8_t &b : color) b = d.one();
        const uint32_t count = d.two();
        if (d.bad || count > sprites->size() - sprite) return d.bad = true, false;
        const Sprite *s = sprites->data() + sprite;
        sprite += count, o.flags &= ~ROW, o.count = count * 4;
        Corner *c = there ? sink.room_(o.count) : nullptr;
        if (!c) return false;
        static const float BY = 1.0f / Sprite::FINE;
        for (uint32_t i = 0; i < count; i++, s++) {
            const int32_t *const v = s->v;
            const float x = v[0] * BY, y = v[1] * BY, x1 = v[2] * BY, y1 = v[3] * BY, x2 = v[4] * BY, y2 = v[5] * BY, z = (v[6] - 65536) / 65536.0f;
            const float places[4][2] = { { x, y }, { x + x1, y + y1 }, { x + x2, y + y2 }, { x + x2 - x1, y + y2 - y1 } };
            for (int k = 0; k < 4; k++, c++) {
                c->x = places[k][0], c->y = places[k][1], c->z = z, c->u = at[k][0], c->v = at[k][1];
                c->color[0] = color[0], c->color[1] = color[1], c->color[2] = color[2], c->color[3] = v[7];
            }
        }
        sink.draw(o);
        return true;
    }
    template <typename Sink> bool draw(In &d, int states, Sink &sink) {
        Draw o = {};
        o.flags = d.one(), o.state = d.two();
        bool there = true;
        if (o.flags & SECOND) o.flags |= d.one() ? THIRD : 0;
        for (int i = 0; i < 3; i++) {
            if (!(o.flags & (i < 2 ? FIRST << i : THIRD))) continue;
            o.textures[i] = d.one();
            there &= o.textures[i] < TEXTURES && kept[o.textures[i]].there;
        }
        if (o.flags & WINDOW) for (uint16_t &w : o.window) w = d.two();
        if (o.state >= states) d.bad = true;
        if ((o.flags & ROW) == ROW) return row(d, o, there, sink);
        if (o.flags & MESH) {
            o.mesh = d.one(), bends |= !!(o.flags & BENT);
            for (auto &row : o.place) for (float &f : row) f = d.real();
            for (auto &c : o.coords) for (auto &row : c) for (float &f : row) f = d.real();
            for (float &f : o.tint) f = d.real();
            there &= o.mesh < MESHES && kept[TEXTURES + o.mesh].there;
            if (there && !d.bad) sink.draw(o);
            return there;
        }
        o.count = d.two();
        Corner *const c = there && !d.bad ? sink.room_(o.count) : nullptr;
        if (c && !(o.flags & WIDE) && quick(d, o, c)) return sink.draw(o), true;
        Corner none;
        const auto at = [&](int i) -> Corner & { return c ? c[i] : none; };
        const auto near = [&] { const int32_t v = int32_t(d.one() << 16 | d.one() << 8); return ((v | int32_t(d.one())) - 0x1000000) / 16777216.0f; };
        const auto pairs = [&](float Corner::*x, float Corner::*y, float by) {
            uint32_t a = 0, b = 0;
            for (int i = 0; i < o.count; i++) {
                if (o.flags & WIDE) {
                    at(i).*x = d.real(), at(i).*y = d.real();
                    continue;
                }
                const uint32_t to = d.two() + a, up = d.two() + b;
                if (i % (o.flags & TRIANGLES ? 3 : 4) == 0) a = to, b = up;
                at(i).*x = int16_t(to) * by, at(i).*y = int16_t(up) * by;
            }
        };
        pairs(&Corner::x, &Corner::y, 1 / 8192.0f);
        float z = 0;
        for (int i = 0; i < o.count; i++) at(i).z = z = !i || !(o.flags & ONE_DEPTH) ? near() : z;
        if (o.flags & FIRST) pairs(&Corner::u, &Corner::v, 1 / 4096.0f);
        if (o.flags & SECOND) pairs(&Corner::u2, &Corner::v2, 1 / 4096.0f);
        if (o.flags & THIRD) pairs(&Corner::u3, &Corner::v3, 1 / 4096.0f);
        uint8_t color[4] = {};
        for (int i = 0; i < o.count; i++) {
            if (!i || !(o.flags & ONE_COLOR)) for (uint8_t &b : color) b = d.one();
            memcpy(at(i).color, color, 4);
        }
        if (c && !d.bad) sink.draw(o);
        return c;
    }
};

inline MeshHead meshHead(const uint8_t *raw, uint32_t size) {
    MeshHead h = {};
    if (size < uint32_t(MESH_HEAD)) return h;
    h.triangles = raw[0], h.count = raw[2] << 16 | raw[3] << 8 | raw[4];
    for (int i = 0; i < 7; i++) h.shifts[i] = raw[5 + i];
    if (size != MESH_HEAD + h.count * 18) h.count = 0;
    return h;
}
// Some of a mesh's corners, where the ground is now
inline void bendDots(const Dot *from, int count, const MeshHead &h, const Ground &g, Dot *to) {
    const int x = h.shifts[0] + 3, y = h.shifts[1] + 3; // From its numbers to points of the net, and from eighths
    const auto by = [](int v, int shift) { return shift < 3 ? v >> (3 - shift) : v << (shift - 3); };
    for (int i = 0; i < count; i++) {
        Dot d = from[i];
        const int at = (d.y >> y) * Ground::ACROSS + (d.x >> x);
        if (at >= 0 && at < Ground::POINTS) {
            d.x += by(g.moved[0][at], h.shifts[0]), d.y += by(g.moved[1][at], h.shifts[1]), d.z += by(g.moved[2][at], h.shifts[2]);
            for (int k = 0; k < 3; k++) if (d.color[k] == 128) d.color[k] = 128 + g.light[at];
        }
        to[i] = d;
    }
}
inline void meshDots(const uint8_t *raw, const MeshHead &h, Dot *to) {
    const uint8_t *p = raw + MESH_HEAD;
    const uint32_t n = h.count, before = h.triangles ? 3 : 4;
    for (int k = 0; k < 7; k++, p += n * 2)
        for (uint32_t i = 0; i < n; i++) to[i].number(k) = uint16_t(p[i] << 8 | p[n + i]) + (i >= before ? to[i - before].number(k) : 0);
    for (int k = 0; k < 4; k++, p += n)
        for (uint32_t i = 0; i < n; i++) to[i].color[k] = p[i] + (i >= before ? to[i - before].color[k] : 0);
}
}
