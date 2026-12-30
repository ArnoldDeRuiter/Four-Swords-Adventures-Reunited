// A GBA's screen on its way to a 3DS. Only tiles of 8 by 8 dots that changed are sent. Each packet can be read by itself, and the
// 3DS says which ones arrived: what was in a lost one is sent again, as it looks by then. So nothing ever waits for an old packet.
// Changes are small, so while many get lost each packet also goes out a second time a moment later
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>
#include "squeeze.h"

static const int ACROSS = 30, DOWN = 20, TILES = ACROSS * DOWN, DOTS = 64;
#ifndef SCREEN_PACKET
#define SCREEN_PACKET 1476 // Bytes, of the 1478 there's room for. Less on a LAN (companion/lan.h)
#endif
static const int PACKET = SCREEN_PACKET;

enum : uint8_t { SCREEN = 5, ARRIVED = 6 }; // The kinds of packets, after those in link.h
struct ScreenHead { // All numbers are big-endian. Then come the tiles: their place and way in 16 bits, and then the data
    uint8_t type, last; // Last: 2 if all that changed in the GBA's picture is sent with this, else 1. 1.1.0 has 0. And 128 if it's packed: then comes the
    // size of the tiles in 16 bits, and those in fewer bytes (Squeeze::differ). Fewer bits as well (tighten) would save 12% more, but took a 3DS twice as long to read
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
    int atOnce = 12; // So many may be on their way
    bool packs = false; // The 3DS knows packed ones
    bool twice() const { return careful > 0; }
    uint32_t made = 0, bytes = 0, unpacked = 0, copied = 0; // For the log: packets, their bytes, what those would be if they weren't packed, and packets that went a second time

    void restart() {
        // The packets' numbers go on, or a 3DS that's still there would take the new ones for old
        std::fill_n(state, TILES, CHANGED);
        next = 0;
        copies[0].count = copies[1].count = repeated = 0;
    }

    void moment() {
        // Before each round of sending: the packets of the last one are due again
        // But when much changes, new packets are worth more than copies
        if (copies[current].count > 1 || !twice()) copies[current].count = 0;
        if (careful) careful--;
        current ^= 1;
        copies[current].count = repeated = 0;
    }

    bool halfway() const { return std::find(state, state + TILES, CHANGED) != state + TILES; } // Some of the last picture wasn't sent yet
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
            copied++;
            return last.sizes[repeated++];
        }
        // Only so many are on their way at once: more would wait in line, and be old when they arrive
        if (int32_t(number - answered) >= atOnce && now - sentAt[number % 256] < std::max<uint32_t>(40000, delay * 2)) return 0;
        uint8_t *to = packet + sizeof(ScreenHead);
        int count = 0;
        bool more = false;
        const auto gather = [&](uint8_t *end) {
            count = 0, more = false;
            for (int i = 0; i < TILES; i++) {
                const int t = (next + i) % TILES;
                if (state[t] != CHANGED) continue;
                const int size = write(t, to, end - to, count);
                if (!size) {
                    after = t, more = true;
                    break;
                }
                to += size;
                inPacket[count++] = t;
            }
        };
        bool packed = false;
        int was = 0;
        for (int tries = 0; packs && !packed && tries < 3; tries++) {
            // As many tiles as should fit once they're packed
            loose.resize(std::min(PACKET * 6, std::max(PACKET, int(PACKET * ratio))));
            to = loose.data();
            gather(to + loose.size());
            const int size = to - loose.data();
            if (size < 200) break; // Not worth it
            loose.resize(size), tight.clear();
            Squeeze::differ(none, loose, tight, room);
            const float is = float(size) / tight.size();
            if (int(sizeof(ScreenHead)) + 2 + int(tight.size()) > PACKET) {
                ratio = std::max(1.0f, std::min(ratio, is) * 0.94f);
                if (int(PACKET * ratio) <= PACKET) break;
                continue;
            }
            if (int(tight.size()) + 2 >= size) break;
            if (more) ratio = ratio * 0.5f + is * 0.97f * 0.5f;
            packed = true, was = size - 2 - int(tight.size());
            to = packet + sizeof(ScreenHead);
            put(to, size);
            memcpy(to, tight.data(), tight.size()), to += tight.size();
        }
        if (!packed) to = packet + sizeof(ScreenHead), gather(packet + PACKET);
        if (!count) return 0;
        if (more) next = after;
        number++;
        for (int i = 0; i < count; i++) state[inPacket[i]] = SENT, sentIn[inPacket[i]] = number;
        sentAt[number % 256] = now;
        made++, bytes += to - packet, unpacked += to - packet + was;
        const ScreenHead head = { SCREEN, uint8_t((more ? 1 : 2) | (packed ? 128 : 0)), big(uint16_t(count)), big(number) };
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
            // How many never come: those a few before the newest one should be there. A copy hides that, so without them it's tried again after a while
            if (newest - settled > 100) settled = newest - 5;
            for (; int32_t(newest - 4 - settled) > 0; ) {
                const uint32_t ago = newest - ++settled;
                missing += ((big(a.before[ago / 32]) >> ago % 32 & 1 ? 0.0f : 1.0f) - missing) / 256; // A few in a row mean nothing
            }
            if (missing > 0.05f) careful = 2400, missing = 0; // 10 seconds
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
    int inPacket[TILES], next = 0, after = 0;
    uint32_t settled = 0;
    float missing = 0; // Which part of them got lost lately
    int careful = 0; // For how many moments each packet goes out twice
    // For packing
    std::vector<uint8_t> loose, tight;
    const std::vector<uint8_t> none;
    Squeeze::Room room = { {}, {}, {}, 10 };
    float ratio = 1.4f; // How much smaller they got lately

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
    bool whole = false; // The last packet was the last of its picture

    void restart() {
        packets = newest = 0, whole = false;
        memset(before, 0, sizeof(before)), memset(shown, 0, sizeof(shown)), memset(made, 0, sizeof(made));
    }

    static uint16_t same(uint16_t c) { return c; }
    template <typename Draw> void read(const uint8_t *packet, int size, Draw draw, uint16_t (*color)(uint16_t) = same) {
        // Calls draw(tile, its 64 dots) for each one that isn't older than what's shown. Color: as the screen has it, as there are far fewer colors than dots
        ScreenHead head;
        if (size < int(sizeof(head))) return;
        memcpy(&head, packet, sizeof(head));
        const uint32_t number = big(head.number);
        packets++;
        whole = (head.last & 127) != 1;
        const uint8_t *from = packet + sizeof(head), *end = packet + size;
        if (head.last & 128) {
            if (size < int(sizeof(head)) + 2) return;
            const uint32_t all = from[0] << 8 | from[1];
            if (all > sizeof(loose) || !Squeeze::undo(nullptr, 0, from + 2, end - from - 2, loose, all, true)) return;
            from = loose, end = loose + all;
        }
        note(number);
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
                for (int k = 0; k < DOTS; k++) dots[k] = color(get());
            else {
                uint16_t colors[16] = {};
                const int used = way == PLAIN ? 1 : std::min<int>(get(), 16);
                for (int k = 0; k < used; k++) colors[k] = color(get());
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
    uint8_t loose[PACKET * 6];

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
template <uint16_t UPPER = 0x7BDE> inline uint16_t mixed(uint16_t a, uint16_t b) { return (a & b) + (((a ^ b) & UPPER) >> 1); } // All but each color's lowest bit
template <uint16_t UPPER = 0x7BDE> inline void enlarge(const uint16_t *dots, uint16_t *to) {
    uint16_t wide[8][12];
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 4; x++) {
            const uint16_t a = dots[y * 8 + x * 2], b = dots[y * 8 + x * 2 + 1];
            wide[y][x * 3] = a;
            wide[y][x * 3 + 1] = mixed<UPPER>(a, b);
            wide[y][x * 3 + 2] = b;
        }
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 12; x++) {
            const uint16_t a = wide[y * 2][x], b = wide[y * 2 + 1][x];
            to[y * 36 + x] = a;
            to[y * 36 + 12 + x] = mixed<UPPER>(a, b);
            to[y * 36 + 24 + x] = b;
        }
}
