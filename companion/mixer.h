// The GBA's sound and the TV's together, at the rate of the device's own sound
#pragma once
#include <algorithm>
#include "player.h"

class DeviceMixer {
public:
    DeviceMixer(CompanionPlayer &player) : player(player) {}
    void begin(int rate) {
        gba.step = double(CompanionPlayer::SOUND_RATE) / rate;
        tv.step = double(TvOnDevice::SOUND_RATE) / rate;
    }
    void fill(int16_t *leftAndRight, int count) {
        for (int i = 0; i < count; i++) {
            gba.next([this](int16_t *sample) { player.hear(sample, 1); });
            tv.next([this](int16_t *both) { player.tv.hear(both, 1); });
            for (int side = 0; side < 2; side++) leftAndRight[i * 2 + side] = int16_t(std::clamp(gba.now(0) + tv.now(side), -32768, 32767));
        }
    }

private:
    CompanionPlayer &player;
    template <int SIDES> struct Source { // At a rate of its own
        double step = 1, at = 0; // Between the last two samples
        int16_t before[SIDES] = {}, after[SIDES] = {};
        template <typename Hear> void next(Hear hear) {
            for (at += step; at >= 1; at--) memcpy(before, after, sizeof(before)), hear(after);
        }
        int now(int side) const { return int(before[side] + (after[side] - before[side]) * at); }
    };
    Source<1> gba;
    Source<2> tv;
};
