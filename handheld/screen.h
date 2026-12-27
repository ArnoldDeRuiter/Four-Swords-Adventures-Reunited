// A GBA's screen on its way to a 3DS. Only tiles of 8 by 8 dots that changed are sent. Each packet can be read by itself, and the
// 3DS says which ones arrived: what was in a lost one is sent again, as it looks by then. So nothing ever waits for an old packet.
// About one in nine is lost, and changes are small, so each packet also goes out a second time a moment later
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>

static const int ACROSS = 30, DOWN = 20, TILES = ACROSS * DOWN, DOTS = 64;
static const int PACKET = 1476; // Bytes, of the 1478 there's room for

enum : uint8_t { SCREEN = 5, ARRIVED = 6 }; // The kinds of packets, after those in link.h
struct ScreenHead { // All numbers are big-endian. Then come the tiles: their place and way in 16 bits, and then the data
    uint8_t type, unused;
    uint16_t tiles;
    uint32_t number; // The packet's, from 1
};
struct Arrived {
    uint8_t type, unused[3];
    uint32_t newest, before[4]; // A bit for each of the 128 packets up to the newest, which is the lowest bit of the first
};
enum Way { PLAIN, TWO, FOUR, SIXTEEN, ALL, REPEATED }; // How many colors, or the same as an earlier tile of the packet

inline uint32_t big(uint32_t v) {
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return v;
#else
    return __builtin_bswap32(v);
#endif
}
inline uint16_t big(uint16_t v) { return __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__ ? v : __builtin_bswap16(v); }

class ScreenSender {
public:
    uint32_t number = 0, lost = 0; // Packets so far, and tiles that had to be sent again

    void restart() {
        // The packets' numbers go on, or a 3DS that's still there would take the new ones for old
        std::fill_n(state, TILES, CHANGED);
        next = 0;
        copies[0].count = copies[1].count = repeated = 0;
    }

    void moment() {
        // Before each round of sending: the packets of the last one are due again
        // But when much changes, new packets are worth more than copies
        if (copies[current].count > 1) copies[current].count = 0;
        current ^= 1;
        copies[current].count = repeated = 0;
    }

    int look(const uint32_t *picture) {
        // Notes what's different in a new picture: 160 rows of 256, of which 240 are used. Returns how many tiles
        int changes = 0;
        for (int t = 0; t < TILES; t++) {
            const uint32_t *from = picture + (t / ACROSS * 256 + t % ACROSS) * 8;
            uint16_t *to = tiles[t];
            uint32_t different = 0;
            for (int y = 0; y < 8; y++, from += 256, to += 8)
                for (int x = 0; x < 8; x++) {
                    const uint16_t c = from[x] & 0x7FFF;
                    different |= c ^ to[x];
                    to[x] = c;
                }
            if (different) state[t] = CHANGED, changes++;
        }
        return changes;
    }

    int fill(uint8_t *packet, uint32_t now) {
        // Makes the next packet and returns its size, or 0 if the 3DS has everything or it's on its way
        const Copies &last = copies[current ^ 1];
        if (repeated < last.count) {
            memcpy(packet, last.packets[repeated], last.sizes[repeated]);
            return last.sizes[repeated++];
        }
        // Only so many are on their way at once: more would wait in line, and be old when they arrive
        if (int32_t(number - answered) >= 12 && now - sentAt[number % 256] < std::max<uint32_t>(40000, delay * 2)) return 0;
        uint8_t *to = packet + sizeof(ScreenHead);
        int count = 0;
        for (int i = 0; i < TILES; i++) {
            const int t = (next + i) % TILES;
            if (state[t] != CHANGED) continue;
            const int size = write(t, to, packet + PACKET - to, count);
            if (!size) {
                next = t;
                break;
            }
            to += size;
            inPacket[count++] = t;
        }
        if (!count) return 0;
        number++;
        for (int i = 0; i < count; i++) state[inPacket[i]] = SENT, sentIn[inPacket[i]] = number;
        sentAt[number % 256] = now;
        const ScreenHead head = { SCREEN, 0, big(uint16_t(count)), big(number) };
        memcpy(packet, &head, sizeof(head));
        Copies &c = copies[current];
        if (c.count < MOST) {
            memcpy(c.packets[c.count], packet, to - packet);
            c.sizes[c.count++] = to - packet;
        }
        return to - packet;
    }

    void arrived(const Arrived &a, uint32_t now) {
        const uint32_t newest = big(a.newest);
        if (int32_t(newest - answered) > 0 && int32_t(number - newest) >= 0 && number - newest < 256) {
            answered = newest;
            delay = (delay * 7 + std::min<uint32_t>(now - sentAt[newest % 256], 300000)) / 8;
        }
        for (int t = 0; t < TILES; t++) {
            if (state[t] != SENT) continue;
            const int32_t ago = newest - sentIn[t];
            if (ago < 0) continue;
            if (ago < 128 && big(a.before[ago / 32]) >> ago % 32 & 1) state[t] = THERE;
            else if (ago >= 2 && now - sentAt[sentIn[t] % 256] > std::max<uint32_t>(12000, delay * 5 / 4)) state[t] = CHANGED, lost++; // Later ones are there, and its copy would be
        }
    }
    void waitedLong(uint32_t now, uint32_t most) {
        // Nothing later was sent that would show it's lost. With much in line, answers take longer
        most = std::max(most, delay * 2);
        for (int t = 0; t < TILES; t++)
            if (state[t] == SENT && now - sentAt[sentIn[t] % 256] > most) state[t] = CHANGED, lost++;
    }
    bool allThere() const {
        return std::all_of(state, state + TILES, [](uint8_t s) { return s == THERE; });
    }

private:
    enum : uint8_t { CHANGED, SENT, THERE };
    uint16_t tiles[TILES][DOTS] = {};
    uint8_t state[TILES] = {};
    uint32_t sentIn[TILES] = {}, sentAt[256] = {};
    uint32_t answered = 0, delay = 10000; // The newest packet that the 3DS had, and how long answers take, in microseconds
    int inPacket[TILES], next = 0;

    static const int MOST = 8;
    struct Copies {
        int count, sizes[MOST];
        uint8_t packets[MOST][PACKET];
    } copies[2] = {};
    int current = 0, repeated = 0;

    static void put(uint8_t *&to, uint16_t v) {
        *to++ = v >> 8;
        *to++ = v;
    }
    int write(int t, uint8_t *to, int room, int before) const {
        const uint16_t *dots = tiles[t];
        uint8_t *const start = to;
        for (int i = std::max(0, before - 64); i < before; i++)
            if (!memcmp(tiles[inPacket[i]], dots, sizeof(tiles[t]))) {
                if (room < 4) return 0;
                put(to, t | REPEATED << 12);
                put(to, i);
                return 4;
            }
        uint16_t colors[16];
        uint8_t which[DOTS];
        int count = 0, last = 0;
        for (int i = 0; i < DOTS && count <= 16; i++) {
            const uint16_t c = dots[i];
            if (!count || colors[last] != c) {
                for (last = 0; last < count && colors[last] != c; last++) {}
                if (last == count) {
                    if (count == 16) {
                        count = 17;
                        break;
                    }
                    colors[count++] = c;
                }
            }
            which[i] = last;
        }
        const int way = count == 1 ? PLAIN : count == 2 ? TWO : count <= 4 ? FOUR : count <= 16 ? SIXTEEN : ALL;
        static const int bits[] = { 0, 1, 2, 4 };
        if (room < (way == ALL ? 2 + DOTS * 2 : 4 + count * 2 + bits[way] * 8)) return 0;
        put(to, t | way << 12);
        if (way == ALL) {
            for (int i = 0; i < DOTS; i++) put(to, dots[i]);
            return to - start;
        }
        if (way != PLAIN) put(to, count);
        for (int i = 0; i < count; i++) put(to, colors[i]);
        if (way != PLAIN)
            for (int i = 0; i < DOTS;) {
                int byte = 0;
                for (int k = 0; k < 8; k += bits[way]) byte = byte << bits[way] | which[i++];
                *to++ = byte;
            }
        return to - start;
    }
};

class ScreenReceiver {
public:
    uint32_t packets = 0;

    void restart() {
        memset(this, 0, sizeof(*this));
    }

    template <typename Draw> void read(const uint8_t *packet, int size, Draw draw) {
        // Calls draw(tile, its 64 dots) for each one that isn't older than what's shown
        ScreenHead head;
        if (size < int(sizeof(head))) return;
        memcpy(&head, packet, sizeof(head));
        const uint32_t number = big(head.number);
        note(number);
        packets++;
        const uint8_t *from = packet + sizeof(head), *const end = packet + size;
        auto get = [&]() -> uint16_t {
            if (end - from < 2) return 0;
            from += 2;
            return from[-2] << 8 | from[-1];
        };
        const int count = std::min<int>(big(head.tiles), TILES);
        for (int i = 0; i < count && end - from >= 4; i++) {
            const uint16_t first = get();
            const int t = first & 0xFFF, way = first >> 12;
            uint16_t *dots = made[i];
            if (way == REPEATED) memcpy(dots, made[std::min<int>(get(), i)], sizeof(made[i]));
            else if (way == ALL)
                for (int k = 0; k < DOTS; k++) dots[k] = get();
            else {
                uint16_t colors[16] = {};
                const int used = way == PLAIN ? 1 : std::min<int>(get(), 16);
                for (int k = 0; k < used; k++) colors[k] = get();
                const int bits = way == PLAIN ? 0 : way == TWO ? 1 : way == FOUR ? 2 : 4;
                if (end - from < bits * 8) return;
                if (!bits) std::fill_n(dots, DOTS, colors[0]);
                else
                    for (int k = 0; k < DOTS; from++)
                        for (int shift = 8 - bits; shift >= 0; shift -= bits) dots[k++] = colors[*from >> shift & ((1 << bits) - 1)];
            }
            if (t >= TILES || int32_t(number - shown[t]) <= 0) continue;
            shown[t] = number;
            draw(t, dots);
        }
    }
    Arrived tell() const {
        Arrived a = { ARRIVED, {}, big(newest), {} };
        for (int i = 0; i < 4; i++) a.before[i] = big(before[i]);
        return a;
    }

private:
    uint32_t newest, before[4], shown[TILES];
    uint16_t made[TILES][DOTS];

    void note(uint32_t number) {
        if (int32_t(number - newest) >= 128) memset(before, 0, sizeof(before)), newest = number;
        for (; int32_t(number - newest) > 0; newest++) {
            for (int i = 3; i > 0; i--) before[i] = before[i] << 1 | before[i - 1] >> 31;
            before[0] <<= 1;
        }
        const uint32_t ago = newest - number;
        if (ago < 128) before[ago / 32] |= 1u << ago % 32;
    }
};

// Half as large again: every two dots become three, the middle one a mix of both. That stays within each tile, so 8 by 8 dots
// always make 12 by 12
inline uint16_t mixed(uint16_t a, uint16_t b) { return (a & b) + (((a ^ b) & 0x7BDE) >> 1); }
inline void enlarge(const uint16_t *dots, uint16_t *to) {
    uint16_t wide[8][12];
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 4; x++) {
            const uint16_t a = dots[y * 8 + x * 2], b = dots[y * 8 + x * 2 + 1];
            wide[y][x * 3] = a;
            wide[y][x * 3 + 1] = mixed(a, b);
            wide[y][x * 3 + 2] = b;
        }
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 12; x++) {
            const uint16_t a = wide[y * 2][x], b = wide[y * 2 + 1][x];
            to[y * 36 + x] = a;
            to[y * 36 + 12 + x] = mixed(a, b);
            to[y * 36 + 24 + x] = b;
        }
}
