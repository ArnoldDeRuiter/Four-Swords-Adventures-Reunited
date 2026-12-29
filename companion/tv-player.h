// Gets the TV's picture and sound from the console and has them ready for the app
#pragma once
#include <memory>
#include <mutex>
#include <vector>
#include "lan.h"
#include "../handheld/packer.h"
#include "../handheld/picture.h"

class TvOnDevice {
public:
    static const int WIDTH = PicturePacker::WIDTH * 2, HEIGHT = PicturePacker::HEIGHT * 2, SOUND_RATE = MUSIC_RATE;

    // For the app
    uint32_t picture(uint32_t *to, int row, uint32_t seen, int &width) { // As CompanionPlayer::picture. It may only fill the first `width` by 3/4 of that
        std::lock_guard<std::mutex> guard(lock);
        if (pictures == seen) return seen;
        width = PicturePacker::WIDTH * wholeGrid;
        for (int y = 0; y < PicturePacker::HEIGHT * wholeGrid; y++) memcpy(to + y * row, &whole[y * WIDTH], width * 4);
        return pictures;
    }
    void hear(int16_t *leftAndRight, int count) {
        std::lock_guard<std::mutex> guard(soundLock);
        if (music.over(played)) music.quiet();
        for (int i = 0; i < count; i++, played++)
            for (int side = 0; side < 2; side++) leftAndRight[i * 2 + side] = music.rings[side][played % MusicReceiver::RING];
    }
    uint32_t shown() const { return pictures - 1; }

    // For the network's thread
    TvOnDevice() {
        for (int side = 0; side < 2; side++) music.rings[side] = rings[side];
        reader.turned = true;
        restart();
    }
    void restart() {
        for (int s = 0; s < STREAMS; s++) streams[s].restart();
        grid = 0;
        behindSince = 0;
        std::lock_guard<std::mutex> guard(soundLock);
        music.restart();
    }
    void read(const uint8_t *data, int size) {
        lan::TvPart part;
        if (size <= int(sizeof(part))) return;
        memcpy(&part, data, sizeof(part));
        if (part.grid < 1 || part.grid > 2 || part.stream >= part.grid * part.grid) return;
        if (part.grid != grid) {
            for (int s = 0; s < STREAMS; s++) streams[s].restart();
            grid = part.grid;
        }
        streams[part.stream].read(data + sizeof(part), size - sizeof(part));
    }
    void readSound(const uint8_t *data, int size) {
        std::lock_guard<std::mutex> guard(soundLock);
        music.read(data, size, played);
    }
    template <typename Send> void draw(Send send) { // What came, and answers
        bool news = false;
        for (int s = 0; s < grid * grid; s++) {
            TvReceiver &t = streams[s];
            uint32_t pieces;
            do {
                t.begin();
                for (int i; (i = t.take()) >= 0; t.done(i)) unpack(s, i);
            } while (t.finished(pieces) && (news = true));
            uint8_t answer[sizeof(lan::TvPart) + sizeof(TvGot)] = { lan::TV_GOT_OF, uint8_t(s), uint8_t(grid) };
            TvGot got;
            if (!t.tell(got)) continue;
            memcpy(answer + sizeof(lan::TvPart), &got, sizeof(got));
            send(answer, sizeof(answer));
        }
        const uint32_t now = lan::microseconds() | 1;
        if (news && !behindSince) behindSince = now;
        if (!behindSince) return;
        // The parts of one picture are shown together, unless one of them takes too long
        bool together = true;
        for (int s = 1; s < grid * grid; s++) together &= streams[s].lastDone() == streams[0].lastDone();
        if (!together && now - behindSince < 60000) return;
        behindSince = 0;
        std::lock_guard<std::mutex> guard(lock);
        whole = dots;
        wholeGrid = grid;
        if (!++pictures) pictures = 1;
    }

private:
    static const int STREAMS = 4;
    std::unique_ptr<TvReceiver[]> streams{ new TvReceiver[STREAMS] };
    int grid = 0, wholeGrid = 1, quality = 0;
    uint32_t behindSince = 0;
    std::atomic<uint32_t> pictures{ 1 };
    std::vector<uint32_t> dots = std::vector<uint32_t>(WIDTH * HEIGHT, 0xFF000000), whole = dots;
    std::mutex lock, soundLock;
    MusicReceiver music;
    int16_t rings[2][MusicReceiver::RING] = {};
    uint32_t played = 0;

    PicturePacker heads; // What comes before a picture of some quality isn't sent
    PictureReader reader;
    std::vector<uint8_t> light = std::vector<uint8_t>(PictureReader::LIGHTS), blue = std::vector<uint8_t>(PictureReader::COLORS), red = blue;

    void unpack(int s, int piece) {
        const int from = piece % 2 * PIECE_WIDTH, top = piece / 2 * 16, H = PictureReader::HEIGHT, wanted = streams[s].quality;
        if (wanted < 1 || wanted > 100) return;
        if (wanted != quality) {
            heads.begin(quality = wanted);
            reader.begin(heads.head, heads.head + heads.headSize);
        }
        int size = 0;
        const uint8_t *const data = streams[s].data(piece, size);
        reader.planes(data, data + size, piece / 2, from, from + PIECE_WIDTH, light.data(), blue.data(), red.data());
        uint32_t *const to = &dots[(s / grid * H + top) * WIDTH + s % grid * PicturePacker::WIDTH];
        for (int x = from; x < from + PIECE_WIDTH; x++)
            for (int y = 0; y < 16; y++) { // The planes' lines are the picture's columns, upwards
                const int c = x / 2 * (H / 2) + H / 2 - 1 - (top + y) / 2, u = blue[c] - 128, v = red[c] - 128;
                const int l = light[x * H + H - 1 - top - y] - 1; // It was made brighter by 1.5 on average, for a screen with fewer colors
                const auto limited = [](int n) { return uint32_t(std::clamp(n, 0, 255)); };
                to[y * WIDTH + x] = 0xFF000000 | limited(l + ((u * 454) >> 8)) << 16 | limited(l - ((u * 88 + v * 183) >> 8)) << 8 | limited(l + ((v * 359) >> 8));
            }
    }
};
