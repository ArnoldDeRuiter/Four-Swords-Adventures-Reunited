// The app for a Nintendo 3DS: joins the game on the Wii U by local wireless, sends its buttons, and shows its player's GBA, with the TV's
// picture above it or by itself.
#include <3ds.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include "link.h"
#include "music.h"
#include "screen.h"
#include "paper.h"
#include "show-tv.h"
#include "sound.h"
// The TV's sound, if it's wanted
static MusicReceiver music;
static bool canPlayMusic = false, wantsMusic = false, musicPlays = false;

static u32 swap(u32 v) { return __builtin_bswap32(v); }
static udsBindContext from;
static u32 sendErrors = 0;
static ScreenReceiver screen;
static bool drawn = false, numbers = false;
static std::atomic<int> player{ -1 }; // As the Wii U says: 0 is without a place

static u16 tiles[TILES][DOTS]; // What's shown
static bool withTv = true; // The TV's picture above and the GBA below, or else the GBA above
static bool filling = true; // The GBA below fills the screen's width, or else it has its real size

static u16 colorOf(u16 c) { // The GBA's red is lowest, this one's highest
    return (c & 31) << 11 | (c >> 5 & 31) << 6 | (c >> 9 & 1) << 5 | (c >> 10 & 31);
}
static void drawTile(int tile, const u16 *dots) {
    // On the upper screen, whose rows go upwards from the lower left corner
    const int size = 12, left = (400 - ACROSS * size) / 2 + tile % ACROSS * size,
              up = 239 - (240 - DOWN * size) / 2 - tile / ACROSS * size;
    u16 more[144];
    enlarge(dots, more);
    u16 *const top = topScreen();
    for (int x = 0; x < size; x++) {
        u16 *to = top + (left + x) * 240 + up;
        for (int y = 0; y < size; y++) to[-y] = colorOf(more[y * size + x]);
    }
}

// Below, three dots become four, which is as large as it fits. So it's drawn in blocks of three by three tiles
static const int BLOCKS_ACROSS = 10, BLOCKS_DOWN = 7;
static std::atomic<u8> changed[BLOCKS_ACROSS * BLOCKS_DOWN]; // Blocks to draw again

static u16 mix(u16 a, u16 b) { // One part of the first and two of the second. Colors with 5 bits each
    const u32 x = (a | a << 16) & 0x03E07C1F, y = (b | b << 16) & 0x03E07C1F, all = ((x * 11 + y * 21) >> 5) & 0x03E07C1F;
    return all | all >> 16;
}
static u16 *bottomScreen() { return (u16 *)gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, nullptr, nullptr); }
static void drawBlock(int block) {
    const int bx = block % BLOCKS_ACROSS, by = block / BLOCKS_ACROSS, lines = by == BLOCKS_DOWN - 1 ? 16 : 24;
    auto dots = [&](int x, int y) { return tiles[(by * 3 + y / 8) * ACROSS + bx * 3 + x / 8] + y % 8 * 8 + x % 8; };
    u16 *const screen = bottomScreen();
    if (!filling) {
        for (int x = 0; x < 24; x++) {
            u16 *const to = screen + (40 + bx * 24 + x) * 240 + 239 - 27 - by * 24;
            for (int y = 0; y < lines; y++) to[-y] = colorOf(*dots(x, y));
        }
        return;
    }
    static u16 wide[24][32];
    for (int y = 0; y < lines; y++)
        for (int x = 0, to = 0; x < 24; x += 3, to += 4) {
            const u16 a = *dots(x, y), b = *dots(x + 1, y), c = *dots(x + 2, y);
            wide[y][to] = a;
            wide[y][to + 1] = mix(a, b);
            wide[y][to + 2] = mix(c, b);
            wide[y][to + 3] = c;
        }
    for (int x = 0; x < 32; x++) {
        u16 *to = screen + (bx * 32 + x) * 240 + 239 - by * 32;
        int y = 0;
        for (; y + 3 <= lines; y += 3) {
            const u16 a = wide[y][x], b = wide[y + 1][x], c = wide[y + 2][x];
            *to-- = colorOf(a);
            *to-- = colorOf(mix(a, b));
            *to-- = colorOf(mix(c, b));
            *to-- = colorOf(c);
        }
        for (; y < lines; y++) *to-- = colorOf(wide[y][x]);
    }
}
static bool drawBelow() {
    // Only a few at a time, as the wireless can't wait for all of them
    static int next = 0;
    int count = 0, first = BLOCKS_ACROSS, last = 0;
    for (int i = 0; i < BLOCKS_ACROSS * BLOCKS_DOWN && count < 4; i++) {
        next = (next + 1) % (BLOCKS_ACROSS * BLOCKS_DOWN);
        if (!changed[next]) continue;
        changed[next] = 0;
        drawBlock(next);
        first = std::min(first, next % BLOCKS_ACROSS);
        last = std::max(last, next % BLOCKS_ACROSS);
        count++;
    }
    const int width = filling ? 32 : 24;
    if (count) flush(bottomScreen() + ((filling ? 0 : 40) + first * width) * 240, (last + 1 - first) * width * 240 * 2);
    return count;
}

// --- The sound: a ring that one of the console's channels plays round and round. That channel's clock and the processor's are the
// same one, so the time since it began says exactly where it is ---

static SoundReceiver sound;
static bool hears = false, sounding = false;
static int channel = 8;
static u64 soundFrom = 0;
static const u32 RATE = 32888; // What a GBA makes at the TV's speed

static u32 played() { return (svcGetSystemTick() - soundFrom) / (CSND_TIMER(RATE) * u64(4)); }
static void startSound() {
    if (R_FAILED(csndInit())) return;
    while (channel < 32 && !(csndChannels >> channel & 1)) channel++;
    sound.ring = (s16 *)linearAlloc(SoundReceiver::RING * 2);
    hears = channel < 32 && sound.ring;
}
static void stopSound() {
    if (!sounding) return;
    sounding = false;
    CSND_SetPlayState(channel, 0);
    csndExecCmds(true);
}
static void readSound(const u8 *data, size_t size) {
    if (!hears) return;
    if (!sounding) {
        sound.restart();
        flush(sound.ring, SoundReceiver::RING * 2);
        sounding = R_SUCCEEDED(csndPlaySound(channel, SOUND_FORMAT_16BIT | SOUND_REPEAT, RATE, 1, 0, sound.ring, sound.ring,
            SoundReceiver::RING * 2));
        soundFrom = svcGetSystemTick();
        if (!sounding) return;
    }
    sound.read(data, size, played());
}
// The TV's sound, in two more channels
static int sides[2];
static u64 musicFrom = 0;

static u32 musicPlayed() { return (svcGetSystemTick() - musicFrom) / (CSND_TIMER(MUSIC_RATE) * u64(4)); }
static void prepareMusic() {
    if (!hears) return;
    int found = 0;
    for (int c = channel + 1; c < 32 && found < 2; c++)
        if (csndChannels >> c & 1) sides[found++] = c;
    for (s16 *&r : music.rings) r = (s16 *)linearAlloc(MusicReceiver::RING * 2);
    canPlayMusic = found == 2 && music.rings[0] && music.rings[1];
}
static void stopMusic() {
    if (!musicPlays) return;
    musicPlays = false;
    for (int c : sides) CSND_SetPlayState(c, 0);
    csndExecCmds(true);
}
static bool startMusic() {
    music.restart();
    for (int i = 0; i < 2; i++) {
        flush(music.rings[i], MusicReceiver::RING * 2);
        const u32 where = osConvertVirtToPhys(music.rings[i]), loud = CSND_VOL(1, i ? 1 : -1);
        CSND_SetChnRegs(SOUND_FORMAT_16BIT | SOUND_REPEAT | SOUND_ENABLE | SOUND_CHANNEL(sides[i]) | CSND_TIMER(MUSIC_RATE) << 16, where, where,
            MusicReceiver::RING * 2, loud, loud);
    }
    musicPlays = R_SUCCEEDED(csndExecCmds(true)); // Both at once, or they'd be a little apart
    musicFrom = svcGetSystemTick();
    return musicPlays;
}
static void readMusic(const u8 *data, size_t size) {
    if (!canPlayMusic || !wantsMusic || (!musicPlays && !startMusic())) return;
    music.read(data, size, musicPlayed());
    for (s16 *r : music.rings) flush(r, MusicReceiver::RING * 2);
}

static void updateSound() {
    static u32 last = 0;
    if (musicPlays && (!wantsMusic || music.over(musicPlayed()))) stopMusic();
    if (!sounding) return;
    const u32 now = played();
    if (now - last < RATE / 125) return; // The system has to be asked each time
    last = now;
    sound.clean(now);
    flush(sound.ring, SoundReceiver::RING * 2);
    if (sound.over(now)) stopSound();
}

static const char *told[2] = { "", "" }; // What the page says, also while another is shown
static bool pageGone = true; // Something else was drawn over it
static bool gbaBelow = false; // Instead of the text
static void showBottom() { flush(bottomScreen(), 320 * 240 * 2); }
static void showTitle() {
    clearTop();
    Paper::title(topScreen());
    swapTop();
}
static void tell(const char *first, const char *second = "", bool playing = false, const char *third = "") {
    // Playing: it's connected, so the buttons that change the screens work
    if (gbaBelow || numbers) return;
    u16 *const s = bottomScreen();
    if (pageGone || told[0] != first || told[1] != second) Paper::begin(s, "Companion");
    pageGone = false;
    told[0] = first;
    told[1] = second;
    bool drew = Paper::line(s, 0, 58, first, Paper::BROWN, true, Paper::LARGE);
    drew |= Paper::line(s, 1, 82, second, Paper::BROWN, true);
    drew |= Paper::line(s, 2, 104, third, Paper::FADED, true);
    drew |= Paper::line(s, 3, 134, playing ? "X: TV Picture On/Off" : "", Paper::BROWN, true);
    drew |= Paper::line(s, 4, 151, playing ? "Y: How It Runs" : "", Paper::BROWN, true);
    drew |= Paper::line(s, 5, 168, playing ? "Start+Select: Options" : "", Paper::BROWN, true);
    if (drew) showBottom();
}
static void showGems() { // While it looks for the Wii U, the four Links' colors light up in turn
    static int turn = 0;
    turn++;
    for (int i = 0; i < 4; i++) Paper::Board{ bottomScreen(), 320 }.gem(160 - 45 + i * 30, 146, 17, Paper::PLAYERS[i], turn % 4 == i);
    showBottom();
}
static bool fast = false; // 60 of the TV's pictures a second. A New 3DS begins with that

// --- What someone chose, for the next time. It's only written if it changed, when the app closes ---

static const char *const CHOICES = "sdmc:/3ds/four-swords-companion.txt";
static struct Choice {
    const char *name;
    bool *value;
    int kept; // As the file has it, or -1
} choices[] = { { "tvpicture", &withTv, -1 }, { "fullwidth", &filling, -1 }, { "tvsound", &wantsMusic, -1 }, { "fps60", &fast, -1 } };
static void readChoices() {
    if (FILE *f = fopen(CHOICES, "r")) {
        char name[20];
        int value;
        while (fscanf(f, "%19s %d", name, &value) == 2)
            for (Choice &c : choices)
                if (!strcmp(name, c.name)) *c.value = value != 0;
        fclose(f);
    }
    for (Choice &c : choices) c.kept = *c.value;
}
static void saveChoices() {
    bool same = true;
    for (Choice &c : choices) same &= c.kept < 0 || c.kept == *c.value;
    if (same) return;
    mkdir("sdmc:/3ds", 0777); // From the HOME Menu it may not be there
    FILE *f = fopen(CHOICES, "w");
    if (!f) return;
    for (Choice &c : choices) fprintf(f, "%s %d\n", c.name, *c.value);
    fclose(f);
}

static u32 slowestTurn = 0; // Of the main loop, in milliseconds
static const int MUSIC_TOP = 99, LIMIT_TOP = 123; // The lines that change something when they're touched
static void showNumbers(bool anew = false) {
    // First what anyone can use, and at the end what helps with a report of a problem
    static const char *const MODELS[] = { "Nintendo 3DS", "Nintendo 3DS XL", "New Nintendo 3DS", "Nintendo 2DS", "New Nintendo 3DS XL", "New Nintendo 2DS XL" };
    u16 *const s = bottomScreen();
    if (anew) Paper::begin(s, "How It Runs", canPlayMusic ? MUSIC_TOP - 4 : -1, withTv ? LIMIT_TOP - 4 : -1);
    char text[64];
    if (withTv) snprintf(text, sizeof(text), "Picture Framerate:\t%lu FPS", shownLately);
    else strcpy(text, "Picture Framerate:\tOff (X: On)");
    Paper::line(s, 0, 38, text);
    snprintf(text, sizeof(text), "Quality:\t%s", !withTv || !tv.quality ? "-" : tv.quality >= 90 ? "Best" : tv.quality >= 80 ? "High" : tv.quality >= 72 ? "Good" : "Lower for Speed");
    Paper::line(s, 1, 56, text);
    snprintf(text, sizeof(text), "Console Model:\t%s", model < 6 ? MODELS[model] : "3DS");
    Paper::line(s, 2, 74, text);
    if (canPlayMusic) Paper::line(s, 3, MUSIC_TOP, wantsMusic ? "TV Sound:\t\x7F  On  \x80" : "TV Sound:\t\x7F  Off  \x80", 0, false, Paper::SMALL, true);
    else Paper::line(s, 3, MUSIC_TOP, "Sound:\tNot Possible");
    if (withTv) {
        Paper::line(s, 4, LIMIT_TOP, fast ? "FPS Limit:\t\x7F  60  \x80" : "FPS Limit:\t\x7F  30  \x80", 0, false, Paper::SMALL, true);
        Paper::line(s, 5, 141, "Lower FPS is normal when little moves.", Paper::FADED, true);
    }
    snprintf(text, sizeof(text), "For Reports: Q%d  %lu.%lu ms  %lu  %lu ms", tv.quality, pieceTime / 100, pieceTime / 10 % 10, tv.late, slowestTurn);
    Paper::line(s, 6, 154, text, Paper::FADED, true);
    snprintf(text, sizeof(text), "%s%d%%  %lu  %lu/%lu", third ? "3+" : "2+", lent, sendErrors, sound.begun, sound.holes);
    Paper::line(s, 7, 166, text, Paper::FADED, true);
    Paper::line(s, 8, 180, "Y: Back to the Game", Paper::BROWN, true);
    showBottom();
}
static const int SMALL_CLOSE = 58; // How wide the sign to close it is below the GBA's picture
static void arrange(bool again = false) { // Again: after other things were on the upper screen
    // What's on both screens, after a change
    static bool wasTv = false;
    if (again || wasTv != withTv) {
        if (withTv) gfxSetDoubleBuffering(GFX_TOP, true), showTvAgain();
        else {
            while (!topIsFree()) gspWaitForVBlank();
            memset(topScreen(), 0, 400 * 240 * 2);
            for (int t = 0; t < TILES; t++) drawTile(t, tiles[t]);
            swapTop();
            gfxSetDoubleBuffering(GFX_TOP, false); // From now on it's drawn where it's seen, a few tiles at a time
        }
        wasTv = withTv;
    }
    gbaBelow = withTv && !numbers;
    pageGone = true;
    if (numbers) return showNumbers(true);
    if (!gbaBelow) return tell(told[0], told[1], true);
    memset(bottomScreen(), 0, 320 * 240 * 2);
    const Paper::Board board = { bottomScreen(), 320 };
    static const char *const CLOSE = "Close", *const KEYS = "Start+Select: Options    X, Y: Change";
    board.sign(4, 219, SMALL_CLOSE, 20, 1);
    board.outlined(Paper::SMALL, CLOSE, 4 + (SMALL_CLOSE - Paper::widthOf(Paper::SMALL, CLOSE)) / 2, 222, Paper::WHITE);
    board.write(Paper::SMALL, KEYS, 4 + SMALL_CLOSE + (320 - 4 - SMALL_CLOSE - Paper::widthOf(Paper::SMALL, KEYS)) / 2, 222, 0xBEA064);
    showBottom();
    for (auto &c : changed) c = 1;
}
static bool closes() {
    // hidScanInput came before
    touchPosition at;
    hidTouchRead(&at);
    if (!(hidKeysHeld() & KEY_TOUCH)) return false;
    return gbaBelow ? at.py >= 219 && at.px < 4 + SMALL_CLOSE + 4 : at.py >= Paper::CLOSE_TOP && at.px >= 60 && at.px < 260;
}

static bool findWiiU() {
    static u32 found[0x4000 / 4];
    static int failures = 0;
    udsNetworkScanInfo *networks = nullptr;
    size_t count = 0;
    const Result scanned = udsScanBeacons(found, sizeof(found), &networks, &count, GAME_ID, KIND, nullptr, false);
    if (R_FAILED(scanned) || !count) {
        free(networks);
        tell("Looking for the Wii U...", "Start the game there first.");
        showGems();
        return false;
    }
    tell("Joining...");
    const Result r = udsConnectNetwork(&networks[0].network, PASSWORD, sizeof(PASSWORD), &from, UDS_BROADCAST_NETWORKNODEID,
        UDSCONTYPE_Client, CHANNEL, 0x30000);
    free(networks);
    if (R_SUCCEEDED(r)) return failures = 0, true;
    if (++failures > 3) {
        static char error[40];
        snprintf(error, sizeof(error), "Error %08lX", r);
        tell("Joining the Wii U failed.", "It may be full, or too far away.", false, error);
    }
    return false;
}

static void send(const void *data, size_t size) {
    if (R_FAILED(udsSendTo(UDS_HOST_NETWORKNODEID, CHANNEL, UDS_SENDFLAG_Default, data, size))) sendErrors++;
}
static void readScreen(const u8 *data, size_t size) {
    screen.read(data, size, [](int t, const u16 *dots) {
        memcpy(tiles[t], dots, sizeof(tiles[t]));
        if (!withTv) drawTile(t, dots);
        changed[t / ACROSS / 3 * BLOCKS_ACROSS + t % ACROSS / 3] = 1;
    });
    drawn = true;
}
static bool unlike = false; // The Wii U has another version
static u8 lastWhy = 0; // What the system said when the network was gone the last time: its state, and why (4 bits each). For the Wii U's log
static void sendState(u32 buttons) {
    static u16 number = 0;
    const State s = { STATE, lastWhy, __builtin_bswap16(++number), swap(buttons), swap(tv.shown),
        swap(std::min<u32>(tv.late, 0xFF) << 24 | std::min<u32>(slowestTurn, 0xFF) << 16 | std::min<u32>(pieceTime / 100, 0xFF) << 8 | third << 7 | lent) };
    send(&s, sizeof(s));
}
static bool connected() {
    // On 2026-12-26 it joined and left eight times in a row, so one bad answer isn't enough to give up
    static int bad = 0;
    udsConnectionStatus s = {};
    if (R_SUCCEEDED(udsGetConnectionStatus(&s)) && (s.node_bitmask & 1) && s.cur_NetworkNodeID) return bad = 0, true;
    if (++bad < 3) return true;
    bad = 0;
    lastWhy = (s.status & 15) << 4 | (s.unk_x4 & 15);
    return false;
}

static void touch(const touchPosition &at) {
    if (at.py >= Paper::CLOSE_TOP) return;
    if (gbaBelow) {
        filling = !filling;
        arrange();
    }
    else if (numbers) {
        if (canPlayMusic && at.py >= MUSIC_TOP - 4 && at.py < LIMIT_TOP - 4) wantsMusic = !wantsMusic;
        else if (withTv && at.py >= LIMIT_TOP - 4 && at.py < LIMIT_TOP + 18) fast = !fast;
        else return;
        showNumbers();
    }
}
static void lookForTaps() {
    // Y and X are right beside the screen, and a thumb on its way to them can brush its edge: that turned the TV's sound off. So it only
    // counts once it's let go, away from that edge, and without one of those two around the same time
    static touchPosition at;
    static bool tapping = false;
    static u32 lastButton = 0;
    if ((hidKeysDown() | hidKeysHeld()) & (KEY_X | KEY_Y)) lastButton = vblanks, tapping = false;
    if (hidKeysDown() & KEY_TOUCH) {
        hidTouchRead(&at);
        tapping = at.px < 285 && vblanks - lastButton > 20;
    }
    if (!(hidKeysUp() & KEY_TOUCH) || !tapping) return;
    tapping = false;
    touch(at);
}

// --- The network has its own thread, before the main one. Each packet is a question to the system, and while one waits for the
// answer, the other unpacks and draws. On a New 3DS it has the third core, which the main one doesn't use ---

static std::atomic<bool> leaving{ false }, gone{ false }, paused{ false }; // Paused in the HOME menu, or asleep
static std::atomic<u32> held{ 0 }; // The buttons, and what the Wii U should know besides

static void network(void *) {
    static u32 data[1536 / 4];
    const u64 FRAME = SYSCLOCK_ARM11 / 60, HALF = SYSCLOCK_ARM11 / 2;
    u64 nextState = svcGetSystemTick(), nextLook = nextState + HALF, lastTurn = nextState;
    while (!leaving) {
        svcWaitSynchronization(from.event, 3000000); // At most 3 ms
        const u64 now = svcGetSystemTick();
        if (paused) {
            svcSleepThread(10000000);
            lastTurn = nextState = svcGetSystemTick();
            continue;
        }
        slowestTurn = std::max(slowestTurn, u32((now - lastTurn) / (SYSCLOCK_ARM11 / 1000)));
        lastTurn = now;
        size_t size = 0;
        u16 node = 0;
        TvGot got;
        Arrived all;
        bool tellTv = false, tellScreen = false;
        for (int i = 0; i < 16 && R_SUCCEEDED(udsPullPacket(&from, data, sizeof(data), &size, &node)) && size; i++) {
            Locked l;
            if (*(u8 *)data == SCREEN) readScreen((u8 *)data, size);
            else if (*(u8 *)data == TV) tv.read((u8 *)data, size);
            else if (*(u8 *)data == SOUND) readSound((u8 *)data, size);
            else if (*(u8 *)data == MUSIC_PART) readMusic((u8 *)data, size);
            else if (*(u8 *)data == SEAT && size >= sizeof(Seat)) {
                Seat seat;
                memcpy(&seat, data, sizeof(seat));
                player = std::min<int>(seat.player, 4);
                if (seat.version != VERSION) unlike = gone = true;
            }
        }
        {
            Locked l;
            updateSound();
            tellTv = tv.tell(got);
            if ((tellScreen = drawn)) all = screen.tell();
            if (drawn && !withTv) flush(topScreen(), 400 * 240 * 2);
            drawn = false;
        }
        if (tellTv) send(&got, sizeof(got));
        if (tellScreen) send(&all, sizeof(all));
        if (now >= nextState) {
            nextState = now > nextState + FRAME * 3 ? now + FRAME : nextState + FRAME;
            sendState(held);
        }
        if (now < nextLook) continue;
        nextLook = now + HALF;
        if (!connected()) {
            gone = true;
            return;
        }
    }
}

static u32 wishes() { return (hears ? HEARS : 0) | (withTv ? WATCHES : 0) | (fast ? FAST : 0) | (wantsMusic && canPlayMusic ? MUSIC : 0); }
static bool talk() {
    // Until the network is gone, to look for one again then. Returns false if the app should close
    static const char *const PLACES[] = { "All four places are taken.", "You Are Player 1", "You Are Player 2", "You Are Player 3",
        "You Are Player 4" };
    screen.restart();
    forgetTv();
    numbers = false;
    player = -1;
    slowestTurn = 0;
    arrange(true);
    leaving = gone = false;
    held = wishes();
    s32 priority = 0x30;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    Thread thread = third ? threadCreate(network, nullptr, 0x4000, priority - 2, 2, false) : nullptr;
    if (!thread) thread = threadCreate(network, nullptr, 0x4000, priority - 2, 0, false);
    bool stays = thread != nullptr;
    u32 lastScan = vblanks, lastNumbers = vblanks;
    while (stays && !gone && (stays = aptMainLoop())) {
        const bool more = gbaBelow && drawBelow();
        if (!updateTv(withTv) && !more) svcSleepThread(500000);
        if (vblanks == lastScan) continue;
        lastScan = vblanks;
        hidScanInput();
        if (closes()) stays = false;
        if (hidKeysDown() & KEY_X) {
            Locked l; // The other thread draws on the upper screen too
            withTv = !withTv;
            arrange();
        }
        if (hidKeysDown() & KEY_Y) numbers = !numbers, arrange(); // Without the lock, or the sound would wait for the page
        lookForTaps();
        held = (hidKeysHeld() & ~(HEARS | WATCHES | FAST | MUSIC)) | wishes();
        if (player >= 0 && !numbers) tell("Connected", PLACES[player], true);
        if (!numbers || vblanks - lastNumbers < 30) continue;
        lastNumbers = vblanks;
        showNumbers();
    }
    leaving = true;
    if (thread) {
        threadJoin(thread, U64_MAX);
        threadFree(thread);
    }
    return stays;
}

int main() {
    gfxInitDefault();
    gfxSetScreenFormat(GFX_BOTTOM, GSP_RGB565_OES);
    gfxSetDoubleBuffering(GFX_BOTTOM, false);
    memset(bottomScreen(), 0, 320 * 240 * 2);
    showBottom();
    gfxScreenSwapBuffers(GFX_BOTTOM, false); // Only this tells the screen about its format
    gfxSetScreenFormat(GFX_TOP, GSP_RGB565_OES);
    gfxSetDoubleBuffering(GFX_TOP, true);
    LightLock_Init(&receiving);
    if (!startUnpackers()) return gfxExit(), 1;
    fast = third;
    readChoices();
    showTitle();
    startSound();
    prepareMusic();
    // Asleep or in the HOME menu it would go on with the same piece
    static aptHookCookie hook;
    aptHook(&hook, [](APT_HookType what, void *) {
        paused = what == APTHOOK_ONSUSPEND || what == APTHOOK_ONSLEEP || what == APTHOOK_ONEXIT;
        Locked l;
        if (paused) stopSound(), stopMusic();
    }, nullptr);
    const Result r = udsInit(0x31000, nullptr); // With the name of the 3DS
    while (aptMainLoop()) {
        hidScanInput();
        if (closes()) break;
        if (R_FAILED(r)) {
            static char error[40];
            snprintf(error, sizeof(error), "Error %08lX", r);
            tell("The local wireless can't be used.", "Turn wireless on, and open this again.", false, error);
        }
        else if (unlike) tell("The two apps don't match.", "Get both from the same release.");
        else if (findWiiU()) {
            tell("Connected", " ", true);
            const bool again = talk();
            stopSound();
            stopMusic();
            udsDisconnectNetwork();
            udsUnbind(&from);
            numbers = false;
            memset(tiles, 0, sizeof(tiles)); // Nobody should play on with an old picture
            forgetTv();
            gfxSetDoubleBuffering(GFX_TOP, true);
            showTitle();
            gbaBelow = false;
            pageGone = true;
            if (!again) break;
        }
        gfxFlushBuffers();
        gspWaitForVBlank();
    }
    if (R_SUCCEEDED(r)) udsExit();
    aptUnhook(&hook);
    saveChoices();
    stopSound();
    stopMusic();
    if (hears) csndExit();
    stopUnpackers();
    gfxExit();
    return 0;
}
