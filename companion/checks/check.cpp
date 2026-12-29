// Plays the console and its devices in one program, over this computer's own network, and loses packets on purpose
#include <cstdio>
#include <cstdlib>
#include <memory>
#include "../host.h"
#include "../player.h"

static uint16_t PORT = 45190; // Each part has its own, so they can run at the same time
static int failures = 0;
static void check(bool good, const char *what) {
    printf("%s  %s\n", good ? "ok  " : "FAIL", what);
    failures += !good;
}
static void rest(int milliseconds) { usleep(milliseconds * 1000); }

static uint32_t picture[160 * 256];
static void draw(int n) {
    for (int y = 0; y < 160; y++)
        for (int x = 0; x < 256; x++) picture[y * 256 + x] = 0x8000 | (((x / 8 * 7 + y / 8 * 13 + n) * 2654435761u >> 17) & (x < 120 ? 0x7FFF : 0x0C63)) | (y == n % 160);
}
static uint32_t expected(int x, int y) {
    const uint32_t c = picture[y * 256 + x];
    const auto full = [](uint32_t v) { return v << 3 | v >> 2; };
    return full(c & 31) | full(c >> 5 & 31) << 8 | full(c >> 10 & 31) << 16 | 0xFF000000;
}
static bool isSame(CompanionPlayer &p) {
    static uint32_t got[160 * 240];
    p.picture(got, 240, 0);
    for (int i = 0; i < 160 * 240; i++)
        if (got[i] != expected(i % 240, i / 240)) return false;
    return true;
}
template <typename Is> static bool soon(Is is, int milliseconds = 2000) {
    for (int i = 0; i < milliseconds / 5; i++) {
        if (is()) return true;
        rest(5);
    }
    return is();
}

struct Console {
    CompanionHost host;
    std::atomic<bool> stopping{ false };
    std::thread thread;
    bool begin() {
        if (!host.open(PORT)) return false;
        for (int i = 0; i < 4; i++) host.seat(i, i);
        thread = std::thread([this] { while (!stopping) host.round(), rest(4); });
        return true;
    }
    ~Console() {
        stopping = true;
        if (thread.joinable()) thread.join();
    }
};

static void playing(int loseEvery) {
    printf("One of %d packets lost:\n", loseEvery);
    auto console = std::make_unique<Console>();
    console->host.net.loseEvery = loseEvery;
    check(console->begin(), "the console's network opens");
    CompanionPlayer p;
    p.loseEvery = loseEvery;
    check(p.start(77, "127.0.0.1", PORT), "the device's network opens");
    check(soon([&] { return p.player() == 0; }), "it becomes player 1");
    p.hold(1 | 1u << 28 | 1u << 25);
    check(soon([&] { return console->host.buttons(0) == (1 | 1 << 4 | 1 << 25); }), "A, the stick to the right and a formation arrive");
    int heard = 0;
    for (int n = 0; n < 120; n++) {
        draw(n);
        console->host.show(0, picture);
        for (int i = 0; i < 548; i++) console->host.sound(0, 100);
        int16_t samples[548];
        p.hear(samples, 548);
        for (int16_t s : samples) heard += s == 100 * SoundReceiver::LOUDER;
        rest(16);
    }
    check(soon([&] { console->host.show(0, picture); return isSame(p); }), "after 120 pictures it shows exactly the last one");
    printf("      %d of %d samples heard\n", heard, 120 * 548);
    check(heard > 120 * 548 * 8 / 10, "most of the sound is heard");
    p.stop();
    check(soon([&] { return !console->host.there(0); }, 500), "the console sees at once that it left");
    check(console->host.buttons(0) == 0, "and holds none of its buttons");
}

static void places() {
    printf("Places:\n");
    auto console = std::make_unique<Console>();
    console->begin();
    CompanionPlayer p[5];
    for (int i = 0; i < 4; i++) {
        p[i].start(100 + i, "127.0.0.1", PORT);
        check(soon([&] { return p[i].player() == i; }), "the next one gets the next place");
    }
    p[4].start(104, "127.0.0.1", PORT);
    check(soon([&] { return p[4].status() == CompanionPlayer::NO_PLACE; }), "a fifth is told that it's full");
    p[2].stop();
    check(soon([&] { return p[4].player() == 2; }), "and gets a place once one is free");
    p[4].stop();
    p[1].stop();
    p[1].start(101, "127.0.0.1", PORT);
    check(soon([&] { return p[1].player() == 1; }), "someone who comes back has their old place");
    draw(5);
    console->host.show(1, picture);
    check(soon([&] { console->host.show(1, picture); return isSame(p[1]); }), "and the picture");
    console->host.seat(1, 3);
    check(soon([&] { return p[1].player() == 3; }), "the console can give a device another player");
    console.reset();
    check(soon([&] { return p[0].status() == CompanionPlayer::SEARCHING; }, 5000), "without the console they look for it again");
    console = std::make_unique<Console>();
    console->begin();
    check(soon([&] { return p[0].player() >= 0; }), "and find it");
}

static void nonsense() {
    // Anything on the network can send these. Built with -fsanitize, so it stops at the first mistake
    printf("Nonsense:\n");
    static ScreenReceiver screen;
    static SoundReceiver sound;
    static int16_t ring[SoundReceiver::RING];
    sound.ring = ring;
    screen.restart(), sound.restart();
    static ScreenSender sender;
    sender.packs = true;
    draw(1);
    sender.look(picture);
    uint8_t good[lan::MOST];
    const int size = sender.fill(good, 0);
    check(size > 0 && size <= SCREEN_PACKET, "a packet fits in one piece of the network");
    srand(1);
    for (int n = 0; n < 300000; n++) {
        const int length = n & 1 ? size - rand() % 9 : 1 + rand() % SCREEN_PACKET;
        std::unique_ptr<uint8_t[]> data(new uint8_t[length]); // Exactly as long, so reading further is noticed
        if (n & 1) {
            memcpy(data.get(), good, length);
            for (int k = rand() % 6; k >= 0; k--) data[rand() % length] = rand();
        }
        else for (int i = 0; i < length; i++) data[i] = rand();
        screen.read(data.get(), length, [](int t, const uint16_t *) { if (t < 0 || t >= TILES) abort(); });
        sound.read(data.get(), length, n * 100u);
    }
    check(true, "300000 broken packets do no harm");
}

int main(int count, char **words) {
    const int part = count > 1 ? atoi(words[1]) : 0; // All of them without a number
    PORT += part;
    if (!part || part == 1) nonsense();
    if (!part || part == 2) playing(0);
    if (!part || part == 3) playing(9);
    if (!part || part == 4) places();
    printf(failures ? "%d FAILED\n" : "All good\n", failures);
    return failures != 0;
}
