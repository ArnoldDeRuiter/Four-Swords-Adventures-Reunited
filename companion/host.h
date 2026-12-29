// The console's side of the second screens: sends each player's GBA to their device, and gets its buttons. As handhelds.cpp does it for the 3DS
#pragma once
#include <atomic>
#include <mutex>
#include "lan.h"

class CompanionHost {
public:
    static const int PER_FRAME = 4; // How often round() should be called in each frame
    lan::Host net;

    bool open(uint16_t port = lan::PORT) { return net.open(port); }

    // From any thread
    bool there(int place) const { return devices[place].there; }
    uint32_t buttons(int place) const { return devices[place].there ? devices[place].keys.load() : 0; } // The GBA's ten, and the right stick from bit 24
    bool hears(int player) const { // Someone's device plays this player's sound
        for (const Device &d : devices)
            if (d.there && d.hears && d.player == player) return true;
        return false;
    }
    void shake(int place, bool on) { devices[place].shakes = on; }
    void seat(int place, int player) { devices[place].player = player; } // Whose GBA it shows, or -1
    void show(int player, const uint32_t *picture) { // 160 rows of 256 dots, as the emulator makes them
        for (Device &d : devices) {
            if (!d.there || d.player != player) continue;
            std::lock_guard<std::mutex> guard(d.lock);
            // First all of the last one, or the device would show parts of both. But not for long
            if (d.shows != player || (d.hasPicture && d.screen.halfway() && ++d.passed < 6)) continue;
            d.passed = 0;
            d.screen.look(picture);
            d.hasPicture = true;
        }
    }
    void sound(int player, int sample) { // From one thread for each player
        for (Device &d : devices)
            if (d.there && d.hears && d.player == player) d.sound.add(sample);
    }

    // From the network's thread
    void round() {
        net.receive([&](int place, const uint8_t *data, int size) { read(devices[place], data, size); });
        turn++;
        for (int i = 0; i < lan::PLACES; i++) sendTo(i);
    }

private:
    struct Device {
        std::atomic<bool> there{ false }, hears{ false }, shakes{ false };
        bool shook = false;
        std::atomic<int> player{ -1 };
        std::atomic<uint32_t> keys{ 0 };
        uint32_t heardAt = 0, joined = 0;
        bool packs = false;
        SoundSender sound;
        std::mutex lock; // For the rest
        int shows = -1, passed = 0;
        bool hasPicture = false;
        ScreenSender screen;
    } devices[lan::PLACES];
    uint32_t turn = 0;

    static void read(Device &d, const uint8_t *data, int size) {
        const uint32_t now = lan::microseconds();
        if (data[0] == STATE && size >= OLD_STATE) {
            State s = {};
            memcpy(&s, data, std::min<int>(size, sizeof(s)));
            const uint32_t b = big(s.buttons);
            d.heardAt = now;
            d.hears = b & HEARS;
            d.packs = b & PACKS;
            d.keys = (b & 0x0F0003FF) | (b >> 28 & 15) << 4; // The left stick's directions are the highest four
        }
        else if (data[0] == ARRIVED && size >= int(sizeof(Arrived))) {
            Arrived a;
            memcpy(&a, data, sizeof(a));
            std::lock_guard<std::mutex> guard(d.lock);
            d.screen.arrived(a, now);
        }
    }
    void sendTo(int place) {
        Device &d = devices[place];
        const bool there = net.there(place);
        const int player = d.player;
        const bool shakes = d.shakes;
        bool tell = turn % (shakes ? 8 : 120) == 0 || shakes != d.shook;
        if (there && (!d.there || d.joined != net.joined(place) || d.shows != player)) {
            std::lock_guard<std::mutex> guard(d.lock);
            if (d.joined != net.joined(place)) d.sound.forget(), d.heardAt = lan::microseconds();
            d.joined = net.joined(place);
            d.screen.restart();
            d.hasPicture = false;
            d.shows = player;
            tell = true;
        }
        if (!there) d.keys = 0, d.hears = false;
        d.there = there;
        if (!there) return;
        const uint32_t now = lan::microseconds();
        if (now - d.heardAt > 1000000) d.keys = 0; // Its buttons aren't held for good if it's gone
        if (tell) {
            const Seat seat = { SEAT, uint8_t(player + 1), VERSION, shakes };
            d.shook = shakes;
            net.send(place, &seat, sizeof(seat));
        }
        if (now - d.heardAt > 60000) return; // It has too much to do, and more would only make that worse
        d.sound.round([&](const uint8_t *data, int size) { net.send(place, data, size); });
        uint8_t packet[lan::MOST];
        bool begun = false;
        for (int i = 0; i < 6; i++) {
            int size;
            {
                std::lock_guard<std::mutex> guard(d.lock);
                if (player < 0 || !d.hasPicture) return;
                if (!begun) d.screen.packs = d.packs, d.screen.moment(), d.screen.waitedLong(now, 20000);
                begun = true;
                size = d.screen.fill(packet, now);
            }
            if (!size) return;
            net.send(place, packet, size);
        }
    }
};
