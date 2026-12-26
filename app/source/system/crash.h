// Records crashes and hangs, see crash.cpp
#pragma once
#include <cstdint>
struct Trail {
    static const uint32_t SIZE = 64;
    struct {
        char what;
        uint32_t value;
    } at[SIZE];
    uint32_t next;
    void add(char what, uint32_t value) {
        at[next % SIZE] = { what, value };
        next = next + 1;
    }
};
extern Trail trail; // The latest steps: i for an interrupt, d for one being done, g for graphics
void watchForCrashes();
void stopWatching();
void *memorySpare();
uint32_t stackUsed();
