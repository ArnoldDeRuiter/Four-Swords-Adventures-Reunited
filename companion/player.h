// A player's device: joins the game, sends its buttons, and has its GBA's picture and sound ready. Each app draws, plays and reads buttons itself
#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include "tv-player.h"

class CompanionPlayer {
public:
    static const int WIDTH = ACROSS * 8, HEIGHT = DOWN * 8, SOUND_RATE = 32888; // What a GBA makes at the TV's speed
    enum Status { SEARCHING, NO_PLACE, UNLIKE, WAITING, PLAYING }; // Waiting: joined, but it has no player yet
    int loseEvery = 0; // For tests
    void (*onThread)() = nullptr; // Called first on the network's own thread, for an app that wants to place it

    ~CompanionPlayer() { stop(); }
    bool start(uint32_t device, const char *address, uint16_t port = lan::PORT) {
        stop();
        sound.ring = ring;
        sound.restart();
        net.loseEvery = loseEvery;
        if (!net.open(device, address, port)) return false;
        stopping = false;
        thread = std::thread([this] { run(); });
        return true;
    }
    void stop() {
        stopping = true;
        if (thread.joinable()) thread.join();
        status_ = SEARCHING, player_ = -1;
    }

    Status status() const { return status_; }
    int player() const { return player_; } // From 0, or -1
    bool shakes() const { return lan::microseconds() - shookAt < 150000; } // Said again every 33 ms while it goes on
    bool inUse() const { return used; } // The GBA shows more than "Look at the TV screen!"
    void watch(bool on, bool fast) { wants = on ? WATCHES | MUSIC | (fast ? FAST : 0) : 0; } // The TV's picture and sound too
    TvOnDevice tv; // Its picture() and hear() are for the app
    void hold(uint32_t buttons) { held = buttons & (0xF00003FF | 0x0F000000); } // As a 3DS has them: see KEYS in link.h

    uint32_t picture(uint32_t *to, int row, uint32_t seen) { // Copies it if it isn't the one that was seen, and returns its number. Red is the lowest byte
        std::lock_guard<std::mutex> guard(lock);
        if (pictures == seen) return seen;
        for (int y = 0; y < HEIGHT; y++) memcpy(to + y * row, whole + y * WIDTH, WIDTH * 4);
        return pictures;
    }
    void hear(int16_t *to, int count) { // The next samples
        std::lock_guard<std::mutex> guard(soundLock);
        for (int i = 0; i < count; i++, played++) {
            int16_t &s = ring[played % SoundReceiver::RING];
            to[i] = s, s = 0; // Or it would come again
        }
    }

private:
    lan::Client net;
    std::thread thread;
    std::atomic<bool> stopping{ true };
    std::atomic<Status> status_{ SEARCHING };
    std::atomic<int> player_{ -1 };
    std::atomic<uint32_t> held{ 0 }, shookAt{ lan::microseconds() - 1000000 }, wants{ 0 };
    std::atomic<bool> used{ false };

    ScreenReceiver screen;
    uint32_t dots[WIDTH * HEIGHT] = {}, whole[WIDTH * HEIGHT] = {}; // While it comes in, and the last one that was complete
    uint32_t pictures = 1;
    std::mutex lock, soundLock;
    SoundReceiver sound;
    int16_t ring[SoundReceiver::RING] = {};
    uint32_t played = 0;

    static uint32_t color(uint16_t c) {
        const auto full = [](uint32_t v) { return v << 3 | v >> 2; };
        return full(c & 31) | full(c >> 5 & 31) << 8 | full(c >> 10 & 31) << 16 | 0xFF000000;
    }
    void show() {
        std::lock_guard<std::mutex> guard(lock);
        memcpy(whole, dots, sizeof(whole));
        if (!++pictures) pictures = 1;
    }
    void begin() { // Nobody should play on with an old picture
        screen.restart();
        tv.restart();
        for (uint32_t &d : dots) d = 0xFF000000;
        show();
    }
    void run() {
        const uint32_t FRAME = 1000000 / 60;
        uint32_t nextState = lan::microseconds(), since = 0, joins = net.joins;
        bool changed = false, joined = false;
        if (onThread) onThread();
        uint16_t number = 0;
        begin();
        while (!stopping) {
            net.wait(2);
            bool answer = false;
            net.receive([&](const uint8_t *data, int size) {
                if (joins != net.joins) return; // It's begun anew below, and everything comes again
                if (data[0] == SCREEN) {
                    screen.read(data, size, [&](int t, const uint16_t *tile) {
                        uint32_t *to = dots + t / ACROSS * 8 * WIDTH + t % ACROSS * 8;
                        for (int i = 0; i < DOTS; i++) to[i / 8 * WIDTH + i % 8] = color(tile[i]);
                    });
                    answer = true;
                    if (!changed) since = lan::microseconds();
                    changed = !screen.whole;
                    if (screen.whole) show();
                }
                else if (data[0] == SOUND) {
                    std::lock_guard<std::mutex> guard(soundLock);
                    sound.read(data, size, played);
                }
                else if (data[0] == lan::TV_PART_OF) tv.read(data, size);
                else if (data[0] == MUSIC_PART) tv.readSound(data, size);
                else if (data[0] == SEAT && size >= int(sizeof(Seat))) {
                    player_ = std::min<int>(data[1], lan::PLACES) - 1;
                    shookAt = lan::microseconds() - (data[3] & SHAKES ? 0 : 1000000);
                    used = data[3] & IN_USE;
                }
            });
            tv.draw([&](const void *data, int size) { net.send(data, size); });
            const uint32_t now = lan::microseconds();
            if (changed && now - since > 100000) show(), changed = false; // The end of it doesn't come
            const bool isJoined = net.now() == lan::Client::JOINED;
            if (joins != net.joins || joined != isJoined) begin(), player_ = -1, changed = answer = false, nextState = now;
            joins = net.joins, joined = isJoined;
            status_ = joined ? player_ < 0 ? WAITING : PLAYING : net.now() == lan::Client::NO_PLACE ? NO_PLACE : net.now() == lan::Client::UNLIKE ? UNLIKE : SEARCHING;
            if (answer) {
                const Arrived a = screen.tell();
                net.send(&a, sizeof(a));
            }
            if (!joined || int32_t(now - nextState) < 0) continue;
            nextState = now - nextState > FRAME * 3 ? now + FRAME : nextState + FRAME;
            State s = {};
            s.type = STATE;
            s.number = big(++number);
            s.buttons = big(held | HEARS | PACKS | wants);
            net.send(&s, sizeof(s));
        }
        net.shut();
    }
};
