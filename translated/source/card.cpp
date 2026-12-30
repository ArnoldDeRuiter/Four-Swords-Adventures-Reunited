// The memory card in slot A: it holds the game's one save, kept as saves/fsa-save.gci. The Wii U version and Dolphin can read that file too.
// The game only sees the copy in memory, and a thread of its own writes the file, as an SD card can take seconds.
// As app/source/saves/card.cpp, but here the game's numbers have their highest byte first and ours don't
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "../gcn-recomp/runtime/platform.h"
#include "../gcn-recomp/runtime/runtime.h"
#include "card.h"

// What the game's functions for the card return
enum { DONE = 0, NO_CARD = -3, WRONG_FILE = -4, EXISTS = -7, NO_ROOM = -9, PAST_END = -11, BAD = -128 };
static const uint32_t BLOCK = 0x2000, BLOCKS = 251, ENTRY = 64, NONE = 0xFFFFFFFF;

// --- The save: its entry in the card's list of files, and then its blocks ---

static uint8_t save[ENTRY + BLOCK * 16];
static uint8_t *const data = save + ENTRY;
static bool have = false;
static std::mutex lock; // For the save, between the game and the thread that writes it
static std::atomic<uint32_t> changes{ 0 }, saved{ 0 };
static std::string path = "saves/fsa-save.gci";

struct Field {
    int at, size;
    operator uint32_t() const {
        uint32_t v = 0;
        for (int i = 0; i < size; i++) v = v << 8 | save[at + i];
        return v;
    }
    void operator=(uint32_t v) const {
        for (int i = size; i--; v >>= 8) save[at + i] = v;
    }
};
static const Field unused{ 6, 1 }, banner{ 7, 1 }, savedAt{ 40, 4 }, icon{ 44, 4 }, iconFormat{ 48, 2 }, iconSpeed{ 50, 2 }, permission{ 52, 1 }, first{ 54, 2 },
    blocks{ 56, 2 }, unused2{ 58, 2 }, comment{ 60, 4 };
static char *const name = (char *)save + 8;

static bool write() {
    // To another file first, so that pulling the plug never leaves half a save
    std::vector<uint8_t> copy;
    {
        std::lock_guard<std::mutex> guard(lock);
        copy.assign(save, data + blocks * BLOCK);
    }
    plat_make_dirs("saves");
    const std::string fresh = path + ".new";
    FILE *f = fopen(fresh.c_str(), "wb");
    if (!f) return false;
    const bool whole = fwrite(copy.data(), 1, copy.size(), f) == copy.size();
    return !fclose(f) && whole && plat_replace_file(fresh.c_str(), path.c_str());
}
static bool writeChanges() {
    static std::mutex one;
    std::lock_guard<std::mutex> guard(one);
    const uint32_t now = changes;
    if (now == saved) return true;
    if (!write()) return false;
    saved = now;
    fprintf(stderr, "Saved the game\n");
    return true;
}
void finishCard() {
    if (!writeChanges()) fprintf(stderr, "Couldn't write %s\n", path.c_str());
}

static bool isOurs(const uint8_t *entry) { return !memcmp(entry, g_mem, 4) && entry[56] == 0 && entry[57] && entry[57] <= 16; }
static bool readFile() {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return false;
    const size_t size = fread(save, 1, sizeof(save), f);
    fclose(f);
    if (size >= ENTRY + BLOCK && isOurs(save) && size == ENTRY + blocks * BLOCK) return true;
    fprintf(stderr, "%s isn't a save of this game, so it's kept as .bad\n", path.c_str()); // Don't write over whatever it is
    plat_replace_file(path.c_str(), (path + ".bad").c_str());
    return false;
}
static bool readWholeCard() {
    // Before, there was a picture of a whole memory card. Its save moves along once
    FILE *f = fopen("saves/memcard_a.raw", "rb");
    if (!f) return false;
    std::vector<uint8_t> card(BLOCK * 256);
    card.resize(fread(card.data(), 1, card.size(), f));
    fclose(f);
    if (card.size() < 6 * BLOCK) return false;
    const auto two = [&](uint32_t at) { return uint32_t(card[at] << 8 | card[at + 1]); };
    // The list of files and the map of blocks are there twice. The one with the higher count is the newest
    const uint32_t list = int16_t(two(BLOCK * 3 - 6)) >= int16_t(two(BLOCK * 2 - 6)) ? BLOCK * 2 : BLOCK;
    const uint32_t map = int16_t(two(BLOCK * 4 + 4)) >= int16_t(two(BLOCK * 3 + 4)) ? BLOCK * 4 : BLOCK * 3;
    for (uint32_t i = 0; i < 127; i++) {
        const uint8_t *const entry = &card[list + i * ENTRY];
        if (!isOurs(entry)) continue;
        memcpy(save, entry, ENTRY);
        uint32_t block = first;
        for (uint32_t k = 0; k < blocks; k++) {
            if (block < 5 || (block + 1) * BLOCK > card.size()) return false;
            memcpy(data + k * BLOCK, &card[block * BLOCK], BLOCK);
            block = two(map + block * 2);
        }
        first = 5;
        fprintf(stderr, "Took the save from saves/memcard_a.raw\n");
        changes++;
        return true;
    }
    return false;
}

static void begin() {
    have = readFile() || readWholeCard();
    fprintf(stderr, have ? "Found a saved game\n" : "There's no saved game yet\n");
    std::thread([] {
        int failures = 0;
        for (uint32_t last = changes;; last = changes) {
            std::this_thread::sleep_for(std::chrono::milliseconds(300)); // The game writes in several parts: wait until it has been quiet for a moment
            if (changes == saved || changes != last) continue;
            if (writeChanges()) failures = 0;
            else if (++failures > 5) saved = changes.load(), failures = 0; // Until the next change
            else if (failures == 1) fprintf(stderr, "Couldn't write %s\n", path.c_str());
        }
    }).detach();
}

static void changed() {
    savedAt = uint32_t(time(nullptr) - 946684800); // Seconds since 2000
    changes++;
}

// --- The game's functions for the card. A file is: port, number, offset, length, and its first block ---

static void openFile(uint32_t to) {
    for (int i = 0; i < 16; i += 4) mem_w32(to + i, 0);
    mem_w16(to + 16, 5);
}
static bool isName(uint32_t guest) { return !strncmp((const char *)HOST(guest), name, 32); }
static int within(uint32_t file, uint32_t length, uint32_t offset) {
    if (mem_r32(file) || !have) return NO_CARD;
    return offset + length > blocks * BLOCK || offset + length < offset ? PAST_END : DONE;
}
static int create(uint32_t port, uint32_t called, uint32_t size, uint32_t file) {
    if (port) return NO_CARD;
    if (have) return isName(called) ? EXISTS : NO_ROOM;
    if (!size || size % BLOCK || size > BLOCK * 16) return NO_ROOM;
    std::lock_guard<std::mutex> guard(lock);
    memset(save, 0, ENTRY);
    memset(data, 0xFF, size);
    memcpy(save, g_mem, 6); // The game and its company
    strncpy(name, (const char *)HOST(called), 32);
    unused = 0xFF, unused2 = 0xFFFF, permission = 4, first = 5;
    blocks = size / BLOCK;
    icon = NONE, comment = NONE;
    iconSpeed = 1;
    have = true;
    changed();
    openFile(file);
    return DONE;
}

// A status: name 0, length 32, time 36, game 40, company 44, banner 46, icon 48, formats 52, speeds 54, comment 56, then where each picture is
static void placeIcons(uint32_t s) {
    uint32_t at = mem_r32(s + 48);
    if (at == NONE) mem_w8(s + 46, 0), mem_w32(s + 52, 0), at = 0;
    int kind = mem_r8(s + 46) & 3;
    mem_w32(s + 60, kind == 1 || kind == 2 ? at : NONE);
    mem_w32(s + 64, NONE);
    if (kind == 1) at += 96 * 32, mem_w32(s + 64, at), at += 512;
    if (kind == 2) at += 96 * 32 * 2;
    bool colors = false;
    for (int i = 0; i < 8; i++) {
        kind = mem_r16(s + 52) >> (2 * i) & 3;
        mem_w32(s + 68 + i * 4, kind == 1 || kind == 2 ? at : NONE);
        if (kind == 1) at += 1024, colors = true;
        if (kind == 2) at += 2048;
    }
    mem_w32(s + 100, colors ? at : NONE);
    mem_w32(s + 104, at + (colors ? 512 : 0));
}
static int getStatus(uint32_t port, uint32_t number, uint32_t s) {
    if (port) return NO_CARD;
    if (number || !have) return WRONG_FILE;
    memcpy(HOST(s), name, 32);
    mem_w32(s + 32, blocks * BLOCK);
    mem_w32(s + 36, savedAt);
    memcpy(HOST(s + 40), save, 6);
    mem_w8(s + 46, banner);
    mem_w32(s + 48, icon);
    mem_w16(s + 52, iconFormat);
    mem_w16(s + 54, iconSpeed);
    mem_w32(s + 56, comment);
    placeIcons(s);
    return DONE;
}
static int setStatus(uint32_t port, uint32_t number, uint32_t s) {
    if (port) return NO_CARD;
    if (number || !have) return WRONG_FILE;
    const uint32_t at = mem_r32(s + 48), text = mem_r32(s + 56);
    if ((at != NONE && at >= 512) || (text != NONE && text % BLOCK > BLOCK - 64)) return BAD;
    std::lock_guard<std::mutex> guard(lock);
    banner = mem_r8(s + 46);
    icon = at;
    iconFormat = mem_r16(s + 52);
    iconSpeed = mem_r16(s + 54);
    comment = text;
    placeIcons(s);
    if (at == NONE) iconSpeed = (iconSpeed & ~3u) | 1;
    changed();
    return DONE;
}

#define CARD(name) extern "C" void hle_CARD##name(CPU *c)
CARD(Init) {
    static bool begun = false;
    if (!begun) begun = true, begin();
}
CARD(Probe) { c->r[3] = c->r[3] == 0; }
CARD(ProbeEx) {
    if (c->r[3]) return void(c->r[3] = NO_CARD);
    if (c->r[4]) mem_w32(c->r[4], 16);
    if (c->r[5]) mem_w32(c->r[5], BLOCK);
}
CARD(Mount) { c->r[3] = c->r[3] ? NO_CARD : DONE; }
CARD(Unmount) { c->r[3] = c->r[3] ? NO_CARD : DONE; }
CARD(Check) { c->r[3] = c->r[3] ? NO_CARD : DONE; }
CARD(Format) {
    if (c->r[3]) return void(c->r[3] = NO_CARD);
    have = false;
}
CARD(FreeBlocks) {
    if (c->r[3]) return void(c->r[3] = NO_CARD);
    if (c->r[4]) mem_w32(c->r[4], (BLOCKS - (have ? uint32_t(blocks) : 0)) * BLOCK);
    if (c->r[5]) mem_w32(c->r[5], have ? 126 : 127);
}
CARD(Open) {
    if (c->r[3]) return void(c->r[3] = NO_CARD);
    if (!have || !isName(c->r[4])) return void(c->r[3] = WRONG_FILE);
    openFile(c->r[5]);
}
CARD(Close) {
    mem_w32(c->r[3], NONE);
    c->r[3] = DONE;
}
CARD(Create) { c->r[3] = create(c->r[3], c->r[4], c->r[5], c->r[6]); }
CARD(Read) {
    const int problem = within(c->r[3], c->r[5], c->r[6]);
    if (!problem) memcpy(HOST(c->r[4]), data + c->r[6], c->r[5]);
    c->r[3] = problem;
}
CARD(Write) {
    const int problem = within(c->r[3], c->r[5], c->r[6]);
    if (!problem) {
        std::lock_guard<std::mutex> guard(lock);
        memcpy(data + c->r[6], HOST(c->r[4]), c->r[5]);
        changed();
    }
    c->r[3] = problem;
}
CARD(GetStatus) { c->r[3] = getStatus(c->r[3], c->r[4], c->r[5]); }
CARD(SetStatus) { c->r[3] = setStatus(c->r[3], c->r[4], c->r[5]); }
CARD(GetSerialNo) {
    if (c->r[3]) return void(c->r[3] = NO_CARD);
    mem_w32(c->r[4], 0x4653414F), mem_w32(c->r[4] + 4, 0x4E574955); // Any number, as long as it stays the same
}
