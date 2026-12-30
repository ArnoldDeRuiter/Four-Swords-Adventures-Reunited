// Plays the console and its devices in one program, over this computer's own network, and loses packets on purpose
#include <unistd.h>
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

static void drawTv(std::vector<uint8_t> &to, int grid, int n) { // Soft colors that move, and a block with hard edges
    const int w = 320 * grid, h = 240 * grid;
    to.resize(w * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t *d = &to[(y * w + x) * 4];
            const bool block = x / 16 == (n / 4) % (w / 16) && y / 16 % 3 == 0;
            d[0] = block ? 240 : (x + n) * 255 / (w + 400), d[1] = block ? 230 : y * 255 / h, d[2] = block ? 40 : 128, d[3] = 0;
        }
}
static float offFrom(TvOnDevice &tv, const std::vector<uint8_t> &sent, int grid) { // On average, for each color
    static std::vector<uint32_t> got(TvOnDevice::WIDTH * TvOnDevice::HEIGHT);
    int width = 0;
    tv.picture(got.data(), TvOnDevice::WIDTH, 0, width);
    if (width != 320 * grid) return 255;
    uint64_t off = 0;
    for (int y = 0; y < 240 * grid; y++)
        for (int x = 0; x < width; x++)
            for (int k = 0; k < 3; k++) off += abs(int(got[y * TvOnDevice::WIDTH + x] >> k * 8 & 255) - sent[(y * width + x) * 4 + k]);
    return off / float(width * width * 3 / 4 * 3);
}
static void television(int loses) {
    printf("The TV on two devices%s:\n", loses ? ", while packets get lost" : "");
    auto console = std::make_unique<Console>();
    console->begin();
    TvForDevices &tv = console->host.tv;
    CompanionPlayer p[2];
    for (int i = 0; i < 2; i++) p[i].loseEvery = loses ? loses + i : 0, p[i].start(200 + i, "127.0.0.1", PORT);
    rest(300);
    check(!tv.wanted(), "nothing is made for nobody");
    p[0].watch(true, false);
    check(soon([&] { return tv.wanted() == 2; }), "one asks for it");
    std::vector<uint8_t> sent;
    int n = 0;
    auto play = [&](int pictures, int grid) {
        int16_t loud[1600][2], heard[1066][2];
        for (int k = 0; k < pictures; k++) {
            drawTv(sent, grid, n++);
            tv.picture(sent.data(), grid);
            for (int i = 0; i < 1600; i++) loud[i][0] = 8000, loud[i][1] = -4000;
            tv.sound(loud[0], 1600);
            for (CompanionPlayer &d : p) d.tv.hear(heard[0], 1066);
            rest(33);
        }
        rest(150);
        tv.picture(sent.data(), grid);
        int16_t last[2] = { heard[1065][0], heard[1065][1] };
        return last[0] > 7000 && last[0] < 9000 && last[1] < -3000 && last[1] > -5000;
    };
    play(20, 2);
    p[1].watch(true, true);
    rest(100);
    check(!tv.wantsAll(), "all pictures only go out if everyone wants that");
    const uint32_t before = p[0].tv.shown();
    const bool heard = play(60, 2);
    check(p[0].tv.shown() - before > (loses ? 25 : 45), "most pictures are shown");
    printf("      %u of 60, packed in %u us each\n", p[0].tv.shown() - before, tv.packedMicros / tv.packedPictures);
    check(heard || loses, "the sound arrives, with left and right as they were");
    for (CompanionPlayer &d : p) check(soon([&] { tv.picture(sent.data(), 2); return offFrom(d.tv, sent, 2) < 5; }), "the last one looks as it was sent");
    tv.sharpness = 1;
    check(soon([&] { return tv.wanted() == 1; }), "the console may send a smaller one");
    play(10, 1);
    for (CompanionPlayer &d : p) check(soon([&] { tv.picture(sent.data(), 1); return offFrom(d.tv, sent, 1) < 6; }), "which arrives too");
    p[0].watch(false, false);
    p[1].watch(false, false);
    check(soon([&] { return !tv.wanted(); }), "and it ends when nobody watches");
    p[1].watch(true, true);
    check(soon([&] { return tv.wantsAll(); }), "someone alone can have all pictures");
    play(10, 1);
    check(soon([&] { tv.picture(sent.data(), 1); return offFrom(p[1].tv, sent, 1) < 6; }), "and sees them again");
    console->host.use(p[1].player(), true); // Either of them may have come first
    check(soon([&] { return p[1].inUse() && !p[0].inUse(); }), "a device knows when its GBA is in use");
}
static void brokenTv() {
    printf("Broken pictures:\n");
    static TvOnDevice tv;
    static TvForDevices from;
    TvForDevices::Wishes wishes[lan::PLACES];
    wishes[0].watches = wishes[0].hears = true;
    std::vector<uint8_t> dots;
    std::vector<std::vector<uint8_t>> good;
    int16_t loud[1600][2] = {};
    for (int n = 0; n < 40; n++) {
        from.round(wishes, [&](int, const void *data, int size) { good.emplace_back((const uint8_t *)data, (const uint8_t *)data + size); });
        drawTv(dots, 2, n * 9);
        if (from.wanted() == 2) from.picture(dots.data(), 2);
        from.sound(loud[0], 1600);
        rest(10);
    }
    check(good.size() > 50, "there are packets to break");
    bool fit = true;
    for (auto &g : good) fit &= g.size() <= SCREEN_PACKET;
    check(fit, "and each fits in one piece of the network");
    srand(2);
    for (int n = 0; n < 60000; n++) {
        const std::vector<uint8_t> &g = good[n % good.size()]; // In their order, or hardly any picture would be whole
        if (n % good.size() == 0) tv.restart();
        const int length = n % 30 ? g.size() : 1 + rand() % g.size();
        std::unique_ptr<uint8_t[]> data(new uint8_t[length]);
        memcpy(data.get(), g.data(), length);
        if (n % 20 == 0) for (int k = rand() % 4; k >= 0; k--) data[rand() % (n % 40 ? length : std::min(length, 90))] = rand();
        if (data[0] == MUSIC_PART) tv.readSound(data.get(), length);
        else tv.read(data.get(), length);
        tv.draw([](const void *, int) {});
        int16_t heard[64];
        tv.hear(heard, 32);
    }
    check(tv.shown() > 100, "60000 of them do no harm");
}

int main(int count, char **words) {
    const int part = count > 1 ? atoi(words[1]) : 0; // All of them without a number
    PORT += part;
    if (!part || part == 1) nonsense();
    if (!part || part == 2) playing(0);
    if (!part || part == 3) playing(9);
    if (!part || part == 4) places();
    if (!part || part == 5) television(0);
    if (!part || part == 6) television(11);
    if (!part || part == 7) brokenTv();
    printf(failures ? "%d FAILED\n" : "All good\n", failures);
    return failures != 0;
}
