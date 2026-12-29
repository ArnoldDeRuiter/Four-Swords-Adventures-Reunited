// A console on the PC, for trying devices without the game: a test picture, or the real GBA emulator with a BIOS
//
//   four-swords-desk [--bios gba_bios.bin] [--lose 9]
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include "../host.h"
#include "../../gba/src/core.h"

static const int TURN = 1024, FRAME_CYCLES = 280896, PLAYERS = 4;
static const uint32_t FRAME = 16683; // Microseconds, as on the TV
static volatile sig_atomic_t stopping = 0;

class TestPicture {
public:
    const uint32_t *next(int player, uint32_t keys) {
        static const uint32_t COLORS[PLAYERS] = { 0x1EA3, 0x14DF, 0x6D45, 0x521C }; // Green, red, blue and purple: red is lowest
        n++;
        x = std::min(224, std::max(0, x + int(keys >> 4 & 1) - int(keys >> 5 & 1)));
        y = std::min(108, std::max(0, y + int(keys >> 7 & 1) - int(keys >> 6 & 1)));
        for (int v = 0; v < 160; v++)
            for (int h = 0; h < 240; h++) {
                uint32_t c = (h / 8 + v / 8) & 1 ? 0x2108 : 0x18C6;
                if (v >= 128) { // The ten buttons, lit while they're held
                    const int k = h / 24;
                    const bool edge = h % 24 < 2 || h % 24 > 21 || v < 132 || v > 155;
                    c = edge ? 0 : keys >> k & 1 ? 0x7FFF : 0x294A;
                }
                else if (h >= x && h < x + 16 && v >= y && v < y + 16) c = COLORS[player];
                else if (v < 4 && h < int(n * 2 % 240)) c = COLORS[player];
                dots[v * 256 + h] = c;
            }
        return dots;
    }
    int sample(uint32_t keys) { // A tone while A is held
        phase += keys & 1 ? 440.0 / 32768 : 0;
        return keys & 1 ? int(std::sin(phase * 2 * M_PI) * 120) : 0;
    }

private:
    uint32_t dots[160 * 256] = {}, n = 0;
    int x = 112, y = 56;
    double phase = 0;
};

class Gba {
public:
    Gba(int player, const char *bios): player(player) {
        if (bios) core = std::make_unique<Core>(bios, TURN);
    }
    void frame(CompanionHost &host) {
        uint32_t keys = 0;
        for (int i = 0; i < lan::PLACES; i++)
            if (i == player) keys = host.buttons(i);
        if (!core) {
            for (int i = 0; i < 548; i++) host.sound(player, test.sample(keys));
            return host.show(player, test.next(player, keys));
        }
        for (int k = 0; k < 10; k++) keys >> k & 1 ? core->input.pressKey(k) : core->input.releaseKey(k);
        for (; cycles < FRAME_CYCLES; cycles += TURN) {
            core->runTurn();
            for (int i = 0; i < TURN / 512; i++) host.sound(player, core->spu.sounding() ? core->spu.nextSample() : 0);
        }
        cycles -= FRAME_CYCLES;
        while (uint32_t *picture = core->gpu.takePicture()) {
            host.show(player, picture);
            core->gpu.freePicture(picture);
        }
    }

private:
    const int player;
    int cycles = 0;
    std::unique_ptr<Core> core;
    TestPicture test;
};

int main(int count, char **words) {
    const char *bios = nullptr;
    static CompanionHost host;
    for (int i = 1; i < count; i++) {
        const std::string word = words[i];
        if (word == "--bios" && i + 1 < count) bios = words[++i];
        else if (word == "--lose" && i + 1 < count) host.net.loseEvery = atoi(words[++i]);
        else return fprintf(stderr, "four-swords-desk [--bios gba_bios.bin] [--lose 9]\n"), 2;
    }
    std::unique_ptr<Gba> gbas[PLAYERS];
    try {
        for (int i = 0; i < PLAYERS; i++) gbas[i] = std::make_unique<Gba>(i, bios);
    }
    catch (BiosMissing) {
        return fprintf(stderr, "There's no GBA BIOS of 16 KB at %s\n", bios), 1;
    }
    if (!host.open()) return fprintf(stderr, "UDP port %d is in use\n", lan::PORT), 1;
    for (int i = 0; i < PLAYERS; i++) host.seat(i, i);
    signal(SIGINT, [](int) { stopping = 1; });
    signal(SIGTERM, [](int) { stopping = 1; });
    printf("Waiting for devices on UDP port %d\n", lan::PORT);
    fflush(stdout);

    bool was[PLAYERS] = {};
    uint32_t next = lan::microseconds(), keys[PLAYERS] = {};
    for (uint32_t turn = 0; !stopping; turn++) {
        if (turn % CompanionHost::PER_FRAME == 0)
            for (auto &g : gbas) g->frame(host);
        host.round();
        for (int i = 0; i < PLAYERS; i++) {
            if (host.there(i) != was[i]) printf("Player %d %s\n", i + 1, (was[i] = host.there(i)) ? "joined" : "left"), fflush(stdout);
            if (host.buttons(i) != keys[i]) printf("Player %d holds %08X\n", i + 1, (unsigned)(keys[i] = host.buttons(i))), fflush(stdout);
        }
        next += FRAME / CompanionHost::PER_FRAME;
        const int32_t left = next - lan::microseconds();
        if (left > 0) usleep(left);
        else if (left < -50000) next = lan::microseconds();
    }
    return 0;
}
