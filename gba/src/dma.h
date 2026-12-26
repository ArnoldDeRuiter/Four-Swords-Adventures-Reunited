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

class Core;

class Dma {
public:
    Dma(Core *core): core(core) {}

    void transfer(int channel);
    void trigger(int mode, uint8_t channels = 0xF); // Modes: 1 V-blank, 2 H-blank, 3 sound

    uint32_t readDmaCnt(int channel) { return dmaCnt[channel] & 0xFFFF0000; } // The lower half-word isn't readable

    void writeDmaSad(int channel, uint32_t mask, uint32_t value);
    void writeDmaDad(int channel, uint32_t mask, uint32_t value);
    void writeDmaCnt(int channel, uint32_t mask, uint32_t value);

private:
    Core *core;

    uint32_t srcAddrs[4] = {};
    uint32_t dstAddrs[4] = {};
    uint32_t wordCounts[4] = {};

    uint32_t dmaSad[4] = {};
    uint32_t dmaDad[4] = {};
    uint32_t dmaCnt[4] = {};
};
