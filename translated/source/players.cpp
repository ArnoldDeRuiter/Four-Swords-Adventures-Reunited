// Who plays with what. Controllers are players 1 to 4 by their own numbers, each with a GBA beside the game on the TV. A phone or another
// device shows a player's GBA itself: the first one is player 1's, unless the options say no, and each next one that of a player
// without a controller. If there's none left, it becomes the second screen of someone who has a controller
#include <SDL.h>
#include <algorithm>
#include <arpa/inet.h>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>
#include "../gcn-recomp/runtime/frontend.h"
#include "../gcn-recomp/runtime/runtime.h"
#include "../gcn-recomp/runtime/gx/gx.h"
#include "../gcn-recomp/runtime/input_map.h"
#include "../gcn-recomp/runtime/input_script.h"
#include "card.h"
#include "choices.h"
#include "device-tv.h"
#include "controls.h"
#include "game-hooks.h"
#include "gbas.h"
#include "menu.h"
#include "screensaver.h"
#include "tv.h"

static const int DEVICES = lan::PLACES, SOURCES = 4 + DEVICES; // Controllers first, then devices

static struct Source {
    bool there = false;
    int player = -1;
    uint32_t keys = 0, formation = 0, goneSince = 0; // A device that's gone keeps its player for a while
} sources[SOURCES];
static int lastUsed[4] = { -1, -1, -1, -1 }; // The source that each player last pressed something on, which shakes
static uint32_t now = 0; // Milliseconds

static uint32_t formationOf(int x, int y) { // From -100 to 100. Nothing in between two directions, as in the game
    const int across = abs(x), along = abs(y);
    if (std::max(across, along) < 50 || std::min(across, along) * 1000 > std::max(across, along) * 414) return 0;
    return across > along ? x > 0 ? FORMATION_RIGHT : FORMATION_LEFT : y > 0 ? FORMATION_UP : FORMATION_DOWN;
}

// --- Reading everything ---

static PadState pads[4]; // For someone without a GBA, which happens without its BIOS
static uint32_t keyboard = 0, keyboardFormation = 0;

#ifdef __WEBOS__
// The LG remote's own buttons, as in SDL_webOS.h. OK is Enter, or a click while its pointer shows. Newer remotes have no colored buttons
static const SDL_Scancode REMOTE_CHANNEL_UP = SDL_Scancode(480), REMOTE_CHANNEL_DOWN = SDL_Scancode(481), REMOTE_RED = SDL_Scancode(486), REMOTE_GREEN = SDL_Scancode(487),
                          REMOTE_YELLOW = SDL_Scancode(488), REMOTE_BLUE = SDL_Scancode(489);
static const uint32_t ENTER_IS = KEY_A;
static const char *const START_HELP = "CH down: B. CH up: Start, twice for options";

// Start, or the options for a second press soon after it
static uint32_t channelUp(bool down) {
    static bool was = false, second = false;
    static uint32_t pressed = 0;
    if (down && !was) {
        second = !second && pressed && now - pressed < 400;
        pressed = now;
    }
    was = down;
    return down ? second ? KEY_MENU : KEY_START : 0;
}
#else
static const char *const START_HELP = MENU_HELP;
static const uint32_t ENTER_IS = KEY_START;
#endif
static void readKeyboard() {
    static const struct {
        SDL_Scancode code;
        uint32_t key;
    } map[] = { { SDL_SCANCODE_X, KEY_A }, { SDL_SCANCODE_Z, KEY_B }, { SDL_SCANCODE_RETURN, ENTER_IS }, { SDL_SCANCODE_D, KEY_SELECT },
        { SDL_SCANCODE_C, KEY_SELECT }, { SDL_SCANCODE_BACKSPACE, KEY_SELECT }, { SDL_SCANCODE_Q, KEY_L }, { SDL_SCANCODE_W, KEY_R }, { SDL_SCANCODE_LEFT, KEY_LEFT },
        { SDL_SCANCODE_RIGHT, KEY_RIGHT }, { SDL_SCANCODE_UP, KEY_UP }, { SDL_SCANCODE_DOWN, KEY_DOWN }, { SDL_SCANCODE_F1, KEY_MENU },
#ifdef __WEBOS__
        { SDL_SCANCODE_SPACE, KEY_START }, { REMOTE_CHANNEL_DOWN, KEY_B }, { REMOTE_RED, KEY_START }, { REMOTE_GREEN, KEY_SELECT }, { REMOTE_YELLOW, KEY_R }, { REMOTE_BLUE, KEY_MENU },
#endif
    },
      formations[] = { { SDL_SCANCODE_I, FORMATION_UP }, { SDL_SCANCODE_K, FORMATION_DOWN }, { SDL_SCANCODE_J, FORMATION_LEFT },
          { SDL_SCANCODE_L, FORMATION_RIGHT } };
    const uint8_t *const down = SDL_GetKeyboardState(nullptr);
    keyboard = keyboardFormation = 0;
    for (auto &m : map) keyboard |= down[m.code] ? m.key : 0;
    for (auto &m : formations) keyboardFormation |= down[m.code] ? m.key : 0;
#ifdef __WEBOS__
    keyboard |= channelUp(down[REMOTE_CHANNEL_UP]);
    if (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK) keyboard |= KEY_A;
#endif
}

static void readSources() {
    static Controller controllers[4];
    readControls(controllers);
    readKeyboard();
    for (int i = 0; i < 4; i++) {
        const Controller &c = controllers[i];
        PadState &p = pads[i] = {};
        p.connected = c.there;
        p.buttons = c.buttons;
        const auto stick = [](int v) { return uint8_t(128 + std::clamp(v, -100, 100)); };
        p.stick_x = stick(c.x), p.stick_y = stick(c.y), p.cstick_x = stick(c.cx), p.cstick_y = stick(c.cy);
        p.trig_l = c.buttons & PAD_L ? 255 : 0, p.trig_r = c.buttons & PAD_R ? 255 : 0;
        if (!i) {
            PadState more; // Wheels and the like in controls.txt, and GCN_INPUT's script
            more.connected = true;
            input_map_apply(more);
            input_script_apply(more);
            keyboard |= padKeys(more);
        }
        sources[i].there = c.there;
        sources[i].keys = padKeys(p);
        sources[i].formation = formationOf(c.cx, c.cy);
        static bool warned[4];
        if (c.weak && !warned[i] && sources[i].player >= 0) showMessage("Low battery", "This controller may turn off soon", 8, sources[i].player);
        warned[i] = c.weak;
    }
    for (int i = 0; i < DEVICES; i++) {
        Source &s = sources[4 + i];
        const uint32_t held = devices.buttons(i), stick = held >> 24 & 15; // Right, left, up, down, as on a 3DS
        s.there = devices.there(i);
        s.keys = held & 0x3FF;
        s.formation = stick == 1 ? FORMATION_RIGHT : stick == 2 ? FORMATION_LEFT : stick == 4 ? FORMATION_UP : stick == 8 ? FORMATION_DOWN : 0;
    }
}

// --- Seats ---

static int find(int player, int from, int to, int not_ = -1) { // Which of these is this player's
    for (int i = from; i < to; i++)
        if (i != not_ && sources[i].player == player) return i;
    return -1;
}
static void seatControllers() {
    for (int i = 0; i < 4; i++) {
        Source &s = sources[i];
        const int player = choices.playerOne == USES_DEVICE ? i + 1 : i; // Then player 1 has none
        if (!s.there) {
            s.player = -1;
            continue;
        }
        if (s.player == player || player > 3) continue;
        s.player = player;
        // Whoever played on a device there goes on as someone else, if there's room
        const int device = find(player, 4, SOURCES);
        if (device >= 0 && (player || choices.playerOne == USES_CONTROLLER)) sources[device].player = -1;
        showMessage("Controller connected", MENU_HELP, 6, player);
    }
}
static void seatDevices() {
    for (int i = 4; i < SOURCES; i++) {
        Source &s = sources[i];
        if (s.there) s.goneSince = 0;
        else if (s.player >= 0) {
            if (!s.goneSince) s.goneSince = now | 1;
            if (now - s.goneSince > 30000) s.player = -1, s.goneSince = 0;
        }
        if (s.there && s.player < 0) {
            if (choices.playerOne != USES_CONTROLLER && find(0, 4, SOURCES) < 0) s.player = 0;
            for (int p = 1; p < 4 && s.player < 0; p++)
                if (find(p, 0, SOURCES) < 0) s.player = p;
            for (int p = 0; p < 4 && s.player < 0; p++)
                if (find(p, 4, SOURCES) < 0) s.player = p;
            showMessage("Phone connected", "It shows this player's Game Boy Advance", 6, s.player);
        }
        devices.seat(i - 4, s.player);
        devices.use(i - 4, s.player >= 0 && gbaInUse(s.player));
    }
}
static void updateSeats() {
    static int was = choices.playerOne;
    if (was != choices.playerOne)
        for (Source &s : sources) s.player = -1;
    was = choices.playerOne;
    seatControllers();
    seatDevices();
}

static void sayWhoIsGone(uint32_t players) {
    // After a second, in case it's back
    static uint32_t since[4];
    static bool had[4], phone[4];
    for (int i = 0; i < 4; i++) {
        if (players >> i & 1) {
            had[i] = true, since[i] = now, playersThere |= 1u << i;
            phone[i] = playersOnDevices >> i & 1;
        }
        else if (had[i] && now - since[i] > 1000) {
            had[i] = false;
            playersThere &= ~(1u << i);
            showMessage(phone[i] ? "Phone disconnected" : "Controller disconnected",
                phone[i] ? "It joins again if its app is open" : "Press a button on it to reconnect", 8, i);
        }
    }
    playersThere |= 1; // There's always the keyboard, or the console itself
}

// --- For tests: FOUR_SWORDS_PRESS="2@900:A+UP:10,..." is player 2 at frame 900 for 10 of them. There, player 2 has a controller ---

struct Press {
    int player;
    uint32_t at, length, keys, formation;
};
static std::vector<Press> readPresses() {
    static const struct {
        const char *name;
        uint32_t key, formation;
    } names[] = { { "A", KEY_A, 0 }, { "B", KEY_B, 0 }, { "SELECT", KEY_SELECT, 0 }, { "START", KEY_START, 0 }, { "RIGHT", KEY_RIGHT, 0 }, { "LEFT", KEY_LEFT, 0 },
        { "UP", KEY_UP, 0 }, { "DOWN", KEY_DOWN, 0 }, { "R", KEY_R, 0 }, { "L", KEY_L, 0 }, { "MENU", KEY_MENU, 0 }, { "FUP", 0, FORMATION_UP },
        { "FDOWN", 0, FORMATION_DOWN }, { "FLEFT", 0, FORMATION_LEFT }, { "FRIGHT", 0, FORMATION_RIGHT } };
    std::vector<Press> presses;
    const char *at = getenv("FOUR_SWORDS_PRESS");
    while (at && *at) {
        Press p = {};
        char keys[80] = "";
        int used = 0;
        if (sscanf(at, "%d@%u:%79[^:]:%u%n", &p.player, &p.at, keys, &p.length, &used) < 4) break;
        for (char *k = strtok(keys, "+"); k; k = strtok(nullptr, "+"))
            for (auto &n : names)
                if (!strcmp(k, n.name)) p.keys |= n.key, p.formation |= n.formation;
        p.player--;
        presses.push_back(p);
        at += used;
        if (*at == ',') at++;
    }
    return presses;
}
static uint32_t scriptFrame() { // The game's, but it goes on in the menu
    static uint32_t inMenu = 0, last = now;
    if (menuHoldsGame()) inMenu += now - last;
    last = now;
    return gameFrames + inMenu * 60 / 1000;
}
static const std::vector<Press> &presses() {
    static const std::vector<Press> all = readPresses();
    return all;
}

// --- Rumble ---

static void updateRumble(bool quiet) {
    static uint32_t hitsSeen[4], shakesSeen = 0, feltUntil[4], shakeUntil = 0, lastHit = 0;
    static bool forHit = false; // The game's own rumble is for a hit, which is felt by that player only
    for (int i = 0; i < 4; i++) {
        const uint32_t n = hitCount[i];
        if (n != hitsSeen[i]) hitsSeen[i] = n, lastHit = now, feltUntil[i] = now + hitLength[i];
    }
    if (gameShakeCount != shakesSeen) shakesSeen = gameShakeCount, shakeUntil = now + 50; // Some are too short for a motor
    const bool on = gameShakes || int32_t(shakeUntil - now) > 0;
    if (!on) forHit = false;
    else if (lastHit && now - lastHit < 70) forHit = true;
    bool shakes[SOURCES] = {};
    for (int i = 0; i < 4; i++) {
        const bool feels = choices.rumble != FOR_PLAYER_ONE || i == 0, felt = int32_t(feltUntil[i] - now) > 0;
        if (!quiet && lastUsed[i] >= 0 && feels && ((on && !forHit && choices.rumble != WHEN_HIT) || felt)) shakes[lastUsed[i]] = true;
    }
    static const bool log = getenv("FOUR_SWORDS_LOG");
    static bool were[SOURCES];
    for (int i = 0; i < SOURCES; i++) {
        if (i < 4) shakeControl(i, shakes[i]);
        else devices.shake(i - 4, shakes[i]);
        if (log && shakes[i] != were[i]) fprintf(stderr, "[players] frame %u: source %d %s\n", gameFrames.load(), i, shakes[i] ? "shakes" : "is still");
        were[i] = shakes[i];
    }
}

// --- Once around ---

static uint32_t late(int player, uint32_t held, bool forget) {
    // The game hears Start and Select a tenth of a second later. Pressing both, for the menu, would open its own as well, as nobody presses
    // them at exactly the same time
    static std::deque<std::pair<uint32_t, uint32_t>> past[4]; // When, and what was held from then on
    static uint32_t heard[4];
    const uint32_t both = KEY_START | KEY_SELECT;
    auto &p = past[player];
    if (forget) p.clear(), heard[player] = 0;
    if (p.empty() || p.back().second != (held & both)) p.push_back({ now, held & both });
    while (p.size() && now - p.front().first >= 100 && (p.size() > 1 || heard[player] != p.front().second)) {
        heard[player] = p.front().second;
        if (p.size() == 1) break;
        p.pop_front();
    }
    return (held & ~both) | heard[player];
}

static void updatePlayers() {
    now = SDL_GetTicks();
    readSources();
    const auto withMenu = [](uint32_t k) { return (k & (KEY_START | KEY_SELECT)) == (KEY_START | KEY_SELECT) ? k | KEY_MENU : k; };
    uint32_t scripted[4] = {}, scriptedFormation[4] = {}, all = withMenu(keyboard), players = 0, held[4] = {}, formation[4] = {};
    const uint32_t frame = scriptFrame();
    for (const Press &p : presses()) {
        if (p.player < 0 || p.player > 3) continue;
        if (frame + 60 >= p.at) players |= 1u << p.player;
        if (frame - p.at >= p.length) continue;
        scripted[p.player] |= p.keys, scriptedFormation[p.player] |= p.formation, all |= p.keys;
    }
    if (!presses().empty()) someonePlays(); // A screen saver would slow a test down
    for (Source &s : sources) {
        all |= s.keys = withMenu(s.keys);
        if (s.keys || s.formation) someonePlays();
    }
    const bool inMenu = updateMenu(all);
    if (!inMenu) updateSeats();
    held[0] = keyboard, formation[0] = keyboardFormation;
    playersOnDevices = 0;
    const auto add = [&](int i, int player) {
        const Source &s = sources[i];
        held[player] |= s.keys, formation[player] |= s.formation;
        if (s.there) players |= 1u << player;
        if (s.keys || (s.there && lastUsed[player] < 0)) lastUsed[player] = i;
        if (!s.there && lastUsed[player] == i) lastUsed[player] = -1;
    };
    for (int i = 0; i < SOURCES; i++)
        if (sources[i].player >= 0) {
            add(i, sources[i].player);
            if (i >= 4 && sources[i].there) playersOnDevices |= 1u << sources[i].player;
        }
    // Someone has to be player 1 until their device is there
    if (choices.playerOne == USES_DEVICE && !(playersOnDevices & 1) && sources[0].there) held[0] |= sources[0].keys;
    sayWhoIsGone(players);
    gbasWanted |= players | 1; // A GBA stays plugged in if its controller sleeps, as the game would stop
    for (int i = 0; i < 4; i++) {
        static uint32_t ignored[4]; // Buttons still held from the menu, until they're let go
        ignored[i] = (inMenu ? ~0u : ignored[i]) & held[i];
        const uint32_t own = late(i, held[i] & ~ignored[i] & (KEY_MENU - 1), inMenu);
        gbaKeysHeld[i] = inMenu ? 0 : own | (scripted[i] & (KEY_MENU - 1));
        formationsWanted[i] = inMenu ? 0 : formation[i] | scriptedFormation[i];
        PadState pad; // Only for someone who has no GBA
        if (!gbaPlugged(i) && !inMenu) {
            pad = pads[i];
            if (!i) pad.connected = true, input_script_apply(pad);
            const uint32_t keys = (i ? 0 : keyboard) | scripted[i];
            static const uint16_t map[10] = { PAD_A, PAD_B, PAD_X, PAD_START, PAD_RIGHT, PAD_LEFT, PAD_UP, PAD_DOWN, PAD_R, PAD_L };
            for (int k = 0; k < 10; k++) pad.buttons |= keys >> k & 1 ? map[k] : 0;
            if (keys & (KEY_LEFT | KEY_RIGHT)) pad.stick_x = keys & KEY_RIGHT ? 228 : 28;
            if (keys & (KEY_UP | KEY_DOWN)) pad.stick_y = keys & KEY_UP ? 228 : 28;
        }
        else pad.connected = !gbaPlugged(i) && pads[i].connected;
        pad_set_state(i, pad);
    }
    updateRumble(inMenu);
}

static bool event(const SDL_Event &e) {
#ifndef __SWITCH__
    if (e.type == SDL_KEYDOWN && !e.key.repeat && (e.key.keysym.scancode == SDL_SCANCODE_F11 || (e.key.keysym.scancode == SDL_SCANCODE_RETURN && e.key.keysym.mod & KMOD_ALT))) {
        SDL_Window *const window = SDL_GetWindowFromID(e.key.windowID);
        const bool full = SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP;
        SDL_SetWindowFullscreen(window, full ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
        return true;
    }
#endif
    return controlsEvent(e);
}
// This machine's own address, for the app on a phone. Connecting like this sends nothing, it only chooses the network
static std::string ownAddress() {
    sockaddr_in to = {}, own = {};
    socklen_t size = sizeof(own);
    char text[INET_ADDRSTRLEN] = "";
    to.sin_family = AF_INET, to.sin_port = htons(9);
    inet_pton(AF_INET, "192.0.2.1", &to.sin_addr);
    const int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return "";
    const bool known = !connect(s, (const sockaddr *)&to, sizeof(to)) && !getsockname(s, (sockaddr *)&own, &size) && own.sin_addr.s_addr;
    close(s);
    return known && inet_ntop(AF_INET, &own.sin_addr, text, sizeof(text)) ? text : "";
}

static const bool installed = [] {
    g_frontend.start = [] {
        readChoices();
        applyChoices();
        startControls();
        startScreensaver();
        host_profile_start(); // Only with GCN_PROFILE=file
        gx::set_cull_quads(!getenv("FOUR_SWORDS_ALL_TILES")); // The game sends each map whole, and the clouds over it
        gx::set_draw_done_sleeps(true); // Or loading all but stops while the graphics chip is behind
        const std::string address = ownAddress(), help = START_HELP + (address.empty() ? "" : ". Phone app: " + address);
        showMessage("Four Swords Adventures: Reunited", gbasPossible() ? help.c_str() : "gba_bios.bin is missing, so there are no GBAs", 12);
    };
    g_frontend.stop = finishCard;
    g_frontend.event = event;
    g_frontend.pads = updatePlayers;
    g_frontend.place = placeGame;
    g_frontend.overlay = drawTv;
    g_frontend.presented = [](unsigned texture, const float *rect) {
        menuPictureShown();
        showOnDevices(texture, rect);
    };
    g_frontend.again = menuHoldsGame;
    g_frontend.mix = [](int16_t *out, int frames) {
        if (menuHoldsGame()) memset(out, 0, frames * 4);
        else mixGbas(out, frames);
        devices.tv.sound(out, frames);
    };
    return true;
}();
