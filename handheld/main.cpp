// The app for a Nintendo 3DS: joins the game on the Wii U by local wireless, sends its buttons, and shows its player's GBA, with the TV's
// picture above it or by itself.
#include <3ds.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include "brighter.h"
#include "link.h"
#include "music.h"
#include "screen.h"
#include "paper.h"
#include "show-tv.h"
#include "sound.h"
// The TV's sound, if it's wanted
static MusicReceiver music;
static bool canPlayMusic = false, wantsMusic = false, musicPlays = false;
static int sides[2]; // Its channels
static const u16 *shownBelow = nullptr; // The GBA's picture on the lower screen, or null if a page is there
static u32 musicRevived = 0; // How often one had stopped by itself
static const u64 LOOK_EVERY = SYSCLOCK_ARM11;
static const int MUSIC_TOP = 88, LIMIT_TOP = 109, DRAW_TOP = 130; // On the settings page: the lines that change something when they're touched

static u32 swap(u32 v) { return __builtin_bswap32(v); }
static udsBindContext from;
static u32 sendErrors = 0;
static ScreenReceiver screen;
static bool drawn = false, numbers = false;
static std::atomic<int> player{ -1 }; // As the Wii U says: 0 is without a place

static u16 tiles[TILES][DOTS]; // What's shown, in the colors of the 3DS's screens
static bool withTv = true; // The TV's picture above and the GBA below, or else the GBA above
static bool filling = true; // The GBA below fills the screen's width, or else it has its real size

static u16 colorOf(u16 c) { // The GBA's red is lowest, this one's highest
    static u8 of[32], green[32]; // Brighter ones
    if (!of[31]) for (int i = 0; i < 32; i++) green[i] = Brighter::of(i << 1 | i >> 4, 63), of[i] = Brighter::of(i, 31);
    return of[c & 31] << 11 | green[c >> 5 & 31] << 5 | of[c >> 10 & 31];
}
static void drawTile(int tile, const u16 *dots) {
    // On the upper screen, whose rows go upwards from the lower left corner
    const int size = 12, left = (400 - ACROSS * size) / 2 + tile % ACROSS * size,
              up = 239 - (240 - DOWN * size) / 2 - tile / ACROSS * size;
    u16 more[144];
    enlarge<0xF7DE>(dots, more);
    u16 *const top = topScreen();
    for (int x = 0; x < size; x++) {
        u16 *to = top + (left + x) * 240 + up;
        for (int y = 0; y < size; y++) to[-y] = more[y * size + x];
    }
}

// Below, three dots become four, which is as large as it fits. So it's drawn in blocks of three by three tiles
static const int BLOCKS_ACROSS = 10, BLOCKS_DOWN = 7;
static std::atomic<u8> changed[BLOCKS_ACROSS * BLOCKS_DOWN]; // Blocks to draw again

static u16 mix(u16 a, u16 b) { // One part of the first and two of the second, as the screen has them
    const u32 x = (a | a << 16) & 0x07E0F81F, y = (b | b << 16) & 0x07E0F81F, all = ((x * 11 + y * 21) >> 5) & 0x07E0F81F;
    return all | all >> 16;
}
static u16 *bottomScreen() { return (u16 *)gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, nullptr, nullptr); }
// The GBA's picture has two buffers, so it's only seen once all of it is drawn. What came in is copied for that when a picture is complete
static u16 below[TILES][DOTS]; // What's drawn from
static u16 *lower[2] = {};
static int hidden = 0; // The one that isn't seen
static bool toDraw[2][BLOCKS_ACROSS * BLOCKS_DOWN];
static std::atomic<bool> hasBelow{ false }; // Then it's the main thread's, until it's shown
static void drawBlock(int block) {
    const int bx = block % BLOCKS_ACROSS, by = block / BLOCKS_ACROSS, lines = by == BLOCKS_DOWN - 1 ? 16 : 24;
    auto dots = [&](int x, int y) { return below[(by * 3 + y / 8) * ACROSS + bx * 3 + x / 8] + y % 8 * 8 + x % 8; };
    u16 *const screen = lower[hidden];
    if (!filling) {
        for (int x = 0; x < 24; x++) {
            u16 *const to = screen + (40 + bx * 24 + x) * 240 + 239 - 27 - by * 24;
            for (int y = 0; y < lines; y++) to[-y] = *dots(x, y);
        }
        return;
    }
    u16 wide[24][32];
    for (int y = 0; y < lines; y++) {
        u16 row[24];
        for (int t = 0; t < 3; t++) memcpy(row + t * 8, dots(t * 8, y), 16);
        for (int x = 0, to = 0; x < 24; x += 3, to += 4) {
            const u16 a = row[x], b = row[x + 1], c = row[x + 2];
            wide[y][to] = a;
            wide[y][to + 1] = a == b ? a : mix(a, b);
            wide[y][to + 2] = c == b ? c : mix(c, b);
            wide[y][to + 3] = c;
        }
    }
    for (int x = 0; x < 32; x++) {
        u16 *to = screen + (bx * 32 + x) * 240 + 239 - by * 32;
        int y = 0;
        for (; y + 3 <= lines; y += 3) {
            const u16 a = wide[y][x], b = wide[y + 1][x], c = wide[y + 2][x];
            to[0] = a;
            to[-1] = a == b ? a : mix(a, b);
            to[-2] = c == b ? c : mix(c, b);
            to[-3] = c;
            to -= 4;
        }
        for (; y < lines; y++) *to-- = wide[y][x];
    }
}
static u32 swappedBelow = 0;
static bool lowerIsFree() { return vblanks != swappedBelow && !gspIsPresentPending(GSP_SCREEN_BOTTOM); }
static void showBelow() {
    static u32 turn = 0;
    gspPresentBuffer(GSP_SCREEN_BOTTOM, turn ^= 1, lower[hidden], lower[hidden], 240 * 2, GSP_RGB565_OES);
    shownBelow = lower[hidden];
    swappedBelow = vblanks, hidden ^= 1;
}
static void showPages() { // The pages' own buffer is seen again
    if (shownBelow) gfxScreenSwapBuffers(GFX_BOTTOM, false);
    shownBelow = nullptr;
}
static u16 waiting[TILES][DOTS]; // The last picture that was complete, while the main thread still draws the one before
static bool fresh[BLOCKS_ACROSS * BLOCKS_DOWN]; // What's new in that
static void copyBlock(u16 (*to)[DOTS], const u16 (*from)[DOTS], int b) {
    for (int y = b / BLOCKS_ACROSS * 3; y < std::min(b / BLOCKS_ACROSS * 3 + 3, DOWN); y++)
        memcpy(to[y * ACROSS + b % BLOCKS_ACROSS * 3], from[y * ACROSS + b % BLOCKS_ACROSS * 3], sizeof(*to) * 3);
}
static u64 belowSince = 0; // When the first of a picture came that isn't complete yet
static void takeBelow(bool whole) { // From the network's thread, with the lock. Whole: nothing more of this picture comes
    static bool some = false;
    const bool any = std::any_of(changed, changed + BLOCKS_ACROSS * BLOCKS_DOWN, [](const auto &c) { return c != 0; });
    if (any && !some) belowSince = svcGetSystemTick();
    some = any;
    if (any && (whole || svcGetSystemTick() - belowSince > SYSCLOCK_ARM11 / 10)) {
        for (int b = 0; b < BLOCKS_ACROSS * BLOCKS_DOWN; b++)
            if (changed[b]) changed[b] = 0, fresh[b] = true, copyBlock(waiting, tiles, b);
        some = false;
    }
    if (hasBelow) return;
    bool news = false;
    for (int b = 0; b < BLOCKS_ACROSS * BLOCKS_DOWN; b++)
        if (fresh[b]) fresh[b] = false, toDraw[0][b] = toDraw[1][b] = news = true, copyBlock(below, waiting, b);
    if (news) hasBelow = true;
}
// The blocks of the picture that's drawn now. The other cores' threads (show-tv.h) take some of them while they have no pieces of the TV's picture
// Place: which picture (16 bits), how many blocks (8) and which one is next (8). All in one, so a thread that was stopped in between can't take one of a later picture
static struct { u8 blocks[BLOCKS_ACROSS * BLOCKS_DOWN]; int count = 0; std::atomic<u32> place{ 0 }; std::atomic<int> done{ 0 }; bool begun = false; } belowJob;
static bool drawSomeBelow(bool helps) {
    u32 at = belowJob.place;
    do {
        // The last ones are the main thread's: the old 3DS stops the second core's thread when it had its share, and all would wait for that
        if (int(at & 255) >= int(at >> 8 & 255) - (helps ? 6 : 0)) return false;
    } while (!belowJob.place.compare_exchange_weak(at, at + 1));
    drawBlock(belowJob.blocks[at & 255]);
    belowJob.done++;
    return true;
}
static void stopBelow() { // Before something else changes what it draws
    const int taken = belowJob.place.exchange(((belowJob.place >> 16) + 1) << 16) & 255;
    while (belowJob.begun && belowJob.done < taken) svcSleepThread(100000);
    belowJob.begun = false;
}
static const int BLOCKS_AT_ONCE = 12; // About 2 ms
static bool drawBelow() {
    // Only a few at a time, as the TV's picture can't wait for all of them
    if (!hasBelow || !lowerIsFree()) return false;
    auto &j = belowJob;
    if (!j.begun) {
        int n = 0;
        for (int b = 0; b < BLOCKS_ACROSS * BLOCKS_DOWN; b++) if (toDraw[hidden][b]) toDraw[hidden][b] = false, j.blocks[n++] = b;
        j.begun = true, j.done = 0, j.count = n;
        j.place = ((j.place >> 16) + 1) << 16 | n << 8; // From now on they can be taken
        if (n > 4) wakeOthers();
    }
    for (int i = 0; i < BLOCKS_AT_ONCE && drawSomeBelow(false); i++) {}
    if (int(j.place & 255) < j.count) return true;
    if (j.done < j.count) return false; // Someone else is still at the last ones
    int first = BLOCKS_ACROSS, last = 0;
    for (int i = 0; i < j.count; i++) first = std::min(first, j.blocks[i] % BLOCKS_ACROSS), last = std::max(last, j.blocks[i] % BLOCKS_ACROSS);
    const int width = filling ? 32 : 24;
    if (j.count) flush(lower[hidden] + ((filling ? 0 : 40) + first * width) * 240, (last + 1 - first) * width * 240 * 2);
    j.begun = false;
    showBelow(), hasBelow = false;
    return false;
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
static u64 musicFrom = 0, musicStopped = 0, musicLooked = 0;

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
    musicStopped = svcGetSystemTick();
}
static bool startMusic() {
    // Not right after it stopped: once it ran dry it sometimes stayed silent until someone turned it off and on
    if (svcGetSystemTick() - musicStopped < SYSCLOCK_ARM11 / 10) return false;
    music.restart();
    for (int i = 0; i < 2; i++) {
        flush(music.rings[i], MusicReceiver::RING * 2);
        const u32 where = osConvertVirtToPhys(music.rings[i]), loud = CSND_VOL(1, i ? 1 : -1);
        CSND_SetChnRegs(SOUND_FORMAT_16BIT | SOUND_REPEAT | SOUND_ENABLE | SOUND_CHANNEL(sides[i]) | CSND_TIMER(MUSIC_RATE) << 16, where, where,
            MusicReceiver::RING * 2, loud, loud);
    }
    musicPlays = R_SUCCEEDED(csndExecCmds(true)); // Both at once, or they'd be a little apart
    musicFrom = musicLooked = svcGetSystemTick();
    return musicPlays;
}
static void lookAfterMusic() { // Once a second: the clock says where it would be, but not whether the channels really play
    static bool known = false; // The system does say when one plays
    if (!musicPlays || svcGetSystemTick() - musicLooked < LOOK_EVERY) return;
    musicLooked = svcGetSystemTick();
    bool both = true;
    for (int c : sides) {
        u8 plays = 0;
        if (R_FAILED(csndIsPlaying(c, &plays))) return;
        both &= plays != 0;
    }
    if (both) known = true;
    else if (known) musicRevived++, stopMusic(); // The next packet starts it again
}
static void readMusic(const u8 *data, size_t size) {
    if (!canPlayMusic || !wantsMusic || (!musicPlays && !startMusic())) return;
    music.read(data, size, musicPlayed());
    for (s16 *r : music.rings) flush(r, MusicReceiver::RING * 2);
}

static void updateSound() {
    static u32 last = 0;
    static u64 quietSince = 0;
    if (musicPlays && !wantsMusic) stopMusic();
    if (musicPlays && music.over(musicPlayed())) {
        // The channels play on for a while, so the sound is back with the next packet: starting them again took 0.1 s, and sometimes they stayed silent
        if (music.quiet()) {
            for (s16 *r : music.rings) flush(r, MusicReceiver::RING * 2);
            quietSince = svcGetSystemTick();
        }
        else if (svcGetSystemTick() - std::max(quietSince, musicFrom) > SYSCLOCK_ARM11 * 2ull) stopMusic();
    }
    lookAfterMusic();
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
// A New 3DS has two more buttons for the screens. So there X and Y are Select and L, as on the Wii U's controllers
static bool hasZ() {
    return isNew;
}
static u32 tvKey() { return hasZ() ? KEY_ZL : KEY_X; }
static u32 settingsKey() { return hasZ() ? KEY_ZR : KEY_Y; }
static u32 forTheGame(u32 keys) {
    if (hasZ()) keys = (keys & ~(KEY_X | KEY_Y | KEY_ZL | KEY_ZR)) | (keys & KEY_X ? KEY_SELECT : 0) | (keys & KEY_Y ? KEY_L : 0);
    return keys;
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
    drew |= Paper::line(s, 3, 134, !playing ? "" : hasZ() ? "ZL: TV Picture On/Off" : "X: TV Picture On/Off", Paper::BROWN, true);
    drew |= Paper::line(s, 4, 151, !playing ? "" : hasZ() ? "ZR: Settings" : "Y: Settings", Paper::BROWN, true);
    drew |= Paper::line(s, 5, 168, playing ? "Start+Select: Options" : "", Paper::BROWN, true);
    if (drew) showBottom();
}
static void showGems() { // While it looks for the Wii U, the four Links' colors light up in turn
    static int turn = 0;
    turn++;
    for (int i = 0; i < 4; i++) Paper::Board{ bottomScreen(), 320 }.gem(160 - 45 + i * 30, 146, 17, Paper::PLAYERS[i], turn % 4 == i);
    showBottom();
}
static bool drawsItself = true; // The TV's picture is drawn here where that's possible, or else the Wii U always sends pictures
static bool fast = true; // 60 of the TV's pictures a second, or 30

// --- What someone chose, for the next time. It's only written if it changed, when the app closes ---

static const char *const CHOICES = "sdmc:/3ds/four-swords-companion.txt";
static struct Choice {
    const char *name;
    bool *value;
    int kept; // As the file has it, or -1
} choices[] = { { "tvpicture", &withTv, -1 }, { "fullwidth", &filling, -1 }, { "tvsound", &wantsMusic, -1 }, { "fps60", &fast, -1 }, { "drawing", &drawsItself, -1 } };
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
static void showNumbers(bool anew = false) {
    // First what anyone can use, and at the end what helps with a report of a problem
    static const char *const MODELS[] = { "Nintendo 3DS", "Nintendo 3DS XL", "New Nintendo 3DS", "Nintendo 2DS", "New Nintendo 3DS XL", "New Nintendo 2DS XL" };
    u16 *const s = bottomScreen();
    if (anew) Paper::begin(s, "Settings", canPlayMusic ? MUSIC_TOP - 4 : -1, withTv ? LIMIT_TOP - 4 : -1, withTv && drawing.works ? DRAW_TOP - 4 : -1);
    char text[64];
    if (withTv) snprintf(text, sizeof(text), "Picture Framerate:\t%lu FPS", shownLately);
    else strcpy(text, hasZ() ? "Picture Framerate:\tOff (ZL: On)" : "Picture Framerate:\tOff (X: On)");
    Paper::line(s, 0, 35, text);
    // What a drawing needs comes between pictures, which doesn't count
    static int packed = 0;
    if (tv.quality < DRAWS_FROM) packed = tv.quality;
    const int quality = deep[newest] ? int(Drawn::DRAWN) : packed;
    snprintf(text, sizeof(text), "Quality:\t%s", !withTv || !quality ? "-" : quality >= DRAWS_FROM ? "Drawn by This 3DS" : quality >= 90 ? "Best" : quality >= 80 ? "High" : quality >= 72 ? "Good" : "Lower for Speed");
    Paper::line(s, 1, 52, text);
    snprintf(text, sizeof(text), "Console Model:\t%s", model < 6 ? MODELS[model] : "3DS");
    Paper::line(s, 2, 69, text);
    if (canPlayMusic) Paper::line(s, 3, MUSIC_TOP, wantsMusic ? "TV Sound:\t\x7F  On  \x80" : "TV Sound:\t\x7F  Off  \x80", 0, false, Paper::SMALL, true);
    else Paper::line(s, 3, MUSIC_TOP, "Sound:\tNot Possible");
    if (withTv) {
        Paper::line(s, 4, LIMIT_TOP, fast ? "FPS Limit:\t\x7F  60  \x80" : "FPS Limit:\t\x7F  30  \x80", 0, false, Paper::SMALL, true);
        if (drawing.works) Paper::line(s, 5, DRAW_TOP, drawsItself ? "Picture:\t\x7F  Automatic  \x80" : "Picture:\t\x7F  From the Wii U  \x80", 0, false, Paper::SMALL, true);
    }
    snprintf(text, sizeof(text), "For Reports: Q%d  %lu.%lu%s%lu.%lu ms  %lu  %lu ms", quality, pieceTime / 100, pieceTime / 10 % 10, chip.works ? "+" : "-", (quality >= DRAWS_FROM ? drawing.took : chip.took) / 100, (quality >= DRAWS_FROM ? drawing.took : chip.took) / 10 % 10, tv.late, slowestTurn);
    Paper::line(s, 6, 150, text, Paper::FADED, true);
    snprintf(text, sizeof(text), "%s%d%%  %lu  %lu/%lu  %lu/%lu/%lu", third ? "3+" : "2+", lent, sendErrors, sound.begun, sound.holes, music.begun, music.holes, musicRevived);
    Paper::line(s, 7, 163, text, Paper::FADED, true);
    Paper::line(s, 8, 178, hasZ() ? "ZR: Back to the Game" : "Y: Back to the Game", Paper::BROWN, true);
    showBottom();
}
static const int SMALL_CLOSE = 50; // How wide the sign to close it is below the GBA's picture
static void arrange(bool again = false) { // Again: after other things were on the upper screen
    // What's on both screens, after a change
    stopBelow();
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
    showPages();
    gbaBelow = withTv && !numbers;
    pageGone = true;
    if (numbers) return showNumbers(true);
    if (!gbaBelow) return tell(told[0], told[1], true);
    memset(bottomScreen(), 0, 320 * 240 * 2);
    const Paper::Board board = { bottomScreen(), 320 };
    static const char *const CLOSE = "Close";
    const char *const KEYS[][2] = { { hasZ() ? "ZL:" : "X:", hasZ() ? " TV" : " Hide TV" }, { hasZ() ? "ZR:" : "Y:", " Settings" }, { "Start+Select:", " Options" } };
    board.sign(4, 219, SMALL_CLOSE, 20, 1);
    board.outlined(Paper::SMALL, CLOSE, 4 + (SMALL_CLOSE - Paper::widthOf(Paper::SMALL, CLOSE)) / 2, 222, Paper::WHITE);
    int x = 4 + SMALL_CLOSE, room = 320 - x;
    for (auto &k : KEYS) room -= Paper::widthOf(Paper::SMALL, k[0]) + Paper::widthOf(Paper::SMALL, k[1]);
    for (auto &k : KEYS) { // As much space before each as after the last
        x += room / 4;
        for (int i = 0; i < 2; i++) board.write(Paper::SMALL, k[i], x, 222, i ? 0xBEA064 : Paper::WHITE), x += Paper::widthOf(Paper::SMALL, k[i]);
    }
    // The GBA's part comes with the next look at the tiles
    Locked l;
    for (u16 *b : lower) memcpy(b, bottomScreen(), 320 * 240 * 2), flush(b, 320 * 240 * 2);
    memcpy(below, tiles, sizeof(below)), memcpy(waiting, tiles, sizeof(waiting));
    for (auto &c : changed) c = 0;
    for (bool &f : fresh) f = false;
    for (auto &d : toDraw) std::fill_n(d, BLOCKS_ACROSS * BLOCKS_DOWN, true);
    hasBelow = true;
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
    }, colorOf);
    drawn = true;
    if (gbaBelow) takeBelow(screen.whole);
}
static bool unlike = false; // The Wii U has another version
static u8 lastWhy = 0; // What the system said when the network was gone the last time: its state, and why (4 bits each). For the Wii U's log
static void sendState(u32 buttons) {
    static u16 number = 0;
    const State s = { STATE, lastWhy, __builtin_bswap16(++number), swap(buttons), swap(tv.shown),
        swap(std::min<u32>(tv.late, 0xFF) << 24 | std::min<u32>(slowestTurn, 0xFF) << 16 | std::min<u32>(pieceTime / 100, 0xFF) << 8 | third << 7 | lent),
        __builtin_bswap16(std::min<u32>(musicRevived, 0xFF) << 8 | std::min<u32>(music.begun, 0xFF)), __builtin_bswap16(std::min<u32>(music.holes, 0xFFFF)), swap(sendErrors),
        swap(tv.quality >= DRAWS_FROM ? std::min<u32>(drawing.took, 0xFFFF) << 16 | std::min<u32>(pieceTime, 0xFFFF) : 0) };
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
        stopBelow();
        filling = !filling;
        arrange();
    }
    else if (numbers) {
        if (canPlayMusic && at.py >= MUSIC_TOP - 4 && at.py < LIMIT_TOP - 4) wantsMusic = !wantsMusic;
        else if (withTv && at.py >= LIMIT_TOP - 4 && at.py < DRAW_TOP - 4) fast = !fast;
        else if (withTv && drawing.works && at.py >= DRAW_TOP - 4 && at.py < DRAW_TOP + 18) drawsItself = !drawsItself;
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
    if ((hidKeysDown() | hidKeysHeld()) & (KEY_X | KEY_Y | tvKey() | settingsKey())) lastButton = vblanks, tapping = false;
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
    u64 nextState = svcGetSystemTick(), nextLook = nextState + HALF, lastTurn = nextState, toldTv = nextState;
    while (!leaving) {
        svcWaitSynchronization(from.event, 3000000); // At most 3 ms
        const u64 now = svcGetSystemTick();
        if (paused) {
            svcSleepThread(10000000);
            lastTurn = nextState = belowSince = svcGetSystemTick(); // The pause doesn't count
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
            else if (*(u8 *)data == TV || *(u8 *)data == TV_MEND) tv.read((u8 *)data, size);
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
            if (gbaBelow) takeBelow(screen.whole);
            tellTv = tv.tell(got);
            // If the last answer got lost, the Wii U would wait for it
            if (!tellTv && tv.quality >= DRAWS_FROM && now - toldTv > FRAME) tellTv = tv.again(got);
            if (tellTv) toldTv = now;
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

static std::atomic<bool> isBack{ false };
static bool toldToClose = false; // By the system, mostly from the HOME Menu. Then the screens aren't this app's any more, and waiting for them would never end
static void onApt(APT_HookType what, void *) {
    paused = what == APTHOOK_ONSUSPEND || what == APTHOOK_ONSLEEP || what == APTHOOK_ONEXIT;
    Locked l;
    if (paused) stopSound(), stopMusic();
    else isBack = true;
    chip.ready = false; // Others may use the color chip meanwhile
}
static bool goesOn() {
    bool goes = aptMainLoop();
    toldToClose = !goes;
    // citro3d takes the screen's beat for itself when the app is back from the HOME Menu, and without that nothing here looks at the keys
    if (isBack.exchange(false)) countVblanks();
    return goes;
}
static u32 wishes() { return BENDS | (hears ? HEARS : 0) | (withTv ? WATCHES : 0) | (fast ? FAST : 0) | (wantsMusic && canPlayMusic ? MUSIC : 0) | (drawsItself && drawing.works && !wantsPictures() ? DRAWS : 0) | MENDS | PACKS; }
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
    while (stays && !gone && (stays = goesOn())) {
        const bool more = gbaBelow && drawBelow();
        if (!updateTv(withTv) && !more) svcSleepThread(500000);
        if (vblanks == lastScan) continue;
        lastScan = vblanks;
        hidScanInput();
        if (closes()) stays = false;
        if (hidKeysDown() & tvKey()) {
            Locked l; // The other thread draws on the upper screen too
            withTv = !withTv;
            arrange();
        }
        if (hidKeysDown() & settingsKey()) numbers = !numbers, arrange(); // Without the lock, or the sound would wait for the page
        lookForTaps();
        held = (forTheGame(hidKeysHeld()) & ~(HEARS | WATCHES | FAST | MUSIC | MENDS | DRAWS | PACKS | BENDS)) | wishes();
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
    for (u16 *&b : lower) b = (u16 *)linearAlloc(320 * 240 * 2);
    showBottom();
    gfxScreenSwapBuffers(GFX_BOTTOM, false); // Only this tells the screen about its format
    gfxSetScreenFormat(GFX_TOP, GSP_RGB565_OES);
    gfxSetDoubleBuffering(GFX_TOP, true);
    RecursiveLock_Init(&receiving);
    if (!startUnpackers()) return gfxExit(), 1;
    readChoices();
    showTitle();
    startSound();
    prepareMusic();
    // Asleep or in the HOME menu it would go on with the same piece
    static aptHookCookie hook;
    aptHook(&hook, onApt, nullptr);
    const Result r = udsInit(0x31000, nullptr); // With the name of the 3DS
    while (goesOn()) {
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
            if (toldToClose) break;
            numbers = false;
            memset(tiles, 0, sizeof(tiles)); // Nobody should play on with an old picture
            forgetTv();
            gfxSetDoubleBuffering(GFX_TOP, true);
            showTitle();
            showPages();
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
