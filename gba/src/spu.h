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

// The sound chip. The game only plays its four simple channels: two tones, a wave and noise. The recorded sound in the FIFOs
// is just the GBA's own at the start, which isn't heard here. They still empty and ask for more, which takes the CPU's time
class Spu {
public:
    Spu(Core *core): core(core) {}
    void fifoTimer(int timer);

    bool sounding() const { return mainSoundCntX & 0x0F; }
    int nextSample(); // At 32768 Hz, up to 512 either way; only needed while it's sounding

    uint8_t readSoundCntL(int channel);
    uint16_t readSoundCntH(int channel);
    uint16_t readSoundCntX(int channel);
    uint16_t readMainSoundCntL() { return mainSoundCntL; }
    uint16_t readMainSoundCntH() { return mainSoundCntH; }
    uint8_t readMainSoundCntX() { return mainSoundCntX; }
    uint16_t readSoundBias() { return soundBias; }
    uint8_t readWaveRam(int index);

    void writeSoundCntL(int channel, uint8_t value);
    void writeSoundCntH(int channel, uint16_t mask, uint16_t value);
    void writeSoundCntX(int channel, uint16_t mask, uint16_t value);
    void writeMainSoundCntL(uint16_t mask, uint16_t value);
    void writeMainSoundCntH(uint16_t mask, uint16_t value);
    void writeMainSoundCntX(uint8_t value);
    void writeSoundBias(uint16_t mask, uint16_t value);
    void writeWaveRam(int index, uint8_t value);
    void writeFifo(int fifo, uint32_t mask);

private:
    Core *core;

    uint8_t waveRam[2][16] = {};
    uint8_t fifoSizes[2] = {};

    uint8_t soundCntL[2] = {};
    uint16_t soundCntH[4] = {};
    uint16_t soundCntX[4] = {};
    uint16_t mainSoundCntL = 0;
    uint16_t mainSoundCntH = 0;
    uint8_t mainSoundCntX = 0;
    uint16_t soundBias = 0;

    // The channels' progress. Noise uses the third envelope
    uint32_t samples = 0;
    int timers[4] = {};
    int envelopes[3] = {}, envelopeTimers[3] = {};
    int sweepTimer = 0, waveDigit = 0;
    uint16_t noise = 0;

    int period(int channel) const { return 2048 - (soundCntX[channel] & 0x07FF); }
    int noisePeriod() const;
    void start(int channel);
    void runLength(int channel);
    void runEnvelope(int channel, int envelope);
    bool runSweep();
    int tone(int channel);
    int wave();
    int hiss();
};
