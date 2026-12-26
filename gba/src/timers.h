/*
    Copyright 2019-2026 Hydr8gon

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

class Core;

class Timers {
public:
    Timers(Core *core): core(core) {}

    void resetCycles();
    void overflow(int timer);

    uint16_t readTmCntH(int timer) { return tmCntH[timer]; }
    uint16_t readTmCntL(int timer);

    void writeTmCntL(int timer, uint16_t mask, uint16_t value);
    void writeTmCntH(int timer, uint16_t mask, uint16_t value);

private:
    Core *core;

    uint16_t timers[4] = {};
    uint8_t shifts[4] = {};
    uint32_t endCycles[4] = {};

    uint16_t tmCntL[4] = {};
    uint16_t tmCntH[4] = {};

    uint16_t counter(int timer);
};
