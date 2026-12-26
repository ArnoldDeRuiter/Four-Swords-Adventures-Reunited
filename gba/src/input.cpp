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

void Input::update() {
    // Send a keypad interrupt for key changes, once per frame
    uint16_t mask = keyCnt & 0x03FF, before = lastKeys & mask, after = keyInput & mask;
    lastKeys = keyInput;
    if (~keyCnt & BIT(14)) return;

    // Interrupts are sent when the condition becomes true: all keys held for AND, any key held for OR
    bool wasMet = (keyCnt & BIT(15)) ? (before == 0) : (before != mask);
    bool isMet = (keyCnt & BIT(15)) ? (after == 0) : (after != mask);
    if (!wasMet && isMet) core->interpreter.sendInterrupt(12);
}

void Input::writeKeyCnt(uint16_t mask, uint16_t value) {
    // Write to the KEYCNT register
    mask &= 0xC3FF;
    keyCnt = (keyCnt & ~mask) | (value & mask);
}
