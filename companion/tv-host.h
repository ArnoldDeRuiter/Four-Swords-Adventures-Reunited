// Sends the TV's picture and sound to the devices that want them, all of them the same. As tv-packer.cpp does it for the 3DS
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include "lan.h"
#include "../handheld/packer.h"

class TvForDevices {
public:
    static const int WIDTH = PicturePacker::WIDTH, HEIGHT = PicturePacker::HEIGHT, MOST_STREAMS = 4;
    struct Wishes {
        bool watches = false, fast = false, hears = false;
    };
    std::atomic<int> sharpness{ 2 }; // The picture is so many times 320 by 240
    void (*onThread)() = nullptr; // Called on the thread that packs, once
    std::atomic<uint32_t> packedPictures{ 0 }, packedMicros{ 0 };

    ~TvForDevices() {
        {
            std::lock_guard<std::mutex> guard(lock);
            stopping = true;
        }
        wake.notify_all();
        if (thread.joinable()) thread.join();
    }

    // For the game
    int wanted() const { return grid; } // 0 if nobody watches, or the sharpness that picture() should have
    bool wantsAll() const { return fast; } // Or only every second one
    void picture(const uint8_t *dots, int as) { // From the top left, 4 bytes for each dot: red, green, blue, unused
        std::lock_guard<std::mutex> guard(lock);
        newest.assign(dots, dots + WIDTH * HEIGHT * 4 * as * as);
        newestGrid = as, isNew = true;
    }
    void sound(const int16_t *leftAndRight, int count) { // 48000 a second, of which two of three go out
        if (!hears) return;
        for (int i = 0; i < count; i++, leftAndRight += 2) {
            const int l = leftAndRight[0], r = leftAndRight[1];
            if (third == 1) out((before[1][0] + 2 * before[0][0] + l) / 4, (before[1][1] + 2 * before[0][1] + r) / 4);
            else if (third == 2) out((before[0][0] + l) / 2, (before[0][1] + r) / 2);
            memcpy(before[1], before[0], sizeof(before[0]));
            before[0][0] = l, before[0][1] = r;
            third = (third + 1) % 3;
        }
    }

    // For the network's thread
    bool shows(int place) const { return watchers[place].on; }
    void arrived(int place, const uint8_t *data, int size) {
        TvGot got = {};
        if (size < int(sizeof(lan::TvPart)) + OLD_GOT || data[1] >= MOST_STREAMS) return;
        memcpy(&got, data + sizeof(lan::TvPart), std::min<int>(size - sizeof(lan::TvPart), sizeof(got)));
        watchers[place].streams[data[1]].arrived(got, lan::microseconds());
    }
    template <typename Send> void round(const Wishes *wishes, Send send) {
        const uint32_t now = lan::microseconds();
        sendSound(wishes, send);
        int watching = 0, quick = 0;
        for (int i = 0; i < lan::PLACES; i++) watching += wishes[i].watches, quick += wishes[i].watches && wishes[i].fast;
        fast = watching && quick == watching;
        const int as = watching ? std::clamp<int>(sharpness, 1, 2) : 0, streams = as * as;
        for (int i = 0; i < lan::PLACES; i++) {
            Watcher &w = watchers[i];
            if (wishes[i].watches && (!w.on || as != grid)) for (TvSender &s : w.streams) s.restart();
            w.on = wishes[i].watches;
        }
        grid = as;
        if (!watching) return;
        if (!thread.joinable()) thread = std::thread([this] { work(); });
        showPacked(now);
        packNext(now, streams);
        sendPictures(now, streams, watching, send);
    }

private:
    struct Watcher {
        bool on = false;
        TvSender streams[MOST_STREAMS];
    } watchers[lan::PLACES];
    std::atomic<int> grid{ 0 };
    std::atomic<bool> fast{ false }, hears{ false };
    uint32_t number = 0;
    uint64_t bytes = 0;
    TvQuality quality;

    // --- Packing, on a thread of its own ---
    enum Stage { IDLE, PACKING, PACKED };
    std::thread thread;
    std::mutex lock; // For the newest picture and the beginning of a job
    std::condition_variable wake;
    bool stopping = false, isNew = false;
    std::vector<uint8_t> newest;
    int newestGrid = 0;
    std::atomic<Stage> stage{ IDLE };
    struct Job {
        int grid = 0, quality = 0;
        uint32_t missing[MOST_STREAMS] = {};
    } job;
    std::unique_ptr<Packed[]> packed{ new Packed[3 * MOST_STREAMS]() }; // Two are sent while the next is packed
    int into = 0;

    void work() {
        if (onThread) onThread();
        PicturePacker packer;
        std::vector<uint8_t> now, last;
        std::unique_ptr<uint8_t[]> room(new uint8_t[PicturePacker::MOST_IN_ROW]);
        int lastQuality = 0;
        while (true) {
            {
                std::unique_lock<std::mutex> guard(lock);
                wake.wait(guard, [&] { return stopping || stage == PACKING; });
                if (stopping) return;
                now.swap(newest);
                job.grid = newestGrid;
            }
            const uint32_t began = lan::microseconds();
            const bool all = last.size() != now.size() || lastQuality != job.quality; // The pieces of one picture have the same quality
            if (lastQuality != job.quality) packer.begin(lastQuality = job.quality);
            const int line = WIDTH * job.grid * 4;
            for (int s = 0; s < job.grid * job.grid; s++) {
                Packed &p = packed[into * MOST_STREAMS + s];
                p.pieces = 0, p.quality = job.quality;
                for (int i = 0; i < PIECES; i++) {
                    const int at = (s / job.grid * HEIGHT + i / 2 * 16) * line + (s % job.grid * WIDTH + i % 2 * PIECE_WIDTH) * 4;
                    p.sizes[i] = 0;
                    bool same = !all && !(job.missing[s] >> i & 1);
                    for (int y = 0; y < 16 && same; y++) same = !memcmp(&now[at + y * line], &last[at + y * line], PIECE_WIDTH * 4);
                    if (same) continue;
                    p.sizes[i] = packer.piece(&now[at], line, PIECE_WIDTH, room.get(), MOST_IN_PIECE);
                    memcpy(p.data[i], room.get(), p.sizes[i]);
                    p.pieces |= 1u << i;
                }
            }
            now.swap(last);
            packedPictures++, packedMicros += lan::microseconds() - began;
            stage = PACKED;
        }
    }
    void showPacked(uint32_t now) {
        if (stage != PACKED) return;
        stage = IDLE;
        uint32_t any = 0, most = 0;
        Packed *const all = &packed[into * MOST_STREAMS];
        const int streams = job.grid * job.grid;
        for (int s = 0; s < streams; s++) {
            any |= all[s].pieces;
            if (__builtin_popcount(all[s].pieces) > __builtin_popcount(most)) most = all[s].pieces;
        }
        if (!any || job.grid != grid) return;
        // All of them, even without pieces, so the device knows which belong together
        number++;
        quality.packed(now, most);
        for (Watcher &w : watchers)
            for (int s = 0; s < streams && w.on; s++) w.streams[s].show(&all[s], now, number, w.streams[s].losesMany);
        into = (into + 1) % 3;
    }
    void packNext(uint32_t now, int streams) {
        if (stage != IDLE) return;
        for (const Watcher &w : watchers)
            for (int s = 0; s < streams && w.on; s++)
                if (w.streams[s].waits(now)) return;
        std::lock_guard<std::mutex> guard(lock);
        if (!isNew || newestGrid != grid) return;
        isNew = false;
        for (int s = 0; s < streams; s++) {
            job.missing[s] = 0;
            for (const Watcher &w : watchers) if (w.on) job.missing[s] |= w.streams[s].missing(now);
        }
        job.quality = quality.most(fast);
        stage = PACKING;
        wake.notify_one();
    }
    template <typename Send> void sendPictures(uint32_t now, int streams, int watching, Send send) {
        alignas(8) uint8_t packet[lan::MOST];
        uint32_t packets = 0, lost = 0;
        for (int i = 0; i < lan::PLACES; i++)
            for (int s = 0; s < streams && watchers[i].on; s++) {
                TvSender &t = watchers[i].streams[s];
                const lan::TvPart head = { lan::TV_PART_OF, uint8_t(s), uint8_t(grid), 0 };
                t.round(now, 6, packet + sizeof(head), [&](const uint8_t *, int size) {
                    memcpy(packet, &head, sizeof(head));
                    send(i, packet, size + int(sizeof(head)));
                    bytes += size;
                });
                packets += t.packets, lost += t.again - t.needless;
            }
        quality.look(now, bytes / (streams * watching), packets, lost, number);
    }

    // --- The sound ---
    MusicSender music;
    int16_t before[2][2] = {};
    int third = 0;
    void out(int left, int right) {
        const int16_t both[2] = { int16_t(right), int16_t(left) };
        music.add(both, 1);
    }
    template <typename Send> void sendSound(const Wishes *wishes, Send send) {
        bool any = false;
        for (int i = 0; i < lan::PLACES; i++) any |= wishes[i].hears;
        if (any != hears) music.forget(), hears = any;
        uint8_t packet[MusicSender::SIZE_OF_ALL];
        const int size = any ? music.packet(packet) : 0;
        for (int i = 0; i < lan::PLACES && size; i++) if (wishes[i].hears) send(i, packet, size);
    }
};
