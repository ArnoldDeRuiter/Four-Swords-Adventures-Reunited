// The TV's picture on the upper screen. It's unpacked in the main thread, between everything else, and on the processor's other cores, into
// planes of light and color. A chip of the 3DS (Y2R) makes the screen's colors of those by itself
#pragma once
#include <3ds.h>
#include <algorithm>
#include <cstring>
#include "brighter.h"
#include "draw-tv.h"
#include "packer.h"
#include "picture.h"
#include "tv.h"

static TvReceiver tv;
static RecursiveLock receiving; // For what the network's thread shares with the main one: this, the GBA's tiles and the sound
struct Locked {
    Locked() { RecursiveLock_Lock(&receiving); }
    ~Locked() { RecursiveLock_Unlock(&receiving); }
};
static bool isNew = false, third = false; // A New 3DS, with a faster processor and a third core, and whether we got that one
static u8 model = 0; // As the system numbers them
static int lent = 0; // How much of the system's own core we get, in percent
static u32 shownLately = 0, pieceTime = 0; // Pictures in the last second, and the average time for one's pieces, in 10 us

// Four pictures take turns: one is seen, one may wait for the screen, one may be whole already, and one is made meanwhile
// The screen's own two are for everything else
static const int BUFFERS = 4, WHOLE = 400 * 240 * 2, DEEP = 400 * 240 * 3;
static u16 *buffers[BUFFERS];
static bool deep[BUFFERS]; // Drawn here, so it has 3 bytes a dot
static Drawing drawing;
static u8 *lights, *blue, *red; // The planes always have the whole picture, and the new pieces go over the old ones
static int next = 0, newest = 0; // Where the next one comes, and the last whole one
static volatile u32 vblanks = 0;
static u32 swappedAt = 0;
static bool ready = false; // The newest one hasn't been on the screen
static bool unpacking = false, coloring = false; // One has begun, and the chip is at it. Nothing may be unpacked meanwhile
static int seen[2] = { 0, 0 }; // The last two that went to the screen. Until the last one came through, the other is still seen
static int into = -1; // What the graphics chip draws into, if it does
static bool prepared = false; // The next drawing waits for it
static int freeBuffer() {
    int i = 0;
    while (i == newest || i == seen[0] || i == seen[1]) i++;
    return i;
}
static u16 *middle(int buffer) { return buffers[buffer] + 40 * 240; } // The picture is 320 of the screen's 400 wide

static void flush(const void *from, u32 size) {
    // For the screens and the sound. Asking the kernel is quicker than asking the graphics service, which shares its core with the wireless
    if (R_FAILED(svcFlushProcessDataCache(CUR_PROCESS_HANDLE, (u32)from, size))) GSPGPU_FlushDataCache(from, size);
}

// --- The color chip ---

static struct {
    bool open = false, works = false, ready = false; // Ready: it knows what to do
    Handle done = 0;
    u32 since = 0, missed = 0, times = 0;
    u64 from = 0;
    u32 took = 0; // On average, in 10 us
} chip;
static bool prepareChip() {
    Y2RU_ConversionParams p = {};
    p.input_format = INPUT_YUV420_INDIV_8, p.output_format = OUTPUT_RGB_16_565;
    p.rotation = ROTATION_NONE, p.block_alignment = BLOCK_LINE;
    p.input_line_width = 240, p.input_lines = 320; // As the screen lies in memory
    p.standard_coefficient = COEFFICIENT_ITU_R_BT_601;
    p.alpha = 0xFF;
    Y2RU_ColorCoefficients c;
    if (R_FAILED(Y2RU_StopConversion()) || R_FAILED(Y2RU_SetConversionParams(&p)) || R_FAILED(Y2RU_GetStandardCoefficient(&c, COEFFICIENT_ITU_R_BT_601)))
        return false;
    const auto more = [](auto &n, int plus) { n = (s16(n) + plus) * Brighter::GAIN / 256; }; // They may be below 0, although their type can't
    more(c.rgb_Y, 0), more(c.r_V, 0), more(c.g_V, 0), more(c.g_U, 0), more(c.b_U, 0);
    more(c.r_offset, PictureReader::MORE), more(c.b_offset, PictureReader::MORE), more(c.g_offset, 0);
    c.r_offset -= 24, c.g_offset -= 24, c.b_offset -= 24; // The chip adds 0.75 by itself
    return R_SUCCEEDED(Y2RU_SetCoefficients(&c)) && R_SUCCEEDED(Y2RU_SetTransferEndInterrupt(true)) && R_SUCCEEDED(Y2RU_GetTransferEndEvent(&chip.done));
}
static void color() { // Begins to make the screen's picture of the planes
    if (deep[next]) memset(buffers[next], 0, WHOLE), flush(buffers[next], WHOLE), deep[next] = false;
    chip.since = vblanks;
    if (chip.works) {
        flush(lights, PictureReader::LIGHTS + PictureReader::COLORS * 2);
        if (!chip.ready) chip.ready = prepareChip();
        svcClearEvent(chip.done);
        chip.from = svcGetSystemTick();
        // With one line at a time it may say too early that it's done
        if (chip.ready && R_SUCCEEDED(Y2RU_SetSendingY(lights, PictureReader::LIGHTS, 240, 0)) && R_SUCCEEDED(Y2RU_SetSendingU(blue, PictureReader::COLORS, 120, 0)) &&
            R_SUCCEEDED(Y2RU_SetSendingV(red, PictureReader::COLORS, 120, 0)) && R_SUCCEEDED(Y2RU_SetReceiving(middle(next), 320 * 240 * 2, 240 * 2 * 8, 0)) &&
            R_SUCCEEDED(Y2RU_StartConversion())) {
            coloring = true;
            return;
        }
        chip.works = false;
    }
    PictureReader::convert(lights, blue, red, middle(next), Brighter::GAIN);
    flush(middle(next), 320 * 240 * 2);
}
static bool colored() {
    if (!coloring) return true;
    if (svcWaitSynchronization(chip.done, 0) == 0) { // A timeout counts as a success too
        const u32 took = (svcGetSystemTick() - chip.from) / (SYSCLOCK_ARM11 / 100000);
        chip.took = chip.took ? (chip.took * 15 + took) / 16 : took;
        chip.missed = 0;
    }
    else {
        if (vblanks - chip.since < 4) return false;
        // It should take a few milliseconds. Rarely it doesn't say that it's done; if that goes on, the processor does it
        bool busy = false;
        Y2RU_IsBusyConversion(&busy);
        if (busy) Y2RU_StopConversion();
        chip.ready = false;
        if (++chip.missed > 3) chip.works = false;
        coloring = false;
        color();
        return !coloring;
    }
    chip.times++;
    coloring = false;
    return true;
}

// --- Unpacking ---

struct Unpacker {
    PictureReader readers[2]; // For the last two qualities, as it goes back and forth between them and the tables take a while
    int qualities[2] = {}, now = 0;
    LightEvent begin;
    Thread thread = nullptr;
};
static Unpacker unpackers[3]; // The first is the main thread's
static std::atomic<bool> closing{ false };
static std::atomic<u32> spent{ 0 }; // Microseconds, by all of them

static bool unpackPiece(Unpacker &u) {
    const int i = tv.take();
    if (i < 0) return false;
    const u64 from = svcGetSystemTick();
    if (u.qualities[u.now] != tv.quality) u.now ^= 1;
    if (u.qualities[u.now] != tv.quality) {
        // Its tables are made here, as the Wii U makes them
        PicturePacker &p = *new PicturePacker;
        p.begin(u.qualities[u.now] = tv.quality);
        u.readers[u.now].turned = true;
        u.readers[u.now].begin(p.head, p.head + p.headSize);
        delete &p;
    }
    int size;
    const u8 *data = tv.data(i, size);
    u.readers[u.now].planes(data, data + size, i / 2, i % 2 * PIECE_WIDTH, (i % 2 + 1) * PIECE_WIDTH, lights, blue, red);
    spent += u32((svcGetSystemTick() - from) / (SYSCLOCK_ARM11 / 1000000));
    tv.done(i);
    return true;
}
static bool drawSomeBelow(bool helps); // In main.cpp: a part of the GBA's picture
static void unpack(void *which) {
    Unpacker &u = *(Unpacker *)which;
    while (true) {
        LightEvent_Wait(&u.begin);
        if (closing) return;
        while (unpackPiece(u) || drawSomeBelow(true)) {}
    }
}
static bool startUnpacker(int core) {
    Unpacker &u = unpackers[core];
    if (u.thread) return true;
    s32 priority = 0x30;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    LightEvent_Init(&u.begin, RESET_ONESHOT);
    u.thread = threadCreate(unpack, &u, 0x4000, priority - 1, core, false);
    return u.thread;
}
static void lend(int percent) { // The system needs its core for the wireless too: with 80% only a few pictures a second arrived
    if (!percent) lent = 0;
    else if (R_SUCCEEDED(APT_SetAppCpuTimeLimit(percent)) && startUnpacker(1)) lent = percent;
}
static void countVblanks() { gspSetEventCallback(GSPGPU_EVENT_VBlank0, [](void *) { vblanks = vblanks + 1; }, nullptr, false); }
static bool startUnpackers() {
    for (u16 *&b : buffers) {
        if (!(b = (u16 *)linearAlloc(DEEP))) return false;
        memset(b, 0, DEEP);
        flush(b, DEEP);
    }
    if (!(lights = (u8 *)linearAlloc(PictureReader::LIGHTS + PictureReader::COLORS * 2))) return false;
    blue = lights + PictureReader::LIGHTS, red = blue + PictureReader::COLORS;
    chip.works = chip.open = R_SUCCEEDED(y2rInit());
    if (R_SUCCEEDED(cfguInit())) {
        CFGU_GetSystemModel(&model);
        cfguExit();
    }
    isNew = model == 2 || model == 4 || model == 5;
    osSetSpeedupEnable(true);
    // With a third core the system can keep its own for the wireless
    third = isNew && startUnpacker(2);
    if (!third) lend(30);
    drawing.start(); // It takes the next one for itself, so before that
    countVblanks();
    return true;
}
static void stopUnpackers() {
    closing = true;
    for (Unpacker &u : unpackers) {
        if (!u.thread) continue;
        LightEvent_Signal(&u.begin);
        threadJoin(u.thread, U64_MAX);
        threadFree(u.thread);
    }
    gspSetEventCallback(GSPGPU_EVENT_VBlank0, nullptr, nullptr, false);
    drawing.stop();
    if (chip.open) Y2RU_StopConversion(), y2rExit();
}

// --- Showing ---

static u16 *topScreen() { return (u16 *)gfxGetFramebuffer(GFX_TOP, GFX_LEFT, nullptr, nullptr); } // The one that isn't seen
static const u16 *shownTop = nullptr; // What's seen, or will be with the next frame
static void swapTop() {
    shownTop = topScreen();
    flush(topScreen(), 400 * 240 * 2);
    gfxScreenSwapBuffers(GFX_TOP, false);
    swappedAt = vblanks;
}
static bool topIsFree() { return vblanks != swappedAt && !gspIsPresentPending(GSP_SCREEN_TOP); } // The last swap came through, so the other buffer isn't seen any more
static void clearTop() {
    for (int i = 0; i < 2; i++) {
        while (!topIsFree()) gspWaitForVBlank();
        memset(topScreen(), 0, 400 * 240 * 2);
        swapTop();
    }
}
static void showNewest() {
    static u32 turn = 0;
    shownTop = buffers[newest];
    gspPresentBuffer(GSP_SCREEN_TOP, turn ^= 1, shownTop, shownTop, 240 * (deep[newest] ? 3 : 2), (deep[newest] ? GSP_BGR8_OES : GSP_RGB565_OES) | 0x140); // As the system's own does it: flat, in normal memory
    swappedAt = vblanks;
    seen[1] = seen[0], seen[0] = newest;
    next = freeBuffer();
    ready = false;
}
static void finishPicture() {
    newest = next;
    unpacking = false;
    ready = true;
}
static void showTvAgain() { // After something else was on the screen
    ready = !unpacking; // Else it's shown when it's done
}
// Without room for something it needs, all of it goes. For a moment it doesn't say that it draws, so the Wii U sends pictures and then all anew
static u32 fullAt = 0, fullTimes = 0;
static bool wantsPictures() { return drawing.full() || (fullTimes && vblanks - fullAt < 60u << std::min<u32>(fullTimes - 1, 4)); }
static void forgetTv() { // For a new network
    // The others may still be at it
    u32 some;
    tv.noDrawing();
    while (unpackPiece(unpackers[0]) || tv.busyWith()) tv.finished(some), svcSleepThread(500000);
    tv.restart();
    for (int i = 0; !colored() && i < 200; i++) svcSleepThread(500000);
    drawing.rest();
    if (prepared && drawing.works) drawing.start((u8 *)buffers[next]), drawing.rest(); // The next one's settings go on from this one's
    drawing.forget();
    into = -1, prepared = false;
    memset(lights, 0, PictureReader::LIGHTS);
    memset(blue, 128, PictureReader::COLORS * 2);
    memset(buffers[next], 0, WHOLE);
    flush(buffers[next], WHOLE);
    deep[next] = false;
    newest = next;
    ready = unpacking = false;
}

static void wakeOthers() {
    for (int i = 1; i < 3; i++)
        if (unpackers[i].thread && (i == 2 || lent)) LightEvent_Signal(&unpackers[i].begin);
}
static bool updateTv(bool visible) {
    // A little of the work at a time. Returns whether there's more
    static u32 last = 0, count = 0, from = 0;
    if (ready && visible && topIsFree()) showNewest();
    if (coloring) {
        if (!colored()) return false;
        finishPicture();
        if (visible && topIsFree()) showNewest();
    }
    if (into >= 0 && drawing.done()) {
        // If the last one still waits for the screen this takes its place, so it never gets behind
        newest = into, into = -1, ready = true;
        next = freeBuffer();
        if (visible && topIsFree()) showNewest();
    }
    if (prepared && into < 0) {
        prepared = false;
        if (drawing.works) into = freeBuffer(), deep[into] = true, drawing.start((u8 *)buffers[into]);
    }
    {
        // A drawing can be read while the last one is drawn, but a finished picture needs the place for the next one
        Locked l;
        if (tv.nextDraws() ? !prepared : (!ready || !visible) && into < 0 && !prepared)
            if (tv.begin()) last = spent, unpacking = true;
    }
    if (tv.waits()) wakeOthers();
    const bool more = unpackPiece(unpackers[0]);
    u32 fresh;
    bool finished;
    int size;
    const u8 *data;
    bool behind;
    {
        Locked l;
        data = tv.whole(size);
        behind = tv.behind();
    }
    const bool drawn = tv.quality >= DRAWS_FROM;
    if (data) {
        // Nobody writes there any more, so the network's thread can go on meanwhile
        prepared = drawing.works && drawing.prepare(data, size, !behind && !wantsPictures());
        if (drawing.full() && !prepared) drawing.forget(), fullAt = vblanks, fullTimes++;
        pieceTime = drawing.spent;
        Locked l;
        tv.allDone();
    }
    {
        Locked l;
        finished = tv.finished(fresh);
    }
    if (finished && drawn) {
        count += prepared; // Else there were only things for later, or it was given up
        unpacking = false;
    }
    else if (finished) {
        color();
        if (!coloring) finishPicture();
        count++;
        const u32 took = (spent - last) / 10;
        pieceTime = pieceTime ? (pieceTime * 15 + took) / 16 : took;
    }
    if (vblanks - from >= 60) from = vblanks, shownLately = count, count = 0;
    return more;
}
