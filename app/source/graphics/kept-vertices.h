// The game sends its maps whole for every picture, mostly the same ones, and only their place changes. So what comes again is
// kept as the chip reads it, without its place, which the vertex shader's matrix adds
#pragma once
#include <cstdint>
#include "gx.h"
#include "gx_front.h"

struct Kept {
    uint8_t *vertices; // Null if they aren't kept, or not any more
    uint16_t *indices; // Behind them, in the same piece of memory
    uint32_t bytes, stride, count;
    uint32_t lastUsed, seen, looked, written, changes;
    uint64_t arrays; // A hash of what the indices lead to
    struct {
        const uint8_t *from;
        uint32_t size;
    } ranges[11]; // Where that is
    int rangeCount;
};
static const int KEEP_FROM = 48; // Vertices: fewer aren't worth it

// Those of this draw, or null if it should be sent the usual way
Kept *findKept(const Gx &g, GxFront::Reader &r, int primitive, int format, int count, const uint8_t *data, int size);
void freeOldVertices(); // Once a picture
