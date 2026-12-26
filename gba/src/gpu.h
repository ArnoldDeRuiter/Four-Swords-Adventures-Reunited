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
#include <queue>

class Core;

// The screen's timing, and the finished pictures
class Gpu {
public:
    int frameskip = 0; // How many pictures to leave out after each drawn one

    Gpu(Core *core): core(core) {}
    void init();

    // The oldest finished picture, or null if there isn't any: 160 lines of 256 dots, of which 240 are used, with 15-bit
    // colors. It's the caller's until it's given back to freePicture
    uint32_t *takePicture();
    static void freePicture(uint32_t *picture);

    void scanline240();
    void scanline308();

    uint16_t readDispStat() { return dispStat; }
    uint16_t readVCount() { return vCount; }
    void writeDispStat(uint16_t mask, uint16_t value);

private:
    Core *core;

    std::queue<uint32_t*> pictures;
    int frames = 0;

    uint16_t dispStat = 0;
    uint16_t vCount = 0;
};
