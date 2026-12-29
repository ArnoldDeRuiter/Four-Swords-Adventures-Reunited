// The console's side of the second screens: sends each player's GBA to their device, and gets its buttons. As handhelds.cpp does it for the 3DS
#pragma once
#include <atomic>
#include <mutex>
#include "tv-host.h"

class CompanionHost {
public:
    static const int PER_FRAME = 4; // How often round() should be called in each frame
    lan::Host net;
    TvForDevices tv; // Its picture() and sound() are for the game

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
    void use(int place, bool on) { devices[place].inUse = on; } // Its GBA shows more than "Look at the TV screen!"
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
        net.receive([&](int place, const uint8_t *data, int size) { data[0] == lan::TV_GOT_OF ? tv.arrived(place, data, size) : read(devices[place], data, size); });
        turn++;
        for (int i = 0; i < lan::PLACES; i++) sendTo(i);
        TvForDevices::Wishes wishes[lan::PLACES];
        for (int i = 0; i < lan::PLACES; i++) {
            const Device &d = devices[i];
            if (d.there && lan::microseconds() - d.heardAt < 100000) wishes[i] = { bool(d.wants & WATCHES), bool(d.wants & FAST), bool(d.wants & MUSIC) };
            else wishes[i] = { tv.shows(i), false, false }; // For a moment without a word it needn't begin anew
        }
        tv.round(wishes, [&](int place, const void *data, int size) { net.send(place, data, size); });
    }

private:
    struct Device {
        std::atomic<bool> there{ false }, hears{ false }, shakes{ false }, inUse{ false };
        uint8_t told = 0; // The flags
        uint32_t wants = 0; // About the TV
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
            d.wants = b & (WATCHES | FAST | MUSIC);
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
        const uint8_t flags = (d.shakes ? SHAKES : 0) | (d.inUse ? IN_USE : 0);
        bool tell = turn % (flags & SHAKES ? 8 : 30) == 0 || flags != d.told;
        if (there && (!d.there || d.joined != net.joined(place) || d.shows != player)) {
            std::lock_guard<std::mutex> guard(d.lock);
            if (d.joined != net.joined(place)) d.sound.forget(), d.heardAt = lan::microseconds();
            d.joined = net.joined(place);
            d.screen.restart();
            d.hasPicture = false;
            d.shows = player;
            tell = true;
        }
        if (!there) d.keys = 0, d.hears = false, d.wants = 0;
        d.there = there;
        if (!there) return;
        const uint32_t now = lan::microseconds();
        if (now - d.heardAt > 1000000) d.keys = 0; // Its buttons aren't held for good if it's gone
        if (tell) {
            const Seat seat = { SEAT, uint8_t(player + 1), VERSION, flags };
            d.told = flags;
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
