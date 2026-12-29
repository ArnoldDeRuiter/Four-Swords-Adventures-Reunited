// Decodes the game's movies with the Wii U version's decoder, as the translated one was written for a chip with other strengths
#include "../../app/source/movies/movie.h"
#include "../gcn-recomp/runtime/runtime.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

extern "C" void orig_THPVideoDecode(CPU *c);

static void compare(CPU *c, MovieDecoder &decoder, const uint32_t (&to)[3]) {
    // For tests, with FOUR_SWORDS_MOVIES=compare: the game's own decoder does it once more, and this logs how much they differ
    using Clock = std::chrono::steady_clock;
    static double ours = 0, theirs = 0;
    static uint32_t pictures = 0, dots = 0, unlike = 0;
    static int worst = 0;
    std::vector<uint8_t> own[3];
    const uint8_t *const in = HOST(c->r[3]);
    const int size = decoder.width * decoder.height;
    for (int i = 0; i < 3; i++) own[i].resize(i ? size / 4 : size);
    const auto start = Clock::now();
    decoder.decode(in, own[0].data(), own[1].data(), own[2].data());
    const auto middle = Clock::now();
    orig_THPVideoDecode(c);
    theirs += std::chrono::duration<double, std::micro>(Clock::now() - middle).count();
    ours += std::chrono::duration<double, std::micro>(middle - start).count();
    for (int i = 0; i < 3; i++)
        for (size_t k = 0; k < own[i].size(); k++) {
            const int difference = abs(own[i][k] - HOST(to[i])[k]);
            dots++, unlike += difference > 2, worst = std::max(worst, difference);
        }
    if (++pictures % 60) return;
    fprintf(stderr, "[movies] ours %.0f us, the game's %.0f us a picture; %u of %u dots differ by more than 2, at most %d\n", ours / pictures, theirs / pictures,
        unlike, dots, worst);
}

extern "C" void hle_THPVideoDecode(CPU *c) {
    static MovieDecoder decoder;
    static const bool compares = getenv("FOUR_SWORDS_MOVIES");
    const uint32_t to[3] = { c->r[4], c->r[5], c->r[6] };
    if (!c->r[3] || !to[0] || !to[1] || !to[2]) return void(c->r[3] = c->r[3] ? 27 : 25); // Its own numbers for problems
    const int problem = decoder.decode(HOST(c->r[3]), HOST(to[0]), HOST(to[1]), HOST(to[2]));
    if (compares && !problem) return compare(c, decoder, to);
    c->r[3] = problem;
}
