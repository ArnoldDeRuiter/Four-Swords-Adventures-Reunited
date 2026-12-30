// Layers of light and shade, like the clouds, are drawn as a grid of small squares, most of them outside the picture. This sends only the ones that can be seen
#include "../gcn-recomp/runtime/recomp.h"
#include "../gcn-recomp/runtime/runtime.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "clouds.h"

extern "C" void orig_GXBegin(CPU *c);
std::atomic<bool> skipUnseenClouds{ true };

#ifndef FOUR_SWORDS_FAST_CLOUDS
extern "C" void hle_GXBegin(CPU *c) { orig_GXBegin(c); }
#else
// Where things are in the US release
static const uint32_t AFTER_BEGINNING = 0x802F7A44, GAME = 0x8053AB10, CAMERA = 0x24, VIEW = 0x74, PROJECTION = 0xA4;
static const uint32_t GRIDS = 0x100, COLORS = 0x108, ORIGIN = 0x2368, GRID_NUMBER = 0x2388;
static const int ACROSS = 65, POINT = 12, SQUARE = 128;
static const float MARGIN = 1.1f; // The picture ends at 1

static float floatAt(uint32_t address) {
    const uint32_t u = mem_r32(address);
    float f;
    memcpy(&f, &u, 4);
    return f;
}
static uint8_t *put(uint8_t *to, float f) {
    uint32_t u;
    memcpy(&u, &f, 4);
    u = GCN_BSWAP32(u);
    memcpy(to, &u, 4);
    return to + 4;
}
static int within(float f) { return f < 0 ? 0 : f > 64 ? 64 : int(f); }

static std::vector<uint8_t> squares;
static int makeSquares(CPU *c, bool all) {
    const uint32_t map = c->r[28], out = c->r[1] + 68, number = mem_r32(map + GRID_NUMBER) * 4;
    const uint32_t grid = mem_r32(map + GRIDS + number), colors = mem_r32(map + COLORS + number);
    const int columns = int(c->r[26]), rows = int(c->r[25]);
    const float x = floatAt(out), y = floatAt(out + 4), away = floatAt(out + 8), originX = floatAt(map + ORIGIN), originY = floatAt(map + ORIGIN + 4);
    const float du = float(c->f[25].d), dv = float(c->f[28].d), s = float(c->f[27].d), t = float(c->f[26].d);
    const uint32_t camera = mem_r32(mem_r32(GAME) + CAMERA);
    float to[2][4]; // From a place in the game to across and down in the picture
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 4; j++) {
            to[i][j] = j == 3 ? floatAt(camera + PROJECTION + i * 16 + 12) : 0;
            for (int k = 0; k < 3; k++) to[i][j] += floatAt(camera + PROJECTION + i * 16 + k * 4) * floatAt(camera + VIEW + k * 16 + j * 4);
        }
    squares.resize(size_t(columns) * rows * SQUARE);
    uint8_t *next = squares.data();
    for (int row = 0; row < rows; row++) {
        const float v = row * dv, below = v + dv, t0 = row * 8 / 128.0f + t, t1 = 0.0625f + t0;
        float down = y + row * 8;
        down -= away;
        down -= originY;
        const int line = within(0.125f * down) * ACROSS;
        for (int column = 0; column < columns; column++) {
            float right = x + column * 8;
            right -= originX;
            const int place = line + within(0.125f * right), places[4] = { place, place + 1, place + ACROSS + 1, place + ACROSS };
            float corners[4][3];
            int outside[4] = {};
            for (int i = 0; i < 4; i++) {
                const uint32_t point = grid + places[i] * POINT;
                float *p = corners[i];
                p[0] = floatAt(point) + originX;
                p[1] = floatAt(point + 4) + originY;
                p[1] = away + p[1];
                p[2] = floatAt(point + 8) + away;
                for (int j = 0; j < 2; j++) {
                    const float at = to[j][0] * p[0] + to[j][1] * p[1] + to[j][2] * p[2] + to[j][3];
                    outside[j * 2] += at < -MARGIN, outside[j * 2 + 1] += at > MARGIN;
                }
            }
            const bool last = row == rows - 1 && column == columns - 1 && next == squares.data(); // Never none at all
            if (!all && !last && (outside[0] == 4 || outside[1] == 4 || outside[2] == 4 || outside[3] == 4)) continue;
            const float u = column * du, s0 = column * 8 / 128.0f + s, us[2] = { u, u + du }, vs[2] = { v, below }, ss[2] = { s0, 0.0625f + s0 }, ts[2] = { t0, t1 };
            for (int i = 0; i < 4; i++) {
                const bool right = i == 1 || i == 2, bottom = i > 1;
                for (float f : corners[i]) next = put(next, f);
                memcpy(next, HOST(colors + places[i] * 4), 4);
                next = put(put(put(put(next + 4, us[right]), vs[bottom]), ss[right]), ts[bottom]);
            }
        }
    }
    return int(next - squares.data());
}

static void send(const uint8_t *from, int size) {
    while (size > 0) {
        const int part = std::min(int(32 - g_gp_len), size);
        memcpy(g_gp_buf + g_gp_len, from, part);
        g_gp_len += part, from += part, size -= part;
        if (g_gp_len >= 32) gp_flush_line();
    }
}

// FOUR_SWORDS_CLOUDS=check lets the game draw all of it, and compares that with ours the next time
static void check(CPU *c, bool clouds) {
    static std::vector<uint8_t> ours;
    static uint32_t from = 0;
    static int same = 0, different = 0;
    const uint32_t ADDRESS = 0x03FFFFE0, base = mmio_read32(0xCC00300C) & ADDRESS, size = (mmio_read32(0xCC003010) & ADDRESS) + 32 - base;
    auto written = [&] { return (mmio_read32(0xCC003014) & ADDRESS) - base; };
    if (!ours.empty()) {
        // A layer can be larger than the memory it goes through, so its start may be gone
        const uint32_t after = (written() + g_gp_len + size * 4 - from - uint32_t(ours.size())) % size, total = uint32_t(ours.size()) + after;
        bool equal = true;
        for (uint32_t i = total > size ? total - size : 0; i < ours.size() && equal; i++) {
            const uint32_t at = (from + i) % size;
            if (total - i > g_gp_len) equal = *HOST(0x80000000 | (base + at)) == ours[i];
        }
        equal ? same++ : different++;
        if (!equal || (same + different) % 100 == 0) fprintf(stderr, "[clouds] %d the same, %d different\n", same, different);
        ours.clear();
    }
    orig_GXBegin(c);
    if (!clouds) return;
    const int seen = makeSquares(c, false), all = makeSquares(c, true);
    ours.assign(squares.begin(), squares.begin() + all);
    from = written() + g_gp_len;
    static int count = 0;
    if (count++ % 100 == 0) fprintf(stderr, "[clouds] %d of %d squares can be seen\n", seen / SQUARE, all / SQUARE);
}

extern "C" void hle_GXBegin(CPU *c) {
    static const char *const wanted = getenv("FOUR_SWORDS_CLOUDS");
    const bool clouds = c->lr == AFTER_BEGINNING && int32_t(c->r[25]) > 0 && int32_t(c->r[26]) > 0;
    if (wanted && !strcmp(wanted, "check")) return check(c, clouds);
    if (!clouds || !skipUnseenClouds) return orig_GXBegin(c);
    const int size = makeSquares(c, false);
    c->r[5] = size / (SQUARE / 4);
    orig_GXBegin(c);
    send(squares.data(), size);
    c->r[25] = 0; // No rows are left for the game to draw
}
#endif
