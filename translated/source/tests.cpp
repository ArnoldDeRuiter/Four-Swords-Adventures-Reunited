// For tests: does things to the game at some of its frames. As the Wii U version's test-script.cpp
//
//   FOUR_SWORDS_STAGE=2500:1:1       starts level 1-1
//   FOUR_SWORDS_ROOM=2:0           where that begins: a column and a row of the level's map
//   FOUR_SWORDS_PLACE=2@3000:80:120  puts player 2 there in the room. More of them with commas between
//   FOUR_SWORDS_HURT=2@3100          takes a quarter of a heart from player 2, for the rumble
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "../gcn-recomp/runtime/runtime.h"
#include "game-hooks.h"
#include "gbas.h"

static const uint32_t START_STAGE = 0x8013665C, STAGE_OWNER = 0x8053AAF8, PLAYER_POSITION = 0x8023E724, LINKS = 0x8053AC90;

struct Action {
    enum Kind { STAGE, PLACE, HURT } kind;
    uint32_t frame;
    int first, x, y;
};
static std::vector<Action> read() {
    std::vector<Action> all;
    Action a = {};
    if (const char *s = getenv("FOUR_SWORDS_STAGE"))
        if (sscanf(s, "%u:%d:%d", &a.frame, &a.x, &a.y) == 3) all.push_back(a);
    for (Action::Kind kind : { Action::PLACE, Action::HURT }) {
        const char *s = getenv(kind == Action::PLACE ? "FOUR_SWORDS_PLACE" : "FOUR_SWORDS_HURT");
        a = { kind };
        for (; s && *s; s = strchr(s, ',') ? strchr(s, ',') + 1 : nullptr)
            if (sscanf(s, "%d@%u:%d:%d", &a.first, &a.frame, &a.x, &a.y) >= 2) all.push_back(a);
    }
    return all;
}

static uint32_t call(uint32_t address, uint32_t a, uint32_t b = 0, uint32_t c = 0) { // Leaves the thread's registers as they were
    CPU *const cpu = cpu_current();
    if (!cpu) return 0;
    static CPU before;
    memcpy(&before, cpu, sizeof(CPU));
    cpu->r[1] -= 0x100;
    cpu->r[3] = a, cpu->r[4] = b, cpu->r[5] = c;
    call_indirect(cpu, address);
    const uint32_t result = cpu->r[3];
    memcpy(cpu, &before, sizeof(CPU));
    return result;
}
static void act(const Action &a) {
    if (a.kind == Action::STAGE) {
        fprintf(stderr, "[tests] frame %u: stage %d-%d\n", a.frame, a.x, a.y);
        call(START_STAGE, mem_r32(STAGE_OWNER), a.x, a.y);
        return;
    }
    const uint32_t list = mem_r32(LINKS), link = list ? mem_r32(list + a.first * 4) : 0;
    if (!link) return;
    if (a.kind == Action::HURT) return mem_w32(link + 0xBFC, mem_r32(link + 0xBFC) - 1);
    const uint32_t at = call(PLAYER_POSITION, a.first - 1);
    if (at < 0x80000000) return;
    float was[2];
    for (int i = 0; i < 2; i++) {
        const uint32_t bits = mem_r32(at + i * 4);
        memcpy(&was[i], &bits, 4);
    }
    fprintf(stderr, "[tests] frame %u: player %d from %.0f %.0f to %d %d in its room\n", a.frame, a.first, was[0], was[1], a.x, a.y);
    const uint32_t oldX = mem_r32(at), oldY = mem_r32(at + 4);
    const float x = floorf(was[0] / 512) * 512 + a.x, y = floorf(was[1] / 384) * 384 + a.y; // The size of a room
    uint32_t newX, newY;
    memcpy(&newX, &x, 4), memcpy(&newY, &y, 4);
    // Its object, which begins 8 bytes before, has the same position in many places
    for (uint32_t p = at - 8; p < at + 0x18C0; p += 4)
        if (mem_r32(p) == oldX && mem_r32(p + 4) == oldY) mem_w32(p, newX), mem_w32(p + 4, newY);
}

static void chooseRoom() {
    // A level's list of rooms is a text in its archive that begins like "map011,2,6,", with the column and row of the first room
    static const char *const wanted = getenv("FOUR_SWORDS_ROOM");
    if (!wanted || strlen(wanted) < 3) return;
    for (uint8_t *p = g_mem, *end = p + 0x1800000; p < end; p += 32)
        if (!memcmp(p, "map", 3) && p[6] == ',' && p[8] == ',' && p[10] == ',') p[7] = wanted[0], p[9] = wanted[2];
}

void runTests() {
    chooseRoom();
    static std::vector<Action> all = read();
    for (Action &a : all)
        if (a.frame && gameFrames >= a.frame) act(a), a.frame = 0;
    static const bool log = getenv("FOUR_SWORDS_LOG");
    static bool used[4];
    for (int i = 0; log && i < 4; i++)
        if (gbaInUse(i) != used[i]) used[i] = !used[i], fprintf(stderr, "[tests] frame %u: GBA %d is %s\n", gameFrames.load(), i + 1, used[i] ? "in use" : "waiting");
}
