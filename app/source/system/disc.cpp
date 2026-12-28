#include "disc.h"
#include "folder.h"
#include "region.h"
#include "system.h"
#include <algorithm>
#include <cstring>
#include <string>
#include <dirent.h>
#include <malloc.h>
#include <strings.h>

typedef void (*DiscCallback)(uint32_t);

volatile uint32_t discReads = 0;
volatile double discBytes = 0;
static FILE *disc;
static DiscCallback callback = nullptr; // Who in the game waits for the disc

static std::string findDisc() {
    std::string found;
    DIR *folder = opendir(APP_FOLDER);
    if (!folder) return found;
    while (dirent *file = readdir(folder)) {
        const char *name = file->d_name, *ending = strrchr(name, '.');
        if (name[0] == '.' || !ending || strcasecmp(ending, ".iso")) continue; // Macs leave files named ._game.iso
        if (found.empty() || name < found) found = name;
    }
    closedir(folder);
    return found;
}

const char *openDisc() {
    disc = fopen(APP_FOLDER "game.iso", "rb");
    if (!disc) {
        std::string name = findDisc();
        if (name.empty()) return "There's no ISO of the game on the SD card.";
        note("The disc is %s", name.c_str());
        disc = fopen((APP_FOLDER + name).c_str(), "rb");
    }
    uint8_t name[32];
    if (!disc || !readDisc(name, 32, 0)) return "The ISO of the game can't be read.";
    if (memcmp(name, GAME_ID, 6)) return "The ISO isn't the " GAME_REGION " version of Four Swords Adventures.";
    return nullptr;
}

uint32_t readDisc(uint8_t *to, uint32_t length, uint32_t offset) {
    // Through a buffer of our own, as the system reads faster into aligned memory
    static const uint32_t PART = 0x40000;
    static uint8_t *buffer = (uint8_t *)memalign(64, PART);
    if (fseek(disc, offset, SEEK_SET)) return 0;
    for (uint32_t at = 0; at < length;) {
        uint32_t n = std::min(length - at, PART);
        if (fread(buffer, 1, n, disc) != n) {
            note("Couldn't read %X bytes of the disc at %X", (unsigned)n, (unsigned)(offset + at));
            return 0;
        }
        memcpy(to + at, buffer, n);
        at += n;
    }
    memoryWritten(to, length);
    discReads = discReads + 1;
    discBytes = discBytes + length;
    return 1;
}

void discDone() {
    DiscCallback done = callback;
    callback = nullptr; // The game may ask for the next thing right away
    if (done) done(1);
}

// The game's functions for the drive. A read happens at once, and the game hears that it's done as from a real drive
static uint32_t finish(DiscCallback done) {
    hw<uint32_t>(0x6018) = 0; // Nothing left to send
    callback = done;
    raiseInterrupt(DISC);
    return 1;
}

extern "C" {
uint32_t game_DVDLowRead(uint8_t *to, uint32_t length, uint32_t offset, DiscCallback done) {
    onOurStack(readDisc, to, length, offset);
    return finish(done);
}
uint32_t game_DVDLowReadDiskID(uint8_t *to, DiscCallback done) {
    memcpy(to, game_ram, 32);
    return finish(done);
}
uint32_t game_DVDLowSeek(uint32_t, DiscCallback done) { return finish(done); }
uint32_t game_DVDLowStopMotor(DiscCallback done) { return finish(done); }
uint32_t game_DVDLowRequestError(DiscCallback done) {
    hw<uint32_t>(0x6020) = 0;
    return finish(done);
}
uint32_t game_DVDLowInquiry(uint8_t *to, DiscCallback done) {
    memset(to, 0, 32);
    return finish(done);
}
uint32_t game_DVDLowAudioStream(uint32_t, uint32_t, uint32_t, DiscCallback done) { return finish(done); }
uint32_t game_DVDLowRequestAudioStatus(uint32_t, DiscCallback done) { return finish(done); }
uint32_t game_DVDLowAudioBufferConfig(uint32_t, uint32_t, DiscCallback done) { return finish(done); }
uint32_t game_DVDLowBreak() { return 1; }
DiscCallback game_DVDLowClearCallback() {
    DiscCallback was = callback;
    callback = nullptr;
    return was;
}
uint32_t game_DVDCheckDisk() { return 1; }
void game_DVDLowWaitCoverClose() {}
void game_DVDLowReset() {}
}
