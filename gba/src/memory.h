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

#include <cstdint>
#include "defines.h"

class Core;

class Memory {
public:
    // 32-bit address space, split into 4KB blocks
    uint8_t *readMap[0x100000] = {};
    uint8_t *writeMap[0x100000] = {};

    // The wait states of a sequential and a nonsequential access in each region, for 16 and 32 bits
    uint8_t waitS[2][16] = {};
    uint8_t waitN[2][16] = {};

    uint8_t palette[0x400] = {};
    uint8_t oam[0x400] = {};

    Memory(Core *core);
    bool loadBios(const char *path);

    template <typename T> T read(uint32_t address) {
        // Look up a pointer to readable memory and read a value from it LSB-first
        if (uint8_t *data = readMap[address >> 12])
            return readLsb<T>(&data[address & (0x1000 - sizeof(T))]);
        return readFallback<T>(address);
    }
    template <typename T> void write(uint32_t address, T value) {
        // Look up a pointer to writable memory and write a value to it LSB-first
        if (uint8_t *data = writeMap[address >> 12])
            return writeLsb<T>(&data[address & (0x1000 - sizeof(T))], value);
        writeFallback<T>(address, value);
    }

    // Get pointers to memory that can be accessed directly, or null if accesses need special handling
    uint8_t *getReadPtr(uint32_t address) {
        uint8_t *data = readMap[address >> 12];
        return data ? &data[address & 0xFFF] : nullptr;
    }
    uint8_t *getWritePtr(uint32_t address) {
        uint8_t *data = writeMap[address >> 12];
        return data ? &data[address & 0xFFF] : nullptr;
    }

private:
    Core *core;

    uint8_t bios[0x4000] = {};
    alignas(32) uint8_t boardRam[0x40000] = {}; // On-board WRAM
    alignas(32) uint8_t chipRam[0x8000] = {}; // On-chip WRAM
    alignas(32) uint8_t vram[0x18000] = {};
    uint32_t biosAddr = 0;
    uint16_t waitCnt = 0;

    template <typename T> T readFallback(uint32_t address);
    template <typename T> void writeFallback(uint32_t address, T value);
    template <typename T> T ioRead(uint32_t address);
    template <typename T> void ioWrite(uint32_t address, T value);
    void writeWaitCnt(uint16_t mask, uint16_t value);
};
