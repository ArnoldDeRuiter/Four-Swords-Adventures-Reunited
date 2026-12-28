// The 3DS app's pages on the lower screen: paper with a green sign and text, like the menus of the game and the Wii U app (tv.cpp there),
// and the title's picture above while it looks for the Wii U
#pragma once
#include <3ds.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace Paper {

static const int CHARACTERS = 97; // From the space on, then two arrows: \x7F and \x80
struct Font { // As setup/make_letters.py writes it
    u32 height;
    struct {
        u32 dots;
        s8 left;
        u8 width, advance, unused;
    } letters[CHARACTERS];
};
extern "C" const u8 letterFile[], titleFile[]; // The title: 400 by 240 dots as the screen has them
static const Font &LARGE = ((const Font *)letterFile)[0], &SMALL = ((const Font *)letterFile)[1];
static const u32 YELLOW = 0xFFE25A, OUTLINE = 0x1E220C, BROWN = 0x4A2E16, FADED = 0x86683A, WHITE = 0xFFFFFF;
static const u32 PLAYERS[4] = { 0x3CA848, 0xD84438, 0x4478E8, 0xA050C8 }; // As the four Links

struct Board { // Screens have their rows upwards from the lower left corner
    u16 *to;
    int width;

    void blend(int x, int y, u32 color, u32 cover) const { // Cover is from 0 to 255
        if (x < 0 || y < 0 || x >= width || y >= 240 || !cover) return;
        u16 &d = to[x * 240 + 239 - y];
        const u32 r = d >> 11 << 3, g = (d >> 5 & 63) << 2, b = (d & 31) << 3, no = 255 - cover;
        d = ((color >> 16) * cover + r * no) / 255 >> 3 << 11 | ((color >> 8 & 255) * cover + g * no) / 255 >> 2 << 5 | ((color & 255) * cover + b * no) / 255 >> 3;
    }
    void write(const Font &font, const char *text, int x, int y, u32 color) const {
        for (; *text; text++) {
            const auto &l = font.letters[std::clamp(u8(*text) - ' ', 0, CHARACTERS - 1)];
            const u8 *dots = letterFile + l.dots;
            for (int row = 0; row < int(font.height); row++)
                for (int k = 0; k < l.width; k++) blend(x + l.left + k, y + row, color, *dots++);
            x += l.advance;
        }
    }
    void outlined(const Font &font, const char *text, int x, int y, u32 color) const {
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++) if (dx || dy) write(font, text, x + dx, y + dy, OUTLINE);
        write(font, text, x, y, color);
    }
    void gem(int x, int y, int radius, u32 color, bool lit) const { // As on the title: a tall stone with six sides
        const auto mix = [](u32 a, u32 b, int part) { // So many hundredths of the second
            u32 c = 0;
            for (int shift = 0; shift < 24; shift += 8) c |= ((a >> shift & 255) * (100 - part) + (b >> shift & 255) * part) / 100 << shift;
            return c;
        };
        if (!lit) color = mix(color, 0x7A6038, 65);
        const float edge = 1 / (radius * 0.56f);
        for (int dy = -radius - 1; dy <= radius + 1; dy++)
            for (int dx = -radius; dx <= radius; dx++) {
                // How far out it is, 1 at the edge: to the sides, or to the slopes above and below
                const float across = fabsf(dx) / (radius * 0.56f), along = (fabsf(dy) + fabsf(dx) * 0.857f) / radius, far = std::max(across, along);
                const int light = far < 0.56f ? 0 : across > along ? dx < 0 ? 18 : -18 : dy < 0 ? dx < 0 ? 55 : 30 : dx < 0 ? -28 : -42;
                const u32 c = far > 1 - edge ? OUTLINE : light > 0 ? mix(color, WHITE, lit ? light : light / 2) : mix(color, 0, -light);
                blend(x + dx, y + dy, c, std::clamp((1 - far) / edge + 1, 0.0f, 1.0f) * 255);
            }
    }
    static float roughness(u32 seed, int x, int y) { // From 0 to 1, always the same for the same place
        u32 n = seed * 0x9E3779B1u ^ x * 0x85EBCA6Bu ^ y * 0xC2B2AE35u;
        n = (n ^ n >> 15) * 0x2C1B3C6Du;
        return (n >> 8 & 0xFFFF) / 65535.0f;
    }
    void sheet(int left, int top, int w, int h, u32 color, u32 edge, int torn) const {
        // Torn along its sides: each side has a point every 7 dots, up to so far inside, and goes straight between them
        const auto side = [&](int which, int along) {
            const int k = along / 7;
            const float part = along % 7 / 7.0f;
            return torn * (roughness(w + which, k, 0) * (1 - part) + roughness(w + which, k + 1, 0) * part);
        };
        for (int x = 0; x < w; x++) {
            const float fromTop = side(2, x), fromBottom = side(3, x);
            for (int y = 0; y < h; y++) {
                const float inside = std::min(std::min(x - side(0, y), w - 1 - x - side(1, y)), std::min(y - fromTop, h - 1 - y - fromBottom));
                if (inside <= 0) continue;
                if (inside < 2) {
                    blend(left + x, top + y, edge, std::min(1.0f, inside) * 255);
                    continue;
                }
                const float px = x % 3 / 3.0f;
                const int change = ((roughness(7, x / 3, y / 2) * (1 - px) + roughness(7, x / 3 + 1, y / 2) * px) - 0.5f) * 30;
                u32 c = 0;
                for (int shift = 0; shift < 24; shift += 8) c |= std::clamp(int(color >> shift & 255) + change, 0, 255) << shift;
                blend(left + x, top + y, c, 255);
            }
        }
    }
    void sign(int left, int top, int w, int h, int torn) const { sheet(left, top, w, h, 0x5C9630, 0x223C14, torn); }
};
static int widthOf(const Font &font, const char *text) {
    int width = 0;
    for (; *text; text++) width += font.letters[std::clamp(u8(*text) - ' ', 0, CHARACTERS - 1)].advance;
    return width;
}

// --- One page. The empty paper is kept, so that a line can change without drawing all of it ---

static u16 clean[320 * 240];
static char lines[12][64]; // What each line shows
static const int CLOSE_TOP = 206; // From here on a touch closes the app

static void copyLines(u16 *to, const u16 *from, int top, int height) {
    for (int x = 0; x < 320; x++) memcpy(to + x * 240 + 240 - top - height, from + x * 240 + 240 - top - height, height * 2);
}
static void begin(u16 *screen, const char *title, int chosen = -1, int another = -1, int third = -1) { // Those three: the tops of lines that can be touched
    const Board b = { clean, 320 };
    for (int i = 0; i < 320 * 240; i++) clean[i] = 0x0884; // As the night on the title's picture
    b.sheet(4, 10, 312, 190, 0xBEA064, 0x54361A, 5);
    const int w = widthOf(LARGE, title) + 44;
    b.sign((320 - w) / 2, 2, w, 28, 3);
    b.outlined(LARGE, title, 160 - widthOf(LARGE, title) / 2, 16 - LARGE.height / 2, YELLOW);
    for (int top : { chosen, another, third })
        if (top >= 0) b.sign(10, top, 300, 22, 2);
    static const char CLOSE[] = "Touch Here to Close";
    b.sign(70, CLOSE_TOP, 180, 28, 3);
    b.outlined(SMALL, CLOSE, 160 - widthOf(SMALL, CLOSE) / 2, CLOSE_TOP + 14 - SMALL.height / 2, WHITE);
    memcpy(screen, clean, sizeof(clean));
    for (auto &l : lines) l[0] = 0;
}
// A line of text, or two with a tab between them: the second starts in the middle. Returns whether it changed
static bool line(u16 *screen, int number, int top, const char *text, u32 color = BROWN, bool centered = false, const Font &font = SMALL, bool sign = false) {
    if (!strncmp(lines[number], text, sizeof(lines[number]) - 1)) return false;
    strncpy(lines[number], text, sizeof(lines[number]) - 1);
    copyLines(screen, clean, top, font.height);
    const Board b = { screen, 320 };
    char first[64];
    memcpy(first, lines[number], sizeof(first));
    char *second = strchr(first, '\t');
    if (second) *second++ = 0;
    const auto put = [&](const char *t, int x) { sign ? b.outlined(font, t, x, top, YELLOW) : b.write(font, t, x, top, color); };
    put(first, centered ? 160 - widthOf(font, first) / 2 : 22);
    if (second) put(second, 162);
    return true;
}
static void title(u16 *screen) { memcpy(screen, titleFile, 400 * 240 * 2); } // On the upper screen

}
