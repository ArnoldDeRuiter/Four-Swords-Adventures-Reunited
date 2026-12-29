// How the game mixes colors, said in the way of a 3DS's graphics chip. The GameCube's has up to 16 steps that each do d + a * (1 - c) + b * c.
// The 3DS's has six, which do less each, but the game's constants are known by now and take most of it away
#pragma once
#include <algorithm>
#include <vector>
#include "../graphics/gx_front.h"
#include "../graphics/gx_shader.h"
#include "../../../handheld/drawn.h"

struct Mixing {
    const char *trouble = nullptr; // Why it can't be done
    uint32_t used = 0; // Which of the game's steps really use their texture. Often it's multiplied by zero, as with letters that could fade into others
    enum { RAS = 0, TEX0 = 3, CONST = 14, PREV = 15 }; // As the 3DS counts them
    enum { REPLACE, MODULATE, ADD, ADD_SIGNED, INTERPOLATE, SUBTRACT, DOT3, DOT3A, MULTIPLY_ADD };
    struct Term { // The operand: 0 the color itself, 2 its alpha, 1 more is one minus it
        int source, operand;
        uint32_t c;
        bool fixed() const { return source == CONST; }
        bool is(uint32_t v) const { return fixed() && c == v; }
    };
    struct Part { int function; Term t[3]; int scale; };

private:
    static const int MOST = 12, LOOKS = 100;
    static constexpr Term KEEP = { PREV, 0, 0 };
    struct Mix { // Either the colors or the alpha
        Part parts[MOST];
        int count;
        uint32_t white; // 0xFFFFFF or 0xFF
        const char *trouble;
        bool gentle; // Goes up less steeply where it compares, which saves a step
        void add(int f, Term a, Term b = KEEP, Term c = KEEP) {
            if (count < MOST) parts[count++] = { f, { a, b, c }, 0 };
        }
        static uint32_t each(uint32_t a, uint32_t b, bool times) {
            uint32_t o = 0;
            for (int k = 0; k < 24; k += 8) {
                const int x = a >> k & 255, y = b >> k & 255;
                o |= uint32_t(std::min(255, times ? (x * y + 127) / 255 : x + y)) << k;
            }
            return o;
        }
        Term fixedTerm(uint32_t c) const { return { CONST, 0, c & white }; }
        void sum(Term a, Term d) {
            if (a.fixed() && d.fixed()) add(REPLACE, fixedTerm(each(a.c, d.c, false)));
            else if (a.is(0)) add(REPLACE, d);
            else if (d.is(0)) add(REPLACE, a);
            else add(ADD, a, d);
        }
        void product(Term b, Term c, Term d) { // b * c + d
            if (b.fixed() && c.fixed()) return sum(fixedTerm(each(b.c, c.c, true)), d);
            if (b.is(0) || c.is(0)) return sum(fixedTerm(0), d);
            if (b.is(white)) return sum(c, d);
            if (c.is(white)) return sum(b, d);
            if (d.is(0)) return add(MODULATE, b, c);
            const Term &constant = b.fixed() ? b : c;
            if (constant.fixed() && d.fixed() && constant.c != d.c) return add(MODULATE, b, c), add(ADD, KEEP, d); // Each step has one constant
            add(MULTIPLY_ADD, b, c, d);
        }
        void all(Term a, Term b, Term c, Term d) {
            const Term rest = { c.source, c.operand ^ 1, c.fixed() ? white & ~c.c : 0 };
            if (c.is(0) || (a.fixed() && b.is(a.c))) return sum(a, d);
            if (c.is(white)) return sum(b, d);
            if (a.is(0)) return product(b, c, d);
            if (b.is(0)) return product(a, rest, d);
            if (a.fixed() && b.fixed() && (d.is(0) || d.fixed())) { // From one color to another: the first, and so much of what's between them
                uint32_t up = 0, down = 0;
                for (int k = 0; k < 24; k += 8) {
                    const int by = int(b.c >> k & 255) - int(a.c >> k & 255);
                    (by > 0 ? up : down) |= uint32_t(std::abs(by)) << k;
                }
                if (!up || !down) {
                    add(MODULATE, c, fixedTerm(up | down));
                    down ? add(SUBTRACT, fixedTerm(each(a.c, d.c, false)), KEEP) : add(ADD, KEEP, fixedTerm(each(a.c, d.c, false)));
                    return;
                }
            }
            if (a.fixed() + b.fixed() + c.fixed() > 1) {
                if (c.source == PREV || c.fixed() || b.source == PREV) trouble = "a mix that needs the last step twice";
                const bool more = d.source == PREV; // Then that comes first, as the last step is only there for the next one
                product(a, rest, more ? d : fixedTerm(0));
                product(b, c, KEEP);
                if (more) return;
            }
            else add(INTERPOLATE, b, a, c);
            if (d.is(0)) return;
            if (d.source == PREV) trouble = "a sum after a mix";
            add(ADD, KEEP, d);
        }
        // What the step does beside that, as the game's chip numbers it: 1 takes the sum away from d, 2 leaves out half. Or it compares
        void other(Term a, Term b, Term c, Term d, bool less, int bias) {
            const Term zero = fixedTerm(0);
            if (bias == 3) { // If a is more than b, c, and nothing else. Here it goes up steeply from there: 32 times what's between them
                if (less || (!d.is(0) && !d.fixed()) || c.source == PREV || (a.fixed() && b.fixed())) return void(trouble = "a comparing step");
                add(SUBTRACT, a, b), parts[count - 1].scale = 2;
                if (!gentle) add(ADD, KEEP, KEEP), parts[count - 1].scale = 2;
                if (!c.is(white)) add(MODULATE, KEEP, c);
                if (!d.is(0)) add(ADD, KEEP, d);
                return;
            }
            if (bias == 1 || (less && bias)) return void(trouble = "a step that adds half");
            // Mostly it's only one of them, not a mix
            Term x = c.is(0) || (a.fixed() && b.is(a.c)) ? a : c.is(white) ? b : KEEP;
            const bool plain = c.is(0) || c.is(white) || (a.fixed() && b.is(a.c));
            if (!plain) {
                if (d.source == PREV) return void(trouble = "a sum after a mix");
                all(a, b, c, zero);
                x = KEEP;
            }
            if (x.fixed() && d.fixed()) return void(trouble = "a step with only constants");
            less ? add(SUBTRACT, d, x) : add(ADD_SIGNED, x, d);
        }
    };

public:
    bool mayTint = false, tinted = false; // Whether the corners' color may be another, and is
    int tint[4] = {};
    // unitOf: which of the 3DS's textures each of the game's steps uses. Null: only to find out which are used
    bool make(const Gx &g, const int *unitOf, Drawn::State &o) {
        tinted = false;
        if (mayTint && unitOf && !(g.bp[0] >> 10 & 15) && (g.bp[0xC0] & 0xFFFFFF) == 0x08428F && (g.bp[0xC1] & 0xFFFFF0) == 0x08F0F0 && g.bp[0x28] & 64) {
            // Most small things: from one color to another by the texture. The second one is another for nearly each, as with a waterfall's mist. As the
            // corners' color, which isn't used here, it leaves the settings the same for all of them, so the 3DS can draw them at once
            o = {}, trouble = nullptr, used = 1;
            const auto reg = [&](int i, int k) { return uint32_t(std::min(255, std::max(0, int(g.colors[i][k])))); };
            for (int k = 0; k < 4; k++) tint[k] = reg(1, k);
            const Term texture = { unitOf[0] + TEX0, 0, 0 }, light = { RAS, 0, 0 };
            put(o, { INTERPOLATE, { light, { CONST, 0, reg(2, 0) << 16 | reg(2, 1) << 8 | reg(2, 2) }, texture }, 0 }, { MODULATE, { texture, light, KEEP }, 0 });
            tinted = true;
            return compare(g, o);
        }
        if (mix(g, unitOf, o, false)) return true;
        return trouble == TOO_MANY && mix(g, unitOf, o, true);
    }

    // Falling water mixes four textures, and a 3DS has three. So it's drawn in layers there: first the water, then what's bright in it, which is only added.
    // With the thin water its alpha needs all four too. That's put together in the picture's own alpha first (`spoils`), so nothing may need that afterwards
    struct Layer { uint32_t stages; Drawn::State state; }; // Which of the game's steps have its textures, as bits
    bool spoils = false;
    // What bends the picture behind it and gives it another color, as a whirlpool does. The color can be done here, without the bending: first what it takes
    // away from the picture, then what it adds. 0 if it only bends
    int tints(const Gx &g, Layer *to) {
        if ((g.bp[0] >> 10 & 15) != 1 || (g.bp[0xC0] & 0xFFFFFF) != 0x08428F || (g.bp[0xC1] & 0xFFFFF0) != 0x08F0F0 || (g.bp[0xC2] & 0xFFFFFF) != 0x08F80F || (g.bp[0xC3] & 0xFFFFF0) != 0x08F070 || !(g.bp[0x28] >> 12 & 64)) return 0;
        Drawn::State less = {};
        trouble = nullptr, spoils = false;
        if (!compare(g, less) || !less.blends || less.from != 6 || less.to != 7 || less.writes != 1) return 0;
        uint32_t adds = 0, keeps = 0;
        for (int k = 0; k < 3; k++) {
            const int a = std::min(255, std::max(0, int(g.colors[2][k]))), b = std::min(255, std::max(0, int(g.colors[1][k])));
            if (b < a) return 0;
            adds = adds << 8 | a, keeps = keeps << 8 | (b - a);
        }
        if (!adds) return 0;
        Drawn::State more = less;
        const Term texture = { TEX0, 0, 0 };
        const Part clear = { MODULATE, { texture, { CONST, 0, uint32_t(std::min(255, std::max(0, int(g.colors[1][3])))) }, KEEP }, 0 }, keep = { REPLACE, { KEEP, KEEP, KEEP }, 0 };
        put(less, { MODULATE, { texture, { CONST, 0, keeps }, KEEP }, 0 }, clear), put(less, { MODULATE, { { PREV, 1, 0 }, { PREV, 2, 0 }, KEEP }, 0 }, keep);
        put(more, { MODULATE, { texture, { CONST, 0, adds }, KEEP }, 0 }, clear), put(more, { MODULATE, { KEEP, { PREV, 2, 0 }, KEEP }, 0 }, keep);
        less.from = 0, less.to = 3, more.from = more.to = 1;
        // A dot counts by its alpha in the game too, so it's the same if that's compared
        to[0] = { 2, less }, to[1] = { 2, more };
        return 2;
    }
    int layers(const Gx &g, Layer *to) {
        static const uint32_t water[5] = { 0xC82E8F, 0x088FFF, 0x18F08F, 0x08F806, 0x08FE10 }, thick[5] = { 0xC8BFF0, 0x089FF0, 0x088370, 0x08F070, 0x087FF0 },
                              thin[5] = { 0xCAF670, 0x089FF0, 0x088370, 0x08F070, 0x081FB0 };
        if ((g.bp[0] >> 10 & 15) != 4) return 0;
        bool isThick = true, isThin = true;
        for (int s = 0; s < 5; s++) {
            const uint32_t ae = g.bp[0xC1 + s * 2] & 0xFFFFF0;
            if ((g.bp[0xC0 + s * 2] & 0xFFFFFF) != water[s]) return 0;
            isThick &= ae == thick[s], isThin &= ae == thin[s];
        }
        const auto orderOf = [&](int s) { return g.bp[0x28 + s / 2] >> (s & 1 ? 12 : 0) & 0x3FF; };
        for (int s = 0; s < 4; s++) if (!(orderOf(s) & 64)) return 0;
        if ((!isThick && !isThin) || orderOf(0) >> 7) return 0;
        const auto constant = [&](int s, bool alpha) -> uint32_t {
            const int sel = g.bp[0xF6 + s / 2] >> ((s & 1 ? 14 : 4) + (alpha ? 5 : 0)) & 31;
            const auto one = [&](int k) -> uint32_t {
                return std::min(255, std::max(0, sel < 8 ? (8 - sel) * 255 / 8 : sel < 16 ? (k < 3 && sel >= 12 ? g.constants[sel - 12][k] : 0) : g.constants[sel & 3][(sel - 16) / 4]));
            };
            return alpha ? one(3) : one(0) << 16 | one(1) << 8 | one(2);
        };
        const auto reg = [&](int k) { return uint32_t(std::min(255, std::max(0, int(g.colors[1][k])))); };
        Drawn::State plain = {};
        trouble = nullptr;
        if (!compare(g, plain)) return 0;
        // Only as the game does it: mixed by its alpha, seen whatever that is, without changing depth or alpha
        if (!plain.blends || plain.from != 6 || plain.to != 7 || plain.alpha != 1 || plain.writes != 1) return 0;
        const Part keep = { REPLACE, { KEEP, KEEP, KEEP }, 0 };
        const Term first = { TEX0, 0, 0 }, second = { TEX0 + 1, 0, 0 }, third = { TEX0 + 2, 0, 0 }, light = { RAS, 0, 0 };
        const Part half = { INTERPOLATE, { first, second, { CONST, 0, constant(2, true) } }, 0 }, less = { MODULATE, { KEEP, third, KEEP }, 0 };
        // The water
        Mix mix;
        mix.count = 0, mix.white = 0xFFFFFF, mix.trouble = nullptr, mix.gentle = false;
        mix.all(Term{ CONST, 0, reg(0) << 16 | reg(1) << 8 | reg(2) }, Term{ CONST, 0, constant(0, false) }, first, Term{ CONST, 0, 0 });
        if (mix.trouble || mix.count > 6) return 0;
        Drawn::State base = plain, bright = plain;
        for (int i = 0; i < mix.count; i++) put(base, mix.parts[i], i ? keep : Part{ REPLACE, { light, KEEP, KEEP }, 0 });
        // What's bright in it: the second and third twice, and the fifth step's color by their alphas, all less where the fourth is
        put(bright, { MODULATE, { first, second, KEEP }, 1 }, half);
        put(bright, less, less);
        put(bright, { MULTIPLY_ADD, { { CONST, 0, constant(4, false) }, { PREV, 2, 0 }, KEEP }, 0 }, { REPLACE, { light, KEEP, KEEP }, 0 });
        bright.to = 1;
        int n = 0;
        if ((spoils = isThin)) {
            Drawn::State some = plain, more = plain;
            some.writes = more.writes = 4, some.blends = 0, more.from = more.to = 1;
            put(some, keep, { MODULATE, { light, first, KEEP }, 0 });
            put(some, keep, { SUBTRACT, { KEEP, { CONST, 0, 128 }, KEEP }, 0 });
            put(more, keep, half);
            put(more, keep, less);
            to[n++] = { 1, some }, to[n++] = { 14, more };
            base.from = bright.from = 8, base.to = 9; // By the picture's alpha
        }
        to[n++] = { 1, base }, to[n++] = { 14, bright };
        return n;
    }

private:
    static void put(Drawn::State &o, const Part &c, const Part &a) {
        Drawn::Step &s = o.step[o.steps++];
        const Part *p[2] = { &c, &a };
        for (int k = 0; k < 2; k++) {
            s.functions[k] = p[k]->function, s.scales[k] = p[k]->scale;
            for (int i = 0; i < 3; i++) {
                const Term &t = p[k]->t[i];
                s.sources[k] |= t.source << i * 4;
                s.operands |= uint32_t(k ? t.operand & 1 : t.operand) << (k * 12 + i * 4); // For alpha it only counts that and one minus it
                if (t.fixed()) s.color |= k ? (t.c & 255) << 24 : (t.c >> 16 & 255) | (t.c & 0xFF00) | (t.c & 255) << 16;
            }
        }
    }
    static constexpr const char *TOO_MANY = "more than six steps";
    bool mix(const Gx &g, const int *unitOf, Drawn::State &o, bool gentle) {
        o = {};
        trouble = nullptr, used = 0;
        const int stages = (g.bp[0] >> 10 & 15) + 1;
        const auto fill = [&](const Part &c, const Part &a) {
            if (o.steps == 6) return void(trouble = TOO_MANY);
            put(o, c, a);
        };
        const uint32_t test = g.bp[0xF3];
        int colors[4][4]; // The chip's own, which steps may change
        for (int i = 0; i < 4; i++) for (int k = 0; k < 4; k++) colors[i][k] = g.colors[i][k];
        const auto reg = [&](int i, int k) { return uint32_t(std::min(255, std::max(0, colors[i][k]))); };
        bool first = true; // No step has made a color yet
        // A step that only passes something on isn't one here: the next takes that itself
        Part passed[2];
        bool passes = false;
        for (int s = 0; s < stages && !trouble; s++) {
            const uint32_t order = g.bp[0x28 + s / 2] >> (s & 1 ? 12 : 0) & 0x3FF, ce = g.bp[0xC0 + s * 2] & 0xFFFFFF, ae = g.bp[0xC1 + s * 2] & 0xFFFFFF,
                           ks = g.bp[0xF6 + s / 2] >> (s & 1 ? 14 : 4);
            const int tex = !(order & 64) ? 0 : unitOf ? unitOf[s] + TEX0 : LOOKS + s, channel = order >> 7 & 7;
            const bool lit = channel == 0;
            if (channel == 1) return trouble = "a second color", false;
            if (stages == 4 && ce == 0x0AFCA8 && !passes) {
                // The ground: a texture made lighter or darker, times the clouds' shadow. That's left out where the texture is partly clear
                const bool shadow = (test >> 16 & 7) == 2 || (test >> 16 & 7) == 4;
                used |= 3;
                if (g.colors[2][3] < 255) return trouble = "a ground of another kind", false;
                const Part light = { ADD_SIGNED, { { tex, 0, 0 }, { RAS, 0, 0 }, KEEP }, 0 };
                fill(light, light);
                if (shadow) fill({ MODULATE, { KEEP, { unitOf ? unitOf[1] + TEX0 : 0, 0, 0 }, KEEP }, 0 }, { REPLACE, { KEEP, KEEP, KEEP }, 0 });
                break;
            }
            const auto constant = [&](int sel, int k) -> uint32_t {
                const int v = sel < 8 ? (8 - sel) * 255 / 8 : sel < 16 ? (k < 3 && sel >= 12 ? g.constants[sel - 12][k] : 0) : g.constants[sel & 3][(sel - 16) / 4];
                return std::min(255, std::max(0, v));
            };
            if (s == 0 && stages == 4 && ce == 0xC8F8AF && ae == 0x089FF0 && lit && tex && g.bp[0xC2] << 8 == 0x008FFFu << 8 && g.bp[0xC3] << 8 == 0x081FF0u << 8
                && g.bp[0xC4] << 8 == 0x0CFE80u << 8 && g.bp[0xC5] << 8 == 0x081FF0u << 8 && g.bp[0xC6] << 8 == 0x08061Fu << 8 && g.bp[0xC7] << 8 == 0x08DFF0u << 8) {
                // The first texture times the light, over the second less so much of the third. The game keeps the first for the last step, and
                // here the chip's buffer keeps the other two
                const uint32_t second = g.bp[0x28] >> 12 & 0x3FF, third = g.bp[0x29] & 0x3FF, k = g.bp[0xF7] >> 4 & 31, last = g.bp[0xF7] >> 19 & 31;
                if (!(second & 64) || !(third & 64)) return trouble = "a step that's kept for later", false;
                used |= 7;
                const int b = unitOf ? unitOf[1] + TEX0 : 0, c = unitOf ? unitOf[2] + TEX0 : 0;
                const Part keep = { REPLACE, { KEEP, KEEP, KEEP }, 0 };
                fill({ MODULATE, { { c, 0, 0 }, { CONST, 0, constant(k, 0) << 16 | constant(k, 1) << 8 | constant(k, 2) }, KEEP }, 0 }, keep);
                fill({ SUBTRACT, { { b, 0, 0 }, KEEP, KEEP }, 0 }, keep);
                fill({ MODULATE, { { tex, 0, 0 }, { RAS, 0, 0 }, KEEP }, 0 }, keep);
                fill({ INTERPOLATE, { KEEP, { Drawn::BUFFER, 0, 0 }, { tex, 2, 0 } }, 0 }, { REPLACE, { { CONST, 0, constant(last, 3) }, KEEP, KEEP }, 0 });
                break;
            }
            const auto rgb = [&](uint32_t a) -> Term {
                if (a < 2 && passes) return a ? Term{ passed[1].t[0].source, 2 + passed[1].t[0].operand, 0 } : passed[0].t[0];
                if (a < 2) return { PREV, a ? 2 : 0, 0 };
                if (a < 8) return { CONST, 0, a & 1 ? reg(a / 2, 3) * 0x10101 : reg(a / 2, 0) << 16 | reg(a / 2, 1) << 8 | reg(a / 2, 2) };
                if (a < 10) return tex ? Term{ tex, a == 9 ? 2 : 0, 0 } : Term{ CONST, 0, 0xFFFFFF };
                if (a < 12) return lit ? Term{ RAS, a == 11 ? 2 : 0, 0 } : Term{ CONST, 0, 0 };
                if (a == 14) return { CONST, 0, constant(ks & 31, 0) << 16 | constant(ks & 31, 1) << 8 | constant(ks & 31, 2) };
                return { CONST, 0, a == 12 ? 0xFFFFFFu : a == 13 ? 0x808080u : 0 };
            };
            const auto alpha = [&](uint32_t a) -> Term {
                if (a == 0) return passes ? passed[1].t[0] : KEEP;
                if (a < 4) return { CONST, 0, reg(a, 3) };
                if (a == 4) return tex ? Term{ tex, 0, 0 } : Term{ CONST, 0, 255 };
                if (a == 5) return lit ? Term{ RAS, 0, 0 } : Term{ CONST, 0, 0 };
                return { CONST, 0, a == 6 ? constant(ks >> 5 & 31, 3) : 0 };
            };
            if (lit && ((ae & 3) != 0)) return trouble = "a color in another order", false;
            Mix c, a;
            c.count = a.count = 0, c.trouble = a.trouble = nullptr;
            c.white = 0xFFFFFF, a.white = 0xFF;
            c.gentle = a.gentle = gentle;
            const auto mix = [](Mix &m, Term a, Term b, Term c, Term d, uint32_t how) { how & 7 ? m.other(a, b, c, d, how >> 2 & 1, how & 3) : m.all(a, b, c, d); };
            mix(c, rgb(ce >> 12 & 15), rgb(ce >> 8 & 15), rgb(ce >> 4 & 15), rgb(ce & 15), ce >> 16);
            mix(a, alpha(ae >> 13 & 7), alpha(ae >> 10 & 7), alpha(ae >> 7 & 7), alpha(ae >> 4 & 7), ae >> 16);
            for (const Mix *m : { &c, &a })
                for (int i = 0; i < m->count; i++)
                    for (int k = 0; k < 3; k++)
                        if (m->parts[i].t[k].source >= LOOKS && uses(m->parts[i], k)) used |= 1u << (m->parts[i].t[k].source - LOOKS);
            if (c.trouble || a.trouble) return trouble = c.trouble ? c.trouble : a.trouble, false;
            if (first) // There's no step before the first: the game's own register would be there
                for (Mix *m : { &c, &a })
                    for (Term &t : m->parts[0].t)
                        if (t.source == PREV && uses(m->parts[0], &t - m->parts[0].t)) t = { CONST, 0, m == &a ? reg(0, 3) : reg(0, 0) << 16 | reg(0, 1) << 8 | reg(0, 2) };
            for (int k = 0; k < 2; k++) {
                const uint32_t e = k ? ae : ce;
                Mix &m = k ? a : c;
                if ((e >> 16 & 3) == 3) continue; // There it says what's compared
                if ((e >> 20 & 3) == 3) m.add(MODULATE, KEEP, { CONST, 0, m.white & 0x808080 });
                else m.parts[m.count - 1].scale = e >> 20 & 3;
            }
            const auto fixedOne = [](const Mix &m) { return m.count == 1 && m.parts[0].function == REPLACE && !m.parts[0].scale && m.parts[0].t[0].source == CONST; };
            if (ce >> 22 && !(ae >> 22) && fixedOne(c) && !fixedOne(a) && !passes) { // Only the color is, and it's the same for every dot. The alpha goes on as usual
                for (int k = 0; k < 3; k++) colors[ce >> 22][k] = c.parts[0].t[0].c >> (16 - k * 8) & 255;
                c.parts[0].t[0] = first ? Term{ CONST, 0, reg(0, 0) << 16 | reg(0, 1) << 8 | reg(0, 2) } : KEEP;
            }
            else if (ce >> 22 || ae >> 22) {
                // Its result is for a later step. Here that only works if it's the same for every dot
                const auto &same = fixedOne;
                const auto idle = [&](const Mix &m, uint32_t to) { return !to && !first && m.count == 1 && m.parts[0].function == REPLACE && !m.parts[0].scale && m.parts[0].t[0].source == PREV && !m.parts[0].t[0].operand; };
                const int to = ce >> 22, toAlpha = ae >> 22;
                if ((!same(c) && !idle(c, to)) || (!same(a) && !idle(a, toAlpha)) || passes) return trouble = "a step that's kept for later", false;
                if (!first && ((same(c) && !to) || (same(a) && !toAlpha))) return trouble = "a step that's kept for later", false;
                if (same(c)) for (int k = 0; k < 3; k++) colors[to][k] = c.parts[0].t[0].c >> (16 - k * 8) & 255;
                if (same(a)) colors[toAlpha][3] = a.parts[0].t[0].c & 255;
                continue;
            }
            const auto only = [](const Mix &m) { return m.count == 1 && m.parts[0].function == REPLACE && !m.parts[0].scale && m.parts[0].t[0].source != CONST && m.parts[0].t[0].source != PREV; };
            passes = s + 1 < stages && only(c) && only(a);
            if (passes) {
                passed[0] = c.parts[0], passed[1] = a.parts[0];
                continue;
            }
            const auto idle = [](const Mix &m) { return m.count == 1 && m.parts[0].function == REPLACE && !m.parts[0].scale && m.parts[0].t[0].source == PREV && !m.parts[0].t[0].operand; };
            if (!first && idle(c) && idle(a)) continue; // As with letters that could fade into others, but don't
            while (c.count < a.count) c.add(REPLACE, KEEP);
            while (a.count < c.count) a.add(REPLACE, KEEP);
            for (int i = 0; i < c.count; i++) fill(c.parts[i], a.parts[i]);
            first = false;
        }
        if (trouble) return false;
        return compare(g, o);
    }
    bool compare(const Gx &g, Drawn::State &o) {
        const uint32_t test = g.bp[0xF3];
        // Comparing and blending. The 3DS counts: never, always, equal, not equal, less, less or equal, greater, greater or equal
        static const uint8_t compares[8] = { 0, 4, 2, 5, 6, 3, 7, 1 };
        const uint32_t z = g.bp[0x40], b = g.bp[0x41];
        o.depth = z & 1 ? compares[z >> 1 & 7] : 1;
        const bool alphas = (g.bp[0x43] & 7) == 1; // Whether the picture keeps an alpha for each dot. Otherwise it counts as 1
        o.writes = (b >> 3 & 1) | ((z & 1) && (z >> 4 & 1)) << 1 | (alphas && b >> 4 & 1) << 2;
        if (o.writes & 4 && g.bp[0x42] & 0x100) return trouble = "a fixed alpha", false;
        // Where both comparisons matter, the second may only take away what can't be seen
        const auto plainly = [](int f, int limit) { return (f == 6 && !limit) || (f == 3 && limit == 255) ? 7 : f; }; // At least 0 is always so
        const int f0 = plainly(test >> 16 & 7, test & 255), f1 = plainly(test >> 19 & 7, test >> 8 & 255), op = test >> 22 & 3, l0 = test & 255, l1 = test >> 8 & 255;
        if (f1 == 7 && op == 0) o.alpha = compares[f0], o.limit = l0;
        else if (f0 == 7 && op == 0) o.alpha = compares[f1], o.limit = l1;
        else if (op == 1 && (f0 == 7 || f1 == 7)) o.alpha = 1;
        else if (op == 1 && f1 == 0) o.alpha = compares[f0], o.limit = l0;
        else if (op == 1 && f0 == 0) o.alpha = compares[f1], o.limit = l1;
        else if (op == 0 && f1 == 4 && !l1) o.alpha = compares[f0], o.limit = l0;
        else if (op == 0 && f0 == 4 && !l0) o.alpha = compares[f1], o.limit = l1;
        else if (op < 2 && f0 == f1 && l0 == l1) o.alpha = compares[f0], o.limit = l0;
        else return trouble = "two comparisons at once", false;
        static const uint8_t from[8] = { 0, 1, 4, 5, 6, 7, 8, 9 }, to[8] = { 0, 1, 2, 3, 6, 7, 8, 9 };
        o.blends = b & 1, o.from = from[b >> 8 & 7], o.to = to[b >> 5 & 7];
        if (!alphas) for (uint8_t *f : { &o.from, &o.to }) if (*f >= 8) *f = 9 - *f;
        if (b >> 11 & 1) return trouble = "a subtracting blend", false;
        if (!(b & 1) && (b & 2)) return trouble = "a logical blend", false;
        return true;
    }

private:
    static bool uses(const Part &p, int which) {
        static const uint8_t counts[9] = { 1, 2, 2, 2, 3, 2, 2, 2, 3 };
        return which < counts[p.function];
    }
};
