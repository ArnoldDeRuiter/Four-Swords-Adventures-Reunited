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

class Input {
public:
    Input(Core *core): core(core) {}

    // Keys: A, B, select, start, right, left, up, down, R, L
    void pressKey(int key) { keyInput &= ~BIT(key); }
    void releaseKey(int key) { keyInput |= BIT(key); }
    void update();

    uint16_t readKeyInput() { return keyInput; }
    uint16_t readKeyCnt() { return keyCnt; }
    void writeKeyCnt(uint16_t mask, uint16_t value);

private:
    Core *core;

    uint16_t keyInput = 0x03FF;
    uint16_t keyCnt = 0;
    uint16_t lastKeys = 0x03FF;
};
