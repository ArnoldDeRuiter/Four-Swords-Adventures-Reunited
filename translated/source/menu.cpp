#include "menu.h"
#include <algorithm>
#include "../gcn-recomp/runtime/frontend.h"
#include "choices.h"
#include "clouds.h"
#include "gbas.h"
#include "tv.h"

enum MenuState { CLOSED, WAITING, OPEN };
static std::atomic<MenuState> state{ CLOSED }; // WAITING: until the game has drawn a picture to show behind it
static int picturesWanted = 0, chosen = 0;
static uint32_t held = 0;

static const struct {
    const char *name;
    int Choices::*value;
    const char *words[3];
} options[] = {
    { "Picture", &Choices::sharp, { "Original", "Sharp" } },
    { "Detail", &Choices::fine, { "Fast", "Fine" } },
    { "Player 1 Uses", &Choices::playerOne, { "Both", "Controller", "Phone" } },
    { "TV on Phones", &Choices::phoneTv, { "Fast", "Sharp" } },
    { "Rumble", &Choices::rumble, { "Player 1 Only", "Everyone", "When Hit" } },
    { "GBA Volume", &Choices::gbaVolume, {} }, // A bar instead of words
    { "Show FPS", &Choices::showSpeed, { "Off", "On" } },
};
static const int COUNT = sizeof(options) / sizeof(*options);
static_assert(COUNT <= MENU_LINES);

void applyChoices() {
    gx::render_set_sharp(choices.sharp);
    static int fine = true; // Leaves --scale alone until it's changed here
    if (choices.fine != fine) gx::render_set_internal_scale(choices.fine ? 2 : 1), fine = choices.fine;
    gbaVolume = choices.gbaVolume;
    devices.tv.sharpness = choices.phoneTv ? 2 : 1;
    showSpeed = choices.showSpeed;
#ifdef FOUR_SWORDS_FAST_CLOUDS
    skipUnseenClouds = choices.fastClouds;
#endif
}

static void show() {
    MenuLine lines[COUNT];
    for (int i = 0; i < COUNT; i++) {
        const auto &o = options[i];
        const int value = choices.*o.value;
        lines[i] = { o.name, o.words[0] ? o.words[value] : nullptr, value, MOST_VOLUME };
    }
    showMenu(lines, COUNT, chosen);
}
static void waitForPicture(int count) {
    state = WAITING;
    picturesWanted = count;
    clock_hold(false);
}
static void close() {
    hideMenu();
    clock_hold(false);
    gx::render_keep_picture(false);
    saveChoices();
    state = CLOSED;
}

static void change(int by, bool around) {
    int &value = choices.*options[chosen].value;
    if (!options[chosen].words[0]) value = around && value == MOST_VOLUME ? 0 : std::clamp(value + by, 0, MOST_VOLUME);
    else {
        const int count = options[chosen].words[2] ? 3 : 2;
        value = (value + by + count) % count;
    }
    applyChoices();
    show();
    if (&value == &choices.sharp || &value == &choices.fine) waitForPicture(3); // The game goes on for a moment to draw it the other way
}

bool updateMenu(uint32_t keys) {
    const uint32_t pressed = keys & ~held;
    held = keys;
    if (state == CLOSED) {
        if (!(pressed & KEY_MENU)) return false;
        gx::render_keep_picture(true);
        show();
        waitForPicture(1);
        return true;
    }
    if (pressed & (KEY_B | KEY_MENU)) return close(), false;
    const int move = (pressed & KEY_DOWN ? 1 : 0) - (pressed & KEY_UP ? 1 : 0);
    if (move) chosen = (chosen + move + COUNT) % COUNT, show();
    else if (pressed & (KEY_A | KEY_LEFT | KEY_RIGHT)) change(pressed & KEY_LEFT ? -1 : 1, pressed & KEY_A);
    return true;
}
bool menuHoldsGame() { return state == OPEN; }
void menuPictureShown() {
    if (state != WAITING || --picturesWanted > 0) return;
    state = OPEN;
    clock_hold(true);
}
