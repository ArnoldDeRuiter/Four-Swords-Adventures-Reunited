#include "game-hooks.h"
#include "../gcn-recomp/runtime/gx/gx.h"
#include "../gcn-recomp/runtime/gx/render.h"
#include "../gcn-recomp/runtime/runtime.h"
#include "gbas.h"

// Where things are in the US release. As app/source/system/game-names.h has them
static const uint32_t CONTROLLER_OF = 0x8008E328, AFTER_ASKING_FOR_FORMATION = 0x8024AF2C, PLAYERS = 0x8053AC90, SETTINGS = 0x80529DEC, RUMBLE_SETTING = 0x246;

std::atomic<uint32_t> formationsWanted[4], gameFrames{ 0 }, gameShakeCount{ 0 }, hitCount[4];
std::atomic<bool> gameShakes{ false };
std::atomic<int> hitLength[4];

extern "C" void hle_fn_8030A308__12cls_804AA8C8Fl(CPU *c) {
    // Whether this player has a GBA. The game asks that before it lets the C-Stick choose a formation, as whoever has a GBA has none.
    // There it hears that they have a GameCube controller instead, with the C-Stick pushed, and all its other rules for that go on
    const uint32_t pads = c->r[3], port = c->r[4], GBA = 0x40000;
    c->r[3] = 0;
    if (port > 3) return;
    const bool has = mem_r32(pads + 0xC4 + port * 4) == GBA && !mem_r8(pads + 0xD4 + port) && mem_r8(pads + 0xD8 + port) == 1;
    const uint32_t to = formationsWanted[port], back = c->lr;
    c->r[3] = has;
    if (!has || !to || back != AFTER_ASKING_FOR_FORMATION) return;
    c->r[3] = port;
    call_indirect(c, CONTROLLER_OF);
    c->lr = back;
    const uint32_t controller = c->r[3];
    c->r[3] = !controller;
    if (!controller) return;
    mem_w32(controller + 0x60, 0x3F800000); // How far the C-Stick is pushed, 1, and where: a whole turn is 65536, and down is 0
    mem_w16(controller + 0x64, to & FORMATION_UP ? 0x8000 : to & FORMATION_LEFT ? 0xC000 : to & FORMATION_RIGHT ? 0x4000 : 0);
}

extern "C" void hle_fn_8030A2E4__12cls_804AA8C8Fl(CPU *c) {
    // Whether this player's GBA is still there. The game doubts that after 3 steps in which it was busy, and then leaves out a whole step
    // to ask for it, with anything drawn for one step only gone from the picture. On a slow machine a GBA can be busy for that long
    static uint32_t seen[4];
    static bool ever[4];
    const uint32_t pads = c->r[3], port = c->r[4];
    c->r[3] = 0;
    if (port > 3) return;
    c->r[3] = mem_r8(pads + 0xDC + port) < 3;
    if (c->r[3]) seen[port] = gameFrames, ever[port] = true;
    else if (ever[port] && gbaPlugged(port) && gameFrames - seen[port] < 60) c->r[3] = 1;
}

extern "C" void hle_PADControlMotor(CPU *c) {
    const uint32_t START = 1;
    if (c->r[3]) return;
    const bool on = c->r[4] == START;
    if (on && !gameShakes) gameShakeCount++;
    gameShakes = on;
}

void runTests(); // tests.cpp

static void lookForHits(uint32_t) {
    struct Seen {
        uint32_t link;
        int hearts;
    };
    static Seen before[4];
    gameFrames++;
    runTests();
    const uint32_t list = mem_r32(PLAYERS);
    const bool allowed = mem_r8(SETTINGS + RUMBLE_SETTING);
    for (int i = 0; i < 4; i++) {
        const uint32_t link = list ? mem_r32(list + 4 + i * 4) : 0;
        // A Link that follows another has the other's hearts. So whoever plays with several feels it for all of them
        if (!link || !mem_r8(link + 0xCAC) || int(mem_r32(link + 0xD60)) >= 0) {
            before[i] = {};
            continue;
        }
        const Seen now = { link, int(mem_r32(link + 0xBFC)) }; // In quarters
        const int lost = before[i].link == link ? before[i].hearts - now.hearts : 0;
        before[i] = now;
        if (lost <= 0) continue;
        hitLength[i] = !allowed ? 0 : lost < 4 ? 333 : 667;
        hitCount[i]++;
    }
}
static const bool installed = [] {
    gx::set_guest_frame_hook(lookForHits);
    return true;
}();
