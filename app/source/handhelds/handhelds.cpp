#include "handhelds.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <malloc.h>
#include <mutex>
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <nn/uds.h>
#include <proc_ui/procui.h>
#include "choices.h"
#include "drawn-packer.h"
#include "folder.h"
#include "log.h"
#include "menu.h"
#include "system.h"
#include "small-picture.h"
#include "test-script.h"
#include "tv.h"
#include "tv-packer.h"
#include "../../../handheld/drawn.h"
#include "../../../handheld/link.h"
#include "../../../handheld/music.h"
#include "gamecube.h"
#include "../../../handheld/packer.h"
#include "../../../handheld/picture.h"
#include "../../../handheld/screen.h"
#include "../../../handheld/sound.h"
#include "../../../handheld/tv.h"
namespace uds = nn::uds::Cafe;

HandheldStats handheldStats;

struct Handheld {
    // Its node in the network is its number and 2, as the console itself is 1
    std::atomic<bool> there{ false }, hears{ false };
    bool watches = false, fast = false, wantsMusic = false, mends = false, draws = false, bends = false; // The TV's picture and sound. Only our thread uses these
    bool packs = false; // It knows packed packets of the GBA's screen
    TvSender tv;
    std::atomic<uint32_t> silence{ 0 }, shown{ 0 }, about{ 0 }, begun{ 0 }, holes{ 0 }, errors{ 0 }, drawing{ 0 }; // For the report, as in HandheldNotes
    std::atomic<bool> tells{ false }, was{ false };
    std::atomic<int> player{ -1 };
    std::atomic<uint32_t> keys{ 0 }, heardAt{ 0 };
    SoundSender sound;
    uint8_t why = 0; // What it said about the last time that it lost the network
    int shows = -1; // The player that the screen was last begun for
    bool hasPicture = false;
    int passed = 0; // Pictures of the GBA in a row that weren't looked at
    std::mutex lock; // For the rest: the GBAs' threads bring pictures, and ours sends them
    ScreenSender screen;
};
static Handheld handhelds[HANDHELDS];

static OSThread *thread = nullptr;
static std::atomic<bool> stopping{ false }, away{ false }, closed{ false }; // Away in the HOME menu
static std::atomic<const char *> doing{ "nothing" }; // For the notes, if it hangs
static uds::EndpointDescriptor in, out;
static bool ready = false, open = false;

static uint32_t microseconds() { return uint32_t(OSTicksToMicroseconds(OSGetSystemTime())); }
static int32_t resultOf(nn::Result r) {
    int32_t n;
    static_assert(sizeof(r) == sizeof(n));
    memcpy(&n, &r, sizeof(n));
    return n;
}
static bool good(nn::Result r) { return resultOf(r) >= 0; }
static bool worked(const char *what, nn::Result r) {
    if (!good(r)) note("3DS: %s failed, %08X", what, (unsigned)resultOf(r));
    return good(r);
}

// --- The network. Only our thread uses it ---

#ifndef RADIO
#define RADIO 0 // The radio's channel: the console chooses. make RADIO=11 takes that one; 1, 6 and 11 are possible
#endif
static bool openNetwork() {
    static void *work = memalign(0x1000, uds::kWorkMemorySize);
    static nn::cfg::CTR::UserName name = { u"Wii U" };
    static const char about[] = "Four Swords";
    ready = work && worked("starting", uds::Initialize(work, uds::kWorkMemorySize, &name));
    open = ready &&
        worked("opening the network", uds::CreateNetwork(KIND, HANDHELDS + 1, GAME_ID, PASSWORD, sizeof(PASSWORD), RADIO, about, sizeof(about)));
    if (!open || !worked("the first end", uds::CreateEndpoint(&in)) || !worked("the second end", uds::CreateEndpoint(&out)) ||
        !worked("listening", uds::Attach(&in, UDS_BROADCAST_NODE_ID, CHANNEL, 0x3000)) || !worked("letting others in", uds::AllowToConnect()))
        return false;
    uint8_t radio = 0;
    uds::GetChannel(&radio);
    note("3DS: the network is open on channel %d", radio);
    return true;
}
static void closeNetwork() {
    for (Handheld &h : handhelds) h.there = h.hears = h.watches = h.wantsMusic = false, h.keys = 0;
    if (in) uds::DestroyEndpoint(&in);
    if (out) uds::DestroyEndpoint(&out);
    in = out = 0;
    smallEvery = 0;
    if (open) uds::DestroyNetwork();
    if (ready) uds::Finalize();
    if (open)
        note("3DS: the network is closed; %u packets so far, %u of them with sound, %u tiles again", (unsigned)handheldStats.packets,
            (unsigned)handheldStats.sounds, (unsigned)handheldStats.again);
    if (open) note("3DS: the TV's picture: %s", sharingNotes());
    for (const Handheld &h : handhelds)
        if (open && h.was)
            note("3DS %d: %u packets, %u again, %u mended with %u, %u pictures unfinished", int(&h - handhelds) + 1, (unsigned)h.tv.packets, (unsigned)h.tv.again,
                (unsigned)h.tv.mended, (unsigned)h.tv.mends, (unsigned)h.tv.unfinished);
    open = ready = false;
}

static void lookWhoIsThere() {
    uds::ConnectionStatus s = {};
    if (test.handheldAt != ~0u) s.nodeBitmask = (graphicsFrames >= test.handheldAt ? 2 : 0) | (test.handhelds > 1 && graphicsFrames >= test.handheldAt + 900 ? 4 : 0);
    else {
        doing = "asking who is there";
        const bool got = good(uds::GetConnectionStatus(&s));
        doing = "between";
        if (!got) return;
    }
    for (int i = 0; i < HANDHELDS; i++) {
        Handheld &h = handhelds[i];
        const bool there = s.nodeBitmask >> (i + 1) & 1;
        if (there == h.there) continue;
        note("3DS %d %s", i + 1, there ? "joined" : "left");
        h.keys = 0;
        h.hears = there && test.handheldAt != ~0u;
        h.watches = h.wantsMusic = false;
        h.sound.forget();
        h.shows = -1;
        h.heardAt = microseconds();
        h.silence = 0;
        h.was = true;
        if (there) handheldStats.joined++;
        h.there = there;
    }
}

// --- What's sent and received ---

static struct Pretend { // Plays a 3DS that loses every ninth packet, for tests. With two, the second comes later and is away for a moment
    ScreenReceiver screen;
    uint16_t shown[TILES][DOTS];
    uint32_t packets, tvAt;
    bool news;
    TvReceiver tv;
    PictureReader reader;
    int quality;
    uint16_t picture[320 * 240]; // Its rows go upwards from the lower left
    // When it draws itself. It doesn't really, but saves it
    Drawn::Reader drawing;
    uint32_t drawings, draws, corners;
    std::vector<Drawn::Corner> room;
    void texture(int, const uint8_t *, uint32_t) {}
    void mesh(int, const uint8_t *, uint32_t) {}
    void drop(bool, int) {}
    void bend(const Drawn::Ground &) {}
    void begin(int, int, int, int) { drawings++; }
    void state(int, const Drawn::State &) {}
    Drawn::Corner *room_(int n) { return room.resize(n), corners += n, room.data(); }
    void draw(const Drawn::Draw &) { draws++; }
} pretends[2];

static bool pretendToDraw(Pretend &pretend) {
    int size;
    const uint8_t *data = pretend.tv.whole(size);
    if (data) {
        const uint32_t before = pretend.drawings;
        pretend.drawing.read(data, size, pretend);
        static bool begun = false;
        if (FILE *f = &pretend != pretends ? nullptr : fopen(APP_FOLDER "handheld-drawn.bin", begun ? "ab" : "wb")) {
            for (int i = 0; i < PIECES; i++) {
                const uint16_t n = std::min(MOST_IN_PIECE, std::max(0, size - i * MOST_IN_PIECE)), low = n << 8 | n >> 8; // As a 3DS has its numbers
                fwrite(&low, 2, 1, f);
            }
            fwrite(data, 1, size, f);
            fclose(f);
            begun = true;
        }
        pretend.tv.allDone();
        if (pretend.drawings != before && pretend.drawings % 100 == 1)
            note("3DS %d test: %u drawings, %u draws, %u corners, %u lacked something, %u broken; %s", int(&pretend - pretends) + 1, (unsigned)pretend.drawings, (unsigned)pretend.draws, (unsigned)pretend.corners,
                (unsigned)pretend.drawing.missing, (unsigned)pretend.drawing.broken, drawnTroubles());
    }
    return pretend.tv.quality >= DRAWS_FROM;
}

static void pretendToShow(Pretend &pretend) {
    // It unpacks everything that's there at once, and saves some of the pictures to look at
    const bool begins = pretend.tv.begin();
    if (pretendToDraw(pretend)) {
        uint32_t some;
        pretend.tv.finished(some);
        return;
    }
    if (begins && pretend.tv.quality != pretend.quality) {
        static PicturePacker packer;
        packer.begin(pretend.quality = pretend.tv.quality);
        pretend.reader.begin(packer.head, packer.head + packer.headSize);
    }
    for (int i; (i = pretend.tv.take()) >= 0; pretend.tv.done(i)) {
        int size;
        const uint8_t *data = pretend.tv.data(i, size);
        pretend.reader.piece(data, data + size, i / 2, i % 2 * PIECE_WIDTH, (i % 2 + 1) * PIECE_WIDTH, pretend.picture);
    }
    uint32_t pieces;
    static int menus = 0; // With the menu every change
    if (!pretend.tv.finished(pieces)) return;
    const bool menu = menuOpen() && menus < 60;
    if ((!menu && pretend.tv.shown % 150) || &pretend != pretends) return;
    char path[120];
    if (menu) snprintf(path, sizeof(path), APP_FOLDER "handheld-menu%d.ppm", ++menus);
    else snprintf(path, sizeof(path), APP_FOLDER "handheld%u.ppm", (unsigned)pretend.tv.shown / 150);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6 320 240 255\n");
    static uint8_t dots[320 * 240 * 3];
    for (int i = 0; i < 320 * 240; i++) {
        const uint16_t c = pretend.picture[i % 320 * 240 + 239 - i / 320];
        dots[i * 3] = c >> 11 << 3, dots[i * 3 + 1] = (c >> 5 & 63) << 2, dots[i * 3 + 2] = (c & 31) << 3;
    }
    fwrite(dots, 1, sizeof(dots), f);
    fclose(f);
    note("3DS test: %u of the TV's pictures shown, %u pieces late", (unsigned)pretend.tv.shown, (unsigned)pretend.tv.late);
}

#ifndef SHARE_FROM
#define SHARE_FROM 2 // make SHARE_FROM=1 shares it even with only one 3DS, to see how well that goes
#endif
static const int EVERYONE = -1;
static Sharing sharing;
static void send(const void *data, int size, int number) { // Or to all of them
    handheldStats.packets++;
    handheldStats.bytes += size;
    if (test.handheldAt != ~0u) {
        const uint8_t kind = *(const uint8_t *)data;
        if (kind == TV) sharing.sent(number == EVERYONE, 1400);
        for (Pretend &pretend : pretends) {
            if (number != EVERYONE && &pretend != pretends + number) continue;
            if ((kind != SCREEN && kind != TV && kind != TV_MEND) || ++pretend.packets % 9 == 0) continue;
            if (kind != SCREEN) {
                if (handhelds[&pretend - pretends].there) pretend.tv.read((const uint8_t *)data, size);
                continue;
            }
            pretend.screen.read((const uint8_t *)data, size, [&](int t, const uint16_t *dots) { memcpy(pretend.shown[t], dots, DOTS * 2); });
            pretend.news = true;
        }
        return;
    }
    // Without waiting (that's what 1 probably means): on 2026-12-26 one send to a busy 3DS never came back.
    // Everything goes out again soon, so what there's no room for is just left out
    const uint32_t from = microseconds();
    handheldStats.sendingSince = from | 1;
    doing = "sending";
    if (!good(uds::SendTo(out, data, size, number == EVERYONE ? UDS_BROADCAST_NODE_ID : number + 2, CHANNEL, 1))) handheldStats.refused++;
    doing = "between";
    handheldStats.sendingSince = 0;
    const uint32_t took = microseconds() - from;
    handheldStats.longestSend = std::max(handheldStats.longestSend, took);
    if (*(const uint8_t *)data == TV || *(const uint8_t *)data == TV_MEND) sharing.sent(number == EVERYONE, took);
}

// If all 3DS systems that show the TV's picture can draw it themselves, they do, where all of it can be drawn there. All get the same. First it gets what the drawing needs,
// between pictures. A menu, a scene with something it can't do, or too much new at once brings the pictures back
static struct DrawnTv {
    bool on = false, thingsLast = false;
    const Packed *next = nullptr;
    int good = 0, bad = 0, need = SOON, needThen = LONGER;
    uint32_t since = 0;
    // So many pictures in a row have to be possible first. Only a few after a new room, but more if it can't draw something, and even more if that was soon again
    static const int SOON = 3, LONGER = 15, LATER = 240;
    void forget() { leave(), next = nullptr, good = 0, forgetDrawings(); }
    void leave(bool cant = false) {
        if (on) {
            forgetPicture(), drawnStats.ended++;
            if (cant) needThen = microseconds() - since < 5000000 ? std::min(needThen * 2, LATER) : LONGER;
            need = cant ? needThen : SOON;
        }
        on = false, good = bad = 0;
        next = nullptr, dropDrawings();
    }
    void look(bool can) {
        const Packed *p;
        const Drawn3ds made = packedDrawing(p);
        if (!can) return leave();
        if (made == Drawn3ds::NOTHING) return;
        if (p) next = p;
        if (made == Drawn3ds::CANT) good = 0;
        if (on) {
            bad = made == Drawn3ds::DRAWING ? 0 : bad + 1;
            // In a new room it waits a moment for the first things, up to 0.3 s. That's quicker than going back to pictures
            if (bad >= (made == Drawn3ds::CANT ? 3 : 18)) leave(made == Drawn3ds::CANT);
        }
        else if (made == Drawn3ds::CANT) bad++;
        else if (made == Drawn3ds::READY && ++good >= need) on = true, bad = 0, since = microseconds(), drawnStats.begun++;
        else bad = 0;
    }
    void ask(const TvSender::AllFates &fates, bool fast) {
        packDrawing(fates, !on, on ? fast ? 1 : 2 : bad > 20 ? 10 : good && need == SOON ? 1 : 2); // Once all is there it's nearly done
    }
} drawn;

static void read(const uint8_t *data, uint32_t size, int number) {
    if (number < 0 || number >= HANDHELDS) return;
    Handheld &h = handhelds[number];
    const uint32_t heard = microseconds();
    h.silence = std::max<uint32_t>(h.silence, heard - h.heardAt);
    h.heardAt = heard;
    handheldStats.heard++;
    if (data[0] == STATE && size >= OLD_STATE) {
        // The first ten buttons are in the same order as the GBA's, and the Circle Pad's directions are the highest four
        const uint32_t buttons = ((const State *)data)->buttons;
        h.hears = buttons & HEARS;
        if ((buttons & WATCHES) && !h.watches) h.tv.restart(), drawn.forget();
        if ((buttons & DRAWS) && !h.draws) drawn.forget(); // It may have none of it any more
        h.draws = buttons & DRAWS;
        h.bends = buttons & BENDS;
        h.watches = buttons & WATCHES;
        h.fast = buttons & FAST;
        h.wantsMusic = buttons & MUSIC;
        h.mends = buttons & MENDS;
        h.packs = buttons & PACKS;
        if (h.watches) handheldStats.tvShown = ((const State *)data)->shown, handheldStats.tvTook = ((const State *)data)->about;
        h.shown = ((const State *)data)->shown, h.about = ((const State *)data)->about;
        h.tells = size >= STATE_WITH_SOUND;
        h.drawing = size >= sizeof(State) ? ((const State *)data)->drawing : 0;
        if (h.tells) h.begun = ((const State *)data)->begun, h.holes = ((const State *)data)->holes, h.errors = ((const State *)data)->errors;
        const uint8_t why = ((const State *)data)->why;
        if (h.watches && why != h.why) note("3DS %d lost the last network: state %d, why %d", number + 1, why >> 4, why & 15), h.why = why;
        // The New 3DS's C-Stick: right, left, up and down from bit 24
        const uint32_t stick = buttons >> 24 & 15;
        h.keys = (buttons & 0x3FF) | (buttons >> 28 & 15) << 4 |
            (stick == 1 ? FORMATION_RIGHT : stick == 2 ? FORMATION_LEFT : stick == 4 ? FORMATION_UP : stick == 8 ? FORMATION_DOWN : 0);
    }
    else if (data[0] == ARRIVED && size >= sizeof(Arrived)) {
        std::lock_guard<std::mutex> guard(h.lock);
        h.screen.arrived(*(const Arrived *)data, microseconds());
    }
    else if (data[0] == TV_GOT && size >= OLD_GOT) {
        TvGot g = {};
        memcpy(&g, data, std::min<uint32_t>(size, sizeof(g)));
        h.tv.arrived(g, microseconds());
    }
}
static void receive() {
    alignas(64) static uint8_t data[1536];
    if (test.handheldAt != ~0u) {
        alignas(64) const State s = { STATE, 0, 0, HEARS | WATCHES | MUSIC | MENDS | BENDS | (test.handheldDraws ? DRAWS : 0), 0, 0 };
        for (int i = 0; i < test.handhelds; i++) {
            Pretend &pretend = pretends[i];
            if (!handhelds[i].there || (i && graphicsFrames - test.handheldAt - 1500 < 120)) continue;
            if (pretend.news) {
                const Arrived a = pretend.screen.tell();
                pretend.news = false;
                read((const uint8_t *)&a, sizeof(a), i);
            }
            read((const uint8_t *)&s, sizeof(s), i);
            TvGot g;
            if (pretend.tv.tell(g)) read((const uint8_t *)&g, sizeof(g), i);
            pretendToShow(pretend);
        }
        return;
    }
    for (int i = 0; i < 32; i++) {
        uint32_t size = 0;
        uint16_t node = 0;
        doing = "receiving";
        const bool got = good(uds::ReceiveFrom(in, data, &size, &node, sizeof(data), uds::UDS_RECEIVE_NONBLOCK));
        doing = "between";
        if (!got || !size) return;
        read(data, size, node - 2);
    }
}

static bool busyNow(const Handheld &h) {
    // It tells its buttons 60 times a second. If it doesn't, it has too much to do, and more would only make that worse
    return microseconds() - h.heardAt > 60000;
}
static bool asleep(const Handheld &h) { return microseconds() - h.heardAt > 500000; }
static int screenPackets = 0; // In this turn

static void sendTo(int number, bool tellPlayer, int after) { // After: how many others come after it in this turn
    alignas(64) static uint8_t packets[8][1536];
    Handheld &h = handhelds[number];
    const int player = h.player;
    const uint32_t now = microseconds();
    if (now - h.heardAt > 1000000) h.keys = 0; // Its buttons aren't held for good if it's gone
    if (h.shows != player) {
        std::lock_guard<std::mutex> guard(h.lock);
        h.screen.restart();
        h.hasPicture = false;
        h.shows = player;
        tellPlayer = true;
    }
    if (tellPlayer) {
        alignas(64) const Seat seat = { SEAT, uint8_t(player + 1), VERSION, 0 };
        send(&seat, sizeof(seat), number);
    }
    if (busyNow(h)) return;
    h.sound.round([&](const uint8_t *data, int size) {
        handheldStats.sounds++;
        send(data, size, number);
    });
    // Sending may take long, and the GBA would wait for the lock meanwhile. So it's only held while the packets are made
    // More than that has to wait in line anyway. Drawings leave more room than pictures
    // With several, their screens share about what fits in a turn, or the TV's picture would wait for all of them
    const int share = std::max(1, (6 - screenPackets + after) / (after + 1));
    const int most = std::min(share, !h.watches ? 6 : drawn.on ? 5 : 3);
    int sizes[8], count = 0;
    {
        std::lock_guard<std::mutex> guard(h.lock);
        if (player < 0 || !h.hasPicture) return;
        const uint32_t before = h.screen.lost;
        h.screen.packs = h.packs;
        h.screen.atOnce = h.watches && drawn.on ? 20 : 12;
        h.screen.moment();
        h.screen.waitedLong(now, 20000);
        handheldStats.again += h.screen.lost - before;
        const uint32_t made = h.screen.made, bytes = h.screen.bytes, unpacked = h.screen.unpacked, copied = h.screen.copied;
        while (count < most && (sizes[count] = h.screen.fill(packets[count], now))) count++;
        handheldStats.gbaPackets += h.screen.made - made, handheldStats.gbaTwice += h.screen.copied - copied;
        handheldStats.gbaBytes += h.screen.bytes - bytes, handheldStats.gbaLoose += h.screen.unpacked - unpacked;
    }
    screenPackets += count;
    for (int i = 0; i < count; i++) send(packets[i], sizes[i], number);
}

// --- The TV's sound, for those that want it. The same packets go to all of them ---

static MusicSender music;
static std::atomic<bool> musicWanted{ false };
void musicToHandhelds(const int16_t *rightAndLeft, int count) {
    if (musicWanted) music.add(rightAndLeft, count);
}
static void sendMusic() {
    alignas(64) static uint8_t packet[1536];
    bool any = false;
    for (const Handheld &h : handhelds) any |= h.there && h.wantsMusic;
    if (any != musicWanted) music.forget(), musicWanted = any;
    if (!any) return;
    const int size = music.packet(packet);
    if (!size) return;
    for (int i = 0; i < HANDHELDS; i++)
        if (handhelds[i].there && handhelds[i].wantsMusic && !busyNow(handhelds[i])) handheldStats.music++, screenPackets++, send(packet, size, i);
}

// --- The TV's picture. It gets what room the rest leaves ---

static void sendTv() {
    alignas(64) static uint8_t packet[1536];
    int watching = 0;
    bool fast = true, waits = false, sent = true, draws = true;
    static const Packed *next = nullptr; // It's packed while the last one is still on its way
    uint32_t missing = 0;
    int watchers = 0;
    for (const Handheld &h : handhelds) watchers += h.there && h.watches;
    for (Handheld &h : handhelds) {
        // In the HOME menu or asleep it doesn't answer, and the others would wait for it. Once it's back it begins anew
        if (watchers > 1 && h.there && h.watches && asleep(h)) h.watches = false, watchers--;
        if (h.there && h.watches) watching++, draws &= h.draws, fast &= h.fast, missing |= h.tv.missing(microseconds()), waits |= h.tv.waits(microseconds(), drawn.on), sent &= h.tv.almostSent();
    }
    drawn.look(watching && draws && !menuIsShown());
    static uint32_t before = 0;
    const uint32_t now = microseconds();
    if (watching && draws && !drawn.on) handheldStats.notDrawn += now - before;
    before = now;
    smallEvery = !watching ? 0 : drawn.on ? -1 : fast && watching == 1 ? 1 : 2;
    if (!next) next = packedPicture();
    if (!watching) return next = nullptr, forgetPicture();
    if (drawn.on) next = nullptr, newestSmall(); // An old one mustn't come later
    // While it isn't drawing yet, pictures and the things for that take turns
    const bool things = drawn.next && (drawn.on || !next || !drawn.thingsLast);
    const Packed *const p = waits ? nullptr : things ? drawn.next : next;
    if (p) (things ? drawn.next : next) = nullptr, drawn.thingsLast = things;
    static uint32_t unfinished[HANDHELDS], needless[HANDHELDS];
    for (int i = 0; i < HANDHELDS; i++) {
        handheldStats.tvNeedless += handhelds[i].tv.needless - needless[i];
        needless[i] = handhelds[i].tv.needless;
    }
    static uint32_t number = 0; // The same for all of them, so they can share the packets
    if (p) number++;
    bool mending = false, allCan = true;
    for (const Handheld &h : handhelds)
        if (h.there && h.watches) mending |= h.tv.losesMany, allCan &= h.mends;
    for (int i = 0; i < HANDHELDS; i++) {
        Handheld &h = handhelds[i];
        if (!p || !h.there || !h.watches) continue;
        h.tv.show(p, microseconds(), number, (mending || things) && allCan);
        handheldStats.tvUnfinished += h.tv.unfinished - unfinished[i];
        unfinished[i] = h.tv.unfinished;
        if (!things) missing &= ~p->pieces;
    }
    if (p && things) drawingSent(number);
    if (draws && !menuIsShown()) {
        TvSender::AllFates fates;
        bool waves = true;
        for (const Handheld &h : handhelds)
            if (h.there && h.watches) fates.add(h.tv), waves &= h.bends;
        drawingsHaveWaves(waves);
        drawn.ask(fates, fast);
    }
    // All of them share what the wireless can carry, about 1.2 MB a second
    static const int QUALITY[HANDHELDS] = { 100, 65, 45, 35 };
    static TvQuality quality;
    if (!drawn.on) quality.look(microseconds(), handheldStats.tvBytes, handheldStats.tvPackets, handheldStats.tvAgain - handheldStats.tvNeedless, handheldStats.tvShown); // Only what really got lost
    if (p && !things) quality.packed(microseconds(), p->pieces), handheldStats.tvBest += p->quality >= 90;
    handheldStats.tvQuality = drawn.on ? Drawn::DRAWN : std::min(quality.most(fast && watching == 1), QUALITY[watching - 1]);
    if (!drawn.on && !next && (sent || !waits) && !p) packPicture(missing, handheldStats.tvQuality);
    int room = std::max(1, 4 - screenPackets);
    const auto sendPart = [&](const uint8_t *data, int size, int to) {
        handheldStats.tvPackets++;
        handheldStats.tvBytes += size;
        send(data, size, to);
    };
    const auto countAgain = [] {
        static uint32_t before[HANDHELDS];
        for (int i = 0; i < HANDHELDS; i++) handheldStats.tvAgain += handhelds[i].tv.again - before[i], before[i] = handhelds[i].tv.again;
    };
    // Which of them get it now, from another one each time
    static int first = 0;
    first++;
    TvSender *all[HANDHELDS];
    int who[HANDHELDS], count = 0, there = 0;
    for (int k = 0; k < HANDHELDS; k++) {
        const int i = (first + k) % HANDHELDS;
        Handheld &h = handhelds[i];
        there += h.there && !asleep(h);
        if (h.there && h.watches && !busyNow(h)) who[count] = i, all[count++] = &h.tv;
    }
    if (sharing.look(microseconds(), handheldStats.tvAgain - handheldStats.tvNeedless, count))
        note("3DS: one picture for all of them went badly (%d%% lost, each took %d%% as long), so each gets its own for a minute", sharing.lost, sharing.slower);
    if (!count) return countAgain(); // All of them are busy. Without this Cemu 2.6 sometimes went through the loop below anyway, and crashed
    // Those that don't watch would have to read it too, so then it isn't shared
    if (count >= SHARE_FROM && count == there && sharing.on(microseconds()))
        sendShared(all, count, microseconds(), room, packet, [&](const uint8_t *data, int size, int k) { sendPart(data, size, k < 0 ? EVERYONE : who[k]); });
    else
        for (int k = 0; k < count && room > 0; k++)
            all[k]->round(microseconds(), room, packet, [&](const uint8_t *data, int size) { room--, sendPart(data, size, who[k]); });
    countAgain();
}

static int talk(int, void *) {
    // Four times in each frame
    static const int PART = 4171;
    bool failed = false;
    uint32_t next = microseconds();
    for (uint32_t turn = 0; !stopping; turn++) {
        const int32_t left = next - microseconds();
        doing = "sleeping";
        if (left > 0) OSSleepTicks(OSMicrosecondsToTicks(left));
        doing = "between";
        if (left < -50000) next = microseconds();
        next += PART;
        if (away) {
            // The system hung once while it took the screens from us with the network open
            doing = "closing";
            if (ready) closeNetwork();
            failed = false;
            closed = true;
            continue;
        }
        if (!choices.handhelds) {
            if (ready) closeNetwork();
            smallEvery = 0;
            failed = false;
            OSSleepTicks(OSMillisecondsToTicks(100)); // Until it's chosen
            continue;
        }
        if (!open) {
            // If it can't be used, choosing it again in the options tries again
            doing = "opening";
            if (!failed && !openNetwork()) closeNetwork(), failed = true;
            continue;
        }
        const uint32_t from = microseconds();
        if (turn % 60 == 0) lookWhoIsThere();
        bool any = false;
        for (Handheld &h : handhelds) any |= h.there;
        if (any) receive();
        int others = 0;
        for (const Handheld &h : handhelds) others += h.there;
        for (int k = 0; k < HANDHELDS; k++) { // Another one first each time
            const int i = (turn + k) % HANDHELDS;
            if (handhelds[i].there) sendTo(i, turn % 120 == 0, --others);
        }
        doing = "the TV's picture";
        sendMusic();
        sendTv();
        screenPackets = 0;
        handheldStats.microseconds += microseconds() - from;
    }
    closeNetwork();
    return 0;
}

// --- For the others ---

uint32_t handheldKeys(int number, bool &connected) {
    connected = handhelds[number].there;
    return handhelds[number].keys;
}
bool handheldHears(int number) { return handhelds[number].there && handhelds[number].hears; }
bool handheldNotes(int number, HandheldNotes &n) {
    Handheld &h = handhelds[number];
    n = { h.shown, h.about, uint32_t(h.tv.took8), h.tv.longest, h.silence.exchange(0), h.tv.again, h.begun, h.holes, h.errors, h.there, h.watches, h.fast,
        h.wantsMusic, h.tells, uint32_t(h.tv.loss), h.tv.mended, h.tv.mends, h.drawing };
    h.tv.longest = 0;
    return h.was;
}
const char *sharingNotes() {
    static char text[160];
    const Sharing &s = sharing;
    snprintf(text, sizeof(text), "%u packets for all at %u us each, %u for one at %u us; last look %d%% lost, %d%% as long; stopped %u times",
        (unsigned)s.packets, unsigned(s.packets ? s.micros / s.packets : 0), (unsigned)s.own, unsigned(s.own ? s.ownMicros / s.own : 0), s.lost, s.slower,
        (unsigned)s.stops);
    return text;
}
void soundToHandheld(int number, int sample) { handhelds[number].sound.add(sample); }
void seatHandheld(int number, int player) { handhelds[number].player = player; }

void showToHandhelds(int port, const uint32_t *picture) {
    for (Handheld &h : handhelds) {
        if (!h.there || h.player != port) continue;
        std::lock_guard<std::mutex> guard(h.lock);
        if (h.shows != port) continue; // It's begun anew first
        // First all of the last one, or the 3DS would show parts of both. But it mustn't wait for long
        if (h.hasPicture && h.screen.halfway() && ++h.passed < 6) {
            handheldStats.gbaLeftOut++;
            continue;
        }
        handheldStats.gbaPictures++;
        h.passed = 0;
        h.screen.look(picture);
        h.hasPicture = true;
        if (test.handheldAt == ~0u || !h.screen.allThere()) continue;
        // It says that everything arrived, so it has to be the same
        static uint32_t compared = 0, wrong = 0;
        for (int t = 0; t < TILES; t++)
            for (int i = 0; i < DOTS; i++)
                if ((picture[(t / ACROSS * 8 + i / 8) * 256 + t % ACROSS * 8 + i % 8] & 0x7FFF) != pretends[&h - handhelds].shown[t][i]) wrong++;
        if (++compared % 100 == 0) note("3DS test: %u pictures compared, %u dots WRONG", (unsigned)compared, (unsigned)wrong);
    }
}

static const int PRIORITY = 15; // Before the GBAs, as it has little to do, but after the sound
static const uint32_t CORES = OS_THREAD_ATTRIB_AFFINITY_CPU0 | OS_THREAD_ATTRIB_AFFINITY_CPU2;
static void hurry(bool on) {
    // When the HOME menu opens it comes before everything else of ours, on any core
    if (!thread) return;
    OSSetThreadAffinity(thread, on ? uint32_t(OS_THREAD_ATTRIB_AFFINITY_ANY) : CORES);
    OSSetThreadPriority(thread, on ? 1 : PRIORITY);
}
uint32_t handheldsLeave(void *) {
    away = true;
    hurry(true);
    const OSTime from = OSGetTime();
    while (thread && !closed && OSGetTime() - from < (OSTime)OSSecondsToTicks(6)) {
        OSSleepTicks(OSMillisecondsToTicks(2));
    }
    char step[80];
    snprintf(step, sizeof(step), closed ? "  HOME: 3DS network closed after %d ms" : "  HOME: the 3DS network DIDN'T CLOSE in %d ms, still %s",
        (int)OSTicksToMilliseconds(OSGetTime() - from), (const char *)doing);
    noteStep(step);
    return 0;
}
static uint32_t waitForClosed(void *) {
    away = true;
    const OSTime from = OSGetTime();
    while (thread && !closed && OSGetTime() - from < (OSTime)OSSecondsToTicks(6)) OSSleepTicks(OSMillisecondsToTicks(2));
    return 0;
}
uint32_t handheldsReturn(void *) {
    hurry(false);
    away = closed = false;
    return 0;
}
void startHandhelds() {
    // While one core does what these callbacks do, the system keeps the other two busy with waiting for it. On 2026-12-26 our thread was on one
    // of those, and got no time for 6 seconds, until the system had the screens. Then closing the network came too late, and the console hung.
    // So all three wait for it here, asleep, which leaves them to our thread
    ProcUIRegisterCallback(PROCUI_CALLBACK_RELEASE, handheldsLeave, nullptr, 46);
    for (int core : { 0, 2 }) ProcUIRegisterCallbackCore(PROCUI_CALLBACK_RELEASE, waitForClosed, nullptr, 46, core);
    ProcUIRegisterCallback(PROCUI_CALLBACK_ACQUIRE, handheldsReturn, nullptr, 206);
    static const int STACK = 0x10000;
    thread = (OSThread *)memalign(16, sizeof(OSThread));
    memset(thread, 0, sizeof(OSThread));
    OSCreateThread(thread, talk, 0, nullptr, (uint8_t *)memalign(16, STACK) + STACK, STACK, PRIORITY, CORES);
    OSResumeThread(thread);
}
void stopHandhelds() {
    stopping = true;
    waitForEnd(thread, "the 3DS network", 6);
    thread = nullptr;
    stopTvPacker();
    stopDrawnPacker();
}
