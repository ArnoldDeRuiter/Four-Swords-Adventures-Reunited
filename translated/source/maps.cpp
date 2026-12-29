// Sends a map to the graphics chip. The game goes over all tiles once for each of 16 palettes, this only twice. The chip gets the same bytes
#include "../gcn-recomp/runtime/recomp.h"
#include "../gcn-recomp/runtime/runtime.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>

// Where things are in the US release. As app/source/system/game-names.h has them
static const uint32_t SET_MATRIX = 0x8013B3CC, MATRIX_OWNER = 0x8053AB10, PALETTE_NAMES = 0x8046F9F0, INIT_PICTURE = 0x8005D92C, LOAD_PICTURE = 0x8005DC74,
    INIT_PALETTE = 0x8005DCC8, LOAD_PALETTE = 0x8005DD00, BEGIN = 0x8005C24C;
static const int PALETTES = 16, CORNER = 14, QUARTER = 4 * CORNER, MOST_QUARTERS = 64 * 64;

extern "C" void orig_drawTileMap(CPU *c);

static uint8_t corners[MOST_QUARTERS * QUARTER];
static int quarters[PALETTES], starts[PALETTES];

static uint32_t bitsOf(float f) {
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}
static float floatAt(uint32_t address) {
    const uint32_t u = mem_r32(address);
    float f;
    memcpy(&f, &u, 4);
    return f;
}
static uint16_t half(const uint8_t *from, int i) { return from[i * 2] << 8 | from[i * 2 + 1]; }

template <typename Each> static void eachQuarter(uint32_t map, uint32_t grid, Each each) {
    // In the game's order: four blocks of 16 by 16 tiles, each tile as four quarters of 8 by 8 dots
    const uint8_t *tiles = HOST(grid), *parts = HOST(mem_r32(map + 0x24));
    const int width = std::min(32, int(mem_r32(map + 0x2380)) / 2), height = std::min(32, int(mem_r32(map + 0x2384)) / 2);
    for (int block = 0; block < 4; block++) {
        const int left = (block & 1) * 16, top = (block >> 1) * 16;
        for (int y = 0; y < 16 && top + y < height; y++)
            for (int x = 0; x < 16 && left + x < width; x++) {
                const int tile = half(tiles, (block * 16 + y) * 16 + x);
                if (!tile) continue;
                for (int k = 0; k < 4; k++) each(half(parts, tile * 4 + k), (left + x) * 2 + (k & 1), (top + y) * 2 + (k >> 1));
            }
    }
}

static void makeCorners(uint32_t map, uint32_t position, uint32_t grid) {
    memset(quarters, 0, sizeof(quarters));
    eachQuarter(map, grid, [](int quarter, int, int) { quarters[quarter >> 12]++; });
    uint8_t *next[PALETTES];
    for (int i = 0, at = 0; i < PALETTES; at += quarters[i++]) starts[i] = at * QUARTER, next[i] = corners + starts[i];
    uint32_t left[64], right[64], top[64], bottom[64];
    const float x = floatAt(position), y = floatAt(position + 4);
    for (int i = 0; i < 64; i++) {
        const float s = (x + float(i * 8)) / 128.0f, t = (y + float(i * 8)) / 128.0f;
        left[i] = GCN_BSWAP32(bitsOf(s)), right[i] = GCN_BSWAP32(bitsOf(0.0625f + s));
        top[i] = GCN_BSWAP32(bitsOf(t)), bottom[i] = GCN_BSWAP32(bitsOf(0.0625f + t));
    }
    eachQuarter(map, grid, [&](int quarter, int column, int row) {
        uint8_t *&to = next[quarter >> 12];
        const int place = row * 65 + column, picture = quarter & 0xFFF, MIRROR_X = 0x400, MIRROR_Y = 0x800; // The game's corners are 65 in a row
        auto corner = [&](int at, int of, uint32_t s, uint32_t t) {
            const uint16_t a = GCN_BSWAP16(uint16_t(at)), b = GCN_BSWAP16(uint16_t(of));
            memcpy(to, &a, 2), memcpy(to + 2, &a, 2), memcpy(to + 4, &b, 2), memcpy(to + 6, &s, 4), memcpy(to + 10, &t, 4);
            to += CORNER;
        };
        corner(place, picture, left[column], top[row]);
        corner(place + 1, picture ^ MIRROR_X, right[column], top[row]);
        corner(place + 66, picture ^ MIRROR_X ^ MIRROR_Y, right[column], bottom[row]);
        corner(place + 65, picture ^ MIRROR_Y, left[column], bottom[row]);
    });
}

static void send(const uint8_t *from, int size) {
    static const uint32_t LINE = 32;
    while (size > 0) {
        const uint32_t part = std::min(LINE - g_gp_len, uint32_t(size));
        memcpy(g_gp_buf + g_gp_len, from, part);
        g_gp_len += part, from += part, size -= part;
        if (g_gp_len >= LINE) gp_flush_line();
    }
}

static void drawMap(CPU *c) {
    const uint32_t map = c->r[3], position = c->r[4], layer = c->r[5], grid = c->r[6], stack = c->r[1], back = c->lr;
    const uint32_t matrix = stack - 0x60, object = stack - 0x30; // Below what the game has there
    c->r[1] = stack - 0x80;
    mem_w32(c->r[1], stack);
    auto call = [&](uint32_t address, std::initializer_list<uint32_t> with) {
        int i = 3;
        for (uint32_t value : with) c->r[i++] = value;
        call_indirect(c, address);
    };
    const float away = 1024.0f * (float(int32_t(layer)) - 0.5f), place[3] = { floatAt(position), floatAt(position + 4) + away, floatAt(position + 8) + away };
    for (int i = 0; i < 12; i++) mem_w32(matrix + i * 4, bitsOf(i % 4 == 3 ? place[i / 4] : i % 5 == 0 ? 1.0f : 0.0f));
    call(SET_MATRIX, { mem_r32(MATRIX_OWNER), matrix });
    for (int i = 0; i < PALETTES; i++) {
        call(INIT_PALETTE, { object, mem_r32(map + 0x18) + i * 0x20, 2, 16 });
        call(LOAD_PALETTE, { object, mem_r32(PALETTE_NAMES + i * 4) });
    }
    makeCorners(map, position, grid);
    for (int i = 0; i < PALETTES; i++) {
        if (!quarters[i]) continue;
        mem_w32(c->r[1] + 8, mem_r32(PALETTE_NAMES + i * 4)); // The ninth argument
        call(INIT_PICTURE, { object, mem_r32(map + 4), 0x80, 0x200, 8, 0, 0, 0 });
        call(LOAD_PICTURE, { object, 0 });
        call(BEGIN, { 0x80, 0, uint32_t(quarters[i] * 4) });
        send(corners + starts[i], quarters[i] * QUARTER);
    }
    c->r[1] = stack;
    c->lr = back;
}

// FOUR_SWORDS_MAPS=original uses the game's own, =check compares both, and either says how long it takes
static void measureMap(CPU *c, bool original) {
    static double micros = 0;
    static int count = 0;
    const auto from = std::chrono::steady_clock::now();
    original ? orig_drawTileMap(c) : drawMap(c);
    micros += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - from).count();
    if (++count % 2000 == 0) fprintf(stderr, "[maps] %d drawn, %.1f us each\n", count, micros / count);
}
static void checkMap(CPU *c) {
    static int same = 0, different = 0;
    const CPU before = *c;
    const uint32_t PI_BASE = 0xCC00300C, PI_END = 0xCC003010, PI_AT = 0xCC003014, ADDRESS = 0x03FFFFE0;
    const uint32_t base = mmio_read32(PI_BASE) & ADDRESS, end = (mmio_read32(PI_END) & ADDRESS) + 32;
    auto written = [&] { return (mmio_read32(PI_AT) & ADDRESS) - base + g_gp_len; };
    auto run = [&](bool original) {
        const uint32_t from = written();
        original ? orig_drawTileMap(c) : drawMap(c);
        std::string bytes;
        const uint32_t size = end - base, lines = written() - g_gp_len;
        for (uint32_t i = from; i % size != lines % size; i = (i + 1) % size) bytes += char(*HOST(0x80000000 | (base + i % size)));
        bytes.append((const char *)g_gp_buf, g_gp_len);
        // The game leaves the unused bits of a palette's address as they were on its stack
        for (size_t at = 0; (at = bytes.find("\x61\x64", at)) != std::string::npos && at + 2 < bytes.size(); at += 2) bytes[at + 2] &= 0x1F;
        *c = before;
        return bytes;
    };
    run(true); // It also sends what was left to send from before
    const std::string first = run(true);
    const std::string second = run(false);
    const bool equal = first == second;
    equal ? same++ : different++;
    if (!equal && different < 5) {
        const size_t at = std::mismatch(first.begin(), first.begin() + std::min(first.size(), second.size()), second.begin()).first - first.begin();
        fprintf(stderr, "[maps] different: %zu and %zu bytes, from %zu:", first.size(), second.size(), at);
        for (const std::string *bytes : { &first, &second })
            for (size_t i = at & ~7; i < std::min(bytes->size(), (at & ~7) + 24); i++) fprintf(stderr, "%s%02X", i % 8 ? "" : " ", uint8_t((*bytes)[i]));
        fprintf(stderr, "\n");
    }
    if ((same + different) % 500 == 0) fprintf(stderr, "[maps] %d the same, %d different\n", same, different);
}

extern "C" void hle_drawTileMap(CPU *c) {
    static const char *const wanted = getenv("FOUR_SWORDS_MAPS");
    if (!wanted) return drawMap(c);
    if (!strcmp(wanted, "check")) return checkMap(c);
    measureMap(c, !strcmp(wanted, "original"));
}
