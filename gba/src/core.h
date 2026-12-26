/*
    Copyright 2019-2026 Hydr8gon
    Copyright 2026 michyprima

    This file comes from NooDS. It was changed for Four Swords Adventures: Reunited in 2026.

    This program is free software: you can redistribute it and/or modify it
    under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful, but
    WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
    General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program. If not, see <https://www.gnu.org/licenses/>.
*/

#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include "defines.h"
#include "dma.h"
#include "gba_serial.h"
#include "gpu.h"
#include "gpu_2d.h"
#include "input.h"
#include "interpreter.h"
#include "memory.h"
#include "spu.h"
#include "timers.h"

enum SchedTask {
    TURN_END,
    CPU_HALTED,
    RESET_CYCLES,
    SCANLINE240,
    SCANLINE308,
    INTERRUPT,
    DMA_TRANSFER0, DMA_TRANSFER1, DMA_TRANSFER2, DMA_TRANSFER3,
    TIMER_OVERFLOW0, TIMER_OVERFLOW1, TIMER_OVERFLOW2, TIMER_OVERFLOW3,
    SERIAL_DONE
};

struct SchedEvent {
    SchedTask task;
    uint32_t cycles;

    bool operator<(const SchedEvent &event) const { return cycles < event.cycles; }
};

// The scheduler's events, sorted by when they're due, with events due at the same time kept in the order they were added
// Emulation takes events from the front thousands of times per frame, so that only moves a pointer, and new events
// shift whichever side of the queue is shorter
class EventQueue {
public:
    EventQueue(): storage(64) { clear(); }

    size_t size() const { return count; }
    SchedEvent &operator[](size_t i) { return head[i]; }
    void clear() { count = 0; head = &storage[storage.size() / 2]; }

    void popFront() {
        // Remove the first event, moving back to the middle when empty
        if (--count == 0) head = &storage[storage.size() / 2];
        else head++;
    }

    void insert(const SchedEvent &event) {
        // Make room on both sides if needed, then shift the shorter side to fit the event in order
        if (head == storage.data() || head + count == storage.data() + storage.size())
            recenter();
        SchedEvent *pos = std::upper_bound(head, head + count, event);
        size_t before = pos - head;
        if (before < count - before) {
            memmove(head - 1, head, before * sizeof(SchedEvent));
            (--head)[before] = event;
        }
        else {
            memmove(pos + 1, pos, (count - before) * sizeof(SchedEvent));
            *pos = event;
        }
        count++;
    }

private:
    std::vector<SchedEvent> storage;
    SchedEvent *head;
    size_t count = 0;

    void recenter() {
        // Move the events to the middle of storage, growing it if it's getting full
        std::vector<SchedEvent> bigger(std::max<size_t>(storage.size(), count * 4));
        SchedEvent *start = &bigger[(bigger.size() - count) / 2];
        memcpy(start, head, count * sizeof(SchedEvent));
        storage.swap(bigger);
        head = start;
    }
};

struct BiosMissing {};

// A GBA without a cartridge, whose serial port is plugged into an emulated GameCube. It starts its BIOS, which waits for a
// program from there. It runs in turns of a set number of cycles, and the GameCube's commands are given between them
class Core {
public:
    Dma dma;
    GbaSerial gbaSerial;
    Gpu gpu;
    Gpu2D gpu2D;
    Input input;
    Interpreter interpreter;
    Memory memory;
    Spu spu;
    Timers timers;

    EventQueue events;
    uint32_t globalCycles = 0;

    Core(const char *biosPath, uint32_t turnLength); // Throws BiosMissing
    void runTurn();
    void schedule(SchedTask task, uint32_t cycles) { events.insert({ task, globalCycles + cycles }); }

private:
    uint32_t turnLength;
    bool turnOver = false;

    void runTask(SchedTask task);
    void resetCycles();
};
