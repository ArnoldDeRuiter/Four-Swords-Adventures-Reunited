// The TV's picture on its way to a 3DS: 30 pieces of 160 by 16 dots, packed one by one. A picture has only those that changed since the
// last one, or that the 3DS doesn't have. They're cut into packets as one long row of bytes, as each packet takes the wireless about as
// long, full or not. Two pictures can be under way at once, so the next one needn't wait for the last answers, but the 3DS only shows
// whole ones, one after the other. Nothing here needs a console
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include "screen.h" // For big()

static const int PIECES = 30, PIECE_WIDTH = 160, TV_PACKET = 1476, MOST_IN_PIECE = 1460;
static const uint32_t ALL_PIECES = (1u << PIECES) - 1;
enum : uint8_t { TV = 9, TV_GOT = 10 }; // The kinds of packets, after those in sound.h

struct TvHead { // Then the size of each piece (2 bytes), and this part's data
    uint8_t type, part, parts, quality; // In parts, 128 is added if the picture before this one is still under way too
    uint32_t number, pieces; // The picture's, from 1, and which it has, a bit each
    uint32_t serial; // Another for every packet, even if it's sent again
};
static const int TV_PART = TV_PACKET - sizeof(TvHead) - PIECES * 2, MOST_PARTS = (MOST_IN_PIECE * PIECES + TV_PART - 1) / TV_PART;
static_assert(MOST_PARTS <= 32);
struct TvGot { // From the 3DS
    uint8_t type, unused, twice[2]; // How many parts came that it already had, the higher byte first
    uint32_t serial; // The newest that came
    uint32_t drawn; // The last picture it's done with
    uint32_t parts[2]; // Which parts arrived of the two after that
};
struct Packed {
    uint32_t pieces;
    uint16_t quality, sizes[PIECES];
    uint8_t data[PIECES][MOST_IN_PIECE];
};
inline uint32_t allParts(int count) { return count > 31 ? ~0u : (1u << count) - 1; }

class TvSender {
public:
    uint32_t number = 0, again = 0, unfinished = 0; // Pictures so far, packets sent again, and pictures that were given up
    uint32_t needless = 0; // Packets sent again though the first had arrived

    void restart() { // The 3DS has nothing. The numbers go on
        there = 0;
        counted = false;
        for (Going &g : going) g.from = nullptr;
    }
    uint32_t missing(uint32_t now) const { // These have to be in the next picture. What's on its way isn't missing, unless it takes too long
        uint32_t all = ALL_PIECES & ~there;
        for (const Going &g : going)
            if (g.from && !tooLate(g, now)) all &= ~g.from->pieces;
        return all;
    }
    void show(const Packed *p, uint32_t now) { // It has to stay as it is until two others came after it
        Going &g = going[++number & 1];
        unfinished += g.from != nullptr;
        g = {};
        g.from = p;
        g.number = number;
        g.shownAt = now;
        there &= ~p->pieces;
        int size = 0;
        for (int i = 0; i < PIECES; i++) {
            g.starts[i] = size;
            if (p->pieces >> i & 1) size += p->sizes[i];
        }
        g.starts[PIECES] = size;
        g.parts = std::max(1, (size + TV_PART - 1) / TV_PART);
    }
    // Whether the next picture has to wait, as the 3DS has room for two after the one it's done with
    bool waits(uint32_t now) const {
        const Going &last = going[number & 1], &before = going[(number & 1) ^ 1];
        if (last.from && last.sent < last.parts && !tooLate(last, now)) return true;
        return before.from && !tooLate(before, now);
    }
    bool almostSent() const { // So it's time to pack the next
        const Going &last = going[number & 1];
        return !last.from || last.sent + 8 >= last.parts;
    }
    void arrived(const TvGot &g, uint32_t now) {
        const uint32_t d = big(g.drawn), newest = big(g.serial);
        if (int32_t(number - d) < 0 || int32_t(serial - newest) < 0) return; // From before a new beginning
        if (int32_t(newest - heard) > 0) {
            heard = newest;
            if (serial - newest < SERIALS) {
                const int32_t off = int32_t(std::min<uint32_t>(now - sentAt[newest % SERIALS], 400000)) - int32_t(delay);
                delay += off / 8;
                varies += (std::abs(off) - varies) / 4;
            }
            const uint16_t twice = g.twice[0] << 8 | g.twice[1];
            if (counted) needless += uint16_t(twice - twiceBefore);
            twiceBefore = twice, counted = true;
            // When answers take long, packets wait in a row somewhere, and more would only make that longer (as on 2026-12-26, when it got
            // stuck at 7 pictures a second)
            if (now - changedAt > delay) window = std::clamp(delay > 70000 ? window * 0.7f : window + 1, 10.0f, float(MOST_ON_THE_WAY)), changedAt = now;
        }
        heardAt = now;
        for (Going &s : going) {
            if (!s.from) continue;
            const int32_t after = s.number - d;
            if (after <= 0) { // It's done with it, and only gives up what we gave up
                there |= s.from->pieces;
                const Going &other = going[(s.number & 1) ^ 1];
                if (other.from && int32_t(other.number - s.number) > 0) there &= ~other.from->pieces;
                s.from = nullptr;
            }
            else if (after <= 2) {
                s.got |= big(g.parts[after - 1]);
            }
        }
    }
    template <typename Send> void round(uint32_t now, int most, uint8_t *room, Send send) {
        // A packet is lost when later ones came through. The last ones of a picture have none after them, so what has no answer for long is
        // sent again too, but waits twice as long each time. And only so many are on their way at once
        // Most answers take 7 to 10 ms, but some 20 to 70. When it only waited for 15, two of three were sent again for nothing
        const uint32_t late = std::clamp<uint32_t>(delay + varies * 4, LEAST_WAIT, 200000);
        int onTheWay = 0;
        for (const Going &g : going)
            for (int i = 0; g.from && i < g.sent; i++) onTheWay += !(g.got >> i & 1);
        // What got lost of the older picture goes first, as the 3DS waits for that
        for (int k = 1; k <= 2; k++) {
            Going &g = going[(number + k) & 1];
            if (!g.from) continue;
            for (int i = 0; i < g.parts && most > 0; i++) {
                if (g.got >> i & 1) continue;
                if (i < g.sent) {
                    const bool lost = int32_t(heard - g.serials[i]) >= GAP;
                    if (!lost && now - g.at[i] < late << std::min(g.times[i] - 1, 2)) continue;
                    again++;
                }
                else {
                    if (onTheWay >= int(window)) break;
                    onTheWay++;
                    g.sent = i + 1;
                }
                g.times[i]++;
                g.at[i] = sentAt[++serial % SERIALS] = now;
                g.serials[i] = serial;
                send(room, write(g, i, k == 2 && going[(number + 1) & 1].from, room));
                most--;
            }
        }
    }

private:
    struct Going {
        const Packed *from = nullptr; // Null: the 3DS is done with it
        uint32_t number = 0, got = 0, shownAt = 0, at[MOST_PARTS] = {}, serials[MOST_PARTS] = {}; // Of each part, when it was sent the last time
        int parts = 0, sent = 0;
        uint8_t times[MOST_PARTS] = {};
        int starts[PIECES + 1] = {};
    } going[2]; // By the last bit of their numbers
    uint32_t there = 0; // What the 3DS has as it is now
    static const int MOST_ON_THE_WAY = 18, SERIALS = 256, GAP = 5;
    static const uint32_t LEAST_WAIT = 30000;
    int32_t varies = 5000; // By how much that differs, on average
    uint16_t twiceBefore = 0;
    bool counted = false;
    float window = MOST_ON_THE_WAY; // How many parts may be on their way
    uint32_t serial = 0, heard = 0, sentAt[SERIALS] = {};
    uint32_t heardAt = 0, changedAt = 0, delay = 10000; // How long an answer takes, in microseconds

    // Then it's given up, as the 3DS would show an old picture for too long. If nothing arrives at all, more would only make that worse
    bool tooLate(const Going &g, uint32_t now) const { return now - g.shownAt > (now - heardAt < 100000 ? 200000u : 400000u); }

    int write(const Going &g, int part, bool olderToo, uint8_t *to) const {
        const Packed &p = *g.from;
        const TvHead head = { TV, uint8_t(part), uint8_t(g.parts | (olderToo ? 128 : 0)), uint8_t(p.quality), big(g.number), big(p.pieces), big(serial) };
        memcpy(to, &head, sizeof(head));
        uint8_t *at = to + sizeof(head);
        for (int i = 0; i < PIECES; i++)
            if (p.pieces >> i & 1) *at++ = p.sizes[i] >> 8, *at++ = p.sizes[i];
        const int from = part * TV_PART, end = std::min(from + TV_PART, g.starts[PIECES]);
        for (int i = 0; i < PIECES; i++) {
            const int a = std::max(from, g.starts[i]), b = std::min(end, g.starts[i + 1]);
            if (a < b) memcpy(at, p.data[i] + a - g.starts[i], b - a), at += b - a;
        }
        while ((at - to) % 4) *at++ = 0; // Whole words
        return at - to;
    }
};

// Collects them, and says what to draw. Several threads may take pieces and draw them; the rest is for one thread
class TvReceiver {
public:
    uint32_t shown = 0, late = 0; // Pictures, and pieces that never came
    int quality = 0; // Of what's taken now

    void restart() {
        for (Slot &s : slots) s.number = 0;
        now = nullptr;
        todo = drawn = 0;
        newest = last = serial = 0;
        news = false;
    }
    void read(const uint8_t *data, int size) {
        TvHead head;
        if (size < int(sizeof(head))) return;
        memcpy(&head, data, sizeof(head));
        const uint32_t number = big(head.number), pieces = big(head.pieces) & ALL_PIECES;
        if (!number) return;
        if (!last) last = number - (head.parts & 128 ? 2 : 1); // The first one since the beginning
        if (int32_t(big(head.serial) - serial) > 0) serial = big(head.serial);
        news = true; // Even if it isn't new: then the last answer got lost
        if (int32_t(number - last) <= 0) return void(twice++);
        if (int32_t(number - newest) > 0) newest = number;
        Slot *s = nullptr;
        for (Slot &t : slots)
            if (t.number == number) s = &t;
        if (!s) {
            for (Slot &t : slots)
                if (!t.number) s = &t;
            if (!s) return; // It comes again
            // A new picture
            const uint8_t *at = data + sizeof(head);
            if (size < int(sizeof(head)) + __builtin_popcount(pieces) * 2) return;
            int all = 0;
            for (int i = 0; i < PIECES; i++) {
                s->starts[i] = all;
                if (!(pieces >> i & 1)) continue;
                const int bytes = at[0] << 8 | at[1];
                at += 2;
                if (bytes > MOST_IN_PIECE) return;
                all += bytes;
            }
            s->starts[PIECES] = all;
            if ((head.parts & 127) != std::max(1, (all + TV_PART - 1) / TV_PART)) return;
            s->number = number;
            s->pieces = pieces;
            s->arrived = s->parts = 0;
            s->quality = head.quality;
        }
        const int before = sizeof(head) + __builtin_popcount(s->pieces) * 2, from = head.part * TV_PART, bytes = std::min(TV_PART, s->starts[PIECES] - from);
        if (head.part >= MOST_PARTS || bytes < 0 || size < before + bytes) return;
        if (s->parts >> head.part & 1) return void(twice++);
        memcpy(s->data + from, data + before, bytes);
        s->parts |= 1u << head.part;
        // Which pieces are whole now
        uint32_t whole = 0;
        for (int i = 0; i < PIECES; i++) {
            if (!((s->pieces & ~s->arrived) >> i & 1)) continue;
            const int a = s->starts[i] / TV_PART, b = std::max(s->starts[i], s->starts[i + 1] - 1) / TV_PART;
            const uint32_t needs = allParts(b + 1) & ~allParts(a);
            if ((s->parts & needs) == needs) whole |= 1u << i;
        }
        s->arrived |= whole;
        if (s == now) todo |= whole;
    }
    bool tell(TvGot &g) { // If there's something new to say
        if (!news) return false;
        news = false;
        g = { TV_GOT, 0, { uint8_t(twice >> 8), uint8_t(twice) }, big(serial), big(last), {} };
        for (const Slot &s : slots)
            if (s.number && s.number - last - 1 < 2) g.parts[s.number - last - 1] = big(s.parts);
        return true;
    }

    bool begin() { // On the next picture, if there's one. Then it has to go somewhere until finished() says it's done
        if (now) return false;
        Slot *first = nullptr;
        for (Slot &s : slots)
            if (s.number && (!first || int32_t(s.number - first->number) < 0)) first = &s;
        if (!first) return false;
        quality = first->quality;
        drawn = 0;
        now = first;
        todo = first->arrived;
        return true;
    }
    int take() { // The next piece to draw, or -1
        uint32_t t = todo;
        while (t)
            if (todo.compare_exchange_weak(t, t & (t - 1))) return __builtin_ctz(t);
        return -1;
    }
    const uint8_t *data(int piece, int &size) const {
        size = now->starts[piece + 1] - now->starts[piece];
        return now->data + now->starts[piece];
    }
    void done(int piece) { drawn |= 1u << piece; }
    bool busyWith() const { return now && drawn != now->arrived; } // Someone still draws
    bool waits() const { return todo != 0; }
    bool finished(uint32_t &pieces) { // Once for each picture. Says which pieces are new in it
        if (!now) return false;
        // When the second after it comes, the Wii U gave this one up
        const bool given = int32_t(newest - now->number) >= 2;
        if ((!given && now->arrived != now->pieces) || drawn != now->arrived) return false;
        late += __builtin_popcount(now->pieces & ~now->arrived);
        pieces = drawn;
        last = now->number;
        now->number = 0;
        now = nullptr;
        shown++;
        news = true;
        return true;
    }

private:
    struct Slot {
        uint32_t number, pieces, arrived, parts;
        int quality, starts[PIECES + 1];
        uint8_t data[MOST_PARTS * TV_PART];
    } slots[2] = {}; // One is drawn while the other fills up
    Slot *now = nullptr;
    uint32_t newest = 0, last = 0, serial = 0; // The highest number that came, the last one that's done, and the newest packet
    uint16_t twice = 0; // Parts that it already had
    bool news = false;
    std::atomic<uint32_t> todo{ 0 }, drawn{ 0 };
};

// How good the TV's picture may be. While less than half of it changes there's room for the best. When all of it scrolls that would be
// more than the wireless and an older 3DS can take, and nobody sees the difference
class TvQuality {
public:
    int most(bool fast) const { // Fast: 60 pictures a second
        if (lower) return lower == 1 ? 72 : 64;
        if (calm) return fast ? 80 : 90;
        return fast ? 65 : behind ? 80 : 84;
    }
    void packed(uint32_t now, uint32_t pieces) { // Each picture
        // One alone may only be whole because the quality changed
        const bool most = __builtin_popcount(pieces) > PIECES / 2;
        if (most && mostBefore) calm = false, movedAt = now;
        mostBefore = most;
    }
    void look(uint32_t now, uint32_t bytes, uint32_t packets, uint32_t lost, uint32_t shown) { // All so far
        if (now - movedAt > 500000) calm = true, calmAt = now;
        if (now - from < 1000000) return;
        const uint32_t seconds10 = (now - from) / 100000, sent = packets - packetsBefore, gone = std::max<int32_t>(lost - lostBefore, 0),
                       rate = (bytes - bytesBefore) / seconds10 * 10, useful = sent ? uint64_t(rate) * (sent - std::min(sent, gone)) / sent : 0;
        if (!calm && now - calmAt > 2000000 && (shown - shownBefore) * 10 / seconds10 < 28) behind = true, behindAt = now;
        else if (now - behindAt > 20000000) behind = false;
        from = now, bytesBefore = bytes, packetsBefore = packets, lostBefore = lost, shownBefore = shown;
        if (rate > 800000 && gone * 8 > sent) lower = std::min(lower + 1, 2), good = 0;
        else if (useful * 3 / 2 > 1050000) good = 0; // A better one needs about that much more
        else if (++good >= 3 && lower) lower--, good = 0;
    }

private:
    bool calm = false, mostBefore = false, behind = false;
    int lower = 0, good = 0;
    uint32_t movedAt = 0, calmAt = 0, behindAt = 0; // Calm: when it was the last time
    uint32_t from = 0, bytesBefore = 0, packetsBefore = 0, lostBefore = 0, shownBefore = 0;
};

// Which pieces each of several pictures in memory has, to bring one up to date from another
template <int COUNT> struct Pieces {
    uint32_t is[COUNT][PIECES] = {}, time = 0;
    void drew(int picture, uint32_t pieces) {
        time++;
        for (int i = 0; i < PIECES; i++)
            if (pieces >> i & 1) is[picture][i] = time;
    }
    uint32_t older(int picture, int than) const {
        uint32_t all = 0;
        for (int i = 0; i < PIECES; i++) all |= uint32_t(is[picture][i] < is[than][i]) << i;
        return all;
    }
    void same(int picture, int as) { memcpy(is[picture], is[as], sizeof(is[as])); }
};
inline void copyPiece(uint16_t *to, const uint16_t *from, int piece) { // On screens whose lines go upwards
    const int low = 240 - 16 - piece / 2 * 16;
    for (int x = piece % 2 * PIECE_WIDTH, i = 0; i < PIECE_WIDTH; i++, x++) memcpy(to + x * 240 + low, from + x * 240 + low, 32);
}
