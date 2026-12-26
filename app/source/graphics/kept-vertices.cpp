#include "kept-vertices.h"
#include <algorithm>
#include <map>
#include <vector>
#include <coreinit/memdefaultheap.h>
#include <gx2/mem.h>
#include "draw.h"
#include "hash.h"
#include "system.h"

typedef GxFront::Reader Reader;
static std::map<uint64_t, Kept> kept; // By everything that makes the vertices what they are, but for their place
static std::vector<std::pair<uint32_t, void *>> leaving; // To free once the chip can't be using them
static uint32_t keptBytes = 0;
static const uint32_t MOST_BYTES = 48 << 20;

static void drop(Kept &k) {
    if (!k.vertices) return;
    leaving.push_back({ drawnFrames, k.vertices });
    k.vertices = nullptr;
    keptBytes -= k.bytes;
}

template <typename Each> static void eachInput(const Reader &r, Each each) { // That comes from one of the game's arrays
    auto look = [&](const Reader::Input &in) {
        if (in.mode > 1) each(in);
    };
    look(r.pos);
    for (auto &c : r.color) look(c);
    for (auto &t : r.tex) look(t);
}

static uint64_t hashArrays(const Kept &k) {
    uint64_t h = 1;
    for (int i = 0; i < k.rangeCount; i++) {
        h = hashAll(k.ranges[i].from, k.ranges[i].size, h);
        drawStats.keptChecked += k.ranges[i].size;
    }
    return h;
}

static void findRanges(Kept &k, const Reader &r, int count, const uint8_t *data, int size) {
    // Which parts of the game's arrays are used, to know when they change
    k.rangeCount = 0;
    eachInput(r, [&](const Reader::Input &in) {
        uint32_t low = ~0u, high = 0;
        for (int i = 0; i < count; i++) {
            const uint8_t *p = data + i * size + in.offset;
            uint32_t n = in.mode == 2 ? p[0] : Gx::get(p, 2);
            low = std::min(low, n);
            high = std::max(high, n);
        }
        k.ranges[k.rangeCount].from = in.array + low * in.stride;
        k.ranges[k.rangeCount++].size = (high - low) * in.stride + in.bytes * in.parts;
    });
}

[[gnu::noinline]] static bool convert(Kept &k, Reader &r, int primitive, int count, const uint8_t *data, int size) {
    const uint32_t stride = vertexBytes(r.coords), indices = indexCount(primitive, count);
    const uint32_t bytes = ((count * stride + 63) & ~63) + 64 + indices * 2;
    if (keptBytes + bytes > MOST_BYTES) return false;
    uint8_t *to = (uint8_t *)MEMAllocFromDefaultHeapEx(bytes, 64);
    if (!to) return false;
    keptBytes += bytes;
    k.vertices = to;
    k.indices = (uint16_t *)(to + bytes - indices * 2);
    k.bytes = bytes;
    k.stride = stride;
    findRanges(k, r, count, data, size);
    k.written = writeCount;
    k.looked = drawnFrames;
    k.arrays = hashArrays(k);
    for (int i = 0; i < count; i++) {
        GxVertex v; // Only the coordinates in use are copied
        const uint8_t *p = data + i * size;
        r.rest(p, v);
        v.pos[2] = 0;
        v.pos[3] = 1;
        r.numbers(r.pos, r.find(r.pos, p), v.pos);
        memcpy(to + i * stride, &v, stride);
    }
    k.count = 0;
    GxFront::order(primitive, count, [&](int a, int b, int c) {
        k.indices[k.count++] = a;
        k.indices[k.count++] = b;
        k.indices[k.count++] = c;
    });
    GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, to, bytes);
    drawStats.converted += count;
    return true;
}

static uint64_t nameOf(const Gx &g, const Reader &r, int primitive, int format, int count, const uint8_t *data, int size) {
    // Everything that makes the vertices what they are, but for the place
    struct {
        uint32_t layout[20];
        float fixed[2][4];
    } key = {};
    uint32_t *v = key.layout;
    *v++ = primitive | format << 4 | r.coords << 8 | r.channels << 12;
    *v++ = count;
    *v++ = uint32_t(g.vcd >> 32);
    *v++ = uint32_t(g.vcd);
    for (int i = 0; i < 3; i++) *v++ = g.vat[format][i];
    for (int i = 0; i < 2; i++) *v |= (r.vertexColor[i] | r.vertexAlpha[i] << 1) << i * 2;
    memcpy(key.fixed, r.fixed, sizeof(key.fixed));
    uint64_t h = hashOf(&key, sizeof(key), 7);
    eachInput(r, [&](const Reader::Input &in) {
        const uint32_t array[2] = { uint32_t(in.array), uint32_t(in.stride) };
        h = hashOf(array, 8, h);
    });
    for (int i = 0; i < r.coords; i++) {
        const auto &c = r.out[i];
        const uint32_t from[2] = { uint32_t(c.input), c.copy || c.input < 0 };
        h = hashOf(from, 8, h);
        if (!from[1]) h = hashOf(c.m, sizeof(c.m), h);
    }
    if (g.stable) { // From commands that are kept themselves (maps.cpp), so there's no need to read them all
        const uint32_t which[2] = { g.stable, uint32_t(data) };
        return hashOf(which, 8, h ^ 0x5AB1E);
    }
    return hashAll(data, count * size, h);
}

static void checkArrays(Kept &k, uint64_t name) {
    // The game may have changed what the indices lead to
    bool look = drawnFrames - k.looked >= 30;
    for (int i = 0; i < k.rangeCount && !look; i++) look = writtenSince(k.ranges[i].from, k.ranges[i].size, k.written);
    if (!look) {
        k.changes = std::min(k.changes, 8u);
        return;
    }
    const uint32_t written = writeCount;
    if (hashArrays(k) == k.arrays) {
        k.written = written;
        k.looked = drawnFrames - (name & 7); // Not all in the same picture
    }
    else {
        drop(k);
        k.changes++;
    }
}

Kept *findKept(const Gx &g, Reader &r, int primitive, int format, int count, const uint8_t *data, int size) {
    const uint64_t name = nameOf(g, r, primitive, format, count, data, size);
    Kept &k = kept[name];
    const bool before = k.seen && drawnFrames - k.lastUsed < 30;
    if (k.lastUsed != drawnFrames || !k.seen) k.seen++;
    k.lastUsed = drawnFrames;
    if (k.vertices) checkArrays(k, name);
    if (k.vertices) return &k;
    // Worth it only for what comes again, and not for what's different each time
    if (!before || k.changes > 8 || !convert(k, r, primitive, count, data, size)) return nullptr;
    return &k;
}

void freeOldVertices() {
    for (size_t i = 0; i < leaving.size();) {
        if (drawnFrames - leaving[i].first < 4) {
            i++;
            continue;
        }
        MEMFreeToDefaultHeap(leaving[i].second);
        leaving[i] = leaving.back();
        leaving.pop_back();
    }
    if (drawnFrames % 32) return;
    for (auto i = kept.begin(); i != kept.end();) {
        if (drawnFrames - i->second.lastUsed <= 120) {
            ++i;
            continue;
        }
        drop(i->second);
        i = kept.erase(i);
    }
}
