// The TV's picture on its way to a 3DS: 30 pieces of 160 by 16 dots, packed one by one. A picture has only those that changed since the
// last one, or that the 3DS doesn't have. They're cut into packets as one long row of bytes, as each packet takes the wireless about as
// long, full or not. Two pictures can be under way at once, or four drawings, so the next one needn't wait for the last answers, but the 3DS
// only shows whole ones, one after the other. Nothing here needs a console
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include "screen.h" // For big()

#ifndef TV_PACKET_SIZE // companion/lan.h has less room
#define TV_PACKET_SIZE 1476
#endif
static const int PIECES = 30, PIECE_WIDTH = 160, TV_PACKET = TV_PACKET_SIZE, MOST_IN_PIECE = 1460;
static const uint32_t ALL_PIECES = (1u << PIECES) - 1;
enum : uint8_t { TV = 9, TV_GOT = 10, TV_MEND = 12 }; // The kinds of packets, after those in sound.h; 11 is in music.h

struct TvHead { // Then the size of each piece (2 bytes), and this part's data
    uint8_t type, part, parts, quality; // In parts, 128 is added if the picture before this one is still under way too
    uint32_t number, pieces; // The picture's, from 1, and which it has, a bit each
    uint32_t serial; // Another for every packet, even if it's sent again
};
static const int TV_PART = TV_PACKET - sizeof(TvHead) - PIECES * 2, MOST_PARTS = (MOST_IN_PIECE * PIECES + TV_PART - 1) / TV_PART;
static_assert(MOST_PARTS <= 32);
// When many get lost, one more packet comes after every few parts (TV_MEND): all of theirs, one xor the other. With it the 3DS makes the one
// of them that's missing, and needn't wait for it to come again. It begins like the others, with the group's number as its part
static const int MOST_GROUPS = 4;
// A drawing is only a few parts, and 60 a second leave no time to send one again, so each three of its parts have such a packet
static const int DRAWS_FROM = 128; // A quality from here on isn't a picture's: the 3DS draws it itself (drawn.h). How many older ones are still under way is added
inline int groupsOf(int parts, int quality) { return quality >= DRAWS_FROM ? std::min((parts + 2) / 3, MOST_GROUPS) : (parts + 7) / 8; }
inline int groupSize(int parts, int quality) { return (parts + groupsOf(parts, quality) - 1) / groupsOf(parts, quality); }
static_assert(MOST_PARTS <= MOST_GROUPS * 8);
inline void mix(uint8_t *to, const uint8_t *from, int size) {
    int i = 0;
    for (uint32_t a, b; i + 4 <= size; i += 4) memcpy(&a, to + i, 4), memcpy(&b, from + i, 4), a ^= b, memcpy(to + i, &a, 4);
    for (; i < size; i++) to[i] ^= from[i];
}
struct TvGot { // From the 3DS
    uint8_t type, mended, twice[2]; // How many parts it made itself (only the lowest byte). // How many parts came that it already had, the higher byte first
    uint32_t serial; // The newest that came
    uint32_t drawn; // The last picture it's done with
    uint32_t parts[2]; // Which parts arrived of the two after that
    uint32_t more[2]; // And of the next two. Since 1.1.1, so they may be missing
};
static const int OLD_GOT = 20, AT_ONCE = 4; // So many drawings may be under way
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
    uint32_t mended = 0, mends = 0, packets = 0; // Parts that the 3DS made itself, packets for that, and parts sent
    int loss = 0; // Of 1000 packets, lately
    bool losesMany = false; // So it's worth sending more for mending
    int32_t took8 = 0; // Microseconds from when a picture was ready to when the 3DS had it drawn, on average
    uint32_t longest = 0; // And at most, until someone sets it back

    enum Fate { GOING, ARRIVED, GONE }; // Of a picture, by its number. A drawing's textures count on having arrived
    struct Fates { // As they are now, for another thread
        static const uint32_t COUNT = 16;
        uint32_t number = 0, arrivedAs[COUNT] = {}, going[AT_ONCE] = {};
        Fate of(uint32_t n) const { return n && std::find(going, going + AT_ONCE, n) != going + AT_ONCE ? GOING : number - n < COUNT && arrivedAs[n % COUNT] == n ? ARRIVED : GONE; }
    };
    struct AllFates { // Of several 3DS systems that all get the same: it has only arrived once all of them have it
        Fates each[4];
        int count = 0;
        void add(const TvSender &s) { if (count < 4) each[count++] = s.fates(); }
        Fate of(uint32_t n) const {
            Fate all = ARRIVED;
            for (int i = 0; i < count; i++) {
                const Fate f = each[i].of(n);
                if (f == GONE) return GONE;
                if (f == GOING) all = GOING;
            }
            return count ? all : GONE;
        }
    };
    Fates fates() const {
        Fates f = ended;
        f.number = number;
        for (int i = 0; i < AT_ONCE; i++) f.going[i] = going[i].from ? going[i].number : 0;
        return f;
    }
    Fate fateOf(uint32_t n) const { return fates().of(n); }

    void restart() { // The 3DS has nothing. The numbers go on
        there = 0;
        counted = false;
        for (Going &g : going) g.from = nullptr;
    }
    uint32_t missing(uint32_t now) const { // These have to be in the next picture. What's on its way isn't missing, unless it takes too long
        uint32_t all = ALL_PIECES & ~there;
        for (const Going &g : going)
            if (g.from && !g.drawn() && !tooLate(g, now)) all &= ~g.from->pieces;
        return all;
    }
    void show(const Packed *p, uint32_t now) { show(p, now, number + 1); }
    void show(const Packed *p, uint32_t now, uint32_t as, bool mending = false) { // It has to stay as it is until two others came after it, a drawing until AT_ONCE did
        // Before a picture there's only one more, and the 3DS gives up what's older too
        for (Going &g : going) {
            if (!g.from || !(p->quality >= DRAWS_FROM ? g.drawn() && tooLate(g, now) : int32_t(as - g.number) >= 2)) continue;
            g.from = nullptr;
            unfinished++;
        }
        Going &g = going[(number = as) % AT_ONCE];
        unfinished += g.from != nullptr;
        g = {};
        g.from = p;
        g.number = number;
        g.shownAt = now;
        g.mending = mending;
        if (!g.drawn()) there &= ~p->pieces;
        int size = 0;
        for (int i = 0; i < PIECES; i++) {
            g.starts[i] = size;
            if (p->pieces >> i & 1) size += p->sizes[i];
        }
        g.starts[PIECES] = size;
        g.parts = std::max(1, (size + TV_PART - 1) / TV_PART);
    }
    // Whether the next one has to wait, as the 3DS has room for two after the one it's done with, or for more if they're all drawings
    bool waits(uint32_t now, bool drawing = false) const {
        const Going &last = going[number % AT_ONCE];
        if (last.from && last.sent < last.parts && !tooLate(last, now)) return true;
        int before = 0;
        for (const Going &g : going)
            if (g.from && &g != &last && !tooLate(g, now)) before++, drawing &= g.drawn();
        return before >= (drawing && (!last.from || last.drawn()) ? AT_ONCE - 1 : 1);
    }
    bool almostSent() const { // So it's time to pack the next
        const Going &last = going[number % AT_ONCE];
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
            if (counted) mended += uint8_t(g.mended - mendedBefore);
            twiceBefore = twice, mendedBefore = g.mended, counted = true;
            lookAtLoss();
            // When answers take long, packets wait in a row somewhere, and more would only make that longer (as on 2026-12-26, when it got
            // stuck at 7 pictures a second)
            if (now - changedAt > delay) window = std::clamp(delay > 70000 ? window * 0.7f : window + 1, 10.0f, float(MOST_ON_THE_WAY)), changedAt = now;
        }
        heardAt = now;
        for (Going &s : going) {
            if (!s.from) continue;
            const int32_t after = s.number - d;
            if (after <= 0) { // It's done with it, and only gives up what we gave up
                if (!s.drawn()) there |= s.from->pieces;
                ended.arrivedAs[s.number % Fates::COUNT] = s.number;
                const uint32_t took = now - s.shownAt;
                took8 += (int32_t(took) - took8) / 8;
                longest = std::max(longest, took);
                for (const Going &other : going)
                    if (other.from && !other.drawn() && int32_t(other.number - s.number) > 0) there &= ~other.from->pieces;
                s.from = nullptr;
            }
            else if (after <= AT_ONCE) s.got |= big(after <= 2 ? g.parts[after - 1] : g.more[after - 3]);
        }
    }
    // onlyAgain: nothing that wasn't sent yet, as sendShared takes care of that
    template <typename Send> void round(uint32_t now, int most, uint8_t *room, Send send, bool onlyAgain = false) {
        // A packet is lost when later ones came through. The last ones of a picture have none after them, so what has no answer for long is
        // sent again too, but waits twice as long each time. And only so many are on their way at once
        // Most answers take 7 to 10 ms, but some 20 to 70. When it only waited for 15, two of three were sent again for nothing
        const uint32_t late = std::clamp<uint32_t>(delay + varies * 4, LEAST_WAIT, 200000);
        int onTheWay = partsOnTheWay();
        // What got lost of the older picture goes first, as the 3DS waits for that
        for (int k = 1; k <= AT_ONCE; k++) {
            Going &g = going[(number + k) % AT_ONCE];
            if (!g.from) continue;
            for (int i = 0; i < g.parts && most > 0; i++) {
                if (g.got >> i & 1) continue;
                if (i < g.sent) {
                    // If it can still be mended, that comes first
                    const int group = i / g.groupSize();
                    const bool lost = !g.mending ? int32_t(heard - g.serials[i]) >= GAP :
                        g.mends > group && int32_t(heard - g.mendSerials[group]) >= MEND_GAP && int32_t(heard - g.serials[i]) >= GAP;
                    if (!lost && now - g.at[i] < late << std::min(g.times[i] - 1, 2)) continue;
                    again++;
                }
                else {
                    if (onlyAgain || onTheWay >= int(window)) break;
                    onTheWay++;
                    g.sent = i + 1;
                }
                packets++;
                g.times[i]++;
                g.at[i] = sentAt[++serial % SERIALS] = now;
                g.serials[i] = serial;
                send(room, write(g, i, room));
                most--;
                if (!onlyAgain && most > 0 && g.mendIsNext()) {
                    g.mendSerials[g.mends++] = ++serial;
                    sentAt[serial % SERIALS] = now, mends++;
                    send(room, writeMend(g, g.mends - 1, room));
                    most--;
                }
            }
            if (!onlyAgain && most > 0 && g.mendIsNext()) { // There was no room for it before
                g.mendSerials[g.mends++] = ++serial;
                sentAt[serial % SERIALS] = now, mends++;
                send(room, writeMend(g, g.mends - 1, room));
                most--;
            }
        }
    }

    // One packet for several 3DS systems: the next part that none of them was sent yet. Returns what sendShared does with it
    enum Shared { SENT, NOTHING, APART };
    template <typename Send> static Shared share(TvSender *const *all, int count, uint32_t now, uint8_t *room, Send send) {
        Going *first = all[0]->unsent();
        bool full = false;
        uint32_t newest = all[0]->serial;
        for (int k = 0; k < count; k++) {
            TvSender &s = *all[k];
            Going *const g = s.unsent();
            if (!g != !first || (g && (g->number != first->number || g->from != first->from || g->sent != first->sent || g->mends != first->mends || g->mending != first->mending))) return APART;
            if (!g) continue;
            full |= s.partsOnTheWay() >= int(s.window);
            if (int32_t(s.serial - newest) > 0) newest = s.serial;
        }
        const bool mend = first && first->mendIsNext();
        if (!first || (full && !mend)) return NOTHING; // All of them wait for the slowest
        const int part = first->sent, group = first->mends;
        newest++;
        if (mend) {
            for (int k = 0; k < count; k++) {
                TvSender &s = *all[k];
                Going &g = *s.unsent();
                g.mendSerials[group] = s.serial = newest;
                s.sentAt[newest % SERIALS] = now;
            }
            const int size = all[0]->writeMend(*first, group, room, olderOfAny(all, count));
            for (int k = 0; k < count; k++) all[k]->unsent()->mends++, all[k]->mends++;
            send(room, size);
            return SENT;
        }
        for (int k = 0; k < count; k++) {
            TvSender &s = *all[k];
            Going &g = *s.unsent();
            g.sent = part + 1;
            s.packets++;
            g.times[part]++;
            g.at[part] = s.sentAt[newest % SERIALS] = now;
            g.serials[part] = s.serial = newest;
        }
        send(room, all[0]->write(*first, part, room, olderOfAny(all, count))); // If that was its last part, `first` is still the same picture
        return SENT;
    }

private:
    struct Going {
        const Packed *from = nullptr; // Null: the 3DS is done with it
        bool drawn() const { return from->quality >= DRAWS_FROM; }
        uint32_t number = 0, got = 0, shownAt = 0, at[MOST_PARTS] = {}, serials[MOST_PARTS] = {}; // Of each part, when it was sent the last time
        int parts = 0, sent = 0;
        uint8_t times[MOST_PARTS] = {};
        int starts[PIECES + 1] = {};
        bool mending = false;
        int mends = 0; // Sent so far
        uint32_t mendSerials[MOST_GROUPS] = {};
        bool mendIsNext() const { return from && mending && mends < groupsOf(parts, from->quality) && sent >= std::min((mends + 1) * groupSize(), parts); }
        int groupSize() const { return ::groupSize(parts, from->quality); }
    } going[AT_ONCE]; // By their numbers, modulo that
    int olderThan(const Going &g) const { // How much the number of the oldest that's still under way is before this one's
        int most = 0;
        for (const Going &o : going)
            if (o.from) most = std::max(most, int(g.number - o.number));
        return most;
    }
    static int olderOfAny(TvSender *const *all, int count) {
        int most = 0;
        for (int k = 0; k < count; k++)
            if (const Going *g = all[k]->unsent()) most = std::max(most, all[k]->olderThan(*g));
        return most;
    }
    uint32_t there = 0; // What the 3DS has as it is now
    Fates ended;
    static const int MOST_ON_THE_WAY = 18, SERIALS = 256, GAP = 5, MEND_GAP = 2;
    static constexpr uint32_t LEAST_WAIT = 30000;
    static const uint32_t GIVE_UP = 100000; // With 200 ms the picture stood still for that long now and then, when many packets got lost
    int32_t varies = 5000; // By how much that differs, on average
    uint16_t twiceBefore = 0;
    uint8_t mendedBefore = 0;
    uint32_t packetsThen = 0, lostThen = 0;
    void lookAtLoss() {
        if (packets - packetsThen < 200) return;
        const uint32_t lost = again - needless + mended;
        loss += (std::max<int32_t>(lost - lostThen, 0) * 1000 / int32_t(packets - packetsThen) - loss) / 2;
        packetsThen = packets, lostThen = lost;
        losesMany = loss > (losesMany ? 20 : 40);
    }
    bool counted = false;
    float window = MOST_ON_THE_WAY; // How many parts may be on their way
    uint32_t serial = 0, heard = 0, sentAt[SERIALS] = {};
    uint32_t heardAt = 0, changedAt = 0, delay = 10000; // How long an answer takes, in microseconds

    int partsOnTheWay() const {
        int all = 0;
        for (const Going &g : going)
            for (int i = 0; g.from && i < g.sent; i++) all += !(g.got >> i & 1);
        return all;
    }
    Going *unsent() { // The older picture that has parts which were never sent, or null
        for (int k = 1; k <= AT_ONCE; k++) {
            Going &g = going[(number + k) % AT_ONCE];
            if (g.from && (g.sent < g.parts || g.mendIsNext())) return &g;
        }
        return nullptr;
    }

    // Then it's given up, as the 3DS would show an old picture for too long. If nothing arrives at all, more would only make that worse
    bool tooLate(const Going &g, uint32_t now) const {
        // If all of it is there, the 3DS is only still drawing it
        const bool whole = !(allParts(g.parts) & ~g.got);
        return now - g.shownAt > (now - heardAt > 100000 ? 400000u : whole ? 200000u : GIVE_UP);
    }

    uint8_t *begin(const Going &g, uint8_t type, int part, uint8_t *to, int older) const {
        const Packed &p = *g.from;
        const TvHead head = { type, uint8_t(part), uint8_t(g.parts | (older ? 128 : 0)), uint8_t(p.quality + (g.drawn() ? older : 0)), big(g.number), big(p.pieces), big(serial) };
        memcpy(to, &head, sizeof(head));
        to += sizeof(head);
        for (int i = 0; i < PIECES; i++)
            if (p.pieces >> i & 1) *to++ = p.sizes[i] >> 8, *to++ = p.sizes[i];
        return to;
    }
    template <typename Use> static void eachOf(const Going &g, int part, Use use) { // The pieces' bytes that are in this part, and where
        const int from = part * TV_PART, end = std::min(from + TV_PART, g.starts[PIECES]);
        for (int i = 0; i < PIECES; i++) {
            const int a = std::max(from, g.starts[i]), b = std::min(end, g.starts[i + 1]);
            if (a < b) use(a - from, g.from->data[i] + a - g.starts[i], b - a);
        }
    }
    int write(const Going &g, int part, uint8_t *to, int older = -1) const {
        uint8_t *const data = begin(g, TV, part, to, older < 0 ? olderThan(g) : older), *at = data;
        eachOf(g, part, [&](int where, const uint8_t *from, int size) { memcpy(data + where, from, size), at = data + where + size; });
        while ((at - to) % 4) *at++ = 0; // Whole words
        return at - to;
    }
    int writeMend(const Going &g, int group, uint8_t *to, int older = -1) const {
        uint8_t *const data = begin(g, TV_MEND, group, to, older < 0 ? olderThan(g) : older);
        const int size = g.groupSize();
        memset(data, 0, TV_PART);
        for (int i = group * size; i < std::min((group + 1) * size, g.parts); i++)
            eachOf(g, i, [&](int where, const uint8_t *from, int bytes) { mix(data + where, from, bytes); });
        int all = data + TV_PART - to;
        while (all % 4) to[all++] = 0;
        return all;
    }
};

// Sends the parts that several 3DS systems need only once, to all of them. What one of them missed goes to that one alone. `send` gets the
// packet and which of them it's for, or -1 for all. Returns whether all of them were at the same part; if not, each gets its own
template <typename Send> bool sendShared(TvSender *const *all, int count, uint32_t now, int &most, uint8_t *room, Send send) {
    for (int k = 0; k < count; k++)
        all[k]->round(now, most, room, [&](const uint8_t *d, int size) { most--, send(d, size, k); }, true);
    while (most > 0) {
        const TvSender::Shared did = TvSender::share(all, count, now, room, [&](const uint8_t *d, int size) { most--, send(d, size, -1); });
        if (did == TvSender::NOTHING) return true;
        if (did == TvSender::SENT) continue;
        for (int k = 0; k < count; k++)
            all[k]->round(now, most, room, [&](const uint8_t *d, int size) { most--, send(d, size, k); });
        return false;
    }
    return true;
}

// Whether sending to all of them at once is any better. The wireless doesn't send such packets again by itself when they get lost, and
// may send them more slowly, so what really happens decides it
class Sharing {
public:
    uint32_t packets = 0, micros = 0, own = 0, ownMicros = 0, stops = 0; // All so far: shared ones and what they took, and those for only one

    bool on(uint32_t now) const { return !stopped || now - stoppedAt > 60000000; }
    void sent(bool shared, uint32_t took) { shared ? (packets++, micros += took) : (own++, ownMicros += took); }
    // Again: what really had to be sent again so far. Returns whether it just stopped; then these two say why
    int lost = 0, slower = 0; // In percent, of the last time it looked
    bool look(uint32_t now, uint32_t again, int listeners) {
        if (stopped && on(now)) stopped = false, restart(now, again);
        if (now - from < 2000000) return false;
        const uint32_t some = packets - packetsBefore;
        bool stop = false;
        if (some >= 40 && listeners > 0) {
            lost = std::max<int32_t>(again - againBefore, 0) * 100 / (some * listeners + own - ownBefore); // Of all that should have arrived somewhere
            const uint32_t each = (micros - microsBefore) / some, alone = own > 50 ? ownMicros / own : 1500;
            slower = each * 100 / std::max<uint32_t>(alone, 1);
            stop = lost > 25 || (slower > 100 + 100 * std::max(listeners - 1, 1) && each > 2000);
        }
        if (stop) stopped = true, stoppedAt = now, stops++;
        restart(now, again);
        return stop;
    }

private:
    bool stopped = false;
    uint32_t stoppedAt = 0, from = 0, packetsBefore = 0, microsBefore = 0, ownBefore = 0, againBefore = 0;
    void restart(uint32_t now, uint32_t again) { from = now, packetsBefore = packets, microsBefore = micros, ownBefore = own, againBefore = again; }
};

// Collects them, and says what to draw. Several threads may take pieces and draw them; the rest is for one thread
class TvReceiver {
public:
    uint32_t shown = 0, late = 0, mended = 0; // Pictures, pieces that never came, and parts it made itself
    int quality = 0; // Of what's taken now

    void restart() {
        for (Slot &s : slots) s.number = 0;
        now = nullptr;
        todo = drawn = 0;
        newest = last = serial = oldest = 0;
        news = false;
    }
    void read(const uint8_t *data, int size) {
        TvHead head;
        if (size < int(sizeof(head))) return;
        memcpy(&head, data, sizeof(head));
        const uint32_t number = big(head.number), pieces = big(head.pieces) & ALL_PIECES;
        if (!number) return;
        const int older = head.quality >= DRAWS_FROM ? head.quality % 4 : head.parts >> 7; // DRAWN is a multiple of 4
        if (!last) last = number - older - 1; // The first one since the beginning
        if (int32_t(big(head.serial) - serial) > 0) serial = big(head.serial);
        if (!oldest || int32_t(number - older - oldest) > 0) oldest = number - older;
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
            s->arrived = s->parts = s->mends = 0;
            s->quality = head.quality >= DRAWS_FROM ? head.quality - older : head.quality;
        }
        const int before = sizeof(head) + __builtin_popcount(s->pieces) * 2, from = head.part * TV_PART, bytes = std::min(TV_PART, s->starts[PIECES] - from);
        const int parts = std::max(1, (s->starts[PIECES] + TV_PART - 1) / TV_PART);
        if (head.type == TV_MEND) {
            if (head.part >= groupsOf(parts, s->quality) || size < before + TV_PART) return;
            memcpy(s->mend[head.part], data + before, TV_PART);
            s->mends |= 1 << head.part;
            return mend(*s, head.part, parts);
        }
        if (head.part >= MOST_PARTS || bytes < 0 || size < before + bytes) return;
        if (s->parts >> head.part & 1) return void(twice++);
        memcpy(s->data + from, data + before, bytes);
        arrived(*s, head.part);
        mend(*s, head.part / groupSize(parts, s->quality), parts);
    }
    bool tell(TvGot &g) { // If there's something new to say
        return news && again(g);
    }
    bool again(TvGot &g) { // The same once more, as an answer may get lost. False before the first packet
        if (!serial) return false;
        news = false;
        g = { TV_GOT, uint8_t(mended), { uint8_t(twice >> 8), uint8_t(twice) }, big(serial), big(last), {}, {} };
        for (const Slot &s : slots) {
            const uint32_t after = s.number - last - 1;
            if (s.number && after < AT_ONCE) (after < 2 ? g.parts[after] : g.more[after - 2]) = big(s.parts);
        }
        return true;
    }

    uint32_t lastDone() const { return last; } // The number of the last picture that was drawn
    bool nextDraws() const { // Whether begin() would get a drawing
        const Slot *first = nullptr;
        for (const Slot &s : slots)
            if (s.number && (!first || int32_t(s.number - first->number) < 0)) first = &s;
        return first && first->quality >= DRAWS_FROM;
    }
    bool begin() { // On the next picture, if there's one. Then it has to go somewhere until finished() says it's done
        if (now) return false;
        Slot *first = nullptr;
        for (Slot &s : slots)
            if (s.number && (!first || int32_t(s.number - first->number) < 0)) first = &s;
        if (!first) return false;
        // All packets of the one before it may have been lost so far. It comes again, unless the Wii U gave it up
        if (first->number != last + 1 && int32_t(first->number - oldest) > 0) return false;
        quality = first->quality;
        drawn = 0;
        now = first;
        if (quality < DRAWS_FROM) todo = first->arrived; // A drawing is nothing for the unpackers, which may look here at any time
        return true;
    }
    // The whole of a drawing, once all of it is there, and how large it is. Then allDone() instead of take() and done()
    const uint8_t *whole(int &size) const {
        if (!now || quality < DRAWS_FROM || now->arrived != now->pieces) return nullptr;
        size = now->starts[PIECES];
        return now->data;
    }
    bool behind() const { // Two newer drawings are there, so the one it's at now needn't be shown
        int newer = 0;
        for (const Slot &s : slots) newer += now && s.number && int32_t(s.number - now->number) > 0 && s.quality >= DRAWS_FROM && s.arrived == s.pieces;
        return newer >= 2;
    }
    void allDone() { drawn = now->arrived; }
    void noDrawing() { if (now && quality >= DRAWS_FROM) allDone(); } // The rest of it won't come any more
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
        // When the second after it comes, the Wii U gave this one up. With drawings it says so
        const bool given = quality >= DRAWS_FROM ? int32_t(oldest - now->number) > 0 : int32_t(newest - now->number) >= 2;
        if (given && quality >= DRAWS_FROM && drawn != now->arrived) allDone(); // A part of a drawing is no use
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
        uint32_t number, pieces, arrived, parts, mends; // Mends: a bit for each group that has its packet for mending
        int quality, starts[PIECES + 1];
        uint8_t data[MOST_PARTS * TV_PART], mend[MOST_GROUPS][TV_PART];
    } slots[AT_ONCE] = {}; // One is drawn while the others fill up
    void arrived(Slot &s, int part) {
        s.parts |= 1u << part;
        // Which pieces are whole now
        uint32_t whole = 0;
        for (int i = 0; i < PIECES; i++) {
            if (!((s.pieces & ~s.arrived) >> i & 1)) continue;
            const int a = s.starts[i] / TV_PART, b = std::max(s.starts[i], s.starts[i + 1] - 1) / TV_PART;
            const uint32_t needs = allParts(b + 1) & ~allParts(a);
            if ((s.parts & needs) == needs) whole |= 1u << i;
        }
        s.arrived |= whole;
        if (&s == now && s.quality < DRAWS_FROM) todo |= whole;
    }
    void mend(Slot &s, int group, int parts) { // If one of the group is missing, and only one
        if (!(s.mends >> group & 1)) return;
        const int size = groupSize(parts, s.quality), first = group * size, end = std::min(first + size, parts);
        const uint32_t missing = allParts(end) & ~allParts(first) & ~s.parts;
        if (!missing || missing & (missing - 1)) return;
        const int part = __builtin_ctz(missing);
        const auto bytes = [&](int i) { return std::min(TV_PART, s.starts[PIECES] - i * TV_PART); };
        for (int i = first; i < end; i++)
            if (i != part) mix(s.mend[group], s.data + i * TV_PART, bytes(i));
        memcpy(s.data + part * TV_PART, s.mend[group], bytes(part));
        mended++;
        arrived(s, part);
    }
    Slot *now = nullptr;
    uint32_t newest = 0, last = 0, serial = 0, oldest = 0; // The highest number that came, the last one that's done, the newest packet, and the oldest one that the Wii U hasn't given up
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
