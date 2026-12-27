// A GBA's sound on its way to a 3DS. Packets get lost, and there's no time to ask for them again, so each is sent three times.
// Samples are numbered, so that every one has its place whatever arrives. Nothing here needs a console
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>

static const uint8_t SOUND = 8; // As a packet's first byte. After a zero come how many words follow (2 bytes) and the first sample's number (4)
static const int SOUND_START = 8, SOUND_WORDS = 730;
// A word is how often a sample comes again (6 bits) and the sample (10 bits, with its sign), as a GBA holds most of them for a while

class SoundSender {
public:
    void add(int sample) { // From one thread
        if (in - out < SIZE) samples[in % SIZE] = std::clamp(sample, -512, 511), in++;
    }
    void forget() { // From the thread that sends, as the rest
        out = in.load();
        for (Kept &k : kept) k.left = 0;
    }
    template <typename Send> void round(Send send) {
        // Four times in each frame
        if (in != out) pack(kept[next++ % 4]);
        for (Kept &k : kept)
            if (k.left > 0) k.left--, send(k.data, k.size);
    }

private:
    static const uint32_t SIZE = 4096;
    int16_t samples[SIZE];
    std::atomic<uint32_t> in{ 0 }, out{ 0 };
    uint32_t next = 0;
    struct Kept {
        alignas(64) uint8_t data[SOUND_START + SOUND_WORDS * 2];
        int size = 0, left = 0;
    } kept[4];

    void pack(Kept &k) {
        uint32_t at = out;
        const uint32_t end = in, first = at;
        int words = 0;
        while (at != end && words < SOUND_WORDS) {
            const int16_t s = samples[at % SIZE];
            int again = 0;
            for (at++; at != end && again < 63 && samples[at % SIZE] == s; at++) again++;
            const uint16_t word = again << 10 | (s & 1023);
            k.data[SOUND_START + words * 2] = word >> 8;
            k.data[SOUND_START + words * 2 + 1] = word;
            words++;
        }
        const uint8_t head[SOUND_START] = { SOUND, 0, uint8_t(words >> 8), uint8_t(words), uint8_t(first >> 24), uint8_t(first >> 16),
            uint8_t(first >> 8), uint8_t(first) };
        memcpy(k.data, head, sizeof(head));
        k.size = SOUND_START + words * 2;
        k.left = 3;
        out = at;
    }
};

// Puts them into a ring that's played round and round. `playing` is how many samples were played since it began
class SoundReceiver {
public:
    static const int RING = 8192, AHEAD = 1400, LOUDER = 48;
    int16_t *ring = nullptr;
    uint32_t begun = 0, holes = 0; // How often it began or ran dry, and samples that never came

    void restart() { // The ring is played from its start again
        memset(ring, 0, RING * 2);
        any = false;
        cleaned = 0;
    }
    void clean(uint32_t playing) { // What was played, or it would come again
        for (; int32_t(playing - cleaned) > 0; cleaned++) ring[cleaned % RING] = 0;
    }
    void read(const uint8_t *data, int size, uint32_t playing) {
        if (size < SOUND_START) return;
        const int words = data[2] << 8 | data[3];
        const uint32_t first = uint32_t(data[4]) << 24 | data[5] << 16 | data[6] << 8 | data[7];
        if (size < SOUND_START + words * 2) return;
        clean(playing);
        const int32_t lead = first + offset - playing;
        if (!any || (int32_t(first - end) >= 0 && (lead < 64 || lead > RING - 2 * AHEAD))) {
            offset = playing + AHEAD - first;
            any = true;
            begun++;
            end = first;
        }
        else if (int32_t(first - end) > 0) holes += first - end;
        uint32_t at = first + offset;
        for (int i = 0; i < words; i++) {
            const int word = data[SOUND_START + i * 2] << 8 | data[SOUND_START + i * 2 + 1];
            const int16_t s = ((word & 1023) ^ 512) - 512;
            for (int again = word >> 10; again >= 0; again--, at++)
                if (int32_t(at - playing) > 0 && int32_t(at - playing) < RING) ring[at % RING] = s * LOUDER;
        }
        if (int32_t(at - offset - end) > 0) end = at - offset;
    }
    bool over(uint32_t playing) const { return !any || int32_t(playing - end - offset) > 0; } // Everything was played

private:
    bool any = false;
    uint32_t offset = 0, end = 0, cleaned = 0;
};
