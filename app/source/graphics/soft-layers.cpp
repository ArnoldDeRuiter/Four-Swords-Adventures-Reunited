#include <cmath>
#include <gx2/clear.h>
#include <gx2/mem.h>
#include <gx2/registers.h>
#include "drawing.h"
#include "test-script.h"

namespace Drawing {

// --- Soft things: the waterfall's mist, the light and glow of torches in dark caves, and the haze around crystals. They cover the whole picture many times,
// which is too much for the chip at full size. When there's that much, they're drawn smaller on a layer of their own, which then goes
// over the picture. They're so soft that this doesn't show ---

Soft onLayer = NOT_SOFT;
static bool muchSoft = false; // In the last picture
static float softArea = 0; // Of this picture so far, in whole pictures
static float boxLow[2], boxHigh[2]; // What's covered on the layer, from -1 to 1
static Box layerScissor; // And what the game lets be covered

// Glows and haze may be behind something. All of a kind are in one plane, so the whole layer can be compared with the picture's depth
// at once
static struct Plane {
    float slope, middle, height; // By how far up it is. The height of the face it was worked out from
    bool bent, wasBent; // Some glow isn't in it, now or in the last picture
} planes[2];
static Plane *planeOf(Soft kind) { return kind == GLOW ? &planes[0] : kind == HAZE ? &planes[1] : nullptr; }

bool wide = false;

Soft softness(const Gx &g) {
    // Soft textures that only add light to the picture's alpha, or are mixed by their alpha and only change colors
    const uint32_t mode = g.bp[BLEND_MODE], test = g.bp[ALPHA_TEST] >> 16 & 0xFF, from = mode >> 8 & 7, to = mode >> 5 & 7, writes = mode >> 3 & 3;
    const bool behind = g.bp[DEPTH_MODE] & 1;
    if (!(mode & 1) || (mode >> 11 & 1) || (g.bp[DEPTH_TEXTURE] >> 2 & 3)) return NOT_SOFT;
    Soft kind = NOT_SOFT;
    if (wide) kind = HAZE;
    else if (from == 4 && to == 5 && writes == 1) kind = behind ? GLOW : MIST;
    else if (from == 1 && to == 1 && writes == 2 && !behind && (g.bp[PICTURE_FORMAT] & 7) == 1 && !(g.bp[FIXED_ALPHA] & 0x100)) kind = LIGHT;
    const bool notEmpty = test == 0x3C && !(g.bp[ALPHA_TEST] & 0xFF); // Leaves out only what can't be seen anyway
    if (!kind || (test != 0x3F && !notEmpty)) return NOT_SOFT;
    if (kind == HAZE) return kind; // The rest was checked already
    if (kind == GLOW && ((g.bp[DEPTH_MODE] >> 4 & 1) || (g.bp[DEPTH_MODE] >> 1 & 7) != 3)) return NOT_SOFT;
    for (int s = 0; s <= int(g.bp[GEN_MODE] >> 10 & 15); s++) {
        const uint32_t order = g.bp[STAGE_ORDERS + s / 2] >> (s & 1 ? 12 : 0), map = order & 7;
        if (!(order & 64) || GxShader::indirectOn(g, s)) return NOT_SOFT;
        const uint32_t image = g.bp[(map < 4 ? 0x88 : 0xA8) + (map & 3)], format = image >> 20 & 15;
        const bool lamp = format == 14 && (image & 1023) == 63 && (image >> 10 & 1023) == 63; // The torches' round light
        if (kind == MIST ? format > 3 : !lamp) return NOT_SOFT;
    }
    return kind;
}

bool mayBeHaze(const Gx &g) {
    // Clouds of 128 x 64 dots, stretched over much of the picture, that only change colors
    const uint32_t mode = g.bp[BLEND_MODE], to = mode >> 5 & 7;
    if ((mode & 0xF1F) != 0x40D && (mode & 0xF1F) != 0x409) return false;
    if ((to != 5 && to != 1) || !(mode >> 3 & 1) || (mode >> 4 & 1) || (g.bp[DEPTH_MODE] & 31) != 7) return false;
    if ((g.bp[ALPHA_TEST] >> 16 & 0xFF) != 0x3F || (g.bp[DEPTH_TEXTURE] >> 2 & 3)) return false;
    bool cloud = false;
    auto look = [&](uint32_t map) {
        const uint32_t image = g.bp[(map < 4 ? 0x88 : 0xA8) + (map & 3)];
        cloud |= (image & 0xFFFFF) == (63 << 10 | 127);
        return (image >> 20 & 15) <= 3;
    };
    for (int s = 0; s <= int(g.bp[GEN_MODE] >> 10 & 15); s++) {
        const uint32_t order = g.bp[STAGE_ORDERS + s / 2] >> (s & 1 ? 12 : 0);
        if ((order & 64) && !look(order & 7)) return false;
    }
    for (int i = 0; i < int(g.bp[GEN_MODE] >> 16 & 7); i++) // Those that bend another texture
        if (!look(g.bp[INDIRECT_ORDERS] >> i * 6 & 7)) return false;
    return cloud;
}

bool belongsOnLayer(Soft kind) {
    const Plane *plane = planeOf(kind);
    return muchSoft && !(plane && plane->wasBent);
}

void beginLayer(Soft kind, const Box &scissor) {
    sendBatch();
    GX2ClearColor(&mist, 0, 0, 0, 0);
    onLayer = kind;
    layerScissor = scissor;
    for (int k = 0; k < 2; k++) boxLow[k] = 1, boxHigh[k] = -1;
    prepare();
    drawStats.mists++;
}

void growLayer(const Box &scissor) {
    Box &b = layerScissor;
    b = { std::min(b.x0, scissor.x0), std::min(b.y0, scissor.y0), std::max(b.x1, scissor.x1), std::max(b.y1, scissor.y1) };
}
void coverLayer() {
    for (int k = 0; k < 2; k++) boxLow[k] = -1, boxHigh[k] = 1;
}

void endLayer() {
    // Lays it over the picture, as far as something is on it
    sendBatch();
    GX2Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER, mist.surface.image, mist.surface.imageSize);
    GX2Invalidate(GX2_INVALIDATE_MODE_TEXTURE, mist.surface.image, mist.surface.imageSize);
    const Soft kind = onLayer;
    onLayer = NOT_SOFT;
    prepare();
    const int w = W * SCALE, h = H * SCALE, edge = MIST_PART * 2; // Smoothing goes a little beyond
    const Box &most = layerScissor;
    const int x0 = std::max(int((boxLow[0] + 1) / 2 * w) - edge, most.x0 * SCALE), x1 = std::min(int((boxHigh[0] + 1) / 2 * w) + edge, most.x1 * SCALE);
    const int y0 = std::max(int((1 - boxHigh[1]) / 2 * h) - edge, most.y0 * SCALE), y1 = std::min(int((1 - boxLow[1]) / 2 * h) + edge, most.y1 * SCALE);
    if (x1 <= x0 || y1 <= y0) return;
    GX2SetScissor(x0, y0, x1 - x0, y1 - y0);
    const Plane *plane = planeOf(kind);
    const float depths[2] = { plane ? plane->middle + plane->slope : 0, plane ? plane->middle - plane->slope : 0 };
    drawPart(&mistTexture, 0, 0, 1, 1, true, kind == LIGHT ? ADD_ALPHA : LAY_OVER, plane && plane->height ? depths : nullptr);
    GX2SetScissor(0, 0, w, h);
}

void measureLayers() {
    // Once a picture. The two limits keep it from changing back and forth
    muchSoft = (softArea > (muchSoft ? 0.9f : 1.2f) || test.allSoft) && !test.fullMist;
    softArea = 0;
    for (Plane &p : planes) p.wasBent = p.bent, p.bent = false, p.height = 0;
}

void measureSoft(const GxVertex *four, Soft kind) {
    // Where a quad is on the picture, which goes from -1 to 1 in each direction, and how deep
    float low[2] = { 1, 1 }, high[2] = { -1, -1 };
    int lowest = 0, highest = 0;
    auto at = [&](int j, int k) { return four[j].pos[k] / four[j].pos[3]; };
    for (int j = 0; j < 4; j++) {
        for (int k = 0; k < 2; k++) low[k] = std::min(low[k], at(j, k)), high[k] = std::max(high[k], at(j, k));
        if (at(j, 1) < at(lowest, 1)) lowest = j;
        if (at(j, 1) > at(highest, 1)) highest = j;
    }
    for (int k = 0; k < 2; k++) {
        low[k] = std::max(low[k], -1.0f), high[k] = std::min(high[k], 1.0f);
        boxLow[k] = std::min(boxLow[k], low[k]), boxHigh[k] = std::max(boxHigh[k], high[k]);
    }
    softArea += std::max(0.0f, high[0] - low[0]) * std::max(0.0f, high[1] - low[1]) / 4;
    Plane *found = planeOf(kind);
    if (!found) return;
    Plane &plane = *found;
    const float height = at(highest, 1) - at(lowest, 1);
    if (height > plane.height * 2 && height > 0.05f) {
        plane.slope = (at(highest, 2) - at(lowest, 2)) / height;
        plane.middle = at(highest, 2) - at(highest, 1) * plane.slope;
        plane.height = height;
    }
    for (int j = 0; j < 4 && plane.height; j++) plane.bent |= fabsf(plane.middle + plane.slope * at(j, 1) - at(j, 2)) > 0.0005f;
}

} // namespace Drawing
