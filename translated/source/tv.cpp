#include "choices.h"
#include "tv.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#include "../gcn-recomp/runtime/gx/gl.h"
#include "gbas.h"

extern std::atomic<uint32_t> gameFrames; // game-hooks.cpp

static uint32_t milliseconds() {
    using namespace std::chrono;
    return duration_cast<std::chrono::milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// --- Where everything goes, in a TV picture of 1920 by 1080 ---

struct Place {
    float x, y, w, h;
};
static const float TV_WIDTH = 1920, TV_HEIGHT = 1080, GBA_SHAPE = 1.5f; // Width by height
static Place gamePlace = { 0, 0, 1440, 1080 }, gbaPlaces[4]; // Without a width it isn't shown
uint32_t playersThere = 1, playersOnDevices = 0;

// Whole pixels, as neighbours would leave a gap otherwise
struct Screen {
    int width, height;
    float unit, left, top;
    void rect(const Place &p, int to[4]) const {
        const int x = lroundf(left + p.x * unit), y = lroundf(top + p.y * unit);
        to[0] = x, to[1] = y, to[2] = lroundf(left + (p.x + p.w) * unit) - x, to[3] = lroundf(top + (p.y + p.h) * unit) - y;
    }
};
static Screen screen = {};

static void moveTo(Place &p, const Place &goal) {
    if (!p.w) {
        p = goal;
        return;
    }
    float *now = &p.x;
    const float *want = &goal.x;
    bool near = true;
    for (int k = 0; k < 4; k++) near &= fabsf(want[k] - now[k]) < 4;
    for (int k = 0; k < 4; k++) now[k] = near ? want[k] : now[k] + (want[k] - now[k]) * 0.3f;
}

static void arrange() {
    // The game at the left and the GBA screens at the right. Screens in use are large, at the top, and the others wait in a
    // row below them. Places move there over a few pictures
    int inUse[4], waiting[4], using_ = 0, resting = 0;
    for (int i = 0; i < 4; i++) {
        if (!gbaHasPicture(i) || playersOnDevices >> i & 1) continue;
        if (gbaInUse(i)) inUse[using_++] = i;
        else if (playersThere >> i & 1) waiting[resting++] = i;
    }
    Place goals[4] = {}, game = { 0, 0, 1440, TV_HEIGHT };
    if (!using_ && !resting) game.x = 240; // Nothing beside it, so in the middle
    if (!using_) {
        const float h = resting > 3 ? 270 : 320, w = h * GBA_SHAPE;
        for (int k = 0; k < resting; k++) goals[waiting[k]] = { game.w + (TV_WIDTH - game.w - w) / 2, k * h, w, h };
    }
    else {
        const float h = std::min(480.0f, (TV_HEIGHT - (resting ? 120 : 0)) / using_), w = h * GBA_SHAPE;
        const float left = std::min(1440.0f, TV_WIDTH - w), column = TV_WIDTH - left;
        game = { 0, (TV_HEIGHT - left * 0.75f) / 2, left, left * 0.75f };
        for (int k = 0; k < using_; k++) goals[inUse[k]] = { left + (column - w) / 2, k * h, w, h };
        if (resting) {
            const float below = TV_HEIGHT - using_ * h, small = std::min({ column / resting / GBA_SHAPE, below, 160.0f });
            for (int k = 0; k < resting; k++) goals[waiting[k]] = { left + k * small * GBA_SHAPE, using_ * h, small * GBA_SHAPE, small };
        }
    }
    moveTo(gamePlace, game);
    for (int i = 0; i < 4; i++) {
        if (goals[i].w) moveTo(gbaPlaces[i], goals[i]);
        else gbaPlaces[i] = {};
    }
}

void placeGame(int width, int height, int rect[4]) {
    const float unit = std::min(width / TV_WIDTH, height / TV_HEIGHT);
    screen = { width, height, unit, (width - TV_WIDTH * unit) / 2, (height - TV_HEIGHT * unit) / 2 };
    arrange();
    screen.rect(gamePlace, rect);
}

// --- Drawing a texture somewhere ---

static GLuint compile(GLenum kind, const char *text) {
    const GLuint s = glCreateShader(kind);
    glShaderSource(s, 1, &text, nullptr);
    glCompileShader(s);
    GLint good = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &good);
    if (!good) {
        char why[500];
        glGetShaderInfoLog(s, sizeof(why), nullptr, why);
        fprintf(stderr, "The TV's shader: %s\n", why);
    }
    return s;
}
struct Part {
    GLuint texture;
    float x0, y0, x1, y1;
};
static void drawAt(const Part &part, const Place &p, bool over) {
    static GLuint program = 0, corners = 0;
    static GLint where = 0;
    if (!program) {
        program = glCreateProgram();
        glAttachShader(program, compile(GL_VERTEX_SHADER,
            GCN_GLSL_VERSION "uniform vec4 part; out vec2 at;\n"
            "void main() { vec2 c = vec2(gl_VertexID & 1, gl_VertexID >> 1); at = mix(part.xy, part.zw, c); gl_Position = vec4(c.x * 2.0 - 1.0, 1.0 - c.y * 2.0, 0.0, 1.0); }"));
        glAttachShader(program, compile(GL_FRAGMENT_SHADER,
            GCN_GLSL_VERSION "uniform sampler2D picture; in vec2 at; out vec4 color;\nvoid main() { color = texture(picture, at); }"));
        glLinkProgram(program);
        where = glGetUniformLocation(program, "part");
        glGenVertexArrays(1, &corners);
    }
    int to[4];
    screen.rect(p, to);
    glViewport(to[0], screen.height - to[1] - to[3], to[2], to[3]);
    glUseProgram(program);
    glBindVertexArray(corners);
    glActiveTexture(GL_TEXTURE0);
    glBindSampler(0, 0);
    glBindTexture(GL_TEXTURE_2D, part.texture);
    glUniform4f(where, part.x0, part.y0, part.x1, part.y1);
    if (over) glEnable(GL_BLEND), glBlendEquation(GL_FUNC_ADD), glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    if (over) glDisable(GL_BLEND);
}
static GLuint makeTexture(GLint format, int width, int height, GLenum order, GLenum type) {
    GLuint t;
    glGenTextures(1, &t);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0, order, type, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

// --- The GBA screens ---

#ifdef GCN_GL_ES
static const GLenum GBA_DOTS = GL_UNSIGNED_SHORT_5_5_5_1; // Red is highest here, and lowest in a GBA
#else
static const GLenum GBA_DOTS = GL_UNSIGNED_SHORT_1_5_5_5_REV;
#endif
static void drawGba(int i, const Place &place) {
    static GLuint textures[4];
    static uint32_t seen[4];
    if (!textures[i]) textures[i] = makeTexture(GL_RGB5_A1, 240, 160, GL_RGBA, GBA_DOTS);
    seen[i] = gbaPicture(i, seen[i], [&](const uint16_t *dots) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, textures[i]);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
#ifdef GCN_GL_ES
        static uint16_t turned[240 * 160];
        for (int d = 0; d < 240 * 160; d++) turned[d] = dots[d] << 11 | (dots[d] & 0x3E0) << 1 | (dots[d] >> 9 & 0x3E) | 1;
        dots = turned;
#endif
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 240, 160, GL_RGBA, GBA_DOTS, dots);
    });
    // Each dot as a whole number of pixels stays sharp without smoothing, which is easier to read
    int to[4];
    screen.rect(place, to);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, textures[i]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, to[2] % 240 ? GL_LINEAR : GL_NEAREST);
    drawAt({ textures[i], 0, 0, 1, 1 }, place, false);
}

// --- Text ---

static const int CHARACTERS = 97, ARROW_LEFT = 127, ARROW_RIGHT = 128; // From the space on
struct Font { // As setup/make_letters.py writes it
    uint32_t height;
    struct {
        uint32_t dots;
        int8_t left;
        uint8_t width, advance, unused;
    } letters[CHARACTERS];
};
extern "C" const uint8_t letterFile[];
#ifdef _WIN32
#define LETTERS_SECTION ".section .rdata,\"dr\""
#else
#define LETTERS_SECTION ".section .rodata"
#endif
__asm__(LETTERS_SECTION "\n.balign 4\n.global letterFile\nletterFile:\n.incbin \"" FOUR_SWORDS_LETTERS "\"\n.text");
static uint32_t big32(uint32_t v) { return __builtin_bswap32(v); } // The file has the highest byte first
static const Font &LARGE = ((const Font *)letterFile)[0], &SMALL = ((const Font *)letterFile)[1];

static const int LARGE_HEIGHT = big32(LARGE.height);

static const uint32_t WHITE = 0xFFFFFFFF, YELLOW = 0xFFE25AFF, OUTLINE = 0x1E220CFF;
static const uint32_t BROWN = 0x4A2E16FF, LIGHT_BROWN = 0x6E4C28FF, FADED = 0x967A48FF, DARK = 0x2A1C0EE0;
struct Sheet {
    uint32_t color, edge;
};
static const Sheet PAPER = { 0xBEA064FF, 0x54361AFF }, SIGN = { 0x5C9630FF, 0x223C14FF }; // Like those of the game's own menus
static const uint32_t PLAYER_COLORS[4] = { 0x3CA848FF, 0xD84438FF, 0x4478E8FF, 0xA050C8FF }; // As the four Links

static int widthOf(const Font &font, const char *text) {
    int width = 0;
    for (; *text; text++) width += font.letters[uint8_t(*text) - ' '].advance;
    return width;
}

static float roughness(uint32_t seed, int x, int y) { // From 0 to 1, always the same for the same place
    uint32_t n = seed * 0x9E3779B1u ^ x * 0x85EBCA6Bu ^ y * 0xC2B2AE35u;
    n = (n ^ n >> 15) * 0x2C1B3C6Du;
    return (n >> 8 & 0xFFFF) / 65535.0f;
}

// Paper with text, in pixels of a TV picture of 1080 lines
class Board {
    std::vector<uint32_t> dots;
    GLuint texture = 0;
    const int width, height;

    void blend(int x, int y, uint32_t color, uint32_t cover) { // Cover is from 0 to 255
        if (x < 0 || y < 0 || x >= width || y >= height) return;
        uint32_t &to = dots[y * width + x];
        const uint32_t alpha = (color & 255) * cover / 255;
        if (alpha == 255) {
            to = color;
            return;
        }
        // Colors are kept multiplied by their alpha, which is how drawPart lays them over a picture
        uint32_t sum = 0;
        for (int shift = 0; shift < 32; shift += 8)
            sum |= ((shift ? color >> shift & 255 : 255) * alpha + (to >> shift & 255) * (255 - alpha)) / 255 << shift;
        to = sum;
    }

public:
    Board(int width, int height) : width(width), height(height) {}
    void clear() { dots.assign(width * height, 0); }
    void write(const Font &font, const char *text, int x, int y, uint32_t color) {
        for (; *text; text++) {
            const auto &l = font.letters[uint8_t(*text) - ' '];
            const uint8_t *dots = letterFile + big32(l.dots);
            for (int row = 0; row < int(big32(font.height)); row++)
                for (int k = 0; k < l.width; k++, dots++)
                    if (*dots) blend(x + l.left + k, y + row, color, *dots);
            x += l.advance;
        }
    }
    void fill(int left, int top, int w, int h, int radius, uint32_t color) { // With round corners
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const float dx = radius - 0.5f - std::min(x, w - 1 - x), dy = radius - 0.5f - std::min(y, h - 1 - y);
                const float cover = dx > 0 && dy > 0 ? std::clamp(radius + 0.5f - sqrtf(dx * dx + dy * dy), 0.0f, 1.0f) : 1;
                blend(left + x, top + y, color, cover * 255);
            }
    }
    void outlined(const Font &font, const char *text, int x, int y, uint32_t color) {
        static const int8_t around[12][2] = { { 3, 0 }, { -3, 0 }, { 0, 3 }, { 0, -3 }, { 2, 2 }, { -2, 2 }, { 2, -2 }, { -2, -2 }, { 1, 3 },
            { -1, 3 }, { 1, -3 }, { -1, -3 } };
        for (auto &a : around) write(font, text, x + a[0], y + a[1], OUTLINE);
        write(font, text, x, y, color);
    }
    void sheet(int left, int top, int w, int h, const Sheet &sheet, int torn, bool shadow) {
        // Torn along its sides: each side has a point every 14 pixels, up to so far inside, and goes straight between them
        const auto side = [&](int which, int along) {
            const int k = along / 14;
            const float part = along % 14 / 14.0f;
            return torn * (roughness(w + which, k, 0) * (1 - part) + roughness(w + which, k + 1, 0) * part);
        };
        static const int GRAIN_WIDTH = 6, GRAIN_HEIGHT = 3, SHADOW = 12;
        for (int y = 0; y < h + (shadow ? SHADOW : 0); y++) {
            const float fromLeft = side(0, y), fromRight = side(1, y);
            for (int x = 0; x < w; x++) {
                const float up = y - side(2, x), down = h - 1 - y - side(3, x);
                const float across = std::min(x - fromLeft, w - 1 - x - fromRight), inside = std::min({ across, up, down });
                if (shadow && inside < 1) {
                    const float soft = std::min({ across, up - 8, down + SHADOW }) / SHADOW;
                    if (soft > 0) blend(left + x, top + y, 0x00000070, std::min(1.0f, soft) * 255);
                }
                if (inside <= 0) continue;
                if (inside < 4) {
                    blend(left + x, top + y, sheet.edge, std::min(1.0f, inside) * 255);
                    continue;
                }
                const int gx = x / GRAIN_WIDTH, gy = y / GRAIN_HEIGHT;
                const float px = x % GRAIN_WIDTH / float(GRAIN_WIDTH), py = y % GRAIN_HEIGHT / float(GRAIN_HEIGHT);
                const float grain = (roughness(7, gx, gy) * (1 - px) + roughness(7, gx + 1, gy) * px) * (1 - py)
                    + (roughness(7, gx, gy + 1) * (1 - px) + roughness(7, gx + 1, gy + 1) * px) * py;
                const int change = (grain - 0.5f) * 34;
                uint32_t color = 255;
                for (int shift = 8; shift < 32; shift += 8) color |= std::clamp(int(sheet.color >> shift & 255) + change, 0, 255) << shift;
                blend(left + x, top + y, color, 255);
            }
        }
    }
    void keep(std::vector<uint32_t> &copy) const { copy = dots; }
    void putBack(const std::vector<uint32_t> &copy) { dots = copy; }
    void finish() {
        if (!texture) texture = makeTexture(GL_RGBA8, width, height, GL_RGBA, GL_UNSIGNED_BYTE);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        std::vector<uint32_t> turned(dots.size()); // Red is the first byte
        for (size_t i = 0; i < dots.size(); i++) turned[i] = __builtin_bswap32(dots[i]);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, turned.data());
    }
    void draw(float x, float y, int w, int h) const { // Its first w by h pixels
        if (texture) drawAt({ texture, 0, 0, float(w) / width, float(h) / height }, { floorf(x), floorf(y), float(w), float(h) }, true);
    }
};

bool showSpeed = false;
static void drawSpeed() {
    // Pictures in the last half second, and the game's own speed, which counts the pictures that were left out too
    static const int WIDTH = 216, HEIGHT = 46;
    static Board board(WIDTH, HEIGHT);
    static uint32_t pictures = 0, stepsThen = 0;
    static uint32_t then = 0;
    pictures++;
    const uint32_t now = milliseconds();
    if (now - then > 500) {
        const float time = now - then;
        const int speed = then ? std::min(99, int(pictures * 1000 / time + 0.5f)) : 0;
        const int percent = then ? std::min(999, int((gameFrames - stepsThen) * 1000 / 60.0f * 100 / time + 0.5f)) : 0;
        then = now;
        pictures = 0;
        stepsThen = gameFrames;
        board.clear();
        const uint32_t color = percent >= 95 ? 0x70F080FF : percent >= 75 ? 0xFFE040FF : 0xFF7060FF; // Green, yellow or red
        char text[20];
        board.fill(0, 0, WIDTH, HEIGHT, 14, DARK);
        snprintf(text, sizeof(text), "%d FPS", speed);
        board.write(SMALL, text, 16, 8, color);
        snprintf(text, sizeof(text), "%d%%", percent);
        board.write(SMALL, text, WIDTH - 16 - widthOf(SMALL, text), 8, color);
        board.finish();
    }
    board.draw(16, 16, WIDTH, HEIGHT);
}

static char message[2][128];
static int messagePlayer = -1;
static uint32_t messageStart = 0, messageEnd = 0;
static bool messageNew = false;
void showMessage(const char *first, const char *second, int seconds, int player) {
    snprintf(message[0], sizeof(message[0]), "%s", first);
    snprintf(message[1], sizeof(message[1]), "%s", second);
    messagePlayer = player;
    messageStart = milliseconds();
    messageEnd = messageStart + seconds * 1000;
    messageNew = true;
}
static void drawMessage() {
    // Two lines near the bottom of the game's picture, with the player's number in their color if it's about one
    static const int MOST = 1300, HEIGHT = 136, PAPER_HEIGHT = 124, BADGE = 68;
    static Board board(MOST, HEIGHT);
    static int width = 0;
    const uint32_t now = milliseconds();
    if (now >= messageEnd) return;
    if (messageNew) {
        board.clear();
        const int left = messagePlayer >= 0 ? 28 + BADGE + 22 : 38;
        width = std::min(MOST, left + std::max(widthOf(LARGE, message[0]), widthOf(SMALL, message[1])) + 40);
        board.sheet(0, 0, width, PAPER_HEIGHT, PAPER, 9, true);
        if (messagePlayer >= 0) {
            const char number[2] = { char('1' + messagePlayer), 0 };
            board.fill(28, (PAPER_HEIGHT - BADGE) / 2, BADGE, BADGE, BADGE / 2, PLAYER_COLORS[messagePlayer]);
            board.outlined(LARGE, number, 28 + (BADGE - widthOf(LARGE, number)) / 2, (PAPER_HEIGHT - LARGE_HEIGHT) / 2, WHITE);
        }
        board.write(LARGE, message[0], left, 21, BROWN);
        board.write(SMALL, message[1], left, 68, LIGHT_BROWN);
        board.finish();
        messageNew = false;
    }
    // It slides in from below, and out again
    const float time = std::min(now - messageStart, messageEnd - now) / 250.0f;
    const float away = 1 - std::min(1.0f, time), top = TV_HEIGHT - HEIGHT - 32;
    board.draw(gamePlace.x + (gamePlace.w - width) / 2, top + (TV_HEIGHT - top) * away * away, width, HEIGHT);
}

// The paper has some room around it on the board, for the sign at its top and its shadow
static const int MENU_WIDTH = 900, MENU_PAPER = 26, MENU_ROW = 60, MENU_TOP = 104, MENU_BOTTOM = 92, MENU_EDGE = 30;
static bool menuShown = false;
static int menuHeight = 0;
static Board menuBoard(MENU_WIDTH, MENU_TOP + MENU_LINES * MENU_ROW + MENU_BOTTOM);
void showMenu(const MenuLine *lines, int count, int chosen) {
    static const int NAMES = 64, VALUES = 460, VALUES_END = MENU_WIDTH - 80, SIGN_WIDTH = 330;
    static std::vector<uint32_t> empty; // The paper with only the sign, as drawing that takes a while
    menuHeight = MENU_TOP + count * MENU_ROW + MENU_BOTTOM;
    menuBoard.clear();
    const auto middle = [](const Font &font, const char *text, int from, int to) { return (from + to - widthOf(font, text)) / 2; };
    if (empty.empty()) {
        static const char *const title = "Options", *const help = "A: Change      B: Close";
        menuBoard.sheet(0, MENU_PAPER, MENU_WIDTH, menuHeight - MENU_PAPER - 12, PAPER, 14, true);
        menuBoard.sheet((MENU_WIDTH - SIGN_WIDTH) / 2, 0, SIGN_WIDTH, 78, SIGN, 9, false);
        menuBoard.outlined(LARGE, title, middle(LARGE, title, 0, MENU_WIDTH), (78 - LARGE_HEIGHT) / 2, YELLOW);
        menuBoard.write(SMALL, help, middle(SMALL, help, 0, MENU_WIDTH), menuHeight - 78, LIGHT_BROWN);
        menuBoard.keep(empty);
    }
    else menuBoard.putBack(empty);
    for (int i = 0; i < count; i++) {
        const int y = MENU_TOP + i * MENU_ROW, textTop = y + (MENU_ROW - LARGE_HEIGHT) / 2;
        const auto text = [&](const char *words, int x) {
            if (i == chosen) menuBoard.outlined(LARGE, words, x, textTop, YELLOW);
            else menuBoard.write(LARGE, words, x, textTop, BROWN);
        };
        if (i == chosen) {
            menuBoard.sheet(34, y + 1, MENU_WIDTH - 68, MENU_ROW - 2, SIGN, 7, false);
            const char left[2] = { char(ARROW_LEFT), 0 }, right[2] = { char(ARROW_RIGHT), 0 };
            text(left, VALUES - 20);
            text(right, VALUES_END + 20 - widthOf(LARGE, right));
        }
        text(lines[i].name, NAMES);
        if (lines[i].value) text(lines[i].value, middle(LARGE, lines[i].value, VALUES, VALUES_END));
        else
            for (int k = 0; k < lines[i].most; k++) {
                const int step = (VALUES_END - VALUES - 40) / lines[i].most, x = VALUES + 23 + k * step;
                const bool on = k < lines[i].level;
                if (i == chosen) menuBoard.fill(x - 2, y + 15, step - 2, MENU_ROW - 30, 7, OUTLINE);
                menuBoard.fill(x, y + 17, step - 6, MENU_ROW - 34, 5, i == chosen ? on ? YELLOW : SIGN.edge : on ? BROWN : FADED);
            }
    }
    menuBoard.finish();
    menuShown = true;
}
void hideMenu() { menuShown = false; }
static void drawMenu() { // At the bottom of the game's picture, which shows how another choice looks
    menuBoard.draw(gamePlace.x + (gamePlace.w - MENU_WIDTH) / 2, TV_HEIGHT - menuHeight - 20, MENU_WIDTH, menuHeight);
}

// --- Showing it all ---

static void save() {
    // For tests: FOUR_SWORDS_TV=folder keeps the whole picture once a second, or every FOUR_SWORDS_TV_EVERY of them
    static const char *const folder = getenv("FOUR_SWORDS_TV"), *const often = getenv("FOUR_SWORDS_TV_EVERY");
    static uint32_t count = 0;
    static const uint32_t from = getenv("FOUR_SWORDS_TV_FROM") ? atoi(getenv("FOUR_SWORDS_TV_FROM")) : 0; // The game's frame it begins at
    // FOUR_SWORDS_WHITE=x:y:width:height logs how many white dots are there in every picture, and FOUR_SWORDS_SLOW=ms makes each take longer
    static const char *const white = getenv("FOUR_SWORDS_WHITE"), *const slow = getenv("FOUR_SWORDS_SLOW");
    static int place[4] = {};
    static const bool watched = white && sscanf(white, "%d:%d:%d:%d", &place[0], &place[1], &place[2], &place[3]) == 4;
    if (slow && gameFrames >= from) std::this_thread::sleep_for(std::chrono::milliseconds(atoi(slow)));
    if (watched && gameFrames >= from) {
        std::vector<uint8_t> dots(place[2] * place[3] * 4);
        glReadPixels(place[0], screen.height - place[1] - place[3], place[2], place[3], GL_RGBA, GL_UNSIGNED_BYTE, dots.data());
        int found = 0;
        for (size_t i = 0; i < dots.size(); i += 4) found += std::min({ dots[i], dots[i + 1], dots[i + 2] }) > 240;
        fprintf(stderr, "[white] frame %u: %d\n", gameFrames.load(), found);
    }
    if (!folder || gameFrames < from || ++count % (often ? atoi(often) : 60)) return;
    std::vector<uint8_t> dots(screen.width * screen.height * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, screen.width, screen.height, GL_RGBA, GL_UNSIGNED_BYTE, dots.data());
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    char name[30];
    snprintf(name, sizeof(name), "/tv-%06u.ppm", count);
    FILE *f = fopen((std::string(folder) + name).c_str(), "wb");
    if (!f) return;
    fprintf(f, "P6 %d %d 255\n", screen.width, screen.height);
    for (int y = screen.height; y--;)
        for (int x = 0; x < screen.width; x++) fwrite(&dots[(y * screen.width + x) * 4], 1, 3, f);
    fclose(f);
}

// How smooth it was on a TV or console, for log.txt
[[maybe_unused]] static void logSpeed() {
    static uint32_t then = 0, last = 0, pictures = 0, longest = 0, late = 0, stepsThen = 0;
    const uint32_t now = milliseconds(), took = now - last;
    last = now;
    if (!then || took > 1000) {
        then = now, stepsThen = gameFrames, pictures = longest = late = 0;
        return;
    }
    pictures++, longest = std::max(longest, took), late += took > 25;
    if (now - then < 10000) return;
    const float seconds = (now - then) / 1000.0f;
    fprintf(stderr, "Speed: %.1f pictures a second, the game at %.0f%%, slowest picture %u ms, %u late, detail %s\n", pictures / seconds,
        (gameFrames - stepsThen) / seconds / 0.6f, longest, late, choices.fine ? "fine" : "fast");
    then = now, stepsThen = gameFrames, pictures = longest = late = 0;
}

void drawTv(int, int) {
#if defined(__SWITCH__) || defined(__WEBOS__) || defined(_WIN32)
    logSpeed();
#endif
    for (int i = 0; i < 4; i++)
        if (gbaPlaces[i].w) drawGba(i, gbaPlaces[i]);
    if (showSpeed) drawSpeed();
    if (menuShown) drawMenu();
    else drawMessage();
    save();
}
