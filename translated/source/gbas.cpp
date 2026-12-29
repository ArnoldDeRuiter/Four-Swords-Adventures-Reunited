// The four GBAs in the game's controller ports. Each has a thread, and runs as far as the game's own clock has come. Before the game
// asks one something, that GBA is brought exactly up to the clock, so it answers the same however the threads take turns
//
//   FOUR_SWORDS_BIOS       the GBA's BIOS. ../private/bios/gba_bios.bin without it
//   FOUR_SWORDS_GBAS=15    which are always plugged in, a bit each. Without it, a GBA is there once a device joins
//   FOUR_SWORDS_THREADS=0  runs them all on the game's thread, to compare
//   FOUR_SWORDS_SHOTS=dir  saves each GBA's screen there once a second
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "../../app/source/gba-link/key.h"
#include "../../companion/host.h"
#include "../../gba/src/core.h"
#include "../gcn-recomp/runtime/hw/pad.h"
#include "../gcn-recomp/runtime/platform.h"
#include "../gcn-recomp/runtime/runtime.h"

extern PadState g_pads[4]; // What the frontend read last

static const int TURN = 1024, FRAME = 280896; // The GBA's cycles
static const uint64_t TV_FRAME = 675675; // The game's clock: 40.5 MHz, at 59.94 frames a second. A GBA draws as often as the TV
static const int PARTS = 64; // A thread is woken for at least this part of a frame. The game's thread does what's less
static const uint32_t GBA_BLOCK = 0x804B9BA0, GBA_SIZE = 0x100, START_SENDING = 0x80075D94; // __GBA and __GBAX01, in the US release

static CompanionHost host;

class Gba {
public:
    void plug(int port_, const char *bios) {
        port = port_;
        begun = now_ticks();
        core = std::make_unique<Core>(bios, TURN);
        core->interpreter.skipFsaWait();
        if (threaded()) std::thread([this] { work(); }).detach();
    }
    // All of these are for the game's thread
    bool there() const { return core != nullptr; }
    void goOn(uint64_t until) { // Without waiting for it. Nothing may be asked before that time
        held = keys();
        if (!threaded()) return runTo(clock(until));
        {
            std::lock_guard<std::mutex> guard(wakeLock);
            if (clock(until) < allowed + FRAME / PARTS) return;
            allowed = clock(until);
        }
        wake.notify_one();
    }
    int ask(const uint8_t *sent, uint32_t size, uint8_t *reply) {
        std::lock_guard<std::mutex> guard(running);
        runTo(clock(now_ticks())); // What its thread hasn't done yet
        return answer(sent, size, reply);
    }

private:
    int port = 0, intoFrame = 0;
    uint64_t begun = 0, cycles = 0, allowed = 0;
    uint32_t frames = 0;
    std::atomic<uint32_t> held{ 0 };
    std::unique_ptr<Core> core;
    std::mutex running, wakeLock; // For the GBA itself, and for how far it may go
    std::condition_variable wake;

    static bool threaded() {
        static const char *const wanted = getenv("FOUR_SWORDS_THREADS");
        return !wanted || atoi(wanted);
    }
    uint64_t clock(uint64_t time) const { // In the GBA's cycles
        const uint64_t ticks = time - begun;
        return ticks / TV_FRAME * FRAME + ticks % TV_FRAME * FRAME / TV_FRAME;
    }
    void work() {
        plat_thread_role(ThreadRole::Device, "gba");
        for (uint64_t until = 0;;) {
            {
                std::unique_lock<std::mutex> guard(wakeLock);
                wake.wait(guard, [&] { return allowed > until; });
                until = allowed;
            }
            std::lock_guard<std::mutex> guard(running);
            runTo(until);
        }
    }
    void runTo(uint64_t until) {
        for (; cycles < until; cycles += TURN) {
            core->runTurn();
            for (int i = 0; i < TURN / 512; i++) host.sound(port, core->spu.sounding() ? core->spu.nextSample() : 0);
            if ((intoFrame += TURN) >= FRAME) intoFrame -= FRAME, endFrame();
        }
    }
    int answer(const uint8_t *sent, uint32_t size, uint8_t *reply) {
        const bool write = sent[0] == 0x15;
        if (write) memcpy(reply, sent + 1, std::min<uint32_t>(size - 1, 4));
        return core->gbaSerial.joyCommand(sent[0], reply);
    }
    void endFrame() {
        for (int k = 0; k < 10; k++) held >> k & 1 ? core->input.pressKey(k) : core->input.releaseKey(k);
        frames++;
        while (uint32_t *picture = core->gpu.takePicture()) {
            host.show(port, picture);
            save(picture);
            core->gpu.freePicture(picture);
        }
    }
    uint32_t keys() const {
        uint32_t held = host.buttons(port) & 0x3FF;
        const PadState pad = g_pads[port];
        if (!pad.connected) return held;
        static const uint16_t map[10] = { PAD_A, PAD_B, PAD_Z | PAD_X, PAD_START, PAD_RIGHT, PAD_LEFT, PAD_UP, PAD_DOWN, PAD_R, PAD_L | PAD_Y };
        for (int k = 0; k < 10; k++) held |= (pad.buttons & map[k]) ? 1u << k : 0;
        held |= pad.stick_x > 170 ? 16 : pad.stick_x < 86 ? 32 : 0;
        return held | (pad.stick_y > 170 ? 64 : pad.stick_y < 86 ? 128 : 0);
    }
    void save(const uint32_t *picture) const {
        static const char *const folder = getenv("FOUR_SWORDS_SHOTS");
        if (!folder || frames % 60) return;
        char path[300];
        snprintf(path, sizeof(path), "%s/gba%d-%05u.ppm", folder, port + 1, frames / 60);
        FILE *f = fopen(path, "wb");
        if (!f) return;
        fprintf(f, "P6 240 160 255\n");
        for (int y = 0; y < 160; y++)
            for (int x = 0; x < 240; x++) {
                const uint32_t c = picture[y * 256 + x];
                for (int shift : { 0, 5, 10 }) fputc((c >> shift & 31) << 3, f);
            }
        fclose(f);
    }
};
static Gba gbas[4];

static void allGoOn(uint64_t until) {
    for (Gba &g : gbas)
        if (g.there()) g.goOn(until);
}
static void runAll() {
    allGoOn(now_ticks());
    event_schedule_in(TV_FRAME / PARTS, runAll);
}

static bool begin() {
    if (host.open()) {
        for (int i = 0; i < 4; i++) host.seat(i, i);
        std::thread([] {
            while (true) host.round(), std::this_thread::sleep_for(std::chrono::microseconds(16683 / CompanionHost::PER_FRAME));
        }).detach();
    }
    else fprintf(stderr, "UDP port %d is in use, so no device can join\n", lan::PORT);
    event_schedule_in(TV_FRAME / PARTS, runAll);
    return true;
}

static int answer(int port, const uint8_t *sent, uint32_t size, uint8_t *reply) {
    static const bool begun = begin();
    static const char *const always = getenv("FOUR_SWORDS_GBAS"), *const file = getenv("FOUR_SWORDS_BIOS");
    static const uint32_t plugged = always ? atoi(always) : 0;
    static uint64_t seen[4];
    // A dropout doesn't pull the cable: the device has half a minute to return
    if (host.there(port)) seen[port] = now_ticks();
    if (!begun || !(plugged >> port & 1 || (seen[port] && now_ticks() - seen[port] < 30 * 60 * TV_FRAME))) return 0;
    if (!size) return 1;
    Gba &g = gbas[port];
    if (!g.there()) {
        const char *const bios = file ? file : FOUR_SWORDS_BIOS_FILE;
        try { g.plug(port, bios); }
        catch (BiosMissing) { fatal("There's no GBA BIOS of 16 KB at %s", bios); }
    }
    return g.ask(sent, size, reply);
}
static const bool installed = [] {
    for (int i = 0; i < 4; i++) si_set_device(i, answer);
    si_set_quiet_handler(allGoOn);
    return true;
}();

extern "C" void hle___GBAX02(CPU *c) {
    // The sound chip worked out the keys for sending a program to a GBA
    const uint32_t port = c->r[3], challenge = c->r[4], gba = GBA_BLOCK + port * GBA_SIZE, boot = gba + 0x40, keys = mem_r32(gba + 0xF8);
    uint8_t bytes[4];
    for (int i = 0; i < 4; i++) bytes[i] = mem_r8(challenge + i);
    uint32_t second;
    mem_w32(keys + 0x20, gbaKey(bytes, mem_r32(boot), mem_r32(boot + 4), mem_r32(boot + 12), &second));
    mem_w32(keys + 0x24, second);
    c->r[4] = 0;
    call_indirect(c, START_SENDING); // Goes on with the sending
}
