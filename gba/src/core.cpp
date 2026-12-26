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

#include "core.h"

Core::Core(const char *biosPath, uint32_t turnLength): dma(this), gbaSerial(this), gpu(this), gpu2D(this), input(this),
        interpreter(this), memory(this), spu(this), timers(this), turnLength(turnLength) {
    if (!memory.loadBios(biosPath)) throw BiosMissing();
    gpu.init();
    interpreter.init();

    schedule(RESET_CYCLES, 0x7FFFFFFF);
    schedule(SCANLINE240, 240 * 4);
    schedule(SCANLINE308, 308 * 4);
    schedule(TURN_END, turnLength);
}

void Core::runTurn() {
    turnOver = false;
    while (!turnOver) {
        // Run the CPU until the next scheduled task, or go straight there if it's halted
        if (!interpreter.halted) interpreter.run();

        // Run all tasks that are scheduled now
        globalCycles = events[0].cycles;
        while (events[0].cycles <= globalCycles) {
            runTask(events[0].task);
            events.popFront();
        }
    }
}

void Core::runTask(SchedTask task) {
    switch (task) {
        case TURN_END:
            turnOver = true;
            schedule(TURN_END, turnLength);
            break;

        case CPU_HALTED: break; // It's only there to make the CPU stop
        case RESET_CYCLES: resetCycles(); break;
        case SCANLINE240: gpu.scanline240(); break;
        case SCANLINE308: gpu.scanline308(); break;
        case INTERRUPT: interpreter.interrupt(); break;
        case SERIAL_DONE: gbaSerial.finishTransfer(); break;

        case DMA_TRANSFER0: case DMA_TRANSFER1: case DMA_TRANSFER2: case DMA_TRANSFER3:
            dma.transfer(task - DMA_TRANSFER0);
            break;

        case TIMER_OVERFLOW0: case TIMER_OVERFLOW1: case TIMER_OVERFLOW2: case TIMER_OVERFLOW3:
            timers.overflow(task - TIMER_OVERFLOW0);
            break;
    }
}

void Core::resetCycles() {
    // Reset the global cycle count periodically to prevent overflow
    for (size_t i = 0; i < events.size(); i++)
        events[i].cycles -= globalCycles;
    interpreter.resetCycles();
    timers.resetCycles();
    globalCycles = 0;
    schedule(RESET_CYCLES, 0x7FFFFFFF);
}
