// What the parts of the app share: the game's memory, its clock and its interrupts
//
// The game's own code runs on the console as it is. It expects a GameCube around it, so the functions that would use a
// GameCube's hardware are replaced by ours, which are named game_ and then the original's name (see replaced-functions.txt).
#pragma once
#include <cstdint>
#include <cstdio>
#include "game.h"
#include "log.h"

// --- The two stacks. The game's threads have small ones, so whatever uses the console's system runs on ours ---
extern "C" {
extern uint8_t *hostStack;
uint32_t hostCall(void *function, ...); // Up to 4 whole numbers or pointers
void startGame(void (*function)(), void *stack) __attribute__((noreturn));
}
template <typename Function, typename... Values> uint32_t onOurStack(Function *function, Values... values) {
    static_assert(sizeof...(values) <= 4 && ((sizeof(Values) <= 4) && ...), "hostCall passes on 4 registers");
    return hostCall((void *)function, values...);
}

// --- The game's memory ---
extern "C" uint8_t game_ram_space[], game_hw_space[], game_lc_space[];
// From the first multiple of 64 KB in their space, wherever the console put the app
inline uint8_t *from64K(uint8_t *space) { return (uint8_t *)(((uintptr_t)space + 0xFFFF) & ~0xFFFFu); }
#define game_ram (from64K(game_ram_space))
#define game_hw (from64K(game_hw_space))
const uint32_t GAME_MEMORY = 0x1800000; // 24 MB
template <typename T = uint32_t> T &ram(uint32_t a) { return *(T *)(game_ram + a); } // From 80000000 on
template <typename T = uint16_t> T &hw(uint32_t a) { return *(T *)(game_hw + a); } // The chips' registers, from CC000000 on
inline uint32_t &gameWord(uint32_t address) { return *(uint32_t *)gameAddress(address); }
uint32_t oldAddress(uint32_t a); // Where something in the game was on a GameCube, or 0

// Calls one of the game's functions, by its address on a GameCube
template <typename Result = uint32_t, typename... Values> Result game(uint32_t address, Values... values) {
    return ((Result (*)(Values...))gameAddress(address))(values...);
}

// Which parts of the memory were written for the graphics chip to see. The game has to say so, as on a GameCube
void memoryWritten(const void *from, uint32_t size);
bool writtenSince(const void *from, uint32_t size, uint32_t when);
extern uint32_t writeCount;

// --- The game's clock. It counts at a quarter of the bus speed on both consoles, so the game only needs the new speed ---
const uint32_t BUS_SPEED = 248625000, PROCESSOR_SPEED = 1243125000;
const uint32_t SECOND = BUS_SPEED / 4, MILLISECOND = SECOND / 1000;
const uint64_t VIDEO_FRAME = uint64_t(SECOND) * 1001 / 60000;
const uint64_t NEVER = ~0ULL;
uint64_t gameTime();
void skipTime(int64_t time); // Makes it later, or earlier after time that shouldn't count

// --- Interrupts: how the game hears that something is done. The numbers are the GameCube's ---
// MOVIE is ours: a picture of a movie is decoded
enum Interrupt {
    MOVIE = 1,
    SOUND_OUTPUT = 5,
    SOUND_MEMORY = 6,
    SOUND_CHIP = 7,
    DRAWING_DONE = 19,
    PORTS = 20,
    DISC = 21,
    VIDEO = 24,
    TIMER = 32
};
void raiseInterrupt(Interrupt which);
void drawingDoneAt(uint64_t time);
extern "C" {
extern volatile uint32_t interruptsOn;
int game_OSSaveContext(uint32_t *context) __attribute__((returns_twice)); // In switch.s, as is the next
void game_OSLoadContext(uint32_t *context) __attribute__((noreturn));
}
int64_t videoLateness(); // How far the next video frame is overdue; negative if it isn't due yet

extern volatile uint32_t videoFrames; // That the game got
extern volatile uint32_t graphicsFrames; // The game's steps, drawn or not
extern uint64_t idleTicks; // When no thread of the game had anything to do
extern uint32_t heldFrames, heldMicroseconds; // Frames that waited for the GBAs

// For the reports
struct InterruptState {
    uint32_t pending, idles, on, tick, time;
    int timerIn, frameIn;
}; // The last two in milliseconds
InterruptState interruptState();

bool setUpGame(); // Loads what a GameCube's startup would have, after openDisc
void runGame(); // Never returns
bool tick(); // In main.cpp: once each video frame, on our own stack. Returns if the screens were away
