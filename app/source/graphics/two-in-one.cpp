#include <cstring>
#include "drawing.h"
#include "test-script.h"

namespace Drawing {

// --- Two in one. In dark places the game goes over the whole picture to add some light to its alpha, and right after that to tint its
// colors. Around crystals it adds the same color twice, more and less strongly in turns. The chip can do both at once, so the first
// waits for the next draw ---

static struct {
    bool on = false;
    Gx g;
    int format, size;
    uint8_t data[4 * 64];
    float corners[4][4];
} held;

static bool isPlain(const Gx &g, uint32_t blending) {
    // One color all over, from the register that the game uses for it
    return (g.bp[BLEND_MODE] & 0xFFF) == blending && !(g.bp[GEN_MODE] >> 10 & 15) && !(g.bp[STAGE_ORDERS] & 64) && !(g.bp[DEPTH_MODE] & 1) &&
        (g.bp[ALPHA_TEST] >> 16 & 0xFF) == 0x3F && !(g.bp[DEPTH_TEXTURE] >> 2 & 3) && (g.bp[PICTURE_FORMAT] & 7) == 1 &&
        !(g.bp[FIXED_ALPHA] & 0x100) && (g.bp[0xC1] & 0xFFFFFF) == 0x08FF90;
}

static void cornersOf(Gx &g, int format, const uint8_t *data, int size, float (*corners)[4]) {
    const View view = viewOf(g);
    GxFront::Reader &reader = GxFront::Reader::of(g, format, size, &view.scaleX);
    for (int j = 0; j < 4; j++) {
        GxVertex v = {};
        reader.position(data + j * size, v);
        memcpy(corners[j], v.pos, sizeof(v.pos));
    }
}

static bool addsOneColor(const Gx &g) {
    // A white texture in one color, as strong as the register says
    return (g.bp[BLEND_MODE] & 0xFFF) == 0x42D && !(g.bp[GEN_MODE] >> 10 & 15) && (g.bp[STAGE_ORDERS] & 64) && !(g.bp[GEN_MODE] >> 16 & 7) &&
        !(g.bp[DEPTH_MODE] & 1) && (g.bp[ALPHA_TEST] >> 16 & 0xFF) == 0x3F && !(g.bp[DEPTH_TEXTURE] >> 2 & 3) &&
        (g.bp[0xC0] & 0xFFFFFF) == 0x08F28F && (g.bp[0xC1] & 0xFFFFFF) == 0x08FF90 && g.colors[1][3] >= 0;
}

static bool boundsOf(Gx &g, int format, int count, const uint8_t *data, int size, float *low, float *high) {
    const View view = viewOf(g);
    GxFront::Reader &reader = GxFront::Reader::of(g, format, size, &view.scaleX);
    for (int k = 0; k < 2; k++) low[k] = 1e9f, high[k] = -1e9f;
    for (int j = 0; j < count; j++) {
        GxVertex v = {};
        reader.position(data + j * size, v);
        if (v.pos[3] <= 0) return false;
        for (int k = 0; k < 2; k++) low[k] = std::min(low[k], v.pos[k] / v.pos[3]), high[k] = std::max(high[k], v.pos[k] / v.pos[3]);
    }
    return true;
}

static bool coversAll(const float (*c)[4]) {
    // A quad that isn't turned, and reaches over all edges
    float low[2] = { 1, 1 }, high[2] = { -1, -1 };
    for (int j = 0; j < 4; j++)
        for (int k = 0; k < 2; k++) low[k] = std::min(low[k], c[j][k] / c[j][3]), high[k] = std::max(high[k], c[j][k] / c[j][3]);
    for (int j = 0; j < 4; j++)
        for (int k = 0; k < 2; k++)
            if (const float at = c[j][k] / c[j][3]; at != low[k] && at != high[k]) return false;
    return low[0] <= -1 && low[1] <= -1 && high[0] >= 1 && high[1] >= 1;
}

static void hold(const Gx &g, int format, const uint8_t *data, int size) {
    held.g = g;
    held.format = format, held.size = size;
    memcpy(held.data, data, 4 * size);
    held.on = true;
}

void drawHeld() {
    if (!held.on) return;
    held.on = false;
    drawNow(held.g, 0, held.format, 4, held.data, held.size);
}

void onDraw(Gx &g, int primitive, int format, int count, const uint8_t *data, int size) {
    static const uint32_t ADDS_LIGHT = 0x135, TINTS = 0x44D; // How they're blended
    if (drawingOff) return;
    drawStats.asked++;
    const bool quad = !primitive && count == 4 && size <= 64;
    int16_t *color = g.colors[1];
    if (held.on && quad && isPlain(g, TINTS) && (g.bp[0xC0] & 0xFFFFFF) == 0x08FFF2 && !color[3] && !test.fullMist) {
        float corners[4][4];
        cornersOf(g, format, data, size, corners);
        const Box a = viewOf(g).scissor, b = viewOf(held.g).scissor;
        if (!memcmp(corners, held.corners, sizeof(corners)) && !memcmp(&a, &b, sizeof(Box))) {
            held.on = false;
            color[3] = held.g.colors[1][3];
            withLight = true;
            known = false;
            drawNow(g, primitive, format, count, data, size);
            sendBatch();
            withLight = known = false;
            color[3] = 0;
            return;
        }
    }
    const bool oneColor = quad && !test.fullMist && addsOneColor(g);
    if (held.on && oneColor && addsOneColor(held.g) && size == held.size && !memcmp(data, held.data, 4 * size) && !memcmp(color, held.g.colors[1], 6) &&
        !memcmp(&g.bp[0x80], &held.g.bp[0x80], 0x3C * 4) && color[3] + held.g.colors[1][3] <= 255) {
        float corners[4][4];
        cornersOf(g, format, data, size, corners);
        const Box a = viewOf(g).scissor, b = viewOf(held.g).scissor;
        if (!memcmp(corners, held.corners, sizeof(corners)) && !memcmp(&a, &b, sizeof(Box))) {
            const int16_t before = color[3];
            held.on = false;
            color[3] += held.g.colors[1][3];
            known = false;
            drawNow(g, primitive, format, count, data, size);
            sendBatch();
            known = false;
            color[3] = before;
            return;
        }
    }
    drawHeld();
    if (quad && isPlain(g, ADDS_LIGHT)) {
        hold(g, format, data, size);
        cornersOf(g, format, data, size, held.corners);
        return;
    }
    if (oneColor) {
        cornersOf(g, format, data, size, held.corners);
        if (coversAll(held.corners)) {
            hold(g, format, data, size);
            return;
        }
    }
    float low[2], high[2];
    if (count <= 8 && primitive < 5 && !test.fullMist && mayBeHaze(g) && boundsOf(g, format, count, data, size, low, high)) {
        const float w = high[0] - low[0], h = high[1] - low[1];
        if (w <= 0 || h <= 0) return; // A cloud that's still a point, which nobody sees
        wide = quad && w * h / 4 > 0.3f;
    }
    drawNow(g, primitive, format, count, data, size);
    wide = false;
}

void forgetHeld() { held.on = false; }

} // namespace Drawing
