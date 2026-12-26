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

#include <cstdio>
#include "core.h"

// Defines an 8-bit register in an I/O switch statement
#define DEF_IO08(addr, func) \
    case addr + 0: \
        base &= 0x0; \
        size = 1; \
        func; \
        goto next;

// Defines a 16-bit register in an I/O switch statement
#define DEF_IO16(addr, func) \
    case addr + 0: case addr + 1: \
        base &= 0x1; \
        size = 2; \
        func; \
        goto next;

// Defines a 32-bit register in an I/O switch statement
#define DEF_IO32(addr, func) \
    case addr + 0: case addr + 1: \
    case addr + 2: case addr + 3: \
        base &= 0x3; \
        size = 4; \
        func; \
        goto next;

// Defines shared parameters for I/O register writes
#define IOWR_PARAMS8 data << (base * 8)
#define IOWR_PARAMS mask << (base * 8), data << (base * 8)

Memory::Memory(Core *core): core(core) {
    // Map 4KB blocks to the memory that can be used directly. The rest needs special handling, or is smaller than a block
    for (uint32_t block = 0; block < 0x1000; block++) {
        const uint32_t address = block << 12;
        readMap[0x2000 + block] = writeMap[0x2000 + block] = &boardRam[address & 0x3FFFF];
        readMap[0x3000 + block] = writeMap[0x3000 + block] = &chipRam[address & 0x7FFF];
        readMap[0x6000 + block] = writeMap[0x6000 + block] = &vram[address & ((address & 0x10000) ? 0x17FFF : 0xFFFF)];
    }
    writeWaitCnt(0xFFFF, 0);
}

bool Memory::loadBios(const char *path) {
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    const size_t size = fread(bios, 1, sizeof(bios), file);
    fclose(file);
    return size == sizeof(bios);
}

template uint8_t Memory::readFallback(uint32_t address);
template uint16_t Memory::readFallback(uint32_t address);
template uint32_t Memory::readFallback(uint32_t address);
template <typename T> T Memory::readFallback(uint32_t address) {
    // Align the address
    address &= ~(sizeof(T) - 1);

    switch (address >> 24) {
        case 0x0: // BIOS (only readable when executing; otherwise returns last value)
            if (address >= sizeof(bios)) break;
            if (core->interpreter.getPC() < sizeof(bios))
                return readLsb<T>(&bios[biosAddr = address]);

            // From outside the BIOS, smaller reads take their bytes of the last word from the address's low bits
            return U8TO32(bios, biosAddr & ~0x3) >> ((address & 0x3) * 8);

        case 0x4: return ioRead<T>(address);
        case 0x5: return readLsb<T>(&palette[address & 0x3FF]);
        case 0x7: return readLsb<T>(&oam[address & 0x3FF]);

        case 0x8: case 0x9: case 0xA: case 0xB: case 0xC: case 0xD: case 0xE: // There's no cartridge
            return T(0xFFFFFFFF);
    }

    // Handle unknown reads by returning the last prefetched opcode (open bus)
    if (address == core->interpreter.getPC()) return 0;
    return read<T>(core->interpreter.getPC());
}

template void Memory::writeFallback(uint32_t address, uint8_t value);
template void Memory::writeFallback(uint32_t address, uint16_t value);
template void Memory::writeFallback(uint32_t address, uint32_t value);
template <typename T> void Memory::writeFallback(uint32_t address, T value) {
    // Align the address
    address &= ~(sizeof(T) - 1);

    switch (address >> 24) {
        case 0x4: return ioWrite<T>(address, value);
        case 0x5: return writeLsb<T>(&palette[address & 0x3FF], value);
        case 0x7: return writeLsb<T>(&oam[address & 0x3FF], value);
    }
}

template <typename T> T Memory::ioRead(uint32_t address) {
    // Read a value from one or more I/O registers
    T value = 0;
    for (uint32_t i = 0; i < sizeof(T);) {
        uint32_t base = address + i, size, data;

        // Find the register
        switch (base) {
            DEF_IO16(0x4000000, data = core->gpu2D.readDispCnt()) // DISPCNT
            DEF_IO16(0x4000004, data = core->gpu.readDispStat()) // DISPSTAT
            DEF_IO16(0x4000006, data = core->gpu.readVCount()) // VCOUNT
            DEF_IO16(0x4000008, data = core->gpu2D.readBgCnt(0)) // BG0CNT
            DEF_IO16(0x400000A, data = core->gpu2D.readBgCnt(1)) // BG1CNT
            DEF_IO16(0x400000C, data = core->gpu2D.readBgCnt(2)) // BG2CNT
            DEF_IO16(0x400000E, data = core->gpu2D.readBgCnt(3)) // BG3CNT
            DEF_IO16(0x4000048, data = core->gpu2D.readWinIn()) // WININ
            DEF_IO16(0x400004A, data = core->gpu2D.readWinOut()) // WINOUT
            DEF_IO16(0x4000050, data = core->gpu2D.readBldCnt()) // BLDCNT
            DEF_IO16(0x4000052, data = core->gpu2D.readBldAlpha()) // BLDALPHA
            DEF_IO16(0x4000060, data = core->spu.readSoundCntL(0)) // SOUND0CNT_L
            DEF_IO16(0x4000062, data = core->spu.readSoundCntH(0)) // SOUND0CNT_H
            DEF_IO16(0x4000064, data = core->spu.readSoundCntX(0)) // SOUND0CNT_X
            DEF_IO16(0x4000068, data = core->spu.readSoundCntH(1)) // SOUND1CNT_H
            DEF_IO16(0x400006C, data = core->spu.readSoundCntX(1)) // SOUND1CNT_X
            DEF_IO16(0x4000070, data = core->spu.readSoundCntL(2)) // SOUND2CNT_L
            DEF_IO16(0x4000072, data = core->spu.readSoundCntH(2)) // SOUND2CNT_H
            DEF_IO16(0x4000074, data = core->spu.readSoundCntX(2)) // SOUND2CNT_X
            DEF_IO16(0x4000078, data = core->spu.readSoundCntH(3)) // SOUND3CNT_H
            DEF_IO16(0x400007C, data = core->spu.readSoundCntX(3)) // SOUND3CNT_X
            DEF_IO16(0x4000080, data = core->spu.readMainSoundCntL()) // SOUNDCNT_L
            DEF_IO16(0x4000082, data = core->spu.readMainSoundCntH()) // SOUNDCNT_H
            DEF_IO16(0x4000084, data = core->spu.readMainSoundCntX()) // SOUNDCNT_X
            DEF_IO16(0x4000088, data = core->spu.readSoundBias()) // SOUNDBIAS
            DEF_IO08(0x4000090, data = core->spu.readWaveRam(0)) // WAVE_RAM
            DEF_IO08(0x4000091, data = core->spu.readWaveRam(1)) // WAVE_RAM
            DEF_IO08(0x4000092, data = core->spu.readWaveRam(2)) // WAVE_RAM
            DEF_IO08(0x4000093, data = core->spu.readWaveRam(3)) // WAVE_RAM
            DEF_IO08(0x4000094, data = core->spu.readWaveRam(4)) // WAVE_RAM
            DEF_IO08(0x4000095, data = core->spu.readWaveRam(5)) // WAVE_RAM
            DEF_IO08(0x4000096, data = core->spu.readWaveRam(6)) // WAVE_RAM
            DEF_IO08(0x4000097, data = core->spu.readWaveRam(7)) // WAVE_RAM
            DEF_IO08(0x4000098, data = core->spu.readWaveRam(8)) // WAVE_RAM
            DEF_IO08(0x4000099, data = core->spu.readWaveRam(9)) // WAVE_RAM
            DEF_IO08(0x400009A, data = core->spu.readWaveRam(10)) // WAVE_RAM
            DEF_IO08(0x400009B, data = core->spu.readWaveRam(11)) // WAVE_RAM
            DEF_IO08(0x400009C, data = core->spu.readWaveRam(12)) // WAVE_RAM
            DEF_IO08(0x400009D, data = core->spu.readWaveRam(13)) // WAVE_RAM
            DEF_IO08(0x400009E, data = core->spu.readWaveRam(14)) // WAVE_RAM
            DEF_IO08(0x400009F, data = core->spu.readWaveRam(15)) // WAVE_RAM
            DEF_IO32(0x40000B8, data = core->dma.readDmaCnt(0)) // DMA0CNT
            DEF_IO32(0x40000C4, data = core->dma.readDmaCnt(1)) // DMA1CNT
            DEF_IO32(0x40000D0, data = core->dma.readDmaCnt(2)) // DMA2CNT
            DEF_IO32(0x40000DC, data = core->dma.readDmaCnt(3)) // DMA3CNT
            DEF_IO16(0x4000100, data = core->timers.readTmCntL(0)) // TM0CNT_L
            DEF_IO16(0x4000102, data = core->timers.readTmCntH(0)) // TM0CNT_H
            DEF_IO16(0x4000104, data = core->timers.readTmCntL(1)) // TM1CNT_L
            DEF_IO16(0x4000106, data = core->timers.readTmCntH(1)) // TM1CNT_H
            DEF_IO16(0x4000108, data = core->timers.readTmCntL(2)) // TM2CNT_L
            DEF_IO16(0x400010A, data = core->timers.readTmCntH(2)) // TM2CNT_H
            DEF_IO16(0x400010C, data = core->timers.readTmCntL(3)) // TM3CNT_L
            DEF_IO16(0x400010E, data = core->timers.readTmCntH(3)) // TM3CNT_H
            DEF_IO16(0x4000120, data = core->gbaSerial.readData(0)) // SIODATA32_L/SIOMULTI0
            DEF_IO16(0x4000122, data = core->gbaSerial.readData(1)) // SIODATA32_H/SIOMULTI1
            DEF_IO16(0x4000124, data = core->gbaSerial.readData(2)) // SIOMULTI2
            DEF_IO16(0x4000126, data = core->gbaSerial.readData(3)) // SIOMULTI3
            DEF_IO16(0x4000128, data = core->gbaSerial.readSioCnt()) // SIOCNT
            DEF_IO16(0x400012A, data = core->gbaSerial.readData8()) // SIODATA8/SIOMLT_SEND
            DEF_IO16(0x4000130, data = core->input.readKeyInput()) // KEYINPUT
            DEF_IO16(0x4000132, data = core->input.readKeyCnt()) // KEYCNT
            DEF_IO16(0x4000134, data = core->gbaSerial.readRCnt()) // RCNT
            DEF_IO16(0x4000140, data = core->gbaSerial.readJoyCnt()) // JOYCNT
            DEF_IO16(0x4000150, data = core->gbaSerial.readJoyRecv(0)) // JOY_RECV_L
            DEF_IO16(0x4000152, data = core->gbaSerial.readJoyRecv(1)) // JOY_RECV_H
            DEF_IO16(0x4000154, data = core->gbaSerial.readJoyTrans(0)) // JOY_TRANS_L
            DEF_IO16(0x4000156, data = core->gbaSerial.readJoyTrans(1)) // JOY_TRANS_H
            DEF_IO16(0x4000158, data = core->gbaSerial.readJoyStat()) // JOYSTAT
            DEF_IO16(0x4000200, data = core->interpreter.readIe()) // IE
            DEF_IO16(0x4000202, data = core->interpreter.readIrf()) // IF
            DEF_IO16(0x4000204, data = waitCnt) // WAITCNT
            DEF_IO08(0x4000208, data = core->interpreter.readIme()) // IME
            DEF_IO08(0x4000300, data = core->interpreter.readPostFlg()) // POSTFLG
        }

        // Handle unknown reads by returning nothing
        if (i == 0) return 0;

        // Ignore unknown reads after the first byte; this allows larger reads from smaller registers
        i++;
        continue;

    next:
        // Add data to the return value and adjust byte offset
        value |= (data >> (base * 8)) << (i * 8);
        i += size - base;
    }
    return value;
}

template <typename T> void Memory::ioWrite(uint32_t address, T value) {
    // Write a value to one or more I/O registers
    for (uint32_t i = 0; i < sizeof(T);) {
        uint32_t base = address + i, size;
        uint32_t mask = (1ULL << ((sizeof(T) - i) << 3)) - 1;
        uint32_t data = value >> (i << 3);

        // Find the register
        switch (base) {
            DEF_IO16(0x4000000, core->gpu2D.writeDispCnt(IOWR_PARAMS)) // DISPCNT
            DEF_IO16(0x4000004, core->gpu.writeDispStat(IOWR_PARAMS)) // DISPSTAT
            DEF_IO16(0x4000008, core->gpu2D.writeBgCnt(0, IOWR_PARAMS)) // BG0CNT
            DEF_IO16(0x400000A, core->gpu2D.writeBgCnt(1, IOWR_PARAMS)) // BG1CNT
            DEF_IO16(0x400000C, core->gpu2D.writeBgCnt(2, IOWR_PARAMS)) // BG2CNT
            DEF_IO16(0x400000E, core->gpu2D.writeBgCnt(3, IOWR_PARAMS)) // BG3CNT
            DEF_IO16(0x4000010, core->gpu2D.writeBgHOfs(0, IOWR_PARAMS)) // BG0HOFS
            DEF_IO16(0x4000012, core->gpu2D.writeBgVOfs(0, IOWR_PARAMS)) // BG0VOFS
            DEF_IO16(0x4000014, core->gpu2D.writeBgHOfs(1, IOWR_PARAMS)) // BG1HOFS
            DEF_IO16(0x4000016, core->gpu2D.writeBgVOfs(1, IOWR_PARAMS)) // BG1VOFS
            DEF_IO16(0x4000018, core->gpu2D.writeBgHOfs(2, IOWR_PARAMS)) // BG2HOFS
            DEF_IO16(0x400001A, core->gpu2D.writeBgVOfs(2, IOWR_PARAMS)) // BG2VOFS
            DEF_IO16(0x400001C, core->gpu2D.writeBgHOfs(3, IOWR_PARAMS)) // BG3HOFS
            DEF_IO16(0x400001E, core->gpu2D.writeBgVOfs(3, IOWR_PARAMS)) // BG3VOFS
            DEF_IO16(0x4000020, core->gpu2D.writeBgPA(2, IOWR_PARAMS)) // BG2PA
            DEF_IO16(0x4000022, core->gpu2D.writeBgPB(2, IOWR_PARAMS)) // BG2PB
            DEF_IO16(0x4000024, core->gpu2D.writeBgPC(2, IOWR_PARAMS)) // BG2PC
            DEF_IO16(0x4000026, core->gpu2D.writeBgPD(2, IOWR_PARAMS)) // BG2PD
            DEF_IO32(0x4000028, core->gpu2D.writeBgX(2, IOWR_PARAMS)) // BG2X
            DEF_IO32(0x400002C, core->gpu2D.writeBgY(2, IOWR_PARAMS)) // BG2Y
            DEF_IO16(0x4000030, core->gpu2D.writeBgPA(3, IOWR_PARAMS)) // BG3PA
            DEF_IO16(0x4000032, core->gpu2D.writeBgPB(3, IOWR_PARAMS)) // BG3PB
            DEF_IO16(0x4000034, core->gpu2D.writeBgPC(3, IOWR_PARAMS)) // BG3PC
            DEF_IO16(0x4000036, core->gpu2D.writeBgPD(3, IOWR_PARAMS)) // BG3PD
            DEF_IO32(0x4000038, core->gpu2D.writeBgX(3, IOWR_PARAMS)) // BG3X
            DEF_IO32(0x400003C, core->gpu2D.writeBgY(3, IOWR_PARAMS)) // BG3Y
            DEF_IO16(0x4000040, core->gpu2D.writeWinH(0, IOWR_PARAMS)) // WIN0H
            DEF_IO16(0x4000042, core->gpu2D.writeWinH(1, IOWR_PARAMS)) // WIN1H
            DEF_IO16(0x4000044, core->gpu2D.writeWinV(0, IOWR_PARAMS)) // WIN0V
            DEF_IO16(0x4000046, core->gpu2D.writeWinV(1, IOWR_PARAMS)) // WIN1V
            DEF_IO16(0x4000048, core->gpu2D.writeWinIn(IOWR_PARAMS)) // WININ
            DEF_IO16(0x400004A, core->gpu2D.writeWinOut(IOWR_PARAMS)) // WINOUT
            DEF_IO16(0x400004C, core->gpu2D.writeMosaic(IOWR_PARAMS)) // MOSAIC
            DEF_IO16(0x4000050, core->gpu2D.writeBldCnt(IOWR_PARAMS)) // BLDCNT
            DEF_IO16(0x4000052, core->gpu2D.writeBldAlpha(IOWR_PARAMS)) // BLDALPHA
            DEF_IO08(0x4000054, core->gpu2D.writeBldY(IOWR_PARAMS8)) // BLDY
            DEF_IO16(0x4000060, core->spu.writeSoundCntL(0, IOWR_PARAMS8)) // SOUND0CNT_L
            DEF_IO16(0x4000062, core->spu.writeSoundCntH(0, IOWR_PARAMS)) // SOUND0CNT_H
            DEF_IO16(0x4000064, core->spu.writeSoundCntX(0, IOWR_PARAMS)) // SOUND0CNT_X
            DEF_IO16(0x4000068, core->spu.writeSoundCntH(1, IOWR_PARAMS)) // SOUND1CNT_H
            DEF_IO16(0x400006C, core->spu.writeSoundCntX(1, IOWR_PARAMS)) // SOUND1CNT_X
            DEF_IO16(0x4000070, core->spu.writeSoundCntL(2, IOWR_PARAMS8)) // SOUND2CNT_L
            DEF_IO16(0x4000072, core->spu.writeSoundCntH(2, IOWR_PARAMS)) // SOUND2CNT_H
            DEF_IO16(0x4000074, core->spu.writeSoundCntX(2, IOWR_PARAMS)) // SOUND2CNT_X
            DEF_IO16(0x4000078, core->spu.writeSoundCntH(3, IOWR_PARAMS)) // SOUND3CNT_H
            DEF_IO16(0x400007C, core->spu.writeSoundCntX(3, IOWR_PARAMS)) // SOUND3CNT_X
            DEF_IO16(0x4000080, core->spu.writeMainSoundCntL(IOWR_PARAMS)) // SOUNDCNT_L
            DEF_IO16(0x4000082, core->spu.writeMainSoundCntH(IOWR_PARAMS)) // SOUNDCNT_H
            DEF_IO16(0x4000084, core->spu.writeMainSoundCntX(IOWR_PARAMS8)) // SOUNDCNT_X
            DEF_IO16(0x4000088, core->spu.writeSoundBias(IOWR_PARAMS)) // SOUNDBIAS
            DEF_IO08(0x4000090, core->spu.writeWaveRam(0, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO08(0x4000091, core->spu.writeWaveRam(1, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO08(0x4000092, core->spu.writeWaveRam(2, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO08(0x4000093, core->spu.writeWaveRam(3, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO08(0x4000094, core->spu.writeWaveRam(4, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO08(0x4000095, core->spu.writeWaveRam(5, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO08(0x4000096, core->spu.writeWaveRam(6, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO08(0x4000097, core->spu.writeWaveRam(7, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO08(0x4000098, core->spu.writeWaveRam(8, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO08(0x4000099, core->spu.writeWaveRam(9, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO08(0x400009A, core->spu.writeWaveRam(10, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO08(0x400009B, core->spu.writeWaveRam(11, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO08(0x400009C, core->spu.writeWaveRam(12, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO08(0x400009D, core->spu.writeWaveRam(13, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO08(0x400009E, core->spu.writeWaveRam(14, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO08(0x400009F, core->spu.writeWaveRam(15, IOWR_PARAMS8)) // WAVE_RAM
            DEF_IO32(0x40000A0, core->spu.writeFifo(0, mask << (base * 8))) // FIFO_A
            DEF_IO32(0x40000A4, core->spu.writeFifo(1, mask << (base * 8))) // FIFO_B
            DEF_IO32(0x40000B0, core->dma.writeDmaSad(0, IOWR_PARAMS)) // DMA0SAD
            DEF_IO32(0x40000B4, core->dma.writeDmaDad(0, IOWR_PARAMS)) // DMA0DAD
            DEF_IO32(0x40000B8, core->dma.writeDmaCnt(0, IOWR_PARAMS)) // DMA0CNT
            DEF_IO32(0x40000BC, core->dma.writeDmaSad(1, IOWR_PARAMS)) // DMA1SAD
            DEF_IO32(0x40000C0, core->dma.writeDmaDad(1, IOWR_PARAMS)) // DMA1DAD
            DEF_IO32(0x40000C4, core->dma.writeDmaCnt(1, IOWR_PARAMS)) // DMA1CNT
            DEF_IO32(0x40000C8, core->dma.writeDmaSad(2, IOWR_PARAMS)) // DMA2SAD
            DEF_IO32(0x40000CC, core->dma.writeDmaDad(2, IOWR_PARAMS)) // DMA2DAD
            DEF_IO32(0x40000D0, core->dma.writeDmaCnt(2, IOWR_PARAMS)) // DMA2CNT
            DEF_IO32(0x40000D4, core->dma.writeDmaSad(3, IOWR_PARAMS)) // DMA3SAD
            DEF_IO32(0x40000D8, core->dma.writeDmaDad(3, IOWR_PARAMS)) // DMA3DAD
            DEF_IO32(0x40000DC, core->dma.writeDmaCnt(3, IOWR_PARAMS)) // DMA3CNT
            DEF_IO16(0x4000100, core->timers.writeTmCntL(0, IOWR_PARAMS)) // TM0CNT_L
            DEF_IO16(0x4000102, core->timers.writeTmCntH(0, IOWR_PARAMS)) // TM0CNT_H
            DEF_IO16(0x4000104, core->timers.writeTmCntL(1, IOWR_PARAMS)) // TM1CNT_L
            DEF_IO16(0x4000106, core->timers.writeTmCntH(1, IOWR_PARAMS)) // TM1CNT_H
            DEF_IO16(0x4000108, core->timers.writeTmCntL(2, IOWR_PARAMS)) // TM2CNT_L
            DEF_IO16(0x400010A, core->timers.writeTmCntH(2, IOWR_PARAMS)) // TM2CNT_H
            DEF_IO16(0x400010C, core->timers.writeTmCntL(3, IOWR_PARAMS)) // TM3CNT_L
            DEF_IO16(0x400010E, core->timers.writeTmCntH(3, IOWR_PARAMS)) // TM3CNT_H
            DEF_IO16(0x4000200, core->interpreter.writeIe(IOWR_PARAMS)) // IE
            DEF_IO16(0x4000202, core->interpreter.writeIrf(IOWR_PARAMS)) // IF
            DEF_IO16(0x4000120, core->gbaSerial.writeData(0, IOWR_PARAMS)) // SIODATA32_L/SIOMULTI0
            DEF_IO16(0x4000122, core->gbaSerial.writeData(1, IOWR_PARAMS)) // SIODATA32_H/SIOMULTI1
            DEF_IO16(0x4000124, core->gbaSerial.writeData(2, IOWR_PARAMS)) // SIOMULTI2
            DEF_IO16(0x4000126, core->gbaSerial.writeData(3, IOWR_PARAMS)) // SIOMULTI3
            DEF_IO16(0x4000128, core->gbaSerial.writeSioCnt(IOWR_PARAMS)) // SIOCNT
            DEF_IO16(0x400012A, core->gbaSerial.writeData8(IOWR_PARAMS)) // SIODATA8/SIOMLT_SEND
            DEF_IO16(0x4000132, core->input.writeKeyCnt(IOWR_PARAMS)) // KEYCNT
            DEF_IO16(0x4000134, core->gbaSerial.writeRCnt(IOWR_PARAMS)) // RCNT
            DEF_IO16(0x4000140, core->gbaSerial.writeJoyCnt(IOWR_PARAMS)) // JOYCNT
            DEF_IO16(0x4000150, core->gbaSerial.writeJoyRecv(0, IOWR_PARAMS)) // JOY_RECV_L
            DEF_IO16(0x4000152, core->gbaSerial.writeJoyRecv(1, IOWR_PARAMS)) // JOY_RECV_H
            DEF_IO16(0x4000154, core->gbaSerial.writeJoyTrans(0, IOWR_PARAMS)) // JOY_TRANS_L
            DEF_IO16(0x4000156, core->gbaSerial.writeJoyTrans(1, IOWR_PARAMS)) // JOY_TRANS_H
            DEF_IO16(0x4000158, core->gbaSerial.writeJoyStat(IOWR_PARAMS)) // JOYSTAT
            DEF_IO16(0x4000204, writeWaitCnt(IOWR_PARAMS)) // WAITCNT
            DEF_IO08(0x4000208, core->interpreter.writeIme(IOWR_PARAMS8)) // IME
            DEF_IO08(0x4000300, core->interpreter.writePostFlg(IOWR_PARAMS8)) // POSTFLG
            DEF_IO08(0x4000301, core->interpreter.halt()) // HALTCNT
        }

        // Skip bytes of unknown or read-only registers and go on with the rest, as a GBA does: the BIOS's
        // RegisterRamReset clears KEYCNT with a word written to KEYINPUT
        i++;
        continue;

    next:
        // Adjust the byte offset
        i += size - base;
    }
}

void Memory::writeWaitCnt(uint16_t mask, uint16_t value) {
    // Write to the WAITCNT register; bit 15 (the cartridge type) is read-only
    mask &= 0x5FFF;
    waitCnt = (waitCnt & ~mask) | (value & mask);

    // Work out the wait states of a sequential and a nonsequential access in each region, from GBATEK, with mGBA's
    // values: on-board WRAM has 2, palettes and VRAM 1 for 32 bits only, the three ROM areas and SRAM their times from
    // WAITCNT, and a 32-bit access over the 16-bit buses is two accesses, the second sequential
    static const uint8_t romWait[4] = { 4, 3, 2, 8 };
    uint8_t (&s16)[16] = waitS[0], (&s32)[16] = waitS[1];
    uint8_t (&n16)[16] = waitN[0], (&n32)[16] = waitN[1];
    memset(waitS, 0, sizeof(waitS));
    s16[0x2] = 2, s32[0x2] = 5;
    s32[0x5] = s32[0x6] = 1;
    uint8_t s0 = (waitCnt & BIT(4)) ? 1 : 2, s1 = (waitCnt & BIT(7)) ? 1 : 4, s2 = (waitCnt & BIT(10)) ? 1 : 8;
    s16[0x8] = s16[0x9] = s0, s32[0x8] = s32[0x9] = s0 * 2 + 1;
    s16[0xA] = s16[0xB] = s1, s32[0xA] = s32[0xB] = s1 * 2 + 1;
    s16[0xC] = s16[0xD] = s2, s32[0xC] = s32[0xD] = s2 * 2 + 1;
    memcpy(waitN, waitS, sizeof(waitN));
    for (int i = 0; i < 3; i++) {
        uint8_t n = romWait[(waitCnt >> (2 + i * 3)) & 0x3];
        n16[0x8 + i * 2] = n16[0x9 + i * 2] = n;
        n32[0x8 + i * 2] = n32[0x9 + i * 2] = n + 1 + s16[0x8 + i * 2];
    }
    uint8_t sram = romWait[waitCnt & 0x3];
    s16[0xE] = s16[0xF] = n16[0xE] = n16[0xF] = sram;
    s32[0xE] = s32[0xF] = n32[0xE] = n32[0xF] = sram * 2 + 1;

    core->interpreter.findCodeWaits();
}
