#include "small-picture.h"
#include <coreinit/cache.h>
#include <vector>
#include <gx2/event.h>
#include <gx2/mem.h>
#include <gx2/registers.h>
#include <gx2/state.h>
#include "drawing.h"
#include "system.h"
#include "textures.h"
#include "tv.h"
using namespace Drawing;

std::atomic<int> smallEvery{ 0 };

enum State { FREE, DRAWING, SENT, TAKEN };
static struct Small {
    GX2ColorBuffer to = {};
    std::atomic<int> state{ FREE };
    uint32_t number = 0;
    OSTime stamp = 0; // The chip's, when it's done
} smalls[4]; // One is read, one may be ready, and two may be with the chip
static const int GAME_WIDTH = 608, GAME_HEIGHT = 448;
static GX2ColorBuffer half = {}; // In the game's own size, or it would get softer twice
static GX2ColorBuffer withMenu = {}; // The same with the menu over it, as the menu may change while the game stands still
static GX2Texture halfTexture, withMenuTexture;
static bool halfDrawn = false;
static GX2PixelShader *shrinkShader = nullptr;
static uint32_t count = 0;
static Small *current = nullptr;

static void makeShrinkShader() {
    // The chip alone mixes four dots, which leaves a picture of about half the size soft and jagged. These nine places, in dots of the
    // game's picture, come closest to a Lanczos filter
    static const float MIDDLE = 0.4912f, FAR = -0.0628f, NEAR = 0.19f, FAR_AWAY = 2.5f, NEAR_BY = 0.75f;
    std::vector<GxShader::Tap> taps;
    auto add = [&](float x, float y, float weight) { taps.push_back({ x / GAME_WIDTH, y / GAME_HEIGHT, weight }); };
    add(0, 0, MIDDLE);
    for (int side : { -1, 1 }) add(side * FAR_AWAY, 0, FAR), add(0, side * FAR_AWAY, FAR);
    for (int x : { -1, 1 })
        for (int y : { -1, 1 }) add(x * NEAR_BY, y * NEAR_BY, NEAR);
    shrinkShader = makeShader(GxShader(taps));
}
static bool make() {
    static int made = 0; // Only once it's needed. 1 is good, and 2 failed
    if (made) return made == 1;
    made = 2;
    const uint32_t use = GX2_SURFACE_USE_COLOR_BUFFER | GX2_SURFACE_USE_TEXTURE;
    for (GX2ColorBuffer *b : { &half, &withMenu }) {
        b->viewNumSlices = 1;
        if (!makeSurface(b->surface, GAME_WIDTH, GAME_HEIGHT, GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8, use, GX2_TILE_MODE_DEFAULT)) return false;
        GX2InitColorBufferRegs(b);
    }
    textureOf(halfTexture, half.surface);
    textureOf(withMenuTexture, withMenu.surface);
    for (Small &s : smalls) {
        s.to.viewNumSlices = 1;
        if (!makeSurface(s.to.surface, SMALL_WIDTH, SMALL_HEIGHT, GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8, use, GX2_TILE_MODE_LINEAR_ALIGNED))
            return false;
        if (s.to.surface.pitch != SMALL_WIDTH) {
            problem("the small pictures' rows", s.to.surface.pitch);
            return false;
        }
        GX2InitColorBufferRegs(&s.to);
        DCInvalidateRange(s.to.surface.image, s.to.surface.imageSize);
    }
    makeShrinkShader();
    made = 1;
    return true;
}

static void drawInto(GX2ColorBuffer &to, const PartOf &part, const GX2PixelShader *shader = nullptr, bool menu = false) {
    const GX2Surface &s = to.surface;
    GX2SetColorBuffer(&to, GX2_RENDER_TARGET_0);
    GX2SetViewport(0, 0, s.width, s.height, 0, 1);
    GX2SetScissor(0, 0, s.width, s.height);
    drawPart(part.texture, part.x0, part.y0, part.x1, part.y1, true, REPLACE, nullptr, shader);
    if (menu) drawMenuInto(s.width, s.height);
    GX2Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER, s.image, s.imageSize);
    GX2Invalidate(GX2_INVALIDATE_MODE_TEXTURE, s.image, s.imageSize);
}

static bool shrink(const PartOf *game) { // Or the last one again
    for (Small &s : smalls) {
        if (s.state != FREE) continue;
        s.state = DRAWING;
        s.number = ++count;
        if (game) drawInto(half, *game), halfDrawn = true;
        const bool menu = menuIsShown();
        if (menu) drawInto(withMenu, { &halfTexture, 0, 0, 1, 1 }, nullptr, true);
        drawInto(s.to, { menu ? &withMenuTexture : &halfTexture, 0, 0, 1, 1 }, shrinkShader);
        current = &s;
        return true;
    }
    return false;
}
void drawSmall(const PartOf &game) {
    static uint32_t last = 0;
    const int every = smallEvery;
    if (every < 0) { // Nobody wants it now, but if the menu opens, this is what's under it
        if (make()) drawInto(half, game), halfDrawn = true;
        return;
    }
    if (!every || (graphicsFrames - last < uint32_t(every) && !menuIsShown()) || !make()) return; // With the menu it may be the last for long
    // Kept in step, or a late picture would make all later ones late
    if (shrink(&game)) last = graphicsFrames - last < uint32_t(every) * 2 ? last + every : graphicsFrames;
}
void drawSmallAgain() {
    if (smallEvery <= 0 || !halfDrawn) return;
    GX2SetContextState(context); // The game's, as the screens keep what they draw into in theirs
    shrink(nullptr);
}
void smallIsSent() {
    if (!current) return;
    current->stamp = GX2GetLastSubmittedTimeStamp();
    current->state = SENT;
    current = nullptr;
}

const uint8_t *newestSmall() {
    static Small *taken = nullptr;
    Small *best = nullptr;
    const OSTime done = GX2GetRetiredTimeStamp();
    for (Small &s : smalls)
        if (s.state == SENT && s.stamp <= done && (!best || int32_t(s.number - best->number) > 0)) best = &s;
    if (!best) return nullptr;
    for (Small &s : smalls)
        if (s.state == SENT && int32_t(s.number - best->number) < 0) s.state = FREE; // Too late for these
    if (taken) taken->state = FREE;
    taken = best;
    best->state = TAKEN;
    DCInvalidateRange(best->to.surface.image, best->to.surface.imageSize);
    return (const uint8_t *)best->to.surface.image;
}
