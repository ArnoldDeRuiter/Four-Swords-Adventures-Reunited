// The TV's sound on its way to a 3DS that wants it: 32000 samples a second for each side, a quarter as large (IMA ADPCM), in blocks of 8 ms.
// Each packet has the newest four blocks, two of them new, so each block is sent twice. After them comes the one before those, a third time,
// as there's room for one more. 1.1.0 doesn't look at that. Nothing here needs a console
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>

static const uint8_t MUSIC_PART = 11; // As a packet's first byte. After three zeros comes the first block's number (4)
static const int MUSIC_RATE = 32000, MUSIC_SAMPLES = 256, MUSIC_START = 8, MUSIC_BLOCKS = 4;
static const int MUSIC_BLOCK = 2 * (4 + MUSIC_SAMPLES / 2); // For each side its state (4), then a half byte for each sample

struct Adpcm { // What both sides follow
    int value = 0, index = 0;
    int next(int code) {
        const int by = (step() * (2 * (code & 7) + 1)) >> 3;
        value = std::clamp(code & 8 ? value - by : value + by, -32768, 32767);
        index = std::clamp(index + CHANGES[code & 7], 0, 88);
        return value;
    }
    int code(int sample) { // The one that comes closest
        const int off = sample - value, code = std::min(std::abs(off) * 4 / step(), 7) | (off < 0 ? 8 : 0);
        next(code);
        return code;
    }

private:
    int step() const { return STEPS[index]; }
    static constexpr int8_t CHANGES[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
    static constexpr int16_t STEPS[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
        118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552,
        1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
        15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };
};

class MusicSender {
public:
    void add(const int16_t *rightAndLeft, int count) { // From one thread
        for (int i = 0; i < count && in - out < SIZE; i++, in++) samples[in % SIZE][0] = rightAndLeft[i * 2 + 1], samples[in % SIZE][1] = rightAndLeft[i * 2];
    }
    void forget() { out = in.load(); } // From the thread that sends, as the next
    static const int SIZE_OF_ALL = MUSIC_START + (MUSIC_BLOCKS + 1) * MUSIC_BLOCK;
    int packet(uint8_t *to) { // Its size, or 0 if it isn't time for one
        if (in - out < MUSIC_SAMPLES * 2) return 0;
        if (in - out > SIZE / 2) out = in - MUSIC_SAMPLES * 2; // It couldn't send for long
        for (int i = 0; i < 2; i++) {
            pack(blocks[number % KEPT]);
            number++;
        }
        const uint32_t first = number - MUSIC_BLOCKS;
        const uint8_t head[MUSIC_START] = { MUSIC_PART, 0, 0, 0, uint8_t(first >> 24), uint8_t(first >> 16), uint8_t(first >> 8), uint8_t(first) };
        memcpy(to, head, MUSIC_START);
        for (int i = 0; i < MUSIC_BLOCKS; i++) memcpy(to + MUSIC_START + i * MUSIC_BLOCK, blocks[(first + i) % KEPT], MUSIC_BLOCK);
        memcpy(to + MUSIC_START + MUSIC_BLOCKS * MUSIC_BLOCK, blocks[(first - 1) % KEPT], MUSIC_BLOCK);
        return SIZE_OF_ALL;
    }

private:
    static const uint32_t SIZE = 4096;
    int16_t samples[SIZE][2];
    std::atomic<uint32_t> in{ 0 }, out{ 0 };
    static const int KEPT = 8;
    uint32_t number = KEPT;
    Adpcm sides[2];
    uint8_t blocks[KEPT][MUSIC_BLOCK] = {};

    void pack(uint8_t *to) {
        const uint32_t from = out;
        for (int side = 0; side < 2; side++) {
            Adpcm &a = sides[side];
            *to++ = a.value >> 8, *to++ = a.value, *to++ = a.index, *to++ = 0;
            for (int i = 0; i < MUSIC_SAMPLES; i += 2) {
                const int low = a.code(samples[(from + i) % SIZE][side]);
                *to++ = low | a.code(samples[(from + i + 1) % SIZE][side]) << 4;
            }
        }
        out = from + MUSIC_SAMPLES;
    }
};

// Puts them into two rings that are played round and round. `playing` is how many samples were played since that began
class MusicReceiver {
public:
    static const int RING = 8192, AHEAD = 2880, MOST_AHEAD = 3840; // 90 ms, as some packets take that long, and up to 120 after it ran dry
    int16_t *rings[2] = {};
    uint32_t begun = 0, holes = 0; // How often it began or ran dry, and blocks that never came

    void restart() {
        for (int16_t *r : rings) memset(r, 0, RING * 2);
        any = false;
    }
    bool quiet() { // Once it ran dry: silence until the next packet, or old sound would come round again. False if it's so already
        if (!any) return false;
        restart();
        ahead = std::min(ahead + 480, int(MOST_AHEAD)), calm = 0;
        return true;
    }
    void read(const uint8_t *data, int size, uint32_t playing) {
        if (size < MUSIC_START + MUSIC_BLOCKS * MUSIC_BLOCK) return;
        const uint32_t first = uint32_t(data[4]) << 24 | data[5] << 16 | data[6] << 8 | data[7];
        if (!any || over(playing) || int32_t(first - next) > 30 || int32_t(first - next) < -30) {
            // Only the two new ones, or it would begin with old ones
            any = true;
            begun++;
            next = first + 2;
            end = playing + ahead - 2 * MUSIC_SAMPLES;
            lead = ahead;
            softly = true;
        }
        const bool older = size >= MusicSender::SIZE_OF_ALL;
        for (; int32_t(first - older - next) > 0; next++) holes++, end += MUSIC_SAMPLES, softly = true; // The end of the last one faded away there
        if (older && next == first - 1) next++, block(data + MUSIC_START + MUSIC_BLOCKS * MUSIC_BLOCK, playing);
        for (int i = 0; i < MUSIC_BLOCKS; i++) {
            if (first + i != next) continue;
            next++;
            block(data + MUSIC_START + i * MUSIC_BLOCK, playing);
        }
    }
    bool over(uint32_t playing) const { return !any || int32_t(end - playing) < 32; } // Everything was played

private:
    static const int FADE = 64, QUIET = 640;
    bool any = false;
    uint32_t next = 0, end = 0;
    int lead = AHEAD, ahead = AHEAD, calm = 0; // Calm: blocks since it last ran dry
    bool softly = false; // The next one comes after silence

    void block(const uint8_t *from, uint32_t playing) {
        // Both consoles' clocks differ a little, so now and then a block gets a sample more or less
        if (++calm % 3750 == 0) ahead = std::max(ahead - 160, int(AHEAD)); // Each 30 seconds
        lead += (int(end + MUSIC_SAMPLES - playing) - lead) / 16;
        const int by = lead < ahead - 300 ? 1 : lead > ahead + 300 ? -1 : 0;
        if (int32_t(end - playing) > RING - 2 * QUIET) return; // No room
        for (int side = 0; side < 2; side++) {
            Adpcm a;
            a.value = int16_t(from[0] << 8 | from[1]);
            a.index = std::min<int>(from[2], 88);
            from += 4;
            int16_t *const ring = rings[side];
            uint32_t at = end;
            for (int i = 0; i < MUSIC_SAMPLES; i += 2, from++) {
                ring[at++ % RING] = a.next(*from & 15);
                ring[at++ % RING] = a.next(*from >> 4);
            }
            if (softly)
                for (int i = 0; i < FADE; i++) ring[(end + i) % RING] = ring[(end + i) % RING] * i / FADE;
            at += by;
            if (by > 0) ring[(at - 1) % RING] = a.value;
            // What comes after it, if the next one never does
            for (int i = 1; i <= FADE; i++) ring[at++ % RING] = a.value * (FADE - i) / FADE;
            for (int i = FADE; i < QUIET; i++) ring[at++ % RING] = 0;
        }
        end += MUSIC_SAMPLES + by;
        softly = false;
    }
};
