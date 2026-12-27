// The TV's picture on the upper screen. It's unpacked in the main thread, between everything else, and on the processor's other cores
#pragma once
#include <3ds.h>
#include <algorithm>
#include <cstring>
#include "packer.h"
#include "picture.h"
#include "tv.h"

static TvReceiver tv;
static LightLock receiving; // For what the network's thread shares with the main one: this, the GBA's tiles and the sound
struct Locked {
    Locked() { LightLock_Lock(&receiving); }
    ~Locked() { LightLock_Unlock(&receiving); }
};
static bool isNew = false, third = false; // A New 3DS, with a faster processor and a third core, and whether we got that one
static u8 model = 0; // As the system numbers them
static int lent = 0; // How much of the system's own core we get, in percent
static u32 shownLately = 0, pieceTime = 0; // Pictures in the last second, and the average time for one's pieces, in 10 us

// Three pictures take turns, so there's always one to unpack into: with two, one is seen and the other may still wait for the screen.
// The screen's own two are for everything else
static const int BUFFERS = 3, WHOLE = 400 * 240 * 2;
static u16 *buffers[BUFFERS];
static Pieces<BUFFERS> pieces;
static int next = 0, newest = 0; // Where it's unpacked, and the last whole one
static volatile u32 vblanks = 0;
static u32 swappedAt = 0;
static bool ready = false; // The newest one hasn't been on the screen
static bool unpacking = false; // One has begun
static u16 *middle(int buffer) { return buffers[buffer] + 40 * 240; } // The picture is 320 of the screen's 400 wide

static void flush(const void *from, u32 size) {
    // For the screens and the sound. Asking the kernel is quicker than asking the graphics service, which shares its core with the wireless
    if (R_FAILED(svcFlushProcessDataCache(CUR_PROCESS_HANDLE, (u32)from, size))) GSPGPU_FlushDataCache(from, size);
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
        u.readers[u.now].begin(p.head, p.head + p.headSize);
        delete &p;
    }
    int size;
    const u8 *data = tv.data(i, size);
    u.readers[u.now].piece(data, data + size, i / 2, i % 2 * PIECE_WIDTH, (i % 2 + 1) * PIECE_WIDTH, middle(next));
    spent += u32((svcGetSystemTick() - from) / (SYSCLOCK_ARM11 / 1000000));
    tv.done(i);
    return true;
}
static void unpack(void *which) {
    Unpacker &u = *(Unpacker *)which;
    while (true) {
        LightEvent_Wait(&u.begin);
        if (closing) return;
        while (unpackPiece(u)) {}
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
static bool startUnpackers() {
    for (u16 *&b : buffers) {
        if (!(b = (u16 *)linearAlloc(WHOLE))) return false;
        memset(b, 0, WHOLE);
        flush(b, WHOLE);
    }
    if (R_SUCCEEDED(cfguInit())) {
        CFGU_GetSystemModel(&model);
        cfguExit();
    }
    isNew = model == 2 || model == 4 || model == 5;
    osSetSpeedupEnable(true);
    // With a third core the system can keep its own for the wireless
    third = isNew && startUnpacker(2);
    if (!third) lend(30);
    gspSetEventCallback(GSPGPU_EVENT_VBlank0, [](void *) { vblanks = vblanks + 1; }, nullptr, false);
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
    flush(middle(newest), 320 * 240 * 2);
    gspPresentBuffer(GSP_SCREEN_TOP, turn ^= 1, shownTop, shownTop, 240 * 2, GSP_RGB565_OES | 0x140); // As the system's own does it: flat, in normal memory
    swappedAt = vblanks;
    next = (newest + 1) % BUFFERS; // The one before the last is out of sight, as this waited for the last to come through
    ready = false;
}
static void finishPicture(u32 fresh) { // What didn't change comes from the last one
    pieces.drew(next, fresh);
    const u32 old = pieces.older(next, newest);
    for (int i = 0; i < PIECES; i++) {
        if (!(old >> i & 1)) continue;
        copyPiece(middle(next), middle(newest), i);
        pieces.is[next][i] = pieces.is[newest][i];
    }
    newest = next;
    unpacking = false;
    ready = true;
}
static void showTvAgain() { // After something else was on the screen
    ready = !unpacking; // Else it's shown when it's done
}
static void forgetTv() { // For a new network
    // The others may still be at it
    u32 some;
    while (unpackPiece(unpackers[0]) || tv.busyWith()) tv.finished(some), svcSleepThread(500000);
    tv.restart();
    memset(middle(next), 0, 320 * 240 * 2);
    pieces.drew(next, ALL_PIECES);
    newest = next;
    ready = unpacking = false;
}

static bool updateTv(bool visible) {
    // A little of the work at a time. Returns whether there's more
    static u32 last = 0, count = 0, from = 0;
    if (ready && visible && topIsFree()) showNewest();
    if (!ready || !visible) {
        Locked l;
        if (tv.begin()) last = spent, unpacking = true;
    }
    if (tv.waits())
        for (int i = 1; i < 3; i++)
            if (unpackers[i].thread && (i == 2 || lent)) LightEvent_Signal(&unpackers[i].begin);
    const bool more = unpackPiece(unpackers[0]);
    u32 fresh;
    bool finished;
    {
        Locked l;
        finished = tv.finished(fresh);
    }
    if (finished) {
        finishPicture(fresh);
        count++;
        const u32 took = (spent - last) / 10;
        pieceTime = pieceTime ? (pieceTime * 15 + took) / 16 : took;
    }
    if (vblanks - from >= 60) from = vblanks, shownLately = count, count = 0;
    return more;
}
