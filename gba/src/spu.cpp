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

void Spu::fifoTimer(int timer) {
    if (((mainSoundCntH & BIT(10)) >> 10) == uint32_t(timer)) { // FIFO A
        // Use up a sample
        if (fifoSizes[0]) fifoSizes[0]--;

        // Request more data from the DMA if half empty
        if (fifoSizes[0] <= 16)
            core->dma.trigger(3, 0x02);
    }

    if (((mainSoundCntH & BIT(14)) >> 14) == uint32_t(timer)) { // FIFO B
        // Use up a sample
        if (fifoSizes[1]) fifoSizes[1]--;

        // Request more data from the DMA if half empty
        if (fifoSizes[1] <= 16)
            core->dma.trigger(3, 0x04);
    }
}

void Spu::writeSoundCntL(int channel, uint8_t value) {
    // Write to one of the SOUNDCNT_L registers
    if (!(mainSoundCntX & BIT(7))) return;
    uint8_t mask = (channel == 0) ? 0x7F : 0xE0;
    soundCntL[channel / 2] = (soundCntL[channel / 2] & ~mask) | (value & mask);
}

void Spu::writeSoundCntH(int channel, uint16_t mask, uint16_t value) {
    // Write to one of the SOUNDCNT_H registers
    if (!(mainSoundCntX & BIT(7))) return;
    switch (channel) {
        case 2: mask &= 0xE0FF; break;
        case 3: mask &= 0xFF3F; break;
    }
    soundCntH[channel] = (soundCntH[channel] & ~mask) | (value & mask);
}

void Spu::writeSoundCntX(int channel, uint16_t mask, uint16_t value) {
    // Write to one of the SOUNDCNT_X registers
    if (!(mainSoundCntX & BIT(7))) return;
    mask &= (channel == 3) ? 0x40FF : 0x47FF;
    soundCntX[channel] = (soundCntX[channel] & ~mask) | (value & mask);
    if (value & BIT(15)) start(channel);
}

void Spu::writeMainSoundCntL(uint16_t mask, uint16_t value) {
    // Write to the main SOUNDCNT_L register
    if (!(mainSoundCntX & BIT(7))) return;
    mask &= 0xFF77;
    mainSoundCntL = (mainSoundCntL & ~mask) | (value & mask);
}

void Spu::writeMainSoundCntH(uint16_t mask, uint16_t value) {
    // Write to the main SOUNDCNT_H register
    mask &= 0x770F;
    mainSoundCntH = (mainSoundCntH & ~mask) | (value & mask);

    // Empty FIFO A if requested
    if (value & BIT(11)) fifoSizes[0] = 0;

    // Empty FIFO B if requested
    if (value & BIT(15)) fifoSizes[1] = 0;
}

void Spu::writeMainSoundCntX(uint8_t value) {
    // Write to the main SOUNDCNT_X register
    mainSoundCntX = (mainSoundCntX & ~0x80) | (value & 0x80);

    // Reset the PSG channels when disabled
    if (!(mainSoundCntX & BIT(7))) {
        for (int i = 0; i < 4; i++) {
            if (i < 2) soundCntL[i] = 0;
            soundCntH[i] = 0;
            soundCntX[i] = 0;
        }
        mainSoundCntL = 0;
        mainSoundCntX &= ~0x0F;
    }
}

void Spu::writeSoundBias(uint16_t mask, uint16_t value) {
    // Write to the SOUNDBIAS register
    mask &= 0xC3FE;
    soundBias = (soundBias & ~mask) | (value & mask);
}

void Spu::writeWaveRam(int index, uint8_t value) {
    // Write to the currently inactive wave RAM bank
    waveRam[!(soundCntL[1] & BIT(6))][index] = value;
}

uint8_t Spu::readSoundCntL(int channel) {
    // Read from one of the SOUNDCNT_L registers
    // There are only two of these, on channels 0 and 2
    return soundCntL[channel / 2];
}

uint16_t Spu::readSoundCntH(int channel) {
    // Read from one of the SOUNDCNT_H registers
    // The sound length is write-only, so mask it out
    return soundCntH[channel] & ~((channel == 2) ? 0x00FF : 0x003F);
}

uint16_t Spu::readSoundCntX(int channel) {
    // Read from one of the SOUNDCNT_X registers
    // The frequency is write-only, so mask it out
    return soundCntX[channel] & ~((channel == 3) ? 0x0000 : 0x07FF);
}

uint8_t Spu::readWaveRam(int index) {
    // Read from the currently inactive wave RAM bank
    return waveRam[!(soundCntL[1] & BIT(6))][index];
}

void Spu::writeFifo(int fifo, uint32_t mask) {
    // Push the bytes written to one of the sound FIFOs
    for (int i = 0; i < 32; i += 8)
        if (fifoSizes[fifo] < 32 && (mask & (0xFF << i)))
            fifoSizes[fifo]++;
}

// --- What it sounds like ---

int Spu::noisePeriod() const {
    // In 4.19 MHz cycles: 524288 Hz / r / 2^(s+1), with r = 0 as 0.5
    int divisor = (soundCntX[3] & 0x0007) * 16;
    return (divisor ? divisor : 8) << ((soundCntX[3] & 0x00F0) >> 4);
}

void Spu::start(int channel) {
    mainSoundCntX |= BIT(channel);
    timers[channel] = (channel == 3) ? noisePeriod() : period(channel);
    if (channel == 0) sweepTimer = (soundCntL[0] & 0x70) >> 4;
    if (channel == 2) {
        waveDigit = 0;
        return;
    }
    if (channel == 3) noise = (soundCntH[3] & BIT(3)) ? 0x40 : 0x4000;
    int envelope = (channel == 3) ? 2 : channel;
    envelopes[envelope] = (soundCntH[channel] & 0xF000) >> 12;
    envelopeTimers[envelope] = (soundCntH[channel] & 0x0700) >> 8;
}

void Spu::runLength(int channel) {
    // At 256Hz when enabled, the length counts up and the channel stops when it wraps to zero
    if (samples % 128 || !(soundCntX[channel] & BIT(14))) return;
    uint16_t mask = (channel == 2) ? 0x00FF : 0x003F;
    soundCntH[channel] = (soundCntH[channel] & ~mask) | ((soundCntH[channel] + 1) & mask);
    if (!(soundCntH[channel] & mask)) mainSoundCntX &= ~BIT(channel);
}

void Spu::runEnvelope(int channel, int envelope) {
    // At 64Hz the volume goes up or down a step each time its timer ends. With a period of zero it stays as set
    if (samples % 512 != 448 || --envelopeTimers[envelope] > 0) return;
    int &volume = envelopes[envelope];
    if (envelopeTimers[envelope] < 0) volume = (soundCntH[channel] & 0xF000) >> 12;
    else if (soundCntH[channel] & BIT(11)) volume += (volume < 15);
    else volume -= (volume > 0);
    envelopeTimers[envelope] = (soundCntH[channel] & 0x0700) >> 8;
}

bool Spu::runSweep() {
    // At 128Hz when enabled, the first channel's frequency moves. Returns false if it got too high, which stops the channel
    if (samples % 256 != 128 || !(soundCntL[0] & 0x70) || --sweepTimer > 0) return true;
    int frequency = soundCntX[0] & 0x07FF, change = frequency >> (soundCntL[0] & 0x07);
    frequency += (soundCntL[0] & BIT(3)) ? -change : change;
    if (frequency >= 0x800) {
        mainSoundCntX &= ~BIT(0);
        return false;
    }
    soundCntX[0] = (soundCntX[0] & ~0x07FF) | frequency;
    sweepTimer = (soundCntL[0] & 0x70) >> 4;
    return true;
}

int Spu::tone(int channel) {
    if (channel == 0 && !runSweep()) return 0;
    for (timers[channel] -= 4; timers[channel] <= 0;) timers[channel] += period(channel);

    // The part of each wave that's low, in eighths
    static const int low[] = { 7, 6, 4, 2 };
    int sample = (timers[channel] < period(channel) * low[(soundCntH[channel] & 0x00C0) >> 6] / 8) ? -0x80 : 0x80;
    runLength(channel);
    runEnvelope(channel, channel);
    return sample * envelopes[channel] / 15;
}

int Spu::wave() {
    if (!(soundCntL[1] & BIT(7))) return 0;
    for (timers[2] -= 64; timers[2] <= 0; waveDigit = (waveDigit + 1) % 64) timers[2] += period(2);

    // With both banks in use, the other one follows after 32 samples
    int bank = (soundCntL[1] & BIT(6)) >> 6;
    if ((soundCntL[1] & BIT(5)) && waveDigit >= 32) bank = !bank;
    int digit = waveRam[bank][(waveDigit % 32) / 2];
    digit = (waveDigit & 1) ? (digit & 0x0F) : (digit >> 4);
    runLength(2);

    // Bit 15 forces 75%
    static const int quarters[] = { 0, 4, 2, 1, 3, 3, 3, 3 };
    return (digit * 0x100 / 0xF - 0x80) * quarters[(soundCntH[2] & 0xE000) >> 13] / 4;
}

int Spu::hiss() {
    // A shift register makes the noise, with a short or a long pattern
    for (timers[3] -= 128; timers[3] <= 0; timers[3] += noisePeriod()) {
        bool carry = noise & BIT(0);
        noise = (noise & ~BIT(15)) >> 1;
        if (carry) noise = BIT(15) | (noise ^ ((soundCntH[3] & BIT(3)) ? 0x60 : 0x6000));
    }
    int sample = (noise & BIT(15)) ? 0x80 : -0x80;
    runLength(3);
    runEnvelope(3, 2);
    return sample * envelopes[2] / 15;
}

int Spu::nextSample() {
    int data[4] = {}, sum = 0;
    if (mainSoundCntX & BIT(0)) data[0] = tone(0);
    if (mainSoundCntX & BIT(1)) data[1] = tone(1);
    if (mainSoundCntX & BIT(2)) data[2] = wave();
    if (mainSoundCntX & BIT(3)) data[3] = hiss();
    samples++;

    // Both sides together, as it's for one speaker, at each side's volume, and at a quarter, a half or all of it
    int right = (mainSoundCntL & 0x0007), left = (mainSoundCntL & 0x0070) >> 4;
    for (int i = 0; i < 4; i++)
        sum += data[i] * (((mainSoundCntL & BIT(8 + i)) ? right : 0) + ((mainSoundCntL & BIT(12 + i)) ? left : 0));
    static const int shifts[] = { 2, 1, 0, 0 };
    return (sum / 14) >> shifts[mainSoundCntH & 0x0003];
}
