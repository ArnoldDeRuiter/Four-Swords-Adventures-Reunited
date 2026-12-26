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

Interpreter::Interpreter(Core *core): core(core) {
    // Initialize the registers for user mode
    for (int i = 0; i < 32; i++)
        registers[i] = &registersUsr[i & 0xF];
}

void Interpreter::init() {
    // Prepare to boot the BIOS
    setCpsr(0x000000D3); // Supervisor, interrupts off
    registersUsr[15] = 0;
    flushPipeline();
}

void Interpreter::resetCycles() {
    // Adjust CPU cycles for a global cycle reset
    cycles -= std::min(core->globalCycles, cycles);
}

FORCE_INLINE int Interpreter::runOpcode() {
    // Push the next opcode through the pipeline
    uint32_t opcode = pipeline[0];
    pipeline[0] = pipeline[1];

    // Execute an instruction
    if (cpsr & BIT(5)) { // THUMB mode
        // Increment the program counter and fill the pipeline from pointer or fallback
        pipeline[1] = (((*registers[15] += 2) & 0xFFE) && pcData) ? U8TO16(pcData += 2, 0) : getOpcode16();

        // Execute a THUMB instruction
        return (this->*thumbInstrs[(opcode >> 6) & 0x3FF])(opcode);
    }
    else { // ARM mode
        // Increment the program counter and fill the pipeline from pointer or fallback
        pipeline[1] = (((*registers[15] += 4) & 0xFFC) && pcData) ? U8TO32(pcData += 4, 0) : getOpcode32();

        // Execute an ARM instruction if its condition is met
        if (!condition[((opcode >> 24) & 0xF0) | (cpsr >> 28)]) return 1;
        return (this->*armInstrs[((opcode >> 16) & 0xFF0) | ((opcode >> 4) & 0xF)])(opcode);
    }
}

void Interpreter::findCodeWaits() {
    // Look up the wait states of fetching code where the CPU runs now
    Memory &mem = core->memory;
    bool thumb = cpsr & BIT(5);
    const uint8_t codeRegion = (*registers[15] >> 24) & 0xF;
    codeS = mem.waitS[!thumb][codeRegion];
    codeNS = mem.waitN[!thumb][codeRegion] - codeS;
    codeStep = thumb ? 2 : 4;
}

FORCE_INLINE int Interpreter::addWaits(int cycles, uint32_t pc) {
    // Add the wait states of an instruction run at the given PC to its cycles: its code fetch, sequential from the
    // region it runs in; its data accesses, after which the next code fetch is nonsequential; and the two fetches that
    // refill the pipeline if it jumped. These are mGBA's counts, whose cycles without wait states match the
    // interpreter's: a load's or store's cycles beyond its wait states are 1 per access plus 1 for a load
    cycles += codeS;
    if (dataCount) {
        Memory &mem = core->memory;
        uint32_t region = dataFirst >> 24;
        int own = dataCount + dataLoad, wait = own;
        if (region < 0x10)
            wait += mem.waitN[dataWord][region] + (dataCount - 1) * mem.waitS[dataWord][region];
        cycles = std::max(cycles + wait - own + codeNS, 1);
        dataCount = 0;
    }
    if (*registers[15] != pc + codeStep) {
        findCodeWaits();
        cycles += codeNS + 2 * codeS;
    }
    return cycles;
}

void Interpreter::run() {
    // Tasks can move the CPU elsewhere by an interrupt, so look up its code's wait states again
    core->globalCycles = std::max(core->globalCycles, cycles);
    findCodeWaits();
    idleSeen = false;
    if (idleReady) skipIdle();

    while (core->events[0].cycles > cycles) {
        uint32_t pc = *registers[15];
        if (pc == idlePc) passIdle();
        int passed = addWaits(runOpcode(), pc);
        cycles = (core->globalCycles += passed);
    }
}

uint16_t Interpreter::getOpcode16() {
    // Set the opcode pointer or fall back to a regular 16-bit opcode read
    if (!(pcData = core->memory.readMap[*registers[15] >> 12]))
        return core->memory.read<uint16_t>(*registers[15]);
    pcData += (*registers[15] & 0xFFE);
    return U8TO16(pcData, 0);
}

uint32_t Interpreter::getOpcode32() {
    // Set the opcode pointer or fall back to a regular 32-bit opcode read
    if (!(pcData = core->memory.readMap[*registers[15] >> 12]))
        return core->memory.read<uint32_t>(*registers[15]);
    pcData += (*registers[15] & 0xFFC);
    return U8TO32(pcData, 0);
}

void Interpreter::halt() {
    // Stop the CPU after this instruction, until an interrupt
    halted = true;
    core->schedule(CPU_HALTED, 0);
}

void Interpreter::checkInterrupt() {
    // Trigger an interrupt if the conditions are met
    if (ime && (ie & irf) && !(cpsr & BIT(7)))
        core->schedule(INTERRUPT, 1);
}

void Interpreter::sendInterrupt(int bit) {
    // Set the interrupt's request bit, and trigger it if the conditions are met, or else only wake the CPU
    irf |= BIT(bit);
    if (!(ie & irf)) return;
    if (ime && !(cpsr & BIT(7))) core->schedule(INTERRUPT, 1);
    else wake();
}

void Interpreter::interrupt() {
    // Trigger an interrupt and wake the CPU if the conditions still hold
    if (ime && (ie & irf) && !(cpsr & BIT(7))) {
        exception(0x18);
        wake();
    }
}

void Interpreter::wake() {
    if (!halted) return;
    halted = false;
    cycles = 0;
}

// Four Swords Adventures' GBA program waits for each frame by reading a flag over and over, never halting the CPU, which
// takes nearly all of its time. Nothing but an interrupt or a DMA can end the wait, and those only come from scheduled
// tasks, so once a pass of the loop has been timed, as many whole passes as fit before the next task can be skipped. A
// whole pass leaves everything but the cycle count as it was, wherever in the loop it starts, so nothing else can tell

void Interpreter::skipFsaWait() {
    // The loop from 2026D10h to 2026D22h; the program counter is an opcode ahead
    idleFirst = 0x2026D10;
    idleLast = 0x2026D22;
    idlePc = idleFirst + 2;
    idleSeen = idleReady = false;
}

bool Interpreter::idleWaiting() {
    // Whether this is the right program in THUMB, and neither the flag nor the one that calls a function is set
    return (cpsr & BIT(5)) && core->memory.read<uint32_t>(0x2026D10) == 0x78C0480A &&
        core->memory.read<uint32_t>(0x2026D20) == 0xD0F52800 &&
        !core->memory.read<uint8_t>(0x3002F20) && core->memory.read<uint8_t>(0x3005A43) != 1;
}

void Interpreter::passIdle() {
    // At the top of the loop, time a pass when the last one had no task or interrupt in it
    if (!idleWaiting()) {
        idleSeen = idleReady = false;
        return;
    }
    if (!idleReady && idleSeen) {
        idleLength = cycles - idleAt;
        idleReady = true;
        skipIdle();
    }
    idleSeen = true;
    idleAt = cycles;
}

void Interpreter::skipIdle() {
    // Skip whole passes up to the next task; an interrupt since the last timed pass has cleared idleReady
    uint32_t pc = *registers[15] - 2;
    if (pc < idleFirst || pc > idleLast || !idleWaiting()) {
        idleReady = false;
        return;
    }
    uint32_t due = core->events[0].cycles;
    if (due <= cycles) return;
    cycles += (due - cycles - 1) / idleLength * idleLength;
    core->globalCycles = cycles;
}

int Interpreter::exception(uint8_t vector) {
    idleSeen = idleReady = false;

    // Switch the CPU mode, save the return address, and jump to the exception vector
    static const uint8_t modes[] = { 0x13, 0x1B, 0x13, 0x17, 0x17, 0x13, 0x12, 0x11 };
    setCpsr((cpsr & ~0x3F) | BIT(7) | modes[vector >> 2], true); // ARM, interrupts off, new mode
    *registers[14] = *registers[15] + ((*spsr & BIT(5)) >> 4);
    *registers[15] = vector;
    flushPipeline();
    return 3;
}

void Interpreter::flushPipeline() {
    // Adjust the program counter and refill the pipeline after a jump
    // Both opcodes come from the same pointer when they're in one page that has one, otherwise from reads in order
    if (cpsr & BIT(5)) { // THUMB mode
        uint32_t pc = *registers[15] = (*registers[15] & ~0x1) + 2;
        if ((pc & 0xFFE) && (pcData = core->memory.readMap[pc >> 12])) {
            pcData += (pc & 0xFFE);
            pipeline[0] = U8TO16(pcData - 2, 0);
            pipeline[1] = U8TO16(pcData, 0);
            return;
        }
        pipeline[0] = core->memory.read<uint16_t>(pc - 2);
        pipeline[1] = getOpcode16();
    }
    else { // ARM mode
        uint32_t pc = *registers[15] = (*registers[15] & ~0x3) + 4;
        if ((pc & 0xFFC) && (pcData = core->memory.readMap[pc >> 12])) {
            pcData += (pc & 0xFFC);
            pipeline[0] = U8TO32(pcData - 4, 0);
            pipeline[1] = U8TO32(pcData, 0);
            return;
        }
        pipeline[0] = core->memory.read<uint32_t>(pc - 4);
        pipeline[1] = getOpcode32();
    }
}

void Interpreter::swapRegisters(uint32_t value) {
    // Swap banked registers based on a CPU mode value
    switch (value & 0x1F) {
    case 0x10: // User
    case 0x1F: // System
        registers[8] = &registersUsr[8];
        registers[9] = &registersUsr[9];
        registers[10] = &registersUsr[10];
        registers[11] = &registersUsr[11];
        registers[12] = &registersUsr[12];
        registers[13] = &registersUsr[13];
        registers[14] = &registersUsr[14];
        spsr = nullptr;
        break;

    case 0x11: // FIQ
        registers[8] = &registersFiq[0];
        registers[9] = &registersFiq[1];
        registers[10] = &registersFiq[2];
        registers[11] = &registersFiq[3];
        registers[12] = &registersFiq[4];
        registers[13] = &registersFiq[5];
        registers[14] = &registersFiq[6];
        spsr = &spsrFiq;
        break;

    case 0x12: // IRQ
        registers[8] = &registersUsr[8];
        registers[9] = &registersUsr[9];
        registers[10] = &registersUsr[10];
        registers[11] = &registersUsr[11];
        registers[12] = &registersUsr[12];
        registers[13] = &registersIrq[0];
        registers[14] = &registersIrq[1];
        spsr = &spsrIrq;
        break;

    case 0x13: // Supervisor
        registers[8] = &registersUsr[8];
        registers[9] = &registersUsr[9];
        registers[10] = &registersUsr[10];
        registers[11] = &registersUsr[11];
        registers[12] = &registersUsr[12];
        registers[13] = &registersSvc[0];
        registers[14] = &registersSvc[1];
        spsr = &spsrSvc;
        break;

    case 0x17: // Abort
        registers[8] = &registersUsr[8];
        registers[9] = &registersUsr[9];
        registers[10] = &registersUsr[10];
        registers[11] = &registersUsr[11];
        registers[12] = &registersUsr[12];
        registers[13] = &registersAbt[0];
        registers[14] = &registersAbt[1];
        spsr = &spsrAbt;
        break;

    case 0x1B: // Undefined
        registers[8] = &registersUsr[8];
        registers[9] = &registersUsr[9];
        registers[10] = &registersUsr[10];
        registers[11] = &registersUsr[11];
        registers[12] = &registersUsr[12];
        registers[13] = &registersUnd[0];
        registers[14] = &registersUnd[1];
        spsr = &spsrUnd;
        break;
    }
}

void Interpreter::setCpsr(uint32_t value, bool save) {
    // Update registers if the CPU mode changed
    if ((value & 0x1F) != (cpsr & 0x1F))
        swapRegisters(value);

    // Set the CPSR, saving the old value if requested
    if (save && spsr) *spsr = cpsr;
    cpsr = value;
    checkInterrupt();
}

void Interpreter::restoreCpsr(uint32_t before) {
    // Restore the status flags when an ALU instruction with flags writes the program counter
    // In modes with no saved flags, they stay as they were before
    if (spsr) setCpsr(*spsr);
    else cpsr = before;
}

int Interpreter::undefined(uint32_t) {
    // Take the undefined instruction exception, returning to the instruction after this ARM one
    *registers[15] -= 4;
    return exception(0x04);
}

int Interpreter::unkArm(uint32_t) { return 1; }
int Interpreter::unkThumb(uint16_t) { return 1; }

void Interpreter::writeIme(uint8_t value) {
    ime = value & 0x01;
    checkInterrupt();
}

void Interpreter::writeIe(uint16_t mask, uint16_t value) {
    mask &= 0x3FFF;
    ie = (ie & ~mask) | (value & mask);
    checkInterrupt();
}
