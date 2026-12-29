#include "drawn-packer.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <mutex>
#include <coreinit/event.h>
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include "commands.h"
#include "drawn-maker.h"
#include "log.h"
#include "system.h"
#include "textures.h"

DrawnStats drawnStats;

// The game's thread offers pictures, ours makes a package of each, and the network's sends those. While one is made the next is already accepted, as
// else each that took a little long cost a whole picture: on 2026-12-27 a 3DS showed all that were made, but in large rooms only 41 to 53 a second were
struct Offer {
    Gx state;
    uint8_t *commands;
    uint32_t size, round, frame, writes;
    bool only;
    OSTime at;
};
struct Result {
    DrawnMaker::Made made;
    const Packed *package;
    const char *trouble;
    uint32_t ticket, round;
    bool only;
};
static const int OFFERS = 2, RESULTS = 4;
static Offer *offers = nullptr;
static Result results[RESULTS];
static std::atomic<uint32_t> offered{ 0 }, finished{ 0 }, over{ 0 }; // So far; over: sent or thrown away. Only the game's thread, ours, and the network's count these up
static uint32_t fetched = 0, held = 0; // For the network's thread: results it looked at, and the ticket of the one it has yet to send
enum Want { NOTHING, THINGS, DRAWINGS };
static std::atomic<int> want{ NOTHING };
static std::atomic<uint32_t> every{ 1 }, current{ 0 }, forgets{ 0 }; // Current: what was offered in an earlier round isn't sent any more
// Packages are made before it's known under which number they go out, so they have tickets until then
static const uint32_t TICKETS = 32, WAITS = 0, DROPPED = ~0u;
static std::atomic<uint32_t> numbers[TICKETS];

static std::atomic<bool> stopping{ false }, waves{ true };
static OSThread *thread = nullptr;
static OSEvent begin;
static const uint32_t MOST_COMMANDS = 0x80000;
static DrawnMaker *maker = nullptr;
static Packed *packed = nullptr;
static const int PLACES = AT_ONCE + 4; // Two may wait, and one is made meanwhile
static std::mutex lock;
static TvSender::AllFates fates; // With the lock
static uint32_t numbersThen[TICKETS]; // With the lock: the numbers when those were asked for. One that came later isn't in them, which would look as if it was lost
static char troubles[400] = "";

// Writes down each kind of thing that the 3DS can't draw, once: as the game's chip has it, so that it can be added
static void tell(const char *why, Gx &g, int corners) {
    static uint32_t told[16];
    static int count = 0;
    char line[320];
    const int stages = (g.bp[0] >> 10 & 15) + 1;
    int n = snprintf(line, sizeof(line), "alpha %06x blend %03x depth %02x indirect %d", unsigned(g.bp[0xF3] & 0xFFFFFF), unsigned(g.bp[0x41] & 0xFFF), unsigned(g.bp[0x40] & 31), int(g.bp[0] >> 16 & 7));
    for (int s = 0; s < stages && n < 280; s++) {
        const uint32_t order = g.bp[0x28 + s / 2] >> (s & 1 ? 12 : 0) & 0x3FF;
        n += snprintf(line + n, sizeof(line) - n, "; %06x %06x", unsigned(g.bp[0xC0 + s * 2] & 0xFFFFFF), unsigned(g.bp[0xC1 + s * 2] & 0xFFFFFF));
        if (!(order & 64)) continue;
        const GxFront::Texture t = GxFront::texture(g, order & 7);
        n += snprintf(line + n, sizeof(line) - n, " %dx%d as %d", int(t.w), int(t.h), int(t.format));
    }
    uint32_t hash = 2166136261u;
    for (const char *p : { why, (const char *)line }) for (; *p; p++) hash = (hash ^ uint8_t(*p)) * 16777619u;
    if (count == 16 || std::find(told, told + count, hash) != told + count) return;
    told[count++] = hash;
    note("  3DS can't draw: %s (%d corners; %s)", why, corners, line);
}

static void makeOne(const Offer &o, Result &r) {
    static uint32_t into = 0, ticket = 0, forgotten = 0;
    static TvSender::AllFates known;
    static uint32_t knownNumbers[TICKETS];
    r = { DrawnMaker::NOT, nullptr, nullptr, 0, o.round, o.only };
    const OSTime from = OSGetTime();
    // The game may write over what it's drawn from two pictures later
    if (o.round != current || OSTicksToMicroseconds(from - o.at) > 14000) return;
    if (forgotten != forgets) forgotten = forgets, maker->forget();
    {
        std::lock_guard<std::mutex> guard(lock);
        known = fates;
        memcpy(knownNumbers, numbersThen, sizeof(knownNumbers));
    }
    Gx &g = const_cast<Gx &>(o.state);
    g.apart = true;
    g.endFrame = false;
    g.renewVersions();
    maker->drawnAt = o.writes, maker->knowsWaves = waves;
    const uint32_t loads = maker->loading;
    static uint32_t failures = 0; // Looking for all that can't be drawn takes longer than giving up at the first, so it's only done now and then
    maker->found = failures % 30 == 1 ? tell : nullptr;
    r.made = maker->make(g, [&] { g.run(o.commands, o.commands + o.size); }, [](uint32_t t) {
        const uint32_t n = numbers[t % TICKETS];
        const TvSender::Fate f = n == DROPPED ? TvSender::GONE : n == WAITS || n != knownNumbers[t % TICKETS] ? TvSender::GOING : known.of(n);
        return f == TvSender::GOING ? DrawnMaker::ON_ITS_WAY : f == TvSender::ARRIVED ? DrawnMaker::ARRIVED : DrawnMaker::LOST;
    }, packed[into], o.only);
    r.trouble = maker->trouble;
    if (r.made != DrawnMaker::NOT && !(r.made == DrawnMaker::DRAWING && o.only)) {
        r.package = &packed[into], into = (into + 1) % PLACES;
        r.ticket = ++ticket;
        numbers[ticket % TICKETS] = WAITS;
        maker->sent(ticket);
    }
    const uint32_t took = uint32_t(OSTicksToMicroseconds(OSGetTime() - from));
    drawnStats.microseconds += took, drawnStats.most = std::max(drawnStats.most, took), drawnStats.late += took > 16000;
    drawnStats.textures = maker->textures, drawnStats.meshes = maker->meshes, drawnStats.squeezed = maker->squeezed;
    drawnStats.shimmers = maker->shimmers;
    drawnStats.overwrites = maker->overwrites;
    drawnStats.loads += maker->loading - loads;
    if (maker->trouble) {
        failures++, drawnStats.cant++, drawnStats.why = maker->trouble;
        int n = 0;
        for (const auto &t : maker->troubles)
            if (n < int(sizeof(troubles)) - 1) n += snprintf(troubles + n, sizeof(troubles) - n, "%s%s %u times", n ? ", " : "", t.first, (unsigned)t.second);
    }
    else if (r.made == DrawnMaker::DRAWING && !o.only) drawnStats.drawings++, drawnStats.bytes += maker->bytes;
}
static int work(int, void *) {
    while (true) {
        OSWaitEvent(&begin);
        while (!stopping && finished != offered) {
            const uint32_t n = finished;
            makeOne(offers[n % OFFERS], results[n % RESULTS]);
            finished = n + 1;
        }
        if (stopping) return 0;
    }
}
static bool start() { // Only once a 3DS wants to draw
    static bool tried = false;
    if (tried) return thread;
    tried = true;
    static const int STACK = 0x20000;
    offers = new Offer[OFFERS], packed = (Packed *)calloc(PLACES, sizeof(Packed));
    uint8_t *const stack = (uint8_t *)memalign(16, STACK);
    OSThread *const t = (OSThread *)memalign(16, sizeof(OSThread));
    bool all = packed && stack && t;
    for (int i = 0; i < OFFERS; i++) all &= (offers[i].commands = (uint8_t *)memalign(64, MOST_COMMANDS)) != nullptr;
    if (!all) return false;
    maker = new DrawnMaker;
    maker->unchanged = [](const void *from, uint32_t size, uint32_t since) { return !writtenSince(from, size, since); };
    maker->writes = [] { return writeCount; };
    OSInitEvent(&begin, FALSE, OS_EVENT_MODE_AUTO);
    memset(t, 0, sizeof(OSThread));
    // After the GBAs and the movies, as the finished pictures' packers
    OSCreateThread(t, work, 0, nullptr, stack + STACK, STACK, 19, OS_THREAD_ATTRIB_AFFINITY_CPU0 | OS_THREAD_ATTRIB_AFFINITY_CPU2);
    OSResumeThread(t);
    thread = t;
    return true;
}

void offerDrawing(const Gx &from, const uint8_t *all, uint32_t bytes) {
    static uint32_t last = 0;
    const int wanted = want;
    if (wanted == NOTHING || graphicsFrames - last < every || bytes > MOST_COMMANDS) return;
    if (offered - over >= (wanted == DRAWINGS ? OFFERS : 1)) { // Not more, or they'd be old when they arrive
        drawnStats.missed += wanted == DRAWINGS;
        return;
    }
    last = graphicsFrames - last < every * 2 ? last + every : graphicsFrames; // In step, as with the small pictures
    const OSTime begun = OSGetTime();
    Offer &o = offers[offered % OFFERS];
    memcpy((void *)&o.state, &from, sizeof(Gx));
    memcpy(o.commands, all, o.size = bytes);
    o.only = wanted == THINGS, o.round = current, o.at = begun, o.frame = graphicsFrames, o.writes = writeCount;
    if (o.only) want = NOTHING; // One for each time it's asked
    offered++;
    OSSignalEvent(&begin);
    drawnStats.copied += uint32_t(OSTicksToMicroseconds(OSGetTime() - begun));
}
void textureChanged(const uint8_t *from, uint32_t size) {
    if (!thread) return;
    static uint32_t frame = 0, copied = 0; // Bytes in this picture. A new room has far more than there's time for, and what's new there seldom changes at once
    if (frame != graphicsFrames) frame = graphicsFrames, copied = 0;
    const bool copy = size <= 0x10000 && copied + size <= 0x40000;
    if (copy) copied += size;
    maker->changedTo(from, size, writeCount, copy);
}
void groundAt(const uint8_t *table, uint32_t size, bool moves) {
    if (thread) maker->changedTo(table, size, writeCount, moves);
}
uint32_t oldestRead() {
    const uint32_t n = finished; // If it's done meanwhile, it's only kept a little longer
    return n == offered ? graphicsFrames : offers[n % OFFERS].frame;
}

void packDrawing(const TvSender::AllFates &f, bool only, int n) {
    if (!start()) return;
    {
        std::lock_guard<std::mutex> guard(lock);
        fates = f;
        for (uint32_t i = 0; i < TICKETS; i++) numbersThen[i] = numbers[i];
    }
    if (only && offered != over) return;
    every = n;
    want = only ? THINGS : DRAWINGS;
}
static void put(uint32_t number) { // What became of the one that waited
    if (!held) return;
    numbers[held % TICKETS] = number, held = 0;
    over++;
}
Drawn3ds packedDrawing(const Packed *&p) {
    p = nullptr;
    if (held || fetched == finished) return Drawn3ds::NOTHING;
    const Result r = results[fetched++ % RESULTS];
    held = r.ticket;
    if (r.round != current) return r.package ? put(DROPPED) : void(over++), Drawn3ds::NOTHING;
    if (r.package) return p = r.package, r.made == DrawnMaker::DRAWING ? Drawn3ds::DRAWING : Drawn3ds::THINGS;
    over++;
    if (r.made == DrawnMaker::DRAWING) return Drawn3ds::READY;
    return r.trouble ? Drawn3ds::CANT : Drawn3ds::WAITS;
}
void drawingsHaveWaves(bool all) { waves = all; }
void drawingSent(uint32_t number) { put(number); }
void dropDrawings() {
    want = NOTHING;
    current++;
    put(DROPPED);
}
void forgetDrawings() { dropDrawings(), forgets++; }
const char *drawnTroubles() { return troubles; }

void stopDrawnPacker() {
    stopping = true;
    if (!thread) return;
    OSSignalEvent(&begin);
    waitForEnd(thread, "the drawing for the 3DS");
}
