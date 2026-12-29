// Makes data smaller by pointing back to where the same bytes were before. It may also point into other data that the receiver has already,
// so a picture whose colors changed, or a map with one other tile, takes only a few bytes. Quick to undo, which is what a 3DS needs
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace Squeeze {
// One byte: how many bytes come as they are (4 bits) and how many to repeat, less 4 (4 bits). 15 means that more bytes follow, each added, until
// one isn't 255. Then those bytes, and how far back the others are (3 bytes). At the end there are none to repeat, and no distance
static const int LEAST = 4;
inline void length(std::vector<uint8_t> &to, uint32_t n) {
    for (; n >= 255; n -= 255) to.push_back(255);
    to.push_back(n);
}
// Only for one thread. `before` stands right before the data. 
static const int BITS = 13;
// Two bytes for how far back something is only reach 64 KB. In large data the same things are mostly at about the same place in the data before, so
// with `far` half of the numbers count from there. Only for data before of more than LARGE bytes
static const uint32_t HALF = 32768, LARGE = 49152;
inline void squeeze(const uint8_t *before, uint32_t beforeSize, const uint8_t *data, uint32_t size, std::vector<uint8_t> &to) {
    static std::vector<uint8_t> all;
    static std::vector<int32_t> table;
    all.resize(beforeSize + size + 4);
    if (beforeSize) memcpy(all.data(), before, beforeSize);
    if (size) memcpy(all.data() + beforeSize, data, size);
    table.assign(1 << BITS, -1);
    const uint8_t *const d = all.data();
    const auto four = [&](uint32_t i) { uint32_t v; memcpy(&v, d + i, 4); return v; };
    const auto place = [&](uint32_t v) { return v * 2654435761u >> (32 - BITS); };
    for (uint32_t i = 0; i + 4 <= beforeSize; i++) table[place(four(i))] = i;
    const uint32_t end = beforeSize + size;
    uint32_t from = beforeSize, i = from;
    const auto put = [&](uint32_t plain, uint32_t again, uint32_t back) {
        const uint32_t more = again ? again - LEAST : 0;
        to.push_back(std::min<uint32_t>(plain, 15u) << 4 | std::min<uint32_t>(more, 15u));
        if (plain >= 15) length(to, plain - 15);
        to.insert(to.end(), d + from, d + from + plain);
        if (!again) return;
        to.push_back(back >> 16), to.push_back(back >> 8), to.push_back(back);
        if (more >= 15) length(to, more - 15);
    };
    while (i + 4 <= end) {
        const uint32_t v = four(i), at = place(v);
        int32_t was = table[at];
        table[at] = i;
        if (beforeSize && (was < 0 || four(was) != v) && beforeSize == size && four(i - size) == v) was = i - size; // At the same place in the other data
        if (was < 0 || i - was >= 1 << 24 || four(was) != v) {
            i++;
            continue;
        }
        uint32_t n = 4;
        while (i + n < end && d[was + n] == d[i + n]) n++;
        put(i - from, n, i - was);
        for (uint32_t k = i + 1; k + 4 <= end && k < i + n; k += 3) table[place(four(k))] = k;
        from = i += n;
    }
    put(end - from, 0, 0);
}
// `to` has room for size bytes. False if the data makes no sense
inline bool undo(const uint8_t *before, uint32_t beforeSize, const uint8_t *p, uint32_t packed, uint8_t *to, uint32_t size, bool near = false, bool far = false) { // Near: from differ(). Far: as it was told, too
    const uint8_t *const end = p + packed;
    uint32_t at = 0;
    const auto more = [&](uint32_t &n) {
        uint8_t b;
        do {
            if (p >= end) return false;
            n += b = *p++;
        } while (b == 255);
        return true;
    };
    const auto copy = [](uint8_t *to, const uint8_t *from, uint32_t n) { // Most are short. May write up to 3 bytes more
        for (uint32_t i = 0; i < n; i += 4) {
            uint32_t v;
            memcpy(&v, from + i, 4), memcpy(to + i, &v, 4);
        }
    };
    while (p < end) {
        const uint8_t first = *p++;
        uint32_t plain = first >> 4, again = first & 15;
        if (plain == 15 && !more(plain)) return false;
        if (plain > uint32_t(end - p) || plain > size - at) return false;
        if (plain <= 32 && end - p >= int(plain) + 4 && size - at >= plain + 4) copy(to + at, p, plain);
        else memcpy(to + at, p, plain);
        p += plain, at += plain;
        if (p == end) break;
        if (end - p < 3 - near) return false;
        uint32_t back = near ? p[0] << 8 | p[1] : p[0] << 16 | p[1] << 8 | p[2];
        if (far && back >= HALF) back += beforeSize - HALF - HALF / 2;
        p += 3 - near;
        if (again == 15 && !more(again)) return false;
        again += LEAST;
        if (!back || back > at + beforeSize || again > size - at) return false;
        uint32_t left = again;
        while (left && back > at) { // From the other data
            const uint32_t from = beforeSize - (back - at), n = std::min(left, back - at);
            memcpy(to + at, before + from, n);
            at += n, left -= n;
        }
        const uint8_t *from = to + at - back;
        if (left <= 32 && back >= 4 && size - at >= left + 4) copy(to + at, from, left), at += left;
        else if (back >= left) memcpy(to + at, from, left), at += left;
        else for (; left; left--) to[at++] = *from++;
    }
    return at == size;
}

// The same for something that's nearly like `before`, with only 2 bytes for how far back, and a more thorough look for what's the same
struct Room { // What it needs meanwhile. Each thread has one of its own
    std::vector<uint8_t> all;
    std::vector<int32_t> table, last; // Where each kind of four bytes was last, and for each place the one before
    int ways = 13; // Fewer for small data, as the table is cleared each time
};
inline void differ(const std::vector<uint8_t> &before, const std::vector<uint8_t> &data, std::vector<uint8_t> &to, Room &room, bool far = false) {
    static const uint32_t TRIES = 4, FAR = 65535;
    const uint32_t WAYS = room.ways;
    auto &all = room.all;
    auto &table = room.table, &last = room.last;
    const uint32_t start = before.size(), end = start + data.size();
    all.resize(end + 4);
    if (start) memcpy(all.data(), before.data(), start);
    if (end > start) memcpy(all.data() + start, data.data(), end - start);
    table.assign(1 << WAYS, -1), last.resize(end + 4);
    const uint8_t *const d = all.data();
    const auto place = [&](uint32_t i) { uint32_t v; memcpy(&v, d + i, 4); return v * 2654435761u >> (32 - WAYS); };
    const auto add = [&](uint32_t i) { if (i + 4 <= end) { const uint32_t k = place(i); last[i] = table[k], table[k] = i; } };
    const auto same = [&](uint32_t a, uint32_t b) { uint32_t n = 0; while (b + n < end && d[a + n] == d[b + n]) n++; return n; };
    const auto length = [&](uint32_t n) { for (; n >= 255; n -= 255) to.push_back(255); to.push_back(n); };
    const uint32_t least = start - HALF / 2; // The first that counts from there
    const auto reaches = [&](uint32_t n) { return far ? n < HALF || n - least < HALF : n <= FAR; };
    for (uint32_t i = !far && end > FAR ? std::min(start, end - FAR) : 0; i < start; i++) add(i);
    uint32_t from = start, back = start;
    const auto put = [&](uint32_t plain, uint32_t more) {
        to.push_back(std::min<uint32_t>(plain, 15u) << 4 | std::min<uint32_t>(more, 15u));
        if (plain >= 15) length(plain - 15);
        to.insert(to.end(), d + from, d + from + plain);
    };
    for (uint32_t i = start; i < end;) {
        uint32_t best = 0, at = 0;
        if (back && back <= i) best = same(at = i - back, i); // As far back as the last time
        if (best < 24 && i + 4 <= end) {
            int32_t k = table[place(i)];
            for (uint32_t n = 0; n < TRIES && k >= 0 && (far || i - k <= FAR); n++, k = last[k]) {
                if (!reaches(i - k)) continue;
                if (best && (i + best >= end || d[k + best] != d[i + best])) continue;
                const uint32_t m = same(k, i);
                if (m > best) best = m, at = k;
            }
        }
        if (best < uint32_t(LEAST)) {
            add(i++);
            continue;
        }
        put(i - from, best - LEAST);
        back = i - at;
        const uint32_t told = far && back >= HALF ? back - least + HALF : back;
        to.push_back(told >> 8), to.push_back(told);
        if (best - LEAST >= 15) length(best - LEAST - 15);
        for (uint32_t k = 0; k < best; k++) add(i + k);
        from = i += best;
    }
    if (end > from || to.empty()) put(end - from, 0);
}

// The more often a byte comes, the fewer bits it takes (Huffman): first how many bits each of the 256 has, 4 bits for each, and then the bits
static const int MOST_BITS = 11, TABLE_BYTES = 128;
inline void codes(const uint8_t *bits, uint16_t *code) { // Those with fewer bits come first
    uint32_t next = 0;
    for (int n = 1; n <= MOST_BITS; n++, next <<= 1)
        for (int i = 0; i < 256; i++) if (bits[i] == n) code[i] = next++;
}
inline bool tighten(const std::vector<uint8_t> &from, std::vector<uint8_t> &to) { // False if that isn't smaller
    if (from.size() < 400) return false;
    uint32_t many[256] = {};
    for (uint8_t b : from) many[b]++;
    uint8_t bits[256];
    for (uint32_t least = 1;; least *= 2) { // If one gets too many bits, the rare ones count as less rare
        uint32_t weight[512];
        uint16_t up[512] = {}, open[256];
        int count = 0, nodes = 256;
        for (int i = 0; i < 256; i++) if (many[i]) weight[i] = std::max(many[i], least), open[count++] = i;
        if (count < 2) return false;
        const auto rarer = [&](int a, int b) { return weight[a] != weight[b] ? weight[a] > weight[b] : a > b; };
        std::make_heap(open, open + count, rarer);
        while (count > 1) {
            std::pop_heap(open, open + count--, rarer);
            const int a = open[count];
            std::pop_heap(open, open + count--, rarer);
            const int b = open[count];
            weight[nodes] = weight[a] + weight[b], up[a] = up[b] = nodes;
            open[count++] = nodes++;
            std::push_heap(open, open + count, rarer);
        }
        int most = 0;
        for (int i = 0; i < 256; i++) {
            int n = 0;
            if (many[i]) for (int k = i; up[k]; k = up[k]) n++;
            bits[i] = std::min(n, 255), most = std::max(most, n);
        }
        if (most <= MOST_BITS) break;
    }
    uint32_t all = 0;
    for (int i = 0; i < 256; i++) all += many[i] * bits[i];
    if (TABLE_BYTES + (all + 7) / 8 >= from.size()) return false;
    uint16_t code[256] = {};
    codes(bits, code);
    to.clear();
    for (int i = 0; i < 256; i += 2) to.push_back(bits[i] << 4 | bits[i + 1]);
    uint32_t held = 0;
    int n = 0;
    for (uint8_t b : from) {
        held = held << bits[b] | code[b], n += bits[b];
        while (n >= 8) to.push_back(held >> (n -= 8));
    }
    if (n) to.push_back(held << (8 - n));
    return true;
}
inline bool loosen(const uint8_t *p, uint32_t packed, uint8_t *to, uint32_t size) {
    if (packed < uint32_t(TABLE_BYTES)) return false;
    uint8_t bits[256];
    for (int i = 0; i < 256; i++) bits[i] = i & 1 ? p[i / 2] & 15 : p[i / 2] >> 4;
    uint16_t code[256] = {};
    codes(bits, code);
    static uint32_t table[1 << MOST_BITS]; // For the next bits: one or two bytes, how many bits the first has (from 16) and both (from 20), and whether there are two (from 24)
    static uint32_t twice[1 << MOST_BITS];
    memset(table, 0, sizeof(table)), memset(twice, 0, sizeof(twice));
    for (int i = 0; i < 256; i++) {
        if (!bits[i]) continue;
        if (bits[i] > MOST_BITS || code[i] >> bits[i]) return false;
        const int rest = MOST_BITS - bits[i];
        for (int k = 0; k < 1 << rest; k++) table[code[i] << rest | k] = bits[i] << 20 | bits[i] << 16 | i;
    }
    if (size > 3000) // Else that takes longer than it saves
        for (int k = 0; k < 1 << MOST_BITS; k++) {
            const uint32_t t = table[k];
            const int first = t >> 16 & 15;
            if (!t) continue;
            const uint32_t u = table[k << first & ((1 << MOST_BITS) - 1)];
            const int second = u >> 16 & 15;
            if (u && first + second <= MOST_BITS) twice[k] = 1 << 24 | (first + second) << 20 | first << 16 | (u & 255) << 8 | (t & 255);
            else twice[k] = t;
        }
    const uint32_t *const look = size > 3000 ? twice : table;
    const uint8_t *const end = p + packed;
    p += TABLE_BYTES;
    uint32_t held = 0, i = 0;
    int n = 0;
    while (i + 2 <= size) {
        if (n < MOST_BITS) {
            if (end - p >= 2) held = held << 16 | p[0] << 8 | p[1], p += 2, n += 16;
            else while (n < MOST_BITS) held = held << 8 | (p < end ? *p : 0), p++, n += 8;
        }
        const uint32_t t = look[held >> (n - MOST_BITS) & ((1 << MOST_BITS) - 1)];
        if (!t) return false;
        to[i] = t, to[i + 1] = t >> 8;
        i += 1 + (t >> 24), n -= t >> 20 & 15;
    }
    for (; i < size; i++) {
        while (n < MOST_BITS) held = held << 8 | (p < end ? *p : 0), p++, n += 8;
        const uint32_t t = table[held >> (n - MOST_BITS) & ((1 << MOST_BITS) - 1)];
        if (!t) return false;
        to[i] = t, n -= t >> 16 & 15;
    }
    return p - n / 8 <= end;
}
}
