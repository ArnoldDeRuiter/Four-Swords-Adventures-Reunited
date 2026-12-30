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

#include <cstdlib>
#include <malloc.h>
#include <mutex>
#ifdef _WIN32
#define memalign(edge, size) _aligned_malloc(size, edge)
#define freeAligned _aligned_free
#else
#define freeAligned free
#endif

// Pictures the app is done with, kept for reuse since a few are made every frame. All GBAs share them
static std::mutex poolMutex;
static uint32_t *pool[8];
static int poolCount = 0;

static uint32_t *newPicture() {
    std::lock_guard<std::mutex> guard(poolMutex);
    return poolCount ? pool[--poolCount] : (uint32_t*)memalign(0x1000, 256 * 160 * sizeof(uint32_t));
}

void Gpu::freePicture(uint32_t *picture) {
    std::lock_guard<std::mutex> guard(poolMutex);
    if (poolCount < 8) pool[poolCount++] = picture;
    else freeAligned(picture);
}

uint32_t *Gpu::takePicture() {
    if (pictures.empty()) return nullptr;
    uint32_t *picture = pictures.front();
    pictures.pop();
    return picture;
}

void Gpu::init() {
    core->gpu2D.setFramebuffer(newPicture());
}

void Gpu::scanline240() {
    if (vCount < 160) {
        // Draw the current scanline
        if (frames == 0) core->gpu2D.drawScanline(vCount);

        // Trigger H-blank DMA transfers for visible scanlines
        core->dma.trigger(2);
    }

    // Set the H-blank flag
    dispStat |= BIT(1);

    // Trigger an H-blank IRQ if enabled
    if (dispStat & BIT(4))
        core->interpreter.sendInterrupt(1);

    // Reschedule the task for the next scanline
    core->schedule(SCANLINE240, 308 * 4);
}

void Gpu::scanline308() {
    // Clear the H-blank flag
    dispStat &= ~BIT(1);

    // Move to the next scanline
    switch (++vCount) {
    case 160: // End of visible scanlines
        core->input.update();

        // Set the V-blank flag
        dispStat |= BIT(0);

        // Trigger a V-blank IRQ if enabled
        if (dispStat & BIT(3))
            core->interpreter.sendInterrupt(0);

        // Trigger V-blank DMA transfers
        core->dma.trigger(1);

        // Hand over the picture and draw the next one to another; up to 2 can wait, in case emulation runs ahead
        if (frames == 0 && pictures.size() < 2) {
            pictures.push(core->gpu2D.getFramebuffer());
            core->gpu2D.setFramebuffer(newPicture());
        }

        // Update the frame count to skip frames when non-zero
        if (frames++ >= frameskip)
            frames = 0;
        break;

    case 227: // Last scanline
        // Clear the V-blank flag
        dispStat &= ~BIT(0);
        break;

    case 228: // End of frame
        // Start the next frame
        vCount = 0;
        core->gpu2D.reloadRegisters();
        break;
    }

    // Update window flags for the next scanline
    core->gpu2D.updateWindows(vCount);

    // Check if the current scanline matches the V-counter
    if (vCount == (dispStat >> 8)) {
        // Set the V-counter flag
        dispStat |= BIT(2);

        // Trigger a V-counter IRQ if enabled
        if (dispStat & BIT(5))
            core->interpreter.sendInterrupt(2);
    }
    else if (dispStat & BIT(2)) {
        // Clear the V-counter flag on the next line
        dispStat &= ~BIT(2);
    }

    // Reschedule the task for the next scanline
    core->schedule(SCANLINE308, 308 * 4);
}

void Gpu::writeDispStat(uint16_t mask, uint16_t value) {
    // Write to the DISPSTAT register
    mask &= 0xFFB8;
    dispStat = (dispStat & ~mask) | (value & mask);
}
