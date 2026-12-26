// The GameCube sound chip's program that this game uses ("Zelda" type, 2FCDF1EC): mixes 64 voices, 80 samples at a time.
// How it works comes from Dolphin's Zelda.cpp (Copyright 2008 Dolphin Emulator Project, GPL-2.0-or-later), rewritten to
// work directly on the game's memory. Needs a big-endian machine, or memory already swapped by 16-bit words
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>

struct Mixer {
    static const int PART = 80;
    typedef int32_t Buffer[PART]; // Wider than the chip's, so that loud moments don't wrap around
    typedef uint16_t u16;
    typedef int16_t s16;
    typedef uint32_t u32;
    typedef int32_t s32;
    typedef int64_t s64;

    struct Long {
        u16 h, l;
        operator u32() const { return u32(h) << 16 | l; }
        void operator=(u32 v) {
            h = v >> 16;
            l = v;
        }
    };
    struct Voice {
        u16 enabled, done, ratio, unknown3, reset, ended, constant, kept; // Ratio: 0x1000 plays a sample for each one mixed
        struct {
            u16 buffer;
            s16 target, current;
            u16 unknown;
        } sends[6];
        u16 unknown20[8], position;
        s16 reverb, volume, volumeTarget;
        u16 placed, unknown2D[3]; // `placed` voices use the last four
        u16 fraction, unknown31, decodedLeft;
        s16 last;
        Long at;
        u16 beforeLoop, unknown37;
        Long address, remaining;
        s16 history[4], firHistory[20], filterX1, filterX2, filterY1, filterY2, decoded[16], lowY, lowX;
        u16 unknown6A[22];
        // The game writes these, and the chip only reads them
        u16 source, loops;
        s16 loopY1, loopY2;
        u16 filters, stopping, unknown86[2];
        Long loopAddress, loopStart, base;
        u16 unknown8E[2];
        s16 fir[20], filterB1, filterB2, filterA1, filterA2, low;
        u16 rest[23];
    };
    static_assert(sizeof(Voice) == 0x180, "voices are 384 bytes");
    struct Reverb {
        u16 enabled, parts;
        Long buffer;
        struct {
            u16 buffer, volume;
        } to[2];
        s16 filter[8];
    };

    uint8_t *aram = nullptr;
    Voice *voices = nullptr;
    Reverb *reverbs = nullptr;
    s16 resampling[256], patterns[4][64], sine[128], afc[16][2];
    enum {
        FRONT_L,
        FRONT_R,
        BACK_L,
        BACK_R,
        FRONT_L_REVERB,
        FRONT_R_REVERB,
        BACK_L_REVERB,
        BACK_R_REVERB,
        FX0,
        FX1,
        SPARE0,
        SPARE1,
        SPARE2,
        BUFFERS
    };
    Buffer mix[BUFFERS] = {};
    s16 reverbTail[4][8] = {};
    u16 reverbAt[4] = {};
    int volume = 0x1000;
    u32 unknownSources = 0, unknownBuffers = 0; // For the log: bits of what isn't known

    void setUp(Voice *v, const s16 *tables, const s16 *coefficients, Reverb *r) {
        voices = v;
        reverbs = r;
        memcpy(resampling, tables, sizeof(resampling));
        memcpy(patterns, tables + 256, sizeof(patterns));
        memcpy(sine, tables + 512, sizeof(sine));
        memcpy(afc, coefficients, sizeof(afc));
    }

    void start() {
        // Before a part's voices
        clear(FRONT_L);
        clear(FRONT_R);
        scale(mix[BACK_L], 0x6784);
        scale(mix[BACK_R], 0x6784);
        reverbIn();
        add(mix[FRONT_L_REVERB], mix[BACK_L_REVERB], PART, 0x7FFF);
        add(mix[FRONT_R_REVERB], mix[BACK_L_REVERB], PART, 0xB820);
        add(mix[FRONT_L_REVERB], mix[BACK_R_REVERB] + 40, 40, 0xB820);
        add(mix[FRONT_R_REVERB], mix[BACK_R_REVERB] + 40, 40, 0x7FFF);
        clear(BACK_L_REVERB);
        clear(BACK_R_REVERB);
        // The third and fourth patterns are noise, made anew each time
        s16 *p = patterns[2];
        s32 y2 = p[62], y1 = p[63], v;
        for (int i = 0; i < 64; i += 2) {
            v = y2 * y1 - (p[i] * 65536);
            y2 = y1;
            y1 = p[i];
            p[i] = v >> 16;
            v = s32(2u * (u32(y2 * y1) + (u32(p[i + 1]) << 16)));
            y2 = y1;
            y1 = p[i + 1];
            p[i + 1] = v >> 16;
        }
        p = patterns[3];
        y2 = p[62];
        y1 = p[63];
        s16 step = p[0] + s16((y1 * y2 + (y2 * 65536 + y1)) >> 16);
        step = (step & 0x1FF) | 0x2000;
        for (int i = 0; i < 64; i++) p[i] = y1 + (i + 1) * step;
    }

    void voice(int number) {
        Voice &v = voices[number];
        if (!v.enabled || v.done) return;
        Buffer in;
        if (!load(v, in)) return;
        if (v.low) {
            s32 y = v.reset ? 0 : v.lowY, x = v.reset ? 0 : v.lowX;
            for (s32 &s : in) {
                s32 now = s;
                s = y = clamp(s32((s64(now - x) * u16(v.low)) >> 7) + y);
                x = now;
            }
            v.lowY = y;
            v.lowX = x;
        }
        if ((v.filters & 0x20) && (v.filterA2 || v.filterA1 || v.filterB2 || v.filterB1 != 0x7FFF)) {
            s32 x1 = v.filterX1, x2 = v.filterX2, y1 = v.filterY1, y2 = v.filterY2;
            for (s32 &s : in) {
                s32 now = s;
                s = clamp(s32((s64(v.filterB1 * x1) + v.filterB2 * x2 + v.filterA1 * y1 + v.filterA2 * y2) >> 15));
                x2 = x1;
                x1 = now;
                y2 = y1;
                y1 = s;
            }
            v.filterX1 = x1;
            v.filterX2 = x2;
            v.filterY1 = y1;
            v.filterY2 = y2;
        }
        if (v.placed) place(v, in);
        else sendTo(v, in);
        if (!v.constant) v.reset = 0;
    }

    void finish(s16 *left, s16 *right) {
        // After a part's voices: 80 samples for each side
        for (int i = 0; i < PART; i++)
            left[i] = clamp((mix[FRONT_L][i] * volume) >> 12), right[i] = clamp((mix[FRONT_R][i] * volume) >> 12);
        static const int from[4] = { FX0, FX1, FRONT_L_REVERB, FRONT_R_REVERB };
        for (int i = 0; reverbs && i < 4; i++) {
            Reverb &r = reverbs[i];
            if (!r.enabled || !r.parts) continue;
            s16 *to = ringOf(r) + reverbAt[i] * PART;
            for (int k = 0; k < PART; k++) to[k] = clamp(mix[from[i]][k]);
            reverbAt[i] = (reverbAt[i] + 1) % r.parts;
        }
    }

private:
    static s32 clamp(s32 v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }
    void clear(int b) { memset(mix[b], 0, sizeof(Buffer)); }
    static void scale(s32 *b, u32 by) {
        for (int i = 0; i < PART; i++) b[i] = clamp(s32((s64(b[i]) * by) >> 15));
    }
    static void add(s32 *to, const s32 *from, int n, u16 by) {
        for (int i = 0; i < n; i++) to[i] += clamp(s32((s64(from[i]) * by) >> 15));
    }
    s16 *ringOf(Reverb &r) const { return (s16 *)(uintptr_t)u32(r.buffer); }

    int bufferOf(u16 id) {
        // The game gives addresses in the chip's memory
        switch (id) {
            case 0x0D00: return FRONT_L;
            case 0x0D60: return FRONT_R;
            case 0x0F40: return BACK_L;
            case 0x0CA0: return BACK_R;
            case 0x0E80: return FRONT_L_REVERB;
            case 0x0EE0: return FRONT_R_REVERB;
            case 0x0C00: return BACK_L_REVERB;
            case 0x0C50: return BACK_R_REVERB;
            case 0x0DC0: return FX0;
            case 0x0E20: return FX1;
            case 0x09A0: return SPARE0;
            case 0x0FA0: return SPARE1;
            case 0x0B00: return SPARE2;
        }
        if (id) unknownBuffers = id;
        return -1;
    }

    void reverbIn() {
        // What went into each reverb some time ago comes out, filtered
        static const int into[4] = { FX0, FX1, FRONT_L_REVERB, FRONT_R_REVERB };
        for (int i = 0; reverbs && i < 4; i++) {
            Reverb &r = reverbs[i];
            if (!r.enabled || !r.parts) continue;
            if (reverbAt[i] >= r.parts) reverbAt[i] = 0;
            s32 s[8 + PART];
            const s16 *from = ringOf(r) + reverbAt[i] * PART;
            for (int k = 0; k < 8; k++) s[k] = reverbTail[i][k];
            for (int k = 0; k < PART; k++) s[8 + k] = from[k];
            for (int k = 0; k < 8; k++) reverbTail[i][k] = s[PART + k];
            auto filter = [&] {
                for (int k = 0; k < PART; k++) {
                    s64 sum = 0;
                    for (int j = 0; j < 8; j++) sum += s[k + j] * r.filter[j];
                    s[k] = clamp(s32(sum >> 15));
                }
            };
            if (r.enabled & 1) filter();
            for (auto &to : r.to) {
                int b = bufferOf(to.buffer);
                if (b >= 0) add(mix[b], s, PART, to.volume);
            }
            if (r.enabled & 2) filter();
            memcpy(mix[into[i]], s, sizeof(Buffer));
        }
    }

    s32 ramp(s32 *to, const s32 *from, s32 volume, s32 step) {
        // Volume and step have 16 more bits than the game's
        if (!volume && !step) return volume;
        if (!step) {
            s32 by = volume >> 16;
            for (int i = 0; i < PART; i++) to[i] += (by * from[i]) >> 16;
            return volume;
        }
        for (int i = 0; i < PART; i++) to[i] += ((volume >> 16) * from[i]) >> 16, volume += step;
        return volume;
    }
    void sendTo(Voice &v, const s32 *in) {
        if (v.stopping) {
            bool quiet = true;
            for (auto &s : v.sends) s.target = s.current / 2, quiet = quiet && !s.target;
            if (quiet) v.done = 1;
        }
        for (auto &s : v.sends) {
            if (!s.buffer) continue;
            s32 step = s16(s.target - s.current) * 65536 / PART;
            if (!s.current && !step) continue;
            int b = bufferOf(s.buffer);
            if (b >= 0) s.current = ramp(mix[b], in, s.current * 65536, step) >> 16;
        }
    }
    void place(Voice &v, const s32 *in) {
        // By its place between left and right, and front and back
        if (v.stopping) {
            v.volumeTarget = v.volume / 2;
            if (!v.volumeTarget) v.done = 1;
        }
        int x = v.position >> 8 & 127, y = v.position & 127;
        s32 left = sine[x ^ 127], right = sine[x], front = sine[y ^ 127], back = sine[y];
        const s32 parts[4] = { s16((left * front) >> 15), s16((left * back) >> 15), s16((right * front) >> 15), s16((right * back) >> 15) };
        static const int dry[4] = { FRONT_L, BACK_L, FRONT_R, BACK_R },
                         wet[4] = { FRONT_L_REVERB, BACK_L_REVERB, FRONT_R_REVERB, BACK_R_REVERB };
        s16 change = v.volumeTarget - v.volume;
        for (int i = 0; i < 4; i++) {
            s16 delta = (parts[i] * change) >> 15, now = (parts[i] * v.volume) >> 15;
            s16 wetNow = (now * v.reverb) >> 15, wetDelta = (delta * v.reverb) >> 15;
            ramp(mix[dry[i]], in, now * 65536, delta * 65536 / PART);
            ramp(mix[wet[i]], in, wetNow * 65536, wetDelta * 65536 / PART);
        }
        v.volume = v.volumeTarget;
    }

    bool load(Voice &v, s32 *out) {
        if (v.constant) {
            for (int i = 0; i < PART; i++) out[i] = v.last;
            return true;
        }
        switch (v.source) {
            case 0:
            case 3: {
                // Square waves, high for a half or a quarter of the time
                int shift = v.source ? 2 : 1;
                u32 mask = (1 << shift) - 1, step = u32(v.ratio) << (shift - 1), at = u32(v.fraction) << shift;
                for (int i = 0; i < PART; i++, at += step) out[i] = (at >> 16) & mask ? -0x4000 : 0x4000;
                v.fraction = at >> shift;
                return true;
            }
            case 1: {
                u32 at = v.fraction;
                for (int i = 0; i < PART; i++, at += v.ratio >> 1) out[i] = s16(at);
                v.fraction = at;
                return true;
            }
            case 4:
            case 7:
            case 10:
            case 11:
            case 12: {
                const s16 *p = patterns[v.source == 4 ? 1 : v.source == 11 ? 2 : v.source == 12 ? 3 : 0];
                u32 at = u32(v.fraction) << 6, step = u32(v.ratio) << 5;
                for (int i = 0; i < PART; i++) {
                    out[i] = p[at >> 16 & 63];
                    at = (at + step) & 0x3FFFFF;
                    if (v.source == 10) at = (((at << 10) + u32(clamp(mix[BACK_R][i]) * v.ratio)) >> 10) & 0x3FFFFF;
                }
                v.fraction = at >> 6;
                return true;
            }
        }
        static s16 raw[4 + 0x500 + 0x20];
        memcpy(raw, v.history, 8);
        v.fraction &= 0xFFF;
        int count = (v.fraction + PART * v.ratio) >> 12;
        switch (v.source) {
            case 5:
            case 9: packed(v, raw + 4, count); break;
            case 8: plain<int8_t>(v, raw + 4, count); break;
            case 16: plain<s16>(v, raw + 4, count); break;
            case 33: fromMemory(v, raw + 4, count); break;
            default: unknownSources |= 1u << (v.source & 31); return false;
        }
        u32 at = v.fraction, ratio = v.ratio;
        if (ratio >> 12 >= 4)
            for (int i = 0; i < PART; i++) at += ratio, out[i] = raw[at >> 12];
        else
            for (int i = 0; i < PART; i++, at += ratio) {
                const s16 *c = resampling + (at >> 6 & 63) * 4, *s = raw + (at >> 12);
                out[i] = clamp((c[0] * s[0] + c[1] * s[1] + c[2] * s[2] + c[3] * s[3]) >> 15);
            }
        memcpy(v.history, raw + (at >> 12), 8);
        v.last = out[PART - 1];
        v.fraction = at & 0xFFF;
        return true;
    }

    const uint8_t *soundMemory(u32 at, u32 size) {
        static const uint8_t silence[0x1000] = {};
        return at < 0x1000000 && size <= 0x1000000 - at ? aram + at : silence;
    }
    template <typename T> void plain(Voice &v, s16 *to, int n) {
        if (v.reset) v.remaining = v.loopStart - v.at, v.address = v.base + v.at * sizeof(T);
        v.ended = 0;
        for (int turns = 0; n > 0; turns++) {
            if (v.ended) {
                v.ended = 0;
                if (!v.loops || turns > 1000) {
                    memset(to, 0, n * 2);
                    v.done = 1;
                    return;
                }
                v.at = v.loopAddress;
                v.remaining = v.loopStart - v.at;
                v.address = v.base + v.at * sizeof(T);
            }
            int some = std::min<u32>(v.remaining, n);
            const T *from = (const T *)soundMemory(v.address, some * sizeof(T));
            for (int i = 0; i < some; i++) *to++ = sizeof(T) == 1 ? from[i] * 256 : from[i];
            v.remaining = v.remaining - some;
            v.address = v.address + some * sizeof(T);
            n -= some;
            if (!v.remaining) v.ended = 1;
        }
    }
    void unpack(Voice &v, s16 *to, int blocks) {
        // 16 samples in 9 bytes, or in 5
        const bool fine = v.source == 9;
        const uint8_t *from = soundMemory(v.address, blocks * v.source);
        v.address = v.address + blocks * v.source;
        s32 y1 = v.decoded[15], y2 = v.decoded[14];
        for (int b = 0; b < blocks; b++) {
            s32 delta = s16(1 << (*from >> 4)), c1 = afc[*from & 15][0], c2 = afc[*from & 15][1];
            from++;
            for (int i = 0; i < 16; i++) {
                int bits = fine ? s16((i & 1 ? from[i / 2] & 15 : from[i / 2] >> 4) << 12) >> 1
                                : s16((from[i / 4] >> (6 - i % 4 * 2) & 3) << 14) >> 1;
                s32 s = clamp((delta * bits + y1 * c1 + y2 * c2) >> 11);
                *to++ = s;
                y2 = y1;
                y1 = s;
            }
            from += fine ? 8 : 4;
        }
        v.decoded[15] = y1;
        v.decoded[14] = y2;
    }
    void packed(Voice &v, s16 *to, int n) {
        if (v.reset) v.decoded[15] = v.decoded[14] = 0, v.decodedLeft = 0, v.remaining = v.loopStart, v.address = v.base;
        if (v.decodedLeft > 16) v.decodedLeft = 16;
        for (int turns = 0;; turns++) {
            int some = std::min<int>(v.decodedLeft, n);
            memcpy(to, v.decoded + 16 - v.decodedLeft, some * 2);
            to += some;
            v.decodedLeft -= some;
            n -= some;
            if (!n) return;
            u32 left = v.remaining;
            if (u32(n) <= left) {
                int blocks = (n + 15) >> 4, samples = blocks * 16;
                if (u32(samples) < left) v.decodedLeft = samples - n, v.remaining = left - samples;
                else v.decodedLeft = left - n, v.remaining = 0;
                unpack(v, to, blocks);
                if (v.decodedLeft) {
                    memcpy(v.decoded, to + samples - 16, 32);
                    if (!v.remaining && v.loopStart) {
                        // The last block's end isn't part of the sound: move the rest up
                        int end = (v.loopStart + 15) & 15;
                        for (int i = 0; i < v.decodedLeft && end - i >= 0; i++) v.decoded[15 - i] = v.decoded[end - i];
                    }
                }
                return;
            }
            if (left) {
                unpack(v, to, (left + 15) >> 4);
                n -= left;
                to += left;
            }
            if (!v.loops || turns > 1000) {
                v.done = 1;
                memset(to, 0, n * 2);
                return;
            }
            u32 back = v.loopAddress;
            v.address = v.base + (back >> 4) * v.source;
            v.decoded[14] = v.loopY2;
            v.decoded[15] = v.loopY1;
            s16 block[16];
            unpack(v, block, 1);
            memcpy(v.decoded, block, 32);
            v.decodedLeft = 16 - (back & 15);
            v.remaining = v.loopStart - v.decodedLeft - back;
        }
    }
    void fromMemory(Voice &v, s16 *to, int n) {
        u32 left = v.remaining;
        const s16 *from = (const s16 *)(uintptr_t)u32(v.base) + v.at.h;
        if (u32(n) > left) {
            memcpy(to, from, left * 2);
            s16 last = left ? to[left - 1] : 0;
            for (int i = left; i < n; i++) to[i] = last;
            v.at.h += left;
            v.remaining = 0;
            v.done = 1;
            return;
        }
        v.remaining = left - n;
        v.beforeLoop = v.loopStart.h - v.at.h;
        if (n <= v.beforeLoop) {
            memcpy(to, from, n * 2);
            v.at.h += n;
            return;
        }
        memcpy(to, from, v.beforeLoop * 2);
        v.base = u32(v.loopAddress);
        v.at.h = n - v.beforeLoop;
        memcpy(to + v.beforeLoop, (const s16 *)(uintptr_t)u32(v.loopAddress), v.at.h * 2);
    }
};
