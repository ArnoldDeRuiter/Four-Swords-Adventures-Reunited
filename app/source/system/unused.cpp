// The game's functions that have nothing to do here, or nearly nothing: hardware the console looks after itself
#include <cstring>
#include "system.h"
#include "test-script.h"
#include "game-names.h"

#define NOTHING(name) \
    void game_##name() {}

extern "C" {
// clang-format off

// The processor's settings and counters
NOTHING(PPCMtmsr) NOTHING(PPCMthid0) NOTHING(PPCMtl2cr) NOTHING(PPCMthid2) NOTHING(PPCMtwpar)
NOTHING(PPCMtmmcr0) NOTHING(PPCMtmmcr1) NOTHING(PPCMtpmc1) NOTHING(PPCMtpmc2) NOTHING(PPCMtpmc3) NOTHING(PPCMtpmc4)
uint32_t game_PPCMfhid0() { return 0; }
uint32_t game_PPCMfl2cr() { return 0; }

// Starting the system
NOTHING(__OSInitSystemCall) NOTHING(__OSInitMemoryProtection) NOTHING(OSProtectRange) NOTHING(__OSInitAudioSystem)
NOTHING(__OSStopAudioSystem) NOTHING(__OSInitSram) NOTHING(EXIInit) NOTHING(SIInit) NOTHING(ClearArena) NOTHING(__OSCacheInit)
void game_OSExceptionInit() { gameWord(at::OSExceptionTable) = (uint32_t)&ram(0x3000); } // Nothing uses it

// Threads' floating point registers, which switch.s keeps
NOTHING(OSFillFPUContext) NOTHING(__OSLoadFPUContext) NOTHING(__OSSaveFPUContext) NOTHING(__OSFPRInit) NOTHING(__OSPSInit)

// The caches need no care, but the calls for them tell what the game changed
#define WRITTEN(name) void game_##name(void *from, uint32_t size) { memoryWritten(from, size); }
WRITTEN(DCInvalidateRange) WRITTEN(DCFlushRange) WRITTEN(DCStoreRange) WRITTEN(DCFlushRangeNoSync) WRITTEN(DCStoreRangeNoSync)
NOTHING(DCEnable) NOTHING(ICInvalidateRange) NOTHING(ICFlashInvalidate) NOTHING(ICEnable)

// The locked cache is ordinary memory here
NOTHING(LCEnable) NOTHING(LCDisable) NOTHING(LCQueueWait)
uint32_t game_LCStoreData(void *to, void *from, uint32_t size) {
    memcpy(to, from, size);
    memoryWritten(to, size);
    return (size + 31) / 32 / 128 + 1;
}
void game_LCStoreBlocks(void *to, void *from, uint32_t blocks) { game_LCStoreData(to, from, (blocks ? blocks : 128) * 32); }

// Settings of the GameCube
uint32_t game_OSGetSoundMode() { return 1; } // Stereo
uint32_t game_OSGetProgressiveMode() { return 0; }
NOTHING(OSSetSoundMode) NOTHING(OSSetProgressiveMode)

// clang-format on

// What the game prints goes to the log
uint32_t game_InitializeUART(uint32_t) { return 0; }
uint32_t game_WriteUARTN(const char *text, uint32_t length) {
    static char line[300];
    static uint32_t at = 0;
    for (uint32_t i = 0; i < length; i++) {
        bool end = text[i] == '\n' || text[i] == '\r';
        if (!end && at < sizeof(line) - 1) {
            line[at++] = text[i];
            continue;
        }
        line[at] = 0;
        if (at) note("game: %s", line);
        at = 0;
    }
    return 0;
}

NOTHING(GXAbortFrame)
NOTHING(__GXAbort)

// Divisions of 64-bit numbers. The game's own go wrong in Cemu, which made its movies stop
int64_t game___div2i(int64_t a, int64_t b) { return b ? a / b : 0; }
uint64_t game___div2u(uint64_t a, uint64_t b) { return b ? a / b : 0; }
int64_t game___mod2i(int64_t a, int64_t b) { return b ? a % b : a; }
uint64_t game___mod2u(uint64_t a, uint64_t b) { return b ? a % b : a; }
}
