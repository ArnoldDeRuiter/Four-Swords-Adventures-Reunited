// The game's textures, as the Wii U's chip reads them
#pragma once
#include <cstdint>
#include <gx2/surface.h>
#include <gx2/texture.h>
#include "gx.h"
#include "gx_front.h"

bool makeSurface(GX2Surface &s, int w, int h, GX2SurfaceFormat format, uint32_t use, GX2TileMode tiling, bool allocate = true);
void textureOf(GX2Texture &t, const GX2Surface s); // Makes a texture that shows a surface

struct Cached {
    GX2Texture texture;
    uint32_t lastUsed;
    Cached *stack; // Where it's also a layer of, once it was needed there
    int layer; // Of its stack
    uint32_t taken; // For a stack: which layers are in use, a bit each
};
Cached *findTexture(Gx &g, const GxFront::Texture &t); // Null if there's something wrong with it
Cached *stackWith(Cached *t); // The stack that has this texture as one of its layers. Null if there's no memory for it
Cached *textureForCopy(uint32_t address, int w, int h); // For a part of the picture that the game copies to this address. Null without memory
void freeOldTextures(); // Once a picture
