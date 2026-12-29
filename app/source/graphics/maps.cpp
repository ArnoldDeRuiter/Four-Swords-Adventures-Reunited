// Replaces the function that sends a map to the graphics chip. The game sent all tiles for every picture, going over them once
// for each palette, which took a large part of its time. This goes over them once. Its commands stay
// where they were made, and the chip is told to use them from there, again and again while the map stays the same
#include "maps.h"
#include <algorithm>
#include <cstring>
#include <vector>
#include <coreinit/memdefaultheap.h>
#include "commands.h"
#include "drawn-packer.h"
#include "game-names.h"
#include "system.h"
#include "test-script.h"

uint32_t mapsKept = 0, mapsSent = 0;

struct Corner {
    uint16_t position, color, flags;
    uint32_t x, y;
} __attribute__((packed)); // As the chip reads it; x and y are floats
static const int PALETTES = 16, DRAW_HEADER = 3; // A draw begins with its kind and the number of corners
static const int MOST_CORNERS = 4096 * 4;

// The game's object for maps
struct GameMap {
    const uint8_t *at;
    uint32_t word(int offset) const { return *(const uint32_t *)(at + offset); }
    uint32_t pictures() const { return word(4); }
    uint32_t palettes() const { return word(0x18); }
    const uint16_t *parts() const { return (const uint16_t *)word(0x24); } // The four quarters of each kind of tile
    int width() const { return std::min(32, int(word(0x2380)) / 2); } // In tiles of 16 dots
    int height() const { return std::min(32, int(word(0x2384)) / 2); }
};

struct Layer {
    GameMap map;
    const uint16_t *tiles;
    uint32_t lastUsed, serial, size;
    bool known;
    uint64_t key; // Changes with anything that would be drawn
    uint8_t *commands; // Kept for when the map stays the same: a draw for each palette that's used. Null if there are none
    uint32_t start[PALETTES], corners[PALETTES]; // Of each palette's draw
};

static uint64_t keyOf(const GameMap &map, const float *position, const uint16_t *tiles) {
    const uint32_t *pairs = (const uint32_t *)tiles, *parts = (const uint32_t *)map.parts(), *place = (const uint32_t *)position;
    uint32_t a = place[0] ^ 0x9E3779B9, b = place[1] ^ map.word(0x2380) << 16 ^ map.word(0x2384);
    auto mix = [&](uint32_t x, uint32_t y) {
        a = (a ^ x) * 0x01000193;
        b = (b ^ y) * 0x85EBCA6B;
        a ^= b >> 15;
        b ^= a >> 13;
    };
    for (int i = 0; i < 512; i++) {
        uint32_t two = pairs[i], first = two >> 16, second = two & 0xFFFF;
        mix(two, i);
        if (first) mix(parts[first * 2], parts[first * 2 + 1]);
        if (second) mix(parts[second * 2], parts[second * 2 + 1]);
    }
    return uint64_t(a) << 32 | b;
}

template <typename Each> static void eachQuarter(const GameMap &map, const uint16_t *tiles, Each each) {
    // In the game's order: four blocks of 16 by 16 tiles, each tile as four quarters of 8 by 8 dots
    const uint16_t *parts = map.parts();
    int width = map.width(), height = map.height();
    for (int blockY = 0; blockY < 2; blockY++)
        for (int blockX = 0; blockX < 2; blockX++)
            for (int y = 0; y < 16 && blockY * 16 + y < height; y++)
                for (int x = 0; x < 16 && blockX * 16 + x < width; x++) {
                    uint32_t tile = tiles[((blockY * 2 + blockX) * 16 + y) * 16 + x];
                    if (!tile) continue;
                    for (int k = 0; k < 4; k++) each(parts[tile * 4 + k], blockX * 32 + x * 2 + (k & 1), blockY * 32 + y * 2 + (k >> 1));
                }
}

static void measure(Layer *l) {
    memset(l->corners, 0, sizeof(l->corners));
    eachQuarter(l->map, l->tiles, [&](uint32_t quarter, int, int) { l->corners[quarter >> 12] += 4; });
    l->size = 0;
    for (int i = 0; i < PALETTES; i++)
        if (l->corners[i]) {
            l->start[i] = l->size;
            l->size += DRAW_HEADER + l->corners[i] * sizeof(Corner);
        }
}

static void writeCommands(Layer *l, const float *position, uint8_t *to) {
    // Where each column and row of quarters begins and ends, worked out as the game does
    alignas(8) static float x0[64], x1[64], y0[64], y1[64];
    for (int i = 0; i < 64; i++) {
        x0[i] = (position[0] + float(i * 8)) * 0.0078125f;
        x1[i] = 0.0625f + x0[i];
        y0[i] = (position[1] + float(i * 8)) * 0.0078125f;
        y1[i] = 0.0625f + y0[i];
    }
    // Copied as whole numbers, since their places in the commands aren't aligned
    const volatile uint32_t *left = (uint32_t *)x0, *right = (uint32_t *)x1, *top = (uint32_t *)y0, *bottom = (uint32_t *)y1;
    Corner *next[PALETTES];
    for (int i = 0; i < PALETTES; i++)
        if (l->corners[i]) {
            uint8_t *draw = to + l->start[i];
            draw[0] = 0x80; // Four corners for each
            draw[1] = l->corners[i] >> 8;
            draw[2] = l->corners[i];
            next[i] = (Corner *)(draw + DRAW_HEADER);
        }
    eachQuarter(l->map, l->tiles, [&](uint32_t quarter, int x, int y) {
        Corner *c = next[quarter >> 12];
        next[quarter >> 12] += 4;
        const uint16_t a = y * 65 + x, b = a + 1, d = a + 65, e = b + 65; // The game's table of corners has 65 in a row
        const uint16_t flags = quarter & 0xFFF, mirrorX = 0x400, mirrorY = 0x800;
        const uint32_t l = left[x], r = right[x], t = top[y], u = bottom[y];
        c[0] = { a, a, flags, l, t };
        c[1] = { b, b, uint16_t(flags ^ mirrorX), r, t };
        c[2] = { e, e, uint16_t(flags ^ mirrorX ^ mirrorY), r, u };
        c[3] = { d, d, uint16_t(flags ^ mirrorY), l, u };
    });
}

// The last pictures' commands may still use a layer's, so they stay for a while after it's changed
static std::vector<std::pair<uint32_t, void *>> leaving; // Since which picture
static void letGo(Layer &l) {
    if (l.commands) leaving.push_back({ graphicsFrames, l.commands });
    l.commands = nullptr;
}
static void freeOld() {
    const uint32_t read = oldestRead(); // For a 3DS, on another thread. With two under way there's hardly a moment without one
    for (size_t i = 0; i < leaving.size();) {
        if (graphicsFrames - leaving[i].first < 8 || int32_t(leaving[i].first - read) >= -1) {
            i++;
            continue;
        }
        MEMFreeToDefaultHeap(leaving[i].second);
        leaving[i] = leaving.back();
        leaving.pop_back();
    }
}

static Layer *findLayer(const uint8_t *map, const float *position, const uint16_t *tiles) {
    static Layer layers[24];
    static uint32_t serials = 0;
    freeOld();
    Layer *l = nullptr, *oldest = layers;
    for (Layer &k : layers) {
        if (k.map.at == map && k.tiles == tiles) l = &k;
        if (k.lastUsed < oldest->lastUsed) oldest = &k;
    }
    if (!l) {
        l = oldest;
        letGo(*l);
        *l = {};
        l->map.at = map;
        l->tiles = tiles;
    }
    l->lastUsed = graphicsFrames + 1;
    uint64_t key = keyOf(l->map, position, tiles);
    if (test.wholeMaps) letGo(*l);
    if (key != l->key || !l->known) {
        letGo(*l);
        l->key = key;
        l->known = true;
        measure(l);
    }
    if (l->commands) mapsKept++;
    else mapsSent++;
    if (!l->commands && l->size && !test.wholeMaps) {
        // Right away, even if it changes again soon, as burning grass does: writing them elsewhere and copying takes longer
        l->commands = (uint8_t *)MEMAllocFromDefaultHeapEx(l->size, 64);
        if (l->commands) {
            writeCommands(l, position, l->commands);
            l->serial = ++serials;
        }
    }
    return l;
}

static uint8_t *spareCommands() {
    // For when there's no memory to keep them: made here, then sent in parts between the textures
    static uint8_t *spare = nullptr;
    if (!spare) spare = (uint8_t *)onOurStack(MEMAllocFromDefaultHeapEx, DRAW_HEADER * PALETTES + MOST_CORNERS * sizeof(Corner), 64);
    return spare;
}

static void send(const void *from, uint32_t size) {
    memcpy(game_pipe, from, size);
    game_pipe += size;
}

extern "C" void game_fn_802FC268(uint8_t *self, const float *position, int layer, const uint16_t *tiles) {
    const GameMap map = { self };
    const float away = 1024.0f * (float(layer) - 0.5f);
    float matrix[3][4] = { { 1, 0, 0, position[0] }, { 0, 1, 0, position[1] + away }, { 0, 0, 1, position[2] + away } };
    game(at::setMapMatrix, gameWord(at::mapMatrixOwner), (uint32_t)matrix);

    const uint32_t *names = (const uint32_t *)gameAddress(at::paletteNames);
    uint32_t object[8];
    for (int i = 0; i < PALETTES; i++) {
        game(at::GXInitTlutObj, (uint32_t)object, map.palettes() + i * 0x20, 2, 16);
        game(at::GXLoadTlut, (uint32_t)object, names[i]);
    }

    Layer *l = (Layer *)onOurStack(findLayer, self, position, tiles);
    if (!l->size) return;
    // Its corners, one of two tables in turn. Blows and explosions send waves through the ground, which the game puts in there for each picture
    const int turn = map.word(0x2388) & 1;
    const bool waves = int(map.word(0xC21C)) > 0;
    onOurStack(groundAt, (const uint8_t *)map.word(0x100 + turn * 4), 65 * 65 * 12, waves);
    onOurStack(groundAt, (const uint8_t *)map.word(0x108 + turn * 4), 65 * 65 * 4, waves);
    const uint8_t *commands = l->commands;
    if (!commands) {
        uint8_t *spare = spareCommands();
        if (!spare) return;
        onOurStack(writeCommands, l, position, spare);
        commands = spare;
    }
    for (int i = 0; i < PALETTES; i++)
        if (l->corners[i]) {
            game(at::GXInitTexObjCI, object, map.pictures(), 0x80, 0x200, 8, 0, 0, 0, names[i]);
            game(at::GXLoadTexObj, (uint32_t)object, 0);
            game(at::GXBegin, 0x80, 0, l->corners[i]); // For the settings it sends first. Its own header is in our commands already
            game_pipe -= DRAW_HEADER;
            const uint32_t size = DRAW_HEADER + l->corners[i] * sizeof(Corner);
            if (l->commands) {
                const uint32_t again[3] = { uint32_t(commands + l->start[i]), size, l->serial };
                *game_pipe++ = KEPT_COMMANDS;
                send(again, sizeof(again));
            }
            else send(commands + l->start[i], size);
        }
}
