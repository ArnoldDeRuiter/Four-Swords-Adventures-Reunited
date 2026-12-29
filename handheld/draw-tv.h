// Draws the TV's picture here, from what drawn.h brings: the 3DS's graphics chip does that beside everything else. It goes into the same
// buffers as the pictures that the Wii U packs (show-tv.h)
#pragma once
#include <3ds.h>
#include <citro3d.h>
#include <atomic>
#include <cstdio>
#include <memory>
#include <unordered_map>
#include "brighter.h"
#include "drawn-texture.h"
extern const u8 cornerShader[], cornerShaderEnd[];
extern "C" void C3Di_UpdateContext(); // citro3d's own: writes down all settings that changed

extern "C" void gxCmdQueueInterrupt(GSPGPU_Event); // libctru's own: the chip is done with something, so the next in line begins
extern "C" gxCmdQueue_s __C3D_Context; // All of citro3d's settings. What waits for the chip is first there
struct Drawing {
    bool works = false, busy = false, stuck = false;
    u32 drawn = 0, took = 0, wrote = 0, spent = 0; // The chip's time, that for writing down its commands, and that and reading together: on average in 10 us
    static void average(u32 &of, u64 from) {
        const u32 so = (svcGetSystemTick() - from) / (SYSCLOCK_ARM11 / 100000);
        of = of ? (of * 15 + so) / 16 : so;
    }
    u32 lost = 0; // How often the chip's word was missing
    Drawn::Reader reader;

    bool start() {
        if (!C3D_Init(0x80000)) return false;
        gspSetEventCallback(GSPGPU_EVENT_PPF, [](void *me) {
            ((Drawing *)me)->copies--;
        }, this, false);
        gspSetEventCallback(GSPGPU_EVENT_P3D, [](void *me) { ((Drawing *)me)->lists++; }, this, false);
        target = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24);
        order = (u16 *)linearAlloc((ORDERS * 6 + CORNERS) * 2), plain = order + ORDERS * 6;
        for (Drawn::Corner *&c : rooms) c = (Drawn::Corner *)linearAlloc(CORNERS * sizeof(Drawn::Corner));
        corners = rooms[0];
        for (Drawn::Dot *&d : bentRooms) d = (Drawn::Dot *)linearAlloc(BENT_DOTS * sizeof(Drawn::Dot)); // Without them waves aren't seen, but nothing else is wrong
        for (u32 *&l : listRooms) l = (u32 *)linearAlloc(LIST * 4);
        DVLB_s *const code = DVLB_ParseFile((u32 *)cornerShader, cornerShaderEnd - cornerShader);
        if (!target || !order || !rooms[0] || !rooms[1] || !listRooms[0] || !listRooms[1] || !code) return false;
        shaderProgramInit(&program);
        shaderProgramSetVsh(&program, &code->DVLE[0]);
        C3D_BindProgram(&program);
        const auto find = [&](const char *name) { return shaderInstanceGetUniformLocation(program.vertexShader, name); };
        place = find("place"), one = find("one"), two = find("two"), tint = find("tint");
        for (int i = 0; i < ORDERS; i++) {
            static const u8 corner[6] = { 0, 1, 2, 0, 2, 3 };
            for (int k = 0; k < 6; k++) order[i * 6 + k] = i * 4 + corner[k];
        }
        for (int i = 0; i < CORNERS; i++) plain[i] = i;
        GSPGPU_FlushDataCache(order, (ORDERS * 6 + CORNERS) * 2);
        AttrInfo_Init(&ofCorners);
        AttrInfo_AddLoader(&ofCorners, 0, GPU_FLOAT, 3), AttrInfo_AddLoader(&ofCorners, 1, GPU_FLOAT, 4), AttrInfo_AddLoader(&ofCorners, 2, GPU_FLOAT, 2), AttrInfo_AddLoader(&ofCorners, 3, GPU_UNSIGNED_BYTE, 4);
        AttrInfo_Init(&ofDots);
        AttrInfo_AddLoader(&ofDots, 0, GPU_SHORT, 4), AttrInfo_AddLoader(&ofDots, 1, GPU_SHORT, 4), AttrInfo_AddFixed(&ofDots, 2), AttrInfo_AddLoader(&ofDots, 3, GPU_UNSIGNED_BYTE, 4);
        return works = true;
    }
    void stop() {
        if (!target) return;
        if (!stuck) C3D_Fini(); // Else it would wait for the chip forever
        for (GSPGPU_Event e : { GSPGPU_EVENT_PPF, GSPGPU_EVENT_P3D }) gspSetEventCallback(e, nullptr, nullptr, false);
    }
    // Reads what's to draw next, also while the chip still draws the last one. False if there's nothing
    bool prepare(const u8 *data, u32 size, bool shows) {
        const u64 begun = svcGetSystemTick();
        draws.clear(), used = 0, ground = nullptr;
        if (kinds.size() > 2000) rest(), kinds.clear(), goingStates.clear(), going.clear();
        if (!reader.read(data, size, *this, shows) || draws.empty()) return false;
        brighten();
        GSPGPU_FlushDataCache(corners, used * sizeof(Drawn::Corner));
        const u64 before = svcGetSystemTick();
        writeList();
        average(wrote, before), average(spent, begun);
        return true;
    }
    // Draws that into this buffer: the whole screen, 3 bytes a dot. The one before has to be done. All that's prepared has to be drawn, as
    // the settings in the next list go on from those in this one
    void start(u8 *to) {
        copies = 1 + uploads.size(), lists = 0; // All others came through
        from = looked = svcGetSystemTick();
        waited = 0, nudges = 0;
        C3D_FrameBegin(0);
        for (const Upload &u : uploads) GX_TextureCopy((u32 *)u.from, 0, (u32 *)u.to, 0, u.size, 8);
        uploading.swap(uploads);
        C3D_RenderTargetClear(target, C3D_CLEAR_ALL, clear, 0xFFFFFF);
        if (listSize) GX_ProcessCommandList(list, listSize * 4, GX_CMDLIST_FLUSH);
        going.swap(draws), goingStates = states;
        C3D_SyncDisplayTransfer((u32 *)target->frameBuf.colorBuf, GX_BUFFER_DIM(240, 400), (u32 *)to, GX_BUFFER_DIM(240, 400),
            GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) |
            GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));
        C3D_FrameEnd(GX_CMDLIST_FLUSH); // Else it flushes all of the memory, but all that the chip reads was flushed already
        corners = rooms[corners == rooms[0]]; // The next one's go where the chip doesn't read
        busy = true;
    }
    bool done() {
        if (!busy) return true;
        const u64 now = svcGetSystemTick();
        const u32 so = (now - from) / (SYSCLOCK_ARM11 / 100000);
        if (copies > 0 || !gxCmdQueueWait(nullptr, 0)) { // The next one's beginning would wait for all that's in line
            // Luma stops everything for seconds to save a screenshot, and what the chip says meanwhile gets lost. So only the time counts in
            // which this really looked. After a while without a word the next in line begins as if the chip had said it's done
            waited += std::min<u64>(now - looked, SYSCLOCK_ARM11 / 100), looked = now;
            if (waited < SYSCLOCK_ARM11 / 10 * 3) return false;
            waited = 0;
            if (gxCmdQueueWait(nullptr, 0)) copies = 0; // It has nothing left to do
            else if (nudges++ < 6) {
                gxCmdQueueInterrupt(GSPGPU_EVENT_P3D);
                return false;
            }
            else {
                works = false, stuck = true; // Something is wrong, and the Wii U sends pictures again
                tellStuck();
                gxCmdQueueStop(nullptr), gxCmdQueueInterrupt(GSPGPU_EVENT_P3D); // Or the HOME Menu would wait for it forever
            }
            lost++;
        }
        else if (!nudges) took = took ? (took * 15 + so) / 16 : so;
        else lost++;
        drawn++;
        forgetRooms(uploading);
        return busy = false, true;
    }
    bool full() const { return noRoom; } // It should have fit. Before anything is shown without its texture, all goes, and comes again a moment later
    void forget() {
        rest();
        forgetRooms(uploads);
        for (int i = 0; i < Drawn::TEXTURES; i++) drop(false, i);
        for (int i = 0; i < Drawn::MESHES; i++) drop(true, i);
        reader.forget();
        noRoom = false;
    }
    void drop(bool mesh, int slot) {
        if (mesh ? !meshes[slot].dots : !textures[slot].there) return;
        if (reads(slot, mesh)) rest();
        if (mesh) linearFree(meshes[slot].dots), meshes[slot].dots = nullptr;
        else C3D_TexDelete(&textures[slot].is), textures[slot].there = false;
    }

    // --- For the reader ---

    void rest() { while (!done()) svcSleepThread(100000); } // What the chip may still read mustn't change
    void texture(int slot, const u8 *raw, u32 size) {
        if (reads(slot, false)) rest();
        Slot &s = textures[slot];
        if (s.there) C3D_TexDelete(&s.is);
        s.there = false;
        Drawn::Texture t;
        if (!Drawn::texture(raw, size, t, room)) return void(failed++);
        // In the chip's own memory as far as it fits
        C3D_TexInitParams p = { u16(t.w), u16(t.h), u8(Drawn::smallerOnes(t.w, t.h)), GPU_TEXCOLOR(t.format), GPU_TEX_2D, true };
        if (!C3D_TexInitWithParams(&s.is, nullptr, p) && (p.onVram = false, !C3D_TexInitWithParams(&s.is, nullptr, p))) return void((failed++, noRoom = true));
        void *const flat = linearMemAlign(room.size(), 0x80);
        if (!flat) return C3D_TexDelete(&s.is), void((failed++, noRoom = true));
        memcpy(flat, room.data(), room.size());
        GSPGPU_FlushDataCache(flat, room.size());
        // The chip copies it itself right before it draws the next picture, so nothing has to wait for the one it's at. Not too much at once
        const u32 levels = p.maxLevel + 1;
        const bool later = p.onVram && uploads.size() + levels <= 20 && waitingBytes() + room.size() < 2 << 20;
        if (p.onVram && !later) uploadNow();
        const u8 *from = (const u8 *)flat;
        for (int i = 0, bytes = t.w * t.h * Drawn::bytesOf(t.format); i <= p.maxLevel; i++, from += bytes, bytes /= 4) {
            u32 size;
            void *const to = C3D_TexGetImagePtr(&s.is, s.is.data, i, &size);
            if (later) uploads.push_back({ from, to, size, i == int(levels) - 1 ? flat : nullptr });
            else p.onVram ? copy(from, to, size) : void(memcpy(to, from, size));
        }
        C3D_TexFlush(&s.is);
        if (!later) linearFree(flat);
        const GPU_TEXTURE_FILTER_PARAM filter = t.smooth ? GPU_LINEAR : GPU_NEAREST;
        C3D_TexSetFilter(&s.is, filter, filter);
        C3D_TexSetFilterMipmap(&s.is, GPU_NEAREST);
        C3D_TexSetWrap(&s.is, GPU_TEXTURE_WRAP_PARAM(t.wrapS), GPU_TEXTURE_WRAP_PARAM(t.wrapT));
        for (Words &w : s.words) w.count = 0;
        s.there = true;
    }
    void mesh(int slot, const u8 *raw, u32 size) {
        if (reads(slot, true)) rest();
        Mesh &m = meshes[slot];
        if (m.dots) linearFree(m.dots);
        m.dots = nullptr;
        m.head = Drawn::meshHead(raw, size);
        if (!m.head.count || !(m.dots = (Drawn::Dot *)linearAlloc(m.head.count * sizeof(Drawn::Dot)))) return void((failed++, noRoom = true));
        Drawn::meshDots(raw, m.head, m.dots);
        GSPGPU_FlushDataCache(m.dots, m.head.count * sizeof(Drawn::Dot));
        m.parts.make(m.dots, m.head.count);
    }
    void begin(int red, int green, int blue, int alpha) { clear = u32(red) << 24 | green << 16 | blue << 8 | alpha; }
    void state(int number, const Drawn::State &s) {
        if (number >= int(states.size())) states.resize(number + 1);
        // Most are the same in each picture
        u32 words[sizeof(s) / 4], hash = 2166136261u;
        memcpy(words, &s, sizeof(s));
        for (u32 w : words) hash = (hash ^ w) * 16777619u;
        auto &k = kinds[hash];
        if (!k) k.reset(new Kind);
        if (!k->words.count) k->is = s;
        states[number] = k.get();
    }
    Drawn::Corner *room_(int n) { return used + n <= CORNERS ? corners + used : nullptr; }
    void draw(const Drawn::Draw &d) {
        if (!draws.empty() && !(d.flags & Drawn::MESH)) {
            // One after another with the same settings goes to the chip at once
            Order &l = draws.back();
            const u16 kind = Drawn::MESH | Drawn::WINDOW | Drawn::TRIANGLES | Drawn::FIRST | Drawn::SECOND | Drawn::THIRD;
            if (((l.d.flags ^ d.flags) & kind) == 0 && l.d.state == d.state && !memcmp(l.d.textures, d.textures, 3) && !memcmp(l.d.window, d.window, sizeof(d.window)))
                return void((l.d.count += d.count, l.count += d.count, used += d.count));
        }
        draws.push_back({ d, used, d.count });
        if (!(d.flags & Drawn::MESH)) used += d.count;
    }
    void bend(const Drawn::Ground &g) { ground = &g; }
    u32 failed = 0; // Things there was no room for
    bool noRoom = false;

private:
    static const int ORDERS = 16000, CORNERS = 16000, LIST = 0x20000, MOST_FOR_ONE = 0x200; // Of a list, in words: all of it, and more than one draw takes
    // citro3d looks through all of its settings for each draw, and in a battle that took an old 3DS longer than the chip needs. So what it
    // writes for each state and texture is kept, and copied the next time. The chip gets the same as from citro3d alone
    struct Words {
        int count = 0;
        u32 is[100];
        void copy() const { memcpy(gpuCmdBuf + gpuCmdBufOffset, is, count * 4), gpuCmdBufOffset += count; }
        template <typename Set> void with(Set set) {
            if (count) return copy();
            C3Di_UpdateContext(); // What came before isn't a part of it
            const u32 before = gpuCmdBufOffset;
            set();
            C3Di_UpdateContext();
            count = gpuCmdBufOffset - before;
            if (count > int(sizeof(is) / 4)) count = 0;
            else memcpy(is, gpuCmdBuf + before, count * 4);
        }
    } drawWords;
    struct Slot { C3D_Tex is; bool there = false; Words words[3]; } textures[Drawn::TEXTURES] = {};
    struct Kind { Drawn::State is; Words words; };
    std::unordered_map<u32, std::unique_ptr<Kind>> kinds; // By what's in them
    static const u16 LAST = 0xFFFF; // The state for the last draw, which makes everything brighter
    Kind brighter;
    Kind &kindOf(const std::vector<Kind *> &of, u16 number) { return number == LAST ? brighter : *of[number]; }
    void brighten() { // Adds a part of what's there to itself
        if (used + 4 > CORNERS) return;
        if (!brighter.words.count) {
            Drawn::State &s = brighter.is;
            s = {};
            s.steps = 1, s.depth = GPU_ALWAYS, s.writes = 1, s.blends = 1, s.from = GPU_DST_COLOR, s.to = GPU_ONE, s.alpha = GPU_ALWAYS;
            const u32 part = Brighter::GAIN - 256;
            s.step[0].sources[0] = s.step[0].sources[1] = GPU_TEVSOURCES(GPU_CONSTANT, GPU_CONSTANT, GPU_CONSTANT);
            s.step[0].functions[0] = s.step[0].functions[1] = GPU_REPLACE;
            s.step[0].color = 0xFF000000 | part * 0x10101;
        }
        Drawn::Corner *const c = corners + used;
        for (int i = 0; i < 4; i++) {
            c[i] = {};
            c[i].x = i == 1 || i == 2 ? 1 : -1, c[i].y = i < 2 ? 1 : -1, c[i].z = -0.5f;
        }
        Drawn::Draw d = {};
        d.state = LAST, d.count = 4;
        draws.push_back({ d, used, 4 });
        used += 4;
    }
    struct Mesh { Drawn::Dot *dots = nullptr; Drawn::MeshHead head; Drawn::Parts parts; } meshes[Drawn::MESHES] = {};
    struct Order { Drawn::Draw d; int first; int count; };
    static const u32 BASE = 0x18000000; // Where all the chip reads is counted from, as with BufInfo_Init
    C3D_RenderTarget *target = nullptr;
    shaderProgram_s program;
    int place, one, two, tint;
    C3D_AttrInfo ofCorners, ofDots;
    u16 *order = nullptr, *plain = nullptr; // Two triangles for each four corners, and each corner once
    Drawn::Corner *corners = nullptr, *rooms[2] = {};
    int used = 0;
    // Ground that a wave goes through: its corners as they are in this picture. Most maps are drawn twice, and only what's seen is worked out
    static const int BENT_DOTS = 14000;
    const Drawn::Ground *ground = nullptr;
    Drawn::Dot *bentRooms[2] = {};
    struct Bent { int mesh, at, count, to; };
    std::vector<Bent> bent;
    int bentUsed = 0;
    const Drawn::Dot *bend(int number, int at, int count) {
        const Mesh &m = meshes[number];
        Drawn::Dot *const room = bentRooms[corners == rooms[1]];
        for (const Bent &b : bent) if (b.mesh == number && b.at == at && b.count == count) return room + b.to;
        if (!room || bentUsed + count > BENT_DOTS) return m.dots + at;
        Drawn::bendDots(m.dots + at, count, m.head, *ground, room + bentUsed);
        bent.push_back({ number, at, count, bentUsed });
        bentUsed += count;
        return room + bent.back().to;
    }
    u32 *listRooms[2] = {}, *list = nullptr, listSize = 0; // What the chip has to do for the picture that's prepared
    std::vector<Order> draws, going;
    std::vector<Kind *> states, goingStates; // Going: what the chip is at, for the report when it gets stuck
    std::vector<u8> room;
    u32 clear = 0;
    u64 from = 0, looked = 0, waited = 0;
    int nudges = 0;
    std::atomic<int> copies{ 0 }, lists{ 0 }; // Still to come, and command lists that the chip is done with
    void tellStuck() {
        FILE *f = fopen("sdmc:/3ds/four-swords-companion-stuck.txt", "w");
        if (!f) return;
        int count = 0, maps = 0, windows = 0, triangles = 0, wide = 0;
        for (const Order &o : going) count += o.d.flags & Drawn::MESH ? 0 : o.count, maps += !!(o.d.flags & Drawn::MESH), windows += !!(o.d.flags & Drawn::WINDOW), triangles += !!(o.d.flags & Drawn::TRIANGLES), wide += !!(o.d.flags & Drawn::WIDE);
        fprintf(f, "Drawing %lu got stuck: %d command lists done, %d copies missing\n%d draws, %d maps, %d windows, %d of triangles, %d wide, %d corners, %d states\n%lu failed, %lu lacked something, %lu broken; %lu and %lu bytes free\n",
            drawn + 1, int(lists), int(copies), int(going.size()), maps, windows, triangles, wide, count, int(goingStates.size()), failed, reader.missing, reader.broken, linearSpaceFree(), vramSpaceFree());
        // Each draw: what kind it is (Drawn::FIRST and so on), its corners, and the textures' sizes and formats
        for (const Order &o : going) {
            const Drawn::State &s = kindOf(goingStates, o.d.state).is;
            fprintf(f, "%x %d s%d:%d%d%d%d", o.d.flags, o.d.flags & Drawn::MESH ? int(meshes[o.d.mesh].head.count) : o.count, o.d.state, s.steps, s.depth, s.blends, s.alpha);
            for (int i = 0; i < 3; i++)
                if (o.d.flags & (i < 2 ? Drawn::FIRST << i : Drawn::THIRD)) fprintf(f, " %d=%dx%d/%d", o.d.textures[i], textures[o.d.textures[i]].is.width, textures[o.d.textures[i]].is.height, int(textures[o.d.textures[i]].is.fmt));
            fprintf(f, "\n");
        }
        fclose(f);
    }

    static const int SECOND_STEP = 2; // The second step's color goes to the chip's buffer (Drawn::BUFFER). Only few read it
    struct Upload { const u8 *from; void *to; u32 size; void *room; }; // A part of a texture. Room: what's to free after that
    std::vector<Upload> uploads, uploading;
    static void forgetRooms(std::vector<Upload> &of) {
        for (const Upload &u : of) if (u.room) linearFree(u.room);
        of.clear();
    }
    u32 waitingBytes() const {
        u32 all = 0;
        for (const Upload &u : uploads) all += u.size;
        return all;
    }
    void uploadNow() { // In the same order, as one may have the place of an older one
        rest();
        for (const Upload &u : uploads) copy(u.from, u.to, u.size);
        forgetRooms(uploads);
    }
    bool reads(int slot, bool mesh) const { // Whether the chip may still need what's there
        if (!busy) return false;
        for (const Order &o : going) {
            if (mesh) {
                if (o.d.flags & Drawn::MESH && o.d.mesh == slot) return true;
                continue;
            }
            for (int i = 0; i < 3; i++) if (o.d.flags & (i < 2 ? Drawn::FIRST << i : Drawn::THIRD) && o.d.textures[i] == slot) return true;
        }
        return false;
    }
    // As C3D_SyncTextureCopy, which would wait forever if the chip's word got lost
    void copy(const u8 *from, void *to, u32 size) {
        gxCmdQueue_s *const all = &__C3D_Context;
        const auto wait = [&] {
            const s64 A_WHILE = 300000000;
            for (int i = 0; i < 6 && !gxCmdQueueWait(all, A_WHILE) && !gxCmdQueueWait(all, A_WHILE); i++) lost++, gxCmdQueueInterrupt(GSPGPU_EVENT_PPF); // Twice, as time goes on during a pause
        };
        wait();
        gxCmdQueueStop(all), gxCmdQueueClear(all);
        GX_TextureCopy((u32 *)from, 0, (u32 *)to, 0, size, 8);
        gxCmdQueueRun(all);
        wait();
    }
    static void set(const Drawn::State &s) {
        for (int i = 0; i < 6; i++) {
            C3D_TexEnv e;
            C3D_TexEnvInit(&e);
            if (i < s.steps) {
                const Drawn::Step &t = s.step[i];
                e.srcRgb = t.sources[0], e.srcAlpha = t.sources[1], e.opAll = t.operands, e.funcRgb = t.functions[0], e.funcAlpha = t.functions[1];
                e.color = t.color, e.scaleRgb = t.scales[0], e.scaleAlpha = t.scales[1];
            }
            C3D_SetTexEnv(i, &e);
        }
        C3D_TexEnvBufUpdate(C3D_RGB, SECOND_STEP);
        C3D_DepthTest(true, GPU_TESTFUNC(s.depth), GPU_WRITEMASK((s.writes & 1 ? GPU_WRITE_RED | GPU_WRITE_GREEN | GPU_WRITE_BLUE : 0) | (s.writes & 2 ? GPU_WRITE_DEPTH : 0) | (s.writes & 4 ? GPU_WRITE_ALPHA : 0)));
        C3D_AlphaTest(true, GPU_TESTFUNC(s.alpha), s.limit);
        if (s.blends) C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_BLENDFACTOR(s.from), GPU_BLENDFACTOR(s.to), GPU_BLENDFACTOR(s.from), GPU_BLENDFACTOR(s.to));
        else C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
    }
    void row(int at, float x, float y, float z, float w) { C3D_FVUnifSet(GPU_VERTEX_SHADER, at, x, y, z, w); }
    void plainly() { // Corners that are where they belong already
        row(place, 1, 0, 0, 0), row(place + 1, 0, 1, 0, 0), row(place + 2, 0, 0, 1, 0);
        row(one, 1, 0, 0, 0), row(one + 1, 0, 1, 0, 0), row(two, 0, 0, 1, 0), row(two + 1, 0, 0, 0, 1);
        for (int i : { one, two }) row(i + 2, 0, 0, 0, 0), row(i + 3, 0, 0, 0, 0);
        row(tint, 1 / 255.0f, 1 / 255.0f, 1 / 255.0f, 1 / 255.0f);
    }
    void matrices(const Drawn::Draw &d, const Drawn::MeshHead &h) {
        float by[7];
        for (int i = 0; i < 7; i++) by[i] = ldexpf(1, -h.shifts[i]);
        for (int i = 0; i < 3; i++) row(place + i, d.place[i][0] * by[0], d.place[i][1] * by[1], d.place[i][2] * by[2], d.place[i][3]);
        for (int i = 0; i < 2; i++)
            for (int r = 0; r < 2; r++) {
                const float *const m = d.coords[i][r];
                const int to = i ? two : one;
                i ? row(to + r, 0, 0, m[0] * by[5], m[1] * by[6]) : row(to + r, m[0] * by[3], m[1] * by[4], 0, 0);
                row(to + 2 + r, m[3] * by[0], m[4] * by[1], m[5] * by[2], m[2]);
            }
        row(tint, d.tint[0] / 255, d.tint[1] / 255, d.tint[2] / 255, d.tint[3] / 255);
    }
    static void from_(const void *data, int size, int kinds) {
        C3D_BufInfo b;
        BufInfo_Init(&b);
        BufInfo_Add(&b, data, size, kinds, kinds == 3 ? 0x310 : 0x3210); // Maps have no third coordinates
        C3D_SetBufInfo(&b);
    }
    void writeList() { // Meanwhile the chip may draw the one before
        list = listRooms[corners == rooms[1]], listSize = 0;
        GPUCMD_SetBuffer(list, LIST, 0);
        C3D_SetFrameBuf(&target->frameBuf);
        C3D_SetViewport(0, 40, 240, 320);
        C3D_DepthMap(true, 1, 1); // As the game has it: 0 is near, 1 far
        C3D_CullFace(GPU_CULL_NONE);
        C3D_FixedAttribSet(2, 0, 0, 0, 0);
        bent.clear(), bentUsed = 0;
        issue();
        if (bentUsed) GSPGPU_FlushDataCache(bentRooms[corners == rooms[1]], bentUsed * sizeof(Drawn::Dot));
        if (gpuCmdBufOffset) {
            for (u32 what : { GPUREG_FRAMEBUFFER_FLUSH, GPUREG_FRAMEBUFFER_INVALIDATE, GPUREG_EARLYDEPTH_CLEAR }) GPUCMD_AddWrite(what, 1); // As C3D_FrameSplit
            GPUCMD_Split(&list, &listSize);
        }
        GPUCMD_SetBuffer(nullptr, 0, 0);
    }
    bool slowly = false, changed = false; // Slowly: for the test. Changed: citro3d has something to write
    int units = -1; // Which textures the chip reads. -1: it was set anew
    void bind(int unit, int slot) {
        Slot &s = textures[slot];
        if (slowly) s.words[unit].count = 0;
        s.words[unit].with([&] { C3D_TexBind(unit, &s.is); });
        units = -1;
    }
    void window(GPU_SCISSORMODE mode, u32 left, u32 top, u32 right, u32 bottom) {
        if (slowly) return C3D_SetScissor(mode, left, top, right, bottom), void(changed = true);
        const u32 words[3] = { u32(mode), top << 16 | left, (bottom - 1) << 16 | (right - 1) };
        GPUCMD_AddIncrementalWrites(GPUREG_SCISSORTEST_MODE, words, 3);
    }
    void issue() {
        int state = -1, bound[3] = { -1, -1, -1 };
        bool small = false, cut = true;
        units = -1, changed = false;
        C3D_BindProgram(&program);
        C3Di_UpdateContext();
        for (const Order &o : draws) {
            const Drawn::Draw &d = o.d;
            const Mesh *const m = d.flags & Drawn::MESH ? &meshes[d.mesh] : nullptr;
            if (m && !m->dots) continue;
            if (gpuCmdBufOffset > u32(LIST - MOST_FOR_ONE)) return void(failed++);
            const int wanted = !!(d.flags & Drawn::FIRST) + !!(d.flags & Drawn::SECOND) * 2 + !!(d.flags & Drawn::THIRD) * 4;
            bool lacks = false;
            for (int i = 0; i < 3; i++) lacks |= wanted >> i & 1 && !textures[d.textures[i]].there;
            if (lacks) continue;
            if (d.flags & Drawn::WINDOW) {
                // From the game's dots to the screen's, which lie on their side: across is up from below, and down is from the left
                // Never an empty one, as the chip may not like that
                const auto down = [](int y) { return u32(240 - (y * 240 + Drawn::HEIGHT / 2) / Drawn::HEIGHT); };
                const auto across = [](int x) { return u32(40 + 320 - (x * 320 + Drawn::WIDTH / 2) / Drawn::WIDTH); };
                const u32 left = down(d.window[3]), top = across(d.window[2]), right = down(d.window[1]), bottom = across(d.window[0]);
                if (left >= right || top >= bottom) continue;
                window(GPU_SCISSOR_NORMAL, left, top, right, bottom);
                cut = true;
            }
            else if (cut) window(GPU_SCISSOR_DISABLE, 0, 0, 1, 1), cut = false;
            if (d.state != state) {
                Kind &k = kindOf(states, state = d.state);
                if (slowly) k.words.count = 0;
                k.words.with([&] { set(k.is); });
            }
            for (int i = 0; i < 3; i++)
                if (wanted >> i & 1 && d.textures[i] != bound[i]) bind(i, bound[i] = d.textures[i]);
            if (m) {
                C3D_SetAttrInfo(&ofDots);
                matrices(d, m->head);
                small = false;
                const Drawn::Ground *const moved = d.flags & Drawn::BENT ? ground : nullptr;
                m->parts.seen(d, m->head, [&](int at, int count) {
                    if (gpuCmdBufOffset > u32(LIST - MOST_FOR_ONE)) return void(failed++);
                    from_(moved ? bend(d.mesh, at, count) : m->dots + at, sizeof(*m->dots), 3);
                    changed = true;
                    fromList(m->head.triangles, count, wanted);
                }, moved);
                continue;
            }
            // Not all begin at a multiple of four, so each has its own beginning
            if (!small || slowly) {
                if (!small) C3D_SetAttrInfo(&ofCorners), plainly(), small = true;
                from_(corners + o.first, sizeof(*corners), 4);
                changed = true;
            }
            else GPUCMD_AddWrite(GPUREG_ATTRIBBUFFER0_OFFSET, osConvertVirtToPhys(corners + o.first) - BASE);
            fromList(d.flags & Drawn::TRIANGLES, o.count, wanted);
        }
    }
    void fromList(bool triangles, int count, int wanted) {
        if (changed || slowly) C3Di_UpdateContext(), changed = false;
        // Else it would read each texture that was ever set for each dot, also where nothing uses it
        if (units != wanted) GPUCMD_AddMaskedWrite(GPUREG_TEXUNIT_CONFIG, 1, units = wanted);
        // Triangles have a list too, although they could do without: a real 3DS's chip gets stuck with C3D_DrawArrays at the first splash
        const u16 *const from = triangles ? plain : order;
        if (triangles && count > CORNERS) return;
        count = triangles ? count / 3 * 3 : count / 4 * 6;
        // Two words for each setting, the value first. The third is where the list is, the fourth how long
        if (slowly) drawWords.count = 0;
        if (!drawWords.count) drawWords.with([&] { C3D_DrawElements(GPU_TRIANGLES, count, C3D_UNSIGNED_SHORT, from); });
        else {
            u32 *const to = gpuCmdBuf + gpuCmdBufOffset;
            drawWords.copy();
            to[4] = (osConvertVirtToPhys(from) - BASE) | 1u << 31, to[6] = count;
        }
    }
};
