// A second Switch as a player's GBA screen and controller, or a second PC. As the Android app, but with real buttons. It has nothing of the game in it
#ifdef __SWITCH__
#define PadState SwitchPadState
#include <switch.h>
#undef PadState
#endif
#include <SDL.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "../mixer.h"
#include "../../translated/gcn-recomp/runtime/hw/pad.h"
#include "../../translated/source/controls.h"

bool input_map_binds_index(int) { return false; } // The game's controls.txt isn't here

static CompanionPlayer player;
static DeviceMixer mixer{ player };
static SDL_Renderer *renderer;
static int width = 1280, height = 720;

// --- What can be chosen ---

enum { GBA_ONLY, WITH_TV, SIDE_BY_SIDE };
static struct Choices {
    int screens = WITH_TV, fast = 0, even = 0, smooth = 0, shakes = 1;
    unsigned device = 0; // It gets its place back by this number
    std::string address;
} choices;
static std::string file = "four-swords-screen.txt";

static const struct {
    const char *name, *label;
    int Choices::*value;
    int count;
    const char *words[3];
} lines[] = {
    { "screens", "Screens", &Choices::screens, 3, { "GBA", "GBA + TV", "Side by side" } },
    { "fast", "TV Picture", &Choices::fast, 2, { "30 FPS", "60 FPS" } },
    { "even", "GBA Size", &Choices::even, 2, { "Fill screen", "Even dots" } },
    { "smooth", "GBA Dots", &Choices::smooth, 2, { "Sharp", "Smooth" } },
    { "shakes", "Rumble", &Choices::shakes, 2, { "Off", "On" } },
};
static const int LINES = 5, ADDRESS = LINES, CLOSE = LINES + 1, QUIT = LINES + 2, ROWS = LINES + 3;

static void readChoices() {
    if (FILE *f = fopen(file.c_str(), "r")) {
        char name[32], word[64];
        while (fscanf(f, "%31s %63s", name, word) == 2) {
            for (auto &l : lines)
                if (!strcmp(name, l.name)) choices.*l.value = std::clamp(atoi(word), 0, l.count - 1);
            if (!strcmp(name, "device")) choices.device = strtoul(word, nullptr, 10);
            if (!strcmp(name, "address")) choices.address = word;
        }
        fclose(f);
    }
    if (!choices.device) choices.device = std::random_device()() | 1;
}
static void saveChoices() {
    FILE *const f = fopen(file.c_str(), "w");
    if (!f) return;
    for (auto &l : lines) fprintf(f, "%s %d\n", l.name, choices.*l.value);
    fprintf(f, "device %u\n", choices.device);
    if (!choices.address.empty()) fprintf(f, "address %s\n", choices.address.c_str());
    fclose(f);
}

// --- What differs between a Switch and a PC ---

static bool typing = false; // An address, on a PC's keyboard
#ifdef __SWITCH__
static void beginSystem() {
    SocketInitConfig config = *socketGetDefaultInitConfig();
    config.udp_rx_buf_size = 0x20000; // A sharp TV picture comes in bursts
    if (R_FAILED(socketInitialize(&config))) socketInitializeDefault();
    nifmInitialize(NifmServiceType_User);
    appletSetAutoSleepDisabled(true);
    player.onThread = [] { svcSetThreadCoreMask(CUR_THREAD_HANDLE, 1, 1 << 1); }; // The first core draws
}
static void endSystem() {
    appletSetAutoSleepDisabled(false);
    nifmExit();
    socketExit();
}
static std::string everyone() { // This network's own broadcast address, as the general one doesn't leave every console
    u32 address = 0, mask = 0, gateway, dns1, dns2;
    if (R_FAILED(nifmGetCurrentIpConfigInfo(&address, &mask, &gateway, &dns1, &dns2)) || !address) return "";
    const in_addr all = { address | ~mask };
    return inet_ntoa(all);
}
static void askAddress() {
    SwkbdConfig keyboard;
    char typed[32] = "";
    if (R_FAILED(swkbdCreate(&keyboard, 0))) return;
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetType(&keyboard, SwkbdType_NumPad);
    swkbdConfigSetLeftOptionalSymbolKey(&keyboard, ".");
    swkbdConfigSetHeaderText(&keyboard, "IP address of the game's Switch or PC. Empty: search");
    swkbdConfigSetInitialText(&keyboard, choices.address.c_str());
    swkbdConfigSetStringLenMax(&keyboard, 15);
    const bool good = R_SUCCEEDED(swkbdShow(&keyboard, typed, sizeof(typed)));
    swkbdClose(&keyboard);
    if (good) choices.address = typed;
}
static void fitWindow(SDL_Window *window) { // Even dots stay even: the picture isn't scaled again in the hands
    const bool docked = appletGetOperationMode() == AppletOperationMode_Console;
    const int w = docked ? 1920 : 1280;
    if (w != width) SDL_SetWindowSize(window, w, w * 9 / 16);
}
static const char *const HELP = "Press the left stick or touch the screen for options";
#else
static void beginSystem() {
    if (char *const folder = SDL_GetPrefPath("", "four-swords-screen")) file = std::string(folder) + "choices.txt", SDL_free(folder);
}
static void endSystem() {}
static std::string everyone() { return ""; }
static void askAddress() { typing = true; }
static void fitWindow(SDL_Window *) {}
static const char *const HELP = "Press F1 or click for options";
#endif

static bool wrongAddress = false;
static void join() {
    const std::string to = choices.address.empty() ? everyone() : choices.address;
    wrongAddress = !player.start(choices.device, to.c_str());
    if (wrongAddress) player.start(choices.device, everyone().c_str());
}

// --- Text, with the letters of the game's own options ---

extern "C" const uint8_t letterFile[];
#ifdef _WIN32
#define LETTERS_SECTION ".section .rdata,\"dr\""
#else
#define LETTERS_SECTION ".section .rodata"
#endif
__asm__(LETTERS_SECTION "\n.balign 4\n.global letterFile\nletterFile:\n.incbin \"" FOUR_SWORDS_LETTERS "\"\n.text");
struct Font { // As setup/make_letters.py writes it
    uint32_t height;
    struct {
        uint32_t dots;
        int8_t left;
        uint8_t width, advance, unused;
    } letters[97];
};
static uint32_t big32(uint32_t v) { return __builtin_bswap32(v); }
static const Font &font = *(const Font *)letterFile;
static SDL_Texture *letterSheet;
static int letterX[97];

static void makeLetters() {
    int across = 0;
    for (int i = 0; i < 97; i++) letterX[i] = across, across += font.letters[i].width + 1;
    const int high = big32(font.height);
    std::vector<uint32_t> dots(across * high, 0x00FFFFFF);
    for (int i = 0; i < 97; i++) {
        const uint8_t *from = letterFile + big32(font.letters[i].dots);
        for (int y = 0; y < high; y++)
            for (int x = 0; x < font.letters[i].width; x++) dots[y * across + letterX[i] + x] = 0x00FFFFFF | uint32_t(*from++) << 24;
    }
    letterSheet = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, across, high);
    SDL_UpdateTexture(letterSheet, nullptr, dots.data(), across * 4);
    SDL_SetTextureBlendMode(letterSheet, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(letterSheet, SDL_ScaleModeLinear);
}
static float widthOf(const std::string &text, float scale) {
    int all = 0;
    for (char c : text) all += font.letters[uint8_t(c) - ' '].advance;
    return all * scale;
}
static void write(const std::string &text, float x, float middle, float scale, SDL_Color color) {
    const int high = big32(font.height);
    SDL_SetTextureColorMod(letterSheet, color.r, color.g, color.b);
    for (char c : text) {
        const int i = uint8_t(c) - ' ';
        const auto &l = font.letters[i];
        const SDL_Rect from = { letterX[i], 0, l.width, high };
        const SDL_FRect to = { x + l.left * scale, middle - high * scale / 2, l.width * scale, high * scale };
        SDL_RenderCopyF(renderer, letterSheet, &from, &to);
        x += l.advance * scale;
    }
}
static void writeMiddle(const std::string &text, float x, float y, float scale, SDL_Color color) { write(text, x - widthOf(text, scale) / 2, y, scale, color); }

// --- Pictures ---

static const SDL_Color WHITE = { 255, 255, 255, 255 }, GRAY = { 170, 170, 170, 255 };
static const SDL_Color PLAYERS[] = { { 0x3F, 0xAE, 0x5A, 255 }, { 0xD9, 0x48, 0x3B, 255 }, { 0x4C, 0x7F, 0xE0, 255 }, { 0x9A, 0x5B, 0xC8, 255 } }; // As in the game
static SDL_Texture *gbaPicture, *tvPicture;
static int tvWidth = 0;

static void takePictures() {
    static uint32_t dots[CompanionPlayer::WIDTH * CompanionPlayer::HEIGHT], seen = 0, tvSeen = 0;
    static std::vector<uint32_t> tvDots(TvOnDevice::WIDTH * TvOnDevice::HEIGHT);
    const uint32_t number = player.picture(dots, CompanionPlayer::WIDTH, seen);
    if (number != seen) SDL_UpdateTexture(gbaPicture, nullptr, dots, CompanionPlayer::WIDTH * 4), seen = number;
    if (choices.screens == GBA_ONLY) return;
    const uint32_t tvNumber = player.tv.picture(tvDots.data(), TvOnDevice::WIDTH, tvSeen, tvWidth);
    if (tvNumber == tvSeen) return;
    const SDL_Rect part = { 0, 0, tvWidth, tvWidth * 3 / 4 };
    SDL_UpdateTexture(tvPicture, &part, tvDots.data(), TvOnDevice::WIDTH * 4);
    tvSeen = tvNumber;
}

static SDL_Rect fit(int w, int h, SDL_Rect in, bool even) { // The largest of that shape in the middle
    float scale = std::min(float(in.w) / w, float(in.h) / h);
    if (even && scale >= 1) scale = int(scale);
    const int across = w * scale + 0.5f, down = h * scale + 0.5f;
    return { in.x + (in.w - across) / 2, in.y + (in.h - down) / 2, across, down };
}
static void drawGba(SDL_Rect in) {
    const SDL_Rect to = fit(CompanionPlayer::WIDTH, CompanionPlayer::HEIGHT, in, choices.even);
    SDL_SetTextureScaleMode(gbaPicture, choices.smooth ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
    SDL_RenderCopy(renderer, gbaPicture, nullptr, &to);
}
static void drawTv(SDL_Rect in) {
    const SDL_Rect to = fit(4, 3, in, false), from = { 0, 0, tvWidth, tvWidth * 3 / 4 };
    if (tvWidth) SDL_RenderCopy(renderer, tvPicture, &from, &to);
}
static void drawPictures() {
    const SDL_Rect all = { 0, 0, width, height };
    if (choices.screens == GBA_ONLY || !tvWidth) return drawGba(all);
    if (choices.screens == SIDE_BY_SIDE) {
        const int tv = width * 0.53f; // Both about as high
        drawTv({ 0, 0, tv, height });
        return drawGba({ tv, 0, width - tv, height });
    }
    if (!player.inUse()) return drawTv(all); // The GBA only says that one should look at the TV
    drawGba(all);
    const int w = width * 0.24f; // In the corner where the GBA shows the least
    drawTv({ (width + height * 3 / 2) / 2 - w, height - w * 3 / 4, w, w * 3 / 4 });
}

static void drawStatus(CompanionPlayer::Status status) {
    const float s = height / 1080.0f, x = width / 2, y = height * 0.42f;
    std::string first = "Looking for the game...", second = "Start it on a Switch or PC in the same network.";
    if (status == CompanionPlayer::NO_PLACE) first = "All four places are taken.", second = "";
    if (status == CompanionPlayer::UNLIKE) first = "The two apps don't match.", second = "Get both from the same release.";
    if (status == CompanionPlayer::WAITING) first = "Connected", second = "";
    if (status == CompanionPlayer::SEARCHING && !choices.address.empty()) second = "Looking at " + choices.address;
    if (wrongAddress) second = choices.address + " isn't an IP address, so it searches.";
    writeMiddle(first, x, y, s * 1.7f, WHITE);
    writeMiddle(second, x, y + 90 * s, s, GRAY);
    writeMiddle(HELP, x, height - 90 * s, s, GRAY);
}

// --- The menu ---

static bool menu = false, running = true;
static int chosen = 0;

static SDL_FRect linePlace(int i) {
    const float s = height / 1080.0f;
    return { width / 2 - 480 * s, height / 2 + (i - ROWS / 2.0f) * 88 * s, 960 * s, 78 * s };
}
static void drawMenu() {
    const float s = height / 1080.0f;
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 190);
    SDL_RenderFillRect(renderer, nullptr);
    const int who = player.player();
    const SDL_Color bar = who >= 0 ? PLAYERS[who] : SDL_Color{ 90, 90, 90, 255 };
    for (int i = 0; i < ROWS; i++) {
        const SDL_FRect at = linePlace(i);
        if (i == chosen) SDL_SetRenderDrawColor(renderer, bar.r, bar.g, bar.b, 255);
        else SDL_SetRenderDrawColor(renderer, 46, 46, 46, 255);
        SDL_RenderFillRectF(renderer, &at);
        const float middle = at.y + at.h / 2;
        const std::string value = i < LINES ? lines[i].words[choices.*lines[i].value] : i != ADDRESS ? "" : typing ? choices.address + "_" : choices.address.empty() ? "Search" : choices.address;
        write(i < LINES ? lines[i].label : i == ADDRESS ? "Game's Address" : i == CLOSE ? "Back" : "Quit", at.x + 30 * s, middle, s, WHITE);
        write(value, at.x + at.w - 30 * s - widthOf(value, s), middle, s, WHITE);
    }
}
static void applyChoices() { player.watch(choices.screens != GBA_ONLY, choices.fast); }
static void change(int by) {
    if (chosen < LINES) {
        int &value = choices.*lines[chosen].value;
        value = (value + by + lines[chosen].count) % lines[chosen].count;
        applyChoices();
    }
}
static void closeMenu() {
    if (typing) typing = false, join();
    menu = false;
    saveChoices();
}
static void choose() {
    if (chosen < LINES) change(1);
    else if (chosen == CLOSE) closeMenu();
    else if (chosen == QUIT) running = false;
    else {
        askAddress();
        if (!typing) join(), saveChoices();
    }
}
static void touch(float x, float y) {
    if (!menu) {
        menu = true;
        return;
    }
    const SDL_FPoint at = { x, y };
    for (int i = 0; i < ROWS; i++) {
        const SDL_FRect place = linePlace(i);
        if (!SDL_PointInFRect(&at, &place)) continue;
        chosen = i;
        return choose();
    }
    closeMenu();
}

// --- Buttons ---

enum : uint32_t { A = 1, B = 2, SELECT = 4, START = 8, RIGHT = 16, LEFT = 32, UP = 64, LOWER = 128, R = 256, L = 512, STICK = 1 << 24, OPEN = 1 << 20 }; // As link.h
static uint32_t direction(int x, int y, int least) { return (x > least ? RIGHT : x < -least ? LEFT : 0) | (y > least ? UP : y < -least ? LOWER : 0); }

static uint32_t readKeyboard() {
    static const struct {
        SDL_Scancode code;
        uint32_t is;
    } map[] = { { SDL_SCANCODE_X, A }, { SDL_SCANCODE_Z, B }, { SDL_SCANCODE_RETURN, START }, { SDL_SCANCODE_BACKSPACE, SELECT }, { SDL_SCANCODE_C, SELECT },
        { SDL_SCANCODE_D, SELECT }, { SDL_SCANCODE_Q, L }, { SDL_SCANCODE_W, R }, { SDL_SCANCODE_RIGHT, RIGHT }, { SDL_SCANCODE_LEFT, LEFT }, { SDL_SCANCODE_UP, UP },
        { SDL_SCANCODE_DOWN, LOWER }, { SDL_SCANCODE_L, STICK }, { SDL_SCANCODE_J, STICK << 1 }, { SDL_SCANCODE_I, STICK << 2 }, { SDL_SCANCODE_K, STICK << 3 },
        { SDL_SCANCODE_F1, OPEN } };
    const uint8_t *const down = SDL_GetKeyboardState(nullptr);
    uint32_t held = 0;
    for (auto &m : map) held |= down[m.code] ? m.is : 0;
    return held;
}
static uint32_t readButtons() { // Every controller here is the same player's
    static const struct {
        uint16_t from;
        uint32_t is;
    } map[] = { { PAD_A, A }, { PAD_B, B }, { PAD_X, SELECT }, { PAD_Y, SELECT }, { PAD_Z, SELECT }, { PAD_START, START }, { PAD_L, L }, { PAD_R, R },
        { PAD_RIGHT, RIGHT }, { PAD_LEFT, LEFT }, { PAD_UP, UP }, { PAD_DOWN, LOWER } };
    static Controller controllers[4];
    readControls(controllers);
    uint32_t held = readKeyboard();
    for (const Controller &c : controllers) {
        if (!c.there) continue;
        for (auto &m : map) held |= c.buttons & m.from ? m.is : 0;
        held |= direction(c.x, c.y, 40);
        if (abs(c.cx) > abs(c.cy)) held |= direction(c.cx, 0, 60) / RIGHT * STICK;
        else held |= direction(0, c.cy, 60) / RIGHT * STICK;
        if (c.click) held |= OPEN;
    }
    return held;
}
static void useButtons() {
    static uint32_t before = 0;
    static bool waits = false; // What closed the menu isn't for the game
    const uint32_t held = typing ? 0 : readButtons(), pressed = held & ~before;
    before = held;
    if (pressed & OPEN) menu ? closeMenu() : (void)(menu = true);
    else if (menu && !typing) {
        if (pressed & UP) chosen = (chosen + ROWS - 1) % ROWS;
        if (pressed & LOWER) chosen = (chosen + 1) % ROWS;
        if (pressed & LEFT) change(-1);
        if (pressed & RIGHT) change(1);
        if (pressed & A) choose();
        else if (pressed & (B | START)) closeMenu();
        waits = true;
    }
    if (!held) waits = false;
    player.hold(menu || waits ? 0 : held & ~OPEN);
}
static void type(const SDL_Event &e) { // An address on a PC
    const SDL_Keycode key = e.key.keysym.sym;
    if (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_ESCAPE) typing = false, join(), saveChoices();
    else if (key == SDLK_BACKSPACE && !choices.address.empty()) choices.address.pop_back();
    else if (choices.address.size() < 15) {
        if (key >= SDLK_0 && key <= SDLK_9) choices.address += char(key);
        else if (key == SDLK_KP_0) choices.address += '0';
        else if (key >= SDLK_KP_1 && key <= SDLK_KP_9) choices.address += char('1' + key - SDLK_KP_1);
        else if (key == SDLK_PERIOD || key == SDLK_KP_PERIOD || key == SDLK_COMMA || key == SDLK_KP_COMMA) choices.address += '.';
    }
}

static void readEvents(SDL_Window *window) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (controlsEvent(e)) continue;
        if (e.type == SDL_QUIT) running = false;
        else if (e.type == SDL_FINGERDOWN) touch(e.tfinger.x * width, e.tfinger.y * height);
        else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.which != SDL_TOUCH_MOUSEID) touch(e.button.x, e.button.y);
        else if (e.type == SDL_KEYDOWN && typing) type(e);
        else if (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_F11)
            SDL_SetWindowFullscreen(window, SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
        else if (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_ESCAPE) menu ? closeMenu() : (void)(menu = true);
    }
}

static void saveScreen(const char *path) { // For tests
    SDL_Surface *const s = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_ARGB8888);
    SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch);
    SDL_SaveBMP(s, path);
    SDL_FreeSurface(s);
}

int main(int argc, char **argv) {
    SDL_SetHint(SDL_HINT_RENDER_VSYNC, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER)) return fprintf(stderr, "SDL: %s\n", SDL_GetError()), 1;
    beginSystem();
    readChoices();
    if (argc > 1) choices.address = argv[1];
    SDL_Window *const window = SDL_CreateWindow("Four Swords Screen", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height, SDL_WINDOW_RESIZABLE);
    renderer = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : nullptr;
    if (!renderer) return fprintf(stderr, "No picture: %s\n", SDL_GetError()), 1;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_DisableScreenSaver();
    gbaPicture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, CompanionPlayer::WIDTH, CompanionPlayer::HEIGHT);
    tvPicture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, TvOnDevice::WIDTH, TvOnDevice::HEIGHT);
    SDL_SetTextureScaleMode(tvPicture, SDL_ScaleModeLinear);
    makeLetters();
    startControls();
    applyChoices();
    join();

    SDL_AudioSpec wanted = {}, got = {};
    wanted.freq = 48000, wanted.format = AUDIO_S16SYS, wanted.channels = 2, wanted.samples = 512;
    wanted.callback = [](void *, Uint8 *to, int size) { mixer.fill((int16_t *)to, size / 4); };
    const SDL_AudioDeviceID sound = SDL_OpenAudioDevice(nullptr, 0, &wanted, &got, 0);
    mixer.begin(sound ? got.freq : wanted.freq);
    SDL_PauseAudioDevice(sound, 0);

    const char *const pictures = getenv("SCREEN_PICTURE"); // A file for what's shown, once a second
    for (uint32_t frame = 0; running; frame++) {
        fitWindow(window);
        SDL_GetRendererOutputSize(renderer, &width, &height);
        readEvents(window);
        useButtons();
        const CompanionPlayer::Status status = player.status();
        for (int i = 0; i < 4; i++) shakeControl(i, choices.shakes && status == CompanionPlayer::PLAYING && player.shakes());
        takePictures();
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        status == CompanionPlayer::PLAYING ? drawPictures() : drawStatus(status);
        if (menu) drawMenu();
        if (pictures && frame % 60 == 59) saveScreen(pictures);
        SDL_RenderPresent(renderer);
    }
    saveChoices();
    for (int i = 0; i < 4; i++) shakeControl(i, false);
    SDL_CloseAudioDevice(sound);
    player.stop();
    SDL_Quit();
    endSystem();
    return 0;
}
