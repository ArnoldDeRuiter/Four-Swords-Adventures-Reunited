#include "tv-packer.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <malloc.h>
#include <coreinit/event.h>
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include "log.h"
#include "small-picture.h"
#include "../../../handheld/packer.h"
#include "../../../handheld/tv.h"

TvPackerStats tvPackerStats;

static PicturePacker packer;
static Packed packed[3]; // Two are sent while the next is packed
static int into = 0, quality = 0;
static const uint8_t *picture = nullptr;
// The dots that each piece was packed from. Comparing with the last picture itself went wrong: what came into memory only after it was
// looked at was never sent
alignas(64) static uint8_t packedDots[SMALL_HEIGHT * SMALL_LINE];
static bool all = false; // Nothing to compare with yet
static uint32_t wanted = 0;
static std::atomic<int> nextPiece{ PIECES }, finished{ PIECES };
static std::atomic<bool> stopping{ false };
static bool busy = false;
static OSTime began;
static std::atomic<uint32_t> ended{ 0 };

static struct Worker {
    OSThread *thread;
    OSEvent begin;
    uint8_t room[PicturePacker::MOST_IN_ROW];
} workers[2];

static bool same(const uint8_t *a, const uint8_t *b) {
    for (int y = 0; y < 16; y++, a += SMALL_LINE, b += SMALL_LINE)
        if (memcmp(a, b, PIECE_WIDTH * 4)) return false;
    return true;
}
static int work(int, void *which) {
    Worker &w = *(Worker *)which;
    while (true) {
        OSWaitEvent(&w.begin);
        if (stopping) return 0;
        for (int i; (i = nextPiece++) < PIECES;) {
            const int start = i / 2 * 16 * SMALL_LINE + i % 2 * PIECE_WIDTH * 4;
            Packed &p = packed[into];
            p.sizes[i] = 0;
            if (all || (wanted >> i & 1) || !same(picture + start, packedDots + start)) {
                for (int y = 0; y < 16; y++) memcpy(packedDots + start + y * SMALL_LINE, picture + start + y * SMALL_LINE, PIECE_WIDTH * 4);
                const int size = packer.piece(picture + start, SMALL_LINE, PIECE_WIDTH, w.room, MOST_IN_PIECE,
                    (i % 2 ? packer.RIGHT : packer.LEFT) | (i < 2 ? packer.ABOVE : 0) | (i >= PIECES - 2 ? packer.BELOW : 0));
                memcpy(p.data[i], w.room, size);
                p.sizes[i] = size;
            }
            ended = uint32_t(OSTicksToMicroseconds(OSGetTime() - began));
            finished++;
        }
    }
}

static void startWorkers() { // Only once a 3DS shows the TV's picture
    static const int STACK = 0x10000;
    packer.sharp = 5; // As clear as it gets without looking rough
    packer.color = 295; // 15% stronger
    for (int i = 0; i < 2; i++) {
        Worker &w = workers[i];
        OSInitEvent(&w.begin, FALSE, OS_EVENT_MODE_AUTO);
        w.thread = (OSThread *)memalign(16, sizeof(OSThread));
        memset(w.thread, 0, sizeof(OSThread));
        // After the GBAs and the movies
        OSCreateThread(w.thread, work, 1, (char *)&w, (uint8_t *)memalign(16, STACK) + STACK, STACK, 19,
            i ? OS_THREAD_ATTRIB_AFFINITY_CPU2 : OS_THREAD_ATTRIB_AFFINITY_CPU0);
        OSResumeThread(w.thread);
    }
}
void packPicture(uint32_t missing, int q) {
    if (busy) return;
    const uint8_t *newest = newestSmall();
    if (!newest) return;
    if (!workers[0].thread) startWorkers();
    all = false;
    if (q != quality) packer.begin(quality = q), all = true; // A 3DS can't use pieces of both kinds
    picture = newest;
    wanted = missing;
    busy = true;
    began = OSGetTime();
    packed[into].quality = q;
    finished = 0;
    nextPiece = 0;
    for (Worker &w : workers) OSSignalEvent(&w.begin);
}
const Packed *packedPicture() {
    if (!busy || finished != PIECES) return nullptr;
    busy = false;
    Packed &p = packed[into];
    p.pieces = 0;
    for (int i = 0; i < PIECES; i++)
        if (p.sizes[i]) p.pieces |= 1u << i, tvPackerStats.pieces++;
    tvPackerStats.pictures++;
    tvPackerStats.microseconds += ended;
    tvPackerStats.most = std::max<uint32_t>(tvPackerStats.most, ended);
    if (!p.pieces) return nullptr; // Nothing moved
    into = (into + 1) % 3;
    return &p;
}
void forgetPicture() { quality = 0; }

void stopTvPacker() {
    stopping = true;
    for (Worker &w : workers)
        if (w.thread) {
            OSSignalEvent(&w.begin);
            waitForEnd(w.thread, "packing for the 3DS");
        }
}
