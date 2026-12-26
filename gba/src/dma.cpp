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

static void copyClaimed(uint8_t *dst, const uint8_t *src, uint32_t size) {
    // Copy to memory a cache block at a time, claiming each whole block of the destination first, since the Wii U's CPU
    // otherwise reads a block from memory for a store that misses the cache, only for it to be overwritten
    uint32_t head = std::min<uint32_t>(size, (32 - ((uintptr_t)dst & 31)) & 31);
    memcpy(dst, src, head);
    dst += head, src += head, size -= head;
    for (; size >= 32; size -= 32, dst += 32, src += 32) {
        claimBlock(dst);
        memcpy(dst, src, 32);
    }
    memcpy(dst, src, size);
}

void Dma::transfer(int channel) {
    int dstAddrCnt = (dmaCnt[channel] & 0x00600000) >> 21;
    int srcAddrCnt = (dmaCnt[channel] & 0x01800000) >> 23;
    int mode = (dmaCnt[channel] & 0x30000000) >> 28;
    const bool sound = (mode == 3 && (channel == 1 || channel == 2));

    // A transfer stops the CPU until it ends: 2 cycles per unit, plus the wait states of reading and writing it,
    // the first nonsequential and the rest sequential, and 2 more for the end when either side is outside the
    // cartridge, as mGBA counts them; a halted CPU loses nothing
    if (!core->interpreter.halted) {
        const bool word = sound || (dmaCnt[channel] & BIT(26));
        uint32_t units = sound ? 4 : wordCounts[channel];
        if (units) {
            Memory &mem = core->memory;
            uint32_t src = srcAddrs[channel] >> 24, dst = dstAddrs[channel] >> 24;
            auto n = [&](uint32_t r) { return r < 0x10 ? mem.waitN[word][r] : 0; };
            auto s = [&](uint32_t r) { return r < 0x10 ? mem.waitS[word][r] : 0; };
            uint32_t stall = units * 2 + n(src) + n(dst) + (units - 1) * (s(src) + s(dst));
            if (src < 0x8 || dst < 0x8) stall += 2;
            Interpreter &cpu = core->interpreter;
            cpu.cycles = std::max(cpu.cycles, core->globalCycles) + stall;
        }
    }

    // Perform the transfer
    if (sound) {
        for (unsigned int i = 0; i < 4; i++) {
            // Transfer a word
            // Sound DMAs always transfer 4 words and never adjust the destination address
            uint32_t value = core->memory.read<uint32_t>(srcAddrs[channel]);
            core->memory.write<uint32_t>(dstAddrs[channel], value);

            // Adjust the source address
            if (srcAddrCnt == 0) // Increment
                srcAddrs[channel] += 4;
            else if (srcAddrCnt == 1) // Decrement
                srcAddrs[channel] -= 4;
        }
    }
    else if (dmaCnt[channel] & BIT(26)) { // Whole word transfer
        for (unsigned int i = 0; i < wordCounts[channel]; i++) {
            // Copy runs of words between incrementing addresses within mapped pages at once, as games copy a lot
            // to VRAM; overlapping runs are left to the words, since copying forward one at a time can
            // repeat data
            if (srcAddrCnt == 0 && (dstAddrCnt == 0 || dstAddrCnt == 3) && !((srcAddrs[channel] | dstAddrs[channel]) & 0x3)) {
                uint32_t run = std::min<uint32_t>(wordCounts[channel] - i, std::min(0x1000 - (srcAddrs[channel] & 0xFFF),
                    0x1000 - (dstAddrs[channel] & 0xFFF)) >> 2);
                const uint8_t *src = core->memory.getReadPtr(srcAddrs[channel]);
                uint8_t *dst = core->memory.getWritePtr(dstAddrs[channel]);
                if (run > 1 && src && dst && (src + run * 4 <= dst || dst + run * 4 <= src)) {
                    copyClaimed(dst, src, run * 4);
                    srcAddrs[channel] += run * 4;
                    dstAddrs[channel] += run * 4;
                    i += run - 1;
                    continue;
                }
            }

            // Transfer a word
            uint32_t value = core->memory.read<uint32_t>(srcAddrs[channel]);
            core->memory.write<uint32_t>(dstAddrs[channel], value);

            // Adjust the source address
            if (srcAddrCnt == 0) // Increment
                srcAddrs[channel] += 4;
            else if (srcAddrCnt == 1) // Decrement
                srcAddrs[channel] -= 4;

            // Adjust the destination address
            if (dstAddrCnt == 0 || dstAddrCnt == 3) // Increment
                dstAddrs[channel] += 4;
            else if (dstAddrCnt == 1) // Decrement
                dstAddrs[channel] -= 4;
        }
    }
    else { // Half-word transfer
        for (unsigned int i = 0; i < wordCounts[channel]; i++) {
            // Transfer a half-word
            uint16_t value = core->memory.read<uint16_t>(srcAddrs[channel]);
            core->memory.write<uint16_t>(dstAddrs[channel], value);

            // Adjust the source address
            if (srcAddrCnt == 0) // Increment
                srcAddrs[channel] += 2;
            else if (srcAddrCnt == 1) // Decrement
                srcAddrs[channel] -= 2;

            // Adjust the destination address
            if (dstAddrCnt == 0 || dstAddrCnt == 3) // Increment
                dstAddrs[channel] += 2;
            else if (dstAddrCnt == 1) // Decrement
                dstAddrs[channel] -= 2;
        }
    }

    if ((dmaCnt[channel] & BIT(25)) && mode != 0) { // Repeat
        // Reload the internal registers on repeat
        wordCounts[channel] = dmaCnt[channel] & 0xFFFF;
        if (dstAddrCnt == 3) // Increment and reload
            dstAddrs[channel] = dmaDad[channel];
    }
    else {
        // End the transfer
        dmaCnt[channel] &= ~BIT(31);
    }

    // Trigger an end of transfer IRQ if enabled
    if (dmaCnt[channel] & BIT(30))
        core->interpreter.sendInterrupt(8 + channel);
}

void Dma::trigger(int mode, uint8_t channels) {
    // Schedule a transfer on channels that are enabled and set to the triggered mode
    for (int i = 0; i < 4; i++) {
        if ((channels & BIT(i)) && (dmaCnt[i] & BIT(31)) && ((dmaCnt[i] & 0x30000000) >> 28) == uint32_t(mode))
            core->schedule(SchedTask(DMA_TRANSFER0 + i), 1);
    }
}

void Dma::writeDmaSad(int channel, uint32_t mask, uint32_t value) {
    // Write to one of the DMASAD registers
    mask &= (channel != 0) ? 0x0FFFFFFF : 0x07FFFFFF;
    dmaSad[channel] = (dmaSad[channel] & ~mask) | (value & mask);
}

void Dma::writeDmaDad(int channel, uint32_t mask, uint32_t value) {
    // Write to one of the DMADAD registers
    mask &= (channel == 3) ? 0x0FFFFFFF : 0x07FFFFFF;
    dmaDad[channel] = (dmaDad[channel] & ~mask) | (value & mask);
}

void Dma::writeDmaCnt(int channel, uint32_t mask, uint32_t value) {
    uint32_t old = dmaCnt[channel];

    // Write to one of the DMACNT registers
    mask &= (channel == 3) ? 0xF7E0FFFF : 0xF7E03FFF;
    dmaCnt[channel] = (dmaCnt[channel] & ~mask) | (value & mask);

    // Don't reload the internal registers unless the enable bit changed from 0 to 1
    if ((old & BIT(31)) || !(dmaCnt[channel] & BIT(31)))
        return;

    // Reload the internal registers
    dstAddrs[channel] = dmaDad[channel];
    srcAddrs[channel] = dmaSad[channel];
    wordCounts[channel] = dmaCnt[channel] & 0xFFFF;

    // Schedule a transfer on the channel if it's set to immediate mode
    // Reloading seems to be the only trigger for this, so an enabled channel changed to immediate will never transfer
    // This also means that repeating doesn't work; in this case, the enabled bit is cleared after only one transfer
    if (!(dmaCnt[channel] & 0x30000000))
        core->schedule(SchedTask(DMA_TRANSFER0 + channel), 1);
}
